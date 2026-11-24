// SPDX-License-Identifier: Apache-2.0
#include "application_internal.hpp"
#include "fsim/artifact/object.hpp"
#include "application_workspace_internal.hpp"
#include "application_vpi_foreign.hpp"
#include "application_phase_profile.hpp"
#include "application_compiled_environment_vhdl.hpp"
#include "application_workspace_objects.hpp"
#include "application_sdf_vital_generics.hpp"
#include "fsim/elaboration/vital_wire_sources.hpp"

#include "fsim/app/design_artifact.hpp"
#include "fsim/elaboration/coverage_external_exclusions.hpp"
#include "fsim/elaboration/coverage_hir_points.hpp"
#include "fsim/frontend/coverage_source_identity.hpp"
#include "fsim/support/native_filesystem.hpp"
#include "fsim/support/parallel_for.hpp"
#include "fsim/support/path.hpp"
#include "fsim/support/sha256.hpp"
#include "fsim/semantic/compiled_design_vhdl_analysis.hpp"
#include "fsim/semantic/compiled_design_linker.hpp"
#include "fsim/app/built_project.hpp"
#include "fsim/app/trace_api.hpp"
#include "fsim/app/trace_archive.hpp"
#include "fsim/artifact/coverage_identity.hpp"
#include "fsim/compiler/object_cache.hpp"
#include "fsim/diagnostic/diagnostic.hpp"
#include "fsim/elaboration/coverage_inventory.hpp"
#include "fsim/elaboration/elaborator.hpp"
#include "fsim/frontend/coverage_source_control.hpp"
#include "fsim/frontend/token.hpp"
#include "fsim/library/source_mapping.hpp"
#include "fsim/project/project.hpp"
#include "fsim/semantic/model.hpp"
#include "fsim/semantic/systemverilog_class_specialization.hpp"
#include "fsim/semantic/vhdl_hir.hpp"
#include "fsim/systemc/hierarchy.hpp"
#include "fsim/systemc/incremental.hpp"
#include "fsim/systemc/plugin_compiler.hpp"

#include <fstream>
#include <set>
#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <exception>
#include <filesystem>
#include <functional>
#include <ios>
#include <iterator>
#include <limits>
#include <map>
#include <memory>
#include <optional>
#include <span>
#include <stdexcept>
#include <string>
#include <string_view>
#include <system_error>
#include <tuple>
#include <unordered_set>
#include <utility>
#include <vector>


namespace fsim::app {
using namespace application_detail;
namespace {

    [[nodiscard]] std::optional<std::vector<elaboration::CoverageHirSource>>
    make_hir_coverage_sources(
        const CheckedProject& checked,
        const std::filesystem::path& root,
        diagnostic::Engine& diagnostics)
    {
        std::set<std::uint32_t> required_files;
        std::set<std::uint32_t> vhdl_files;
        const auto& spans = checked.semantics.source_spans();
        for (const auto& statement : checked.systemverilog_hir.statements()) {
            if (statement.source.valid()
                && statement.source.value() < spans.size()) {
                required_files.insert(
                    spans[statement.source.value()].file.value());
            }
        }
        // VHDL coverage points belong to processes; their statements share
        // the process's source file.
        for (const auto& process : checked.vhdl_hir.processes()) {
            if (process.source.valid()
                && process.source.value() < spans.size()) {
                const auto file = spans[process.source.value()].file.value();
                required_files.insert(file);
                vhdl_files.insert(file);
            }
        }
        // Toggle points belong to the declarations of design units, which
        // may have no process (a VHDL entity is its own library object).
        for (const auto& unit : checked.systemverilog_hir.units()) {
            if (elaboration::covered_systemverilog_unit(unit.kind)
                && unit.source.valid() && unit.source.value() < spans.size()) {
                required_files.insert(spans[unit.source.value()].file.value());
            }
        }
        for (const auto& unit : checked.vhdl_hir.units()) {
            if ((unit.kind == semantic::vhdl::UnitKind::entity
                    || unit.kind == semantic::vhdl::UnitKind::architecture)
                && unit.source.valid() && unit.source.value() < spans.size()) {
                const auto file = spans[unit.source.value()].file.value();
                required_files.insert(file);
                vhdl_files.insert(file);
            }
        }
        if (required_files.size() > (1U << 16U)) {
            diagnostics.error("FSIM-COV-008",
                "code-coverage source count exceeds the supported limit");
            return std::nullopt;
        }
        std::vector<elaboration::CoverageHirSource> result;
        result.reserve(required_files.size());
        std::uint64_t total_source_bytes { };
        const auto mappings = compiled_cache_source_mappings(
            checked, root, diagnostics);
        if (!mappings) {
            return std::nullopt;
        }
        // BD2 E1 R2b: the producer paths of the mappings, indexed once
        // (the list is not written below).
        SourcePathIndex producer_index;
        for (const auto& candidate : *mappings) {
            producer_index.add(support::path_from_utf8(candidate.producer_name));
        }
        const auto& files = checked.semantics.source_files();
        // Objects compiled from one file each carry its source entry; their
        // points share one coverage source (a path names one content, since
        // differing contents load under their compilation digests).
        std::set<std::string_view> covered_names;
        for (const auto index : required_files) {
            if (index >= files.size()) {
                diagnostics.error("FSIM-COV-008",
                    "code-coverage HIR refers to a missing source file");
                return std::nullopt;
            }
            const auto& file = files[index];
            if (!covered_names.insert(file.physical_name).second) {
                continue;
            }
            const auto logical = support::path_from_utf8(file.physical_name);
            auto backing = logical;
            const CheckedSource* recorded = nullptr;
            for (const auto& source : checked.hdl_sources) {
                if (same_source_path(source.path, logical)) {
                    if (source.coverage) {
                        recorded = &source;
                    } else if (!source.backing_path.empty()) {
                        backing = source.backing_path;
                    }
                    break;
                }
            }
            if (recorded != nullptr) {
                // A compiled object recorded the source's coverage facts, so
                // the source itself is not read (it need not exist).
                const auto& facts = *recorded->coverage;
                const auto digest = support::Sha256::from_hex(file.content_digest);
                // A source outside the workspace is reached with ".."; its
                // coverage identity names each climbed level "_parent_".
                std::filesystem::path identity_path;
                for (const auto& component : logical) {
                    identity_path /= component == ".." ? std::filesystem::path { "_parent_" }
                                                       : component;
                }
                auto identity = digest
                    ? frontend::make_code_coverage_source_identity(
                          root, identity_path, facts.content_bytes, *digest)
                    : frontend::CodeCoverageSourceIdentityResult { };
                if (!identity.ok()
                    || facts.control_error != frontend::CoverageSourceControlError::None) {
                    diagnostics.error(identity.ok() ? "FSIM-COV-041" : "FSIM-COV-008",
                        "invalid code-coverage source identity or control in '"
                            + file.physical_name + "'");
                    return std::nullopt;
                }
                result.push_back({
                    { file.physical_name, std::move(*identity.identity) },
                    facts.exclusions });
                continue;
            }
            if (!backing.is_absolute()) {
                backing = root / backing;
            }
            std::error_code io_error;
            const auto bytes = support::native_fs::file_size(backing, io_error);
            if (io_error || bytes > (1U << 30U)
                || bytes > (1U << 30U) - total_source_bytes) {
                diagnostics.error("FSIM-COV-008",
                    "cannot read bounded code-coverage source '"
                        + file.physical_name + "'");
                return std::nullopt;
            }
            total_source_bytes += bytes;
            auto input = support::native_fs::open_ifstream(backing, std::ios::binary);
            std::string contents(static_cast<std::size_t>(bytes), '\0');
            input.read(contents.data(),
                static_cast<std::streamsize>(contents.size()));
            if (!input || input.peek() != std::char_traits<char>::eof()
                || support::Sha256::hex(
                    support::Sha256::digest(contents))
                    != file.content_digest) {
                diagnostics.error("FSIM-COV-008",
                    "code-coverage source bytes differ from compiled HIR for '"
                        + file.physical_name + "'");
                return std::nullopt;
            }
            auto identity_path = logical;
            if (logical.is_absolute()) {
                const auto relative = logical.lexically_relative(root);
                const bool outside = relative.empty()
                    || std::ranges::any_of(relative,
                        [](const std::filesystem::path& component) {
                            return component == "..";
                        });
                if (outside) {
                    const auto mapping_position = producer_index.find(logical);
                    if (mapping_position == SourcePathIndex::npos) {
                        diagnostics.error("FSIM-COV-008",
                            "cannot map external code-coverage source '"
                                + file.physical_name + "'");
                        return std::nullopt;
                    }
                    const auto mapping = mappings->begin()
                        + static_cast<std::ptrdiff_t>(mapping_position);
                    identity_path = root
                        / support::path_from_utf8(mapping->logical_name);
                }
            }
            const auto source_bytes = std::span<const std::byte> {
                reinterpret_cast<const std::byte*>(contents.data()),
                contents.size() };
            auto identity = frontend::make_code_coverage_source_identity(
                root, identity_path, source_bytes);
            auto controls = frontend::parse_coverage_source_controls(
                contents, vhdl_files.contains(index)
                    ? frontend::Language::Vhdl2008
                    : frontend::Language::SystemVerilog2017);
            if (!identity.ok() || !controls.ok()) {
                diagnostics.error(controls.ok() ? "FSIM-COV-008"
                                                : "FSIM-COV-041",
                    "invalid code-coverage source identity or control in '"
                        + file.physical_name + "'");
                return std::nullopt;
            }
            result.push_back({
                { file.physical_name, std::move(*identity.identity) },
                std::move(controls.exclusions) });
        }
        return result;
    }

