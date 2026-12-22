// SPDX-License-Identifier: Apache-2.0
#include "application_workspace_internal.hpp"
#include "application_internal.hpp"
#include "application_compiled_hir_cache_revision.hpp"
#include "application_trace_control.hpp"
#include "application_trace_hierarchy.hpp"
#include "application_trace_observation.hpp"
#include "fsim/app/artifact_schema.hpp"
#if defined(FSIM_HAS_LLVM)
#include "fsim/compiler/static_kernel_codegen.hpp"
#endif
#include "fsim/runtime/fst_value_encoder.hpp"
#include "fsim/runtime/fst_writer.hpp"
#include "fsim/support/glob_match.hpp"
#include "fsim/support/native_filesystem.hpp"
#include "fsim/support/path.hpp"
#include "fsim/app/application.hpp"
#include "fsim/app/built_project.hpp"
#include "fsim/app/trace_api.hpp"
#include "fsim/artifact/coverage_identity.hpp"
#include "fsim/compiler/object_cache.hpp"
#include "fsim/diagnostic/diagnostic.hpp"
#include "fsim/elaboration/elaborator.hpp"
#include "fsim/frontend/design_core.hpp"
#include "fsim/frontend/preprocessor.hpp"
#include "fsim/frontend/systemverilog_scalars.hpp"
#include "fsim/project/project.hpp"
#include "fsim/runtime/logic.hpp"
#include "fsim/runtime/packed_value.hpp"
#include "fsim/runtime/simir_ids.hpp"
#include "fsim/runtime/systemverilog_scalar.hpp"
#include "fsim/runtime/trace_model.hpp"
#include "fsim/runtime/vcd_writer.hpp"
#include "fsim/semantic/compiled_design.hpp"
#include "fsim/semantic/design_ir.hpp"
#include "fsim/semantic/model.hpp"
#include "fsim/semantic/vhdl_hir.hpp"
#include "fsim/semantic/vhdl_subtype_marks.hpp"
#include "fsim/version.hpp"
#include "fsim/runtime/simir.hpp"

#include <algorithm>
#include <cctype>
#include <cstdlib>
#include <filesystem>
#include <limits>
#include <map>
#include <set>
#include <array>
#include <charconv>
#include <cstdint>
#include <exception>
#include <ios>
#include <iterator>
#include <memory>
#include <optional>
#include <span>
#include <stdexcept>
#include <string>
#include <string_view>
#include <system_error>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>

namespace fsim::app::application_detail {

HdlVcdState::~HdlVcdState()
{
    if (remove_observer && observer != 0) {
        remove_observer(observer);
    }
    if (current_time) {
        for (auto& file : extended_files) {
            if (!file->begun || file->closed) {
                continue;
            }
            const auto now = current_time();
            if (now > std::numeric_limits<SimulationTick>::max()
                    / file->tick_multiplier) {
                continue;
            }
            file->stream << "$vcdclose #"
                         << now * file->tick_multiplier << " $end\n";
            file->stream.flush();
            file->closed = true;
        }
    }
}

namespace {

    // The order in which VHDL files were analyzed selects an entity's
    // architecture only when its architectures come from more than one file
    // (IEEE 1076-2008 7.3.3), so only those files' order is part of a key.
    void add_vhdl_analysis_order(compiler::CacheKeyBuilder& key,
        const semantic::CompiledDesign& design)
    {
        const auto& spans = design.semantics.source_spans();
        const auto& files = design.semantics.source_files();
        const auto folded = [](const std::string_view name) {
            std::string result { name.empty() ? std::string_view { "work" } : name };
            if (!result.starts_with('\\')) {
                std::ranges::transform(result, result.begin(), [](const char character) {
                    return static_cast<char>(
                        std::tolower(static_cast<unsigned char>(character)));
                });
            }
            return result;
        };
        std::map<std::pair<std::string, std::string>, std::set<std::string>> entity_files;
        for (const auto& unit : design.vhdl_units()) {
            if (unit.kind != semantic::vhdl::UnitKind::architecture
                || !unit.source.valid() || unit.source.value() >= spans.size()) {
                continue;
            }
            const auto file = spans[unit.source.value()].file;
            if (!file.valid() || file.value() >= files.size()
                || files[file.value()].content_digest.empty()) {
                continue;
            }
            entity_files[{ folded(unit.library), folded(unit.primary_name) }].insert(
                files[file.value()].content_digest);
        }
        std::set<std::string> ordered_files;
        for (const auto& [entity, digests] : entity_files) {
            if (digests.size() > 1U) {
                ordered_files.insert(digests.begin(), digests.end());
            }
        }
        std::vector<std::pair<std::size_t, std::string>> ranked;
        for (const auto& digest : ordered_files) {
            if (const auto rank = design.vhdl_analysis_rank(digest)) {
                ranked.emplace_back(*rank, digest);
            }
        }
        std::ranges::sort(ranked);
        for (const auto& [rank, digest] : ranked) {
            key.add("vhdl-analysis-order", digest);
        }
    }

