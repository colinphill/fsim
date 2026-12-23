// SPDX-License-Identifier: Apache-2.0
#include "fsim/runtime/constraint_solver.hpp"

#include "constraint_bounds_internal.hpp"

#include <array>
#include <algorithm>
#include <numeric>
#include <optional>
#include <compare>
#include <span>
#include <unordered_set>
#include <utility>
#include <vector>

namespace fsim::runtime {

namespace {

// Whether a domain repeats a value: sorted by planes, O(n log n), so a
// 16-bit randc domain is checked in milliseconds.
[[nodiscard]] bool domain_has_duplicate(
    const std::span<const PackedLogic4> domain) {
  std::vector<std::size_t> order(domain.size());
  std::iota(order.begin(), order.end(), std::size_t{});
  const auto planes = [&](const std::size_t index) {
    return std::pair{domain[index].aval_words(), domain[index].bval_words()};
  };
  const auto less = [&](const std::size_t left, const std::size_t right) {
    const auto [left_aval, left_bval] = planes(left);
    const auto [right_aval, right_bval] = planes(right);
    if (domain[left].width() != domain[right].width()) {
      return domain[left].width() < domain[right].width();
    }
    if (const auto order_aval = std::lexicographical_compare_three_way(
            left_aval.begin(), left_aval.end(),
            right_aval.begin(), right_aval.end());
        order_aval != 0) {
      return order_aval < 0;
    }
    return std::lexicographical_compare(left_bval.begin(), left_bval.end(),
        right_bval.begin(), right_bval.end());
  };
  std::ranges::sort(order, less);
  return std::ranges::adjacent_find(order,
             [&](const std::size_t left, const std::size_t right) {
               return domain[left] == domain[right];
             })
      != order.end();
}

[[nodiscard]] bool elapsed(
    const SystemVerilogConstraintSolverLimits& limits,
    const SystemVerilogConstraintSolver::Clock& clock,
    const std::chrono::steady_clock::time_point start) {
  if (limits.maximum_elapsed_work
      == std::chrono::steady_clock::duration::max()) {
    return false;
  }
  const auto current = clock();
  return current >= start
      && current - start >= limits.maximum_elapsed_work;
}

[[nodiscard]] SystemVerilogConstraintSolveResult exhausted(
    const SystemVerilogConstraintResource resource,
    const std::uint64_t search_steps,
    const std::uint64_t clause_evaluations) {
  return {
      SystemVerilogConstraintSolveStatus::ResourceExhausted,
      resource,
      {},
      search_steps,
      clause_evaluations};
}

[[nodiscard]] bool known(const PackedLogic4& value) {
  if (value.width() > 0U && value.width() <= 64U && !value.is_logic9()) {
    return value.low_word().bval == 0U;
  }
  for (std::size_t index = 0; index < value.width(); ++index) {
    const auto bit = value.get(index);
    if (bit == Logic4::x || bit == Logic4::z) return false;
  }
  return true;
}

[[nodiscard]] int compare(
    const PackedLogic4& left,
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
      const auto a = l.aval ^ flip;
      const auto b = r.aval ^ flip;
      return a < b ? -1 : (a > b ? 1 : 0);
    }
  }
  if (signed_value) {
    const auto left_negative = left.get(left.width() - 1U) == Logic4::one;
    const auto right_negative = right.get(right.width() - 1U) == Logic4::one;
    if (left_negative != right_negative) return left_negative ? -1 : 1;
  }
  for (std::size_t offset = 0; offset < left.width(); ++offset) {
    const auto index = left.width() - offset - 1U;
    if (left.get(index) == right.get(index)) continue;
    return left.get(index) == Logic4::one ? 1 : -1;
  }
  return 0;
}

[[nodiscard]] std::uint64_t mixed(std::uint64_t value) noexcept {
  value = (value ^ (value >> 30U)) * UINT64_C(0xbf58476d1ce4e5b9);
  value = (value ^ (value >> 27U)) * UINT64_C(0x94d049bb133111eb);
  return value ^ (value >> 31U);
}

}  // namespace

std::size_t SystemVerilogConstraintAssignment::size() const noexcept {
  return variables_.size();
}

bool SystemVerilogConstraintAssignment::assigned(
    const SystemVerilogConstraintVariableId id) const {
  if (id >= values_.size()) {
    throw std::out_of_range{"constraint variable id is out of range"};
  }
  return values_[id].has_value();
}

const PackedLogic4& SystemVerilogConstraintAssignment::value(
    const SystemVerilogConstraintVariableId id) const {
  if (id >= values_.size()) {
    throw std::out_of_range{"constraint variable id is out of range"};
  }
  if (!values_[id]) {
    throw std::logic_error{"constraint variable is not assigned"};
  }
  return *values_[id];
}

const SystemVerilogConstraintVariableProfile&
SystemVerilogConstraintAssignment::profile(
    const SystemVerilogConstraintVariableId id) const {
  if (id >= variables_.size()) {
    throw std::out_of_range{"constraint variable id is out of range"};
  }
  return variables_[id].profile;
}

std::optional<SystemVerilogConstraintVariableId>
SystemVerilogConstraintAssignment::find(
    const std::string_view canonical_identity) const noexcept {
  for (std::size_t index = 0; index < variables_.size(); ++index) {
    if (variables_[index].canonical_identity == canonical_identity) {
      return index;
    }
  }
  return std::nullopt;
}

SystemVerilogConstraintResourceError::SystemVerilogConstraintResourceError(
    const SystemVerilogConstraintResource resource,
    std::string message)
    : std::length_error(std::move(message)), resource_(resource) {}

SystemVerilogConstraintSolver::SystemVerilogConstraintSolver(
    const SystemVerilogConstraintSolverLimits limits,
    Clock clock)
    : limits_(limits), clock_(std::move(clock)) {
  if (!clock_) {
    throw std::invalid_argument{"constraint solver requires a clock"};
  }
  if (limits_.maximum_elapsed_work
      < std::chrono::steady_clock::duration::zero()) {
    throw std::invalid_argument{
        "constraint solver elapsed-work budget must not be negative"};
  }
}