    constexpr std::string_view kCompiledHirCacheEnvelope
        = "FSIM-COMPILED-HIR-CACHE-V2\n";

    [[nodiscard]] std::string compiled_hir_cache_payload(
        const std::string_view key,
        const std::string_view bundle)
    {
        std::string payload;
        payload.reserve(kCompiledHirCacheEnvelope.size()
            + key.size() + 1U + bundle.size());
        payload.append(kCompiledHirCacheEnvelope);
        payload.append(key);
        payload.push_back('\n');
        payload.append(bundle);
        return payload;
    }

    [[nodiscard]] std::optional<std::string_view>
    compiled_hir_cache_bundle(
        const std::span<const std::byte> payload,
        const std::string_view expected_key,
        std::string& failure)
    {
        const auto header_size = kCompiledHirCacheEnvelope.size()
            + expected_key.size() + 1U;
        if (payload.size() < header_size) {
            failure = "compiled-HIR cache envelope is truncated";
            return std::nullopt;
        }
        const auto bytes = std::string_view {
            reinterpret_cast<const char*>(payload.data()), payload.size()
        };
        if (!bytes.starts_with(kCompiledHirCacheEnvelope)) {
            failure = "compiled-HIR cache envelope version is unsupported";
            return std::nullopt;
        }
        const auto stored_key = bytes.substr(
            kCompiledHirCacheEnvelope.size(), expected_key.size());
        if (stored_key != expected_key
            || bytes[header_size - 1U] != '\n') {
            failure = "compiled-HIR cache payload belongs to another key";
            return std::nullopt;
        }
        return bytes.substr(header_size);
    }

    [[nodiscard]] std::vector<VhdlUnitProvenance>
    vhdl_unit_provenance(const CheckedProject& checked)
    {
        const auto packages = application_detail::vhdl_package_dependencies(
            checked);
        std::vector<VhdlUnitProvenance> result;
        result.reserve(checked.vhdl_hir.units().size());
        for (const auto& unit : checked.vhdl_hir.units()) {
            if (!unit.standard_package_revision.empty()) {
                continue;
            }
            VhdlUnitProvenance item;
            item.unit = unit.id;
            item.standard = unit.standard;
            item.predefined_environment
                = unit.predefined_environment.identity;
            item.compatibility_profile = unit.compatibility_profile;
            for (const auto& dependency : packages) {
                if (dependency.standard != item.standard) {
                    continue;
                }
                const auto selected = std::ranges::any_of(
                    unit.context, [&](const auto& context) {
                        if (context.kind
                            != semantic::vhdl::ContextKind::use_clause) {
                            return false;
                        }
                        return std::ranges::any_of(
                            context.selected_names,
                            [&](const semantic::vhdl::Name& name) {
                                return name.spelling == dependency.package
                                    || name.spelling.starts_with(
                                        dependency.package + ".");
                            });
                    });
                if (selected) {
                    item.package_dependencies.push_back(dependency);
                }
            }
            result.push_back(std::move(item));
        }
        return result;
    }

    [[nodiscard]] diagnostic::SourceSpan diagnostic_span(
        const semantic::Model& model,
        const semantic::SourceSpanId source)
    {
        const auto& span = model.source_spans().at(source.value());
        const auto& file = model.source_files().at(span.file.value());
        diagnostic::SourceSpan result;
        result.path = span.logical_name.empty()
            ? file.physical_name
            : span.logical_name;
        result.begin.line = span.begin.line;
        result.begin.column = span.begin.column;
        result.begin.offset = span.begin.offset;
        result.end.line = span.end.line;
        result.end.column = span.end.column;
        result.end.offset = span.end.offset;
        return result;
    }