    void write_trace_observation(
        TraceState& state,
        const TraceObservationRecord& record);

} // namespace

void add_compiled_hir_cache_key_identity(
    compiler::CacheKeyBuilder& key)
{
    add_compiled_hir_cache_key_identity(
        key, compiled_hir_cache_producer_revision);
}

void add_compiled_hir_cache_key_identity(
    compiler::CacheKeyBuilder& key,
    const std::uint32_t producer_revision)
{
    key.add("ordinary-cache-payload", "fsim-compiled-hir-bundle-v1");
    key.add("compiled-hir-cache-producer-revision",
        std::to_string(producer_revision));
    key.add(
        "compiled-hir-bundle-schema",
        std::to_string(kCompiledHirBundleSchema));
    key.add("semantic-state-schema", std::to_string(kSemanticStateSchema));
    key.add(
        "systemverilog-hir-state-schema",
        std::to_string(kSystemVerilogConstraintHirStateSchema));
    key.add("vhdl-hir-state-schema", std::to_string(kVhdlHirStateSchema));
}

std::string make_cache_key(
    const project::Config& config,
    const CheckedProject& checked,
    const std::span<const project::ProjectSection::TopLevel> tops,
    const std::string_view resolution,
    const std::string_view systemc_plugin_key,
    diagnostic::Engine& diagnostics)
{
    std::map<std::filesystem::path::string_type, std::string>
        stable_source_names;
    const auto stable_source_name = [&stable_source_names, &config](
                                        const std::filesystem::path& path)
        -> const std::string& {
        const auto& spelling = path.native();
        const auto found = stable_source_names.find(spelling);
        if (found != stable_source_names.end()) {
            return found->second;
        }
        return stable_source_names
            .emplace(spelling,
                stable_cache_source_name(path, config.base_directory))
            .first->second;
    };

    compiler::CacheKeyBuilder key;
    add_compiled_hir_cache_key_identity(key);
    key.add("fsim-version", version);
    key.add("runtime-abi", std::to_string(runtime_abi_version));
    key.add("target", target_name());
    key.add("root-count", std::to_string(tops.size()));
    for (const auto& top : tops) {
        key.add("root-alias", top.alias);
        key.add("root-target", top.target);
    }
    key.add("time-resolution", resolution);
    key.add("delay-mode", project::to_string(config.run.delay_mode));
    key.add("optimization", project::to_string(config.build.optimization));
    const auto coverage_identity = artifact::make_code_coverage_artifact_identity(
        code_coverage_enabled(config));
    if (!coverage_identity.ok()) {
        diagnostics.error(
            std::string { artifact::kCodeCoverageArtifactDiagnostic },
            "could not construct the v3 design-cache coverage identity");
        return { };
    }
    key.add("code-coverage-identity", coverage_identity.identity.digest);
    if (code_coverage_enabled(config)) {
        key.add("code-coverage-hir-instrumentation", "module-procedural-v1");
    }
    key.add("llvm", production_llvm_version);
    key.add("standard-library", standard_library_cache_version);
    if (!checked.objects.empty()) {
        key.add("workspace-object-order", "managed-catalog-identity-v2");
    }
    add_vhdl_analysis_order(key, checked);
    add_systemverilog_standard_package_identities(key, checked);
    key.add("vhdl-compatibility-profile", vhdl_compatibility_profile());
    key.add(
        "verilog-preprocessor",
        frontend::verilog_preprocessor_cache_version);
    key.add("systemc-plugin", systemc_plugin_key);
    key.add(
        "uvm-release",
        project::to_string(checked.systemverilog_uvm_provenance.release));
    key.add(
        "uvm-source-identity",
        checked.systemverilog_uvm_provenance.source_identity);
    if (checked.trace_archive) {
        key.add("trace-profile", checked.trace_archive->semantic_identity);
        key.add("trace-declarations",
            checked.trace_archive->declaration_identity);
    }
    std::vector<std::string> search_libraries;
    search_libraries.reserve(
        config.elaboration.search_libraries.size());
    for (const auto& library : config.elaboration.search_libraries) {
        if (std::ranges::find(search_libraries, library)
            == search_libraries.end()) {
            search_libraries.push_back(library);
            key.add("elaboration-search-library", library);
        }
    }
    std::size_t hdl_source_index = 0;
    std::size_t systemc_source_index = 0;
    for (const auto& set : config.source_sets) {
        key.add("language", project::to_string(set.language));
        key.add("standard", set.standard);
        key.add(
            "compatibility-profile",
            project::compatibility_profile(set.compatibility_switches));
        if (set.language == project::Language::vhdl
            && !set.vhdl_compatibility.empty()) {
            key.add("vhdl-source-compatibility", set.vhdl_compatibility);
        }
        key.add("library", set.library);
        key.add("compilation-unit", set.compilation_unit);
        key.add("uvm-release", project::to_string(set.uvm_release));
        for (const auto& define : set.defines) {
            key.add("define", define);
        }
        if (!set.default_timescale.empty()) {
            key.add("default-timescale", set.default_timescale);
        }
        for (const auto& include : set.include_directories) {
            key.add(
                "include",
                stable_source_name(include));
        }
        for (const auto& file : set.files) {
            key.add(
                "source-path",
                stable_source_name(file));
            if (set.language == project::Language::systemc) {
                if (systemc_source_index
                        >= checked.systemc_sources.size()
                    || !same_source_path(
                        checked.systemc_sources[systemc_source_index].path,
                        file)) {
                    diagnostics.error(
                        "FSIM-CACHE-0001",
                        "checked SystemC source identity is inconsistent for '"
                            + fsim::support::path_to_utf8(file)
                            + "'");
                    return { };
                }
                key.add(
                    "source-content",
                    checked.systemc_sources[systemc_source_index]
                        .content_digest);
                key.add(
                    "source-compilation-unit",
                    checked.systemc_sources[systemc_source_index]
                        .compilation_unit_digest);
                ++systemc_source_index;
                continue;
            }
            if (hdl_source_index >= checked.hdl_sources.size()
                || !same_source_path(
                    checked.hdl_sources[hdl_source_index].path, file)) {
                diagnostics.error(
                    "FSIM-CACHE-0001",
                    "parsed source identity is inconsistent for '"
                        + fsim::support::path_to_utf8(file) + "'");
                return { };
            }
            key.add(
                "source-content",
                checked.hdl_sources[hdl_source_index].content_digest);
            key.add(
                "source-compilation-unit",
                checked.hdl_sources[hdl_source_index]
                    .compilation_unit_digest);
            for (const auto& dependency :
                checked.hdl_sources[hdl_source_index].dependencies) {
                key.add(
                    "dependency-path",
                    stable_source_name(dependency.path));
                key.add(
                    "dependency-content",
                    dependency.content_digest);
            }
            ++hdl_source_index;
        }
    }
    for (const auto& mapped : checked.mapped_libraries) {
        key.add("mapped-library", mapped.library);
        key.add("mapped-metadata", mapped.metadata_digest);
        for (const auto& checksum : mapped.unit_checksums) {
            key.add("mapped-unit", checksum);
        }
        key.add("mapped-native-accepted", mapped.native_accepted ? "1" : "0");
        key.add("mapped-native-kind", mapped.native_kind);
        key.add("mapped-native-fingerprint", mapped.native_fingerprint);
    }
    for (const auto& object : checked.objects) {
        key.add("object-metadata", object.metadata_digest);
        key.add("object-compilation", object.compilation_digest);
        key.add("object-language", object.language);
        key.add("object-standard", object.standard);
        key.add("object-compatibility-profile", object.compatibility_profile);
        key.add("object-library", object.library);
        key.add("object-code-coverage", object.code_coverage.digest);
        for (const auto& checksum : object.unit_checksums) {
            key.add("object-unit", checksum);
        }
    }
    for (; hdl_source_index < checked.hdl_sources.size(); ++hdl_source_index) {
        const auto& source = checked.hdl_sources[hdl_source_index];
        key.add(
            "mapped-source-path",
            stable_source_name(source.path));
        key.add("mapped-source-content", source.content_digest);
        key.add("mapped-source-compilation-unit", source.compilation_unit_digest);
    }
    for (const auto& source : checked.standard_sources) {
        key.add(
            "standard-source-name",
            fsim::support::path_to_utf8(source.path.filename()));
        key.add("standard-source-content", source.content_digest);
        key.add(
            "standard-source-compilation-unit",
            source.compilation_unit_digest);
    }
    for (const auto& binding : config.bindings) {
        key.add("binding-instance", binding.instance);
        key.add("binding-target", binding.target.value_or("<inferred>"));
        key.add("binding-resolver", binding.resolver.value_or(""));
    }
    return key.finish();
}

std::optional<std::vector<std::string>>
make_specialization_cache_keys(
    const project::Config& config,
    const CheckedProject& checked,
    const semantic::design::DesignIr& design,
    const std::string_view systemc_plugin_key,
    diagnostic::Engine& diagnostics)
{
    struct SourceSettings {
        const project::SourceSet* source_set { };
        const CheckedSource* checked_source { };
    };
    const project::SourceSet standard_source_set = [] {
        project::SourceSet source_set;
        source_set.language = project::Language::vhdl;
        source_set.standard = "2008";
        source_set.library = "ieee";
        source_set.compilation_unit = "file";
        return source_set;
    }();
    const auto resolve_settings =
        [&](const semantic::design::Specialization& specialization,
            const std::string_view source,
            const bool require_specialization_library)
        -> std::optional<SourceSettings> {
        const auto source_path = fsim::support::path_from_utf8(source)
                                     .lexically_normal();
        if (specialization.language == semantic::Language::vhdl
            && !require_specialization_library) {
            std::string_view transported_content_digest;
            for (const auto& candidate : checked.hdl_sources) {
                if (same_source_path(candidate.path, source_path)) {
                    transported_content_digest = candidate.content_digest;
                    break;
                }
            }
            const CheckedSource* standard_dependency = nullptr;
            bool ambiguous_standard_dependency { };
            for (const auto& candidate : checked.standard_sources) {
                if (candidate.path.filename() != source_path.filename()
                    || (!transported_content_digest.empty()
                        && candidate.content_digest
                            != transported_content_digest)) {
                    continue;
                }
                if (standard_dependency != nullptr) {
                    if (standard_dependency->content_digest
                        != candidate.content_digest) {
                        ambiguous_standard_dependency = true;
                        break;
                    }
                    continue;
                }
                standard_dependency = &candidate;
            }
            if (!ambiguous_standard_dependency
                && standard_dependency != nullptr) {
                return SourceSettings {
                    &standard_source_set, standard_dependency
                };
            }
        }
        const CheckedSource* checked_source = nullptr;
        for (const auto& candidate : checked.hdl_sources) {
            if (same_source_path(candidate.path, source_path)) {
                checked_source = &candidate;
                break;
            }
            const auto dependency = std::ranges::find_if(
                candidate.dependencies,
                [&](const CheckedSource::Dependency& item) {
                    return same_source_path(item.path, source_path);
                });
            if (dependency == candidate.dependencies.end()) {
                continue;
            }
            const CheckedSource* standard_dependency = nullptr;
            bool ambiguous_standard_dependency { };
            for (const auto& standard : checked.standard_sources) {
                if (standard.content_digest != dependency->content_digest) {
                    continue;
                }
                if (standard_dependency != nullptr) {
                    continue;
                }
                standard_dependency = &standard;
            }
            if (!ambiguous_standard_dependency
                && standard_dependency != nullptr
                && specialization.language == semantic::Language::vhdl
                && (!require_specialization_library
                    || specialization.library == "ieee")) {
                return SourceSettings {
                    &standard_source_set, standard_dependency
                };
            }
            checked_source = &candidate;
            break;
        }
        if (checked_source != nullptr) {
            for (const auto& source_set : config.source_sets) {
                if (source_set.language == project::Language::systemc) {
                    continue;
                }
                const auto source_language = source_set.language == project::Language::vhdl
                    ? semantic::Language::vhdl
                    : source_set.language == project::Language::verilog
                    ? semantic::Language::verilog
                    : semantic::Language::system_verilog;
                if (source_language != specialization.language) {
                    continue;
                }
                if (require_specialization_library
                    && (source_set.library.empty()
                               ? "work"
                               : source_set.library)
                        != specialization.library) {
                    continue;
                }
                if (std::any_of(
                        source_set.files.begin(),
                        source_set.files.end(),
                        [&](const std::filesystem::path& candidate) {
                            return same_source_path(
                                candidate, checked_source->path);
                        })) {
                    return SourceSettings { &source_set, checked_source };
                }
            }
            for (const auto& mapped : checked.mapped_libraries) {
                for (const auto& source_set : mapped.source_settings) {
                    const auto source_language = source_set.language == project::Language::vhdl
                        ? semantic::Language::vhdl
                        : source_set.language == project::Language::verilog
                        ? semantic::Language::verilog
                        : semantic::Language::system_verilog;
                    if (source_language != specialization.language
                        || (require_specialization_library
                            && source_set.library != specialization.library)) {
                        continue;
                    }
                    if (std::ranges::any_of(
                            source_set.files,
                            [&](const auto& candidate) {
                                return same_source_path(
                                    candidate, checked_source->path);
                            })) {
                        return SourceSettings { &source_set, checked_source };
                    }
                }
            }
            for (const auto& object : checked.objects) {
                const auto& source_set = object.source_settings;
                const auto source_language = source_set.language == project::Language::vhdl
                    ? semantic::Language::vhdl
                    : source_set.language == project::Language::verilog
                    ? semantic::Language::verilog
                    : semantic::Language::system_verilog;
                if (source_language != specialization.language
                    || (require_specialization_library
                        && source_set.library != specialization.library)) {
                    continue;
                }
                if (std::ranges::any_of(
                        source_set.files,
                        [&](const auto& candidate) {
                            return same_source_path(
                                candidate, checked_source->path);
                        })) {
                    return SourceSettings { &source_set, checked_source };
                }
            }
        }
        if (specialization.language != semantic::Language::vhdl
            || (require_specialization_library
                && specialization.library != "ieee")) {
            return std::nullopt;
        }
        for (const auto& candidate : checked.standard_sources) {
            if (same_source_path(candidate.path, source_path)) {
                return SourceSettings { &standard_source_set, &candidate };
            }
        }
        return std::nullopt;
    };
    std::unordered_map<std::string, std::optional<SourceSettings>> settings_cache;
    const auto settings_for =
        [&](const semantic::design::Specialization& specialization,
            const std::string_view source,
            const bool require_specialization_library)
        -> std::optional<SourceSettings> {
        std::string key = std::to_string(
            static_cast<unsigned>(specialization.language));
        key.push_back('\0');
        key.push_back(require_specialization_library ? '1' : '0');
        key.push_back('\0');
        if (require_specialization_library) {
            key.append(specialization.library);
        }
        key.push_back('\0');
        key.append(fsim::support::path_to_utf8(
            fsim::support::path_from_utf8(source).lexically_normal()));
        if (const auto found = settings_cache.find(key);
            found != settings_cache.end()) {
            return found->second;
        }
        const auto inserted = settings_cache.emplace(
            std::move(key),
            resolve_settings(
                specialization, source, require_specialization_library))
                                  .first;
        return inserted->second;
    };
    struct CompiledSourceIdentity {
        const semantic::SourceFile* source { };
        std::string_view compilation_unit;
        std::string_view standard;
        std::string_view compatibility_profile;
        std::string_view library;
    };
    const auto resolve_compiled_source_identity =
        [&](const semantic::Language language,
            const std::string_view source)
        -> std::optional<CompiledSourceIdentity> {
        const auto source_path = fsim::support::path_from_utf8(source)
                                     .lexically_normal();
        auto source_record = std::ranges::find_if(
            checked.semantics.source_files(),
            [&](const semantic::SourceFile& candidate) {
                return same_source_path(
                    fsim::support::path_from_utf8(
                        candidate.physical_name),
                    source_path);
            });
        if (source_record == checked.semantics.source_files().end()) {
            const CheckedSource* standard_source = nullptr;
            bool ambiguous { };
            for (const auto& candidate : checked.standard_sources) {
                if (candidate.path.filename() != source_path.filename()) {
                    continue;
                }
                if (standard_source != nullptr) {
                    if (standard_source->content_digest
                        != candidate.content_digest) {
                        ambiguous = true;
                        break;
                    }
                    continue;
                }
                standard_source = &candidate;
            }
            if (!ambiguous && standard_source != nullptr) {
                auto matching_source
                    = checked.semantics.source_files().end();
                for (auto candidate
                     = checked.semantics.source_files().begin();
                     candidate != checked.semantics.source_files().end();
                     ++candidate) {
                    if (candidate->content_digest
                        != standard_source->content_digest) {
                        continue;
                    }
                    if (matching_source
                        != checked.semantics.source_files().end()) {
                        matching_source
                            = checked.semantics.source_files().end();
                        break;
                    }
                    matching_source = candidate;
                }
                source_record = matching_source;
            }
        }
        if (source_record == checked.semantics.source_files().end()) {
            return std::nullopt;
        }
        const auto source_matches = [&](const auto& candidate) {
            if (!candidate.source.valid()
                || candidate.source.value()
                    >= checked.semantics.source_spans().size()) {
                return false;
            }
            return checked.semantics.source_spans()[
                       candidate.source.value()].file
                == source_record->id;
        };
        if (language == semantic::Language::vhdl) {
            const auto unit = std::ranges::find_if(
                checked.vhdl_hir.units(), source_matches);
            if (unit != checked.vhdl_hir.units().end()) {
                return CompiledSourceIdentity {
                    &*source_record, unit->compilation_unit_identity,
                    unit->standard, unit->compatibility_profile,
                    unit->library
                };
            }
        } else {
            const auto unit = std::ranges::find_if(
                checked.systemverilog_hir.units(), source_matches);
            if (unit != checked.systemverilog_hir.units().end()) {
                return CompiledSourceIdentity {
                    &*source_record, unit->compilation_unit_identity,
                    unit->standard, unit->compatibility_profile,
                    unit->library
                };
            }
        }
        return std::nullopt;
    };
    std::unordered_map<
        std::string, std::optional<CompiledSourceIdentity>>
        compiled_source_cache;
    const auto compiled_source_identity =
        [&](const semantic::Language language,
            const std::string_view source)
        -> std::optional<CompiledSourceIdentity> {
        std::string key = std::to_string(
            static_cast<unsigned>(language));
        key.push_back('\0');
        key.append(fsim::support::path_to_utf8(
            fsim::support::path_from_utf8(source).lexically_normal()));
        if (const auto found = compiled_source_cache.find(key);
            found != compiled_source_cache.end()) {
            return found->second;
        }
        const auto inserted = compiled_source_cache.emplace(
            std::move(key),
            resolve_compiled_source_identity(language, source));
        return inserted.first->second;
    };

    // The SystemC runtime mapping is the same for every specialization, so
    // its key fields are derived once.
    std::vector<std::pair<std::string_view, std::string>> systemc_fields;
    const auto add_systemc_field
        = [&](const std::string_view label, const std::string_view value) {
              systemc_fields.emplace_back(label, std::string { value });
          };
    add_systemc_field("systemc-runtime-schema", "fsim-systemc-runtime-v2");
    add_systemc_field("systemc-plugin", systemc_plugin_key);
    add_systemc_field(
        "systemc-instance-count",
        std::to_string(std::ranges::count_if(
            design.specializations(), [](const auto& item) {
                return item.language == semantic::Language::systemc;
            })));
    for (const auto& systemc : design.specializations()) {
        if (systemc.language != semantic::Language::systemc) {
            continue;
        }
        const auto& instance = design.instances()[systemc.instance.value()];
        add_systemc_field("systemc-instance-id", std::to_string(systemc.id.value()));
        add_systemc_field("systemc-factory-target", systemc.name);
        add_systemc_field("systemc-instance-path", design.path(instance.path));
        add_systemc_field(
            "systemc-construction-count",
            std::to_string(systemc.parameters.size()));
        for (const auto& parameter : systemc.parameters) {
            add_systemc_field("systemc-construction-name", parameter.name);
            add_systemc_field("systemc-construction-value", parameter.identity);
        }
    }
    add_systemc_field("systemc-boundary-count", std::to_string(std::ranges::count_if(design.boundaries(), [](const auto& boundary) {
        return boundary.kind
            != semantic::design::BoundaryKind::language_conversion;
    })));
    for (const auto& boundary : design.boundaries()) {
        if (boundary.kind
            == semantic::design::BoundaryKind::language_conversion) {
            continue;
        }
        add_systemc_field("systemc-boundary-kind", std::to_string(static_cast<unsigned>(boundary.kind)));
        add_systemc_field("systemc-boundary-id", std::to_string(boundary.id.value()));
        add_systemc_field("systemc-boundary-path", design.path(boundary.path));
        add_systemc_field("systemc-boundary-object", boundary.object ? std::to_string(boundary.object->value()) : "none");
        add_systemc_field("systemc-boundary-process", boundary.process ? std::to_string(design.processes()[boundary.process->value()].runtime_index) : "none");
        add_systemc_field("systemc-boundary-port-writable",
            boundary.port && design.ports()[boundary.port->value()].writable
                ? "true"
                : "false");
    }
    add_systemc_field("systemc-object-count", std::to_string(std::ranges::count_if(design.objects(), [](const auto& object) {
        return object.kind >= semantic::design::ObjectKind::systemc_module;
    })));
    for (const auto& object : design.objects()) {
        if (object.kind < semantic::design::ObjectKind::systemc_module) {
            continue;
        }
        add_systemc_field("systemc-object-kind", std::to_string(static_cast<unsigned>(object.kind)));
        add_systemc_field("systemc-object-id", std::to_string(object.id.value()));
        add_systemc_field("systemc-object-path", design.path(object.path));
        add_systemc_field("systemc-object-type", object.external_type);
        add_systemc_field("systemc-object-runtime", std::to_string(object.runtime_index));
    }
    std::vector<std::string> result;
    result.reserve(design.specializations().size());
    for (const auto& specialization : design.specializations()) {
        if (specialization.language == semantic::Language::systemc) {
            continue;
        }
        const auto source_name = specialization.source
            ? checked.semantics.source_files()[checked.semantics.source_spans()[specialization.source->value()].file.value()]
                  .physical_name
            : std::string { };
        const auto settings = settings_for(
            specialization, source_name, true);
        // A unit of the precompiled UVM library the check loaded (owner
        // D2-Q9) has no source set: its library's key (release, kit and
        // compile options, in the UVM source identity) determines it.
        if (!settings) {
            const auto environment = compiled_source_identity(
                specialization.language, source_name);
            if (environment && !environment->compilation_unit.empty()
                && environment->library == uvm_library_name
                && !checked.systemverilog_uvm_provenance.source_identity.empty()) {
                compiler::CacheKeyBuilder key;
                key.add(
                    "specialization-provenance-schema",
                    "fsim-specialization-provenance-v11-uvm-library");
                key.add("fsim-version", version);
                key.add("standard-library", standard_library_cache_version);
                key.add("delay-mode", project::to_string(config.run.delay_mode));
                key.add("unit", specialization.name);
                key.add("selected-logical-library", specialization.library);
                key.add("source-content", environment->source->content_digest);
                key.add("source-compilation-unit", environment->compilation_unit);
                key.add("uvm-release",
                    project::to_string(checked.systemverilog_uvm_provenance.release));
                key.add("uvm-source-identity",
                    checked.systemverilog_uvm_provenance.source_identity);
                for (const auto& parameter : specialization.parameters) {
                    key.add("parameter-name", parameter.name);
                    key.add("parameter-value", parameter.identity);
                }
                for (const auto& [label, value] : systemc_fields) {
                    key.add(label, value);
                }
                result.push_back(key.finish());
                continue;
            }
        }
        if (!settings) {
            diagnostics.error(
                "FSIM-CACHE-0001",
                "cannot associate elaborated specialization '"
                    + specialization.name + "' with semantic source '"
                    + source_name + "'");
            return std::nullopt;
        }

        compiler::CacheKeyBuilder key;
        key.add(
            "specialization-provenance-schema",
            "fsim-specialization-provenance-v11-compiled-source-identity");
        key.add("fsim-version", version);
        key.add("standard-library", standard_library_cache_version);
        key.add("workspace-object-order", "managed-catalog-identity-v2");
        add_vhdl_analysis_order(key, checked);
        add_systemverilog_standard_package_identities(key, checked);
        key.add(
            "vhdl-compatibility-profile",
            vhdl_compatibility_profile());
        key.add("delay-mode", project::to_string(config.run.delay_mode));
        key.add(
            "verilog-preprocessor",
            frontend::verilog_preprocessor_cache_version);
        key.add("unit", specialization.name);
        key.add("selected-unit-identity", specialization.name);
        key.add("selected-logical-library", specialization.library);
        if (settings->source_set->language == project::Language::vhdl
            && !settings->source_set->vhdl_compatibility.empty()) {
            key.add(
                "vhdl-source-compatibility",
                settings->source_set->vhdl_compatibility);
        }
        key.add(
            "uvm-release",
            project::to_string(checked.systemverilog_uvm_provenance.release));
        key.add(
            "uvm-source-identity",
            checked.systemverilog_uvm_provenance.source_identity);
        std::vector<std::string> specialization_search_libraries;
        specialization_search_libraries.reserve(
            config.elaboration.search_libraries.size());
        for (const auto& library :
            config.elaboration.search_libraries) {
            if (std::ranges::find(
                    specialization_search_libraries, library)
                == specialization_search_libraries.end()) {
                specialization_search_libraries.push_back(library);
                key.add("elaboration-search-library", library);
            }
        }
        const auto compiled_source = compiled_source_identity(
            specialization.language, source_name);
        if (!compiled_source || compiled_source->compilation_unit.empty()) {
            diagnostics.error(
                "FSIM-CACHE-0001",
                "cannot associate elaborated specialization '"
                    + specialization.name
                    + "' with a compiled-HIR source identity");
            return std::nullopt;
        }
        key.add(
            "source-content",
            settings->checked_source->content_digest);
        key.add(
            "source-compilation-unit",
            compiled_source->compilation_unit);
        // The dependencies are a set: the key takes them in one order,
        // whatever order the units that hold them were loaded in.
        std::vector<std::string> ordered_dependencies {
            specialization.source_dependencies.begin(),
            specialization.source_dependencies.end()
        };
        std::ranges::sort(ordered_dependencies);
        const auto duplicates = std::ranges::unique(ordered_dependencies);
        ordered_dependencies.erase(duplicates.begin(), duplicates.end());
        for (const auto& dependency_source : ordered_dependencies) {
            const auto dependency_settings = settings_for(
                specialization, dependency_source, false);
            if (!dependency_settings) {
                const CheckedSource* standard_source = nullptr;
                bool ambiguous_standard_source { };
                const auto dependency_filename
                    = fsim::support::path_from_utf8(dependency_source)
                          .filename();
                for (const auto& candidate : checked.standard_sources) {
                    if (candidate.path.filename()
                        != dependency_filename) {
                        continue;
                    }
                    if (standard_source != nullptr) {
                        if (standard_source->content_digest
                            != candidate.content_digest) {
                            ambiguous_standard_source = true;
                            break;
                        }
                        continue;
                    }
                    standard_source = &candidate;
                }
                const auto dependency_compiled_source
                    = compiled_source_identity(
                        semantic::Language::vhdl,
                        standard_source != nullptr
                                && !ambiguous_standard_source
                            ? fsim::support::path_to_utf8(
                                  standard_source->path)
                            : dependency_source);
                if (dependency_compiled_source) {
                    key.add(
                        "semantic-dependency-source-content",
                        standard_source != nullptr
                                && !ambiguous_standard_source
                            ? standard_source->content_digest
                            : dependency_compiled_source->source
                                  ->content_digest);
                    key.add(
                        "semantic-dependency-source-compilation-unit",
                        dependency_compiled_source->compilation_unit);
                    key.add(
                        "semantic-dependency-language", "vhdl");
                    key.add(
                        "semantic-dependency-standard",
                        dependency_compiled_source->standard);
                    key.add(
                        "semantic-dependency-compatibility-profile",
                        vhdl_compatibility_profile());
                    key.add(
                        "semantic-dependency-library",
                        dependency_compiled_source->library);
                    key.add(
                        "semantic-dependency-compilation-unit", "file");
                    key.add(
                        "semantic-dependency-uvm-release", "none");
                    continue;
                }
                // A source of the compiled environment (the precompiled UVM
                // library): the identity it was compiled with.
                if (const auto environment_source = compiled_source_identity(
                        semantic::Language::system_verilog, dependency_source);
                    environment_source
                    && !environment_source->compilation_unit.empty()) {
                    key.add("semantic-dependency-source-content",
                        environment_source->source->content_digest);
                    key.add("semantic-dependency-source-compilation-unit",
                        environment_source->compilation_unit);
                    key.add("semantic-dependency-language", "systemverilog");
                    key.add("semantic-dependency-standard",
                        environment_source->standard);
                    key.add("semantic-dependency-compatibility-profile",
                        environment_source->compatibility_profile);
                    key.add("semantic-dependency-library",
                        environment_source->library);
                    key.add("semantic-dependency-uvm-release",
                        project::to_string(
                            checked.systemverilog_uvm_provenance.release));
                    continue;
                }
                diagnostics.error(
                    "FSIM-CACHE-0001",
                    "cannot associate elaborated specialization dependency '"
                        + dependency_source + "' for '"
                        + specialization.name + "' with a checked source");
                return std::nullopt;
            }
            const auto dependency_language
                = dependency_settings->source_set->language
                        == project::Language::vhdl
                ? semantic::Language::vhdl
                : dependency_settings->source_set->language
                        == project::Language::verilog
                ? semantic::Language::verilog
                : semantic::Language::system_verilog;
            const auto dependency_compiled_source
                = compiled_source_identity(
                    dependency_language,
                    fsim::support::path_to_utf8(
                        dependency_settings->checked_source->path));
            if (!dependency_compiled_source
                || dependency_compiled_source
                       ->compilation_unit.empty()) {
                diagnostics.error(
                    "FSIM-CACHE-0001",
                    "cannot associate elaborated specialization dependency '"
                        + dependency_source + "' for '"
                        + specialization.name
                        + "' with a compiled-HIR source identity");
                return std::nullopt;
            }
            key.add(
                "semantic-dependency-source-content",
                dependency_compiled_source->source->content_digest);
            key.add(
                "semantic-dependency-source-compilation-unit",
                dependency_compiled_source->compilation_unit);
            key.add(
                "semantic-dependency-language",
                project::to_string(
                    dependency_settings->source_set->language));
            key.add(
                "semantic-dependency-standard",
                dependency_compiled_source->standard);
            key.add(
                "semantic-dependency-compatibility-profile",
                dependency_language == semantic::Language::vhdl
                        && dependency_compiled_source->library == "ieee"
                    ? vhdl_compatibility_profile()
                    : dependency_compiled_source->compatibility_profile);
            if (dependency_settings->source_set->language
                    == project::Language::vhdl
                && !dependency_settings->source_set
                        ->vhdl_compatibility.empty()) {
                key.add(
                    "semantic-dependency-vhdl-compatibility",
                    dependency_settings->source_set->vhdl_compatibility);
            }
            key.add(
                "semantic-dependency-library",
                dependency_compiled_source->library);
            key.add(
                "semantic-dependency-compilation-unit",
                dependency_settings->source_set->compilation_unit);
            key.add(
                "semantic-dependency-uvm-release",
                project::to_string(
                    dependency_settings->source_set->uvm_release));
            for (const auto& define :
                dependency_settings->source_set->defines) {
                key.add("semantic-dependency-define", define);
            }
            for (const auto& include :
                dependency_settings->source_set
                    ->include_directories) {
                key.add(
                    "semantic-dependency-include",
                    fsim::support::path_to_utf8(include.lexically_normal()));
            }
        }
        key.add(
            "language",
            project::to_string(settings->source_set->language));
        key.add("standard", settings->source_set->standard);
        key.add(
            "compatibility-profile",
            project::compatibility_profile(
                settings->source_set->compatibility_switches));
        if (settings->source_set->language == project::Language::vhdl
            && !settings->source_set->vhdl_compatibility.empty()) {
            key.add(
                "vhdl-source-compatibility",
                settings->source_set->vhdl_compatibility);
        }
        key.add("library", settings->source_set->library);
        key.add(
            "compilation-unit",
            settings->source_set->compilation_unit);
        for (const auto& define : settings->source_set->defines) {
            key.add("define", define);
        }
        if (!settings->source_set->default_timescale.empty()) {
            key.add(
                "default-timescale",
                settings->source_set->default_timescale);
        }
        for (const auto& include :
            settings->source_set->include_directories) {
            key.add(
                "include",
                fsim::support::path_to_utf8(include.lexically_normal()));
        }
        for (const auto& parameter : specialization.parameters) {
            key.add("parameter-name", parameter.name);
            key.add("parameter-value", parameter.identity);
        }
        // Native HDL objects address the common runtime by dense signal/process
        // IDs. A SystemC image or hierarchy edit can therefore change the
        // meaning of otherwise identical HDL SimIR. Keep transient plug-in
        // pointers and native handles out of the key (they are rebound into each
        // fresh interpreter), but compose every stable runtime mapping into the
        // specialization provenance used by LLVM's persistent object cache.
        for (const auto& [label, value] : systemc_fields) {
            key.add(label, value);
        }
        result.push_back(key.finish());
    }
    return result;
}

bool wildcard_match(std::string_view pattern, std::string_view text)
{
    return support::glob_match(pattern, text);
}

bool trace_selected(
    const std::vector<std::string>& filters,
    const std::string_view name)
{
    return filters.empty()
        || std::any_of(filters.begin(), filters.end(), [&](const auto& filter) {
               return wildcard_match(filter, name);
           });
}

std::optional<VcdScale> vcd_scale(
    const std::string_view resolution,
    diagnostic::Engine& diagnostics)
{
    if (resolution == "auto") {
        return VcdScale { "1ns", 1 };
    }
    std::string compact;
    for (const char character : resolution) {
        if (std::isspace(static_cast<unsigned char>(character)) == 0) {
            compact.push_back(character);
        }
    }
    const auto unit_begin = std::find_if(
        compact.begin(), compact.end(), [](const char character) {
            return character < '0' || character > '9';
        });
    std::uint64_t magnitude = 0;
    const auto* magnitude_end = compact.data() + std::distance(compact.begin(), unit_begin);
    const auto [end, conversion_error] = std::from_chars(compact.data(), magnitude_end, magnitude);
    const std::string_view unit { unit_begin, compact.end() };
    const bool valid_unit = unit == "fs" || unit == "ps" || unit == "ns"
        || unit == "us" || unit == "ms" || unit == "s";
    if (conversion_error != std::errc { } || end != magnitude_end
        || magnitude == 0 || !valid_unit) {
        diagnostics.error(
            "FSIM-TIME-0001",
            "cannot derive a VCD timescale from '" + std::string(resolution) + "'");
        return std::nullopt;
    }
    const std::uint64_t vcd_magnitude = magnitude % 100 == 0 ? 100 : magnitude % 10 == 0 ? 10
                                                                                         : 1;
    return VcdScale {
        std::to_string(vcd_magnitude) + std::string(unit),
        magnitude / vcd_magnitude
    };
}

struct FstTraceType {
    runtime::TraceTypeKind kind { runtime::TraceTypeKind::Packed };
    runtime::SystemVerilogScalarKind scalar_kind {
        runtime::SystemVerilogScalarKind::None
    };
    std::string canonical_metadata;
};

[[nodiscard]] FstTraceType fst_trace_type(
    const elaboration::SignalInfo& signal,
    const semantic::Language language)
{
    using runtime::SystemVerilogScalarKind;
    if (signal.systemverilog_scalar != SystemVerilogScalarKind::None) {
        FstTraceType result;
        result.kind = runtime::TraceTypeKind::SystemVerilogScalar;
        result.scalar_kind = signal.systemverilog_scalar;
        if (frontend::is_real_scalar_kind(signal.systemverilog_scalar)) {
            result.canonical_metadata = runtime::canonical_fst_systemverilog_real_type(
                signal.systemverilog_scalar);
        }
        return result;
    }

    runtime::FstExtendedTypeMetadata metadata;
    metadata.width = signal.width;
    metadata.nominal_name = signal.nominal_type.empty()
        ? signal.type_name
        : signal.nominal_type;
    if (language == semantic::Language::vhdl
        && signal.source_domain == frontend::ValueDomain::Logic9) {
        metadata.kind = runtime::FstExtendedTypeKind::VhdlLogic9;
        metadata.language = runtime::FstTypeLanguage::Vhdl;
        metadata.enumeration_literals = signal.enumeration_literals;
        if (metadata.enumeration_literals.empty()) {
            metadata.enumeration_literals = {
                "'U'", "'X'", "'0'", "'1'", "'Z'",
                "'W'", "'L'", "'H'", "'-'"
            };
        }
        return {
            runtime::TraceTypeKind::VhdlLogic9,
            SystemVerilogScalarKind::None,
            runtime::canonical_fst_type_metadata(metadata)
        };
    }
    if (!signal.enumeration_literals.empty()
        && signal.source_domain != frontend::ValueDomain::Logic9) {
        metadata.kind = runtime::FstExtendedTypeKind::Enumeration;
        metadata.language = language == semantic::Language::vhdl
            ? runtime::FstTypeLanguage::Vhdl
            : runtime::FstTypeLanguage::SystemVerilog;
        metadata.four_state = language != semantic::Language::vhdl
            && signal.source_domain == frontend::ValueDomain::Logic4;
        metadata.enumeration_literals = signal.enumeration_literals;
        return {
            runtime::TraceTypeKind::Enumeration,
            SystemVerilogScalarKind::None,
            runtime::canonical_fst_type_metadata(metadata)
        };
    }
    if (language == semantic::Language::vhdl && signal.vhdl_physical) {
        metadata.kind = runtime::FstExtendedTypeKind::VhdlPhysical;
        metadata.language = runtime::FstTypeLanguage::Vhdl;
        for (const auto& unit : signal.vhdl_physical->units) {
            if (!unit.scale_factor) {
                throw std::invalid_argument(
                    "FST VHDL physical type has an unresolved unit scale");
            }
            metadata.physical_units.push_back({ unit.name, *unit.scale_factor });
        }
        return {
            runtime::TraceTypeKind::VhdlPhysical,
            SystemVerilogScalarKind::None,
            runtime::canonical_fst_type_metadata(metadata)
        };
    }
    // An object whose type mark denotes STD.STANDARD TIME or its subtype
    // DELAY_LENGTH (IEEE 1076-2019 16.3), by the identity analysis stored on
    // the mark (SignalInfo::vhdl_standard_mark), never by its spelling.
    if (language == semantic::Language::vhdl
        && semantic::vhdl::standard_base_type(signal.vhdl_standard_mark)
            == support::StandardDeclaration::time) {
        metadata.kind = runtime::FstExtendedTypeKind::VhdlTime;
        metadata.language = runtime::FstTypeLanguage::Vhdl;
        return {
            runtime::TraceTypeKind::VhdlTime,
            SystemVerilogScalarKind::None,
            runtime::canonical_fst_type_metadata(metadata)
        };
    }
    return { };
}

// A port's own kind (IEEE 1800-2023 23.2.2.3), from its declaration: the
// signal it shares may be a variable of the instance above.
struct VcdPortKind {
    bool net { };
    support::SystemVerilogNetKind net_kind { support::SystemVerilogNetKind::none };
};

// Whether a trace of `format` records the value `signal` has where the trace
// starts. An event has none: a VCD lists it only where it is triggered (IEEE
// 1800-2023 21.7.2.2).
[[nodiscard]] bool records_start_value(const project::TraceFormat format,
    const elaboration::SignalInfo& signal) noexcept
{
    return format != project::TraceFormat::vcd
        || signal.systemverilog_builtin != support::SystemVerilogBuiltinType::event;
}

// The VCD var_type of a SystemVerilog object (IEEE 1800-2023 21.7.2.1). A
// port is a net or a variable as its declaration says; any other object as
// VPI tells them (37.16, 37.17): a net has a net type, a user-defined
// nettype or a resolution. A real-family object is `real` (`realtime` for a
// realtime variable). A net of a built-in net type takes its keyword (a
// `uwire`, which 21.7.2.1 does not list, is a `wire`), any other net is a
// `wire`. A variable of a time, integer or event type takes that keyword, and any
// other variable `reg`.
[[nodiscard]] runtime::TraceVarKind systemverilog_vcd_var_kind(
    const elaboration::SignalInfo& signal,
    const std::optional<VcdPortKind> port) noexcept
{
    using Var = runtime::TraceVarKind;
    using Net = support::SystemVerilogNetKind;
    using Scalar = runtime::SystemVerilogScalarKind;
    using Builtin = support::SystemVerilogBuiltinType;
    const bool net = port ? port->net
                          : signal.systemverilog_net_kind != Net::none
            || !signal.systemverilog_net_type.empty()
            || signal.resolution != runtime::simir::ResolutionKind::none;
    const auto net_kind = port ? port->net_kind : signal.systemverilog_net_kind;
    if (signal.systemverilog_scalar == Scalar::Realtime) {
        return net ? Var::Real : Var::Realtime;
    }
    if (frontend::is_real_scalar_kind(signal.systemverilog_scalar)) {
        return Var::Real;
    }
    if (!net) {
        if (signal.systemverilog_builtin == Builtin::event
            && signal.width == 1U) {
            return Var::Event;
        }
        if (signal.systemverilog_scalar == Scalar::Time) {
            return Var::Time;
        }
        switch (signal.systemverilog_builtin) {
        case Builtin::integer:
        case Builtin::int_type:
        case Builtin::shortint:
        case Builtin::longint:
        case Builtin::byte:
            return Var::Integer;
        default:
            return Var::Reg;
        }
    }
    switch (net_kind) {
    case Net::tri:
        return Var::Tri;
    case Net::wand:
        return Var::Wand;
    case Net::triand:
        return Var::Triand;
    case Net::wor:
        return Var::Wor;
    case Net::trior:
        return Var::Trior;
    case Net::tri0:
        return Var::Tri0;
    case Net::tri1:
        return Var::Tri1;
    case Net::trireg:
        return Var::Trireg;
    case Net::supply0:
        return Var::Supply0;
    case Net::supply1:
        return Var::Supply1;
    case Net::wire:
    case Net::uwire:
    case Net::none:
        break;
    }
    return Var::Wire;
}

// Whether `language` declares its objects with the Verilog VCD var_types
// (IEEE 1364-2005 18.2.3.1, IEEE 1800-2023 21.7.2.1).
[[nodiscard]] bool verilog_vcd_language(const semantic::Language language) noexcept
{
    return language == semantic::Language::verilog
        || language == semantic::Language::system_verilog;
}

// The kind of each port object, by the object (IEEE 1800-2023 23.2.2.3): an
// input or inout port is a net; an output or ref port is a net when its
// declaration has a net type, which a port written without a data type
// takes from the default net type (22.8), and a variable otherwise.
[[nodiscard]] std::unordered_map<std::uint64_t, VcdPortKind> port_objects(
    const semantic::design::DesignIr& design, const semantic::sv::Hir& hir)
{
    using Direction = semantic::design::Direction;
    std::unordered_map<std::uint64_t, VcdPortKind> result;
    for (const auto& port : design.ports()) {
        const auto* const declaration = port.declaration
            ? hir.find_declaration(*port.declaration)
            : nullptr;
        const auto* const type = declaration != nullptr && declaration->type
            ? &*declaration->type
            : nullptr;
        VcdPortKind kind;
        kind.net_kind = type != nullptr ? type->net_kind
                                        : support::SystemVerilogNetKind::none;
        kind.net = port.direction == Direction::input
            || port.direction == Direction::inout
            || (type != nullptr
                && (type->net_kind != support::SystemVerilogNetKind::none
                    || !type->systemverilog_net_type.empty()));
        result.emplace(port.object.value(), kind);
    }
    return result;
}

[[nodiscard]] std::optional<VcdPortKind> port_kind_of(
    const std::unordered_map<std::uint64_t, VcdPortKind>& ports,
    const semantic::design::Object& object)
{
    const auto found = ports.find(object.id.value());
    return found == ports.end() ? std::nullopt
                                : std::optional { found->second };
}

// The trace name of a design object by its scopes (gate BE H5): the names
// of the scopes from the root down to the object's, and its own name; none
// for an object outside the scope table.
struct DesignTraceName {
    std::vector<std::string_view> scopes;
    std::string_view path;
    std::string_view reference;