SystemVerilogConstraintVariableId
SystemVerilogConstraintSolver::add_variable(
    SystemVerilogConstraintVariable variable) {
  if (variables_.size() >= limits_.maximum_variables) {
    throw SystemVerilogConstraintResourceError{
        SystemVerilogConstraintResource::Variables,
        "constraint solver variable budget exceeded"};
  }
  if (variable.canonical_identity.empty()
      || variable.profile.width == 0
      || !names_constraint_type(variable.profile)
      || variable.domain.empty()) {
    throw std::invalid_argument{
        "constraint variable requires an identity, exact profile, and finite domain"};
  }
  if (std::ranges::any_of(
          variables_, [&](const auto& existing) {
            return existing.canonical_identity
                == variable.canonical_identity;
          })) {
    throw std::invalid_argument{
        "duplicate constraint variable '" + variable.canonical_identity + "'"};
  }
  for (const auto& value : variable.domain) {
    if (value.width() != variable.profile.width || value.is_logic9()) {
      throw std::invalid_argument{
          "constraint domain value does not match its exact profile"};
    }
  }
  if (domain_has_duplicate(variable.domain)) {
    throw std::invalid_argument{
        "constraint variable domain contains a duplicate value"};
  }
  if (variable.domain.size()
      > limits_.maximum_domain_values - domain_values_) {
    throw SystemVerilogConstraintResourceError{
        SystemVerilogConstraintResource::DomainValues,
        "constraint solver domain-value budget exceeded"};
  }
  const auto id = variables_.size();
  domain_values_ += variable.domain.size();
  variables_.push_back(std::move(variable));
  return id;
}

void SystemVerilogConstraintSolver::replace_domain(
    const SystemVerilogConstraintVariableId variable,
    std::vector<PackedLogic4> domain) {
  if (variable >= variables_.size() || domain.empty()) {
    throw std::invalid_argument{
        "constraint domain replacement requires a known variable and finite domain"};
  }
  if (std::ranges::any_of(
          distributions_, [=](const auto& distribution) {
            return distribution.variable == variable;
          })) {
    throw std::invalid_argument{
        "constraint domain cannot change after distribution registration"};
  }
  const auto& retained = variables_[variable];
  if (std::ranges::any_of(domain, [&](const PackedLogic4& value) {
        return value.width() != retained.profile.width || value.is_logic9();
      })
      || domain_has_duplicate(domain)) {
    throw std::invalid_argument{
        "replacement constraint domain does not match its exact profile"};
  }
  const auto prior_size = retained.domain.size();
  if (domain.size() > prior_size
      && domain.size() - prior_size
          > limits_.maximum_domain_values - domain_values_) {
    throw SystemVerilogConstraintResourceError{
        SystemVerilogConstraintResource::DomainValues,
        "replacement constraint domain exceeds the domain-value budget"};
  }
  domain_values_ -= prior_size;
  domain_values_ += domain.size();
  variables_[variable].domain = std::move(domain);
}

void SystemVerilogConstraintSolver::discard_soft_clauses(
    const std::span<const SystemVerilogConstraintVariableId> variables) {
  std::erase_if(clauses_, [&](const SystemVerilogConstraintClause& clause) {
    return clause.soft
        && std::ranges::any_of(clause.variables, [&](const auto variable) {
             return std::ranges::find(variables, variable) != variables.end();
           });
  });
}

std::optional<bool> SystemVerilogConstraintSolver::fixed_truth(
    const SystemVerilogConstraintExpression& predicate) const {
  std::vector<std::optional<PackedLogic4>> values(variables_.size());
  for (const auto& node : predicate.nodes) {
    if (node.operation != SystemVerilogConstraintExpressionOperator::Variable) {
      continue;
    }
    const auto* value = node.variable < variables_.size()
        ? variables_[node.variable].fixed_value() : nullptr;
    if (value == nullptr) return std::nullopt;
    values[node.variable] = *value;
  }
  const SystemVerilogConstraintAssignment assignment{variables_, values};
  const auto result = evaluate_systemverilog_constraint_expression(
      predicate, assignment);
  if (result.width() != 1U || result.get(0) == Logic4::x
      || result.get(0) == Logic4::z) {
    return std::nullopt;
  }
  return result.get(0) == Logic4::one;
}

void SystemVerilogConstraintSolver::add_clause(
    SystemVerilogConstraintClause clause) {
  if (clauses_.size() >= limits_.maximum_clauses) {
    throw SystemVerilogConstraintResourceError{
        SystemVerilogConstraintResource::Clauses,
        "constraint solver clause budget exceeded"};
  }
  if (clause.canonical_identity.empty() || !clause.evaluate) {
    throw std::invalid_argument{
        "constraint clause requires an identity and evaluator"};
  }
  if (std::ranges::any_of(
          clauses_, [&](const auto& existing) {
            return existing.canonical_identity == clause.canonical_identity;
          })) {
    throw std::invalid_argument{
        "duplicate constraint clause '" + clause.canonical_identity + "'"};
  }
  std::vector<SystemVerilogConstraintVariableId> seen;
  seen.reserve(clause.variables.size());
  for (const auto variable : clause.variables) {
    if (variable >= variables_.size()) {
      throw std::invalid_argument{
          "constraint clause references an unknown variable"};
    }
    if (std::ranges::find(seen, variable) != seen.end()) {
      throw std::invalid_argument{
          "constraint clause repeats a variable dependency"};
    }
    seen.push_back(variable);
  }
  clauses_.push_back(std::move(clause));
}

void SystemVerilogConstraintSolver::add_distribution(
    SystemVerilogConstraintDistribution distribution) {
  if (distribution.canonical_identity.empty()
      || distribution.variable >= variables_.size()
      || distribution.entries.empty()) {
    throw std::invalid_argument{
        "constraint distribution requires an identity, variable, and entries"};
  }
  if (std::ranges::any_of(
          distributions_, [&](const auto& existing) {
            return existing.canonical_identity
                == distribution.canonical_identity;
          })) {
    throw std::invalid_argument{
        "duplicate constraint distribution '"
        + distribution.canonical_identity + "'"};
  }
  const auto& variable = variables_[distribution.variable];
  if (!distribution.value_weights.empty()) {
    if (distribution.value_weights.size() != variable.domain.size()) {
      throw std::invalid_argument{
          "constraint distribution weights do not match the domain"};
    }
    distributions_.push_back({
        std::move(distribution.canonical_identity),
        distribution.variable,
        std::move(distribution.value_weights),
        std::move(distribution.entries),
        std::move(distribution.guard)});
    return;
  }
  std::vector<std::size_t> matches(distribution.entries.size());
  std::uint64_t denominator{1};
  for (std::size_t entry_index = 0;
       entry_index < distribution.entries.size(); ++entry_index) {
    const auto& entry = distribution.entries[entry_index];
    // A zero weight is legal and gives its values no probability (IEEE
    // 1800-2017 18.5.4).
    if (entry.low.width() != variable.profile.width
        || entry.high.width() != variable.profile.width
        || !known(entry.low) || !known(entry.high)
        || compare(entry.low, entry.high, variable.profile.signed_value) > 0) {
      throw std::invalid_argument{
          "constraint distribution entry has an invalid range or weight"};
    }
    for (const auto& value : variable.domain) {
      if (known(value)
          && compare(value, entry.low, variable.profile.signed_value) >= 0
          && compare(value, entry.high, variable.profile.signed_value) <= 0) {
        ++matches[entry_index];
      }
    }
    if (entry.weight_kind
            == SystemVerilogConstraintDistributionWeight::AcrossRange
        && matches[entry_index] != 0U) {
      const auto divisor = static_cast<std::uint64_t>(matches[entry_index]);
      const auto common = std::gcd(denominator, divisor);
      if (denominator > std::numeric_limits<std::uint64_t>::max()
              / (divisor / common)) {
        throw std::overflow_error{
            "constraint distribution denominator overflows"};
      }
      denominator *= divisor / common;
    }
  }
  std::vector<std::uint64_t> weights(variable.domain.size());
  for (std::size_t entry_index = 0;
       entry_index < distribution.entries.size(); ++entry_index) {
    const auto& entry = distribution.entries[entry_index];
    if (matches[entry_index] == 0U) continue;
    const auto divisor = entry.weight_kind
            == SystemVerilogConstraintDistributionWeight::AcrossRange
        ? static_cast<std::uint64_t>(matches[entry_index]) : UINT64_C(1);
    const auto scale = denominator / divisor;
    if (entry.weight > std::numeric_limits<std::uint64_t>::max() / scale) {
      throw std::overflow_error{
          "constraint distribution weight normalization overflows"};
    }
    const auto contribution = entry.weight * scale;
    for (std::size_t value_index = 0;
         value_index < variable.domain.size(); ++value_index) {
      const auto& value = variable.domain[value_index];
      if (!known(value)
          || compare(value, entry.low, variable.profile.signed_value) < 0
          || compare(value, entry.high, variable.profile.signed_value) > 0) {
        continue;
      }
      if (contribution > std::numeric_limits<std::uint64_t>::max()
              - weights[value_index]) {
        throw std::overflow_error{
            "overlapping constraint distribution weights overflow"};
      }
      weights[value_index] += contribution;
    }
  }
  distributions_.push_back({
      std::move(distribution.canonical_identity),
      distribution.variable,
      std::move(weights),
      std::move(distribution.entries),
      std::move(distribution.guard)});
}

