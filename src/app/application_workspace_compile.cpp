// SPDX-License-Identifier: Apache-2.0
#include "application_phase_profile.hpp"
#include "application_internal.hpp"
#include "application_path_resolution.hpp"
#include "application_standard_library_artifact_internal.hpp"
#include "application_workspace_internal.hpp"

#include "fsim/artifact/object.hpp"
#include "fsim/elaboration/dpi_c_type.hpp"
#include "fsim/elaboration/elaborator.hpp"
#include "fsim/frontend/preprocessor.hpp"
#include "fsim/semantic/compiled_design_linker.hpp"
#include "fsim/semantic/lookup_verify.hpp"
#include "fsim/semantic/compiled_design_vhdl_analysis_stamp.hpp"
#include "fsim/support/environment.hpp"
#include "fsim/support/trace_capture.hpp"
#include "fsim/support/native_filesystem.hpp"
#include "fsim/support/path.hpp"
#include "application_workspace.hpp"
#include "application_workspace_objects.hpp"
#include "application_workspace_store.hpp"
#include "fsim/app/built_project.hpp"
#include "fsim/cli/driver.hpp"
#include "fsim/diagnostic/diagnostic.hpp"
#include "fsim/frontend/diagnostic.hpp"
#include "fsim/frontend/token.hpp"
#include "fsim/library/artifact.hpp"
#include "fsim/project/project.hpp"
#include "fsim/semantic/compiled_design.hpp"
#include "fsim/semantic/model.hpp"
#include "fsim/semantic/systemverilog_hir.hpp"
#include "fsim/semantic/vhdl_hir.hpp"
#include "fsim/support/vhdl_identifier.hpp"

#include <source_location>
#include <algorithm>
#include <array>
#include <cstdlib>
#include <iterator>
#include <map>
#include <set>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <ios>
#include <optional>
#include <ostream>
#include <span>
#include <sstream>
#include <string>
#include <string_view>
#include <tuple>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>

namespace fsim::app::application_detail {
namespace {

    using CompiledObject = WorkspaceCompiledObject;

    // Adds a token stream's identifiers to `references`: lowercased (a
    // superset of VHDL's case-insensitive and SystemVerilog's case-sensitive
    // unit names), an extended or escaped identifier also without its
    // delimiters, and the library of each VHDL `L.all` (12.4).
    void add_reference_tokens(const std::vector<frontend::Token>& tokens,
        const bool vhdl, CompileReferences& references)
    {
        for (std::size_t index = 0; index < tokens.size(); ++index) {
            const auto& token = tokens[index];
            if (token.kind != frontend::TokenKind::Identifier || token.text.empty()) {
                continue;
            }
            auto name = support::ascii_lower(token.text);
            if (name.front() == '\\') {
                auto bare = name.substr(1U);
                if (vhdl && !bare.empty() && bare.back() == '\\') {
                    bare.pop_back();
                }
                references.names.insert(std::move(bare));
            }
            if (vhdl && index + 2U < tokens.size()
                && tokens[index + 1U].kind == frontend::TokenKind::Dot
                && tokens[index + 2U].kind == frontend::TokenKind::Identifier
                && support::ascii_lower(tokens[index + 2U].text) == "all") {
                references.whole_libraries.insert(name);
            }
            references.names.insert(std::move(name));
        }
    }

    // The library units a compile's sources can name (REPLAN R2), or none
    // when a source does not scan (the compile then loads every object).
    // FSIM_COMPILE_FULL_ENVIRONMENT=1 keeps the whole workspace.
    std::optional<CompileReferences> compile_references(
        const project::Config& config)
    {
        if (const auto full = support::environment_variable(
                "FSIM_COMPILE_FULL_ENVIRONMENT");
            full && *full == "1") {
            return std::nullopt;
        }
        if (config.source_sets.size() != 1U) {
            return std::nullopt;
        }
        const auto& sources = config.source_sets.front();
        const auto resolve = [&](const std::filesystem::path& file) {
            return file.is_absolute() ? file
                                      : (config.base_directory / file).lexically_normal();
        };
        CompileReferences references;
        if (sources.language == project::Language::vhdl) {
            auto standard = frontend::VhdlStandard::Vhdl2008;
            if (const auto selected = project::parse_vhdl_standard(sources.standard)) {
                standard = frontend_vhdl_standard(*selected);
            }
            for (const auto& file : sources.files) {
                const auto path = resolve(file);
                auto stream = support::native_fs::open_ifstream(path, std::ios::binary);
                if (!stream) {
                    return std::nullopt;
                }
                std::string text { std::istreambuf_iterator<char> { stream },
                    std::istreambuf_iterator<char> { } };
                const auto lexed = frontend::lex(
                    frontend::SourceText { support::path_to_utf8(path), std::move(text) },
                    frontend::Language::Vhdl2008, standard);
                if (!lexed.ok()) {
                    return std::nullopt;
                }
                add_reference_tokens(lexed.tokens, true, references);
            }
            // STD.STANDARD is visible in every unit (13.2), the rest of STD
            // is small.
            references.whole_libraries.insert("std");
            references.libraries_by_name = true;
            return references;
        }
        if (sources.language != project::Language::verilog
            && sources.language != project::Language::system_verilog) {
            return std::nullopt;
        }
        frontend::PreprocessorOptions options;
        options.include_directories = sources.include_directories;
        if (sources.language == project::Language::system_verilog
            && sources.uvm_release != project::SystemVerilogUvmRelease::none) {
            if (const auto uvm_library = uvm_library_request(config);
                uvm_library && !uvm_library->root.empty()) {
                options.include_directories.push_back(
                    uvm_library_include_directory(uvm_library->root));
            }
        }
        options.defines = sources.defines;
        options.default_timescale = sources.default_timescale;
        const auto language = sources.language == project::Language::verilog
            ? frontend::Language::Verilog2005
            : frontend::Language::SystemVerilog2017;
        std::vector<std::filesystem::path> files;
        files.reserve(sources.files.size());
        for (const auto& file : sources.files) {
            files.push_back(resolve(file));
        }
        // One root per compilation unit as the compile parses them (IEEE
        // 1800-2023 3.12.1): a file alone, or all files as one unit.
        if (sources.compilation_unit == "file") {
            for (const auto& file : files) {
                const auto result = frontend::preprocess_verilog_file(file, language, options);
                if (!result.ok()) {
                    return std::nullopt;
                }
                add_reference_tokens(result.lexed.tokens, false, references);
            }
        } else {
            const auto result = frontend::preprocess_verilog_compilation_unit(
                files, language, options);
            if (!result.ok()) {
                return std::nullopt;
            }
            add_reference_tokens(result.lexed.tokens, false, references);
        }
        return references;
    }

