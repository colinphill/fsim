// SPDX-License-Identifier: Apache-2.0
#include "elaborator_test_support.hpp"
#include "fsim/frontend/design.hpp"
#include "fsim/semantic/compiled_design.hpp"
#include "fsim/elaboration/elaborator.hpp"
#include "../support/test_helpers.hpp"
#include "../../src/app/application_internal.hpp"
#include "fsim/semantic/compiled_design_linker.hpp"
#include "fsim/semantic/compiled_design_normalization.hpp"
#include "fsim/semantic/compiled_design_vhdl_analysis.hpp"
#include "fsim/semantic/compiled_design_vhdl_analysis_stamp.hpp"
#include "../../src/app/application_compiled_environment.hpp"
#include "../../src/app/application_compiled_environment_sv.hpp"
#include "../../src/app/application_compiled_environment_vhdl.hpp"
#include "fsim/project/project.hpp"
#include "fsim/support/symbol.hpp"
#include "fsim/support/vhdl_identifier.hpp"
#include "fsim/frontend/class_resolution.hpp"
#include "fsim/frontend/coverage_resolution.hpp"
#include "fsim/frontend/design_core.hpp"
#include "fsim/frontend/diagnostic.hpp"
#include "fsim/diagnostic/diagnostic.hpp"

#include <cstdlib>
#include <stdexcept>
#include <algorithm>
#include <cstdint>
#include <iterator>
#include <optional>
#include <span>
#include <stdlib.h>
#include <string>
#include <string_view>
#include <utility>
#include <vector>