    [[nodiscard]] runtime::TraceHierarchicalName name() const noexcept
    {
        return { path, scopes, reference };
    }
};

[[nodiscard]] std::optional<DesignTraceName> design_trace_name(
    const semantic::design::DesignIr& design,
    const semantic::design::Object& object)
{
    if (!object.scope) {
        return std::nullopt;
    }
    DesignTraceName result;
    for (auto scope = object.scope; scope;
         scope = design.scopes()[scope->value()].parent) {
        result.scopes.push_back(design.scopes()[scope->value()].name);
    }
    std::ranges::reverse(result.scopes);
    result.path = design.path(object.path);
    result.reference = object.name;
    return result;
}

[[nodiscard]] runtime::TraceSignalId add_fst_trace_variable(
    runtime::TraceDeclarationBuilder& builder,
    const runtime::TraceHierarchicalName& name,
    const elaboration::SignalInfo& signal,
    const semantic::Language language,
    const runtime::TraceSourceMetadata& source)
{
    const auto type = fst_trace_type(signal, language);
    return builder.add_typed_variable(
        name, type.kind, signal.width, type.scalar_kind,
        type.canonical_metadata, source);
}

[[nodiscard]] runtime::TraceSignalId add_fst_trace_variable(
    runtime::TraceDeclarationBuilder& builder,
    const std::string_view name,
    const elaboration::SignalInfo& signal,
    const semantic::Language language,
    const runtime::TraceSourceMetadata& source)
{
    const auto type = fst_trace_type(signal, language);
    return builder.add_typed_variable(
        name, type.kind, signal.width, type.scalar_kind,
        type.canonical_metadata, source);
}

std::unique_ptr<TraceState> attach_trace(
    Simulation& simulation,
    const project::Config& config,
    diagnostic::Engine& diagnostics,
    const bool dynamic_selection,
    std::shared_ptr<const TraceControlApplication> configured_application)
{
    if (!config.run.trace_file || !config.run.trace_enabled) {
        return nullptr;
    }
    const auto format = resolve_trace_format(config.run, diagnostics);
    if (!format) {
        return nullptr;
    }
    const auto surface = TraceControlSurface::ProjectCli;
    TraceControlResult configured;
    if (configured_application) {
        configured.application = std::move(configured_application);
    } else {
        configured = apply_trace_control(trace_control_request(
            config.run, surface, TraceControlPhase::Simulate));
    }
    if (!configured.ok()) {
        for (const auto& entry : configured.diagnostics) {
            diagnostics.error(entry.code, entry.message);
        }
        return nullptr;
    }
    const auto& filters = configured.application->request().selection;
    const auto scale = vcd_scale(
        simulation.time_resolution(), diagnostics);
    if (!scale) {
        return nullptr;
    }
    const auto fst_exponent = *format == project::TraceFormat::fst
        ? fst_timescale_exponent(scale->timescale, diagnostics)
        : std::optional<std::int8_t> { };
    if (*format == project::TraceFormat::fst && !fst_exponent) {
        return nullptr;
    }
    auto trace = std::make_unique<TraceState>();
    trace->format = *format;
    trace->control = std::move(configured.application);
    if (!prepare_trace_output(
            *trace, trace->control->request().output, diagnostics)) {
        return nullptr;
    }
    try {
        trace->tick_multiplier = scale->tick_multiplier;
        runtime::TraceDeclarationBuilder declaration_builder {
            simulation.design_ir().hierarchy_paths() };
        {
            std::vector<semantic::HierarchyPathId> instance_paths;
            instance_paths.reserve(simulation.design_ir().instances().size());
            for (const auto& instance : simulation.design_ir().instances()) {
                instance_paths.push_back(instance.path);
            }
            declaration_builder.set_instance_paths(instance_paths);
        }
        trace->handles.resize(simulation.runtime_adapter().signals().size());
        trace->signal_trace_ids.resize(
            simulation.runtime_adapter().signals().size());
        std::vector<std::vector<runtime::TraceSignalId>> declaration_ids(
            simulation.runtime_adapter().signals().size());
        std::vector<std::string> declaration_owners(
            simulation.runtime_adapter().signals().size());
        std::vector<bool> initially_selected(
            simulation.runtime_adapter().signals().size());
        std::map<std::string, SignalId> trace_signal_by_path;
        std::map<std::uint64_t, const semantic::design::Object*>
            fst_string_by_runtime;
        struct StringTrace {
            runtime::simir::StringObjectId object { };
            runtime::TraceSignalId signal;
            bool selected { };
        };
        std::vector<StringTrace> string_traces;
        trace->scalar_kinds.resize(
            simulation.runtime_adapter().signals().size(),
            runtime::SystemVerilogScalarKind::None);
        for (const auto& signal : simulation.runtime_adapter().signals()) {
            trace->scalar_kinds[signal.id] = signal.systemverilog_scalar;
        }
        if (*format == project::TraceFormat::fst) {
            for (const auto& object : simulation.design_ir().objects()) {
                // A port alias names its connected object, which owns it.
                if (object.kind != semantic::design::ObjectKind::string
                    || object.parent_object) {
                    continue;
                }
                if (!fst_string_by_runtime.try_emplace(
                                              object.runtime_index, &object)
                        .second) {
                    throw std::invalid_argument(
                        "FST string trace has duplicate DesignIR ownership");
                }
            }
        }
        const auto ports_by_object = port_objects(
        simulation.design_ir(), simulation.systemverilog_hir());
        // A variable of an unnamed block has no hierarchical name, so no
        // trace scope declares it (a VCD scope has an identifier, IEEE
        // 1800-2023 21.7.2.3); nor is a root-relative lookup name one. An
        // object the elaborator generated is no declaration, so no scope is
        // made for it (21.7.2.2).
        for (const auto& object : simulation.design_ir().objects()) {
            if (!design_object_is_signal_bearing(object)
                || object.runtime_index
                    > std::numeric_limits<SignalId>::max()
                || object.no_hierarchical_name
                || object.root_relative_alias
                || object.origin != support::GeneratedObjectOrigin::none) {
                continue;
            }
            const auto signal_id = static_cast<SignalId>(object.runtime_index);
            const auto& signal = simulation.runtime_adapter().signals().at(signal_id);
            const auto* specialization
                = *format == project::TraceFormat::fst
                ? &simulation.design_ir().specializations().at(
                      object.specialization.value())
                : nullptr;
            const auto fst_object = specialization
                ? std::optional { canonical_fst_trace_object(
                      simulation.design_ir(), object) }
                : std::nullopt;
            const auto design_path = simulation.design_ir().path(object.path);
            const auto trace_path = fst_object
                ? std::string_view { fst_object->path }
                : design_path;
            // The name's components from the scope table; the canonical FST
            // name of an object outside its owning instance's path is
            // split as text.
            const auto structured = design_trace_name(
                simulation.design_ir(), object);

            const auto [existing, inserted]
                = trace_signal_by_path.try_emplace(
                    std::string { trace_path }, signal_id);
            if (!inserted) {
                if (existing->second != signal_id) {
                    throw std::invalid_argument(
                        "trace hierarchy maps distinct signals to '"
                        + std::string { trace_path } + "'");
                }
                continue;
            }
            const auto selected = trace_selected(
                filters, trace_path);
            initially_selected[signal.id]
                = initially_selected[signal.id]
                || (selected && signal.width != 0);
            if (signal.width != 0 && (dynamic_selection || selected)) {
                auto& primary = trace->signal_trace_ids[signal.id];
                runtime::TraceSignalId declaration;
                if (*format == project::TraceFormat::fst) {
                    const bool by_scope = structured
                        && fst_object->path == design_path;
                    if (by_scope) {
                        declaration = primary.value == 0
                            ? add_fst_trace_variable(declaration_builder,
                                  structured->name(), signal,
                                  specialization->language, fst_object->source)
                            : declaration_builder.add_alias(
                                  structured->name(), primary,
                                  fst_object->source);
                    } else {
                        declaration = primary.value == 0
                            ? add_fst_trace_variable(declaration_builder,
                                  fst_object->path, signal,
                                  specialization->language,
                                  fst_object->source)
                            : declaration_builder.add_alias(
                                  fst_object->path, primary,
                                  fst_object->source);
                    }
                } else if (structured) {
                    declaration = primary.value == 0
                        ? declaration_builder.add_variable(structured->name(),
                              signal.width, signal.systemverilog_scalar)
                        : declaration_builder.add_alias(
                              structured->name(), primary);
                } else {
                    declaration = primary.value == 0
                        ? declaration_builder.add_variable(design_path,
                              signal.width, signal.systemverilog_scalar)
                        : declaration_builder.add_alias(design_path, primary);
                }
                if (verilog_vcd_language(simulation.design_ir()
                            .specializations()
                            .at(object.specialization.value())
                            .language)) {
                    declaration_builder.set_var_kind(declaration,
                        systemverilog_vcd_var_kind(signal,
                            port_kind_of(ports_by_object, object)));
                }
                if (primary.value == 0) {
                    primary = declaration;
                    declaration_owners[signal.id] = trace_path;
                }
                declaration_ids[signal.id].push_back(declaration);
            }
        }
        if (*format == project::TraceFormat::fst) {
            for (const auto& object : simulation.runtime_adapter().string_objects()) {
                const auto design_object
                    = fst_string_by_runtime.find(object.id);
                if (design_object == fst_string_by_runtime.end()) {
                    throw std::invalid_argument(
                        "FST string trace lacks DesignIR ownership");
                }
                if (design_object->second->no_hierarchical_name
                    || design_object->second->root_relative_alias
                    || design_object->second->origin
                        != support::GeneratedObjectOrigin::none) {
                    continue;
                }
                const auto fst_object = canonical_fst_trace_object(
                    simulation.design_ir(), *design_object->second);
                const auto selected = trace_selected(
                    filters, fst_object.path);
                if (!dynamic_selection && !selected) {
                    continue;
                }
                string_traces.push_back({ object.id,
                    declaration_builder.add_typed_variable(
                        fst_object.path,
                        runtime::TraceTypeKind::SystemVerilogString,
                        0,
                        runtime::SystemVerilogScalarKind::None,
                        runtime::canonical_fst_string_type(),
                        fst_object.source),
                    selected });
            }
        }
        trace->declarations = std::make_unique<runtime::TraceDeclarationModel>(
            std::move(declaration_builder).freeze());
        std::vector<TraceSelectionDeclaration> selection_declarations;
        selection_declarations.reserve(trace->signal_trace_ids.size());
        for (std::size_t signal = 0;
            signal < trace->signal_trace_ids.size(); ++signal) {
            if (trace->signal_trace_ids[signal].value == 0U) {
                continue;
            }
            selection_declarations.push_back(TraceSelectionDeclaration {
                static_cast<SignalId>(signal),
                trace->signal_trace_ids[signal],
                declaration_owners[signal],
                initially_selected[signal] });
        }
        trace->selection = std::make_unique<TraceSelectionControl>(
            *trace->declarations, selection_declarations);
        // The declared signals' changes reach the trace (a dynamic selection
        // declares every signal).
        {
            std::vector<SignalId> traced;
            traced.reserve(selection_declarations.size());
            for (const auto& declaration : selection_declarations) {
                traced.push_back(declaration.runtime_signal);
            }
            simulation.watch_signal_changes(traced);
        }
        if (*format == project::TraceFormat::vcd) {
            trace->writer = std::make_unique<runtime::VcdWriter>(
                trace->stream, scale->timescale);
            const auto declared_handles
                = trace->writer->declare_model(*trace->declarations);
            trace->declaration_handles = declared_handles;
            for (std::size_t signal = 0; signal < declaration_ids.size(); ++signal) {
                for (const auto declaration : declaration_ids[signal]) {
                    trace->handles[signal].push_back(
                        declared_handles.at(declaration.value - 1U));
                }
            }
        } else {
            const auto compression =
                trace->control->status().effective_compression
                        == project::TraceCompression::deterministic
                    ? runtime::FstWriterCompression::Deterministic
                    : runtime::FstWriterCompression::None;
            // A run's trace takes every change: the writer spools them to
            // disk and splits value-change blocks at its container limit.
            runtime::FstWriterLimits limits;
            limits.maximum_events = std::numeric_limits<std::size_t>::max();
            limits.maximum_timestamps = std::numeric_limits<std::size_t>::max();
            trace->fst_writer = std::make_unique<runtime::FstWriter>(
                trace->stream, *fst_exponent, limits, compression);
            trace->fst_writer->declare(*trace->declarations);
            for (std::size_t signal = 0; signal < declaration_ids.size(); ++signal) {
                for (const auto declaration : declaration_ids[signal]) {
                    trace->handles[signal].push_back(runtime::VcdSignal {
                        static_cast<std::uint32_t>(declaration.value) });
                }
            }
        }
        trace->observations = std::make_unique<TraceObservationRecorder>(
            *trace->declarations, TraceObservationLimits { },
            TraceObservationRetention::Streaming);
        trace->callback_lifetime
            = std::make_shared<TraceCallbackLifetime>();
        trace->callback_lifetime->state = trace.get();
        const auto callback_lifetime = trace->callback_lifetime;
        trace->observation_writer_observer
            = trace->observations->add_observer(
                [callback_lifetime](const auto& record) {
                    auto* state = callback_lifetime->state;
                    if (!state
                        || state->terminal_status != TraceTerminalStatus::open
                        || (state->format == project::TraceFormat::vcd
                            ? !state->writer
                            : !state->fst_writer)) {
                        return;
                    }
                    write_trace_observation(*state, record);
                });
        if (simulation.now()
            > std::numeric_limits<SimulationTick>::max()
                / trace->tick_multiplier) {
            throw std::overflow_error { "trace timestamp scaling overflow" };
        }
        if (*format == project::TraceFormat::vcd) {
            trace->writer->begin(simulation.now() * trace->tick_multiplier);
        } else {
            trace->fst_writer->begin(
                simulation.now() * trace->tick_multiplier);
        }
        if (*format == project::TraceFormat::vcd) {
            const auto verilog_provenance
                = simulation.verilog_scope_provenance();
            const auto verilog_comments
                = simulation.verilog_provenance_comments();
            for (std::size_t index = 0; index < verilog_provenance.size(); ++index) {
                const auto& scope = verilog_provenance[index].path;
                const auto selected_scope = filters.empty()
                    || std::ranges::any_of(
                        simulation.design_ir().objects(), [&](const auto& object) {
                            const auto object_path
                                = simulation.design_ir().path(object.path);
                            return trace_selected(
                                       filters, object_path)
                                && (object_path == scope
                                    || (object_path.size() > scope.size()
                                        && object_path.starts_with(scope)
                                        && object_path[scope.size()] == '.'));
                        });
                if (selected_scope) {
                    trace->writer->comment(verilog_comments[index]);
                }
            }
            for (const auto& comment : simulation.vhdl_provenance_comments()) {
                trace->writer->comment(comment);
            }
        }
        for (const auto& signal : simulation.runtime_adapter().signals()) {
            if (trace->selection->selected(signal.id)) {
                if (!trace->handles[signal.id].empty()
                    && records_start_value(*format, signal)) {
                    const std::array observed { TraceObservationValue {
                        trace->signal_trace_ids[signal.id],
                        simulation.read_signal_snapshot(signal.id), signal.id } };
                    static_cast<void>(trace->observations->accept(
                        TraceObservationKind::Signal, simulation.now(),
                        simulation.delta(), runtime::TraceRegion::Snapshot,
                        "signal:" + std::to_string(signal.id), observed));
                }
            }
        }
        if (*format == project::TraceFormat::fst) {
            for (const auto& string_trace : string_traces) {
                if (string_trace.selected) {
                    trace->fst_writer->set_initial_value(
                        string_trace.signal,
                        runtime::encode_fst_string(
                            simulation.read_string_object(
                                string_trace.object)));
                }
            }
        }
        trace->collecting_fst_initial_values = false;
        trace->simulation = &simulation;
        const auto observer_lifetime = trace->callback_lifetime;
        // Initialization gives resolved, converted and GUARD signals their
        // initial values without events (IEEE 1076-2019 14.7.5.2): they are
        // time zero's values, recorded over the attach-time snapshot (the
        // writer drops the unchanged ones).
        trace->initialization_observer = simulation.add_initialization_hook(
            [observer_lifetime] {
                auto* state = observer_lifetime->state;
                if (!state || state->simulation == nullptr
                    || state->terminal_status != TraceTerminalStatus::open
                    || (state->format == project::TraceFormat::vcd
                        ? !state->writer
                        : !state->fst_writer)) {
                    return;
                }
                auto& traced = *state->simulation;
                for (const auto& signal : traced.runtime_adapter().signals()) {
                    if (signal.id < state->handles.size()
                        && !state->handles[signal.id].empty()
                        && state->selection->selected(signal.id)
                        && records_start_value(state->format, signal)) {
                        const std::array observed { TraceObservationValue {
                            state->signal_trace_ids[signal.id],
                            traced.read_signal_snapshot(signal.id), signal.id } };
                        // Initialization follows what was recorded at time
                        // zero before it (a debugger trace add, a deposit
                        // before the run): its values come after those
                        // records, in the last region of the delta.
                        const auto region = state->observations->would_reorder(
                                traced.now(), traced.delta(),
                                runtime::TraceRegion::Snapshot)
                            ? runtime::TraceRegion::Callback
                            : state->selection->observation_region(
                                  traced.now(), traced.delta(),
                                  runtime::TraceRegion::Snapshot);
                        static_cast<void>(state->observations->accept(
                            TraceObservationKind::Signal, traced.now(),
                            traced.delta(), region,
                            "signal:" + std::to_string(signal.id), observed));
                    }
                }
            });
        trace->signal_change_observer = simulation.add_signal_change_hook(
            [observer_lifetime](
                const SignalId signal,
                const PackedLogic4& value,
                const SimulationTick time,
                const std::uint64_t delta) {
                auto* state = observer_lifetime->state;
                if (!state
                    || state->terminal_status != TraceTerminalStatus::open
                    || (state->format == project::TraceFormat::vcd
                        ? !state->writer
                        : !state->fst_writer)) {
                    return;
                }
                if (signal < state->handles.size()
                    && !state->handles[signal].empty()
                    && state->selection->selected(signal)) {
                    const std::array observed { TraceObservationValue {
                        state->signal_trace_ids[signal], value, signal } };
                    static_cast<void>(state->observations->accept(
                        TraceObservationKind::Signal, time, delta,
                        state->selection->observation_region(
                            time, delta, runtime::TraceRegion::Active),
                        "signal:" + std::to_string(signal), observed));
                }
            });
    } catch (const std::exception& error) {
        fail_trace(*trace, error.what(), &diagnostics);
        return nullptr;
    } catch (...) {
        fail_trace(*trace, "unknown trace attachment failure", &diagnostics);
        return nullptr;
    }
    return trace;
}

void write_trace_signal_value(
    TraceState& state,
    const runtime::simir::SignalId signal,
    const runtime::PackedLogic4& value)
{
    if (signal >= state.handles.size()
        || signal >= state.scalar_kinds.size()) {
        throw std::out_of_range { "trace signal is outside declared storage" };
    }
    const auto kind = state.scalar_kinds[signal];
    if (kind == runtime::SystemVerilogScalarKind::None) {
        for (const auto handle : state.handles[signal]) {
            state.writer->change(handle, value);
        }
        return;
    }
    const auto decoded = runtime::decode_systemverilog_scalar_payload(
        value, kind);
    if (!decoded) {
        const auto expected_width
            = kind == runtime::SystemVerilogScalarKind::ShortReal ? 32U : 64U;
        if (value.width() != expected_width || value.is_logic9()) {
            throw std::invalid_argument {
                "trace signal " + std::to_string(signal)
                + " observed an invalid scalar payload kind "
                + std::to_string(static_cast<unsigned>(kind)) + " width "
                + std::to_string(value.width())
            };
        }
        if (kind == runtime::SystemVerilogScalarKind::Time
            || kind == runtime::SystemVerilogScalarKind::Chandle) {
            for (const auto handle : state.handles[signal]) {
                state.writer->change(handle, value);
            }
        }
        // VCD real variables have no four-state encoding. Omitting an initial or
        // transient unknown payload preserves the implicit unknown interval until
        // a later known scalar change can be written.
        return;
    }
    for (const auto handle : state.handles[signal]) {
        state.writer->change(handle, decoded.value);
    }
}

namespace {

