// SPDX-License-Identifier: Apache-2.0
#include "application_internal.hpp"
#include "application_path_resolution.hpp"
#include "application_systemc_bridge.hpp"
#include "application_phase_profile.hpp"
#include "application_workspace_internal.hpp"
#include "application_sdf_session.hpp"
#include "application_sdf_vital_generics.hpp"
#include "application_hierarchy_path_codec.hpp"
#include "../elaboration/elaborated_design_process_access.hpp"
#include "../systemc/producer_fingerprint.hpp"

#include "fsim/app/artifact_phase.hpp"
#include "fsim/app/design_artifact.hpp"
#include "fsim/app/sdf_phase_persistence.hpp"
#include "fsim/artifact/container.hpp"
#include "fsim/artifact/design.hpp"
#include "fsim/artifact/object.hpp"
#if defined(FSIM_HAS_LLVM)
#include "fsim/compiler/static_kernel_codegen.hpp"
#endif
#include "fsim/semantic/compiled_design_linker.hpp"
#include "fsim/support/native_filesystem.hpp"
#include "fsim/support/parallel_for.hpp"
#include "fsim/support/path.hpp"
#include "fsim/support/trace.hpp"
#include "fsim/support/payload_checksum.hpp"
#include "fsim/support/sha256.hpp"
#include "fsim/support/teardown.hpp"
#include "fsim/systemc/scv_artifact.hpp"
#include "fsim/version.hpp"

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <iostream>
#include <array>
#include <iterator>
#include <limits>
#include <map>
#include <set>
#include <thread>
#include <unordered_map>

namespace fsim::app {
namespace {

    [[nodiscard]] bool has_verilog_design_unit_provenance(
        const semantic::Unit& unit) noexcept
    {
        const auto has_verilog_language
            = unit.language == semantic::Language::verilog
            || unit.language == semantic::Language::system_verilog;
        return has_verilog_language
            && unit.kind
                != semantic::UnitKind::systemverilog_compilation_unit;
    }

    // A payload of the .fsimdesign container, verified against both the
    // container's checksum and the design index.
    std::optional<std::string> read_design_payload(
        artifact::ContainerReader& design,
        const std::filesystem::path& artifact,
        const std::string_view checksum,
        diagnostic::Engine& diagnostics,
        const std::optional<std::uint64_t> maximum_bytes = std::nullopt,
        const std::string_view budget_label
            = "compiled-HIR decode byte budget")
    {
        const auto name = support::path_to_utf8(artifact);
        std::string error;
        const auto entry = design.entry(name, error);
        if (!entry) {
            diagnostics.error("FSIM-ART-0014",
                "cannot read .fsimdesign payload: " + name
                    + (error.empty() ? " is missing" : ": " + error));
            return std::nullopt;
        }
        if (maximum_bytes && entry->size > *maximum_bytes) {
            diagnostics.error("FSIM-ART-0014",
                "cannot size .fsimdesign payload exceeding the "
                    + std::string { budget_label } + ": " + name);
            return std::nullopt;
        }
        auto bytes = design.read(name, entry->size, error);
        if (!bytes) {
            diagnostics.error("FSIM-ART-0014",
                "cannot read .fsimdesign payload: " + name + ": " + error);
            return std::nullopt;
        }
        // The container verified its own checksum; an index spelled the same
        // way needs no second pass.
        if (entry->checksum != checksum
            && !support::payload_checksum_matches(*bytes, checksum)) {
            diagnostics.error("FSIM-ART-0014",
                ".fsimdesign payload checksum mismatch: " + name);
            return std::nullopt;
        }
        return bytes;
    }

    // Verifies a payload that is decoded incrementally; returns its size.
    std::optional<std::uint64_t> verify_design_payload(
        artifact::ContainerReader& design,
        const std::filesystem::path& artifact,
        const std::string_view checksum,
        diagnostic::Engine& diagnostics)
    {
        const auto name = support::path_to_utf8(artifact);
        std::string error;
        const auto entry = design.entry(name, error);
        if (!entry
            || entry->size > static_cast<std::uint64_t>(
                std::numeric_limits<std::streamsize>::max())) {
            diagnostics.error("FSIM-ART-0014",
                "cannot open or size .fsimdesign payload: " + name
                    + (error.empty() ? std::string { } : ": " + error));
            return std::nullopt;
        }
        const bool same_index = entry->checksum == checksum;
        support::PayloadChecksumVerifier digest { checksum };
        if (!design.read_chunks(name, [&](const std::string_view chunk) {
                if (!same_index)
                    digest.update(chunk);
                return true;
            }, error)) {
            diagnostics.error("FSIM-ART-0014",
                "cannot read .fsimdesign payload: " + name + ": " + error);
            return std::nullopt;
        }
        if (!same_index && !digest.matches()) {
            diagnostics.error("FSIM-ART-0014",
                ".fsimdesign payload checksum mismatch: " + name);
            return std::nullopt;
        }
        return entry->size;
    }

    // BD2 E1 R2: the unit of the first specialization of each instance,
    // built once per metadata pass.
    using SpecializationUnits
        = std::unordered_map<std::string_view, std::string_view>;

    SpecializationUnits specialization_units(const BuiltProject& project)
    {
        SpecializationUnits result;
        for (const auto& specialization : project.design.specializations()) {
            result.emplace(std::string_view { specialization.instance },
                std::string_view { specialization.unit });
        }
        return result;
    }

    std::string selected_root_identity(
        const SpecializationUnits& units,
        const std::string_view alias,
        const std::string_view fallback)
    {
        const auto found = units.find(alias);
        return std::string { found == units.end() ? fallback : found->second };
    }

    const artifact::DesignPayload* payload_by_kind(
        const artifact::DesignMetadata& metadata,
        const std::string_view kind)
    {
        const auto found = std::ranges::find_if(
            metadata.payloads,
            [&](const auto& payload) { return payload.kind == kind; });
        return found == metadata.payloads.end() ? nullptr : &*found;
    }

    std::optional<std::pair<std::string, std::string>> systemc_target(
        const std::string_view target)
    {
        constexpr std::string_view prefix = "systemc:";
        if (!target.starts_with(prefix)) {
            return std::nullopt;
        }
        const auto body = target.substr(prefix.size());
        const auto separator = body.find('.');
        if (separator == std::string_view::npos || separator == 0
            || separator + 1 == body.size()) {
            return std::nullopt;
        }
        return std::pair {
            std::string { body.substr(0, separator) },
            std::string { body.substr(separator + 1) }
        };
    }

    struct RehydratedSystemC {
        std::vector<std::filesystem::path> native_plugins;
        std::vector<std::shared_ptr<systemc::HierarchyRegistry>> registries;
        std::vector<std::uint64_t> roots;
    };

    // An embedded plug-in is written out as a .fsimscplugin in a private
    // directory that is removed when the process exits; the snapshot itself
    // stays one file.
    std::optional<std::filesystem::path> extract_embedded_plugin(
        artifact::ContainerReader& design,
        const artifact::DesignMetadata& metadata,
        const artifact::DesignSystemCPlugin& record,
        diagnostic::Engine& diagnostics)
    {
        std::array<std::optional<std::string>, 2> bytes;
        for (std::size_t part = 0; part < bytes.size(); ++part) {
            const auto* index = payload_by_kind(metadata,
                (part == 0 ? "systemc-plugin-metadata:" : "systemc-plugin-native:")
                    + record.logical_library);
            if (index != nullptr) {
                bytes[part] = read_design_payload(
                    design, index->artifact, index->checksum, diagnostics);
            }
            if (!bytes[part]) {
                if (!diagnostics.has_error()) {
                    diagnostics.error("FSIM-ART-0014",
                        ".fsimdesign is missing an embedded SystemC plug-in payload");
                }
                return std::nullopt;
            }
        }
        auto plugin = systemc_bridge().deserialize_incremental_plugin_metadata(
            *bytes[0], "embedded " + record.logical_library, diagnostics);
        if (!plugin) {
            return std::nullopt;
        }
        std::string error;
        const auto directory = systemc_bridge().private_native_directory(error);
        if (!directory) {
            diagnostics.error("FSIM-ART-0014", std::move(error));
            return std::nullopt;
        }
        const auto path = *directory / (record.logical_library + ".fsimscplugin");
        if (!systemc_bridge().publish_incremental_plugin(path, *plugin, *bytes[1], diagnostics)) {
            return std::nullopt;
        }
        return path;
    }

