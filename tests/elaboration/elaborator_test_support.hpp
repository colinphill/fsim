// SPDX-License-Identifier: Apache-2.0
#pragma once
#include "fsim/elaboration/elaborator.hpp"
#include "fsim/frontend/design.hpp"
#include "fsim/frontend/parser.hpp"
#include "fsim/frontend/token.hpp"
#include "fsim/semantic/compiled_design.hpp"

#include <algorithm>
#include <cassert>
#include <optional>
#include <type_traits>
#include <typeinfo>
#include <ostream>
#include <map>
#include <string_view>
#include <utility>
#include <vector>
#include <cstdint>
#include <span>
#include <stdexcept>
#include <string>

namespace fsim::tests::elaboration {

// Parser-owned inputs remain convenient for mutation-oriented elaboration
// tests. This test-only helper compiles its value-owned syntax workspace,
// destroys that workspace, and only then enters the production HIR API.
// The analysis errors of a test design (`fsim compile` would stop there).
struct TestDesignAnalysisError : std::runtime_error {
    explicit TestDesignAnalysisError(std::vector<fsim::elaboration::Diagnostic> errors);
    std::vector<fsim::elaboration::Diagnostic> diagnostics;
};

[[nodiscard]] semantic::CompiledDesign compile_test_design(
    frontend::ParsedDesign parsed,
    std::span<const fsim::elaboration::Binding> bindings = { });

// The diagnostics `fsim compile` reports for a test design: its analysis
// errors, else the analysis rules of each of its architectures
// (validate_vhdl_architecture_analysis, as check_vhdl_analysis_rules runs
// them) and the completion of each package in its body (FSIM-FE-VHDECL-*,
// every body present). Empty when the design compiles clean.
[[nodiscard]] std::vector<fsim::elaboration::Diagnostic>
compile_diagnostics(frontend::ParsedDesign parsed);

// Whether compile diagnostics (compile_diagnostics) report `code`.
[[nodiscard]] inline bool has_compile_code(
    const std::vector<fsim::elaboration::Diagnostic>& diagnostics,
    const std::string_view code)
{
    return std::ranges::any_of(diagnostics,
        [&](const fsim::elaboration::Diagnostic& diagnostic) {
            return diagnostic.code == code;
        });
}

// `text` with its one occurrence of `part` removed: the variant of a negative
// test source that `fsim compile` accepts, for the elaboration-time rules.
[[nodiscard]] inline std::string without_text(
    const std::string_view text, const std::string_view part)
{
    std::string result { text };
    const auto at = result.find(part);
    assert(at != std::string::npos);
    result.erase(at, part.size());
    return result;
}

// Sets FSIM_MERGE_CONSTANT_DRIVERS for later elaborations.
void set_merge_constant_drivers(bool enabled);

[[nodiscard]] fsim::elaboration::ElaborationResult compile_and_elaborate(
    frontend::ParsedDesign parsed,
    std::span<const fsim::elaboration::Root> roots,
    std::span<const fsim::elaboration::Binding> bindings,
    std::span<const fsim::elaboration::SystemCInstanceDescription>
        systemc_instances,
    fsim::elaboration::SystemCFactoryProvider* systemc_provider,
    std::span<const std::string> search_libraries);

[[nodiscard]] inline fsim::elaboration::ElaborationResult
compile_and_elaborate(
    frontend::ParsedDesign parsed,
    const std::string_view top,
    const std::span<const fsim::elaboration::Binding> bindings = { },
    const std::span<const fsim::elaboration::SystemCInstanceDescription>
        systemc_instances = { },
    fsim::elaboration::SystemCFactoryProvider* const systemc_provider = nullptr,
    const std::span<const std::string> search_libraries = { })
{
    auto alias = top;
    if (const auto colon = alias.rfind(':');
        colon != std::string_view::npos) {
        alias.remove_prefix(colon + 1U);
    }
    if (const auto dot = alias.rfind('.');
        dot != std::string_view::npos) {
        alias.remove_prefix(dot + 1U);
    }
    if (const auto architecture = alias.find('(');
        architecture != std::string_view::npos) {
        alias = alias.substr(0U, architecture);
    }
    const fsim::elaboration::Root root {
        std::string { top }, std::string { alias }
    };
    return compile_and_elaborate(
        std::move(parsed),
        std::span<const fsim::elaboration::Root> { &root, 1U }, bindings,
        systemc_instances, systemc_provider, search_libraries);
}

inline void append_component_design(
    frontend::ParsedDesign& destination,
    frontend::ParsedDesign source)
{
    for (auto& unit : source.units) {
        destination.units.push_back(std::move(unit));
    }
}

[[nodiscard]] inline const fsim::elaboration::SpecializationInfo&
component_specialization(
    const fsim::elaboration::ElaborationResult& result,
    const std::string_view path)
{
    const auto found = std::ranges::find_if(
        result.design->specializations(),
        [&](const auto& candidate) { return candidate.instance == path; });
    assert(found != result.design->specializations().end());
    return *found;
}

[[nodiscard]] inline fsim::elaboration::ElaborationResult
elaborate_vhdl_component_text(const std::string_view name,
    const std::string_view source, const std::string_view top)
{
    const auto parsed = frontend::parse_text(
        name, source, frontend::Language::Vhdl2008);
    assert(parsed.ok());
    return compile_and_elaborate(parsed.design, top);
}

[[nodiscard]] bool has_diagnostic(
    const fsim::elaboration::ElaborationResult& result,
    std::string_view code);

class TestSystemCFactoryProvider final
    : public fsim::elaboration::SystemCFactoryProvider {
public:
    std::vector<fsim::elaboration::SystemCConstructionParameter>
        parameters;
    fsim::elaboration::SystemCInstanceDescription prototype;
    std::vector<std::pair<std::string, std::int64_t>>
        last_values;
    std::uint64_t next_handle { 10'000 };
    std::string schema_failure;
    std::string construction_failure;
    std::vector<fsim::elaboration::SystemCFactoryCandidate>
        factory_candidates;
    std::vector<std::string> available_libraries;

    std::vector<fsim::elaboration::SystemCFactoryCandidate>
    candidates() const override;

    std::vector<std::string> libraries() const override;

    std::optional<std::vector<
        fsim::elaboration::SystemCConstructionParameter>>
    schema(
        std::string_view, std::string& error) override;

    std::optional<fsim::elaboration::SystemCInstanceDescription>
    instantiate(
        const std::string_view path,
        const std::string_view target,
        const std::span<
            const std::pair<std::string, std::int64_t>>
            values,
        std::string& error) override;
};

void test_specialization_and_packages();
void test_verilog_specify_specialization();
void test_systemverilog_typed_constants();
void test_systemverilog_constant_function_memoization_dependencies();
void test_systemverilog_unresolved_constant_function_call();
void test_systemverilog_2023_utility_system_callables();
void test_systemverilog_aliases();
void test_systemverilog_string_constants();
void test_systemverilog_type_parameters();
void test_systemverilog_hierarchy_configuration();
void test_systemverilog_concurrent_template_replay();
void test_systemverilog_generated_process_template_replay();
void test_vhdl_ordinary_process_template_replay();
void test_vhdl_generate_relative_process_template_replay();
void test_vhdl_value_generic_class_template();
void test_vhdl_concurrent_statement_template_rows();
void test_vhdl_projected_constant_startup_lowering();
void test_systemverilog_ordinary_process_template_replay();
void test_systemverilog_callable_process_template_replay();
void test_systemverilog_generated_callable_process_template_replay();
void test_systemverilog_always_ff_process_template_replay();
void test_systemverilog_element_process_template_replay();
void test_generate_elaboration();
void test_verilog_defparam_elaboration();
void test_mixed_language_and_systemc();
void test_multi_library_resolution();
void test_verilog_udp_resolution();
void test_verilog_strength_hierarchy();
void test_multiple_root_elaboration();
void test_mixed_language_conversions();
void test_mixed_language_construction();
void test_mixed_language_driver_ownership();
void test_process_and_wait_lowering();
void test_direct_hir_lowering();
void test_systemverilog_fork_lowering();
void test_systemverilog_function_lowering();
void test_systemverilog_task_lowering();
void test_systemverilog_file_lowering();
void test_systemverilog_container_lowering();
void test_systemverilog_cross_language_container_bridge();
void test_systemverilog_composite_container_types();
void test_systemverilog_aggregate_containers();
void test_systemverilog_static_slice_calls();
void test_systemverilog_static_slice_ordering();
void test_systemverilog_static_slice_ports();
void test_systemverilog_interfaces();
void test_systemverilog_program_instances();
void test_systemverilog_public_conformance_elaboration();
void test_msvc_debug_elaboration_portability();
void test_case_and_expression_lowering();
void test_systemverilog_case_qualifiers();
void test_systemverilog_case_matches();
void test_systemverilog_case_inside_lowering();
void test_systemverilog_deep_conditional_chain();
void test_systemverilog_membership_lowering();
void test_numeric_and_system_function_lowering();
void test_selection_and_assignment_lowering();
void test_vhdl_dynamic_slices();
void test_vhdl_recursive_composite_layout();
void test_vhdl_revision_expression_elaboration();
void test_vhdl_access_type_storage();
void test_vhdl_protected_type_storage();
void test_vhdl_physical_type_execution();
void test_vhdl_qualified_expressions_and_conversions();
void test_vhdl_slice_index_range_propagation();
void test_vhdl_bit_vector_array_segment_literals();
void test_vhdl_aggregate_choice_closure();
void test_vhdl_attribute_closure();
void test_vhdl_composite_operation_closure();
void test_assertion_types_and_random_lowering();
void test_systemverilog_builtin_net_type_legality();
void test_vhdl_interface_type_generics();
void test_vhdl_numeric_bit_subtype_identity();
void test_vhdl_interface_function_generics();
void test_vhdl_callable_overloads();
void test_vhdl_interface_procedure_generics();
void test_vhdl_procedure_waits();
void test_vhdl_interface_package_generics();
void test_vhdl_predefined_environment_profiles();
void test_vhdl_generic_subprograms();
void test_vhdl_generic_associations();
void test_vhdl_components();
void test_vhdl_configurations();
void test_vhdl_matching_statements();
void test_vhdl_discrete_case_choices();
void test_vhdl_concurrent_assignments();

// The operations a process's calls lower (gate BF P1): its body and, for
// each InvokeSubprogram, the invoked shared program's operations, counted
// once per invocation site as an inline lowering copies a callee's body per
// call site; a recursive invocation (its program already on the path) adds
// its site only. `predicate` selects the operations counted.
template <typename Predicate>
[[nodiscard]] std::size_t count_lowered_operations(
    const fsim::elaboration::ElaboratedDesign& design,
    const runtime::simir::Process& process, const Predicate& predicate)
{
    const auto& programs = design.subprograms();
    std::vector<runtime::simir::SubprogramId> path;
    const auto count = [&](const auto& self,
                           const runtime::simir::Process& program) -> std::size_t {
        std::size_t total { };
        for (std::size_t index = 0U; index < program.operations.size(); ++index) {
            const auto operation = program.operations.expanded(index);
            total += predicate(operation) ? 1U : 0U;
            const auto* invoke = runtime::simir::operation_get_if<
                runtime::simir::InvokeSubprogram>(&operation);
            if (invoke == nullptr || invoke->callee >= programs.size()
                || std::ranges::find(path, invoke->callee) != path.end()) {
                continue;
            }
            path.push_back(invoke->callee);
            total += self(self, programs[invoke->callee]);
            path.pop_back();
        }
        return total;
    };
    return count(count, process);
}

// A process body followed by each shared program its calls reach (gate BF
// P1), depth first in invocation order, each once: the holders of the debug
// locals its calls lower.
[[nodiscard]] inline std::vector<const runtime::simir::Process*>
lowered_programs(const fsim::elaboration::ElaboratedDesign& design,
    const runtime::simir::Process& process)
{
    const auto& programs = design.subprograms();
    std::vector<std::uint8_t> seen(programs.size(), 0U);
    std::vector<const runtime::simir::Process*> result;
    const auto visit = [&](const auto& self,
                           const runtime::simir::Process& program) -> void {
        result.push_back(&program);
        for (std::size_t index = 0U; index < program.operations.size(); ++index) {
            const auto operation = program.operations.expanded(index);
            if (const auto* invoke = runtime::simir::operation_get_if<
                    runtime::simir::InvokeSubprogram>(&operation);
                invoke != nullptr && invoke->callee < programs.size()
                && seen[invoke->callee] == 0U) {
                seen[invoke->callee] = 1U;
                self(self, programs[invoke->callee]);
            }
        }
    };
    visit(visit, process);
    return result;
}

// The debug container locals of a process body and of the shared programs
// its calls reach (gate BF P1), in lowered_programs() order.
[[nodiscard]] inline auto lowered_container_locals(
    const fsim::elaboration::ElaboratedDesign& design,
    const runtime::simir::Process& process)
{
    std::vector<std::remove_cvref_t<
        decltype(process.debug_container_locals.front())>> result;
    for (const auto* program : lowered_programs(design, process)) {
        result.insert(result.end(), program->debug_container_locals.begin(),
            program->debug_container_locals.end());
    }
    return result;
}

// The operation kinds of a process body and of each shared program its
// calls reach (gate BF P1), one line each, for a test's mismatch report.
inline void print_lowered_operations(
    const fsim::elaboration::ElaboratedDesign& design,
    const runtime::simir::Process& process, std::ostream& output)
{
    const auto& programs = design.subprograms();
    std::vector<std::uint8_t> seen(programs.size(), 0U);
    std::vector<const runtime::simir::Process*> work { &process };
    while (!work.empty()) {
        const auto* program = work.back();
        work.pop_back();
        std::map<std::string, std::size_t> kinds;
        for (std::size_t index = 0U; index < program->operations.size(); ++index) {
            const auto operation = program->operations.expanded(index);
            runtime::simir::visit_operation([&](const auto& value) {
                using T = std::decay_t<decltype(value)>;
                ++kinds[typeid(T).name()];
            }, operation);
            if (const auto* invoke = runtime::simir::operation_get_if<
                    runtime::simir::InvokeSubprogram>(&operation);
                invoke != nullptr && invoke->callee < programs.size()
                && seen[invoke->callee] == 0U) {
                seen[invoke->callee] = 1U;
                work.push_back(&programs[invoke->callee]);
            }
        }
        output << "  " << program->name << ':';
        for (const auto& [kind, number] : kinds) {
            output << ' ' << kind << '=' << number;
        }
        output << '\n';
    }
}

} // namespace fsim::tests::elaboration