    // Verify mode (REPLAN R2): what a compile on the narrowed environment
    // publishes, objects and diagnostics, equals what the whole workspace
    // gives. Object ids and paths are allocated per transaction. An object's
    // own bytes (its fingerprint, and a dependency's fingerprint on an
    // object this compile writes) are not compared: they number records
    // over every unit the environment holds, so the whole workspace's bytes
    // also change with units the source never names (the narrowed bytes are
    // the whole compile's of a workspace holding only the named units).
    bool same_compile_outcome(const std::vector<workspace::ArtifactRecord>& narrowed,
        const std::vector<workspace::ArtifactRecord>& full,
        const diagnostic::Engine& narrowed_diagnostics,
        const diagnostic::Engine& full_diagnostics)
    {
        const auto unit_key = [](const workspace::OwnedUnit& owned) {
            return std::tuple { workspace::unit_identity(owned.unit),
                owned.source_key, owned.content_digest };
        };
        std::set<std::string> written;
        for (const auto& record : full) {
            for (const auto& owned : record.units) {
                written.insert(workspace::unit_identity(owned.unit));
            }
        }
        const auto dependency_key = [&](const workspace::UnitDependency& dependency) {
            auto identity = workspace::unit_identity(dependency.unit);
            const bool own = written.contains(identity);
            return std::tuple { dependency.library, std::move(identity),
                own ? std::string { } : dependency.fingerprint };
        };
        const auto same_record = [&](const workspace::ArtifactRecord& left,
                                     const workspace::ArtifactRecord& right) {
            if (left.kind != right.kind || left.sources != right.sources
                || left.bindings_digest != right.bindings_digest
                || left.units.size() != right.units.size()) {
                return false;
            }
            for (std::size_t index = 0; index < left.units.size(); ++index) {
                if (unit_key(left.units[index]) != unit_key(right.units[index])) {
                    return false;
                }
            }
            std::set<std::tuple<std::string, std::string, std::string>> left_dependencies;
            std::set<std::tuple<std::string, std::string, std::string>> right_dependencies;
            for (const auto& dependency : left.dependencies) {
                left_dependencies.insert(dependency_key(dependency));
            }
            for (const auto& dependency : right.dependencies) {
                right_dependencies.insert(dependency_key(dependency));
            }
            return left_dependencies == right_dependencies;
        };
        if (narrowed.size() != full.size()) {
            return false;
        }
        for (std::size_t index = 0; index < narrowed.size(); ++index) {
            if (!same_record(narrowed[index], full[index])) {
                return false;
            }
        }
        const auto& left = narrowed_diagnostics.diagnostics();
        const auto& right = full_diagnostics.diagnostics();
        if (left.size() != right.size()) {
            return false;
        }
        for (std::size_t index = 0; index < left.size(); ++index) {
            if (left[index].severity != right[index].severity
                || left[index].code != right[index].code
                || left[index].message != right[index].message) {
                return false;
            }
        }
        return true;
    }

    bool compatible_compile_unit(const library::UnitIndexEntry& unit,
        const project::SourceSet& sources)
    {
        if (sources.language == project::Language::vhdl) {
            // Every edition mixes (owner 11-23): units of this edition and
            // older ones are the compile's environment. A newer edition's
            // unit stays only available: a unit never depends on a user unit
            // of a newer edition (FSIM-FE-VHORDER-011). Four-digit years
            // order as text.
            return unit.language == "vhdl" && unit.standard <= sources.standard;
        }
        if (sources.language == project::Language::verilog
            || sources.language == project::Language::system_verilog) {
            return unit.language == "verilog" || unit.language == "systemverilog";
        }
        return false;
    }

    WorkspaceCatalogs compile_environment_catalogs(WorkspaceCatalogs catalogs,
        const project::SourceSet& sources, std::span<const std::string> replaced_sources,
        std::vector<CompiledUnitAvailability>& available_units)
    {
        // An object built on a unit that changed since, or that this compile
        // replaces, was compiled against another version of it (a package's
        // sequences copied from its source, IEEE 1800-2023 26.3): it is no
        // environment of the current one, and elaboration refuses it until
        // it is recompiled (FSIM-WS-002). A unit several objects own (copies
        // of one header's unit) is current while one owner it was compiled
        // against keeps it.
        // BD2 E1 R2: the replaced source keys as a set, and the (library,
        // fingerprint, unit identity) of every unit that keeps an
        // environment current, built once over the whole catalogs.
        const std::unordered_set<std::string_view> replaced_keys {
            replaced_sources.begin(), replaced_sources.end() };
        const auto provider_key = [](const std::string_view library,
                                      const std::string_view fingerprint,
                                      const std::string_view identity) {
            std::string key { library };
            key.push_back('\0');
            key.append(fingerprint);
            key.push_back('\0');
            key.append(identity);
            return key;
        };
        std::unordered_set<std::string> current_providers;
        for (const auto& catalog : catalogs) {
            for (const auto& provider : catalog.artifacts) {
                for (const auto& owned : provider.units) {
                    if (catalog.location.name != sources.library
                        || !replaced_keys.contains(owned.source_key)) {
                        current_providers.insert(provider_key(
                            catalog.location.name, provider.fingerprint,
                            workspace::unit_identity(owned.unit)));
                    }
                }
            }
        }
        const auto stale = [&](const workspace::ArtifactRecord& artifact) {
            return std::ranges::any_of(artifact.dependencies,
                [&](const workspace::UnitDependency& dependency) {
                    const bool is_stale = !current_providers.contains(
                        provider_key(dependency.library, dependency.fingerprint,
                            workspace::unit_identity(dependency.unit)));
                    return is_stale;
                });
        };
        // Judged on the whole catalogs, before any unit is left out.
        std::set<std::pair<std::string, std::string>> outdated_artifacts;
        for (const auto& catalog : catalogs) {
            for (const auto& artifact : catalog.artifacts) {
                if (artifact.kind == workspace::ArtifactKind::Hdl && stale(artifact)) {
                    outdated_artifacts.emplace(catalog.location.name, artifact.id);
                }
            }
        }
        for (auto& catalog : catalogs) {
            for (auto& artifact : catalog.artifacts) {
                if (artifact.kind != workspace::ArtifactKind::Hdl) {
                    continue;
                }
                const bool outdated
                    = outdated_artifacts.contains({ catalog.location.name, artifact.id });
                std::erase_if(artifact.units, [&](const auto& owned) {
                    if (catalog.location.name == sources.library
                        && replaced_keys.contains(owned.source_key)) {
                        return true;
                    }
                    if (compatible_compile_unit(owned.unit, sources)) {
                        return outdated;
                    }
                    if (owned.unit.language == "vhdl") {
                        available_units.push_back({ catalog.location.name, owned.unit });
                    }
                    return true;
                });
            }
            std::erase_if(catalog.artifacts, [](const auto& artifact) {
                return artifact.kind == workspace::ArtifactKind::Hdl && artifact.units.empty();
            });
        }
        return catalogs;
    }

    std::optional<std::string> source_key(const std::filesystem::path& path,
        const project::Config& config, diagnostic::Engine& diagnostics)
    {
        std::string error;
        auto result = workspace::source_identity(
            path.is_absolute() ? path : config.base_directory / path, error);
        if (!result) {
            workspace_error(diagnostics, std::move(error));
        }
        return result;
    }

