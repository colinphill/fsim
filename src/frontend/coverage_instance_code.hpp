// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "fsim/frontend/coverage_options.hpp"
#include "fsim/frontend/design.hpp"
#include "fsim/frontend/diagnostic.hpp"

#include <cstdint>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace fsim::frontend {

// The statements, variables and names a covergroup instance adds to the unit
// or class that declares it (IEEE 1800-2023 19.3, 19.8).

// The predefined methods of a covergroup (IEEE 1800-2023 19.8, Table 19-5);
// the two queries are methods of its coverpoints and crosses too.
enum class CovergroupMethod : std::uint8_t {
    sample,
    start,
    stop,
    get_inst_coverage,
    get_coverage,
};
[[nodiscard]] std::optional<CovergroupMethod> covergroup_method_named(
    std::string_view name);
[[nodiscard]] std::string_view covergroup_method_name(
    CovergroupMethod method);
[[nodiscard]] constexpr bool covergroup_query(
    const CovergroupMethod method) noexcept
{
    return method == CovergroupMethod::get_inst_coverage
        || method == CovergroupMethod::get_coverage;
}

// What constructor formals denote, by the names their declarations hold.
using CoverageFormalBindings
    = std::map<std::string_view, Expression>;

// What each constructor formal of `instance`, constructed by
// `construction` (none without actuals), denotes in the definition: the
// actual for a `ref` formal, for a value formal the variable that holds
// the value the construction gave it (19.3).
struct CoverageConstruction {
    CoverageFormalBindings formals;
    // The variables' assignments.
    std::vector<Statement> assignments;
    std::vector<VariableDeclaration> variables;
};

[[nodiscard]] bool is_new_expression(const Expression& expression);

// The name of what the constructor or sample formals of `instance`, a
// covergroup variable, became in its scope. No identifier of the source
// spells it (`<`), and it starts as a declaration's name does, not as a
// system name or literal.
[[nodiscard]] std::string coverage_generated_name(
    std::string_view instance, std::string_view role);

// The generated name of a formal of an instance's sample method: its own
// name could hide what a `ref` formal of the constructor denotes.
[[nodiscard]] std::string coverage_sample_formal_name(
    std::string_view instance, std::string_view formal);

// The instance option `member` names of item `item` of the covergroup, named
// `selected`; a member Table 19-1 does not list, or one the item's level does
// not have (Table 19-2), is diagnosed.
[[nodiscard]] std::optional<SystemVerilogCoverageOption>
coverage_instance_option(const SystemVerilogCovergroupDeclaration& declaration,
    std::uint32_t item, std::string_view member, std::string_view selected,
    const SourceSpan& span, std::vector<Diagnostic>& diagnostics);

// Whether `statement` may assign the option: one `procedural` says can be
// assigned outside the definition, by a blocking or nonblocking assignment
// without intra-assignment timing control; diagnosed otherwise.
[[nodiscard]] bool check_coverage_option_assignment(const Statement& statement,
    bool type_scope, SystemVerilogCoverageOption option, bool procedural,
    std::vector<Diagnostic>& diagnostics);

[[nodiscard]] Expression coverage_option_literal(
    std::uint64_t value, const SourceSpan& span);

// The read of option `option` of item `item` (0 is the covergroup) of the
// instance or type `identity` names: a call marked sv_coverage_option (an
// instance option, IEEE 1800-2023 19.7) or sv_coverage_type_option (a type
// option, 19.7.1) whose operands are the item and the option, of the option's
// type (19.10: `int`, `bit` or `string`). An object of a class's covergroup
// has no identity: `object`, its handle, is the third operand.
[[nodiscard]] Expression coverage_option_read(bool type_scope,
    const std::string& identity, std::uint32_t item,
    SystemVerilogCoverageOption option, const Expression* object,
    const SourceSpan& span);

// The assignment of `value` to that option: a task call marked
// sv_coverage_option_assign (sv_coverage_type_option_assign for a type
// option) whose arguments are the item, the option, the value and, for an
// object, its handle; a nonblocking assignment (10.4.2) when `nonblocking`.
[[nodiscard]] Statement coverage_option_assignment(
    const std::string& identity, bool type_scope, std::uint32_t item,
    SystemVerilogCoverageOption option, Expression value,
    const Expression* object, bool nonblocking, const SourceSpan& span);

// The assignments that make, at the construction of an instance or object,
// the instance options the definition assigns from non-constant expressions:
// these are evaluated when the covergroup is instantiated (19.7), the
// constructor formals bound to what they denote.
[[nodiscard]] std::vector<Statement> coverage_definition_option_assignments(
    const SystemVerilogCovergroupDeclaration& declaration,
    const CoverageFormalBindings& formals, const std::string& identity,
    const Expression* object, const SourceSpan& span,
    std::vector<Diagnostic>& diagnostics);

[[nodiscard]] CoverageConstruction coverage_construction(
    std::string_view instance,
    const SystemVerilogCovergroupDeclaration& declaration,
    const Expression* construction, const SourceSpan& span);

// Replaces each identifier of `expression` that names a constructor formal by
// what the formal denotes.
void bind_constructor_formals(
    Expression& expression, const CoverageFormalBindings& formals);

// The statement that samples the instance `identity` names: its actuals are
// the values of the coverpoints in declaration order, then the values of the
// guards of each coverpoint and cross in declaration order, in the order of
// systemverilog_coverage_guards (IEEE 1800-2023 19.5, 19.6, 19.8).
[[nodiscard]] Statement coverage_sample_statement(
    std::string_view identity,
    const SystemVerilogCovergroupDeclaration& declaration,
    const CoverageFormalBindings& formals, support::ExpressionMarker trigger,
    const SourceSpan& span);

} // namespace fsim::frontend