    [[nodiscard]] runtime::FstEncodedValue encode_trace_observation_value(
        const TraceState& state,
        const runtime::TraceSignalId signal,
        const runtime::PackedLogic4& value)
    {
        const auto& variable = state.declarations->variable(signal);
        const auto& type = state.declarations->type(variable.type);
        switch (type.kind) {
        case runtime::TraceTypeKind::Packed:
            return runtime::encode_fst_logic_value(value);
        case runtime::TraceTypeKind::SystemVerilogScalar:
            if (type.scalar_kind
                    == runtime::SystemVerilogScalarKind::ShortReal
                || type.scalar_kind == runtime::SystemVerilogScalarKind::Real
                || type.scalar_kind
                    == runtime::SystemVerilogScalarKind::Realtime) {
                const auto decoded
                    = runtime::decode_systemverilog_scalar_payload(
                        value, type.scalar_kind);
                if (!decoded) {
                    throw std::invalid_argument(
                        "FST real value is not losslessly representable");
                }
                return runtime::encode_fst_systemverilog_real(decoded.value);
            }
            return runtime::encode_fst_systemverilog_scalar(
                value, type.scalar_kind);
        case runtime::TraceTypeKind::Enumeration:
            return runtime::encode_fst_extended_value(
                value, runtime::FstValueProfile::Enumeration,
                type.canonical_metadata);
        case runtime::TraceTypeKind::VhdlPhysical:
            return runtime::encode_fst_extended_value(
                value, runtime::FstValueProfile::VhdlPhysical,
                type.canonical_metadata);
        case runtime::TraceTypeKind::VhdlTime:
            return runtime::encode_fst_extended_value(
                value, runtime::FstValueProfile::VhdlTime,
                type.canonical_metadata);
        case runtime::TraceTypeKind::VhdlLogic9:
            return runtime::encode_fst_extended_value(
                value, runtime::FstValueProfile::VhdlLogic9,
                type.canonical_metadata);
        case runtime::TraceTypeKind::TypedLeaf:
            return runtime::encode_fst_leaf_value(
                value, type.canonical_metadata);
        case runtime::TraceTypeKind::SystemVerilogString:
            break;
        }
        throw std::invalid_argument(
            "FST string declaration used the packed observation path");
    }