    [[nodiscard]] std::optional<frontend::StandardRevision>
    verilog_standard_revision(
        const semantic::Language language,
        const std::string_view standard)
    {
        using Revision = frontend::StandardRevision;
        if (language == semantic::Language::verilog) {
            if (standard == "1995") {
                return Revision::Verilog1995;
            }
            if (standard == "2001") {
                return Revision::Verilog2001;
            }
            if (standard == "2001-noconfig") {
                return Revision::Verilog2001NoConfig;
            }
            if (standard == "2005") {
                return Revision::Verilog2005;
            }
            return std::nullopt;
        }
        if (language != semantic::Language::system_verilog) {
            return std::nullopt;
        }
        if (standard == "2005") {
            return Revision::SystemVerilog2005;
        }
        if (standard == "2009") {
            return Revision::SystemVerilog2009;
        }
        if (standard == "2012") {
            return Revision::SystemVerilog2012;
        }
        if (standard == "2017") {
            return Revision::SystemVerilog2017;
        }
        if (standard == "2023") {
            return Revision::SystemVerilog2023;
        }
        return std::nullopt;
    }

    [[nodiscard]] std::optional<std::string> canonical_cache_payload(
        const semantic::CompiledDesign& design,
        const std::span<const library::SourceNameMapping> mappings,
        diagnostic::Engine& diagnostics)
    {
        return serialize_cache_compiled_hir_bundle_with_source_projection(
            design, mappings, diagnostics);
    }

