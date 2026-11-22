// SPDX-License-Identifier: Apache-2.0
#include "application_workspace_objects.hpp"
#include "application_standard_library_artifact_internal.hpp"
#include "application_workspace_store.hpp"

#include "fsim/app/design_artifact.hpp"
#include "fsim/artifact/object.hpp"
#include "fsim/semantic/compiled_design_linker.hpp"
#include "fsim/semantic/compiled_design_vhdl_analysis_stamp.hpp"
#include "fsim/support/design_library.hpp"
#include "fsim/support/path.hpp"
#include "fsim/support/vhdl_identifier.hpp"

#include <algorithm>
#include <array>
#include <cstdint>
#include <map>
#include <optional>
#include <unordered_map>
#include <unordered_set>
#include <set>

namespace fsim::app::application_detail {
namespace {

constexpr std::string_view workspace_object_diagnostic = "FSIM-WORKSPACE-004";

struct OrderedSelection {
    const WorkspaceObjectSelection* selection { };
    std::string key;
};

std::optional<std::vector<const WorkspaceObjectSelection*>>
ordered_workspace_objects(const std::span<const WorkspaceObjectSelection> objects,
    diagnostic::Engine& diagnostics)
{
    std::vector<const WorkspaceObjectSelection*> ordered;
    ordered.reserve(objects.size());
    for (std::size_t begin = 0; begin < objects.size();) {
        const auto rank = objects[begin].catalog_rank;
        std::size_t end = begin + 1;
        if (rank) {
            while (end < objects.size() && objects[end].catalog_rank == rank) {
                ++end;
            }
        }
        if (!rank) {
            ordered.push_back(&objects[begin]);
            begin = end;
            continue;
        }

        // Objects of one library are ordered by what they define: the
        // language, standard and profile they were compiled with and the
        // identities of their units. Never by their payload or checksums,
        // which carry the paths of the sources and the workspace, so that a
        // design orders, links and selects its compiler package provider
        // the same wherever its workspace lives.
        std::vector<OrderedSelection> group;
        group.reserve(end - begin);
        for (std::size_t index = begin; index < end; ++index) {
            const auto& selection = objects[index];
            if (selection.active_units.empty()) {
                continue;
            }
            const auto metadata = artifact::load_object_metadata(
                selection.path, diagnostics);
            if (!metadata) {
                return std::nullopt;
            }
            std::string key;
            const auto add = [&](const std::string_view field) {
                key.append(field);
                key.push_back('\0');
            };
            add(metadata->library);
            add(metadata->language);
            add(metadata->standard);
            add(metadata->compatibility_profile);
            for (const auto& unit : selection.active_units) {
                add(unit.language);
                add(unit.kind);
                add(unit.name);
                add(unit.primary_name);
                add(unit.architecture);
                add(unit.standard);
                add(unit.compatibility_profile);
                add(std::to_string(static_cast<std::uint8_t>(unit.name_form)));
                add(std::to_string(
                    static_cast<std::uint8_t>(unit.primary_name_form)));
            }
            group.push_back({ &selection, std::move(key) });
        }
        // Equal identities select one unit twice, which resolve_selection
        // refuses unless they are copies of one unit; they keep their
        // catalog order.
        std::ranges::stable_sort(group, { }, &OrderedSelection::key);
        for (const auto& item : group) {
            ordered.push_back(item.selection);
        }
        begin = end;
    }
    return ordered;
}

using support::normalized_library;

std::vector<semantic::UnitId> indexed_unit_ids(
    const semantic::CompiledDesign& design, const std::string_view library)
{
    // Match the language ordering of compiled_unit_metadata_entries. Synthetic
    // compilation units are owned by their selected global class declarations.
    std::vector<semantic::UnitId> result;
    for (const auto& unit : design.systemverilog_hir.units()) {
        if (normalized_library(unit.library) == library
            && unit.kind != semantic::sv::UnitKind::compilation_unit) {
            result.push_back(unit.id);
        }
    }
    for (const auto& unit : design.vhdl_hir.units()) {
        if (normalized_library(unit.library) == library) {
            result.push_back(unit.id);
        }
    }
    return result;
}

struct ObjectSelection {
    std::vector<semantic::UnitId> units;
    std::vector<std::string> classes;
    std::vector<semantic::CompiledUdpIdentity> udps;
};

std::optional<ObjectSelection> resolve_selection(
    const WorkspaceObjectSelection& selection,
    const artifact::ObjectMetadata& metadata,
    const semantic::CompiledDesign& design,
    std::map<std::string, std::uint64_t>& known_units,
    diagnostic::Engine& diagnostics)
{
    const auto entries = compiled_unit_metadata_entries(design, metadata.library);
    const auto digests
        = compiled_unit_content_digests(design, metadata.library);
    const auto ids = indexed_unit_ids(design, metadata.library);
    if (entries.size() != ids.size()) {
        diagnostics.error(std::string { workspace_object_diagnostic },
            "cannot match managed object metadata to its compiled units");
        return std::nullopt;
    }
    ObjectSelection result;
    for (const auto& unit : design.systemverilog_hir.units()) {
        if (unit.kind == semantic::sv::UnitKind::compilation_unit
            && normalized_library(unit.library) == metadata.library) {
            result.units.push_back(unit.id);
        }
    }
    // BD2 E1 R2: positions of the metadata and compiled entries by
    // (language, kind, name), a superset of entry equality (the full ==
    // is applied below), built once.
    const auto entry_key = [](const library::UnitIndexEntry& unit) {
        std::string key { unit.language };
        key.push_back('\0');
        key.append(unit.kind);
        key.push_back('\0');
        key.append(unit.name);
        return key;
    };
    std::unordered_map<std::string, std::vector<std::size_t>> metadata_by_key;
    for (std::size_t position = 0; position < metadata.units.size(); ++position) {
        metadata_by_key[entry_key(metadata.units[position])].push_back(position);
    }
    std::unordered_map<std::string, std::vector<std::size_t>> entries_by_key;
    for (std::size_t position = 0; position < entries.size(); ++position) {
        entries_by_key[entry_key(entries[position])].push_back(position);
    }
    const auto first_equal = [](const auto& table, const std::string& key,
                                 const auto& records,
                                 const library::UnitIndexEntry& wanted)
        -> std::optional<std::size_t> {
        std::optional<std::size_t> answer;
        if (const auto found = table.find(key); found != table.end()) {
            for (const auto position : found->second) {
                if (records[position] == wanted) {
                    answer = position;
                    break;
                }
            }
        }
        if (semantic::detail::verify_lookup_shadow()) {
            // BD2 E2 shadow (verify only): the 2ca63ec8 find over every
            // record.
            const auto old_found = std::ranges::find(records, wanted);
            const std::optional<std::size_t> old_answer
                = old_found == records.end()
                ? std::nullopt
                : std::optional<std::size_t> { static_cast<std::size_t>(
                      std::distance(records.begin(), old_found)) };
            if (old_answer != answer) {
                semantic::detail::lookup_shadow_mismatch(
                    "application_workspace_objects.cpp:resolve_selection: "
                    "unit entry by equality");
            }
        }
        return answer;
    };
    for (const auto& entry : selection.active_units) {
        const auto lookup_key = entry_key(entry);
        if (!first_equal(metadata_by_key, lookup_key, metadata.units, entry)) {
            diagnostics.error(std::string { workspace_object_diagnostic },
                "library catalog selects an absent or changed object '"
                    + metadata.library + '.' + entry.name + "' in "
                    + support::path_to_utf8(selection.path));
            return std::nullopt;
        }
        const auto key = compiled_unit_metadata_key(entry, metadata.library);
        const auto digest = digests.find(key);
        const auto [known, inserted] = known_units.emplace(
            key, digest == digests.end() ? 0U : digest->second);
        // Another object's copy of one unit (the same nonzero digest) is
        // selected too; the linker keeps one of them.
        if (!inserted
            && (known->second == 0U || digest == digests.end()
                || known->second != digest->second)) {
            diagnostics.error(std::string { workspace_object_diagnostic },
                "library catalog selects duplicate object '" + key + "'");
            return std::nullopt;
        }
        if (entry.kind == "class") {
            result.classes.push_back(entry.name);
        } else if (entry.kind == "primitive") {
            result.udps.push_back({ metadata.library, entry.name });
        } else {
            const auto found = first_equal(
                entries_by_key, lookup_key, entries, entry);
            if (!found) {
                diagnostics.error(std::string { workspace_object_diagnostic },
                    "library catalog object has no compiled identity: '"
                        + metadata.library + '.' + entry.name + "'");
                return std::nullopt;
            }
            result.units.push_back(ids[*found]);
        }
    }
    return result;
}

struct CompilerEnvironment {
    std::optional<std::string> standard;
    std::vector<library::VhdlPackageDependency> dependencies;
    std::optional<std::string> bytes;
    // The object whose compiler package set covers every other object's:
    // it alone supplies the shared packages.
    std::optional<std::filesystem::path> provider;
    std::vector<library::VhdlPackageDependency> provided;
    // VHDL objects of more than one standard of one package family share
    // one package set (see plan_vhdl_mixed_environment): `newest` is the
    // standard it is restamped with, `winner` names the object that
    // supplies each package, and `contexts` the compiler contexts already
    // supplied.
    bool mixed { };
    std::string newest;
    std::map<std::string, std::filesystem::path> winner;
    std::set<std::string> contexts;
};

// The compiler-supplied packages an object carries (projected packages):
// not the precompiled STD/IEEE libraries, which no object embeds and which
// load_workspace_objects loads by edition.
std::vector<library::VhdlPackageDependency> carried_vhdl_package_dependencies(
    const artifact::ObjectMetadata& metadata)
{
    std::vector<library::VhdlPackageDependency> result;
    for (const auto& dependency : metadata.vhdl_package_dependencies) {
        if (!is_standard_library_package_revision(dependency.revision)) {
            result.push_back(dependency);
        }
    }
    return result;
}

std::optional<std::vector<std::string>> select_compiler_environment(
    const std::filesystem::path& metadata_path,
    const artifact::ObjectMetadata& metadata,
    const semantic::CompiledDesign& design,
    CompilerEnvironment& environment,
    std::vector<std::string>& omitted,
    diagnostic::Engine& diagnostics)
{
    // Objects of different standards were checked against each other (one
    // package family, one copy per package) by plan_vhdl_mixed_environment.
    if (metadata.language == "vhdl" && !environment.mixed) {
        if (environment.standard && *environment.standard != metadata.standard) {
            diagnostics.error("FSIM-ART-VHDEP-001",
                "workspace objects select incompatible VHDL standards; "
                "recompile them with one VHDL standard");
            return std::nullopt;
        }
        environment.standard = metadata.standard;
    }
    const auto carried = carried_vhdl_package_dependencies(metadata);
    std::vector<std::string> libraries;
    for (const auto& dependency : carried) {
        const auto library = dependency.package.substr(
            0, dependency.package.find('.'));
        if (library != metadata.library
            && std::ranges::find(libraries, library) == libraries.end()) {
            libraries.push_back(library);
        }
    }
    if (carried.empty()) {
        return libraries;
    }
    if (environment.mixed) {
        // Every object projects its compiler libraries, less the packages
        // another object's (newer-standard) copy supplies.
        for (const auto& dependency : carried) {
            const auto key = support::ascii_lower(dependency.package);
            const auto winner = environment.winner.find(key);
            if (winner != environment.winner.end()
                && winner->second != metadata_path) {
                omitted.push_back(key);
            }
        }
        return libraries;
    }
    // An object whose packages are a subset of the provider's uses the
    // provider's copies (identical revision and source digest).
    if (environment.provider && *environment.provider != metadata_path) {
        const bool covered = std::ranges::all_of(carried,
            [&](const library::VhdlPackageDependency& dependency) {
                return std::ranges::find(environment.provided, dependency)
                    != environment.provided.end();
            });
        if (covered) {
            return std::vector<std::string> { };
        }
    }
    auto projected = semantic::extract_compiled_libraries(design, libraries);
    if (!projected.ok()) {
        diagnostics.error(std::string { workspace_object_diagnostic },
            "cannot project managed compiler package environment: "
                + projected.error);
        return std::nullopt;
    }
    auto bytes = serialize_compiled_hir_bundle(*projected.design, diagnostics);
    if (!bytes) {
        return std::nullopt;
    }
    if (!environment.bytes) {
        environment.dependencies = carried;
        environment.bytes = std::move(bytes);
        return libraries;
    }
    if (environment.dependencies != carried
        || *environment.bytes != *bytes) {
        diagnostics.error("FSIM-ART-VHDEP-001",
            "workspace objects contain incompatible compiler-supplied VHDL "
            "package environments; recompile them with this fsim build");
        return std::nullopt;
    }
    return std::vector<std::string> { };
}

bool merge_trace_archive(CompilationWorkspace& result,
    const CompilationWorkspace& input, diagnostic::Engine& diagnostics)
{
    if (!input.trace_archive) {
        return true;
    }
    if (result.trace_archive
        && (!trace_archive_profiles_compatible(
                *result.trace_archive, *input.trace_archive)
            || (result.trace_archive->lifecycle == TraceLifecycle::Disabled)
                != (input.trace_archive->lifecycle == TraceLifecycle::Disabled))) {
        diagnostics.error("FSIM-TRACE-ARCHIVE-003",
            "workspace objects contain incompatible trace formats, profiles or lifecycle classes");
        return false;
    }
    if (!result.trace_archive) {
        result.trace_archive = input.trace_archive;
        return true;
    }
    const auto current = encode_trace_archive(
        *result.trace_archive, TraceArchiveKind::Object);
    const auto candidate = encode_trace_archive(
        *input.trace_archive, TraceArchiveKind::Object);
    if (!current.ok() || !candidate.ok()) {
        diagnostics.error("FSIM-TRACE-ARCHIVE-003",
            "workspace object trace archive cannot be compared");
        return false;
    }
    const auto byte_less = [](const std::byte left, const std::byte right) {
        return std::to_integer<unsigned>(left) < std::to_integer<unsigned>(right);
    };
    if (std::ranges::lexicographical_compare(candidate.archive,
            current.archive, byte_less)) {
        result.trace_archive = input.trace_archive;
    }
    return true;
}

// Every object names its sources, includes too, by path and content digest.
// Two objects naming one path with different contents were compiled from
// different versions of that file (a header edited and only some of its
// includers recompiled); like a changed package, that refuses the design.
bool append_selected_sources(CompilationWorkspace& result,
    CompilationWorkspace& input, const semantic::CompiledDesign& selected,
    const std::filesystem::path& object,
    std::map<std::string, std::pair<std::string, std::filesystem::path>>& source_versions,
    std::map<std::string, std::string>& known_sources,
    diagnostic::Engine& diagnostics)
{
    for (const auto& source : input.hdl_sources) {
        const auto [found, inserted] = source_versions.emplace(
            source_path_key(source.path), std::pair { source.content_digest, object });
        if (!inserted && found->second.first != source.content_digest) {
            diagnostics.error("FSIM-WS-002",
                "objects '" + support::path_to_utf8(found->second.second.filename())
                    + "' and '" + support::path_to_utf8(object.filename())
                    + "' were compiled from different contents of '"
                    + support::path_to_utf8(source.path)
                    + "'; recompile the sources that use it");
            return false;
        }
    }
    std::set<std::string> selected_paths;
    for (const auto& source : selected.semantics.source_files()) {
        selected_paths.insert(source_path_key(
            support::path_from_utf8(source.physical_name)));
    }
    for (auto& source : input.hdl_sources) {
        const auto key = source_path_key(source.path);
        if (!selected_paths.contains(key)) {
            continue;
        }
        if (known_sources.emplace(key, source.content_digest).second) {
            result.hdl_sources.push_back(std::move(source));
        }
    }
    return true;
}

bool validate_uvm_environment(const CompilationWorkspace& checked,
    diagnostic::Engine& diagnostics)
{
    const auto release = checked.systemverilog_uvm_provenance.release;
    if (release == project::SystemVerilogUvmRelease::none) {
        return true;
    }
    const auto has_class = [&](const support::UvmRole role) {
        return std::ranges::any_of(
            checked.compiled_systemverilog_class_specializations,
            [&](const auto& specialization) {
                return specialization.uvm_role == role;
            });
    };
    const auto compatibility = project::systemverilog_uvm_compatibility(release);
    if (!has_class(support::UvmRole::object)
        || has_class(support::UvmRole::policy) != compatibility.ieee_policy_classes) {
        diagnostics.error("FSIM-UVM-VERSION-002",
            "governed UVM workspace release does not match its linked "
            "compiled-HIR uvm_pkg API surface");
        return false;
    }
    return true;
}

} // namespace

std::vector<std::pair<semantic::UnitId, library::UnitIndexEntry>>
compiled_object_unit_entries(const semantic::CompiledDesign& design,
    const std::string_view expected_library)
{
    auto entries = compiled_unit_metadata_entries(design, expected_library);
    const auto ids = indexed_unit_ids(design, expected_library);
    std::vector<std::pair<semantic::UnitId, library::UnitIndexEntry>> result;
    if (entries.size() != ids.size()) {
        return result;
    }
    result.reserve(ids.size());
    for (std::size_t index = 0; index < ids.size(); ++index) {
        result.emplace_back(ids[index], std::move(entries[index]));
    }
    return result;
}

std::optional<std::string> outdated_object_reason(
    const std::filesystem::path& object)
{
    if (auto reason = artifact::object_outdated(object)) {
        return reason;
    }
    diagnostic::Engine quiet;
    const auto metadata = artifact::load_object_metadata(object, quiet);
    if (!metadata) {
        return std::nullopt;
    }
    const auto bytes = artifact::read_object_payload(object,
        metadata->compiled_hir_artifact, metadata->compiled_hir_checksum,
        kCompiledHirDecodeBudgetBytes, quiet);
    return bytes ? compiled_hir_bundle_outdated(*bytes) : std::nullopt;
}

std::optional<CompilationWorkspace> load_workspace_objects(
    const std::span<const WorkspaceObjectSelection> objects,
    diagnostic::Engine& diagnostics,
    const bool validate_uvm_surface,
    const std::filesystem::path& base_directory,
    const project::Config* mapped_libraries)
{
    const auto ordered = ordered_workspace_objects(objects, diagnostics);
    if (!ordered) {
        return std::nullopt;
    }
    CompilationWorkspace result;
    std::vector<semantic::CompiledDesign> bundles;
    std::map<std::string, std::uint64_t> known_units;
    std::map<std::string, std::pair<std::string, std::filesystem::path>> source_versions;
    std::map<std::string, std::string> known_sources;
    CompilerEnvironment environment;
    // The provider has the largest compiler package set; every other set
    // must be contained in it, or the objects use one set each as before.
    {
        std::vector<std::pair<std::filesystem::path,
            std::vector<library::VhdlPackageDependency>>> sets;
        std::vector<VhdlObjectEnvironment> environments;
        std::vector<std::filesystem::path> environment_paths;
        bool metadata_complete { true };
        for (const auto* entry : *ordered) {
            if (entry->active_units.empty()) {
                continue;
            }
            diagnostic::Engine quiet;
            const auto metadata = artifact::load_object_metadata(entry->path, quiet);
            if (!metadata) {
                sets.clear();
                metadata_complete = false;
                break;
            }
            auto carried = carried_vhdl_package_dependencies(*metadata);
            if (!carried.empty()) {
                sets.emplace_back(entry->path, carried);
            }
            environments.push_back({
                metadata->language == "vhdl" ? metadata->standard
                                             : std::string { },
                std::move(carried),
                metadata->compatibility_profile });
            environment_paths.push_back(entry->path);
        }
        if (metadata_complete) {
            // VHDL units of one package family mix; the families do not.
            const auto plan = plan_vhdl_mixed_environment(
                environments, diagnostics);
            if (!plan) {
                return std::nullopt;
            }
            if (plan->mixed) {
                environment.mixed = true;
                environment.newest = plan->newest;
                for (const auto& [package, index] : plan->winner) {
                    environment.winner.emplace(
                        package, environment_paths[index]);
                }
                sets.clear();
            }
        }
        const auto largest = std::ranges::max_element(sets, { },
            [](const auto& item) { return item.second.size(); });
        if (largest != sets.end()
            && std::ranges::all_of(sets, [&](const auto& item) {
                   return std::ranges::all_of(item.second, [&](const auto& dependency) {
                       return std::ranges::find(largest->second, dependency)
                           != largest->second.end();
                   });
               })) {
            environment.provider = largest->first;
            environment.provided = largest->second;
        }
    }
    compiler::CacheKeyBuilder uvm_identity;
    uvm_identity.add("uvm-provenance-schema", "fsim-uvm-object-v1");
    // The files each object's VHDL units come from, for analysis order.
    std::map<const WorkspaceObjectSelection*, std::vector<std::string>> vhdl_files;
    // The precompiled STD/IEEE packages the objects need, by edition.
    std::map<std::string, std::set<std::string>> precompiled_packages;
    for (const auto* entry : *ordered) {
        const auto& selection = *entry;
        if (selection.active_units.empty()) {
            continue;
        }
        const std::array paths { selection.path };
        auto input = load_object_workspace(paths, diagnostics, false, base_directory);
        if (!input) {
            return std::nullopt;
        }
        const auto metadata = artifact::load_object_metadata(
            selection.path, diagnostics);
        if (!metadata) {
            return std::nullopt;
        }
        const auto selected = resolve_selection(
            selection, *metadata, *input, known_units, diagnostics);
        if (!selected) {
            return std::nullopt;
        }
        std::vector<std::string> omitted;
        const auto libraries = select_compiler_environment(
            selection.path, *metadata, *input, environment, omitted,
            diagnostics);
        if (!libraries) {
            return std::nullopt;
        }
        auto projected = semantic::extract_compiled_objects(*input,
            selected->units, selected->classes, selected->udps, *libraries);
        if (!projected.ok()) {
            diagnostics.error(std::string { workspace_object_diagnostic },
                "cannot project managed object selection: " + projected.error);
            return std::nullopt;
        }
        if (environment.mixed) {
            // A compiler context (IEEE_STD_CONTEXT) names no dependency:
            // the first object to carry one supplies it.
            for (const auto& unit : projected.design->vhdl_units()) {
                if (unit.kind != semantic::vhdl::UnitKind::context
                    || unit.standard_package_revision.empty()) {
                    continue;
                }
                const auto key = support::ascii_lower(
                    unit.library + "." + unit.name);
                if (!environment.contexts.insert(key).second) {
                    omitted.push_back(key);
                }
            }
            if (!omitted.empty()) {
                auto reduced = semantic::extract_compiled_without_vhdl_packages(
                    *projected.design, omitted);
                if (!reduced.ok()) {
                    diagnostics.error(std::string { workspace_object_diagnostic },
                        "cannot project managed compiler package environment: "
                            + reduced.error);
                    return std::nullopt;
                }
                projected = std::move(reduced);
                semantic::unstamp_vhdl_units_anchored_to(
                    *projected.design, omitted);
            }
        }
        // The precompiled STD/IEEE packages the object was compiled
        // against (recorded at compile; never embedded). Objects of STD and
        // IEEE are those libraries themselves (no workspace library has
        // those names), loaded by load_precompiled_standard_libraries.
        if (!workspace::standard_library_name(metadata->library)) {
            std::vector<library::VhdlPackageDependency> precompiled;
            for (const auto& dependency : metadata->vhdl_package_dependencies) {
                if (is_standard_library_package_revision(dependency.revision)) {
                    precompiled.push_back(dependency);
                }
            }
            if (!precompiled.empty()) {
                if (!validate_vhdl_package_dependencies(precompiled,
                        ".fsimobj '" + support::path_to_utf8(selection.path) + "'",
                        diagnostics)) {
                    return std::nullopt;
                }
                const auto edition = environment.mixed
                    ? environment.newest
                    : precompiled.front().standard;
                std::vector<std::string> anchored;
                for (const auto& dependency : precompiled) {
                    precompiled_packages[edition].insert(dependency.package);
                    if (dependency.standard != edition) {
                        anchored.push_back(dependency.package);
                    }
                }
                if (!anchored.empty()) {
                    // Another edition's packages serve this object (one
                    // package set per family, newest standard): its stored
                    // references into them are resolved again.
                    semantic::unstamp_vhdl_units_anchored_to(
                        *projected.design, anchored);
                }
            }
        }
        if (!merge_trace_archive(result, *input, diagnostics)
            || !append_selected_sources(result, *input, *projected.design,
                selection.path, source_versions, known_sources, diagnostics)) {
            return std::nullopt;
        }
        const auto release = input->systemverilog_uvm_provenance.release;
        if (release != project::SystemVerilogUvmRelease::none) {
            auto& selected_release = result.systemverilog_uvm_provenance.release;
            if (selected_release != project::SystemVerilogUvmRelease::none
                && selected_release != release) {
                diagnostics.error("FSIM-UVM-VERSION-001",
                    "workspace objects select incompatible governed UVM releases");
                return std::nullopt;
            }
            selected_release = release;
        }
        uvm_identity.add("object-release", metadata->uvm_release);
        uvm_identity.add("object-compilation", metadata->compilation_digest);
        auto provenance = std::move(input->objects.front());
        provenance.unit_checksums.assign(selection.active_units.size(),
            metadata->compiled_hir_checksum);
        result.objects.push_back(std::move(provenance));
        const auto& design = *projected.design;
        const auto& spans = design.semantics.source_spans();
        const auto& files = design.semantics.source_files();
        auto& digests = vhdl_files[entry];
        // BD2 E1 R2: the digests already recorded, kept current here.
        std::unordered_set<std::string> known_digests(
            digests.begin(), digests.end());
        for (const auto& unit : design.vhdl_units()) {
            if (!unit.source.valid() || unit.source.value() >= spans.size()) {
                continue;
            }
            const auto file = spans[unit.source.value()].file;
            if (semantic::detail::verify_lookup_shadow() && file.valid()
                && file.value() < files.size()
                && !files[file.value()].content_digest.empty()
                && (std::ranges::find(
                        digests, files[file.value()].content_digest)
                           != digests.end())
                    != known_digests.contains(
                        files[file.value()].content_digest)) {
                // BD2 E2 shadow (verify only): the 2ca63ec8 find.
                semantic::detail::lookup_shadow_mismatch(
                    "application_workspace_objects.cpp:load_workspace_objects: "
                    "recorded VHDL source digest");
            }
            if (file.valid() && file.value() < files.size()
                && !files[file.value()].content_digest.empty()
                && known_digests.insert(files[file.value()].content_digest)
                       .second) {
                digests.push_back(files[file.value()].content_digest);
            }
        }
        bundles.push_back(std::move(*projected.design));
    }
    // Objects link in content order; the selection lists them in catalog
    // order, which is analysis order (IEEE 1076-2008 7.3.3).
    std::vector<std::string> analysis_order;
    for (const auto& selection : objects) {
        const auto found = vhdl_files.find(&selection);
        if (found != vhdl_files.end()) {
            analysis_order.insert(analysis_order.end(),
                found->second.begin(), found->second.end());
        }
    }
    result.set_vhdl_analysis_order(std::move(analysis_order));
    for (const auto& [edition, packages] : precompiled_packages) {
        const auto standard = project::parse_vhdl_standard(edition);
        if (!standard) {
            diagnostics.error("FSIM-ART-VHDEP-001",
                "workspace object records an unknown VHDL standard '" + edition
                    + "' for its precompiled standard libraries");
            return std::nullopt;
        }
        const std::vector<std::string> names { packages.begin(), packages.end() };
        auto libraries = load_precompiled_standard_libraries(
            frontend_vhdl_standard(*standard), names, diagnostics);
        if (!libraries) {
            return std::nullopt;
        }
        bundles.push_back(std::move(*libraries));
    }
    if (mapped_libraries != nullptr
        && !mapped_libraries->library_mappings.empty()) {
        if (!load_required_mapped_libraries(
                *mapped_libraries, result, diagnostics, true)) {
            return std::nullopt;
        }
        for (auto& design : result.mapped_compiled_designs) {
            bundles.push_back(std::move(design));
        }
        result.mapped_compiled_designs.clear();
    }
    const auto linked = install_linked_compiled_design(result, std::move(bundles));
    if (!linked.ok()) {
        diagnostics.error(linked.diagnostic_code.empty()
                ? std::string { workspace_object_diagnostic }
                : linked.diagnostic_code,
            "cannot link managed objects: " + linked.error);
        return std::nullopt;
    }
    if (!result.semantics.valid()) {
        diagnostics.error(std::string { workspace_object_diagnostic },
            "managed objects produced an invalid semantic model");
        return std::nullopt;
    }
    if (environment.mixed) {
        // One STD/IEEE environment, of the newest standard present, for the
        // whole design; with a VHDL-2019 unit INTEGER is 64 bits for all
        // (IEEE 1076-2019 5.2.3.1).
        semantic::vhdl::unify_mixed_standards(
            result.mutable_vhdl(), environment.newest);
        result.refresh_lookup_indexes();
    }
    // Only the objects of the final design see every class a relation names;
    // a single object read for its references, or the imported environment
    // of a compile, has the libraries it extends still unlinked.
    install_compiled_class_specializations(
        result, diagnostics, validate_uvm_surface);
    if (validate_uvm_surface && !validate_uvm_environment(result, diagnostics)) {
        return std::nullopt;
    }
    result.source_count = result.hdl_sources.size();
    if (result.systemverilog_uvm_provenance.release
        != project::SystemVerilogUvmRelease::none) {
        result.systemverilog_uvm_provenance.source_identity = uvm_identity.finish();
    }
    return result;
}

} // namespace fsim::app::application_detail