    void write_trace_observation(
        TraceState& state,
        const TraceObservationRecord& record)
    {
        for (const auto& observed : record.values) {
            const runtime::TraceEvent event { observed.signal, record.time,
                record.delta, record.region, record.sequence };
            if (state.format == project::TraceFormat::fst) {
                auto scaled_event = event;
                if (scaled_event.time
                    > std::numeric_limits<SimulationTick>::max()
                        / state.tick_multiplier) {
                    throw std::overflow_error(
                        "trace timestamp scaling overflow");
                }
                scaled_event.time *= state.tick_multiplier;
                const auto encoded = encode_trace_observation_value(
                    state, observed.signal, observed.value);
                if (state.collecting_fst_initial_values
                    && record.region == runtime::TraceRegion::Snapshot) {
                    state.fst_writer->set_initial_value(
                        observed.signal, encoded);
                } else {
                    state.fst_writer->change(scaled_event, encoded);
                }
                continue;
            }
            if (record.kind == TraceObservationKind::Signal) {
                state.writer->set_event(event, state.tick_multiplier);
            } else {
                if (record.time
                    > std::numeric_limits<SimulationTick>::max()
                        / state.tick_multiplier) {
                    throw std::overflow_error(
                        "trace timestamp scaling overflow");
                }
                state.writer->set_time(std::max(state.writer->time(),
                    record.time * state.tick_multiplier));
            }
            if (observed.runtime_signal) {
                write_trace_signal_value(
                    state, observed.runtime_signal.value(), observed.value);
            } else {
                state.writer->change(
                    state.declaration_handles.at(observed.signal.value - 1U),
                    observed.value);
            }
        }
    }