    // BD2 E1 R2: the per-compile tables has_shared_compilation_state reads,
    // built once over the design (the design is not written meanwhile).
    struct SharedCompilationFacts {
        // Units owning a DPI export.
        std::unordered_set<std::uint32_t> export_units;
        // Scopes that are a class's own scope.
        std::unordered_set<std::uint32_t> class_scopes;
        // The candidate variable/net declarations of each unit, table order.
        std::unordered_map<std::uint32_t,
            std::vector<const semantic::sv::Declaration*>>
            declarations_by_unit;
    };

    SharedCompilationFacts shared_compilation_facts(
        const semantic::CompiledDesign& design)
    {
        SharedCompilationFacts facts;
        const auto& scopes = design.semantics.scopes();
        for (const auto& dpi : design.systemverilog_hir.dpi_declarations()) {
            if (dpi.direction == semantic::sv::DpiDirection::export_declaration
                && dpi.owner_scope.valid()
                && dpi.owner_scope.value() < scopes.size()) {
                facts.export_units.insert(
                    scopes[dpi.owner_scope.value()].unit.value());
            }
        }
        for (const auto& type : design.systemverilog_hir.classes()) {
            if (type.scope.valid()) {
                facts.class_scopes.insert(type.scope.value());
            }
        }
        for (const auto& declaration : design.systemverilog_hir.declarations()) {
            if (!declaration.scope.valid()
                || declaration.scope.value() >= scopes.size()
                || (declaration.form != semantic::sv::DeclarationForm::variable
                    && declaration.form != semantic::sv::DeclarationForm::net)
                || declaration.direction != semantic::sv::Direction::unknown) {
                continue;
            }
            facts.declarations_by_unit[
                scopes[declaration.scope.value()].unit.value()]
                .push_back(&declaration);
        }
        return facts;
    }

    // BD2 E2 shadow (verify only): the 2ca63ec8 has_shared_compilation_state
    // (scans of the DPI declarations, declarations and classes).
    bool shadow_has_shared_compilation_state(
        const semantic::CompiledDesign& design, const semantic::UnitId container)
    {
        const auto scopes = design.semantics.scopes();
        if (std::ranges::any_of(design.systemverilog_hir.dpi_declarations(),
                [&](const auto& dpi) {
                    return dpi.direction
                            == semantic::sv::DpiDirection::export_declaration
                        && dpi.owner_scope.valid()
                        && dpi.owner_scope.value() < scopes.size()
                        && scopes[dpi.owner_scope.value()].unit == container;
                })) {
            return true;
        }
        for (const auto& declaration : design.systemverilog_hir.declarations()) {
            if (!declaration.scope.valid()
                || declaration.scope.value() >= scopes.size()
                || scopes[declaration.scope.value()].unit != container
                || (declaration.form != semantic::sv::DeclarationForm::variable
                    && declaration.form != semantic::sv::DeclarationForm::net)
                || declaration.direction != semantic::sv::Direction::unknown) {
                continue;
            }
            bool shared = declaration.lifetime != semantic::sv::Lifetime::automatic;
            auto scope = std::optional<semantic::ScopeId> { declaration.scope };
            bool class_owned { false };
            for (std::size_t depth = 0; scope && depth < scopes.size(); ++depth) {
                if (!scope->valid() || scope->value() >= scopes.size()) {
                    break;
                }
                if (std::ranges::any_of(design.systemverilog_hir.classes(),
                        [&](const auto& type) { return type.scope == *scope; })) {
                    class_owned = true;
                    break;
                }
                scope = scopes[scope->value()].parent;
            }
            if (class_owned) {
                continue;
            }
            scope = declaration.scope;
            for (std::size_t depth = 0; scope && depth < scopes.size(); ++depth) {
                if (!scope->valid() || scope->value() >= scopes.size()) {
                    break;
                }
                const auto callable = std::ranges::find_if(
                    design.systemverilog_hir.declarations(), [&](const auto& candidate) {
                        return candidate.callable && candidate.nested_scope == scope;
                    });
                if (callable != design.systemverilog_hir.declarations().end()) {
                    if (declaration.name == callable->name
                        || std::ranges::find(callable->callable->formals, declaration.id)
                            != callable->callable->formals.end()
                        || (callable->callable->lifetime == semantic::sv::Lifetime::automatic
                            && declaration.lifetime != semantic::sv::Lifetime::static_lifetime)) {
                        shared = false;
                    }
                    break;
                }
                scope = scopes[scope->value()].parent;
            }
            if (shared) {
                return true;
            }
        }
        return false;
    }

    bool has_shared_compilation_state_indexed(
        const semantic::CompiledDesign& design,
        const SharedCompilationFacts& facts, const semantic::UnitId container)
    {
        const auto& scopes = design.semantics.scopes();
        // A DPI export is one C-linkage definition (IEEE 1800-2017 35.5.4):
        // its compilation unit stays in a single object.
        if (facts.export_units.contains(container.value())) {
            return true;
        }
        const auto candidates = facts.declarations_by_unit.find(container.value());
        if (candidates == facts.declarations_by_unit.end()) {
            return false;
        }
        for (const auto* const declaration_record : candidates->second) {
            const auto& declaration = *declaration_record;
            bool shared = declaration.lifetime != semantic::sv::Lifetime::automatic;
            auto scope = std::optional<semantic::ScopeId> { declaration.scope };
            bool class_owned { false };
            for (std::size_t depth = 0; scope && depth < scopes.size(); ++depth) {
                if (!scope->valid() || scope->value() >= scopes.size()) {
                    break;
                }
                if (facts.class_scopes.contains(scope->value())) {
                    class_owned = true;
                    break;
                }
                scope = scopes[scope->value()].parent;
            }
            if (class_owned) {
                continue;
            }
            scope = declaration.scope;
            for (std::size_t depth = 0; scope && depth < scopes.size(); ++depth) {
                if (!scope->valid() || scope->value() >= scopes.size()) {
                    break;
                }
                // The first callable (table order) whose nested scope this is.
                const auto callables
                    = design.systemverilog_callables_with_nested_scope(*scope);
                if (!callables.empty()) {
                    const auto* const callable
                        = design.systemverilog_hir.find_declaration(
                            callables.front());
                    // The return slot and formal arguments are invocation state.
                    // Retained static locals can carry state across invocations.
                    if (declaration.name == callable->name
                        || std::ranges::find(callable->callable->formals, declaration.id)
                            != callable->callable->formals.end()
                        || (callable->callable->lifetime == semantic::sv::Lifetime::automatic
                            && declaration.lifetime != semantic::sv::Lifetime::static_lifetime)) {
                        shared = false;
                    }
                    break;
                }
                scope = scopes[scope->value()].parent;
            }
            if (shared) {
                return true;
            }
        }
        return false;
    }