    std::optional<RehydratedSystemC> rehydrate_systemc(
        artifact::ContainerReader& design,
        const std::filesystem::path& directory,
        const artifact::DesignMetadata& metadata,
        elaboration::ElaboratedDesign& runtime,
        semantic::design::DesignIr& design_ir,
        diagnostic::Engine& diagnostics)
    {
        if (metadata.systemc_plugins.empty()) {
            if (!runtime.systemc_instances().empty()
                || !runtime.systemc_processes().empty()
                || !runtime.systemc_objects().empty()) {
                diagnostics.error(
                    "FSIM-ART-0014",
                    ".fsimdesign contains SystemC runtime state without embedded plug-ins");
                return std::nullopt;
            }
            return RehydratedSystemC { };
        }
        const auto process_rows
            = elaboration::detail::ElaboratedDesignProcessAccess::process_table(
                runtime);
        auto state = process_rows
            ? elaboration::detail::ElaboratedDesignProcessAccess::artifact_state(
                  runtime)
            : runtime.state();

        project::SystemCSection host_settings;
        diagnostic::Engine fingerprint_diagnostics;
        const auto current_fingerprint = systemc_bridge().plugin_producer_fingerprint(
            host_settings, directory.parent_path().empty()
                ? std::filesystem::path { "." } : directory.parent_path(),
            fingerprint_diagnostics);
        if (!current_fingerprint) {
            diagnostics.error(
                "FSIM-ART-0014",
                "cannot establish the current SystemC upstream/compiler/"
                "standard-library/bridge producer identity");
            return std::nullopt;
        }

        RehydratedSystemC result;
        std::map<std::string, std::shared_ptr<systemc::HierarchyRegistry>> by_library;
        for (const auto& record : metadata.systemc_plugins) {
            if (!systemc_bridge().validate_scv_artifact_compatibility(
                    record.scv_compatibility,
                    "embedded .fsimdesign SystemC plug-in", diagnostics)) {
                return std::nullopt;
            }
            const auto extracted = extract_embedded_plugin(
                design, metadata, record, diagnostics);
            if (!extracted) {
                return std::nullopt;
            }
            const auto& plugin_artifact = *extracted;
            auto plugin_metadata = systemc_bridge().load_incremental_plugin_metadata(
                plugin_artifact, diagnostics);
            if (!plugin_metadata) {
                return std::nullopt;
            }
            const auto metadata_bytes = systemc_bridge().serialize_incremental_plugin_metadata(*plugin_metadata);
            std::vector<std::string> factories;
            for (const auto& factory : plugin_metadata->factories) {
                factories.push_back(factory.name);
            }
            if (plugin_metadata->logical_library != record.logical_library
                || plugin_metadata->input_digest != record.input_digest
                || plugin_metadata->link_digest != record.link_digest
                || plugin_metadata->compiler_fingerprint
                    != record.compiler_fingerprint
                || plugin_metadata->scv_compatibility
                    != record.scv_compatibility
                || plugin_metadata->library_checksum != record.library_checksum
                || support::Sha256::hex(support::Sha256::digest(metadata_bytes))
                    != record.metadata_checksum
                || factories != record.factories) {
                diagnostics.error(
                    "FSIM-ART-0014",
                    "embedded SystemC plug-in metadata disagrees with design provenance");
                return std::nullopt;
            }
            if (record.compiler_fingerprint != *current_fingerprint) {
                diagnostics.error(
                    "FSIM-ART-0014",
                    "embedded SystemC plug-in producer identity is stale or "
                    "incompatible with the current upstream source, compiler, "
                    "standard library, or bridge (embedded "
                        + record.compiler_fingerprint + ", current "
                        + *current_fingerprint + ")");
                return std::nullopt;
            }
            auto registry = systemc_bridge().load_incremental_plugin(
                plugin_artifact, diagnostics, *current_fingerprint);
            if (!registry
                || !by_library.emplace(record.logical_library, registry).second) {
                if (!diagnostics.has_error()) {
                    diagnostics.error(
                        "FSIM-ART-0014",
                        "duplicate embedded SystemC logical library '"
                            + record.logical_library + "'");
                }
                return std::nullopt;
            }
            result.native_plugins.push_back(plugin_artifact);
            result.registries.push_back(std::move(registry));
        }

        const auto resolution = application_detail::magnitude_and_unit(
            metadata.time_resolution);
        const auto factor = resolution
            ? application_detail::unit_femtoseconds(resolution->unit)
            : std::nullopt;
        if (!resolution || !factor || resolution->magnitude == 0
            || resolution->magnitude
                > std::numeric_limits<std::uint64_t>::max() / *factor) {
            diagnostics.error(
                "FSIM-ART-0014",
                "cannot restore SystemC time resolution '"
                    + metadata.time_resolution + "'");
            return std::nullopt;
        }
        for (const auto& registry : result.registries) {
            registry->set_time_resolution(resolution->magnitude * *factor);
        }

        std::set<std::string> instance_paths;
        for (const auto& instance : state.systemc_instances) {
            instance_paths.insert(instance.instance);
        }
        // BD2 E1 R2: a parent is an instance path that is a prefix of `path`
        // ending just before a '.', so each '.' of the path is tried once.
        const auto has_systemc_parent = [&](const std::string& path) {
            for (auto dot = path.find('.'); dot != std::string::npos;
                dot = path.find('.', dot + 1U)) {
                if (instance_paths.contains(path.substr(0U, dot))) {
                    return true;
                }
            }
            return false;
        };
        const auto checked_systemc_parent = [&](const std::string& path) {
            const auto indexed = has_systemc_parent(path);
            return indexed;
        };
        std::map<std::string, std::uint64_t> new_handles_by_path;
        std::unordered_map<std::uint64_t, std::string> old_paths_by_handle;
        const auto remember = [&](const std::uint64_t handle, std::string path) {
            if (handle != 0) {
                old_paths_by_handle.emplace(handle, std::move(path));
            }
        };
        for (const auto& object : state.systemc_objects) {
            remember(object.native_handle, object.name);
        }
        for (const auto& instance : state.systemc_instances) {
            remember(instance.native_handle, instance.instance);
            for (const auto& port : instance.ports) {
                remember(port.native_handle, instance.instance + "." + port.name);
            }
            for (const auto& event : instance.events) {
                remember(event.native_handle, instance.instance + "." + event.name);
            }
            for (const auto& channel : instance.primitive_channels) {
                remember(channel.native_handle, instance.instance + "." + channel.name);
            }
            for (const auto& signal : instance.internal_signals) {
                remember(signal.native_handle, instance.instance + "." + signal.name);
            }
            for (const auto& export_object : instance.exports) {
                remember(
                    export_object.native_handle,
                    instance.instance + "." + export_object.name);
            }
        }

        for (const auto& instance : state.systemc_instances) {
            if (checked_systemc_parent(instance.instance)) {
                continue;
            }
            const auto target = systemc_target(instance.target);
            if (!target) {
                diagnostics.error(
                    "FSIM-ART-0014",
                    "serialized SystemC instance has an invalid target '"
                        + instance.target + "'");
                return std::nullopt;
            }
            const auto found = by_library.find(target->first);
            if (found == by_library.end()) {
                diagnostics.error(
                    "FSIM-ART-0014",
                    "serialized SystemC instance requires missing logical library '"
                        + target->first + "'");
                return std::nullopt;
            }
            std::string error;
            auto module = found->second->instantiate(
                target->second, instance.instance, 0,
                instance.construction_values, error);
            if (!module) {
                diagnostics.error(
                    "FSIM-ART-0014",
                    "cannot reconstruct SystemC instance '" + instance.instance
                        + "': " + error);
                return std::nullopt;
            }
            result.roots.push_back(module->handle);
            std::vector<std::uint64_t> pending { module->handle };
            while (!pending.empty()) {
                const auto handle = pending.back();
                pending.pop_back();
                const auto info = found->second->object_info(handle);
                if (!info || !new_handles_by_path.emplace(info->path, handle).second) {
                    diagnostics.error(
                        "FSIM-ART-0014",
                        "reconstructed SystemC hierarchy has duplicate or missing object metadata");
                    return std::nullopt;
                }
                for (const auto& child : found->second->child_objects(handle)) {
                    pending.push_back(child.handle);
                }
            }
        }

        std::unordered_map<std::uint64_t, std::uint64_t> handle_map;
        for (const auto& [old_handle, path] : old_paths_by_handle) {
            const auto found = new_handles_by_path.find(path);
            if (found == new_handles_by_path.end()) {
                diagnostics.error(
                    "FSIM-ART-0014",
                    "reconstructed SystemC hierarchy is missing object '" + path + "'");
                return std::nullopt;
            }
            handle_map.emplace(old_handle, found->second);
        }
        const auto remap = [&](std::uint64_t& handle) {
            if (handle == 0) {
                return true;
            }
            const auto found = handle_map.find(handle);
            if (found == handle_map.end()) {
                return false;
            }
            handle = found->second;
            return true;
        };
        const auto require_remap = [&](std::uint64_t& handle) {
            if (remap(handle)) {
                return true;
            }
            diagnostics.error(
                "FSIM-ART-0014",
                "reconstructed SystemC hierarchy cannot remap native handle "
                    + std::to_string(handle));
            return false;
        };
        for (auto& instance : state.systemc_instances) {
            if (!require_remap(instance.native_handle)) {
                return std::nullopt;
            }
            for (auto& port : instance.ports) {
                if (!require_remap(port.native_handle)) {
                    return std::nullopt;
                }
            }
            for (auto& event : instance.events) {
                if (!require_remap(event.native_handle)) {
                    return std::nullopt;
                }
            }
            for (auto& channel : instance.primitive_channels) {
                if (!require_remap(channel.native_handle)) {
                    return std::nullopt;
                }
            }
            for (auto& signal : instance.internal_signals) {
                if (!require_remap(signal.native_handle)) {
                    return std::nullopt;
                }
            }
            for (auto& export_object : instance.exports) {
                if (!require_remap(export_object.native_handle)) {
                    return std::nullopt;
                }
            }
        }
        for (auto& process : state.systemc_processes) {
            if (!require_remap(process.native_handle)) {
                return std::nullopt;
            }
        }
        for (auto& object : state.systemc_objects) {
            if (!require_remap(object.native_handle)) {
                return std::nullopt;
            }
        }
        for (auto& object : design_ir.mutable_objects()) {
            if (object.native_handle != 0 && !require_remap(object.native_handle)) {
                return std::nullopt;
            }
        }
        for (auto& boundary : design_ir.mutable_boundaries()) {
            if (boundary.native_handle != 0
                && !require_remap(boundary.native_handle)) {
                return std::nullopt;
            }
        }
        auto rebuilt
            = elaboration::detail::ElaboratedDesignProcessAccess::from_state(
                std::move(state), process_rows);
        if (!rebuilt) {
            diagnostics.error(
                "FSIM-ART-0014",
                "remapped SystemC runtime state is structurally invalid");
            return std::nullopt;
        }
        runtime = std::move(*rebuilt);

        try {
            for (const auto& instance : runtime.systemc_instances()) {
                const auto bind = [&](const std::uint64_t handle, const auto signal) {
                    const auto owner = std::ranges::find_if(
                        result.registries, [&](const auto& registry) {
                            return registry->owns_handle(handle);
                        });
                    if (owner == result.registries.end()) {
                        throw std::logic_error { "remapped SystemC object has no owner" };
                    }
                    (*owner)->bind_runtime_object(handle, signal);
                };
                for (const auto& port : instance.ports)
                    bind(port.native_handle, port.signal);
                for (const auto& event : instance.events)
                    bind(event.native_handle, event.signal);
                for (const auto& signal : instance.internal_signals)
                    bind(signal.native_handle, signal.signal);
                for (const auto& export_object : instance.exports)
                    bind(export_object.native_handle, export_object.signal);
            }
            for (const auto& registry : result.registries) {
                std::vector<std::uint64_t> owned_roots;
                std::ranges::copy_if(
                    result.roots, std::back_inserter(owned_roots),
                    [&](const auto handle) { return registry->owns_handle(handle); });
                registry->complete_elaboration(owned_roots);
            }
        } catch (const std::exception& error) {
            diagnostics.error(
                "FSIM-ART-0014",
                "cannot bind reconstructed SystemC hierarchy: "
                    + std::string { error.what() });
            return std::nullopt;
        }
        return result;
    }

} // namespace

static bool publish_design_artifact_impl(
    const project::Config& config,
    const BuiltProject& project,
    const std::filesystem::path& destination,
    diagnostic::Engine& diagnostics,
    BuiltProject* consumable_project)
{
    application_detail::ScopedPhaseProfile phase { "design_artifact_publish" };
    const support::ParallelJobsScope jobs { config.build.jobs };
    // Elaboration's freed working state goes back before the payloads are
    // encoded beside the design, the elaboration's peak (C4).
    support::release_freed_heap();
    auto compiled_design = consumable_project != nullptr
        ? semantic::CompiledDesign {
              std::move(consumable_project->semantics),
              std::move(consumable_project->systemverilog_hir),
              std::move(consumable_project->vhdl_hir.get_mutable()) }
        : semantic::CompiledDesign { project.semantics,
              project.systemverilog_hir, project.vhdl_hir.get() };
    semantic::refresh_compiled_design_metadata(compiled_design);
    std::optional<application_detail::ScopedPhaseProfile> payload_phase;
    payload_phase.emplace("artifact_paths_encode");
    auto hierarchy_paths = hierarchy_path_codec::encode_canonical_hierarchy_paths(
        project.design.hierarchy_paths(), project.design_ir.hierarchy_paths());
    if (!hierarchy_paths) {
        diagnostics.error("FSIM-ART-0014",
            "cannot construct the bounded canonical .fsimdesign "
            "hierarchy-path table: "
                + std::string { hierarchy_path_codec::error_text(
                    hierarchy_paths.error) });
        return false;
    }
    payload_phase.reset();

    artifact::DesignMetadata metadata;
    metadata.producer = std::string { "fsim " } + std::string { version };
    metadata.time_resolution = project.time_resolution;
    metadata.delay_mode = std::string { project::to_string(config.run.delay_mode) };
    metadata.optimization = std::string { project::to_string(project.optimization) };
    metadata.cache_key = project.cache_key;
    const auto coverage_identity = artifact::make_code_coverage_artifact_identity(
        project.code_coverage_enabled);
    if (!coverage_identity.ok()) {
        diagnostics.error(
            std::string { artifact::kCodeCoverageArtifactDiagnostic },
            "could not construct the v3 design code-coverage identity");
        return false;
    }
    metadata.code_coverage = coverage_identity.identity;
    metadata.uvm_release = std::string { project::to_string(
        project.systemverilog_uvm_provenance.release) };
    metadata.uvm_source_identity = project.systemverilog_uvm_provenance.source_identity;
    metadata.seed = project.seed;
    metadata.entropy_seed = project.entropy_seed;
    metadata.search_libraries = config.elaboration.search_libraries;
    for (const auto& setting : config.recorded_settings) {
        metadata.settings.push_back(
            { setting.key, setting.value, setting.origin });
    }
    for (const auto& mapped : project.mapped_libraries) {
        artifact::DesignMappedLibrary record;
        record.library = mapped.library;
        record.metadata_digest = mapped.metadata_digest;
        for (const auto& input : mapped.inputs) {
            record.inputs.push_back({ input.language, input.standard,
                input.compatibility_profile });
        }
        record.vhdl_package_dependencies = mapped.vhdl_package_dependencies;
        record.unit_checksums = mapped.unit_checksums;
        record.native_accepted = mapped.native_accepted;
        record.native_kind = mapped.native_kind;
        record.native_fingerprint = mapped.native_fingerprint;
        metadata.mapped_libraries.push_back(std::move(record));
    }
    const auto root_units = specialization_units(project);
    for (std::size_t index = 0; index < config.project.tops.size(); ++index) {
        const auto& root = config.project.tops[index];
        const auto alias = root.alias.empty()
            && index < project.design.roots().size()
            ? project.design.roots()[index]
            : root.alias;
        metadata.roots.push_back({ alias, root.target,
            selected_root_identity(root_units, alias, root.target) });
    }
    // A configuration with several design cells expands one selected top to
    // one root per cell (IEEE 1800-2023 33.4.1.1).
    if (config.project.tops.size() == 1U
        && project.design.roots().size() > metadata.roots.size()) {
        const auto& root = config.project.tops.front();
        for (std::size_t index = metadata.roots.size();
            index < project.design.roots().size(); ++index) {
            const auto& alias = project.design.roots()[index];
            metadata.roots.push_back({ alias, root.target,
                selected_root_identity(root_units, alias, root.target) });
        }
    }
    if (metadata.roots.empty() && !config.project.top.empty()) {
        const auto alias = project.design.roots().empty()
            ? std::string { "top" }
            : project.design.roots().front();
        metadata.roots.push_back({ alias, config.project.top,
            selected_root_identity(root_units, alias, config.project.top) });
    }
    fsim::runtime::SystemVerilogUvmCheckpointProvenance uvm_provenance;
    uvm_provenance.content_identity = project.cache_key;
    uvm_provenance.cache_identity = project.cache_key + ":"
        + std::string { project::to_string(project.optimization) };
    uvm_provenance.artifact_identity = project.artifact_identity;
    uvm_provenance.uvm_release = metadata.uvm_release;
    uvm_provenance.source_identity = metadata.uvm_source_identity;
    uvm_provenance.roots.reserve(metadata.roots.size());
    for (const auto& root : metadata.roots) {
        uvm_provenance.roots.push_back(root.alias);
    }
    auto uvm_bootstrap = fsim::runtime::make_systemverilog_uvm_bootstrap_checkpoint(
        std::move(uvm_provenance));
    if (!uvm_bootstrap) {
        diagnostics.error(
            "FSIM-UVM-STATE-002",
            "could not construct the bounded portable UVM bootstrap state");
        return false;
    }
    payload_phase.emplace("artifact_uvm_classes_encode");
    auto uvm_state = serialize_systemverilog_uvm_state(
        uvm_bootstrap.artifact, diagnostics);
    if (!uvm_state) {
        return false;
    }
    auto class_specializations = serialize_systemverilog_class_specializations(
        project.compiled_systemverilog_class_specializations, diagnostics);
    if (!class_specializations) {
        return false;
    }
    // The specializations' VPI tables, in a payload of their own (a trusted
    // load decodes them on first VPI use; Q-C4-7 s2a); the runtime state
    // does not encode them. A consumable design gives its tables up.
    std::optional<std::string> vpi_tables_state;
    {
        std::vector<elaboration::SpecializationVpiTables> tables;
        if (consumable_project != nullptr) {
            // (Decoded first when a trusted load deferred them.)
            static_cast<void>(consumable_project->design.vpi_specializations());
            auto& specializations = consumable_project->design.mutable_specializations();
            tables.reserve(specializations.size());
            for (auto& specialization : specializations) {
                tables.push_back(elaboration::take_vpi_tables(specialization));
            }
        } else {
            const auto& specializations = project.design.vpi_specializations();
            tables.reserve(specializations.size());
            for (const auto& specialization : specializations) {
                tables.push_back(elaboration::copy_vpi_tables(specialization));
            }
        }
        vpi_tables_state = serialize_vpi_tables(tables, diagnostics);
    }
    if (!vpi_tables_state) {
        return false;
    }
    payload_phase.reset();
    for (const auto& binding : config.bindings) {
        metadata.bindings.push_back(
            { binding.instance, binding.target, binding.resolver });
    }
    for (const auto& object : project.objects) {
        artifact::DesignObjectInput input;
        input.metadata_digest = object.metadata_digest;
        input.compilation_digest = object.compilation_digest;
        input.language = object.language;
        input.standard = object.standard;
        input.compatibility_profile = object.compatibility_profile;
        input.library = object.library;
        input.code_coverage = object.code_coverage;
        input.vhdl_package_dependencies = object.vhdl_package_dependencies;
        input.unit_checksums = object.unit_checksums;
        metadata.objects.push_back(std::move(input));
    }
    for (const auto& provenance : project.vhdl_unit_provenance) {
        artifact::DesignVhdlUnitProvenance record;
        record.unit = provenance.unit.value();
        record.standard = provenance.standard;
        record.predefined_environment = provenance.predefined_environment;
        record.compatibility_profile = provenance.compatibility_profile;
        record.package_dependencies = provenance.package_dependencies;
        metadata.vhdl_unit_provenance.push_back(std::move(record));
    }
    for (const auto& unit : compiled_design.semantics.units()) {
        if (!has_verilog_design_unit_provenance(unit)) {
            continue;
        }
        const auto identity = support::member_identity(unit.library, unit.name);
        const auto revision = project.verilog_unit_revisions.find(identity);
        const auto profile
            = project.verilog_unit_compatibility_profiles.find(identity);
        if (revision == project.verilog_unit_revisions.end()
            || profile == project.verilog_unit_compatibility_profiles.end()
            || profile->second.empty()) {
            diagnostics.error(
                "FSIM-ART-0014",
                "standalone design publication requires complete per-unit "
                "Verilog/SystemVerilog standard and compatibility provenance");
            return false;
        }
        metadata.verilog_unit_provenance.push_back({ unit.id.value(),
            unit.language == semantic::Language::verilog
                ? "verilog"
                : "systemverilog",
            std::string { frontend::revision_string(revision->second) },
            profile->second });
    }
    std::set<std::string> selected_plugin_libraries;
    for (const auto& instance : project.design.systemc_instances()) {
        if (const auto target = systemc_target(instance.target)) {
            selected_plugin_libraries.insert(target->first);
        }
    }
    metadata.specialization_count = project.design.specializations().size();
    metadata.signal_count = project.design.signals().size();
    metadata.process_count = project.design.process_count();

    // The large payloads stream into the file as they are encoded, never
    // held whole (C4). The compiled HIR and the coverage state read only the
    // compiled design; the runtime state and the DesignIR only the elaborated
    // design: with --jobs a worker streams the first two while this thread
    // streams the others (the container takes concurrent payloads). Once the
    // compiled HIR is written the VHDL HIR, the largest table set, is freed.
    // Each side reports into its own engine; their diagnostics follow in
    // this order.
    auto publication = artifact::DesignPublication::begin(destination, diagnostics);
    if (!publication) {
        return false;
    }
    diagnostic::Engine payload_diagnostics;
    std::optional<std::string> compiled_hir_checksum;
    std::optional<std::string> coverage;
    std::string coverage_checksum;
    const auto compiled_payloads = [&] {
        {
            application_detail::ScopedPhaseProfile hir_phase {
                "artifact_hir_encode"
            };
            compiled_hir_checksum = publication->stream(
                "state/compiled-design.fsimhir",
                [&](std::ostream& output) {
                    return serialize_elaborated_compiled_hir_bundle(
                        compiled_design, output, payload_diagnostics);
                },
                payload_diagnostics);
        }
        if (!compiled_hir_checksum) {
            return;
        }
        if (consumable_project != nullptr) {
            compiled_design.vhdl_hir = semantic::vhdl::Hir { };
            support::release_freed_heap();
        }
        application_detail::ScopedPhaseProfile encode_phase {
            "artifact_coverage_encode"
        };
        coverage = serialize_systemverilog_coverage_state(
            project.systemverilog_coverage, compiled_design.systemverilog_hir,
            compiled_design.semantics, payload_diagnostics);
        if (coverage) {
            coverage_checksum = support::payload_checksum(*coverage);
        }
    };
    diagnostic::Engine stream_diagnostics;
    std::optional<std::string> runtime_checksum;
    std::optional<std::string> design_ir_checksum;
    {
        std::optional<std::jthread> payload_worker;
        if (support::ParallelJobsScope::jobs() > 1U) {
            payload_worker.emplace(compiled_payloads);
        } else {
            // (One thread: the VHDL HIR is freed before the runtime state
            // is encoded.)
            compiled_payloads();
        }
        if (payload_worker || compiled_hir_checksum) {
            application_detail::ScopedPhaseProfile encode_phase {
                "runtime_artifact_encode"
            };
            runtime_checksum = publication->stream("state/runtime.bin",
                [&](std::ostream& output) {
                    return consumable_project != nullptr
                        ? serialize_runtime_state(
                              std::move(consumable_project->design),
                              hierarchy_paths.payload->paths, output,
                              stream_diagnostics)
                        : serialize_runtime_state(project.design,
                              hierarchy_paths.payload->paths, output,
                              stream_diagnostics);
                },
                stream_diagnostics);
        }
        if (runtime_checksum) {
            application_detail::ScopedPhaseProfile design_ir_phase {
                "design_ir_encode"
            };
            design_ir_checksum = publication->stream("state/design-ir.bin",
                [&](std::ostream& output) {
                    return serialize_design_ir_state(project.design_ir,
                        hierarchy_paths.payload->paths, output,
                        stream_diagnostics);
                },
                stream_diagnostics);
        }
    }
    for (const auto* engine : { &payload_diagnostics, &stream_diagnostics }) {
        for (const auto& diagnostic : engine->diagnostics()) {
            diagnostics.report(diagnostic);
        }
    }
    if (!compiled_hir_checksum || !runtime_checksum || !design_ir_checksum
        || !coverage) {
        return false;
    }
    const auto add_payload = [&](
                                 const std::string_view kind,
                                 const std::filesystem::path& path,
                                 const std::string& bytes) {
        metadata.payloads.push_back({ std::string { kind }, path,
            support::payload_checksum(bytes) });
    };
    metadata.payloads.push_back(
        { "runtime", "state/runtime.bin", *runtime_checksum });
    metadata.payloads.push_back({ "compiled-hir",
        "state/compiled-design.fsimhir", *compiled_hir_checksum });
    metadata.payloads.push_back(
        { "design-ir", "state/design-ir.bin", *design_ir_checksum });
    metadata.payloads.push_back({ "sv-coverage", "state/sv-coverage.bin",
        std::move(coverage_checksum) });
    add_payload("sv-uvm", "state/sv-uvm.bin", *uvm_state);
    add_payload("sv-classes", "state/sv-classes.bin", *class_specializations);
    add_payload("vpi-tables", "state/vpi-tables.bin", *vpi_tables_state);
    metadata.payloads.push_back({ "hierarchy-paths",
        "state/hierarchy-paths.bin", hierarchy_paths.payload->digest });
    // The payloads not streamed already, each with its index entry. Each
    // payload's bytes move into the list (an initializer list's elements
    // are const, so inserting from one would copy them all at the
    // artifact's peak).
    std::vector<library::PortablePayload> payloads;
    payloads.reserve(5);
    for (const auto& [path, bytes] : {
             std::pair { std::filesystem::path { "state/sv-coverage.bin" }, &*coverage },
             std::pair { std::filesystem::path { "state/sv-uvm.bin" }, &*uvm_state },
             std::pair { std::filesystem::path { "state/sv-classes.bin" },
                 &*class_specializations },
             std::pair { std::filesystem::path { "state/vpi-tables.bin" },
                 &*vpi_tables_state },
             std::pair { std::filesystem::path { "state/hierarchy-paths.bin" },
                 &hierarchy_paths.payload->bytes } }) {
        const auto indexed = std::ranges::find(
            metadata.payloads, path, &artifact::DesignPayload::artifact);
        payloads.push_back({ indexed->artifact, std::move(*bytes),
            indexed->checksum });
    }
    std::set<std::string> plugin_libraries;
    for (std::size_t index = 0; index < project.systemc_plugins.size(); ++index) {
        const auto& plugin_artifact = project.systemc_plugins[index];
        auto plugin = systemc_bridge().load_incremental_plugin_metadata(
            plugin_artifact, diagnostics);
        if (!plugin) {
            diagnostics.error(
                "FSIM-ART-0014",
                "standalone design publication requires linked .fsimscplugin "
                "provenance for every SystemC image");
            return false;
        }
        if (!selected_plugin_libraries.contains(plugin->logical_library)) {
            continue;
        }
        if (!plugin_libraries.insert(plugin->logical_library).second) {
            diagnostics.error(
                "FSIM-ART-0014",
                "standalone design contains duplicate SystemC logical library '"
                    + plugin->logical_library + "'");
            return false;
        }
        const auto embedded = std::filesystem::path { "systemc" } / "plugins"
            / ("plugin-" + std::to_string(index));
        const auto metadata_bytes = systemc_bridge().serialize_incremental_plugin_metadata(*plugin);
        auto native_bytes = systemc_bridge().load_incremental_plugin_native(
            plugin_artifact, *plugin, diagnostics);
        if (!native_bytes) {
            return false;
        }
        artifact::DesignSystemCPlugin record;
        record.logical_library = plugin->logical_library;
        record.input_digest = plugin->input_digest;
        record.link_digest = plugin->link_digest;
        record.compiler_fingerprint = plugin->compiler_fingerprint;
        record.scv_compatibility = plugin->scv_compatibility;
        record.directory = embedded;
        record.metadata_checksum = support::Sha256::hex(
            support::Sha256::digest(metadata_bytes));
        record.library_checksum = plugin->library_checksum;
        for (const auto& factory : plugin->factories) {
            record.factories.push_back(factory.name);
        }
        metadata.systemc_plugins.push_back(record);
        const auto metadata_path = embedded / systemc::kIncrementalPluginMetadataFilename;
        const auto native_path = embedded / plugin->library;
        // A plug-in is a library object: its payloads keep the SHA-256
        // identities its provenance record names, which the index repeats.
        metadata.payloads.push_back({
            "systemc-plugin-metadata:" + plugin->logical_library,
            metadata_path, record.metadata_checksum });
        metadata.payloads.push_back({
            "systemc-plugin-native:" + plugin->logical_library,
            native_path, record.library_checksum });
        payloads.push_back({ metadata_path, metadata_bytes,
            record.metadata_checksum });
        payloads.push_back({ native_path, std::move(*native_bytes),
            record.library_checksum });
    }
    if (plugin_libraries != selected_plugin_libraries) {
        diagnostics.error(
            "FSIM-ART-0014",
            "standalone design publication is missing linked provenance for one "
            "or more selected SystemC logical libraries");
        return false;
    }
    if (metadata.objects.empty() && metadata.systemc_plugins.empty()
        && metadata.mapped_libraries.empty()) {
        diagnostics.error(
            "FSIM-ART-0014",
            "standalone design publication requires explicit HDL object, "
            "SystemC plug-in or mapped library provenance");
        return false;
    }
    metadata.specialization_cache_keys = project.specialization_cache_keys;
    metadata.unit_count = compiled_design.semantics.units().size();
    metadata.semantic_source_count
        = compiled_design.semantics.source_files().size();
    if (project.trace_archive) {
        auto trace = encode_trace_archive(
            *project.trace_archive, TraceArchiveKind::Design);
        if (!trace.ok()) {
            for (const auto& diagnostic : trace.diagnostics)
                application_detail::import_diagnostic(diagnostics, diagnostic);
            return false;
        }
        metadata.trace_archive = trace_archive_hex(trace.archive);
    }
    metadata.design_digest = artifact::compute_design_digest(metadata);
    if (!append_sdf_phase_payloads(project, metadata, payloads, diagnostics))
        return false;
    if (!append_sdf_session_payloads(project, metadata, payloads, diagnostics))
        return false;
    if (!project.sdf_phase_artifacts.empty()
        || !project.sdf_session_publications.empty()) {
        uvm_bootstrap.artifact.provenance.content_identity = metadata.cache_key;
        uvm_bootstrap.artifact.provenance.cache_identity = metadata.cache_key
            + ":" + std::string { project::to_string(project.optimization) };
        auto updated_uvm_state = serialize_systemverilog_uvm_state(
            uvm_bootstrap.artifact, diagnostics);
        if (!updated_uvm_state)
            return false;
        auto uvm_index = std::ranges::find(
            metadata.payloads, std::string { "sv-uvm" },
            &artifact::DesignPayload::kind);
        if (uvm_index == metadata.payloads.end()) {
            diagnostics.error("FSIM-ART-0014",
                "standalone design publication lost its UVM state index");
            return false;
        }
        uvm_index->checksum = support::payload_checksum(*updated_uvm_state);
        const auto uvm_artifact = uvm_index->artifact;
        const auto payload = std::ranges::find(
            payloads, uvm_artifact, &library::PortablePayload::path);
        if (payload == payloads.end()) {
            diagnostics.error("FSIM-ART-0014",
                "standalone design publication lost its UVM state payload");
            return false;
        }
        payload->bytes = std::move(*updated_uvm_state);
        payload->trusted_checksum = uvm_index->checksum;
    }
    metadata.design_digest = artifact::compute_design_digest(metadata);
    payload_phase.emplace("artifact_write");
    return publication->finish(metadata, payloads, diagnostics);
}

bool publish_design_artifact(
    const project::Config& config,
    const BuiltProject& project,
    const std::filesystem::path& destination,
    diagnostic::Engine& diagnostics)
{
    return publish_design_artifact_impl(
        config, project, destination, diagnostics, nullptr);
}

bool publish_design_artifact(
    const project::Config& config,
    BuiltProject&& project,
    const std::filesystem::path& destination,
    diagnostic::Engine& diagnostics)
{
    return publish_design_artifact_impl(
        config, project, destination, diagnostics, &project);
}

std::optional<BuiltProject> load_design_artifact(
    const std::filesystem::path& directory,
    diagnostic::Engine& diagnostics)
{
    application_detail::ScopedPhaseProfile phase { "design_artifact_load" };
    auto design = artifact::open_design(directory, diagnostics);
    auto metadata = design
        ? artifact::load_design_metadata(*design, diagnostics)
        : std::nullopt;
    if (!metadata) {
        return std::nullopt;
    }
    std::shared_ptr<const TraceArchiveSnapshot> trace_archive;
    if (!metadata->trace_archive.empty()) {
        const auto archive = trace_archive_from_hex(metadata->trace_archive);
        auto decoded = decode_trace_archive(
            archive, TraceArchiveKind::Design);
        if (archive.empty() || !decoded.ok()) {
            for (const auto& diagnostic : decoded.diagnostics)
                application_detail::import_diagnostic(diagnostics, diagnostic);
            if (!diagnostics.has_error()) {
                diagnostics.error("FSIM-TRACE-ARCHIVE-002",
                    ".fsimdesign trace profile transport is malformed");
            }
            return std::nullopt;
        }
        trace_archive = std::make_shared<const TraceArchiveSnapshot>(
            std::move(decoded.snapshot));
    }
    for (const auto& object : metadata->objects) {
        if (!application_detail::validate_vhdl_package_dependencies(
                object.vhdl_package_dependencies,
                ".fsimdesign", diagnostics)) {
            return std::nullopt;
        }
    }
    for (const auto& provenance : metadata->vhdl_unit_provenance) {
        if (!application_detail::validate_vhdl_package_dependencies(
                provenance.package_dependencies,
                ".fsimdesign VHDL unit provenance", diagnostics)) {
            return std::nullopt;
        }
    }
    const auto* runtime_index = payload_by_kind(*metadata, "runtime");
    const auto* hierarchy_paths_index = payload_by_kind(
        *metadata, "hierarchy-paths");
    const auto* compiled_hir_index = payload_by_kind(
        *metadata, "compiled-hir");
    const auto* design_ir_index = payload_by_kind(*metadata, "design-ir");
    const auto* coverage_index = payload_by_kind(*metadata, "sv-coverage");
    const auto* uvm_index = payload_by_kind(*metadata, "sv-uvm");
    const auto* classes_index = payload_by_kind(*metadata, "sv-classes");
    const auto* vpi_tables_index = payload_by_kind(*metadata, "vpi-tables");
    if (runtime_index == nullptr || hierarchy_paths_index == nullptr
        || compiled_hir_index == nullptr
        || design_ir_index == nullptr
        || coverage_index == nullptr || uvm_index == nullptr
        || classes_index == nullptr || vpi_tables_index == nullptr) {
        diagnostics.error(
            "FSIM-ART-0014", ".fsimdesign is missing a required state payload");
        return std::nullopt;
    }
    auto hierarchy_path_bytes = read_design_payload(*design,
        hierarchy_paths_index->artifact,
        hierarchy_paths_index->checksum, diagnostics,
        hierarchy_path_codec::Limits { }.maximum_payload_bytes,
        "hierarchy-path decode byte budget");
    auto hierarchy_paths = hierarchy_path_bytes
        ? hierarchy_path_codec::decode_hierarchy_paths(
              *hierarchy_path_bytes)
        : hierarchy_path_codec::Result { };
    hierarchy_path_bytes.reset();
    if (!hierarchy_paths) {
        if (!diagnostics.has_error()) {
            diagnostics.error("FSIM-ART-0014",
                ".fsimdesign hierarchy-path table is malformed or "
                "exceeds its limits: "
                    + std::string { hierarchy_path_codec::error_text(
                        hierarchy_paths.error) });
        }
        return std::nullopt;
    }
    const auto runtime_size = verify_design_payload(*design,
        runtime_index->artifact, runtime_index->checksum, diagnostics);
    if (!runtime_size) {
        return std::nullopt;
    }
    std::string runtime_error;
    const auto runtime_chunks = design->open_chunks(
        support::path_to_utf8(runtime_index->artifact), runtime_error);
    if (!runtime_chunks) {
        diagnostics.error("FSIM-ART-0014",
            "cannot open .fsimdesign payload: " + runtime_error);
        return std::nullopt;
    }
    std::istream runtime_input { runtime_chunks.get() };
    // The restored design resolves its paths in the canonical table
    // directly when the table holds them all; otherwise it is remapped.
    bool canonical_paths_adopted = false;
    auto runtime = [&] {
        application_detail::ScopedPhaseProfile decode_phase {
            "runtime_artifact_decode"
        };
        const elaboration::detail::CanonicalHierarchyPaths canonical_paths {
            hierarchy_paths.payload->paths
        };
        auto decoded = deserialize_runtime_state(runtime_input, *runtime_size,
            support::path_to_utf8(runtime_index->artifact),
            hierarchy_paths.payload->paths, diagnostics);
        canonical_paths_adopted = canonical_paths.adopted();
        return decoded;
    }();
    if (runtime && !canonical_paths_adopted
        && !runtime->remap_path_table(hierarchy_paths.payload->paths)) {
        diagnostics.error("FSIM-ART-0014",
            ".fsimdesign runtime hierarchy paths are absent from the "
            "canonical table");
        return std::nullopt;
    }
    // The specializations' VPI tables (Q-C4-7 s2a): a trusted load decodes
    // them on first VPI use, reading the payload from the design file again,
    // verified against the checksum the load verified; any other load now.
    if (runtime) {
        const auto put_tables = [](std::vector<elaboration::SpecializationInfo>& specializations,
                                    std::vector<elaboration::SpecializationVpiTables> tables) {
            if (tables.size() != specializations.size()) {
                return false;
            }
            for (std::size_t index = 0; index < tables.size(); ++index) {
                elaboration::put_vpi_tables(specializations[index], std::move(tables[index]));
            }
            return true;
        };
        if (elaboration::detail::TrustedArtifactLoad::active()
            && !elaboration::detail::TrustedArtifactLoad::verify_requested()) {
            std::error_code absolute_error;
            auto design_path = std::filesystem::absolute(directory, absolute_error);
            if (absolute_error) {
                design_path = directory;
            }
            runtime->defer_vpi_tables(
                [design_path = std::move(design_path), artifact = vpi_tables_index->artifact,
                    checksum = std::string { vpi_tables_index->checksum },
                    put_tables](std::vector<elaboration::SpecializationInfo>& specializations) {
                    application_detail::ScopedPhaseProfile decode_phase { "vpi_tables_decode" };
                    diagnostic::Engine engine;
                    auto reopened = artifact::open_design(design_path, engine);
                    auto bytes = reopened
                        ? read_design_payload(*reopened, artifact, checksum, engine,
                              kCompiledHirDecodeBudgetBytes)
                        : std::nullopt;
                    auto tables = bytes
                        ? deserialize_vpi_tables(*bytes, support::path_to_utf8(artifact), engine)
                        : std::nullopt;
                    if (!tables || !put_tables(specializations, std::move(*tables))) {
                        std::string detail;
                        for (const auto& item : engine.diagnostics()) {
                            detail += "; " + item.code + ": " + item.message;
                        }
                        throw DesignArtifactChanged { "the design "
                            + support::path_to_utf8(design_path)
                            + " changed or is missing since it was loaded "
                              "(its VPI tables cannot be read again): elaborate "
                              "the design again"
                            + detail };
                    }
                });
        } else {
            auto bytes = read_design_payload(*design, vpi_tables_index->artifact,
                vpi_tables_index->checksum, diagnostics, kCompiledHirDecodeBudgetBytes);
            auto tables = bytes
                ? deserialize_vpi_tables(*bytes,
                      support::path_to_utf8(vpi_tables_index->artifact), diagnostics)
                : std::nullopt;
            if (!tables || !put_tables(runtime->mutable_specializations(), std::move(*tables))) {
                diagnostics.error("FSIM-ART-0014", ".fsimdesign VPI tables cannot be read");
                return std::nullopt;
            }
        }
    }

    auto compiled_hir_bytes = read_design_payload(*design,
        compiled_hir_index->artifact,
        compiled_hir_index->checksum,
        diagnostics, kCompiledHirDecodeBudgetBytes);
    // A trusted load leaves the VHDL HIR undecoded until something asks for
    // it (REPLAN C2: an ordinary run reads none of it; the DesignIR's
    // VhdlRunFacts answer what every run asks). It keeps none of the HIR's
    // serialized state (cr_fc: 41 MB): the first use reads the payload from
    // the design file again, verified against the checksum this load
    // verified (owner 12-12, Q-C4-9); a design file that changed since is
    // DesignArtifactChanged.
    const bool defer_vhdl_hir
        = elaboration::detail::TrustedArtifactLoad::active()
        && !elaboration::detail::TrustedArtifactLoad::verify_requested()
        && compiled_hir_bytes
        && compiled_hir_bundle_vhdl_state(*compiled_hir_bytes).has_value();
    auto compiled_hir = !compiled_hir_bytes
        ? std::optional<semantic::CompiledDesign> { }
        : defer_vhdl_hir
        ? deserialize_compiled_hir_bundle_without_vhdl(*compiled_hir_bytes,
              support::path_to_utf8(compiled_hir_index->artifact),
              diagnostics)
        : deserialize_compiled_hir_bundle(*compiled_hir_bytes,
              support::path_to_utf8(compiled_hir_index->artifact),
              diagnostics);
    compiled_hir_bytes.reset();

    std::optional<semantic::Model> semantics;
    std::optional<semantic::sv::Hir> constraint_hir;
    std::optional<LazyVhdlHir> vhdl_hir;
    if (compiled_hir) {
        semantics.emplace(std::move(compiled_hir->semantics));
        constraint_hir.emplace(std::move(compiled_hir->systemverilog_hir));
        // Its expression table likewise waits until something reads an
        // expression (VPI, a late class lookup; Q-C4-7 s2): read from
        // the design file again, verified against the checksum this load
        // verified. The pages freed here serve the run's own allocations.
        // (A design with classes or covergroups reads them at once: it
        // keeps the table it decoded; audit F4.)
        if (defer_vhdl_hir && constraint_hir->classes().empty()
            && constraint_hir->covergroup_instances().empty()) {
            std::error_code absolute_error;
            auto design_path = std::filesystem::absolute(directory, absolute_error);
            if (absolute_error) {
                design_path = directory;
            }
            constraint_hir->defer_expressions(
                [design_path = std::move(design_path),
                    artifact = compiled_hir_index->artifact,
                    checksum = std::string { compiled_hir_index->checksum }] {
                    application_detail::ScopedPhaseProfile decode_phase {
                        "sv_hir_expressions_decode"
                    };
                    diagnostic::Engine engine;
                    auto reopened = artifact::open_design(design_path, engine);
                    auto bytes = reopened
                        ? read_design_payload(*reopened, artifact, checksum,
                              engine, kCompiledHirDecodeBudgetBytes)
                        : std::nullopt;
                    auto expressions = bytes
                        ? deserialize_trusted_systemverilog_hir_expressions(
                              *bytes, support::path_to_utf8(artifact), engine)
                        : std::nullopt;
                    if (!expressions) {
                        std::string detail;
                        for (const auto& item : engine.diagnostics()) {
                            detail += "; " + item.code + ": " + item.message;
                        }
                        throw DesignArtifactChanged { "the design "
                            + support::path_to_utf8(design_path)
                            + " changed or is missing since it was loaded "
                              "(its SystemVerilog expressions cannot be read "
                              "again): elaborate the design again"
                            + detail };
                    }
                    return std::move(*expressions);
                });
        }
        if (!defer_vhdl_hir) {
            vhdl_hir.emplace(std::move(compiled_hir->vhdl_hir));
        } else {
            std::error_code absolute_error;
            auto design_path = std::filesystem::absolute(directory, absolute_error);
            if (absolute_error) {
                design_path = directory;
            }
            vhdl_hir.emplace(LazyVhdlHir::deferred(
                [design_path = std::move(design_path),
                    artifact = compiled_hir_index->artifact,
                    checksum = std::string { compiled_hir_index->checksum }] {
                    application_detail::ScopedPhaseProfile decode_phase {
                        "vhdl_hir_decode"
                    };
                    const auto source = support::path_to_utf8(artifact);
                    diagnostic::Engine engine;
                    auto reopened = artifact::open_design(design_path, engine);
                    auto bytes = reopened
                        ? read_design_payload(*reopened, artifact, checksum,
                              engine, kCompiledHirDecodeBudgetBytes)
                        : std::nullopt;
                    const auto state = bytes
                        ? compiled_hir_bundle_vhdl_state(*bytes)
                        : std::nullopt;
                    if (!state) {
                        std::string detail;
                        for (const auto& item : engine.diagnostics()) {
                            detail += "; " + item.code + ": " + item.message;
                        }
                        throw DesignArtifactChanged { "the design "
                            + support::path_to_utf8(design_path)
                            + " changed or is missing since it was loaded "
                              "(its VHDL HIR cannot be read again): elaborate "
                              "the design again"
                            + detail };
                    }
                    auto hir = deserialize_trusted_vhdl_hir_state(
                        *state, source, engine);
                    if (!hir) {
                        // The payload matches the checksum the load
                        // verified: a decoder defect.
                        std::fprintf(stderr,
                            "fsim: fatal: the design's VHDL HIR state cannot "
                            "be decoded\n");
                        for (const auto& item : engine.diagnostics()) {
                            std::fprintf(stderr, "fsim: %s: %s\n",
                                item.code.c_str(), item.message.c_str());
                        }
                        std::fflush(stderr);
                        std::abort();
                    }
                    return std::move(*hir);
                }));
        }
    }

    auto design_ir_bytes = read_design_payload(*design,
        design_ir_index->artifact, design_ir_index->checksum,
        diagnostics, kCompiledHirDecodeBudgetBytes,
        "DesignIR decode byte budget");
    auto design_ir = design_ir_bytes
        ? deserialize_design_ir_state(*design_ir_bytes,
              support::path_to_utf8(design_ir_index->artifact),
              hierarchy_paths.payload->paths, diagnostics)
        : std::optional<semantic::design::DesignIr> { };
    design_ir_bytes.reset();

    auto coverage_bytes = read_design_payload(*design,
        coverage_index->artifact, coverage_index->checksum,
        diagnostics);
    auto coverage = coverage_bytes && constraint_hir && semantics
        ? deserialize_systemverilog_coverage_state(*coverage_bytes,
              support::path_to_utf8(coverage_index->artifact),
              *constraint_hir, *semantics, diagnostics)
        : std::optional<runtime::SystemVerilogCoverageState> { };
    coverage_bytes.reset();

    auto uvm_bytes = read_design_payload(*design,
        uvm_index->artifact, uvm_index->checksum, diagnostics);
    auto uvm_state = uvm_bytes
        ? deserialize_systemverilog_uvm_state(*uvm_bytes,
              support::path_to_utf8(uvm_index->artifact), diagnostics)
        : std::optional<fsim::runtime::SystemVerilogUvmCheckpointArtifact> { };
    uvm_bytes.reset();
    // Kept until the verify-mode comparison below.
    auto classes_bytes = read_design_payload(*design,
        classes_index->artifact, classes_index->checksum,
        diagnostics);
    auto class_specializations = classes_bytes
        ? deserialize_systemverilog_class_specializations(*classes_bytes,
              support::path_to_utf8(classes_index->artifact), diagnostics)
        : std::optional<std::vector<semantic::sv::ClassSpecialization>> { };
    // A trusted artifact (checksummed, from a matching build) is not
    // re-derived and cross-checked; FSIM_VERIFY_ARTIFACT=1 keeps the checks.
    const bool trusted = elaboration::detail::TrustedArtifactLoad::active();
    if (!runtime || !semantics || !design_ir || !constraint_hir || !vhdl_hir
        || !coverage || !uvm_state || !class_specializations
        || (!trusted
            && (!design_ir->valid(*semantics)
                || !application_detail::valid_runtime_projection(
                    *design_ir, *runtime)))) {
        if (!diagnostics.has_error()) {
            diagnostics.error(
                "FSIM-ART-0014",
                ".fsimdesign state projections are inconsistent");
        }
        return std::nullopt;
    }
    auto live_systemc = rehydrate_systemc(
        *design, directory, *metadata, *runtime, *design_ir, diagnostics);
    if (!live_systemc) {
        return std::nullopt;
    }
    std::vector<std::string> roots;
    roots.reserve(metadata->roots.size());
    for (const auto& root : metadata->roots) {
        roots.push_back(root.alias);
    }
    const fsim::runtime::SystemVerilogUvmCheckpointProvenance expected_uvm {
        metadata->cache_key,
        metadata->cache_key + ":" + metadata->optimization,
        uvm_state->provenance.artifact_identity,
        roots,
        metadata->uvm_release,
        metadata->uvm_source_identity
    };
    const auto design_roots_equal = std::ranges::equal(
        design_ir->roots(), roots,
        [&design_ir](const semantic::HierarchyPathId id,
            const std::string& root) {
            return design_ir->path(id) == root;
        });
    if (runtime->roots() != roots || !design_roots_equal
        || semantics->units().size() != metadata->unit_count
        || semantics->source_files().size() != metadata->semantic_source_count
        || runtime->specializations().size() != metadata->specialization_count
        || runtime->signals().size() != metadata->signal_count
        || runtime->process_count() != metadata->process_count
        || fsim::runtime::validate_systemverilog_uvm_checkpoint(
               *uvm_state, expected_uvm)
            != fsim::runtime::SystemVerilogUvmCheckpointError::None) {
        diagnostics.error(
            "FSIM-ART-0014",
            ".fsimdesign metadata counts or roots disagree with state payloads");
        return std::nullopt;
    }
    std::vector<CheckedProject::ObjectProvenance> objects;
    objects.reserve(metadata->objects.size());
    for (const auto& object : metadata->objects) {
        CheckedProject::ObjectProvenance provenance;
        provenance.metadata_digest = object.metadata_digest;
        provenance.compilation_digest = object.compilation_digest;
        provenance.language = object.language;
        provenance.standard = object.standard;
        provenance.compatibility_profile = object.compatibility_profile;
        provenance.library = object.library;
        provenance.code_coverage = object.code_coverage;
        provenance.vhdl_package_dependencies = object.vhdl_package_dependencies;
        provenance.unit_checksums = object.unit_checksums;
        objects.push_back(std::move(provenance));
    }
    std::vector<VhdlUnitProvenance> vhdl_unit_provenance;
    vhdl_unit_provenance.reserve(metadata->vhdl_unit_provenance.size());
    for (const auto& record : metadata->vhdl_unit_provenance) {
        if (record.unit >= semantics->units().size()) {
            diagnostics.error(
                "FSIM-ART-0014",
                ".fsimdesign VHDL unit provenance references an invalid "
                "semantic unit");
            return std::nullopt;
        }
        VhdlUnitProvenance provenance;
        provenance.unit = semantics->units()[record.unit].id;
        provenance.standard = record.standard;
        provenance.predefined_environment = record.predefined_environment;
        provenance.compatibility_profile = record.compatibility_profile;
        provenance.package_dependencies = record.package_dependencies;
        vhdl_unit_provenance.push_back(std::move(provenance));
    }
    std::map<std::string, frontend::StandardRevision, std::less<>>
        verilog_unit_revisions;
    std::map<std::string, std::string, std::less<>>
        verilog_unit_compatibility_profiles;
    std::size_t semantic_verilog_design_units { };
    for (const auto& unit : semantics->units()) {
        if (has_verilog_design_unit_provenance(unit)) {
            ++semantic_verilog_design_units;
        }
    }
    for (const auto& record : metadata->verilog_unit_provenance) {
        if (record.unit >= semantics->units().size()) {
            diagnostics.error(
                "FSIM-ART-0014",
                ".fsimdesign Verilog/SystemVerilog provenance references an "
                "invalid semantic unit");
            return std::nullopt;
        }
        const auto& unit = semantics->units()[record.unit];
        if (!has_verilog_design_unit_provenance(unit)) {
            diagnostics.error(
                "FSIM-ART-0014",
                ".fsimdesign Verilog/SystemVerilog provenance references a "
                "non-design semantic unit");
            return std::nullopt;
        }
        const auto expected_language = unit.language
                == semantic::Language::verilog
            ? project::Language::verilog
            : unit.language == semantic::Language::system_verilog
            ? project::Language::system_verilog
            : project::Language::systemc;
        if ((record.language == "verilog")
                != (expected_language == project::Language::verilog)
            || (record.language == "systemverilog")
                != (expected_language == project::Language::system_verilog)) {
            diagnostics.error(
                "FSIM-ART-0014",
                ".fsimdesign Verilog/SystemVerilog provenance language does "
                "not match its semantic unit");
            return std::nullopt;
        }
        const auto canonical = project::canonical_standard(
            expected_language, record.standard);
        if (!canonical || record.compatibility_profile.empty()) {
            diagnostics.error(
                "FSIM-ART-0014",
                ".fsimdesign Verilog/SystemVerilog provenance names an "
                "unsupported standard or empty compatibility profile");
            return std::nullopt;
        }
        // A package and a module may share a name (IEEE 1800-2023 3.13:
        // definitions and packages are separate name spaces), so one
        // library::name identity may carry two records that must agree.
        const auto identity = support::member_identity(unit.library, unit.name);
        const auto revision = application_detail::frontend_standard_revision(
            expected_language, *canonical);
        const auto [stored_revision, new_revision]
            = verilog_unit_revisions.emplace(identity, revision);
        const auto [stored_profile, new_profile]
            = verilog_unit_compatibility_profiles.emplace(
                identity, record.compatibility_profile);
        if ((!new_revision && stored_revision->second != revision)
            || (!new_profile
                && stored_profile->second != record.compatibility_profile)) {
            diagnostics.error(
                "FSIM-ART-0014",
                ".fsimdesign contains duplicate Verilog/SystemVerilog unit "
                "provenance");
            return std::nullopt;
        }
    }
    if (metadata->format >= 8
        && metadata->verilog_unit_provenance.size()
            != semantic_verilog_design_units) {
        diagnostics.error(
            "FSIM-ART-0014",
            ".fsimdesign omits Verilog/SystemVerilog design-unit provenance");
        return std::nullopt;
    }
    for (const auto& unit : constraint_hir->units()) {
        if (!unit.id.valid() || unit.id.value() >= semantics->units().size()) {
            diagnostics.error("FSIM-ART-0014",
                ".fsimdesign compiled HIR references an invalid "
                "Verilog/SystemVerilog semantic unit");
            return std::nullopt;
        }
        const auto& semantic_unit = semantics->units()[unit.id.value()];
        if (semantic_unit.kind
                != semantic::UnitKind::systemverilog_compilation_unit) {
            continue;
        }
        const auto language = semantic_unit.language
                == semantic::Language::verilog
            ? project::Language::verilog
            : project::Language::system_verilog;
        const auto standard = project::canonical_standard(
            language, unit.standard);
        if (!standard || unit.compatibility_profile.empty()) {
            diagnostics.error("FSIM-ART-0014",
                ".fsimdesign compiled HIR has invalid compilation-unit "
                "standard provenance");
            return std::nullopt;
        }
        const auto identity = support::member_identity(
            semantic_unit.library, semantic_unit.name);
        verilog_unit_revisions.insert_or_assign(identity,
            application_detail::frontend_standard_revision(
                language, *standard));
        verilog_unit_compatibility_profiles.insert_or_assign(
            identity, unit.compatibility_profile);
    }
    const auto optimization = metadata->optimization == "O0"
        ? project::Optimization::o0
        : project::Optimization::o2;
    auto primary_hierarchy = live_systemc->registries.empty()
        ? std::shared_ptr<systemc::HierarchyRegistry> { }
        : live_systemc->registries.front();
    // The artifact carries the specializations the design was elaborated
    // with. An untrusted load (FSIM_VERIFY_ARTIFACT=1) re-derives them from
    // the compiled HIR and requires the persisted copy to match byte for byte.
    const bool class_trace
        = support::trace_enabled(support::TraceChannel::sv_class_spec);
    if (!trusted || class_trace) {
        const auto derived = semantic::sv::specialize_classes(
            *semantics, *constraint_hir, [&] {
                return semantic::CompiledDesign { *semantics, *constraint_hir,
                    vhdl_hir->get() };
            });
        if (class_trace) {
            for (const auto& specialization : derived.specializations) {
                support::trace(support::TraceChannel::sv_class_spec,
                    "specialization " + specialization.specialization_identity);
            }
            for (const auto& [declaration, identity] :
                derived.declaration_specializations) {
                support::trace(support::TraceChannel::sv_class_spec,
                    "declaration " + std::to_string(declaration.value())
                        + " -> " + identity);
            }
            for (const auto& error : derived.errors) {
                support::trace(support::TraceChannel::sv_class_spec,
                    error.declaration_identity + ": " + error.message);
            }
        }
        if (!trusted) {
            const auto bytes = serialize_systemverilog_class_specializations(
                derived.specializations, diagnostics);
            if (!bytes || *bytes != *classes_bytes) {
                diagnostics.error("FSIM-ART-0014",
                    ".fsimdesign class specializations differ from its "
                    "compiled HIR");
                return std::nullopt;
            }
        }
    }
    classes_bytes.reset();
    std::vector<MappedLibraryProvenance> mapped_libraries;
    mapped_libraries.reserve(metadata->mapped_libraries.size());
    for (const auto& mapped : metadata->mapped_libraries) {
        auto& provenance = mapped_libraries.emplace_back(MappedLibraryProvenance {
            mapped.library, mapped.metadata_digest, mapped.unit_checksums,
            mapped.native_accepted, mapped.native_kind,
            mapped.native_fingerprint, { },
            mapped.vhdl_package_dependencies });
        for (const auto& input : mapped.inputs) {
            provenance.inputs.push_back({ input.language, input.standard,
                input.compatibility_profile });
        }
    }
    auto built = BuiltProject {
        std::move(*runtime), std::move(*design_ir), std::move(*semantics),
        std::move(*constraint_hir), std::move(*vhdl_hir),
        metadata->cache_key, metadata->time_resolution,
        // Beside the design file; workspace commands name .fsim/cache.
        directory.parent_path() / "cache", optimization,
        metadata->specialization_cache_keys,
        std::move(live_systemc->native_plugins),
        std::move(primary_hierarchy), std::move(live_systemc->roots),
        metadata->seed, metadata->entropy_seed,
        directory.parent_path(), std::move(live_systemc->registries),
        std::move(mapped_libraries), std::move(objects),
        { project::parse_systemverilog_uvm_release(metadata->uvm_release)
                .value_or(project::SystemVerilogUvmRelease::none),
            metadata->uvm_source_identity },
        metadata->design_digest,
        std::move(*class_specializations),
        std::move(*coverage), std::move(*uvm_state),
        std::move(vhdl_unit_provenance),
        std::move(verilog_unit_revisions),
        std::move(verilog_unit_compatibility_profiles), { }, { }
    };
    // The constants saved class specializations are bound to take their ids
    // in this process's pool.
    semantic::sv::reintern_class_constants(
        built.compiled_systemverilog_class_specializations,
        built.systemverilog_hir);
    if (!restore_sdf_phase_artifacts(*design, *metadata, built, diagnostics))
        return std::nullopt;
    built.trace_archive = std::move(trace_archive);
    built.trusted_artifact = trusted;
    built.code_coverage_enabled = metadata->code_coverage.enabled;
    if (built.code_coverage_enabled
        && !built.design.code_coverage_inventory()) {
        diagnostics.error("FSIM-COV-008",
            ".fsimdesign has legacy enabled coverage without a point inventory; re-elaborate with --code-coverage");
        return std::nullopt;
    }
    return built;
}

bool elaborate_artifact(
    const project::Config& config,
    const std::span<const std::filesystem::path> objects,
    const std::filesystem::path& destination,
    diagnostic::Engine& diagnostics)
{
    auto built = build_objects(config, objects, diagnostics);
    return built
        && publish_design_artifact(
            config, std::move(*built), destination, diagnostics);
}

bool elaborate_artifact(
    const project::Config& config,
    const std::span<const std::filesystem::path> objects,
    const std::span<const std::filesystem::path> systemc_plugins,
    const std::filesystem::path& destination,
    diagnostic::Engine& diagnostics)
{
    auto built = build_objects(config, objects, systemc_plugins, diagnostics);
    return built
        && publish_design_artifact(
            config, std::move(*built), destination, diagnostics);
}

std::optional<ArtifactInspection> inspect_artifact(
    const std::filesystem::path& directory,
    diagnostic::Engine& diagnostics)
{
    // Every artifact is one container file, inspected by its kind.
    std::error_code code;
    if (!support::native_fs::is_regular_file(directory, code)) {
        diagnostics.error(
            "FSIM-ART-0014",
            "artifact inspection requires one .fsimobj, .fsimscobj, "
            ".fsimscplugin, or .fsimdesign file: "
                + support::path_to_utf8(directory));
        return std::nullopt;
    }
    std::string error;
    const auto kind = artifact::ContainerReader::read_kind(directory, error);
    const bool object_metadata = kind == artifact::kObjectArtifactKind;
    const bool design_metadata = kind == artifact::kDesignArtifactKind;
    const bool systemc_object_metadata = kind == systemc::kIncrementalObjectKind;
    const bool systemc_plugin_metadata = kind == systemc::kIncrementalPluginKind;
    if (!object_metadata && !design_metadata && !systemc_object_metadata
        && !systemc_plugin_metadata) {
        diagnostics.error("FSIM-ART-0014",
            "artifact inspection requires an fsim artifact: "
                + (kind ? "'" + *kind + "' artifacts are not inspected" : error));
        return std::nullopt;
    }
    ArtifactInspection result;
    result.compatible = true;
    if (object_metadata) {
        const auto metadata = artifact::load_object_metadata(
            directory, diagnostics);
        if (!metadata) {
            return std::nullopt;
        }
        result.phase = ArtifactPhaseKind::compilation;
        result.format = metadata->format;
        result.language = metadata->language;
        result.standard = metadata->standard;
        result.library = metadata->library;
        result.digests.push_back(metadata->compilation_digest);
        for (const auto& unit : metadata->units) {
            result.units.push_back(
                unit.language + ":" + metadata->library + "." + unit.name);
            result.digests.push_back(metadata->compiled_hir_checksum);
        }
        return result;
    }
    if (systemc_object_metadata) {
        const auto metadata = systemc_bridge().load_incremental_object_metadata(
            directory, diagnostics);
        if (!metadata) {
            return std::nullopt;
        }
        result.phase = ArtifactPhaseKind::systemc_compilation;
        result.format = metadata->format;
        result.runtime_abi = metadata->runtime_abi;
        result.language = "systemc";
        result.toolchain = metadata->toolchain;
        result.target = metadata->target;
        result.digests = {
            metadata->compiler_fingerprint, metadata->input_digest,
            metadata->compilation_digest, metadata->object_checksum
        };
        for (const auto& input : metadata->inputs) {
            result.units.push_back(input.logical_name);
            result.digests.push_back(input.checksum);
        }
        return result;
    }
    if (systemc_plugin_metadata) {
        const auto metadata = systemc_bridge().load_incremental_plugin_metadata(
            directory, diagnostics);
        if (!metadata) {
            return std::nullopt;
        }
        result.phase = ArtifactPhaseKind::systemc_link;
        result.format = metadata->format;
        result.runtime_abi = metadata->runtime_abi;
        result.language = "systemc";
        result.library = metadata->logical_library;
        result.toolchain = metadata->toolchain;
        result.target = metadata->target;
        result.digests = {
            metadata->compiler_fingerprint, metadata->input_digest,
            metadata->link_digest, metadata->library_checksum
        };
        result.digests.insert(
            result.digests.end(), metadata->object_digests.begin(),
            metadata->object_digests.end());
        for (const auto& factory : metadata->factories) {
            result.units.push_back(
                "systemc:" + metadata->logical_library + "." + factory.name);
        }
        return result;
    }
    const auto metadata = artifact::load_design_metadata(directory, diagnostics);
    if (!metadata) {
        return std::nullopt;
    }
    result.phase = ArtifactPhaseKind::elaboration;
    result.format = metadata->format;
    result.runtime_abi = metadata->runtime_abi;
    result.digests = { metadata->design_digest, metadata->cache_key };
    result.process_count = metadata->process_count;
    for (const auto& root : metadata->roots) {
        result.roots.push_back(root.alias);
        result.units.push_back(root.selected_identity);
    }
    for (const auto& object : metadata->objects) {
        result.digests.push_back(object.metadata_digest);
        result.digests.push_back(object.compilation_digest);
        result.digests.insert(
            result.digests.end(), object.unit_checksums.begin(),
            object.unit_checksums.end());
    }
    for (const auto& payload : metadata->payloads) {
        result.digests.push_back(payload.checksum);
    }
    return result;
}

// Configuration-script settings apply at elaboration; a snapshot made under
// other settings still runs, with a warning naming what changed since.
void warn_changed_snapshot_settings(
    const project::Configuration* configuration, std::string_view snapshot,
    const artifact::DesignMetadata& metadata, diagnostic::Engine& diagnostics)
{
    if (configuration == nullptr) {
        return;
    }
    std::vector<project::RecordedSetting> recorded;
    recorded.reserve(metadata.settings.size());
    for (const auto& setting : metadata.settings) {
        recorded.push_back({ setting.key, setting.value, setting.origin });
    }
    const auto current = configuration->elaboration_record();
    const auto changed = project::differing_settings(recorded, current);
    if (changed.empty()) {
        return;
    }
    std::string keys;
    for (const auto& key : changed) {
        keys += (keys.empty() ? "" : ", ") + key;
    }
    diagnostics.warning("FSIM-TCL-CFG-003",
        "snapshot '" + std::string { snapshot }
            + "' was elaborated with other configuration settings ("
            + keys + "); run fsim elaborate to apply the current ones");
}

} // namespace fsim::app