std::vector<SystemVerilogConstraintDistributionEntry>
SystemVerilogConstraintSolver::distribution_entries(
    const SystemVerilogConstraintVariableId variable) const {
  std::vector<SystemVerilogConstraintDistributionEntry> result;
  for (const auto& distribution : distributions_) {
    if (distribution.variable == variable) {
      result.insert(result.end(), distribution.entries.begin(),
          distribution.entries.end());
    }
  }
  return result;
}

std::span<const std::uint64_t>
SystemVerilogConstraintSolver::distribution_weights(
    const std::string_view canonical_identity) const {
  const auto found = std::ranges::find(
      distributions_, canonical_identity,
      &RetainedDistribution::canonical_identity);
  if (found == distributions_.end()) {
    throw std::out_of_range{
        "constraint distribution is not registered"};
  }
  return found->weights;
}

void SystemVerilogConstraintSolver::add_solve_before(
    const SystemVerilogConstraintVariableId earlier,
    const SystemVerilogConstraintVariableId later) {
  if (earlier >= variables_.size() || later >= variables_.size()
      || earlier == later) {
    throw std::invalid_argument{
        "solve-before requires two distinct registered variables"};
  }
  if (std::ranges::find(
          solve_before_, std::pair{earlier, later})
      != solve_before_.end()) {
    return;
  }
  std::vector<SystemVerilogConstraintVariableId> pending{later};
  std::vector<bool> visited(variables_.size());
  while (!pending.empty()) {
    const auto current = pending.back();
    pending.pop_back();
    if (current == earlier) {
      throw std::invalid_argument{
          "solve-before dependency cycle reaches '"
          + variables_[earlier].canonical_identity + "'"};
    }
    if (visited[current]) continue;
    visited[current] = true;
    for (const auto& edge : solve_before_) {
      if (edge.first == current) pending.push_back(edge.second);
    }
  }
  solve_before_.emplace_back(earlier, later);
}

std::vector<SystemVerilogConstraintVariableId>
SystemVerilogConstraintSolver::search_order() const {
  std::vector<std::vector<SystemVerilogConstraintVariableId>> outgoing(
      variables_.size());
  std::vector<std::size_t> indegree(variables_.size());
  for (const auto& [earlier, later] : solve_before_) {
    outgoing[earlier].push_back(later);
    ++indegree[later];
  }
  const auto less_identity = [&](const auto left, const auto right) {
    if (variables_[left].canonical_identity
        != variables_[right].canonical_identity) {
      return variables_[left].canonical_identity
          < variables_[right].canonical_identity;
    }
    return left < right;
  };
  std::vector<SystemVerilogConstraintVariableId> ready;
  for (std::size_t variable = 0; variable < variables_.size(); ++variable) {
    if (indegree[variable] == 0U) ready.push_back(variable);
  }
  std::ranges::sort(ready, less_identity);
  std::vector<SystemVerilogConstraintVariableId> result;
  result.reserve(variables_.size());
  while (!ready.empty()) {
    const auto selected = ready.front();
    ready.erase(ready.begin());
    result.push_back(selected);
    for (const auto later : outgoing[selected]) {
      if (--indegree[later] == 0U) {
        ready.push_back(later);
        std::ranges::sort(ready, less_identity);
      }
    }
  }
  if (result.size() != variables_.size()) {
    throw std::logic_error{"constraint solve-before graph is cyclic"};
  }
  return result;
}