    bool has_shared_compilation_state(const semantic::CompiledDesign& design,
        const SharedCompilationFacts& facts, const semantic::UnitId container)
    {
        return semantic::checked_find(
            "application_workspace_compile.cpp:has_shared_compilation_state: "
            "shared compilation-unit state",
            [&] {
                return has_shared_compilation_state_indexed(
                    design, facts, container);
            },
            [&] {
                return shadow_has_shared_compilation_state(design, container);
            });
    }

    void append_source(CompiledObject& group, const std::string& source)
    {
        if (std::ranges::find(group.sources, source) == group.sources.end()) {
            group.sources.push_back(source);
        }
    }

    void merge_shared_compilation_objects(std::vector<CompiledObject>& groups)
    {
        CompiledObject combined;
        std::unordered_set<std::uint32_t> combined_units;
        for (auto& group : groups) {
            if (combined.source.empty()) {
                combined.source = group.source;
            }
            for (const auto id : group.units) {
                if (combined_units.insert(id.value()).second) {
                    combined.units.push_back(id);
                }
            }
            for (auto& identity : group.classes) {
                combined.classes.push_back(std::move(identity));
            }
            for (auto& identity : group.primitives) {
                combined.primitives.push_back(std::move(identity));
            }
            for (const auto& source : group.sources) {
                append_source(combined, source);
            }
            combined.unit_sources.insert(group.unit_sources.begin(), group.unit_sources.end());
        }
        groups.clear();
        groups.push_back(std::move(combined));
    }

    std::optional<std::vector<CompiledObject>> partition_objects(
        const CompilationWorkspace& checked, const project::Config& config,
        diagnostic::Engine& diagnostics)
    {
        std::vector<CompiledObject> result;
        std::vector<std::pair<semantic::UnitId, std::string>> containers;
        const auto& target_library = config.source_sets.front().library;
        const auto unit_entries = compiled_object_unit_entries(checked, target_library);
        // BD2 E1 R2: the first catalog entry of each unit id, built once.
        std::unordered_map<std::uint32_t, std::size_t> entry_of_unit;
        for (std::size_t position = 0; position < unit_entries.size(); ++position) {
            entry_of_unit.emplace(unit_entries[position].first.value(), position);
        }
        for (std::size_t index = 0; index < checked.source_units.size(); ++index) {
            const auto id = checked.source_units[index];
            auto source = source_key(checked.source_unit_paths[index], config, diagnostics);
            if (!source) {
                return std::nullopt;
            }
            const auto& unit = checked.semantics.units()[id.value()];
            if (unit.kind == semantic::UnitKind::systemverilog_compilation_unit) {
                containers.emplace_back(id, std::move(*source));
                continue;
            }
            const auto found_entry = entry_of_unit.find(id.value());
            if (found_entry == entry_of_unit.end()) {
                workspace_error(diagnostics, "compiled unit has no catalog identity: " + unit.name);
                return std::nullopt;
            }
            const auto entry = unit_entries.begin()
                + static_cast<std::ptrdiff_t>(found_entry->second);
            result.push_back({ *source, { id }, { }, { } });
            auto& group = result.back();
            append_source(group, *source);
            group.unit_sources.emplace(workspace::unit_identity(entry->second), *source);
        }
        // BD2 E1 R2: the first group holding each unit / each class identity,
        // kept current as groups are created and classes added below.
        std::unordered_map<std::uint32_t, std::size_t> group_of_unit;
        std::unordered_map<std::string, std::size_t> group_of_class;
        const auto note_first = [](auto& map, auto&& key, const std::size_t group) {
            const auto slot = map.emplace(std::forward<decltype(key)>(key), group);
            if (!slot.second && group < slot.first->second) {
                slot.first->second = group;
            }
        };
        for (std::size_t position = 0; position < result.size(); ++position) {
            for (const auto unit : result[position].units) {
                note_first(group_of_unit, unit.value(), position);
            }
            for (const auto& held : result[position].classes) {
                note_first(group_of_class, held, position);
            }
        }
        for (std::size_t index = 0; index < checked.source_class_identities.size(); ++index) {
            const auto& identity = checked.source_class_identities[index];
            const auto* declaration = find_compiled_class(checked,
                config.source_sets.front().library, identity);
            const auto* owner = declaration ? compiled_class_owner(checked, *declaration) : nullptr;
            auto source = source_key(checked.source_class_paths[index], config, diagnostics);
            if (!source || !owner) {
                if (!diagnostics.has_error()) {
                    workspace_error(diagnostics, "compiled class has no owning unit: " + identity);
                }
                return std::nullopt;
            }
            std::optional<std::size_t> found_group;
            if (owner->kind == semantic::sv::UnitKind::compilation_unit) {
                if (const auto held = group_of_class.find(declaration->enclosing_identity);
                    held != group_of_class.end()) {
                    found_group = held->second;
                }
            } else if (const auto held = group_of_unit.find(owner->id.value());
                held != group_of_unit.end()) {
                found_group = held->second;
            }
            if (!found_group) {
                result.push_back({ *source, { owner->id }, { }, { } });
                found_group = result.size() - 1U;
                note_first(group_of_unit, owner->id.value(), *found_group);
            }
            const auto group = result.begin()
                + static_cast<std::ptrdiff_t>(*found_group);
            const auto entry = compiled_class_metadata_entry(checked, *declaration, target_library);
            if (!entry) {
                workspace_error(diagnostics, "compiled class has no catalog identity: " + identity);
                return std::nullopt;
            }
            group->classes.push_back(identity);
            note_first(group_of_class, identity, *found_group);
            append_source(*group, *source);
            group->unit_sources.emplace(workspace::unit_identity(*entry), *source);
        }
        for (std::size_t index = 0; index < checked.source_udp_identities.size(); ++index) {
            auto source = source_key(checked.source_udp_paths[index], config, diagnostics);
            if (!source) {
                return std::nullopt;
            }
            result.push_back({ *source, { }, { },
                { checked.source_udp_identities[index] } });
            const auto& identity = checked.source_udp_identities[index];
            const auto* declaration = find_compiled_udp(checked, identity.library, identity.name);
            if (!declaration) {
                workspace_error(diagnostics, "compiled primitive has no catalog identity: " + identity.name);
                return std::nullopt;
            }
            const library::UnitIndexEntry entry {
                declaration->language == semantic::Language::verilog ? "verilog" : "systemverilog",
                "primitive", identity.name, { }, { }, { }, { }, { }, { }
            };
            auto& group = result.back();
            append_source(group, *source);
            group.unit_sources.emplace(workspace::unit_identity(entry), *source);
        }
        // A source-set compilation unit's $unit declarations belong to
        // every object of that unit; a root compiled as a unit of its own
        // has a compilation-unit identity of its own.
        // BD2 E1 R2: the compilation-unit identity of each SystemVerilog unit
        // (the first HIR record with the id), and per group the unit ids
        // and the non-empty identities of its units, kept current as units
        // are added.
        std::unordered_map<std::uint32_t, std::string_view> identity_of_unit;
        for (const auto& unit : checked.systemverilog_hir.units()) {
            identity_of_unit.emplace(
                unit.id.value(), std::string_view { unit.compilation_unit_identity });
        }
        const auto unit_identity = [&](const semantic::UnitId id) -> std::string_view {
            const auto found = identity_of_unit.find(id.value());
            const auto result = found == identity_of_unit.end()
                ? std::string_view { }
                : found->second;
            return result;
        };
        std::vector<std::unordered_set<std::uint32_t>> group_units(result.size());
        std::vector<std::unordered_set<std::string_view>> group_identities(
            result.size());
        const auto note_unit = [&](const std::size_t position,
                                   const semantic::UnitId unit) {
            group_units[position].insert(unit.value());
            if (const auto identity = unit_identity(unit); !identity.empty()) {
                group_identities[position].insert(identity);
            }
        };
        for (std::size_t position = 0; position < result.size(); ++position) {
            for (const auto unit : result[position].units) {
                note_unit(position, unit);
            }
        }
        for (std::size_t position = 0; position < result.size(); ++position) {
            auto& group = result[position];
            for (const auto& [id, source] : containers) {
                const auto same_unit = [&] {
                    const auto identity = unit_identity(id);
                    const bool result = !identity.empty()
                        && group_identities[position].contains(identity);
                    return result;
                };
                if ((source == group.source
                        || (config.source_sets.front().compilation_unit == "source-set"
                            && same_unit()))
                    && !group_units[position].contains(id.value())) {
                    group.units.push_back(id);
                    note_unit(position, id);
                    append_source(group, source);
                }
            }
        }
        if (result.size() > 1U) {
            const auto facts = shared_compilation_facts(checked);
            if (std::ranges::any_of(containers, [&](const auto& container) {
                    return has_shared_compilation_state(
                        checked, facts, container.first);
                })) {
                // Shared compilation-unit state must retain one owning declaration
                // set even when several named objects refer to it. The catalog still
                // records each object's source owner for transactional replacement.
                merge_shared_compilation_objects(result);
                std::unordered_set<std::uint32_t> front_units;
                for (const auto unit : result.front().units) {
                    front_units.insert(unit.value());
                }
                for (const auto& [id, source] : containers) {
                    if (front_units.insert(id.value()).second) {
                        result.front().units.push_back(id);
                    }
                    append_source(result.front(), source);
                }
            }
        }
        return result;
    }