namespace fsim::app::application_detail {
namespace {

/// The tier a design is built and run at for the -O level `requested`:
/// unoptimized (O0) or optimized, which O1 to O3 all select and every
/// identity records as O2 (the design metadata holds O0 or O2).
[[nodiscard]] project::Optimization built_optimization(
    const project::Optimization requested) noexcept
{
    return requested == project::Optimization::o0
        ? project::Optimization::o0
        : project::Optimization::o2;
}

/// Loads a design artifact for a simulation (or the ahead-of-time build of
/// one). Its checksums and producing build already match, so derived state
/// it carries is adopted; the interpreter built from it validates every
/// process program as it is populated, so the loader's trial population
/// would repeat that.
std::optional<BuiltProject> load_design_artifact_for_simulation(
    const std::filesystem::path& directory,
    diagnostic::Engine& diagnostics)
{
    const elaboration::detail::DeferredProgramValidation deferred;
    const elaboration::detail::TrustedArtifactLoad trusted;
    auto built = load_design_artifact(directory, diagnostics);
    // The payloads' bytes and decode scratch are freed: give them back
    // before the kernel builds (REPLAN C2 startup peak).
    support::release_freed_heap();
    return built;
}

} // namespace

int elaborate_built_workspace(
    const cli::Invocation& invocation,
    const project::Config& config,
    std::optional<BuiltProject> built,
    diagnostic::Engine& diagnostics,
    std::ostream& output)
{
    if (!invocation.artifact_output) {
        return 1;
    }
    const auto root_count = built ? built->design.roots().size() : 0;
    auto sdf_request = make_cli_sdf_request(invocation,
        SdfControlPhase::Elaborate, config.run.delay_mode);
    // Procedural `$sdf_annotate` calls annotate at elaboration, after any
    // command-line SDF files.
    if (built) {
        for (const auto& annotation :
            built->design.sdf_annotation_requests()) {
            sdf_request.inputs.push_back({ annotation.file,
                annotation.scope.empty() ? std::string { "*" }
                                         : annotation.scope,
                "*", static_cast<std::uint64_t>(sdf_request.inputs.size()),
                0U });
        }
    }
    if (!built || !apply_sdf_session_inputs(*built, sdf_request, diagnostics)) {
        return 1;
    }
    // --aot plans its kernel on the reloaded artifact. The region graph
    // that the driver inventory built over the elaborated design is the
    // reload's graph too (same rows and layout), so it is handed over
    // rather than built again.
    std::shared_ptr<const runtime::simir::RegionGraph> region_graph;
    std::uint64_t region_graph_key { };
    if (invocation.aot == std::optional<bool> { true }) {
        using Access = elaboration::detail::ElaboratedDesignProcessAccess;
        region_graph = Access::region_graph(built->design);
        region_graph_key = Access::region_graph_key(built->design);
    }
    if (!publish_design_artifact(config, std::move(*built),
            *invocation.artifact_output, diagnostics)) {
        return 1;
    }
    if (support::exit_without_teardown()) {
        support::release_at_exit(
            std::make_unique<BuiltProject>(std::move(*built)));
    }
    output << "elaborated " << root_count
           << " root(s) into "
           << support::path_to_utf8(*invocation.artifact_output) << '\n';
    if (invocation.aot != std::optional<bool> { true }) {
        return 0;
    }
#if defined(FSIM_HAS_LLVM)
    try {
        auto reloaded = load_design_artifact_for_simulation(
            *invocation.artifact_output, diagnostics);
        if (!reloaded) {
            return 1;
        }
        reloaded->optimization = built_optimization(config.build.optimization);
        elaboration::detail::ElaboratedDesignProcessAccess::adopt_region_graph(
            reloaded->design, std::move(region_graph), region_graph_key);
        if (invocation.cache_directory) {
            reloaded->cache_path = *invocation.cache_directory;
        }
        // `--aot-scope` is accepted for compatibility and ignored: the
        // only native artifact is the v4 static-kernel cache. As a
        // simulation without trace output or coverage sets up, the static
        // kernel builds its code here (in the cache).
        const auto receipt_cache_path = reloaded->cache_path;
        reloaded->cone_fusion = !reloaded->code_coverage_enabled;
        // Native code compiles on the --jobs threads (0: all).
        const compiler::StaticKernelAheadOfTimeScope static_kernel_aot {
            config.build.jobs };
        Simulation simulation { std::move(*reloaded), config.run.max_deltas,
            SimulationEngine::v4,
            SystemVerilogVpiRuntimeUpdates::omitted };
        for (const auto& warning : simulation.setup_diagnostics()) {
            diagnostics.report(warning);
        }
        output << "AOT populated the v4 static-kernel cache, cache="
               << support::path_to_utf8(receipt_cache_path) << '\n';
    } catch (const std::exception& error) {
        diagnostics.error("FSIM-AOT-001",
            std::string { "native AOT compilation failed; the portable design "
                          "remains valid: " }
                + error.what());
        return 1;
    }
    return 0;
#else
    diagnostics.error("FSIM-AOT-001",
        "native AOT compilation requires an LLVM-enabled fsim build; the "
        "portable design remains valid");
    return 1;
#endif
}

int handle_elaborate(const cli::Invocation& invocation,
    const project::Config& config, diagnostic::Engine& diagnostics,
    std::ostream& output, std::ostream&)
{
    // The paths this elaboration reads resolve once each (C4).
    const application_detail::PathResolutionScope path_resolution;
    // Each selected object's metadata is read once (plan B2).
    const artifact::ObjectReadScope object_reads;
    // The VITAL cells of the SDF files annotate their timing generics while
    // the design is built (IEEE 1076.4-2000 5.1.1).
    auto build_config = config;
    add_sdf_vital_inputs(build_config, invocation);
    auto built = build_objects(build_config, invocation.objects,
        invocation.systemc_plugins, diagnostics);
    return elaborate_built_workspace(invocation, config, std::move(built),
        diagnostics, output);
}

static int handle_simulate_impl(
    const cli::Invocation& invocation,
    const project::Config& config,
    diagnostic::Engine& diagnostics,
    std::ostream& output,
    const SimulationOutputSink sink)
{
    if (!invocation.design) {
        return 1;
    }
    const auto metadata = artifact::load_design_metadata(
        *invocation.design, diagnostics);
    if (!metadata) {
        return 1;
    }
    if (config.coverage.enabled && !metadata->code_coverage.enabled) {
        diagnostics.error("FSIM-COV-008",
            ".fsimdesign has no code-coverage instrumentation; re-elaborate with --code-coverage");
        return 1;
    }
    warn_changed_snapshot_settings(invocation.configuration.get(),
        invocation.snapshot, *metadata, diagnostics);
    if (invocation.delay_mode
        && metadata->delay_mode
            != project::to_string(*invocation.delay_mode)) {
        diagnostics.error(
            "FSIM-ART-0014",
            "requested delay mode '"
                + std::string { project::to_string(*invocation.delay_mode) }
                + "' does not match the elaborated .fsimdesign delay mode '"
                + metadata->delay_mode + "'");
        return 1;
    }
    auto built = load_design_artifact_for_simulation(
        *invocation.design, diagnostics);
    if (!built) {
        return 1;
    }
    // Native lowering is a simulation-time choice. The design artifact keeps
    // the elaborated HDL state, while an explicit standalone -O selection
    // must govern the JIT pipeline and native-cache identity for this run.
    built->optimization = built_optimization(config.build.optimization);
    if (invocation.cache_directory) {
        built->cache_path = *invocation.cache_directory;
    }
    // Files a simulation names ($fopen, $readmemh, $coverage_save) resolve
    // against the workspace, the directory the run starts in, never the
    // snapshot's storage; --file-root overrides it.
    if (invocation.file_root) {
        built->file_root = *invocation.file_root;
    } else if (!config.base_directory.empty()) {
        built->file_root = config.base_directory;
    }
    if (invocation.random_seed) {
        built->seed = entropy_seed();
        built->entropy_seed = true;
    } else if (invocation.seed) {
        built->seed = *invocation.seed;
        built->entropy_seed = false;
    }
    const auto sdf_request = make_cli_sdf_request(invocation,
        SdfControlPhase::Simulate, config.run.delay_mode);
    // The SDF session applied to a design loaded from the artifact; a reset
    // reloads the design and applies it again (IEEE 1800-2023 D.8).
    const auto apply_sdf = [&](BuiltProject& project) {
        if (sdf_request.inputs.empty()) {
            return true;
        }
        auto planned = plan_sdf_session_inputs(
            project.design, project.time_resolution, project.cache_key,
            sdf_request, { }, diagnostics,
            { &project.design_ir, &project.systemverilog_hir });
        if (!planned) {
            return false;
        }
        project.design = std::move(planned->design);
        apply_sdf_session_cache_identity(project, *planned->control);
        return true;
    };
    if (!apply_sdf(*built)) {
        return 1;
    }
    // Engine v4 is the default; `compiled` names it too (the per-process
    // JIT is retired, docs/simulation-engine-v4-progress.md).
    const auto engine = invocation.engine.value_or("v4");
    const auto simulation_engine = engine == "interpreter"
        ? SimulationEngine::interpreter
        : engine == "debug" ? SimulationEngine::debug
                            : SimulationEngine::v4;
    const auto design_file = *invocation.design;
    return run_built_project(
        std::move(*built), simulation_engine,
        config, invocation.plusargs, diagnostics, output,
        simulation_engine == SimulationEngine::debug
            ? SimulationOutputSink::callback : sink,
        [&diagnostics, design_file, apply_sdf]()
            -> std::optional<BuiltProject> {
            auto again = load_design_artifact_for_simulation(
                design_file, diagnostics);
            if (!again || !apply_sdf(*again)) {
                return std::nullopt;
            }
            return again;
        });
}

int handle_simulate(
    const cli::Invocation& invocation,
    const project::Config& config,
    diagnostic::Engine& diagnostics,
    std::ostream& output,
    std::ostream&)
{
    return handle_simulate_impl(invocation, config, diagnostics, output,
        SimulationOutputSink::callback);
}

int handle_simulate_stdio(
    const cli::Invocation& invocation,
    const project::Config& config,
    diagnostic::Engine& diagnostics,
    std::ostream& output,
    std::ostream&)
{
    return handle_simulate_impl(invocation, config, diagnostics, output,
        SimulationOutputSink::builtin_stdout);
}

std::optional<std::filesystem::path> embedded_plugin_directory(std::string& error)
{
    return systemc_bridge().private_native_directory(error);
}

} // namespace fsim::app::application_detail