    /// A VITAL timing-generic annotation of the project as the elaborator
    /// takes it (IEEE 1076.4-2000 5.2), with its indexed ports and RETAIN
    /// values.
    elaboration::TimingGenericAnnotation convert_timing_generic(
        const project::TimingGenericAnnotation& annotation)
    {
        elaboration::TimingGenericAnnotation converted;
        converted.instance = annotation.instance;
        converted.generic = annotation.generic;
        converted.increment = annotation.increment;
        converted.values = annotation.values;
        converted.source = annotation.source;
        converted.retain = annotation.retain;
        converted.interconnect = annotation.interconnect;
        converted.source_instance = annotation.source_instance;
        converted.source_port = annotation.source_port;
        converted.ports.reserve(annotation.ports.size());
        for (const auto& port : annotation.ports) {
            converted.ports.push_back(
                { port.name, port.indexed, port.left, port.right });
        }
        return converted;
    }

} // namespace

std::optional<BuiltProject> build_checked_project(
    const project::Config& config,
    std::optional<CompilationWorkspace> workspace,
    const std::span<const std::filesystem::path> incremental_plugins,
    diagnostic::Engine& diagnostics)
{
    ScopedPhaseProfile phase { "build_checked" };
    if (!workspace) {
        return std::nullopt;
    }
    if (!validate_and_link_vhdl_compiled_environment(
            *workspace, diagnostics, false)) {
        return std::nullopt;
    }
    auto checked = std::optional<CheckedProject> {
        release_compiled_project(std::move(*workspace))
    };
    // Moving the CheckedProject base does not move the derived parser fields.
    // Destroy the compile-local workspace before cache linking, specialization,
    // hierarchy construction, or SimIR lowering begins.
    workspace.reset();
    const auto coverage_exclusions
        = elaboration::make_coverage_external_exclusion_plan(
            config.coverage.exclusions);
    if (!coverage_exclusions.ok()) {
        diagnostics.error(
            std::string {
                elaboration::kCoverageExternalExclusionDiagnostic },
            "external coverage exclusion #"
                + std::to_string(coverage_exclusions.index + 1U)
                + " is invalid: "
                + std::string {
                    elaboration::coverage_external_exclusion_error_name(
                        coverage_exclusions.error) });
        return std::nullopt;
    }
    const auto coverage_identity = artifact::make_code_coverage_artifact_identity(
        code_coverage_enabled(config));
    if (!coverage_identity.ok()) {
        diagnostics.error(
            std::string { artifact::kCodeCoverageArtifactDiagnostic },
            "could not construct the v3 build code-coverage identity");
        return std::nullopt;
    }
    for (const auto& object : checked->objects) {
        if (object.code_coverage != coverage_identity.identity) {
            diagnostics.error(
                std::string { artifact::kCodeCoverageArtifactDiagnostic },
                ".fsimobj code-coverage configuration does not match the "
                "current v3 elaboration request");
            return std::nullopt;
        }
    }
    for (const auto& source_set : config.source_sets) {
        // A design the release governs (it uses the release's UVM library)
        // is checked against the requested release; one using no UVM
        // library is governed by none.
        if (source_set.uvm_release != project::SystemVerilogUvmRelease::none
            && checked->systemverilog_uvm_provenance.release
                != project::SystemVerilogUvmRelease::none
            && source_set.uvm_release
                != checked->systemverilog_uvm_provenance.release) {
            diagnostics.error(
                "FSIM-UVM-VERSION-001",
                "requested UVM release does not match the checked source/object "
                "provenance");
            return std::nullopt;
        }
    }
    std::vector<std::filesystem::path> systemc_plugins;
    std::vector<SystemCLibraryRegistry> systemc_registries;
    std::shared_ptr<systemc::HierarchyRegistry> systemc_hierarchy;
    std::string systemc_plugin_key;
    std::set<std::string> systemc_libraries;
    for (const auto& entry : systemc_requests(config)) {
        systemc_libraries.insert(entry.library);
        std::vector<std::filesystem::path> objects;
        objects.reserve(entry.request.sources.size());
        for (const auto& source : entry.request.sources) {
            systemc::IncrementalCompileRequest compile_request;
            compile_request.source = source;
            compile_request.settings = entry.request.settings;
            compile_request.working_directory = entry.request.working_directory;
            auto compiled = systemc::compile_incremental_object_cached(
                std::move(compile_request), entry.request.cache_directory,
                diagnostics);
            if (!compiled.success) {
                return std::nullopt;
            }
            objects.push_back(std::move(compiled.artifact));
        }
        systemc::IncrementalLinkRequest link_request;
        link_request.objects = objects;
        link_request.logical_library = entry.library;
        link_request.settings = entry.request.settings;
        link_request.working_directory = entry.request.working_directory;
        auto linked = systemc::link_incremental_plugin_cached(
            std::move(link_request), entry.request.cache_directory, diagnostics);
        if (!linked.success) {
            return std::nullopt;
        }
        auto plugin_metadata = systemc::load_incremental_plugin_metadata(
            linked.artifact, diagnostics);
        if (!plugin_metadata) {
            return std::nullopt;
        }
        auto registry = systemc::load_incremental_plugin(
            linked.artifact, diagnostics,
            plugin_metadata->compiler_fingerprint);
        if (!registry) {
            return std::nullopt;
        }
        systemc_plugin_key += entry.library + ":" + plugin_metadata->link_digest + ";";
        systemc_registries.push_back({ entry.library, registry });
        if (!systemc_hierarchy) {
            systemc_hierarchy = registry;
        }
        systemc_plugins.push_back(linked.artifact);
    }
    for (const auto& artifact : incremental_plugins) {
        auto plugin_metadata = systemc::load_incremental_plugin_metadata(
            artifact, diagnostics);
        if (!plugin_metadata) {
            return std::nullopt;
        }
        if (!systemc_libraries.insert(plugin_metadata->logical_library).second) {
            diagnostics.error(
                "FSIM-SC-I006",
                "duplicate SystemC logical-library plug-in '"
                    + plugin_metadata->logical_library + "'");
            return std::nullopt;
        }
        auto registry = systemc::load_incremental_plugin(artifact, diagnostics);
        if (!registry) {
            return std::nullopt;
        }
        systemc_plugin_key += plugin_metadata->logical_library + ":"
            + plugin_metadata->link_digest + ";";
        systemc_registries.push_back(
            { plugin_metadata->logical_library, registry });
        if (!systemc_hierarchy) {
            systemc_hierarchy = registry;
        }
        systemc_plugins.push_back(artifact);
    }
    for (const auto& mapped : checked->mapped_libraries) {
        if (mapped.systemc_plugin.empty() && mapped.systemc_sources.empty()) {
            continue;
        }
        auto plugin_path = mapped.systemc_plugin;
        std::string plugin_identity = mapped.native_fingerprint;
        if (plugin_path.empty()) {
            systemc::PluginCompileRequest request;
            request.sources = mapped.systemc_sources;
            request.logical_library = mapped.library;
            request.settings = config.systemc;
            request.working_directory = config.base_directory;
            request.cache_directory = config.build.cache_path;
            auto compiled = systemc::compile_plugin(request, diagnostics);
            if (!compiled.success) {
                return std::nullopt;
            }
            plugin_path = std::move(compiled.library_path);
            plugin_identity = "portable-source:" + compiled.cache_key;
        }
        auto registry = load_systemc_plugin(plugin_path, diagnostics);
        if (!registry) {
            return std::nullopt;
        }
        systemc_plugin_key += "mapped:" + mapped.library + ":"
            + plugin_identity + ";";
        systemc_registries.push_back({ mapped.library, registry });
        if (!systemc_hierarchy) {
            systemc_hierarchy = registry;
        }
        systemc_plugins.push_back(std::move(plugin_path));
    }
    auto resolution = effective_resolution(
        config, static_cast<const semantic::CompiledDesign&>(*checked));
    const auto tops = selected_tops(config, *checked, diagnostics);
    validate_bindings(
        config, *checked, systemc_registries, diagnostics);
    if (diagnostics.has_error()) {
        return std::nullopt;
    }
    if (config.run.trace_file && config.run.trace_enabled) {
        const auto object_phase = !checked->objects.empty();
        auto request = trace_control_request(config.run,
            object_phase ? TraceControlSurface::NonProjectElaborate
                         : TraceControlSurface::ProjectCli,
            object_phase ? TraceControlPhase::Elaborate
                         : TraceControlPhase::Simulate);
        auto control = apply_trace_control(std::move(request));
        if (!control.ok()) {
            for (const auto& diagnostic : control.diagnostics) {
                application_detail::import_diagnostic(
                    diagnostics, diagnostic);
            }
            return std::nullopt;
        }
        auto snapshot = make_trace_archive_snapshot(
            *control.application, config.base_directory);
        if (checked->trace_archive
            && !trace_archive_profiles_compatible(
                *checked->trace_archive, snapshot)) {
            diagnostics.error(
                "FSIM-TRACE-ARCHIVE-003",
                "current trace request conflicts with archived object or "
                "library profile");
            return std::nullopt;
        }
        checked->trace_archive = std::make_shared<const TraceArchiveSnapshot>(
            std::move(snapshot));
    }
    const auto key = make_cache_key(
        config,
        *checked,
        tops,
        resolution,
        systemc_plugin_key,
        diagnostics);
    if (key.empty()) {
        return std::nullopt;
    }

    const auto source_mappings = compiled_cache_source_mappings(
        *checked, config.base_directory, diagnostics);
    if (!source_mappings) {
        return std::nullopt;
    }
    std::vector<library::SourceNameMapping> consumer_mappings;
    consumer_mappings.reserve(source_mappings->size());
    for (const auto& mapping : *source_mappings) {
        consumer_mappings.push_back(
            { mapping.logical_name, mapping.producer_name });
    }

    compiler::ObjectCache cache(config.build.cache_path / "compiled-hir.sqlite3");
    std::error_code cache_error;
    const auto existing = cache.load(key, cache_error);
    bool hit = false;
    std::string cache_failure;
    if (existing) {
        diagnostic::Engine cache_diagnostics;
        const auto bundle = compiled_hir_cache_bundle(
            *existing, key, cache_failure);
        auto cached = bundle
            ? deserialize_compiled_hir_bundle(
                  *bundle, support::path_to_utf8(cache.path()), cache_diagnostics)
            : std::nullopt;
        if (cached
            && !relocate_compiled_design_sources(
                *cached, consumer_mappings, cache_diagnostics)) {
            cached.reset();
        }
        if (cached
            && effective_resolution(config, *cached) != resolution) {
            cache_failure = "compiled-HIR cache time resolution is inconsistent";
            cached.reset();
        }
        if (cached) {
            // The cache envelope binds the decoded bundle to the complete
            // checked-input/configuration key used for root and binding
            // selection.
            std::vector<semantic::CompiledDesign> inputs;
            inputs.push_back(std::move(*cached));
            auto linked = install_linked_compiled_design(
                *checked, std::move(inputs));
            hit = linked.ok();
            cache_failure = std::move(linked.error);
        }
        if (!hit && cache_failure.empty()
            && !cache_diagnostics.empty()) {
            cache_failure = cache_diagnostics.diagnostics().front().message;
        }
        if (!hit && cache_failure.empty()) {
            cache_failure = "compiled-HIR cache payload is invalid";
        }
    } else if (cache_error != std::errc::no_such_file_or_directory) {
        cache_failure = cache_error.message();
    }
    if (!cache_failure.empty()) {
        std::error_code erase_error;
        (void)cache.erase(key, erase_error);
        diagnostics.warning(
            "FSIM-CACHE-0002",
            "discarded an unreadable or incompatible cache entry: "
                + cache_failure);
    }
    if (!hit) {
        diagnostic::Engine canonical_diagnostics;
        auto canonical_fresh = canonical_cache_payload(
            static_cast<const semantic::CompiledDesign&>(*checked),
            *source_mappings, canonical_diagnostics);
        if (!canonical_fresh) {
            const auto reason = canonical_diagnostics.empty()
                ? std::string { "compiled-HIR serialization failed" }
                : canonical_diagnostics.diagnostics().front().message;
            diagnostics.error(
                "FSIM-CACHE-0003",
                "cannot prepare cache payload: " + reason);
            return std::nullopt;
        }
        const auto cache_payload = compiled_hir_cache_payload(
            key, *canonical_fresh);
        const auto payload_bytes = std::as_bytes(
            std::span<const char> {
                cache_payload.data(), cache_payload.size() });
        if (compiler::object_cache_payload_fits(payload_bytes.size())) {
            cache_error.clear();
            if (!cache.store(key, payload_bytes, cache_error)) {
                diagnostics.error(
                    "FSIM-CACHE-0003",
                    "cannot populate cache: " + cache_error.message());
                return std::nullopt;
            }
        }
    }

    resolution = effective_resolution(
        config, static_cast<const semantic::CompiledDesign&>(*checked));
    if (!validate_declared_time_precisions(
            static_cast<const semantic::CompiledDesign&>(*checked),
            resolution,
            diagnostics)) {
        return std::nullopt;
    }
    if (!systemc_registries.empty()) {
        const auto parsed_resolution = magnitude_and_unit(resolution);
        const auto factor = parsed_resolution
            ? unit_femtoseconds(parsed_resolution->unit)
            : std::nullopt;
        if (!parsed_resolution || !factor
            || parsed_resolution->magnitude == 0
            || parsed_resolution->magnitude
                > std::numeric_limits<std::uint64_t>::max() / *factor) {
            diagnostics.error(
                "FSIM-SC-A007",
                "cannot configure SystemC with project time resolution '"
                    + resolution + "'");
            return std::nullopt;
        }
        for (const auto& entry : systemc_registries) {
            entry.registry->set_time_resolution(
                parsed_resolution->magnitude * *factor);
        }
    }

    auto vhdl_provenance = vhdl_unit_provenance(*checked);
    std::map<std::string, frontend::StandardRevision, std::less<>>
        verilog_unit_revisions;
    std::map<std::string, std::string, std::less<>>
        verilog_unit_compatibility_profiles;
    for (const auto& unit : checked->systemverilog_hir.units()) {
        const auto& semantic_unit = checked->semantics.units().at(
            unit.id.value());
        const auto revision = verilog_standard_revision(
            semantic_unit.language, unit.standard);
        if (!revision) {
            diagnostics.error(
                "FSIM-ELAB-HIR-001",
                "compiled-HIR unit '" + unit.name
                    + "' has an invalid Verilog/SystemVerilog standard '"
                    + unit.standard + "'");
            return std::nullopt;
        }
        const auto identity = unit.library + "::" + unit.name;
        verilog_unit_revisions.insert_or_assign(identity, *revision);
        verilog_unit_compatibility_profiles.insert_or_assign(
            identity, unit.compatibility_profile);
    }
    auto systemverilog_coverage = make_systemverilog_coverage_state(
        checked->systemverilog_hir, checked->semantics);
    select_delay_alternatives(*checked, config.run.delay_mode);
    if (!normalize_delays(
            *checked, resolution, diagnostics)) {
        return std::nullopt;
    }
    checked->refresh_lookup_indexes();
    std::optional<std::vector<elaboration::CoverageHirSource>>
        coverage_sources;
    std::optional<elaboration::CoverageHirContext> coverage_context;
    if (code_coverage_enabled(config)) {
        coverage_sources = make_hir_coverage_sources(
            *checked, config.base_directory, diagnostics);
        if (!coverage_sources) {
            return std::nullopt;
        }
        coverage_context.emplace(
            std::span<const elaboration::CoverageHirSource> {
                *coverage_sources },
            std::span<const project::CoverageFsmHintEntry> {
                config.coverage.fsm_hints });
    }
    auto systemc_instances = construct_systemc_instances(
        tops, systemc_registries, diagnostics);
    if (!systemc_instances) {
        return std::nullopt;
    }
    std::vector<std::uint64_t> systemc_roots;
    systemc_roots.reserve(systemc_instances->size());
    for (const auto& instance : *systemc_instances) {
        systemc_roots.push_back(instance.handle);
    }
    std::vector<elaboration::Binding> bindings;
    bindings.reserve(config.bindings.size());
    for (const auto& binding : config.bindings) {
        bindings.push_back(
            { binding.instance, binding.target, binding.resolver });
    }
    std::unique_ptr<ApplicationSystemCFactoryProvider>
        systemc_provider;
    if (!systemc_registries.empty()) {
        systemc_provider = std::make_unique<ApplicationSystemCFactoryProvider>(
            systemc_registries,
            *systemc_instances,
            systemc_roots);
    }
    std::vector<elaboration::Root> elaboration_roots;
    elaboration_roots.reserve(tops.size());
    for (const auto& top : tops) {
        elaboration::Root root { top.target, top.alias, config.project.generics, { } };
        root.timing_generics.reserve(config.project.timing_generics.size());
        for (const auto& annotation : config.project.timing_generics) {
            root.timing_generics.push_back(
                convert_timing_generic(annotation));
        }
        elaboration_roots.push_back(std::move(root));
    }
    std::unique_ptr<VpiElaborationModules> vpi_modules;
    if (!config.elaboration.vpi_modules.empty()) {
        vpi_modules = register_vpi_user_system_tasks(
            config.elaboration.vpi_modules, diagnostics);
        if (!vpi_modules) {
            return std::nullopt;
        }
    }
    // The bodies of the design's generic-mapped packages (4.9) are those in
    // the design now (13.5: an instantiation does not depend on the body).
    if (!semantic::instantiate_vhdl_package_bodies(*checked, diagnostics)) {
        return std::nullopt;
    }
    const auto elaborate_design = [&] {
        ScopedPhaseProfile elaboration_phase { "elaboration" };
        // Finalize's per-process passes run on the --jobs threads.
        const support::ParallelJobsScope jobs { config.build.jobs };
        return elaboration::elaborate(
            *checked,
            elaboration_roots,
            bindings,
            *systemc_instances,
            systemc_provider.get(),
            config.elaboration.search_libraries,
            coverage_context ? &*coverage_context : nullptr,
            vpi_modules ? vpi_modules->tasks()
                        : std::span<const elaboration::UserSystemTask> { });
    };
    auto elaborated = elaborate_design();
    // A system call elaboration does not know goes to the modules'
    // cbUnresolvedSystf callbacks, which may register it; elaboration then
    // runs again with it (IEEE 1800-2023 38.36.2).
    if (vpi_modules && !elaborated.design) {
        std::set<std::string> asked;
        bool registered = false;
        for (const auto& input : elaborated.diagnostics) {
            if (!input.system_call.empty()
                && asked.insert(input.system_call).second) {
                registered = vpi_modules->resolve(input.system_call)
                    || registered;
            }
        }
        if (registered) {
            elaborated = elaborate_design();
        }
    }
    // SDF backannotation of VITAL timing generics (IEEE 1076.4-2000 5.1.1).
    // The generics are constants of elaboration, so the design is elaborated
    // once to find the cells the SDF files name and again with the annotated
    // generic values.
    bool sdf_vital_applied { };
    if (elaborated.design
        && (!config.project.sdf_inputs.empty()
            || !elaborated.design->sdf_annotation_requests().empty())) {
        std::vector<project::TimingGenericAnnotation> annotations;
        if (!plan_sdf_vital_timing_generics(
                *elaborated.design, config, diagnostics, annotations)) {
            return std::nullopt;
        }
        sdf_vital_applied = true;
        if (!annotations.empty()) {
            for (auto& root : elaboration_roots) {
                root.timing_generics.clear();
                for (const auto& annotation : annotations) {
                    root.timing_generics.push_back(
                        convert_timing_generic(annotation));
                }
            }
            elaborated = elaborate_design();
            // The multiple source mode of an interconnect delay generic
            // (IEEE 1076.4-2000 5.2.7.1.5) needs the drivers of the net,
            // which exist once the design is elaborated.
            if (elaborated.design && !elaborated.vital_wire_locations.empty()) {
                auto state = elaborated.design->state();
                const auto sources = elaboration::apply_vital_wire_sources(
                    state, elaborated.vital_wire_locations);
                for (const auto& failure : sources.failures) {
                    diagnostics.error("FSIM-SDF-VITAL-013", failure);
                }
                if (sources.failures.empty()) {
                    auto rebuilt = elaboration::ElaboratedDesign::from_state(
                        std::move(state));
                    if (!rebuilt) {
                        diagnostics.error("FSIM-SDF-VITAL-013",
                            "the multiple source mode of an interconnect "
                            "delay generic produced an invalid elaborated "
                            "design");
                        return std::nullopt;
                    }
                    elaborated.design = std::move(*rebuilt);
                }
            }
        }
    }
    for (const auto& input : elaborated.messages) {
        application_detail::import_diagnostic(diagnostics, input);
    }
    for (const auto& input : elaborated.diagnostics) {
        const auto source = intern_semantic_span(
            checked->semantics, input.span);
        diagnostics.error(
            input.code,
            input.message,
            diagnostic_span(checked->semantics, source));
    }
    if (!elaborated.design || diagnostics.has_error()) {
        return std::nullopt;
    }
    if (coverage_context) {
        std::vector<elaboration::CoverageInventorySource> sources;
        sources.reserve(coverage_sources->size());
        for (const auto& source : *coverage_sources) {
            sources.push_back(source.inventory);
        }
        std::vector<elaboration::CoverageInstanceInventoryDraft> instances;
        instances.reserve(elaborated.design->specializations().size());
        const elaboration::CoverageInventoryLimits coverage_limits;
        std::size_t total_points { };
        for (const auto& specialization :
            elaborated.design->specializations()) {
            auto discovered = elaboration::discover_hir_module_coverage_points(
                *checked, specialization, *coverage_sources,
                coverage_limits.maximum_points - total_points,
                &*coverage_exclusions.plan);
            if (!discovered.ok()) {
                diagnostics.error("FSIM-COV-008",
                    "cannot discover module-procedural coverage points for '"
                        + specialization.instance + "' (error "
                        + std::to_string(static_cast<int>(discovered.error))
                        + ")");
                return std::nullopt;
            }
            total_points += discovered.draft.points.size();
            instances.push_back(std::move(discovered.draft));
        }
        const auto attached = elaborated.design->attach_code_coverage_inventory(
            sources, instances);
        if (!attached.ok()) {
            diagnostics.error("FSIM-COV-008",
                "cannot attach module-procedural coverage inventory (error "
                    + std::to_string(static_cast<int>(attached.error))
                    + ")");
            return std::nullopt;
        }
        const auto bound = elaborated.design->bind_hir_code_coverage_hits();
        if (!bound.ok()) {
            diagnostics.error("FSIM-COV-008",
                "cannot bind module-procedural coverage hits (error "
                    + std::to_string(static_cast<int>(bound.error))
                    + ")");
            return std::nullopt;
        }
    }
    // BD2 E1 R2: the selected generated classes by (declaration identity,
    // generate owner, declaration scope, origin), built once.
    std::set<std::tuple<std::string_view, std::uint32_t, std::uint32_t,
        std::uint32_t>>
        selected_classes;
    for (const auto& selection : elaborated.selected_systemverilog_classes) {
        selected_classes.emplace(selection.declaration_identity,
            selection.generate_owner.value(),
            selection.declaration_scope.value(), selection.origin.value());
    }
    // The first class (table order) whose class_declaration_identity is
    // `identity` (hub index, exact).
    const auto class_with_declaration_identity
        = [&](const std::string_view identity)
        -> const semantic::sv::ClassDeclaration* {
        const auto positions
            = checked->systemverilog_classes_with_declaration_identity(identity);
        return positions.empty()
            ? nullptr
            : &checked->systemverilog_hir.classes()[positions.front()];
    };
    const auto generated_class_is_selected =
        [&](const semantic::sv::ClassSpecialization& specialization) {
          const auto* const declaration = class_with_declaration_identity(
              specialization.declaration_identity);
          if (semantic::detail::verify_lookup_shadow()) {
              // BD2 E2 shadow (verify only): the 2ca63ec8 find_if over every
              // class.
              const auto old_declaration = std::ranges::find_if(
                  checked->systemverilog_hir.classes(),
                  [&](const auto& candidate) {
                    return semantic::sv::class_declaration_identity(candidate)
                        == specialization.declaration_identity;
                  });
              const auto* const old_answer
                  = old_declaration
                      == checked->systemverilog_hir.classes().end()
                  ? nullptr
                  : &*old_declaration;
              if (old_answer != declaration) {
                  semantic::detail::lookup_shadow_mismatch(
                      "application_build.cpp:generated_class_is_selected: "
                      "class by declaration identity");
              }
          }
          if (declaration == nullptr || !declaration->generate_owner) {
              return true;
          }
          const bool selected = selected_classes.contains(
              { specialization.declaration_identity,
                  declaration->generate_owner->value(),
                  declaration->scope.value(), declaration->origin.value() });
          if (semantic::detail::verify_lookup_shadow()) {
              // BD2 E2 shadow (verify only): the 2ca63ec8 any_of.
              const bool old_selected = std::ranges::any_of(
                  elaborated.selected_systemverilog_classes,
                  [&](const auto& selection) {
                    return selection.declaration_identity
                            == specialization.declaration_identity
                        && selection.generate_owner
                            == *declaration->generate_owner
                        && selection.declaration_scope == declaration->scope
                        && selection.origin == declaration->origin;
                  });
              if (old_selected != selected) {
                  semantic::detail::lookup_shadow_mismatch(
                      "application_build.cpp:generated_class_is_selected: "
                      "selected generated class");
              }
          }
          return selected;
        };
    std::erase_if(
        checked->compiled_systemverilog_class_specializations,
        [&](const auto& specialization) {
          return !generated_class_is_selected(specialization);
        });
    // The specializations of types whose actuals read the parameters of
    // their instance (IEEE 1800-2023 8.25, 23.2.2) join the design's.
    if (elaborated.instance_class_specializations) {
        // BD2 E1 R2: known specialization identities, kept current as
        // specializations are appended.
        std::unordered_set<std::string> known_identities;
        for (const auto& known :
            checked->compiled_systemverilog_class_specializations) {
            known_identities.insert(known.specialization_identity);
        }
        for (const auto& specialization :
            *elaborated.instance_class_specializations) {
            const bool added
                = known_identities.insert(specialization.specialization_identity)
                      .second;
            if (semantic::detail::verify_lookup_shadow()) {
                // BD2 E2 shadow (verify only): the 2ca63ec8 none_of.
                const bool old_added = std::ranges::none_of(
                    checked->compiled_systemverilog_class_specializations,
                    [&](const auto& known) {
                        return known.specialization_identity
                            == specialization.specialization_identity;
                    });
                if (old_added != added) {
                    semantic::detail::lookup_shadow_mismatch(
                        "application_build.cpp:build_checked_project: "
                        "instance class specialization already known");
                }
            }
            if (added) {
                checked->compiled_systemverilog_class_specializations
                    .push_back(specialization);
            }
        }
    }
    std::unordered_set<std::string_view> declared_identities;
    for (const auto& specialization :
        checked->compiled_systemverilog_class_specializations) {
        declared_identities.insert(specialization.declaration_identity);
    }
    for (const auto& selection :
        elaborated.selected_systemverilog_classes) {
        if (semantic::detail::verify_lookup_shadow()) {
            // BD2 E2 shadow (verify only): the 2ca63ec8 none_of.
            const bool old_missing = std::ranges::none_of(
                checked->compiled_systemverilog_class_specializations,
                [&](const auto& specialization) {
                  return specialization.declaration_identity
                      == selection.declaration_identity;
                });
            if (old_missing
                != !declared_identities.contains(selection.declaration_identity)) {
                semantic::detail::lookup_shadow_mismatch(
                    "application_build.cpp:build_checked_project: selected "
                    "class has a specialization");
            }
        }
        if (!declared_identities.contains(selection.declaration_identity)) {
            diagnostics.error(
                "FSIM-ELAB-GEN-015",
                "selected generated class '"
                    + selection.declaration_identity
                    + "' has no compiled-HIR specialization");
        }
    }
    if (diagnostics.has_error()) {
        return std::nullopt;
    }
    if (!systemc_registries.empty()) {
        try {
            const auto bind_object =
                [&](const std::uint64_t handle, const std::uint32_t signal) {
                    const auto registry = systemc_provider->registry_for_handle(handle);
                    if (!registry) {
                        throw std::logic_error {
                            "SystemC object has no owning logical-library plug-in"
                        };
                    }
                    registry->bind_runtime_object(handle, signal);
                };
            for (const auto& instance :
                elaborated.design->systemc_instances()) {
                for (const auto& port : instance.ports) {
                    bind_object(port.native_handle, port.signal);
                }
                for (const auto& event : instance.events) {
                    bind_object(event.native_handle, event.signal);
                }
                for (const auto& signal : instance.internal_signals) {
                    bind_object(signal.native_handle, signal.signal);
                }
                for (const auto& export_object : instance.exports) {
                    bind_object(
                        export_object.native_handle, export_object.signal);
                }
            }
        } catch (const std::exception& error) {
            diagnostics.error(
                "FSIM-SC-A006",
                "cannot bind SystemC objects to the common runtime: "
                    + std::string { error.what() });
            return std::nullopt;
        }
        try {
            for (const auto& entry : systemc_registries) {
                std::vector<std::uint64_t> roots;
                std::ranges::copy_if(
                    systemc_roots,
                    std::back_inserter(roots),
                    [&](const auto handle) {
                        return entry.registry->owns_handle(handle);
                    });
                entry.registry->complete_elaboration(roots);
            }
        } catch (const std::exception& error) {
            diagnostics.error(
                "FSIM-SC-A008",
                "cannot complete SystemC elaboration: "
                    + std::string { error.what() });
            return std::nullopt;
        }
    }

    // Keep the sorted runtime path snapshots alive across both DesignIR
    // projection passes. The elaborated design is immutable at this boundary.
    std::optional<ScopedPhaseProfile> design_ir_phase;
    design_ir_phase.emplace("design_ir_build");
    const auto runtime_paths
        = make_runtime_path_views(*elaborated.design);
    auto design_ir = build_design_ir(
        *checked, *elaborated.design, runtime_paths);
    design_ir_phase.emplace("design_ir_checks");
    if (!design_ir.valid(checked->semantics)) {
        throw std::logic_error { "constructed an internally invalid DesignIR" };
    }
    if (!valid_runtime_projection(
            design_ir, *elaborated.design, runtime_paths)) {
        throw std::logic_error { "constructed an incomplete DesignIR projection" };
    }
    design_ir_phase.emplace("specialization_keys");
    if (!elaborated.design->rebind_path_table(
            design_ir.hierarchy_paths())) {
        throw std::logic_error { "constructed inconsistent hierarchy paths" };
    }
    auto specialization_cache_keys = make_specialization_cache_keys(
        config,
        *checked,
        design_ir,
        systemc_plugin_key,
        diagnostics);
    if (!specialization_cache_keys) {
        return std::nullopt;
    }
    design_ir_phase.reset();
    const auto selected_seed = config.project.random_seed
        ? entropy_seed()
        : config.project.seed;
    std::vector<std::shared_ptr<systemc::HierarchyRegistry>>
        systemc_hierarchies;
    systemc_hierarchies.reserve(systemc_registries.size());
    for (const auto& entry : systemc_registries) {
        systemc_hierarchies.push_back(entry.registry);
    }
    std::vector<MappedLibraryProvenance> mapped_libraries;
    mapped_libraries.reserve(checked->mapped_libraries.size());
    for (const auto& mapped : checked->mapped_libraries) {
        auto& provenance = mapped_libraries.emplace_back(MappedLibraryProvenance {
            mapped.library, mapped.metadata_digest, mapped.unit_checksums,
            mapped.native_accepted, mapped.native_kind,
            mapped.native_fingerprint, { }, mapped.vhdl_package_dependencies });
        for (const auto& settings : mapped.source_settings) {
            if (settings.language == project::Language::systemc) {
                continue;
            }
            MappedLibraryProvenance::Input input {
                std::string { project::to_string(settings.language) },
                settings.standard,
                settings.language == project::Language::vhdl
                    ? vhdl_compatibility_profile(settings.vhdl_compatibility)
                    : project::compatibility_profile(
                          settings.compatibility_switches) };
            if (std::ranges::none_of(provenance.inputs, [&](const auto& known) {
                    return known.language == input.language
                        && known.standard == input.standard
                        && known.compatibility_profile
                            == input.compatibility_profile;
                })) {
                provenance.inputs.push_back(std::move(input));
            }
        }
    }
    auto result = BuiltProject {
        std::move(*elaborated.design),
        std::move(design_ir),
        std::move(checked->semantics),
        std::move(checked->systemverilog_hir),
        std::move(checked->vhdl_hir),
        key,
        resolution,
        config.build.cache_path,
        config.build.optimization,
        std::move(*specialization_cache_keys),
        std::move(systemc_plugins),
        std::move(systemc_hierarchy),
        std::move(systemc_roots),
        selected_seed,
        config.project.random_seed,
        hit,
        config.base_directory,
        std::move(systemc_hierarchies),
        std::move(mapped_libraries),
        std::move(checked->objects),
        std::move(checked->systemverilog_uvm_provenance), { },
        std::move(checked->compiled_systemverilog_class_specializations),
        std::move(systemverilog_coverage), std::nullopt, { },
        std::move(verilog_unit_revisions),
        std::move(verilog_unit_compatibility_profiles), { }, { }
    };
    result.vhdl_unit_provenance = std::move(vhdl_provenance);
    result.trace_archive = std::move(checked->trace_archive);
    result.code_coverage_enabled = code_coverage_enabled(config);
    result.sdf_vital_applied = sdf_vital_applied;
    return result;
}

std::optional<BuiltProject> build_project(
    const project::Config& config,
    diagnostic::Engine& diagnostics)
{
    ScopedPhaseProfile phase { "project_build" };
    auto workspace = [&] {
        ScopedPhaseProfile check_phase { "project_check" };
        return check_project_workspace(config, diagnostics);
    }();
    return build_checked_project(
        config, std::move(workspace), { }, diagnostics);
}

std::optional<BuiltProject> build_objects(
    const project::Config& config,
    const std::span<const std::filesystem::path> objects,
    diagnostic::Engine& diagnostics)
{
    return build_objects(config, objects, { }, diagnostics);
}

std::optional<BuiltProject> build_objects(
    const project::Config& config,
    const std::span<const std::filesystem::path> objects,
    const std::span<const std::filesystem::path> systemc_plugins,
    diagnostic::Engine& diagnostics)
{
    std::optional<CompilationWorkspace> checked;
    if (objects.empty()) {
        CompilationWorkspace empty;
        inject_vhdl_standard_libraries(
            empty, diagnostics, load_precompiled_standard_libraries);
        empty.semantics = build_semantic_model(
            empty.parsed, empty.hdl_sources, empty.systemc_sources,
            empty.standard_sources);
        empty.vhdl_hir = build_vhdl_hir(empty.parsed, empty.semantics);
        empty.systemverilog_hir = build_systemverilog_hir(empty.parsed, empty.semantics);
        checked = std::move(empty);
    } else {
        ScopedPhaseProfile decode_phase { "object_decode" };
        // An object compiled against a precompiled UVM library (owner
        // D2-Q9) loads with that library's objects.
        std::vector<std::filesystem::path> inputs;
        std::optional<project::SystemVerilogUvmRelease> uvm_release;
        bool holds_uvm_library { };
        for (const auto& object : objects) {
            diagnostic::Engine ignored;
            const auto metadata = artifact::load_object_metadata(object, ignored);
            if (!metadata) {
                continue;
            }
            holds_uvm_library = holds_uvm_library || metadata->library == uvm_library_name;
            const auto release
                = project::parse_systemverilog_uvm_release(metadata->uvm_release);
            if (release && *release != project::SystemVerilogUvmRelease::none) {
                uvm_release = *release;
            }
        }
        if (uvm_release && !holds_uvm_library) {
            inputs = uvm_library_object_paths(*uvm_release, diagnostics);
            if (inputs.empty()) {
                return std::nullopt;
            }
        }
        inputs.insert(inputs.end(), objects.begin(), objects.end());
        checked = load_object_workspace(
            inputs, diagnostics, true, config.base_directory);
    }
    return build_checked_project(
        config, std::move(checked), systemc_plugins, diagnostics);
}

std::optional<BuiltProject> application_detail::build_workspace_objects(
    const project::Config& config,
    const std::span<const WorkspaceObjectSelection> objects,
    const std::span<const std::filesystem::path> systemc_plugins,
    diagnostic::Engine& diagnostics)
{
    const bool mapped = !config.library_mappings.empty();
    if (std::ranges::none_of(objects, [](const auto& object) {
            return !object.active_units.empty();
        })) {
        if (!mapped) {
            return build_objects(config, { }, systemc_plugins, diagnostics);
        }
        // Every unit comes from exported libraries: the source check path
        // imports them with no sources of its own.
        return build_checked_project(config,
            check_project_workspace(config, diagnostics), systemc_plugins,
            diagnostics);
    }
    auto workspace = [&] {
        ScopedPhaseProfile decode_phase { "object_decode" };
        return load_workspace_objects(objects, diagnostics, true,
            config.base_directory, mapped ? &config : nullptr);
    }();
    return build_checked_project(config, std::move(workspace),
        systemc_plugins, diagnostics);
}

} // namespace fsim::app