    void replace_catalog_sources(workspace::LibraryCatalog& catalog,
        std::span<const std::string> sources,
        const std::vector<workspace::ArtifactRecord>& records)
    {
        // Re-analysis replaces a VHDL library unit even when another source
        // file defined it (IEEE 1076-2008 13.5); the secondary units of a
        // replaced primary unit are obsolete.
        const auto secondary = [](const library::UnitIndexEntry& unit) {
            return unit.kind == "architecture" || unit.kind == "package_body"
                || (unit.kind == "package" && !unit.primary_name.empty());
        };
        std::set<std::string> replaced_units;
        std::set<std::string> replaced_primaries;
        // BD2 E1 R2: the replaced source keys as a set.
        const std::unordered_set<std::string_view> replaced_source_keys {
            sources.begin(), sources.end() };
        const auto primary_identity = [](const library::UnitIndexEntry& unit) {
            auto primary = unit;
            primary.kind = "primary";
            // A configuration names its entity in primary_name but is itself a
            // primary unit.
            const bool own_name = unit.primary_name.empty()
                || (unit.kind != "architecture" && unit.kind != "package_body"
                    && unit.kind != "package");
            primary.name = own_name ? unit.name : unit.primary_name;
            primary.primary_name.clear();
            primary.architecture.clear();
            primary.name_form = own_name
                ? unit.name_form : unit.primary_name_form;
            primary.primary_name_form = library::VhdlIdentifierForm::unknown;
            return workspace::unit_identity(primary);
        };
        for (const auto& record : records) {
            for (const auto& owned : record.units) {
                if (owned.unit.language != "vhdl") {
                    continue;
                }
                replaced_units.insert(workspace::unit_identity(owned.unit));
                if (!secondary(owned.unit)) {
                    replaced_primaries.insert(primary_identity(owned.unit));
                }
            }
        }
        for (auto& artifact : catalog.artifacts) {
            if (artifact.kind != workspace::ArtifactKind::Hdl) {
                continue;
            }
            std::erase_if(artifact.units, [&](const auto& unit) {
                return replaced_source_keys.contains(unit.source_key)
                    || (unit.unit.language == "vhdl"
                        && (replaced_units.contains(workspace::unit_identity(unit.unit))
                            || (secondary(unit.unit)
                                && replaced_primaries.contains(primary_identity(unit.unit)))));
            });
        }
        std::erase_if(catalog.artifacts, [](const auto& artifact) {
            return artifact.kind == workspace::ArtifactKind::Hdl && artifact.units.empty();
        });
        catalog.artifacts.insert(catalog.artifacts.end(), records.begin(), records.end());
    }

    // The analysis rules of each newly analyzed architecture (IEEE 1076-2019
    // 9, 10, 11) and package (4.7, 4.8, 5) on the unit as analyzed: nothing is elaborated, and a rule
    // that needs a generic value or an actual is left to elaboration.
    // Diagnostics outside the analyzed files are not reported here.
    bool check_vhdl_analysis_rules(const CheckedProject& checked,
        std::span<const CompiledObject> groups, const project::SourceSet& sources,
        diagnostic::Engine& diagnostics)
    {
        std::set<std::uint64_t> analyzed;
        for (const auto& group : groups) {
            for (const auto& unit : group.units) {
                analyzed.insert(unit.value());
            }
        }
        std::set<std::string> files;
        for (const auto& file : sources.files) {
            files.insert(support::path_to_utf8(file.filename()));
        }
        bool clean = true;
        elaboration::VhdlAnalysisFacts analysis_facts;
        for (const auto& unit : checked.vhdl_hir.units()) {
            // Architectures, and the type declarations of packages and
            // package bodies (5.2, 5.3.2, 5.2.4.1).
            if ((unit.kind != semantic::vhdl::UnitKind::architecture
                    && unit.kind != semantic::vhdl::UnitKind::package)
                || !analyzed.contains(unit.id.value())) {
                continue;
            }
            for (const auto& input :
                elaboration::validate_vhdl_architecture_analysis(
                    checked, unit.id, &analysis_facts)) {
                const auto file = support::path_to_utf8(
                    std::filesystem::path { input.span.source_name.str() }.filename());
                if (!files.contains(file)) {
                    continue;
                }
                if (input.severity == elaboration::DiagnosticSeverity::warning) {
                    diagnostics.warning(input.code, input.message, span(input.span), input.origin);
                    continue;
                }
                diagnostics.error(input.code, input.message, span(input.span), input.origin);
                clean = false;
            }
        }
        return clean;
    }