namespace fsim::tests::elaboration {

namespace {

// The units a test design analyzes: every unit of its own libraries (the
// standard libraries are linked precompiled, already analyzed).
project::Config test_design_config(const semantic::Model& semantics)
{
    project::Config config;
    for (const auto& unit : semantics.units()) {
        const auto library = unit.library.empty() ? std::string { "work" } : unit.library;
        if (std::ranges::none_of(config.source_sets,
                [&](const auto& set) { return set.library == library; })) {
            project::SourceSet set;
            set.language = project::Language::vhdl;
            set.library = library;
            config.source_sets.push_back(std::move(set));
        }
    }
    return config;
}

} // namespace

TestDesignAnalysisError::TestDesignAnalysisError(
    std::vector<fsim::elaboration::Diagnostic> errors)
    : std::runtime_error { errors.empty() ? std::string { "test design analysis failed" }
                                          : errors.front().code + ": " + errors.front().message }
    , diagnostics { std::move(errors) }
{
}

// The errors an engine holds, as the test's diagnostics (each with the span
// it reports: the test's source name and the line/column inside its text).
static std::vector<fsim::elaboration::Diagnostic> test_design_errors(
    const diagnostic::Engine& diagnostics)
{
    std::vector<fsim::elaboration::Diagnostic> errors;
    for (const auto& found : diagnostics.diagnostics()) {
        if (found.severity != diagnostic::Severity::error) {
            continue;
        }
        frontend::SourceSpan span;
        span.source_name = frontend::SourceName { found.span.path };
        span.begin = { found.span.begin.offset, found.span.begin.line, found.span.begin.column };
        span.end = { found.span.end.offset, found.span.end.line, found.span.end.column };
        errors.push_back({ found.code, found.message, std::move(span) });
    }
    return errors;
}

// compile_test_design, also handing back the design's own units.
static semantic::CompiledDesign compile_test_units(frontend::ParsedDesign parsed,
    const std::span<const fsim::elaboration::Binding> bindings,
    std::vector<semantic::UnitId>* const source_units)
{
    // STD and IEEE come from the precompiled standard libraries, loaded and
    // linked as the check step does (gate BD D2). The design's own units are
    // then analyzed as `fsim compile` analyzes them (IEEE 1076-2019 12.3-12.5:
    // names and expressions resolved once, stored, stamped).
    app::application_detail::CompilationWorkspace workspace;
    workspace.parsed = std::move(parsed);
    diagnostic::Engine standard_diagnostics;
    app::application_detail::inject_vhdl_standard_libraries(workspace,
        standard_diagnostics,
        app::application_detail::load_precompiled_standard_libraries);
    if (standard_diagnostics.has_error()) {
        throw std::runtime_error {
            "test design: the standard libraries could not be loaded: "
            + standard_diagnostics.diagnostics().front().message
        };
    }
    parsed = std::move(workspace.parsed);
    // SystemVerilog sources bind their class uses against an empty compiled
    // environment, as `fsim compile` binds sources compiled without a
    // library (check step, before class resolution).
    {
        const semantic::CompiledDesign no_compiled_environment;
        diagnostic::Engine environment_diagnostics;
        if (!app::application_detail::prepare_compiled_systemverilog_environment(
                parsed, no_compiled_environment, environment_diagnostics)) {
            throw TestDesignAnalysisError {
                test_design_errors(environment_diagnostics)
            };
        }
    }
    std::vector<frontend::Diagnostic> class_diagnostics;
    (void)frontend::resolve_systemverilog_classes(
        parsed, class_diagnostics);
    class_diagnostics.clear();
    (void)frontend::resolve_systemverilog_covergroups(
        parsed, class_diagnostics);

    workspace.semantics = app::application_detail::build_semantic_model(
        parsed, { }, { }, { });
    workspace.vhdl_hir = app::application_detail::build_vhdl_hir(
        parsed, workspace.semantics);
    // The new units stay unfolded through the link until their names are
    // resolved (as the check step, analyze_vhdl_names).
    std::optional<semantic::VhdlFoldingDeferral> folding_deferral;
    folding_deferral.emplace();
    workspace.systemverilog_hir = app::application_detail::build_systemverilog_hir(
        parsed, workspace.semantics);
    const auto identities = app::application_detail::compiled_source_unit_identities(
        workspace, test_design_config(workspace.semantics), { });
    semantic::refresh_compiled_design_metadata(workspace);
    if (!workspace.mapped_compiled_designs.empty()) {
        std::vector<semantic::CompiledDesign> inputs;
        for (auto& mapped : workspace.mapped_compiled_designs) {
            inputs.push_back(std::move(mapped));
        }
        workspace.mapped_compiled_designs.clear();
        inputs.push_back(std::move(static_cast<semantic::CompiledDesign&>(workspace)));
        // Before analysis, as the check step links (gate BD2 K3).
        const auto linked = app::application_detail::install_linked_compiled_design(
            workspace, std::move(inputs));
        if (!linked.ok()) {
            throw std::runtime_error {
                "test design: the standard libraries could not be linked: "
                + linked.error
            };
        }
    }
    diagnostic::Engine diagnostics;
    if (!app::application_detail::identify_compiled_source_units(
            workspace, identities, diagnostics)) {
        throw std::runtime_error { "test design: source units lost in the link" };
    }
    // The SystemVerilog units are analyzed as `fsim compile` analyzes them
    // (gate BD2 K3): every name, type name and scoped qualifier resolved
    // once and stored, so no reader after analysis looks a spelling up.
    if (!app::application_detail::resolve_compiled_systemverilog_environment(
            workspace, diagnostics)) {
        throw TestDesignAnalysisError { test_design_errors(diagnostics) };
    }
    semantic::refresh_compiled_design_metadata(workspace);
    std::vector<semantic::VhdlInstanceBinding> instance_bindings;
    for (const auto& binding : bindings) {
        instance_bindings.push_back(semantic::vhdl_instance_binding(binding.instance,
            binding.target ? std::optional<std::string_view> { *binding.target }
                           : std::nullopt));
    }
    if (!semantic::analyze_vhdl_names(workspace, workspace.source_units, diagnostics, { },
            instance_bindings)) {
        throw TestDesignAnalysisError { test_design_errors(diagnostics) };
    }
    // The mode views, on the names analysis stored (as the check step).
    app::application_detail::compose_vhdl_mode_views(workspace, workspace.source_units);
    folding_deferral.reset();
    {
        semantic::VhdlTypingAuthority typing_authority;
        if (!semantic::normalize_compiled_design(workspace)) {
            throw std::runtime_error { "test design: analysis produced invalid compiled HIR" };
        }
        semantic::stamp_vhdl_analysis(workspace, workspace.source_units);
    }
    // The class specializations, and the constraint names they bind, as the
    // check step installs them (owner Q-m45-25).
    app::application_detail::install_compiled_class_specializations(
        workspace, diagnostics);
    if (diagnostics.has_error()) {
        throw TestDesignAnalysisError { test_design_errors(diagnostics) };
    }
    // The design is then built as `fsim build` builds it: the bodies of its
    // generic-mapped packages are those in the design (4.9, 13.5), copied
    // before elaboration (14.4.1).
    if (!semantic::instantiate_vhdl_package_bodies(workspace, diagnostics)) {
        throw TestDesignAnalysisError { test_design_errors(diagnostics) };
    }
    if (source_units != nullptr) {
        *source_units = workspace.source_units;
    }
    return std::move(static_cast<semantic::CompiledDesign&>(workspace));
}

semantic::CompiledDesign compile_test_design(frontend::ParsedDesign parsed,
    const std::span<const fsim::elaboration::Binding> bindings)
{
    return compile_test_units(std::move(parsed), bindings, nullptr);
}

std::vector<fsim::elaboration::Diagnostic> compile_diagnostics(
    frontend::ParsedDesign parsed)
{
    std::optional<semantic::CompiledDesign> analyzed;
    std::vector<semantic::UnitId> source_units;
    try {
        analyzed.emplace(compile_test_units(std::move(parsed), { }, &source_units));
    } catch (const TestDesignAnalysisError& error) {
        return error.diagnostics;
    }
    std::vector<fsim::elaboration::Diagnostic> result;
    fsim::elaboration::VhdlAnalysisFacts facts;
    // Each architecture and package of the design (packages and bodies are
    // the package branch's; any other unit reports nothing).
    for (const auto unit : source_units) {
        auto found = fsim::elaboration::validate_vhdl_architecture_analysis(
            *analyzed, unit, &facts);
        // A warning (FSIM-ELAB-VHALIAS-006) fails no compile.
        for (auto& diagnostic : found) {
            if (diagnostic.severity != fsim::elaboration::DiagnosticSeverity::warning) {
                result.push_back(std::move(diagnostic));
            }
        }
    }
    // Each package's completion in its body (4.8, 4.10:
    // FSIM-FE-VHDECL-001..004), as the build of the design checks it with
    // every package body present.
    diagnostic::Engine package_diagnostics;
    static_cast<void>(
        app::application_detail::validate_and_link_vhdl_compiled_environment(
            *analyzed, package_diagnostics, false));
    for (auto& error : test_design_errors(package_diagnostics)) {
        result.push_back(std::move(error));
    }
    return result;
}

void set_merge_constant_drivers(const bool enabled)
{
    const char* value = enabled ? "1" : "0";
#if defined(_WIN32)
    const auto status = ::_putenv_s("FSIM_MERGE_CONSTANT_DRIVERS", value);
#else
    const auto status = ::setenv("FSIM_MERGE_CONSTANT_DRIVERS", value, 1);
#endif
    if (status != 0) {
        throw std::runtime_error {
            "failed to set FSIM_MERGE_CONSTANT_DRIVERS"
        };
    }
}

fsim::elaboration::ElaborationResult compile_and_elaborate(
    frontend::ParsedDesign parsed,
    const std::span<const fsim::elaboration::Root> roots,
    const std::span<const fsim::elaboration::Binding> bindings,
    const std::span<const fsim::elaboration::SystemCInstanceDescription>
        systemc_instances,
    fsim::elaboration::SystemCFactoryProvider* const systemc_provider,
    const std::span<const std::string> search_libraries)
{
    std::optional<semantic::CompiledDesign> analyzed;
    try {
        analyzed.emplace(compile_test_design(std::move(parsed), bindings));
    } catch (const TestDesignAnalysisError& error) {
        // A source the analysis rejects fails as `fsim compile` fails it.
        fsim::elaboration::ElaborationResult result;
        result.diagnostics = error.diagnostics;
        return result;
    }
    return fsim::elaboration::elaborate(
        *analyzed, roots, bindings, systemc_instances,
        systemc_provider, search_libraries);
}

bool has_diagnostic(const fsim::elaboration::ElaborationResult& result,
    const std::string_view code)
{
    return fsim::test::find_diagnostic(result.diagnostics, code) != nullptr;
}

std::vector<fsim::elaboration::SystemCFactoryCandidate>
TestSystemCFactoryProvider::candidates() const
{
    return factory_candidates;
}

std::vector<std::string> TestSystemCFactoryProvider::libraries() const
{
    auto result = available_libraries;
    for (const auto& candidate : factory_candidates) {
        if (std::ranges::find(result, candidate.library) == result.end()) {
            result.push_back(candidate.library);
        }
    }
    return result;
}

std::optional<std::vector<
    fsim::elaboration::SystemCConstructionParameter>>
TestSystemCFactoryProvider::schema(std::string_view, std::string& error)
{
    if (!schema_failure.empty()) {
        error = schema_failure;
        return std::nullopt;
    }
    error.clear();
    return parameters;
}

std::optional<fsim::elaboration::SystemCInstanceDescription>
TestSystemCFactoryProvider::instantiate(const std::string_view path,
    const std::string_view target,
    const std::span<const std::pair<std::string, std::int64_t>> values,
    std::string& error)
{
    if (!construction_failure.empty()) {
        error = construction_failure;
        return std::nullopt;
    }
    error.clear();
    auto result = prototype;
    result.path = path;
    result.target = target;
    result.handle = next_handle++;
    result.construction_values.assign(values.begin(), values.end());
    last_values = result.construction_values;
    const auto width = std::ranges::find(values, "WIDTH",
        &std::pair<std::string, std::int64_t>::first);
    if (width != values.end() && width->second > 0) {
        for (auto& port : result.ports) {
            if (port.name == "value" && width->second > 1) {
                port.type.packed_range = fsim::frontend::PackedRange {
                    width->second - 1, 0, true
                };
            }
        }
    }
    return result;
}

} // namespace fsim::tests::elaboration