    void write_hdl_vcd_value(
        HdlVcdState& state,
        const runtime::simir::SignalId signal,
        const runtime::PackedLogic4& value)
    {
        const auto kind = state.scalar_kinds.at(signal);
        for (const auto handle : state.handles.at(signal)) {
            // A time variable is a four-state 64-bit unsigned integer (IEEE
            // 1800-2023 6.11.1), x until its first assignment: the dump
            // records its bits, as the run trace does.
            if (kind == runtime::SystemVerilogScalarKind::None
                || kind == runtime::SystemVerilogScalarKind::Time) {
                state.writer->change(handle, value);
                continue;
            }
            const auto decoded = runtime::decode_systemverilog_scalar_payload(
                value, kind);
            if (!decoded) {
                throw std::runtime_error { "invalid HDL VCD scalar payload" };
            }
            state.writer->change(handle, decoded.value);
        }
    }

    void hdl_vcd_checkpoint(
        HdlVcdState& state,
        const std::string_view command,
        const bool unknown,
        const SimulationTick time)
    {
        if (!state.begun) {
            return;
        }
        if (time > std::numeric_limits<SimulationTick>::max()
                / state.tick_multiplier) {
            throw std::overflow_error { "trace timestamp scaling overflow" };
        }
        state.writer->set_time(time * state.tick_multiplier);
        // Values the open increment holds go before the checkpoint.
        state.writer->end_increment();
        if (state.writer->limit_reached()) {
            return;
        }
        state.writer->begin_checkpoint(command);
        for (const auto& signal : state.simulation->runtime_adapter().signals()) {
            if (!state.selected.at(signal.id)
                || !records_start_value(project::TraceFormat::vcd, signal)) {
                continue;
            }
            if (unknown) {
                for (const auto handle : state.handles.at(signal.id)) {
                    state.writer->change_unknown(handle);
                }
            } else {
                write_hdl_vcd_value(
                    state, signal.id, state.simulation->read_signal_snapshot(signal.id));
            }
        }
        state.writer->end_checkpoint();
    }