    std::vector<std::string> supporting_libraries(const CheckedProject& checked)
    {
        std::vector<std::string> result;
        for (const auto& dependency : vhdl_package_dependencies(checked)) {
            // A package of the precompiled standard libraries is a mapped
            // library's unit: an object carries it only as the context its
            // own units need, as for any other library.
            if (is_standard_library_package_revision(dependency.revision)) {
                continue;
            }
            const auto library = dependency.package.substr(0, dependency.package.find('.'));
            if (std::ranges::find(result, library) == result.end()) {
                result.push_back(library);
            }
        }
        return result;
    }

} // namespace

std::optional<std::vector<WorkspaceCompiledObject>> partition_workspace_objects(
    const CompilationWorkspace& checked, const project::Config& config,
    diagnostic::Engine& diagnostics)
{
    return partition_objects(checked, config, diagnostics);
}

static int workspace_compile(const cli::Invocation& invocation, const project::Config& config,
    diagnostic::Engine& diagnostics, std::ostream& output,
    const std::optional<frontend::VhdlStandard> bootstrap_standard,
    const bool uvm_library_build = false,
    const CompileReferences* references = nullptr,
    std::vector<workspace::ArtifactRecord>* published_records = nullptr,
    const bool commit = true)
{
    // FSIM_PROFILE_PHASES: the compile's stages (R9 step 0); check_project_pass
    // splits compile_check further.
    const application_detail::ScopedPhaseProfile whole { "workspace_compile" };
    std::optional<application_detail::ScopedPhaseProfile> stage;
    // The paths this compile reads and writes resolve once each (C4).
    const PathResolutionScope path_resolution;
    // Each selected object's metadata is read once (plan B2).
    const artifact::ObjectReadScope object_reads;
    // Workspace objects and libraries are checksummed compiled HIR; the new
    // object's state is still checked when it is serialized.
    const semantic::TrustedCompiledHirLoad trusted_objects;
    // Environment objects built on a unit this compile analyzes again are
    // obsolete and leave the library with this transaction (IEEE 1076-2019
    // 13.5); the compile's own links resolve them again meanwhile.
    const semantic::VhdlObsoleteUnitsLeftUnstamped obsolete_environment_units;
    if (config.source_sets.size() != 1) {
        workspace_error(diagnostics, "compile requires one source language per invocation");
        return 1;
    }
    const auto& sources = config.source_sets.front();
    // `--preprocess-only` stops after the Verilog preprocessor (IEEE
    // 1800-2017 22), reporting its diagnostics without parsing.
    if (invocation.preprocess_only
        && (sources.language == project::Language::verilog
            || sources.language == project::Language::system_verilog)) {
        frontend::PreprocessorOptions options;
        options.include_directories = sources.include_directories;
        if (const auto uvm_library = uvm_library_request(config);
            uvm_library && !uvm_library->root.empty()) {
            options.include_directories.push_back(
                uvm_library_include_directory(uvm_library->root));
        }
        options.defines = sources.defines;
        options.default_timescale = sources.default_timescale;
        const auto result = frontend::preprocess_verilog_compilation_unit(
            sources.files,
            sources.language == project::Language::verilog
                ? frontend::Language::Verilog2005
                : frontend::Language::SystemVerilog2017,
            options);
        for (const auto& diagnostic : result.lexed.diagnostics) {
            if (diagnostic.severity == frontend::DiagnosticSeverity::Error) {
                diagnostics.error(diagnostic.code, diagnostic.message, {},
                    diagnostic.origin);
            }
        }
        return result.ok() ? 0 : 1;
    }
    const auto store = bootstrap_standard || uvm_library_build
        ? workspace::Store(config.base_directory, workspace::StandardLibraryStore { })
        : workspace::Store(config.base_directory);
    std::string error;
    stage.reset();
    stage.emplace("compile_catalogs");
    auto transaction = store.begin_library(sources.library, error);
    if (!transaction) {
        workspace_error(diagnostics, std::move(error));
        return 1;
    }
    std::vector<std::string> replaced_sources;
    for (const auto& source : sources.files) {
        auto key = source_key(source, config, diagnostics);
        if (!key) {
            return 1;
        }
        replaced_sources.push_back(std::move(*key));
        if (invocation.verbosity != cli::Verbosity::quiet) {
            output << "compiling " << project::to_string(sources.language) << " source "
                   << support::path_to_utf8(source) << " into library '"
                   << sources.library << "'\n";
        }
    }
    // A VHDL compile reads only the catalogs its sources can name (deep
    // dive F11); the verify-mode full-environment compile reads all.
    auto catalogs = workspace_catalogs(store, &transaction->catalog(), diagnostics,
        references != nullptr && references->libraries_by_name
            ? &references->names : nullptr);
    if (!catalogs) {
        return 1;
    }
    for (const auto& artifact : transaction->catalog().artifacts) {
        if (artifact.kind != workspace::ArtifactKind::Hdl || artifact.sources.size() <= 1) {
            continue;
        }
        const auto supplied = [&](const std::string& source) {
            return std::ranges::find(replaced_sources, source) != replaced_sources.end();
        };
        if (std::ranges::any_of(artifact.sources, supplied)
            && !std::ranges::all_of(artifact.sources, supplied)) {
            workspace_error(diagnostics, "object '" + artifact.id
                + "' shares compilation-unit state; recompile all of its source files together");
            return 1;
        }
    }
    // An object written by an older fsim cannot be decoded. It is left out
    // of the environment (its units too) and is rebuilt when its own sources
    // are recompiled. Outdated objects are looked for only after a failed
    // load, so a current workspace reads no payload twice.
    // The precompiled UVM library the source set's release maps (owner
    // D2-Q9): its catalog joins the workspace's, so objects compiled against
    // it are current; its objects join the environment only when a source
    // names one of its packages or an environment object depends on it.
    // The library's catalog is read only when it joins: when an
    // environment object depends on it now, or when the check finds a
    // source naming one of its packages (the loop below).
    auto uvm_library = bootstrap_standard || uvm_library_build
        ? std::nullopt : uvm_library_request(config);
    bool load_uvm = false;
    const bool join_uvm_catalog = uvm_library && !uvm_library->root.empty()
        && std::ranges::none_of(*catalogs, [](const workspace::LibraryCatalog& catalog) {
               return catalog.location.name == uvm_library_name;
           });
    const auto read_uvm_catalog = [&]() {
        std::string uvm_error;
        auto catalog = uvm_library_catalog(uvm_library->root, uvm_error);
        if (!catalog) {
            workspace_error(diagnostics, std::move(uvm_error));
            return false;
        }
        catalogs->push_back(std::move(*catalog));
        return true;
    };
    if (join_uvm_catalog) {
        load_uvm = std::ranges::any_of(*catalogs, [](const workspace::LibraryCatalog& other) {
            return std::ranges::any_of(other.artifacts, [](const workspace::ArtifactRecord& artifact) {
                return std::ranges::any_of(artifact.dependencies,
                    [](const workspace::UnitDependency& dependency) {
                        return dependency.library == uvm_library_name;
                    });
            });
        });
        if (load_uvm && !read_uvm_catalog()) {
            return 1;
        }
    } else {
        append_dependent_uvm_library_catalog(*catalogs);
        load_uvm = !uvm_library;
    }
    std::vector<OutdatedObject> outdated;
    std::vector<CompiledUnitAvailability> available_units;
    std::vector<WorkspaceObjectSelection> objects;
    std::optional<CompilationWorkspace> imported;
    const auto report_skipped = [&] {
        for (const auto& object : outdated) {
            report_outdated_object(diagnostics, object, true);
        }
    };
    std::optional<CompilationWorkspace> checked_workspace;
    for (;;) {
    stage.reset();
    stage.emplace("compile_environment");
    outdated.clear();
    imported.reset();
    for (;;) {
        diagnostic::Engine attempt;
        available_units.clear();
        auto imported_catalogs = compile_environment_catalogs(*catalogs, sources,
            replaced_sources, available_units);
        if (!load_uvm) {
            std::erase_if(imported_catalogs, [](const workspace::LibraryCatalog& catalog) {
                return catalog.location.name == uvm_library_name;
            });
        }
        if (references != nullptr) {
            narrow_to_referenced_objects(imported_catalogs, *references, sources.library);
        }
        objects = workspace_object_selections(store, imported_catalogs, sources.library,
            replaced_sources, attempt);
        if (!attempt.has_error()) {
            imported = load_workspace_objects(
                objects, attempt, false, config.base_directory);
        }
        if (imported && !attempt.has_error()) {
            for (const auto& diagnostic : attempt.diagnostics()) {
                diagnostics.report(diagnostic);
            }
            break;
        }
        imported.reset();
        auto found = find_outdated_objects(store, imported_catalogs);
        if (found.empty()) {
            for (const auto& diagnostic : attempt.diagnostics()) {
                diagnostics.report(diagnostic);
            }
            break;
        }
        for (auto& object : found) {
            for (auto& catalog : *catalogs) {
                if (catalog.location.name == object.library) {
                    std::erase_if(catalog.artifacts, [&](const auto& artifact) {
                        return artifact.id == object.id;
                    });
                }
            }
            if (invocation.verbosity == cli::Verbosity::verbose) {
                output << "  skipping outdated object " << object.path.filename().string()
                       << " (" << object.reason << ")\n";
            }
            outdated.push_back(std::move(object));
        }
    }
    if (!imported) {
        report_skipped();
        return 1;
    }
    if (invocation.verbosity == cli::Verbosity::verbose) {
        output << "  compiled environment: " << objects.size() << " object(s), "
               << catalogs->size() << " library/libraries\n"
               << "  standard: " << sources.standard << '\n';
    }
    if (uvm_library) {
        uvm_library->loaded = load_uvm;
        uvm_library->needed = false;
    }
    stage.reset();
    stage.emplace("compile_check");
    if (uvm_library && !load_uvm) {
        // A pass that ends because a source names the library reports
        // nothing; any other result's diagnostics are the compile's.
        diagnostic::Engine pass;
        checked_workspace = check_project_for_object(config, pass, &*imported,
            available_units, bootstrap_standard, &*uvm_library);
        if (uvm_library->needed) {
            load_uvm = true;
            if (join_uvm_catalog && !read_uvm_catalog()) {
                return 1;
            }
            continue;
        }
        for (const auto& diagnostic : pass.diagnostics()) {
            diagnostics.report(diagnostic);
        }
    } else {
        checked_workspace = check_project_for_object(config, diagnostics, &*imported,
            available_units, bootstrap_standard,
            uvm_library ? &*uvm_library : nullptr);
    }
    break;
    }
    if (!checked_workspace) {
        // A unit only a skipped object provides is reported as missing.
        report_skipped();
        return 1;
    }
    stage.reset();
    stage.emplace("compile_partition");
    auto groups = partition_workspace_objects(*checked_workspace, config, diagnostics);
    if (!groups) {
        return 1;
    }
    auto checked = release_compiled_project(std::move(*checked_workspace));
    checked_workspace.reset();
    if (invocation.dpi_header) {
        auto header = support::native_fs::open_ofstream(
            *invocation.dpi_header, std::ios::binary);
        header << elaboration::systemverilog_dpi_header(
            checked.systemverilog_hir);
        if (!header) {
            workspace_error(diagnostics, "cannot write DPI header '"
                    + fsim::support::path_to_utf8(*invocation.dpi_header) + "'");
            return 1;
        }
    }
    const auto supporting = supporting_libraries(checked);
    std::vector<semantic::CompiledObjectSelection> selections;
    selections.reserve(groups->size());
    for (const auto& group : *groups) {
        selections.push_back({ group.units, group.classes, group.primitives });
    }
    // The source keys of each checked root and its includes, which own
    // the units of the groups.
    std::vector<std::vector<std::string>> source_keys;
    source_keys.reserve(checked.hdl_sources.size());
    for (const auto& source : checked.hdl_sources) {
        auto& keys = source_keys.emplace_back();
        const auto add_key = [&](const std::filesystem::path& path) {
            auto key = source_key(path, config, diagnostics);
            if (key) {
                keys.push_back(std::move(*key));
            }
            return key.has_value();
        };
        if (!add_key(source.path)) {
            return 1;
        }
        for (const auto& dependency : source.dependencies) {
            if (!add_key(dependency.path)) {
                return 1;
            }
        }
    }
    // The project bindings name analysis was given (fsim::bind), recorded
    // with each object whose analysis read them (FSIM-WS-004 at elaborate).
    const auto bindings_digest = workspace_bindings_digest(config.bindings);
    std::vector<bool> reads_bindings;
    reads_bindings.reserve(groups->size());
    for (const auto& group : *groups) {
        reads_bindings.push_back(vhdl_units_read_bindings(checked, group.units));
    }
    std::vector<workspace::ArtifactRecord> records;
    records.reserve(groups->size());
    // The checked project's cache source mappings, the same for every
    // object of this compile (R9: computed once, not per object).
    stage.reset();
    stage.emplace("compile_publish");
    // Each source is re-read and its references made once (deep dive F8).
    PublishSourceMemo source_memo;
    const auto provenance_mappings = compiled_cache_source_mappings(
        checked, config.base_directory, diagnostics);
    if (!provenance_mappings) {
        return 1;
    }
    // Each object is published before the next is projected, so only one
    // projection is held beside the checked design.
    const auto published = semantic::extract_compiled_object_set(checked, selections, supporting,
        [&](const std::size_t group_index, semantic::CompiledLinkResult projection) {
        const auto& group = (*groups)[group_index];
        if (!projection.ok()) {
            workspace_error(diagnostics, "cannot select compiled object: " + projection.error);
            return false;
        }
        auto record = transaction->allocate_artifact(workspace::ArtifactKind::Hdl, error);
        if (!record) {
            workspace_error(diagnostics, std::move(error));
            return false;
        }
        const auto path = transaction->artifact_path(*record);
        // The object records the roots of the compilation units its units
        // were parsed in, so a file compiled with independent files records
        // what it records when compiled alone.
        std::set<std::string> units;
        std::vector<std::filesystem::path> roots;
        // BD2 E1 R2: the group's sources as a set (once per object).
        const std::unordered_set<std::string_view> group_sources {
            group.sources.begin(), group.sources.end() };
        for (std::size_t index = 0; index < checked.hdl_sources.size(); ++index) {
            if (std::ranges::any_of(source_keys[index], [&](const auto& key) {
                    return group_sources.contains(key);
                })) {
                units.insert(checked.hdl_sources[index].compilation_unit_digest);
            }
        }
        for (const auto& source : checked.hdl_sources) {
            if (units.contains(source.compilation_unit_digest)) {
                roots.push_back(source.path);
            }
        }
        const auto digests = compiled_unit_content_digests(
            *projection.design, sources.library);
        if (!publish_workspace_object(config, checked, std::move(*projection.design),
                path, diagnostics, &roots, &*provenance_mappings, &source_memo)) {
            return false;
        }
        const auto metadata = artifact::load_object_metadata(path, diagnostics);
        if (!metadata) {
            return false;
        }
        record->sources = group.sources;
        record->fingerprint = metadata->compilation_digest;
        if (reads_bindings[group_index]) {
            record->bindings_digest = bindings_digest;
        }
        for (const auto& unit : metadata->units) {
            const auto owner = group.unit_sources.find(workspace::unit_identity(unit));
            if (owner == group.unit_sources.end()) {
                workspace_error(diagnostics, "compiled object lost source ownership for '"
                    + unit.name + "'");
                return false;
            }
            const auto digest = digests.find(
                compiled_unit_metadata_key(unit, sources.library));
            record->units.push_back({ unit, owner->second,
                digest == digests.end() ? 0U : digest->second });
        }
        records.push_back(std::move(*record));
        return true;
    });
    if (!published) {
        return 1;
    }
    if (sources.language == project::Language::vhdl
        && !check_vhdl_analysis_rules(checked, *groups, sources, diagnostics)) {
        return 1;
    }
    stage.reset();
    stage.emplace("compile_commit");
    auto& target = catalogs->front();
    replace_catalog_sources(target, replaced_sources, records);
    for (std::size_t index = 0; index < records.size(); ++index) {
        records[index].dependencies = workspace_dependencies(checked,
            (*groups)[index].units, *catalogs);
        // BD2 E1 R2: the record's own unit identities, built once per record.
        std::unordered_set<std::string> own_identities;
        for (const auto& unit : records[index].units) {
            own_identities.insert(workspace::unit_identity(unit.unit));
        }
        std::erase_if(records[index].dependencies, [&](const auto& dependency) {
            const bool own = dependency.library == sources.library
                && own_identities.contains(
                    workspace::unit_identity(dependency.unit));
            return own;
        });
    }
    if (published_records != nullptr) {
        *published_records = records;
    }
    if (!commit) {
        return 0;
    }
    const auto count = records.size();
    std::vector<library::UnitIndexEntry> published_units;
    for (const auto& record : records) {
        for (const auto& owned : record.units)
            published_units.push_back(owned.unit);
    }
    if (!transaction->commit(std::move(records), replaced_sources, error)) {
        workspace_error(diagnostics, std::move(error));
        return 1;
    }
    if (invocation.verbosity == cli::Verbosity::verbose) {
        // Artifacts are named when the transaction commits.
        for (const auto& unit : published_units) {
            const auto identity = workspace::unit_identity(unit);
            for (const auto& artifact : transaction->catalog().artifacts) {
                if (std::ranges::any_of(artifact.units, [&](const auto& owned) {
                        return workspace::unit_identity(owned.unit) == identity;
                    })) {
                    output << "  " << unit.kind << ' ' << sources.library << '.' << unit.name
                           << " -> " << support::path_to_utf8(artifact.path) << '\n';
                    break;
                }
            }
        }
    }
    if (invocation.verbosity != cli::Verbosity::quiet) {
        output << "compiled " << count << " object(s) into library '" << sources.library << "'\n";
    }
    return 0;
}

int handle_workspace_compile(const cli::Invocation& invocation, const project::Config& config,
    diagnostic::Engine& diagnostics, std::ostream& output, std::ostream&)
{
    // REPLAN R2: the environment is the objects the sources can name and
    // their dependencies, not the whole workspace. A compile that fails so
    // narrowed (its transaction leaves nothing) runs again on the whole
    // workspace, whose diagnostics are the compile's.
    if (!invocation.preprocess_only && !invocation.dpi_header) {
        if (const auto references = compile_references(config);
            references && semantic::lookup_verify_enabled()) {
            // Verify mode: the narrowed compile publishes nothing; the
            // whole workspace's compile is the result, and a narrowed one
            // that succeeds must have published the same.
            diagnostic::Engine narrowed;
            std::ostringstream narrowed_output;
            std::vector<workspace::ArtifactRecord> narrowed_records;
            const auto narrowed_status = [&] {
                // Its trace records are dropped: the whole compile's are
                // the result's.
                const support::TraceCapture dropped;
                return workspace_compile(invocation, config, narrowed,
                    narrowed_output, std::nullopt, false, &*references,
                    &narrowed_records, false);
            }();
            diagnostic::Engine full;
            std::ostringstream full_output;
            std::vector<workspace::ArtifactRecord> full_records;
            const auto status = workspace_compile(invocation, config, full,
                full_output, std::nullopt, false, nullptr, &full_records, true);
            if (narrowed_status == 0 && !narrowed.has_error()
                && !same_compile_outcome(narrowed_records, full_records,
                    narrowed, full)) {
                semantic::lookup_mismatch("compile narrowed environment");
            }
            for (const auto& diagnostic : full.diagnostics()) {
                diagnostics.report(diagnostic);
            }
            output << full_output.str();
            return status;
        } else if (references) {
            diagnostic::Engine narrowed;
            std::ostringstream narrowed_output;
            // Its trace records go out only with its result (a failed
            // narrowed compile is rerun on the whole workspace).
            support::TraceCapture traces;
            if (workspace_compile(invocation, config, narrowed, narrowed_output,
                    std::nullopt, false, &*references) == 0
                && !narrowed.has_error()) {
                traces.commit();
                for (const auto& diagnostic : narrowed.diagnostics()) {
                    diagnostics.report(diagnostic);
                }
                output << narrowed_output.str();
                return 0;
            }
        }
    }
    return workspace_compile(invocation, config, diagnostics, output, std::nullopt);
}

int compile_standard_library(const cli::Invocation& invocation, const project::Config& config,
    diagnostic::Engine& diagnostics, std::ostream& output, std::ostream&,
    const frontend::VhdlStandard standard)
{
    return workspace_compile(invocation, config, diagnostics, output, standard);
}

int compile_uvm_library(const cli::Invocation& invocation, const project::Config& config,
    diagnostic::Engine& diagnostics, std::ostream& output, std::ostream&)
{
    return workspace_compile(invocation, config, diagnostics, output, std::nullopt, true);
}

} // namespace fsim::app::application_detail
