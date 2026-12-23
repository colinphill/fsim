// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "fsim/runtime/constraint_solver.hpp"

#include <functional>
#include <map>
#include <optional>
#include <span>
#include <utility>
#include <vector>

namespace fsim::runtime {

/// The part of `expression` its root reads, with every operand converted to
/// the type its operator evaluates it in (IEEE 1800-2023 11.6.1, 11.8), so
/// that no reader asks for a width or a sign again. An operator over
/// constants is its value, and a conditional with a known condition its
/// chosen operand; settling again after a variable became a constant
/// evaluates what depended on it.
[[nodiscard]] SystemVerilogConstraintExpression
settled_systemverilog_constraint_expression(
    const SystemVerilogConstraintExpression& expression);

/// Keeps the nodes the root reads, each operand before its users, with the
/// root last.
void sort_systemverilog_constraint_nodes(
    SystemVerilogConstraintExpression& expression);

/// Splits `ascending`, the values the unassigned `variable` may take in its
/// own order, into runs the predicate's ranges decide, the other variables
/// holding `assignment`. `visit(first, last, holds)` gets each run
/// [first, last) in ascending order: `holds` when every value of it
/// satisfies the predicate, a single value the ranges do not decide
/// otherwise; an excluded run comes as an empty one. It returns false to
/// stop.
void visit_systemverilog_constraint_candidates(
    const SystemVerilogConstraintExpression& expression,
    const SystemVerilogConstraintAssignment& assignment,
    SystemVerilogConstraintVariableId variable,
    std::span<const __int128> ascending,
    const std::function<bool(std::size_t, std::size_t, bool)>& visit);

/// The inclusive range of values a variable can take, read by its own
/// signedness.
struct SystemVerilogConstraintValueInterval {
  __int128 low{};
  __int128 high{};
  friend bool operator==(const SystemVerilogConstraintValueInterval&,
      const SystemVerilogConstraintValueInterval&) = default;
};
using SystemVerilogConstraintValueIntervals
    = std::map<SystemVerilogConstraintVariableId,
        SystemVerilogConstraintValueInterval>;

/// The interval spanning `domain`'s values, when each is a known value of
/// 1 to 64 bits.
[[nodiscard]] std::optional<SystemVerilogConstraintValueInterval>
systemverilog_constraint_value_interval(
    std::span<const PackedLogic4> domain,
    const SystemVerilogConstraintVariableProfile& profile);

/// The least and greatest values of a non-empty domain in the order of a
/// variable of that signedness.
[[nodiscard]] std::pair<PackedLogic4, PackedLogic4>
systemverilog_constraint_domain_bounds(
    std::span<const PackedLogic4> domain, bool signed_value);

/// The candidate values of a randomized variable, in ascending order.
struct SystemVerilogConstraintDomain {
  std::vector<PackedLogic4> values;
  SystemVerilogConstraintDomainExtent extent{
      SystemVerilogConstraintDomainExtent::Complete};
};

/// The implicit uniform distribution of a randomized variable over its
/// non-empty domain; `sampled` when nothing but that distribution weights a
/// domain of extent Sampled (IEEE 1800-2023 18.5.10).
[[nodiscard]] SystemVerilogConstraintDistribution
systemverilog_constraint_implicit_uniform_distribution(std::string identity,
    SystemVerilogConstraintVariableId variable,
    std::span<const PackedLogic4> domain,
    const SystemVerilogConstraintVariableProfile& profile, bool sampled);

/// Candidate values for a variable wider than 64 bits. An unsigned variable
/// whose hard comparisons with constants bound it below 2^64 draws from that
/// bounded domain; otherwise it draws from the constants its clauses compare
/// it equal to and from uniform samples (IEEE 1800-2017 18.5).
[[nodiscard]] SystemVerilogConstraintDomain
systemverilog_constraint_wide_variable_domain(
    std::span<const SystemVerilogConstraintClause> clauses,
    SystemVerilogConstraintVariableId variable,
    const SystemVerilogConstraintVariableProfile& profile,
    const std::function<std::uint64_t()>& random,
    const std::map<SystemVerilogConstraintVariableId, PackedLogic4>& fixed
    = {});

/// `clauses` with each variable in `fixed` other than `variable` read as the
/// constant it holds (IEEE 1800-2017 18.3).
[[nodiscard]] std::vector<SystemVerilogConstraintClause> clauses_with_fixed(
    std::span<const SystemVerilogConstraintClause> clauses,
    SystemVerilogConstraintVariableId variable,
    const std::map<SystemVerilogConstraintVariableId, PackedLogic4>& fixed);

/// The bounded domain of a 1- to 64-bit `variable`. The hard clauses'
/// comparisons with constants bound it; within those bounds it holds every
/// value when there are at most 4096, otherwise each range's ends and a
/// uniform sample drawn with `random`, and likewise the values each soft
/// clause prefers. It is empty when the hard clauses exclude every value. It
/// is computed reading each variable in `fixed` as the
/// constant it holds: a state variable of the randomized object or scope is
/// not random during the call (IEEE 1800-2017 18.3), so `x == state` bounds x.
/// A comparison with an expression over variables of known `intervals`
/// (`x < a + 5`) bounds `variable` by that expression's extreme values.
[[nodiscard]] SystemVerilogConstraintDomain
systemverilog_constraint_variable_domain_with_fixed(
    std::span<const SystemVerilogConstraintClause> clauses,
    SystemVerilogConstraintVariableId variable,
    const SystemVerilogConstraintVariableProfile& profile,
    const std::function<std::uint64_t()>& random,
    const std::map<SystemVerilogConstraintVariableId, PackedLogic4>& fixed,
    const SystemVerilogConstraintValueIntervals* intervals = nullptr);

}  // namespace fsim::runtime