    [[nodiscard]] std::filesystem::path hdl_vcd_path(
        const HdlVcdState& state,
        const std::string_view filename,
        const std::string_view default_filename = "dump.vcd")
    {
        auto path = filename.empty()
            ? std::filesystem::path { default_filename }
            : fsim::support::path_from_utf8(filename);
        if (!path.is_absolute()) {
            path = state.file_root / path;
        }
        path = path.lexically_normal();
        const auto root = state.file_root.lexically_normal();
        const auto relative = path.lexically_relative(root);
        if (relative.empty() || relative.is_absolute()
            || std::ranges::any_of(relative, [](const auto& component) {
                   return component == "..";
               })) {
            throw std::runtime_error { "HDL VCD path escapes the project file root" };
        }
        return path;
    }

    void append_extended_vcd(
        HdlVcdState::ExtendedFile& file,
        const std::string_view text)
    {
        file.stream.write(text.data(), static_cast<std::streamsize>(text.size()));
        if (!file.stream) {
            throw std::runtime_error { "failed to write extended VCD output" };
        }
        file.bytes_written += text.size();
    }

    void check_extended_vcd_limit(HdlVcdState::ExtendedFile& file)
    {
        if (!file.begun || !file.byte_limit || file.limit_reached
            || file.bytes_written < *file.byte_limit) {
            return;
        }
        file.limit_reached = true;
        file.enabled = false;
        append_extended_vcd(
            file, "$comment dumpports limit reached $end\n");
        file.stream.flush();
    }

    void set_extended_vcd_time(
        HdlVcdState::ExtendedFile& file,
        const SimulationTick time)
    {
        if (time > std::numeric_limits<SimulationTick>::max()
                / file.tick_multiplier) {
            throw std::overflow_error { "extended VCD timestamp scaling overflow" };
        }
        const auto scaled = time * file.tick_multiplier;
        if (file.last_time == scaled) {
            return;
        }
        append_extended_vcd(file, "#" + std::to_string(scaled) + "\n");
        file.last_time = scaled;
    }

    [[nodiscard]] char extended_vcd_state(
        const semantic::design::Direction direction,
        const runtime::Logic4 value)
    {
        using semantic::design::Direction;
        if (direction == Direction::input) {
            return value == runtime::Logic4::zero ? 'D'
                : value == runtime::Logic4::one   ? 'U'
                : value == runtime::Logic4::z     ? 'Z'
                                                  : 'N';
        }
        if (direction == Direction::output
            || direction == Direction::buffer) {
            return value == runtime::Logic4::zero ? 'L'
                : value == runtime::Logic4::one   ? 'H'
                : value == runtime::Logic4::z     ? 'T'
                                                  : 'X';
        }
        return value == runtime::Logic4::zero ? '0'
            : value == runtime::Logic4::one   ? '1'
            : value == runtime::Logic4::z     ? 'F'
                                              : '?';
    }

    void write_extended_vcd_port(
        HdlVcdState& state,
        HdlVcdState::ExtendedFile& file,
        const std::size_t file_port,
        const runtime::PackedLogic4& value,
        const bool synthetic_unknown = false)
    {
        const auto& port = state.extended_ports.at(file.ports.at(file_port));
        std::string states;
        states.reserve(value.width());
        for (std::size_t bit = value.width(); bit-- > 0U;) {
            states.push_back(extended_vcd_state(
                port.direction, value.get(bit)));
        }
        auto strength
            = state.simulation->read_signal_strength(port.signal);
        if (synthetic_unknown) {
            const auto unknown_strength
                = std::max(strength.zero, strength.one);
            strength = { unknown_strength, unknown_strength };
        }
        std::string line;
        line.reserve(states.size() + 32U);
        line.push_back('p');
        line.append(states);
        line.push_back(' ');
        line.push_back(static_cast<char>('0'
            + static_cast<unsigned>(strength.zero)));
        line.push_back(' ');
        line.push_back(static_cast<char>('0'
            + static_cast<unsigned>(strength.one)));
        line.append(" <");
        line.append(std::to_string(file_port));
        line.push_back('\n');
        append_extended_vcd(file, line);
    }

    void extended_vcd_checkpoint(
        HdlVcdState& state,
        HdlVcdState::ExtendedFile& file,
        const std::string_view command,
        const bool unknown,
        const SimulationTick time)
    {
        if (!file.begun || file.limit_reached) {
            return;
        }
        set_extended_vcd_time(file, time);
        append_extended_vcd(file, "$" + std::string { command } + "\n");
        for (std::size_t index = 0U; index < file.ports.size(); ++index) {
            const auto& port = state.extended_ports.at(file.ports[index]);
            if (unknown) {
                const auto width = state.simulation->read_signal(port.signal).width();
                write_extended_vcd_port(state, file, index,
                    runtime::PackedLogic4 { width, runtime::Logic4::x }, true);
            } else {
                write_extended_vcd_port(state, file, index,
                    state.simulation->read_signal(port.signal));
            }
        }
        append_extended_vcd(file, "$end\n");
        check_extended_vcd_limit(file);
    }

    void begin_extended_vcd_file(
        HdlVcdState& state,
        HdlVcdState::ExtendedFile& file,
        const SimulationTick time)
    {
        if (file.begun) {
            return;
        }
        std::error_code error;
        if (!file.path.parent_path().empty()) {
            support::native_fs::create_directories(file.path.parent_path(), error);
        }
        if (error) {
            throw std::runtime_error {
                "cannot create extended VCD directory: " + error.message()
            };
        }
        support::native_fs::open(
            file.stream, file.path, std::ios::binary | std::ios::trunc);
        if (!file.stream) {
            throw std::runtime_error { "cannot open extended VCD file" };
        }
        diagnostic::Engine diagnostics;
        const auto scale = vcd_scale(
            state.simulation->time_resolution(), diagnostics);
        if (!scale) {
            throw std::runtime_error { "cannot derive extended VCD timescale" };
        }
        file.tick_multiplier = scale->tick_multiplier;
        append_extended_vcd(file, "$version fsim $end\n$timescale ");
        append_extended_vcd(file, scale->timescale);
        append_extended_vcd(file, " $end\n");
        std::string active_scope;
        for (std::size_t index = 0U; index < file.ports.size(); ++index) {
            const auto& port = state.extended_ports.at(file.ports[index]);
            if (port.scope != active_scope) {
                if (!active_scope.empty()) {
                    append_extended_vcd(file, "$upscope $end\n");
                }
                active_scope = port.scope;
                append_extended_vcd(
                    file, "$scope module " + active_scope + " $end\n");
            }
            append_extended_vcd(file, "$var port ");
            if (port.range) {
                append_extended_vcd(file,
                    "[" + std::to_string(port.range->first) + ":"
                        + std::to_string(port.range->second) + "]");
            } else {
                append_extended_vcd(file, "1");
            }
            append_extended_vcd(file,
                " <" + std::to_string(index) + " " + port.reference
                    + " $end\n");
        }
        if (!active_scope.empty()) {
            append_extended_vcd(file, "$upscope $end\n");
        }
        append_extended_vcd(file, "$enddefinitions $end\n");
        file.begun = true;
        set_extended_vcd_time(file, time);
        extended_vcd_checkpoint(state, file, "dumpports", false, time);
    }

    [[nodiscard]] std::string qualify_vcd_selection(
        const HdlVcdState& state,
        const runtime::simir::VcdControlEvent& event,
        const std::string_view selection)
    {
        const auto exact = [&](const std::string_view path) {
            return std::ranges::any_of(state.objects,
                       [&](const auto& object) { return object.first == path; })
                || std::ranges::find(state.instances, path) != state.instances.end();
        };
        if (exact(selection)) {
            return std::string { selection };
        }
        // A scope name is searched upward from the calling scope: a child of
        // each enclosing scope, or that scope itself (IEEE 1800-2017 23.8).
        std::string_view scope = event.scope;
        while (!scope.empty()) {
            auto qualified = std::string { scope } + "." + std::string { selection };
            if (exact(qualified)) {
                return qualified;
            }
            const auto dot = scope.rfind('.');
            const auto last = dot == std::string_view::npos
                ? scope : scope.substr(dot + 1U);
            if (last == selection && exact(scope)) {
                return std::string { scope };
            }
            scope = dot == std::string_view::npos
                ? std::string_view { } : scope.substr(0U, dot);
        }
        return std::string { selection };
    }

    void select_hdl_vcd_objects(
        HdlVcdState& state,
        const runtime::simir::VcdControlEvent& event)
    {
        if (event.selections.empty()) {
            std::fill(state.selected.begin(), state.selected.end(), true);
            return;
        }
        for (const auto& spelling : event.selections) {
            const auto selection = qualify_vcd_selection(state, event, spelling);
            const bool variable = std::ranges::any_of(
                state.objects,
                [&](const auto& object) { return object.first == selection; });
            if (variable) {
                for (const auto& [path, signal] : state.objects) {
                    if (path == selection) {
                        state.selected.at(signal) = true;
                    }
                }
                continue;
            }
            if (std::ranges::find(state.instances, selection)
                == state.instances.end()) {
                throw std::runtime_error {
                    "$dumpvars selection '" + selection + "' was not found"
                };
            }
            for (const auto& [path, signal] : state.objects) {
                if (!path.starts_with(selection)
                    || path.size() <= selection.size()
                    || path[selection.size()] != '.') {
                    continue;
                }
                const auto tail = std::string_view { path }.substr(
                    selection.size() + 1U);
                const auto separators = static_cast<std::uint64_t>(
                    std::ranges::count(tail, '.'));
                if (event.value == 0U || separators < event.value) {
                    state.selected.at(signal) = true;
                }
            }
        }
    }

    [[nodiscard]] std::vector<HdlVcdState::ExtendedFile*>
    selected_extended_vcd_files(
        HdlVcdState& state,
        const runtime::simir::VcdControlEvent& event)
    {
        std::vector<HdlVcdState::ExtendedFile*> result;
        if (event.filename.empty()) {
            for (auto& file : state.extended_files) {
                result.push_back(file.get());
            }
            return result;
        }
        const auto path = hdl_vcd_path(
            state, event.filename, "dumpports.vcd");
        for (auto& file : state.extended_files) {
            if (file->path == path) {
                result.push_back(file.get());
            }
        }
        return result;
    }