SystemVerilogConstraintSolveResult
SystemVerilogConstraintSolver::solve(const std::uint64_t selection) const {
  const auto start = clock_();
  std::uint64_t search_steps{};
  std::uint64_t clause_evaluations{};
  std::vector<std::optional<PackedLogic4>> assigned_values(
      variables_.size());
  const SystemVerilogConstraintAssignment assignment{
      variables_, assigned_values};
  using State = SystemVerilogConstraintClauseState;
  struct Evaluation {
    State hard{State::Satisfied};
    std::vector<State> soft;
  };
  const auto evaluate = [&]() {
    Evaluation result;
    for (const auto& clause : clauses_) {
      ++clause_evaluations;
      const auto clause_state = clause.evaluate(assignment);
      if (clause.soft) {
        result.soft.push_back(clause_state);
        continue;
      }
      if (clause_state == State::Violated) {
        result.hard = clause_state;
        return result;
      }
      if (clause_state == State::Undetermined) {
        result.hard = clause_state;
      }
    }
    return result;
  };

  if (elapsed(limits_, clock_, start)) {
    return exhausted(
        SystemVerilogConstraintResource::ElapsedWork,
        search_steps,
        clause_evaluations);
  }
  if (variables_.empty()) {
    const auto evaluation = evaluate();
    if (evaluation.hard == SystemVerilogConstraintClauseState::Undetermined
        || std::ranges::find(
               evaluation.soft,
               SystemVerilogConstraintClauseState::Undetermined)
            != evaluation.soft.end()) {
      throw std::logic_error{
          "constraint clause remained undetermined for a complete assignment"};
    }
    return {
        evaluation.hard == SystemVerilogConstraintClauseState::Satisfied
            ? SystemVerilogConstraintSolveStatus::Satisfied
            : SystemVerilogConstraintSolveStatus::Unsatisfiable,
        SystemVerilogConstraintResource::None,
        {},
        search_steps,
        clause_evaluations};
  }

  // A variable's values in search order: drawn without replacement, each in
  // proportion to the product of its distribution weights. A guarded
  // distribution contributes only where its guard holds under the current
  // assignment.
  const auto guard_holds = [&](const RetainedDistribution& distribution) {
    if (!distribution.guard) return true;
    for (const auto& node : distribution.guard->nodes) {
      if (node.operation == SystemVerilogConstraintExpressionOperator::Variable
          && (node.variable >= assigned_values.size()
              || !assigned_values[node.variable])) {
        return false;
      }
    }
    const auto value = evaluate_systemverilog_constraint_expression(
        *distribution.guard, assignment);
    return value.width() == 1U && value.get(0) == Logic4::one;
  };
  const auto value_order = [&](const std::size_t variable,
                               const bool guarded) {
    std::vector<std::size_t> order;
    std::vector<std::uint64_t> weights(variables_[variable].domain.size(), 1);
    bool weighted{};
    for (const auto& distribution : distributions_) {
      if (distribution.variable != variable) continue;
      if (distribution.guard && (!guarded || !guard_holds(distribution))) {
        continue;
      }
      weighted = true;
      for (std::size_t index = 0; index < weights.size(); ++index) {
        if (weights[index] != 0 && distribution.weights[index]
            > std::numeric_limits<std::uint64_t>::max() / weights[index]) {
          throw std::overflow_error{
              "composed constraint distribution weights overflow"};
        }
        weights[index] *= distribution.weights[index];
      }
    }
    if (!weighted) {
      order.resize(weights.size());
      std::iota(order.begin(), order.end(), 0U);
      return order;
    }
    // A Fenwick tree over the weights finds each draw in logarithmic time.
    const auto count = weights.size();
    std::vector<std::uint64_t> tree(count + 1U);
    std::uint64_t total{};
    std::size_t remaining{};
    for (std::size_t index = 0; index < count; ++index) {
      if (weights[index] == 0) continue;
      if (weights[index] > std::numeric_limits<std::uint64_t>::max() - total) {
        throw std::overflow_error{
            "constraint distribution total weight overflows"};
      }
      total += weights[index];
      ++remaining;
      for (auto node = index + 1U; node <= count; node += node & (~node + 1U)) {
        tree[node] += weights[index];
      }
    }
    std::size_t top = 1U;
    while (top * 2U <= count) top *= 2U;
    // Each variable's value order follows from the call's stream and the
    // variable's place in the solve, never from its canonical text, so a
    // declaration elsewhere leaves it (IEEE 1800-2023 18.14.1).
    auto state = mixed(selection
        ^ mixed(static_cast<std::uint64_t>(variable)
            + UINT64_C(0x9e3779b97f4a7c15)));
    order.reserve(remaining);
    for (; remaining > 0U; --remaining) {
      auto target = state % total;
      std::size_t position{};
      for (auto step = top; step > 0U; step /= 2U) {
        if (position + step <= count && tree[position + step] <= target) {
          position += step;
          target -= tree[position];
        }
      }
      order.push_back(position);
      const auto weight = weights[position];
      total -= weight;
      weights[position] = 0;
      for (auto node = position + 1U; node <= count;
           node += node & (~node + 1U)) {
        tree[node] -= weight;
      }
      state = mixed(state + UINT64_C(0x9e3779b97f4a7c15));
    }
    return order;
  };
  std::vector<std::vector<std::size_t>> domain_order(variables_.size());
  std::vector<bool> guarded_variable(variables_.size());
  for (std::size_t variable = 0; variable < variables_.size(); ++variable) {
    domain_order[variable] = value_order(variable, false);
  }
  for (const auto& distribution : distributions_) {
    if (distribution.guard && distribution.variable < variables_.size()) {
      guarded_variable[distribution.variable] = true;
    }
  }
  // Assigning a variable can change only the clauses that read it; a clause
  // with no recorded variables is checked at every step.
  std::vector<std::vector<std::size_t>> clauses_of(variables_.size());
  std::vector<std::size_t> unbound_clauses;
  for (std::size_t index = 0; index < clauses_.size(); ++index) {
    const auto& clause = clauses_[index];
    if (clause.variables.empty()) {
      unbound_clauses.push_back(index);
      continue;
    }
    for (const auto variable : clause.variables) {
      if (variable < variables_.size()
          && (clauses_of[variable].empty()
              || clauses_of[variable].back() != index)) {
        clauses_of[variable].push_back(index);
      }
    }
  }
  // The values a variable may take: a hard clause of that variable alone
  // rejects the others before the search. The search visits the remaining
  // values in the same order, so it finds the same assignment.
  auto candidates = std::move(domain_order);
  for (const auto& clause : clauses_) {
    if (clause.soft || clause.variables.empty()
        || clause.variables.front() >= variables_.size()
        || !std::ranges::all_of(clause.variables, [&](const auto variable) {
             return variable == clause.variables.front();
           })) {
      continue;
    }
    const auto variable = clause.variables.front();
    std::erase_if(candidates[variable], [&](const std::size_t index) {
      assigned_values[variable] = variables_[variable].domain[index];
      ++clause_evaluations;
      const bool rejected = clause.evaluate(assignment) == State::Violated;
      assigned_values[variable].reset();
      return rejected;
    });
  }
  // A variable left one value, or none, is assigned first; that changes no other
  // variable's order, so the search finds the same assignment.
  auto variable_order = search_order();
  std::ranges::stable_partition(variable_order, [&](const auto variable) {
    return candidates[variable].size() <= 1U;
  });
  // A variable with a guarded distribution follows the guard's variables,
  // so its weights are known when it is assigned.
  for (const auto& distribution : distributions_) {
    if (!distribution.guard) continue;
    const auto variable = distribution.variable;
    auto position = std::ranges::find(variable_order, variable);
    if (position == variable_order.end()) continue;
    std::ptrdiff_t last = -1;
    for (const auto& node : distribution.guard->nodes) {
      if (node.operation != SystemVerilogConstraintExpressionOperator::Variable) {
        continue;
      }
      const auto guard_position = std::ranges::find(
          variable_order, node.variable);
      last = std::max(last, std::distance(
          variable_order.begin(), guard_position));
    }
    const auto index = std::distance(variable_order.begin(), position);
    if (last > index) {
      variable_order.erase(position);
      variable_order.insert(variable_order.begin() + last, variable);
    }
  }
  // A variable read by several terms of a hard clause over a sum (`a.sum()
  // with (int'(item == v)) == 3`) is assigned before the terms' own
  // variables, so the sum's bounds narrow as each term is assigned and
  // decide the clause early (IEEE 1800-2023 18.5, 7.12.3).
  {
    std::vector<bool> ordered(variables_.size());
    for (const auto& [earlier, later] : solve_before_) {
      ordered[earlier] = true;
      ordered[later] = true;
    }
    // Promotions apply from the most-read variable down; each moves its
    // variable ahead of the variables read once by its clause's terms.
    struct Promotion {
      std::size_t reads{};
      std::size_t clause{};
      SystemVerilogConstraintVariableId variable{};
    };
    std::vector<Promotion> promotions;
    std::vector<std::vector<std::size_t>> reads_of(clauses_.size());
    for (std::size_t index = 0; index < clauses_.size(); ++index) {
      const auto& clause = clauses_[index];
      if (clause.soft || !clause.expression || clause.variables.size() < 3U
          || std::ranges::none_of(clause.expression->nodes,
                 [](const auto& node) {
                   return node.operation
                       == SystemVerilogConstraintExpressionOperator::Add;
                 })) {
        continue;
      }
      // The reads within the sum's terms; a variable node may be shared,
      // so each operand edge is one read.
      auto& reads = reads_of[index];
      reads.assign(variables_.size(), 0U);
      const auto& nodes = clause.expression->nodes;
      std::vector<bool> in_sum(nodes.size());
      for (auto id = nodes.size(); id-- > 0U;) {
        const bool summed = in_sum[id]
            || nodes[id].operation
                == SystemVerilogConstraintExpressionOperator::Add;
        if (!summed) continue;
        for (const auto operand : nodes[id].operands) {
          if (operand >= nodes.size()) continue;
          in_sum[operand] = true;
          if (nodes[operand].operation
                  == SystemVerilogConstraintExpressionOperator::Variable
              && nodes[operand].variable < variables_.size()) {
            ++reads[nodes[operand].variable];
          }
        }
      }
      for (const auto shared : clause.variables) {
        if (shared < variables_.size() && reads[shared] >= 2U
            && !ordered[shared] && !guarded_variable[shared]) {
          promotions.push_back({reads[shared], index, shared});
        }
      }
    }
    std::ranges::stable_sort(promotions, std::ranges::greater{},
        &Promotion::reads);
    std::vector<bool> promoted(variables_.size());
    for (const auto& [count, index, shared] : promotions) {
      if (promoted[shared]) continue;
      promoted[shared] = true;
      const auto position = std::ranges::find(variable_order, shared);
      auto first = position;
      for (const auto variable : clauses_[index].variables) {
        if (variable >= variables_.size()
            || reads_of[index][variable] != 1U || ordered[variable]) {
          continue;
        }
        first = std::min(first, std::ranges::find(variable_order, variable));
      }
      if (position != variable_order.end() && first < position) {
        std::rotate(first, position, position + 1);
      }
    }
  }
  // A variable whose domain is a sample of a wide range (a free `int`) is
  // assigned after the other variables of a hard equality it shares, so
  // the equality is solved for it (`synthesize` below) instead of
  // searched; solve-before order is kept (IEEE 1800-2023 18.5, 18.5.9).
  {
    std::vector<bool> ordered(variables_.size());
    for (const auto& [earlier, later] : solve_before_) {
      ordered[earlier] = true;
      ordered[later] = true;
    }
    const auto sampled = [&](const SystemVerilogConstraintVariableId variable) {
      return candidates[variable].size() > 1U
          && variables_[variable].extent
              == SystemVerilogConstraintDomainExtent::Sampled;
    };
    for (const auto& clause : clauses_) {
      if (clause.soft || !clause.expression
          || clause.expression->root >= clause.expression->nodes.size()
          || clause.expression->nodes[clause.expression->root].operation
              != SystemVerilogConstraintExpressionOperator::Equal) {
        continue;
      }
      std::optional<SystemVerilogConstraintVariableId> wide;
      bool partnered{};
      bool single = true;
      for (const auto variable : clause.variables) {
        if (variable >= variables_.size()) continue;
        if (!sampled(variable)) {
          partnered = true;
        } else if (!wide || *wide == variable) {
          wide = variable;
        } else {
          single = false;
        }
      }
      if (!wide || !partnered || !single || ordered[*wide]
          || guarded_variable[*wide]) {
        continue;
      }
      const auto position = std::ranges::find(variable_order, *wide);
      std::ptrdiff_t last = -1;
      for (const auto variable : clause.variables) {
        if (variable >= variables_.size() || variable == *wide) continue;
        const auto partner = std::ranges::find(variable_order, variable);
        last = std::max(last,
            std::distance(variable_order.begin(), partner));
      }
      const auto index = std::distance(variable_order.begin(), position);
      if (position != variable_order.end() && last > index) {
        variable_order.erase(position);
        variable_order.insert(variable_order.begin() + last, *wide);
      }
    }
  }
  // The values a guarded variable may take, for reordering during search.
  std::vector<std::vector<bool>> allowed(variables_.size());
  for (std::size_t variable = 0; variable < variables_.size(); ++variable) {
    if (!guarded_variable[variable]) continue;
    allowed[variable].assign(variables_[variable].domain.size(), false);
    for (const auto index : candidates[variable]) {
      allowed[variable][index] = true;
    }
  }

  // Clauses the search enforces: every hard clause, and the soft clauses
  // already found satisfiable together with them.
  std::vector<bool> enforced(clauses_.size());
  for (std::size_t index = 0; index < clauses_.size(); ++index) {
    enforced[index] = !clauses_[index].soft;
  }
  // Values solved for a variable beyond its domain; candidate index
  // `domain.size() + k` names the k-th.
  std::vector<std::vector<PackedLogic4>> synthesized(variables_.size());
  // The numbers its domain and those values hold, once one was solved.
  std::vector<std::unordered_set<std::uint64_t>> known_words(variables_.size());
  const auto value_at = [&](const std::size_t variable,
                            const std::size_t index) -> const PackedLogic4& {
    const auto& domain = variables_[variable].domain;
    return index < domain.size()
        ? domain[index]
        : synthesized[variable][index - domain.size()];
  };
  // The antecedent and the consequent of the implication `node` is, if any.
  // (An operand precedes its operation in the graph.)
  using Graph = SystemVerilogConstraintExpression;
  const auto implication = [](const Graph& graph, const std::size_t id)
      -> std::optional<std::pair<std::size_t, std::size_t>> {
    const auto& node = graph.nodes[id];
    if (node.operation != SystemVerilogConstraintExpressionOperator::LogicalOr
        || node.operands.size() != 2U || node.operands[0] >= id
        || node.operands[1] >= id) {
      return std::nullopt;
    }
    const auto& inverted = graph.nodes[node.operands[0]];
    if (inverted.operation
            != SystemVerilogConstraintExpressionOperator::LogicalNot
        || inverted.operands.size() != 1U) {
      return std::nullopt;
    }
    return std::pair{inverted.operands.front(), node.operands[1]};
  };
  // A hard `lhs == rhs` clause left with one open variable, affine in it
  // with slope +-1 (sums, differences), is solved for that variable: a
  // sampled domain rarely holds the solution (IEEE 1800-2023 18.5).
  const auto synthesize = [&](const SystemVerilogConstraintClause& clause,
                              const std::size_t unit) -> bool {
    if (!clause.expression || clause.soft || guarded_variable[unit]
        || variables_[unit].extent
            != SystemVerilogConstraintDomainExtent::Sampled) {
      return false;
    }
    const auto& graph = *clause.expression;
    const auto unit_width = variables_[unit].profile.width;
    if (unit_width == 0U || unit_width > 64U
        || graph.root >= graph.nodes.size()) {
      return false;
    }
    // An implication whose antecedent already holds constrains by its
    // consequent (`a -> x % 16 == 0`, IEEE 1800-2017 18.5.6).
    auto root_id = graph.root;
    while (const auto implied = implication(graph, root_id)) {
      auto antecedent = graph;
      antecedent.root = implied->first;
      // An antecedent reading an open variable is not yet decided.
      ++clause_evaluations;
      const auto holds = evaluate_systemverilog_constraint_expression_partially(
          antecedent, assignment);
      if (holds.is_logic9() || holds.width() == 0U || holds.width() > 64U
          || holds.low_word().bval != 0U || holds.low_word().aval == 0U) {
        return false;
      }
      root_id = implied->second;
    }
    const auto& root = graph.nodes[root_id];
    if (root.operation != SystemVerilogConstraintExpressionOperator::Equal
        || root.operands.size() != 2U) {
      return false;
    }
    const auto width = graph.nodes[root.operands[0]].profile.width;
    if (width == 0U || width > 64U
        || graph.nodes[root.operands[1]].profile.width != width) {
      return false;
    }
    const auto mask = width == 64U ? ~std::uint64_t{}
                                   : (std::uint64_t{1} << width) - 1U;
    const auto difference = [&](const std::uint64_t at)
        -> std::optional<std::uint64_t> {
      assigned_values[unit] = PackedLogic4::from_aval_bval(unit_width, at, 0U);
      std::array<std::uint64_t, 2U> side{};
      for (std::size_t operand = 0; operand < 2U; ++operand) {
        auto sub = graph;
        sub.root = root.operands[operand];
        ++clause_evaluations;
        const auto value =
            evaluate_systemverilog_constraint_expression_partially(
                sub, assignment);
        if (value.is_logic9() || value.width() == 0U || value.width() > 64U
            || value.low_word().bval != 0U) {
          return std::nullopt;
        }
        side[operand] = value.low_word().aval;
      }
      return (side[0] - side[1]) & mask;
    };
    const auto at_zero = difference(0U);
    const auto at_one = difference(1U);
    assigned_values[unit].reset();
    if (!at_zero || !at_one) return false;
    const auto slope = (*at_one - *at_zero) & mask;
    std::uint64_t solution{};
    if (slope == 1U) {
      solution = (std::uint64_t{} - *at_zero) & mask;
    } else if (slope == mask) {
      solution = *at_zero;
    } else {
      return false;
    }
    if (unit_width < 64U) solution &= (std::uint64_t{1} << unit_width) - 1U;
    auto value = PackedLogic4::from_aval_bval(unit_width, solution, 0U);
    assigned_values[unit] = value;
    ++clause_evaluations;
    const bool satisfied = clause.evaluate(assignment) == State::Satisfied;
    assigned_values[unit].reset();
    if (!satisfied) return false;
    if (known_words[unit].empty()) {
      for (const auto& known : variables_[unit].domain) {
        if (!known.is_logic9() && known.width() <= 64U
            && known.low_word().bval == 0U) {
          known_words[unit].insert(known.low_word().aval);
        }
      }
    }
    if (!known_words[unit].insert(solution).second) return true;
    synthesized[unit].push_back(std::move(value));
    candidates[unit].insert(candidates[unit].begin(),
        variables_[unit].domain.size() + synthesized[unit].size() - 1U);
    return true;
  };
  // A clause left with one unassigned variable must allow one of its
  // values; otherwise no completion of the assignment satisfies it.
  constexpr std::size_t forward_check_values = 4096U;
  // The candidates of a variable with many, by ascending number. (Those of
  // a variable with a guarded distribution change during the search.)
  struct Ascending {
    std::vector<__int128> numbers;
    std::vector<std::size_t> indices;
  };
  std::vector<std::optional<Ascending>> ascending(variables_.size());
  const auto ascending_of = [&](const std::size_t variable)
      -> const Ascending* {
    if (guarded_variable[variable]) return nullptr;
    if (!ascending[variable]) {
      auto& result = ascending[variable].emplace();
      const auto& profile = variables_[variable].profile;
      std::vector<std::pair<__int128, std::size_t>> pairs;
      for (const auto index : candidates[variable]) {
        const std::array one{value_at(variable, index)};
        const auto number
            = systemverilog_constraint_value_interval(one, profile);
        if (!number) {
          pairs.clear();
          break;
        }
        pairs.emplace_back(number->low, index);
      }
      std::ranges::sort(pairs);
      for (const auto& [number, index] : pairs) {
        result.numbers.push_back(number);
        result.indices.push_back(index);
      }
    }
    return ascending[variable]->numbers.empty() ? nullptr
                                                : &*ascending[variable];
  };
  // Tells `accept` the candidates of the open variable `variable` that
  // satisfy `clause`, until it returns false. Nothing when the clause's
  // ranges leave more than `budget` steps to look at.
  const auto satisfying = [&](const SystemVerilogConstraintClause& clause,
                              const std::size_t variable,
                              std::size_t budget, const auto& accept) -> bool {
    const auto* const sorted
        = clause.expression ? ascending_of(variable) : nullptr;
    if (sorted == nullptr) return false;
    visit_systemverilog_constraint_candidates(*clause.expression, assignment,
        variable, sorted->numbers,
        [&](const std::size_t first, const std::size_t last,
            const bool holds) {
          if (budget == 0U) return false;
          --budget;
          for (auto at = first; at < last; ++at) {
            const auto index = sorted->indices[at];
            if (!holds) {
              assigned_values[variable] = value_at(variable, index);
              ++clause_evaluations;
              const bool violated
                  = clause.evaluate(assignment) == State::Violated;
              assigned_values[variable].reset();
              if (violated) continue;
            }
            if (!accept(index)) return false;
          }
          return true;
        });
    return budget != 0U;
  };
  // A variable whose candidates the search itself adds to or reorders: a
  // rejection that reads them follows from every value connected with it.
  auto changing = guarded_variable;
  for (const auto& clause : clauses_) {
    if (clause.soft || !clause.expression
        || clause.expression->root >= clause.expression->nodes.size()) {
      continue;
    }
    // Only an equality is solved (`synthesize`).
    std::size_t root = clause.expression->root;
    while (const auto implied = implication(*clause.expression, root)) {
      root = implied->second;
    }
    if (clause.expression->nodes[root].operation
        != SystemVerilogConstraintExpressionOperator::Equal) {
      continue;
    }
    for (const auto variable : clause.variables) {
      if (variable < variables_.size()
          && variables_[variable].extent
              == SystemVerilogConstraintDomainExtent::Sampled) {
        changing[variable] = true;
      }
    }
  }
  const auto supported = [&](const SystemVerilogConstraintClause& clause) {
    std::optional<SystemVerilogConstraintVariableId> open;
    for (const auto variable : clause.variables) {
      if (variable >= variables_.size() || assigned_values[variable]) {
        continue;
      }
      if (open && *open != variable) return true;
      open = variable;
    }
    if (!open) return true;
    bool allowed_value{};
    // Whether the ranges of the clause tell if it allows a candidate.
    const auto decided = [&](const std::size_t budget) {
      assigned_values[*open].reset();
      return satisfying(clause, *open, budget,
                 [&](const std::size_t) {
                   allowed_value = true;
                   return false;
                 })
          || allowed_value;
    };
    if (candidates[*open].size() > forward_check_values) {
      return synthesize(clause, *open) || !decided(forward_check_values)
          || allowed_value;
    }
    bool found{};
    std::size_t tried{};
    for (const auto index : candidates[*open]) {
      // Usually one of the first is allowed, or the ranges soon tell that
      // none is.
      if (tried++ == 16U && !changing[*open]
          && decided(candidates[*open].size() / 16U + 2U)) {
        found = allowed_value;
        break;
      }
      assigned_values[*open] = value_at(*open, index);
      ++clause_evaluations;
      if (clause.evaluate(assignment) != State::Violated) {
        found = true;
        break;
      }
    }
    assigned_values[*open].reset();
    return found || synthesize(clause, *open);
  };
  // Why the values tried at one depth of the search were rejected: the
  // clauses whose assigned variables decide it; or every variable connected
  // with the depth's, or every one assigned.
  struct Reason {
    std::vector<std::size_t> clauses;
    bool connected{};
    bool all{};
    void add(const std::size_t clause) {
      const auto at = std::ranges::lower_bound(clauses, clause);
      if (at == clauses.end() || *at != clause) clauses.insert(at, clause);
    }
  };
  std::vector<Reason> reasons(variables_.size());
  const auto blame = [&](Reason& reason, const std::size_t index) {
    if (std::ranges::any_of(clauses_[index].variables, [&](const auto variable) {
          return variable >= variables_.size() || changing[variable];
        })) {
      reason.connected = true;
    } else {
      reason.add(index);
    }
  };
  const auto violated_after = [&](const SystemVerilogConstraintVariableId
                                      assigned, Reason& reason) {
    for (const auto index : unbound_clauses) {
      if (!enforced[index]) continue;
      ++clause_evaluations;
      if (clauses_[index].evaluate(assignment) == State::Violated) {
        reason.all = true;
        return true;
      }
    }
    for (const auto index : clauses_of[assigned]) {
      if (!enforced[index]) continue;
      const auto& clause = clauses_[index];
      ++clause_evaluations;
      const auto state = clause.evaluate(assignment);
      if (state == State::Violated
          || (state == State::Undetermined && !supported(clause))) {
        blame(reason, index);
        return true;
      }
    }
    return false;
  };
  // The domain indices of `variable` that satisfy every enforced clause it
  // alone leaves open, when it has many candidates; empty when no clause
  // says. The search skips the others and visits the rest in order.
  const auto permitted_by = [&](const std::size_t variable,
                                Reason& reason) {
    std::vector<bool> result;
    if (candidates[variable].size() <= forward_check_values) return result;
    for (const auto at : clauses_of[variable]) {
      const auto& clause = clauses_[at];
      if (!enforced[at]
          || std::ranges::any_of(clause.variables, [&](const auto other) {
               return other != variable && other < variables_.size()
                   && !assigned_values[other];
             })) {
        continue;
      }
      std::vector<bool> allows(variables_[variable].domain.size());
      if (!satisfying(clause, variable, forward_check_values,
              [&](const std::size_t index) {
                if (index < allows.size()) allows[index] = true;
                return true;
              })) {
        continue;
      }
      blame(reason, at);
      if (result.empty()) {
        result = std::move(allows);
      } else {
        for (std::size_t index = 0; index < result.size(); ++index) {
          result[index] = result[index] && allows[index];
        }
      }
    }
    return result;
  };
  // Drops the values of each completely listed variable that a hard clause
  // rejects whatever the clause's open variables are; one left a single
  // value is no longer open. The others keep their order, so the search
  // finds the same assignment.
  const auto narrow = [&] {
    const auto settle = [&] {
      bool settled{};
      for (std::size_t variable = 0; variable < variables_.size(); ++variable) {
        if (!assigned_values[variable] && candidates[variable].size() == 1U
            && !changing[variable]) {
          assigned_values[variable]
              = value_at(variable, candidates[variable].front());
          settled = true;
        }
      }
      return settled;
    };
    for (auto& value : assigned_values) value.reset();
    (void)settle();
    do {
      for (const auto& clause : clauses_) {
        if (clause.soft) continue;
        for (const auto variable : clause.variables) {
          if (variable >= variables_.size() || assigned_values[variable]
              || variables_[variable].extent
                  != SystemVerilogConstraintDomainExtent::Complete) {
            continue;
          }
          std::vector<bool> allows(variables_[variable].domain.size());
          if (satisfying(clause, variable, forward_check_values,
                  [&](const std::size_t index) {
                    allows[index] = true;
                    return true;
                  })
              && std::erase_if(candidates[variable],
                     [&](const std::size_t index) { return !allows[index]; })
                  != 0U) {
            ascending[variable].reset();
          }
        }
      }
    } while (settle());
    for (auto& value : assigned_values) value.reset();
  };
  bool narrowed{};
  constexpr std::uint64_t long_search = 65536U;
  const auto prepared = clause_evaluations;
  std::vector<std::size_t> depth_of(variables_.size());
  for (std::size_t depth = 0; depth < variable_order.size(); ++depth) {
    depth_of[variable_order[depth]] = depth;
  }
  // The depth before each one whose variable is connected with its own by
  // clauses and the guards of distributions, directly or through others: no
  // other value bears on it. (A clause that names no variable may read any.)
  std::vector<std::optional<std::size_t>> connected_before(variables_.size());
  {
    std::vector<std::size_t> root(variables_.size());
    std::iota(root.begin(), root.end(), 0U);
    const auto root_of = [&](std::size_t variable) {
      while (root[variable] != variable) {
        root[variable] = root[root[variable]];
        variable = root[variable];
      }
      return variable;
    };
    const auto join = [&](const std::size_t left, const std::size_t right) {
      if (left < root.size() && right < root.size()) {
        root[root_of(left)] = root_of(right);
      }
    };
    for (const auto& clause : clauses_) {
      for (const auto variable : clause.variables) {
        join(clause.variables.front(), variable);
      }
    }
    for (const auto& distribution : distributions_) {
      if (!distribution.guard) continue;
      for (const auto& node : distribution.guard->nodes) {
        if (node.operation
            == SystemVerilogConstraintExpressionOperator::Variable) {
          join(distribution.variable, node.variable);
        }
      }
    }
    std::vector<std::optional<std::size_t>> last(variables_.size());
    for (std::size_t depth = 0; depth < variable_order.size(); ++depth) {
      auto& before = last[unbound_clauses.empty()
              ? root_of(variable_order[depth]) : 0U];
      connected_before[depth] = before;
      before = depth;
    }
  }
  // The latest depth before `depth` whose value `reason` follows from.
  const auto latest_of = [&](const Reason& reason, const std::size_t depth)
      -> std::optional<std::size_t> {
    if (depth == 0U) return std::nullopt;
    if (reason.all) return depth - 1U;
    auto latest = reason.connected ? connected_before[depth] : std::nullopt;
    for (const auto index : reason.clauses) {
      for (const auto variable : clauses_[index].variables) {
        if (depth_of[variable] < depth) {
          latest = std::max(latest.value_or(0U), depth_of[variable]);
        }
      }
    }
    return latest;
  };
  enum class Outcome : std::uint8_t { Found, Unsatisfiable, Exhausted };
  auto exhausted_resource = SystemVerilogConstraintResource::None;
  // The first assignment, in search order, meeting every enforced clause.
  const auto search = [&]() -> Outcome {
    for (auto& value : assigned_values) value.reset();
    std::vector<std::size_t> next_index(variables_.size());
    // Per depth, the domain indices worth trying; empty when all are.
    std::vector<std::vector<bool>> permitted(variables_.size());
    std::size_t depth{};
    while (true) {
      if (elapsed(limits_, clock_, start)) {
        exhausted_resource = SystemVerilogConstraintResource::ElapsedWork;
        return Outcome::Exhausted;
      }
      // A search that proves long starts again on the narrowed values.
      if (!narrowed && clause_evaluations - prepared > long_search) {
        narrowed = true;
        narrow();
        std::ranges::fill(next_index, 0U);
        depth = 0U;
      }
      const auto variable = variable_order[depth];
      if (next_index[depth] == 0U) {
        reasons[depth] = { };
        reasons[depth].connected = changing[variable];
      }
      if (next_index[depth] == 0U && guarded_variable[variable]) {
        auto order = value_order(variable, true);
        std::erase_if(order, [&](const std::size_t index) {
          return !allowed[variable][index];
        });
        candidates[variable] = std::move(order);
      }
      if (next_index[depth] == 0U) {
        permitted[depth] = permitted_by(variable, reasons[depth]);
      }
      if (!permitted[depth].empty()) {
        while (next_index[depth] < candidates[variable].size()) {
          const auto index = candidates[variable][next_index[depth]];
          if (index >= permitted[depth].size() || permitted[depth][index]) break;
          ++next_index[depth];
        }
      }
      if (next_index[depth] >= candidates[variable].size()) {
        // Another value of a variable no rejection follows from would fail
        // the same way: back to the latest one that a rejection does.
        const auto failed = std::move(reasons[depth]);
        const auto latest = latest_of(failed, depth);
        for (auto at = latest ? *latest + 1U : 0U; at <= depth; ++at) {
          next_index[at] = 0U;
          assigned_values[variable_order[at]].reset();
        }
        if (!latest) return Outcome::Unsatisfiable;
        depth = *latest;
        reasons[depth].connected |= failed.connected;
        reasons[depth].all |= failed.all;
        for (const auto index : failed.clauses) reasons[depth].add(index);
        continue;
      }
      if (search_steps >= limits_.maximum_search_steps) {
        exhausted_resource = SystemVerilogConstraintResource::SearchSteps;
        return Outcome::Exhausted;
      }
      assigned_values[variable] = value_at(
          variable, candidates[variable][next_index[depth]++]);
      ++search_steps;
      if (violated_after(variable, reasons[depth])) continue;
      if (depth + 1U < variables_.size()) {
        ++depth;
        continue;
      }
      bool satisfied = true;
      for (std::size_t index = 0; index < clauses_.size(); ++index) {
        ++clause_evaluations;
        const auto state = clauses_[index].evaluate(assignment);
        if (state == State::Undetermined) {
          throw std::logic_error{
              "constraint clause remained undetermined for a complete "
              "assignment"};
        }
        if (enforced[index] && state == State::Violated) satisfied = false;
      }
      if (satisfied) return Outcome::Found;
      reasons[depth].all = true;
    }
  };
  const auto retain_values = [&]() {
    std::vector<PackedLogic4> values;
    values.reserve(assigned_values.size());
    for (const auto& value : assigned_values) values.push_back(*value);
    return values;
  };
  const auto finish = [&](const Outcome outcome,
                          std::vector<PackedLogic4> values)
      -> SystemVerilogConstraintSolveResult {
    if (outcome == Outcome::Exhausted) {
      return exhausted(exhausted_resource, search_steps, clause_evaluations);
    }
    return {
        outcome == Outcome::Found
            ? SystemVerilogConstraintSolveStatus::Satisfied
            : SystemVerilogConstraintSolveStatus::Unsatisfiable,
        SystemVerilogConstraintResource::None,
        std::move(values),
        search_steps,
        clause_evaluations};
  };
  auto outcome = search();
  if (outcome != Outcome::Found) return finish(outcome, {});
  auto best = retain_values();
  // Soft constraints are met in priority order, the later declared first
  // (IEEE 1800-2017 18.5.14.1): each joins the enforced set when the
  // set stays satisfiable. The first assignment meeting the final set is
  // the first one meeting the most preferred soft constraints.
  for (std::size_t offset = 0; offset < clauses_.size(); ++offset) {
    const auto index = clauses_.size() - offset - 1U;
    if (!clauses_[index].soft) continue;
    for (std::size_t variable = 0; variable < variables_.size(); ++variable) {
      assigned_values[variable] = best[variable];
    }
    ++clause_evaluations;
    if (clauses_[index].evaluate(assignment) == State::Satisfied) {
      enforced[index] = true;
      continue;
    }
    enforced[index] = true;
    outcome = search();
    if (outcome == Outcome::Found) {
      best = retain_values();
    } else if (outcome == Outcome::Unsatisfiable) {
      enforced[index] = false;
    } else {
      return finish(outcome, {});
    }
  }
  return finish(Outcome::Found, std::move(best));
}

}  // namespace fsim::runtime