    [[nodiscard]] bool handle_extended_vcd_control(
        HdlVcdState& state,
        const runtime::simir::VcdControlEvent& event)
    {
        using runtime::simir::VcdControlKind;
        if (event.kind == VcdControlKind::ports) {
            if (state.dumpports_time && *state.dumpports_time != event.time) {
                throw std::runtime_error {
                    "all $dumpports calls must execute at one simulation time"
                };
            }
            state.dumpports_time = event.time;
            auto scopes = event.selections;
            if (scopes.empty()) {
                if (event.scope.empty()) {
                    throw std::runtime_error {
                        "$dumpports has no current module scope"
                    };
                }
                scopes.push_back(event.scope);
            }
            for (auto& scope : scopes) {
                scope = qualify_vcd_selection(state, event, scope);
                if (std::ranges::find(state.instances, scope)
                    == state.instances.end()) {
                    throw std::runtime_error {
                        "$dumpports scope '" + scope + "' was not found"
                    };
                }
                if (!state.extended_scopes.insert(scope).second) {
                    throw std::runtime_error {
                        "$dumpports scope '" + scope + "' is not unique"
                    };
                }
            }
            auto file = std::make_unique<HdlVcdState::ExtendedFile>();
            file->path = hdl_vcd_path(
                state, event.filename, "dumpports.vcd");
            if (!state.extended_paths.insert(file->path).second) {
                throw std::runtime_error {
                    "$dumpports filename is not unique"
                };
            }
            for (const auto& scope : scopes) {
                for (std::size_t index = 0U;
                    index < state.extended_ports.size(); ++index) {
                    if (state.extended_ports[index].scope == scope) {
                        file->ports.push_back(index);
                    }
                }
            }
            state.extended_files.push_back(std::move(file));
            return true;
        }
        if (event.kind == VcdControlKind::begin_ports) {
            if (!state.dumpports_time || *state.dumpports_time != event.time) {
                return true;
            }
            state.activate_observer();
            // The ports' kernel-owned signals publish their changes to the
            // dump from here on (Simulation::watch_signal_changes).
            std::vector<runtime::simir::SignalId> watched;
            for (const auto& file : state.extended_files) {
                for (const auto port : file->ports) {
                    watched.push_back(state.extended_ports.at(port).signal);
                }
            }
            state.simulation->watch_signal_changes(watched);
            for (auto& file : state.extended_files) {
                begin_extended_vcd_file(state, *file, event.time);
            }
            return true;
        }
        if (event.kind != VcdControlKind::ports_off
            && event.kind != VcdControlKind::ports_on
            && event.kind != VcdControlKind::ports_all
            && event.kind != VcdControlKind::ports_limit
            && event.kind != VcdControlKind::ports_flush) {
            return false;
        }
        for (auto* file : selected_extended_vcd_files(state, event)) {
            if (event.kind == VcdControlKind::ports_off) {
                if (file->enabled) {
                    extended_vcd_checkpoint(
                        state, *file, "dumpportsoff", true, event.time);
                    file->enabled = false;
                }
            } else if (event.kind == VcdControlKind::ports_on) {
                if (!file->enabled) {
                    file->enabled = true;
                    extended_vcd_checkpoint(
                        state, *file, "dumpportson", false, event.time);
                }
            } else if (event.kind == VcdControlKind::ports_all) {
                extended_vcd_checkpoint(
                    state, *file, "dumpportsall", false, event.time);
            } else if (event.kind == VcdControlKind::ports_limit) {
                file->byte_limit = event.value;
                check_extended_vcd_limit(*file);
            } else if (file->begun) {
                file->stream.flush();
            }
        }
        return true;
    }

} // namespace

void initialize_hdl_vcd_inventory(HdlVcdState& state)
{
    if (state.inventory_initialized) {
        return;
    }
    state.inventory_initialized = true;
    auto& simulation = *state.simulation;
    state.handles.resize(simulation.runtime_adapter().signals().size());
    state.selected.resize(simulation.runtime_adapter().signals().size());
    state.scalar_kinds.resize(
        simulation.runtime_adapter().signals().size(),
        runtime::SystemVerilogScalarKind::None);
    for (const auto& signal : simulation.runtime_adapter().signals()) {
        state.scalar_kinds.at(signal.id) = signal.systemverilog_scalar;
    }
    for (const auto& instance : simulation.design_ir().instances()) {
        state.instances.emplace_back(
            simulation.design_ir().path(instance.path));
    }
    const auto ports_by_object = port_objects(
        simulation.design_ir(), simulation.systemverilog_hir());
    for (const auto& object : simulation.design_ir().objects()) {
        // As the run trace: objects with a hierarchical name, declared in
        // the source (IEEE 1800-2023 21.7.2.2, 21.7.2.3).
        if (!design_object_is_signal_bearing(object)
            || object.width == 0U
            || object.no_hierarchical_name
            || object.root_relative_alias
            || object.origin != support::GeneratedObjectOrigin::none
            || object.runtime_index
                > std::numeric_limits<runtime::simir::SignalId>::max()) {
            continue;
        }
        const auto signal
            = static_cast<runtime::simir::SignalId>(object.runtime_index);
        state.objects.emplace_back(
            simulation.design_ir().path(object.path), signal);
        const auto& info = simulation.runtime_adapter().signals().at(signal);
        state.object_var_kinds.push_back(
            verilog_vcd_language(simulation.design_ir()
                                     .specializations()
                                     .at(object.specialization.value())
                                     .language)
                ? systemverilog_vcd_var_kind(
                      info, port_kind_of(ports_by_object, object))
                : frontend::is_real_scalar_kind(info.systemverilog_scalar)
                ? runtime::TraceVarKind::Real
                : runtime::TraceVarKind::Wire);
    }
    for (const auto& port : simulation.design_ir().ports()) {
        const auto& object = simulation.design_ir().objects().at(
            port.object.value());
        const auto& specialization
            = simulation.design_ir().specializations().at(
                object.specialization.value());
        if ((specialization.language != semantic::Language::verilog
                && specialization.language
                    != semantic::Language::system_verilog)
            || !design_object_is_signal_bearing(object)
            || object.width == 0U
            || object.runtime_index
                > std::numeric_limits<runtime::simir::SignalId>::max()) {
            continue;
        }
        const auto signal
            = static_cast<runtime::simir::SignalId>(object.runtime_index);
        const auto& instance = simulation.design_ir().instances().at(
            port.instance.value());
        const auto& info = simulation.runtime_adapter().signals().at(signal);
        HdlVcdState::ExtendedPort extended;
        extended.scope = std::string {
            simulation.design_ir().path(instance.path) };
        extended.reference = object.name;
        extended.signal = signal;
        extended.direction = port.direction;
        if (info.packed_range) {
            extended.range = std::pair {
                info.packed_range->left, info.packed_range->right
            };
        } else if (info.width > 1U) {
            extended.range = std::pair {
                static_cast<std::int64_t>(info.width - 1U), INT64_C(0)
            };
        }
        state.extended_ports.push_back(std::move(extended));
    }
}

void attach_hdl_vcd_control(
    Simulation& simulation,
    HdlVcdState& state,
    const std::filesystem::path& file_root)
{
    state.simulation = &simulation;
    state.file_root = file_root;
    simulation.set_vcd_control_hook(
        [&state](const runtime::simir::VcdControlEvent& event) {
            using runtime::simir::VcdControlKind;
            if (event.kind == VcdControlKind::variables
                || event.kind == VcdControlKind::ports) {
                initialize_hdl_vcd_inventory(state);
            }
            if (handle_extended_vcd_control(state, event)) {
                return;
            }
            if (event.kind == VcdControlKind::file) {
                if (state.begun) {
                    throw std::runtime_error {
                        "$dumpfile cannot change an active VCD file"
                    };
                }
                state.path = hdl_vcd_path(state, event.filename);
                return;
            }
            if (event.kind == VcdControlKind::variables) {
                if (state.dumpvars_time && *state.dumpvars_time != event.time) {
                    throw std::runtime_error {
                        "all $dumpvars calls must execute at one simulation time"
                    };
                }
                state.dumpvars_time = event.time;
                select_hdl_vcd_objects(state, event);
                return;
            }
            if (event.kind == VcdControlKind::begin_variables) {
                if (state.begun || !state.dumpvars_time
                    || *state.dumpvars_time != event.time) {
                    return;
                }
                state.activate_observer();
                // The selected kernel-owned signals publish their changes to
                // the dump from here on (Simulation::watch_signal_changes).
                std::vector<runtime::simir::SignalId> watched;
                for (const auto& [path, signal] : state.objects) {
                    if (state.selected.at(signal)) {
                        watched.push_back(signal);
                    }
                }
                state.simulation->watch_signal_changes(watched);
                if (state.path.empty()) {
                    state.path = hdl_vcd_path(state, { });
                }
                std::error_code error;
                if (!state.path.parent_path().empty()) {
                    support::native_fs::create_directories(
                        state.path.parent_path(), error);
                }
                if (error) {
                    throw std::runtime_error {
                        "cannot create HDL VCD directory: " + error.message()
                    };
                }
                support::native_fs::open(state.stream,
                    state.path, std::ios::binary | std::ios::trunc);
                if (!state.stream) {
                    throw std::runtime_error { "cannot open HDL VCD file" };
                }
                diagnostic::Engine diagnostics;
                const auto scale = vcd_scale(
                    state.simulation->time_resolution(), diagnostics);
                if (!scale) {
                    throw std::runtime_error {
                        "cannot derive HDL VCD timescale"
                    };
                }
                state.tick_multiplier = scale->tick_multiplier;
                state.writer = std::make_unique<runtime::VcdWriter>(
                    state.stream, scale->timescale);
                if (state.byte_limit) {
                    state.writer->set_byte_limit(*state.byte_limit);
                }
                // A scope at no instance's path is a block in one (a
                // generate or named block).
                const std::unordered_set<std::string_view> instance_paths {
                    state.instances.begin(), state.instances.end() };
                std::unordered_set<std::string_view> block_scopes;
                for (const auto& [path, signal] : state.objects) {
                    if (!state.selected.at(signal)) {
                        continue;
                    }
                    const std::string_view name { path };
                    for (auto separator = name.find('.');
                         separator != std::string_view::npos;
                         separator = name.find('.', separator + 1U)) {
                        const auto scope = name.substr(0U, separator);
                        if (!instance_paths.contains(scope)
                            && block_scopes.insert(scope).second) {
                            state.writer->declare_block_scope(scope);
                        }
                    }
                }
                for (std::size_t index = 0; index < state.objects.size();
                     ++index) {
                    const auto& [path, signal] = state.objects[index];
                    if (!state.selected.at(signal)) {
                        continue;
                    }
                    const auto& info
                        = state.simulation->runtime_adapter().signals().at(signal);
                    const auto var_kind = state.object_var_kinds.at(index);
                    state.handles.at(signal).push_back(
                        info.systemverilog_scalar
                                == runtime::SystemVerilogScalarKind::None
                            ? state.writer->declare_signal(
                                  path, info.width, var_kind)
                            : state.writer->declare_systemverilog_scalar(
                                  path, info.systemverilog_scalar, var_kind));
                }
                state.writer->begin(event.time * state.tick_multiplier);
                state.begun = true;
                hdl_vcd_checkpoint(state, "dumpvars", false, event.time);
                return;
            }
            if (event.kind == VcdControlKind::limit) {
                state.byte_limit = event.value;
                if (state.writer) {
                    state.writer->set_byte_limit(event.value);
                }
                return;
            }
            if (event.kind == VcdControlKind::off) {
                hdl_vcd_checkpoint(state, "dumpoff", true, event.time);
                state.enabled = false;
                return;
            }
            if (event.kind == VcdControlKind::on) {
                if (!state.begun) {
                    return;
                }
                state.enabled = true;
                hdl_vcd_checkpoint(state, "dumpon", false, event.time);
                return;
            }
            if (event.kind == VcdControlKind::all) {
                hdl_vcd_checkpoint(state, "dumpall", false, event.time);
                return;
            }
            if (event.kind == VcdControlKind::flush) {
                if (state.writer) {
                    // The running time increment is written when it ends.
                    state.writer->flush_ended_increments();
                    state.stream.flush();
                }
                return;
            }
            throw std::runtime_error { "unknown HDL VCD control kind" };
        });
    state.activate_observer = [&state] {
        if (state.observer != 0U) {
            return;
        }
        state.observer = state.simulation->add_signal_change_hook(
            [&state](const runtime::simir::SignalId signal,
                const runtime::PackedLogic4& value,
                const SimulationTick time,
                std::uint64_t) {
            if (state.begun && state.enabled && !state.writer->limit_reached()
                && state.selected.at(signal)) {
                state.writer->set_time(time * state.tick_multiplier);
                write_hdl_vcd_value(state, signal, value);
            }
            for (auto& file : state.extended_files) {
                if (!file->begun || !file->enabled
                    || file->limit_reached) {
                    continue;
                }
                bool wrote { };
                for (std::size_t index = 0U;
                    index < file->ports.size(); ++index) {
                    const auto& port
                        = state.extended_ports.at(file->ports[index]);
                    if (port.signal != signal) {
                        continue;
                    }
                    if (!wrote) {
                        set_extended_vcd_time(*file, time);
                        wrote = true;
                    }
                    write_extended_vcd_port(
                        state, *file, index, value);
                }
                if (wrote) {
                    check_extended_vcd_limit(*file);
                }
            }
            });
    };
}

} // namespace fsim::app::application_detail
