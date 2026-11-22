// SPDX-License-Identifier: Apache-2.0
#include "application_workspace_selection.hpp"

#include "fsim/artifact/object.hpp"
#include "fsim/systemc/incremental.hpp"

#include <algorithm>
#include <array>
#include <cstdint>
#include <ranges>
#include <set>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace fsim::app::application_detail {
namespace {

    std::string normalized_library(std::string_view library)
    {
        return std::string { library.empty() ? std::string_view { "work" } : library };
    }

    struct Target {
        std::string language;
        std::string library;
        std::string name;
        std::string architecture;
        library::VhdlIdentifierForm name_form {
            library::VhdlIdentifierForm::unknown
        };
        library::VhdlIdentifierForm architecture_form {
            library::VhdlIdentifierForm::unknown
        };
    };

    Target parse_target(std::string_view text)
    {
        Target result;
        const auto colon = text.find(':');
        if (colon != std::string_view::npos
            && (colon + 1 == text.size() || text[colon + 1] != ':')) {
            const auto language = text.substr(0, colon);
            if (language == "sv" || language == "systemverilog" || language == "verilog"
                || language == "vhdl" || language == "systemc") {
                result.language = language == "sv" ? "systemverilog" : language;
                text.remove_prefix(colon + 1);
            }
        }
        support::VhdlTargetSpelling spelling;
        if (support::split_vhdl_target(text, spelling)) {
            if (spelling.has_architecture) {
                result.architecture
                    = support::decode_vhdl_identifier(spelling.architecture);
                result.architecture_form = vhdl_identifier_form(
                    support::is_extended_vhdl_identifier(
                        spelling.architecture));
            }
            if (spelling.has_library) {
                result.library
                    = support::decode_vhdl_identifier(spelling.library);
            }
            text = spelling.unit;
        } else if (const auto dot = text.find('.');
            dot != std::string_view::npos && dot < text.find('\\')) {
            // A Verilog escaped identifier (`\$I178`) has no closing
            // backslash; only a library prefix before it is split off.
            result.library
                = support::decode_vhdl_identifier(text.substr(0U, dot));
            text.remove_prefix(dot + 1U);
        }
        const bool name_extended = support::is_extended_vhdl_identifier(text);
        result.name = result.language == "vhdl" || name_extended
            ? support::decode_vhdl_identifier(text) : std::string { text };
        result.name_form = vhdl_identifier_form(name_extended);
        return result;
    }

    bool hierarchy_unit(const library::UnitIndexEntry& unit)
    {
        return unit.kind == "module" || unit.kind == "entity" || unit.kind == "interface"
            || unit.kind == "program" || unit.kind == "configuration";
    }

    struct RecordLocation {
        std::size_t library;
        std::size_t artifact;
    };

    // A unit of the catalogs: the record and the position among its units.
    struct UnitRef {
        std::size_t record;
        std::size_t unit;
    };

    // The (owner unit, source) of every instance of a design, whether
    // `instance_reference` asks about a reference of that owner and source.
    using InstanceSources = std::unordered_set<std::uint64_t>;

    std::uint64_t instance_source_key(
        const semantic::UnitId owner, const semantic::SourceSpanId source)
    {
        return (static_cast<std::uint64_t>(owner.value()) << 32U)
            | static_cast<std::uint64_t>(source.value());
    }

    class Selector {
    public:
        Selector(const project::Config& config, const workspace::Store& store,
            const WorkspaceCatalogs& catalogs, diagnostic::Engine& diagnostics)
            : config_(config)
            , store_(store)
            , catalogs_(catalogs)
            , diagnostics_(diagnostics)
        {
            for (std::size_t library = 0; library < catalogs.size(); ++library) {
                for (std::size_t artifact = 0; artifact < catalogs[library].artifacts.size(); ++artifact) {
                    records_.push_back({ library, artifact });
                }
            }
            selected_.resize(records_.size());
            build_indexes();
        }

        std::optional<WorkspaceDesignSelection> run()
        {
            for (const auto& top : config_.project.tops) {
                root_libraries_.insert(parse_target(top.target).library);
            }
            for (const auto& top : config_.project.tops) {
                if (use_exported(parse_target(top.target).library)) {
                    continue;
                }
                if (!select_target(parse_target(top.target), { })) {
                    workspace_error(diagnostics_, "selected top-level was not found: " + top.target);
                    return std::nullopt;
                }
            }
            for (const auto& binding : config_.bindings) {
                if (!binding.target) {
                    continue;
                }
                use_exported(parse_target(*binding.target).library);
                for (const auto& library : root_libraries_) {
                    select_target(parse_target(*binding.target), library);
                }
            }
            std::size_t scanned { };
            const auto drain = [&] {
                for (; scanned < pending_.size(); ++scanned) {
                    const auto record = pending_[scanned];
                    select_dependencies(record);
                    if (stale_dependency_) {
                        continue;
                    }
                    if (!scan_record(record)) {
                        return false;
                    }
                }
                return true;
            };
            if (!drain()) {
                return std::nullopt;
            }
            // SystemC source names the HDL units it instantiates
            // (fsim::systemc::hdl_module) only when its factories run, so a
            // design with SystemC also takes the design units of the
            // workspace's own libraries.
            const bool systemc = std::ranges::any_of(
                std::views::iota(std::size_t { }, records_.size()),
                [&](const std::size_t index) {
                    return selected_[index]
                        && artifact(index).kind
                            == workspace::ArtifactKind::SystemCPlugin;
                });
            if (systemc) {
                for (std::size_t index = 0; index < records_.size(); ++index) {
                    if (!location(index).mapped
                        && artifact(index).kind == workspace::ArtifactKind::Hdl
                        && std::ranges::any_of(artifact(index).units,
                            [&](const auto& owned) {
                                return hierarchy_unit(owned.unit)
                                    || owned.unit.kind == "architecture";
                            })) {
                        select_record(index);
                    }
                }
                if (!drain()) {
                    return std::nullopt;
                }
            }
            return finish();
        }

    private:
        const workspace::ArtifactRecord& artifact(std::size_t index) const
        {
            const auto position = records_[index];
            return catalogs_[position.library].artifacts[position.artifact];
        }

        const workspace::LibraryLocation& location(std::size_t index) const
        {
            return catalogs_[records_[index].library].location;
        }

        // BD2 E1 R2: the catalogs never change while a design is selected, so
        // every record scan is answered from tables built once here. Name
        // tables are keyed by the ASCII-lowercased name, a superset of every
        // name comparison used below (callers apply the old predicate);
        // records and units stay in (record, unit) table order.
        void build_indexes()
        {
            const auto push_record = [](std::vector<std::size_t>& records,
                                         const std::size_t index) {
                if (records.empty() || records.back() != index) {
                    records.push_back(index);
                }
            };
            for (std::size_t index = 0; index < records_.size(); ++index) {
                const auto& library = location(index).name;
                const auto& units = artifact(index).units;
                for (std::size_t position = 0; position < units.size(); ++position) {
                    const auto& unit = units[position].unit;
                    units_by_name_[support::ascii_lower(unit.name)].push_back(
                        { index, position });
                    units_by_primary_name_[support::ascii_lower(unit.primary_name)]
                        .push_back({ index, position });
                    if (unit.kind == "bind") {
                        push_record(bind_records_[library], index);
                    }
                    if (hierarchy_unit(unit)) {
                        push_record(hierarchy_records_[library], index);
                    }
                    if (compilation_unit_class(unit)) {
                        push_record(compilation_unit_class_records_[
                                        library + '\0' + unit.primary_name],
                            index);
                    }
                    if (unit.language == "systemverilog" && unit.kind == "class") {
                        // Every "::" in the name begins a suffix a class
                        // reference may name (`unit.name.ends_with("::" + n)`).
                        for (auto at = unit.name.find("::");
                            at != std::string::npos;
                            at = unit.name.find("::", at + 1U)) {
                            class_name_suffixes_[unit.name.substr(at)].push_back(
                                { index, position });
                        }
                    }
                    push_record(dependency_providers_[
                                    library + '\0' + workspace::unit_identity(unit)],
                        index);
                }
            }
        }

        const std::vector<UnitRef>& units_named(const std::string_view name) const
        {
            const auto found = units_by_name_.find(support::ascii_lower(name));
            return found == units_by_name_.end() ? no_units_ : found->second;
        }

        const std::vector<std::size_t>& records_of(
            const std::unordered_map<std::string, std::vector<std::size_t>>& table,
            const std::string& key) const
        {
            const auto found = table.find(key);
            return found == table.end() ? no_records_ : found->second;
        }

        // BD2 E2 shadow (verify only): the records the 2ca63ec8 loop over
        // every record selected (those satisfying `old_predicate`, in record
        // order) equal the indexed list.
        template <class Predicate>
        void shadow_record_list(const std::vector<std::size_t>& indexed,
            Predicate&& old_predicate, const char* site) const
        {
            std::vector<std::size_t> old_list;
            for (std::size_t index = 0; index < records_.size(); ++index) {
                if (old_predicate(index)) {
                    old_list.push_back(index);
                }
            }
            if (old_list != indexed) {
                semantic::detail::lookup_shadow_mismatch(site);
            }
        }

        // BD2 E2 shadow (verify only): the 2ca63ec8 loops walked every unit
        // of every record. The indexed loops walk `candidates` (table order)
        // and apply the old predicate to them, so they equal the old loops
        // when `candidates` is in (record, unit) order and every unit
        // satisfying a necessary condition of the old predicate
        // (`necessary`) is listed.
        template <class Necessary>
        void shadow_candidate_units(const std::vector<UnitRef>& candidates,
            Necessary&& necessary, const char* site) const
        {
            std::size_t cursor = 0;
            for (std::size_t index = 0; index < records_.size(); ++index) {
                const auto& units = artifact(index).units;
                for (std::size_t position = 0; position < units.size();
                    ++position) {
                    if (cursor < candidates.size()
                        && candidates[cursor].record == index
                        && candidates[cursor].unit == position) {
                        ++cursor;
                        continue;
                    }
                    if (necessary(index, units[position].unit)) {
                        semantic::detail::lookup_shadow_mismatch(site);
                    }
                }
            }
            if (cursor != candidates.size()) {
                semantic::detail::lookup_shadow_mismatch(site);
            }
        }

        void select_record(std::size_t index)
        {
            if (selected_[index]) {
                return;
            }
            selected_[index] = true;
            pending_.push_back(index);
            const auto& library = location(index).name;
            if (involved_libraries_.insert(library).second) {
                if (semantic::detail::verify_lookup_shadow()) {
                    shadow_record_list(records_of(bind_records_, library),
                        [&](const std::size_t candidate) {
                            return location(candidate).name == library
                                && std::ranges::any_of(
                                    artifact(candidate).units,
                                    [](const auto& owned) {
                                        return owned.unit.kind == "bind";
                                    });
                        },
                        "application_workspace_selection.cpp:select_record: "
                        "bind records of a library");
                }
                for (const auto candidate : records_of(bind_records_, library)) {
                    select_record(candidate);
                }
            }
        }

        // A class declared in a compilation unit's $unit scope, whose
        // canonical identity names that scope (`<library>::$unit@<unit>::`).
        static bool compilation_unit_class(const library::UnitIndexEntry& unit)
        {
            return unit.language == "systemverilog" && unit.kind == "class"
                && !unit.primary_name.empty()
                && unit.name.find("::$unit@" + unit.primary_name + "::")
                    != std::string::npos;
        }

        void select_compilation_unit_classes(
            std::string_view library, std::string_view compilation_unit)
        {
            if (semantic::detail::verify_lookup_shadow()) {
                shadow_record_list(
                    records_of(compilation_unit_class_records_,
                        std::string { library } + '\0'
                            + std::string { compilation_unit }),
                    [&](const std::size_t index) {
                        return location(index).name == library
                            && std::ranges::any_of(artifact(index).units,
                                [&](const auto& owned) {
                                    return owned.unit.primary_name
                                            == compilation_unit
                                        && compilation_unit_class(owned.unit);
                                });
                    },
                    "application_workspace_selection.cpp:"
                    "select_compilation_unit_classes: class records of a "
                    "compilation unit");
            }
            for (const auto index : records_of(compilation_unit_class_records_,
                     std::string { library } + '\0' + std::string { compilation_unit })) {
                if (!selected_[index]) {
                    select_record(index);
                }
            }
        }

        bool in_scope(std::string_view candidate, const Target& target,
            std::string_view owner_library) const
        {
            if (!target.library.empty()) {
                return workspace_name_equal(
                    candidate, target.library, target.language);
            }
            if (workspace_name_equal(
                    candidate, owner_library, target.language)) {
                return true;
            }
            return std::ranges::any_of(
                config_.elaboration.search_libraries, [&](const auto& library) {
                    return workspace_name_equal(
                        candidate, library, target.language);
                });
        }

        bool select_target(const Target& target, std::string_view owner_library,
            std::string_view required_kind = { }, bool include_architectures = true)
        {
            for (const auto& mapping : config_.library_mappings) {
                if (in_scope(mapping.library, target, owner_library)) {
                    used_exported_.insert(mapping.library);
                }
            }
            bool found { false };
            if (semantic::detail::verify_lookup_shadow()) {
                shadow_candidate_units(units_named(target.name),
                    [&](const std::size_t index, const auto& unit) {
                        return in_scope(location(index).name, target,
                                   owner_library)
                            && (unit.language == "vhdl"
                                    ? vhdl_identifier_matches(unit.name,
                                          unit.name_form, target.name,
                                          target.name_form)
                                    : workspace_name_equal(unit.name,
                                          target.name, unit.language));
                    },
                    "application_workspace_selection.cpp:select_target: "
                    "units of a target name");
            }
            for (const auto& reference : units_named(target.name)) {
                const auto index = reference.record;
                if (!in_scope(location(index).name, target, owner_library)) {
                    continue;
                }
                {
                    const auto& unit = artifact(index).units[reference.unit].unit;
                    if ((!target.language.empty() && target.language != unit.language)
                        || (!required_kind.empty() ? unit.kind != required_kind : !hierarchy_unit(unit))
                        || (unit.language == "vhdl"
                            ? !vhdl_identifier_matches(unit.name,
                                  unit.name_form, target.name, target.name_form)
                            : !workspace_name_equal(
                                  unit.name, target.name, unit.language))) {
                        continue;
                    }
                    found = true;
                    select_record(index);
                    if (include_architectures && unit.language == "vhdl" && unit.kind == "entity") {
                        select_architectures(location(index).name, unit.name,
                            target.architecture, unit.name_form,
                            target.architecture_form);
                    }
                }
            }
            return found;
        }

        void select_architectures(std::string_view library,
            std::string_view entity, std::string_view architecture,
            const library::VhdlIdentifierForm entity_form,
            const library::VhdlIdentifierForm architecture_form)
        {
            const auto candidates = units_by_primary_name_.find(
                support::ascii_lower(entity));
            if (semantic::detail::verify_lookup_shadow()) {
                shadow_candidate_units(
                    candidates == units_by_primary_name_.end()
                        ? no_units_
                        : candidates->second,
                    [&](const std::size_t index, const auto& unit) {
                        return workspace_name_equal(
                                   location(index).name, library, "vhdl")
                            && unit.language == "vhdl"
                            && unit.kind == "architecture"
                            && entity_form != library::VhdlIdentifierForm::unknown
                            && unit.primary_name_form == entity_form
                            && vhdl_identifier_matches(unit.primary_name,
                                unit.primary_name_form, entity, entity_form);
                    },
                    "application_workspace_selection.cpp:select_architectures: "
                    "architectures of an entity");
            }
            if (candidates == units_by_primary_name_.end()) {
                return;
            }
            for (const auto& reference : candidates->second) {
                const auto index = reference.record;
                if (!workspace_name_equal(
                        location(index).name, library, "vhdl")) {
                    continue;
                }
                {
                    const auto& unit = artifact(index).units[reference.unit].unit;
                    if (unit.language == "vhdl" && unit.kind == "architecture"
                        && entity_form != library::VhdlIdentifierForm::unknown
                        && unit.primary_name_form == entity_form
                        && vhdl_identifier_matches(unit.primary_name,
                            unit.primary_name_form, entity, entity_form)
                        && (architecture.empty()
                            || (architecture_form
                                    != library::VhdlIdentifierForm::unknown
                                && vhdl_identifier_matches(unit.name,
                                    unit.name_form, architecture,
                                    architecture_form)))) {
                        select_record(index);
                    }
                }
            }
        }

        void select_package_body(std::string_view expected_library,
            const library::UnitIndexEntry& specification)
        {
            if (specification.language != "vhdl" || specification.kind != "package"
                || !specification.primary_name.empty()
                || specification.name_form
                    == library::VhdlIdentifierForm::unknown) {
                return;
            }
            if (semantic::detail::verify_lookup_shadow()) {
                shadow_candidate_units(units_named(specification.name),
                    [&](const std::size_t index, const auto& unit) {
                        return workspace_name_equal(
                                   location(index).name, expected_library, "vhdl")
                            && unit.language == "vhdl"
                            && (unit.kind == "package"
                                || unit.kind == "package_body")
                            && unit.name_form == specification.name_form
                            && unit.primary_name_form == specification.name_form
                            && vhdl_identifier_matches(unit.name, unit.name_form,
                                specification.name, specification.name_form);
                    },
                    "application_workspace_selection.cpp:select_package_body: "
                    "package bodies of a specification");
            }
            for (const auto& reference : units_named(specification.name)) {
                const auto index = reference.record;
                if (!workspace_name_equal(
                        location(index).name, expected_library, "vhdl")) {
                    continue;
                }
                {
                    const auto& unit = artifact(index).units[reference.unit].unit;
                    if (unit.language == "vhdl" && (unit.kind == "package" || unit.kind == "package_body")
                        && unit.name_form == specification.name_form
                        && unit.primary_name_form == specification.name_form
                        && vhdl_identifier_matches(unit.name, unit.name_form,
                            specification.name, specification.name_form)
                        && (unit.kind == "package_body" || !unit.primary_name.empty())) {
                        select_record(index);
                    }
                }
            }
        }

        // Exported libraries are imported whole, not selected unit by unit;
        // the selection names those the design can reach.
        bool use_exported(const std::string_view library)
        {
            const auto mapping = std::ranges::find_if(config_.library_mappings,
                [&](const auto& mapping) { return mapping.library == library; });
            if (mapping == config_.library_mappings.end()) {
                return false;
            }
            used_exported_.insert(mapping->library);
            return true;
        }

        void select_dependencies(std::size_t index)
        {
            for (const auto& dependency : artifact(index).dependencies) {
                if (use_exported(dependency.library)) {
                    continue;
                }
                // Every owner is selected (copies of one header's unit have
                // several, which link as one unit); the dependency is current
                // while one of them is the object it was compiled against.
                bool current { false };
                if (semantic::detail::verify_lookup_shadow()) {
                    shadow_record_list(
                        records_of(dependency_providers_,
                            dependency.library + '\0'
                                + workspace::unit_identity(dependency.unit)),
                        [&](const std::size_t candidate) {
                            return location(candidate).name
                                    == dependency.library
                                && !std::ranges::none_of(
                                    artifact(candidate).units,
                                    [&](const auto& owned) {
                                        return workspace::unit_identity(
                                                   owned.unit)
                                            == workspace::unit_identity(
                                                dependency.unit);
                                    });
                        },
                        "application_workspace_selection.cpp:"
                        "select_dependencies: records providing a "
                        "dependency");
                }
                for (const auto candidate : records_of(dependency_providers_,
                         dependency.library + '\0'
                             + workspace::unit_identity(dependency.unit))) {
                    select_record(candidate);
                    if (artifact(candidate).fingerprint == dependency.fingerprint) {
                        current = true;
                    }
                }
                if (!current) {
                    stale_dependency_ = true;
                }
            }
        }

        void select_hierarchy_scope(std::string_view library)
        {
            use_exported(library);
            if (semantic::detail::verify_lookup_shadow()) {
                shadow_record_list(
                    records_of(hierarchy_records_, std::string { library }),
                    [&](const std::size_t index) {
                        return location(index).name == library
                            && std::ranges::any_of(artifact(index).units,
                                [](const auto& owned) {
                                    return hierarchy_unit(owned.unit);
                                });
                    },
                    "application_workspace_selection.cpp:"
                    "select_hierarchy_scope: hierarchy records of a library");
            }
            for (const auto index :
                records_of(hierarchy_records_, std::string { library })) {
                select_record(index);
            }
        }

        void select_configuration(const semantic::sv::Unit& unit)
        {
            if (!unit.configuration) {
                return;
            }
            // Liblists apply to instance paths discovered during elaboration.
            // Preserve all potential hierarchy providers in those named scopes.
            for (const auto& library : unit.configuration->default_liblist) {
                select_hierarchy_scope(library);
            }
            for (const auto& rule : unit.configuration->rules) {
                for (const auto& library : rule.liblist) {
                    select_hierarchy_scope(library);
                }
            }
        }

        std::string owner_library(const semantic::CompiledDesign& design, semantic::ScopeId scope) const
        {
            if (!scope.valid() || scope.value() >= design.semantics.scopes().size()) {
                return "work";
            }
            const auto owner = design.find_unit(design.semantics.scopes()[scope.value()].unit);
            return owner ? normalized_library(owner->identity->library) : "work";
        }

        // BD2 E1 R2: the (owner unit, source) of every instance, built once
        // per loaded design.
        static InstanceSources instance_sources(
            const semantic::CompiledDesign& design)
        {
            InstanceSources result;
            const auto add = [&](const auto& instances) {
                for (const auto& instance : instances) {
                    if (instance.scope.valid()
                        && instance.scope.value() < design.semantics.scopes().size()) {
                        result.insert(instance_source_key(
                            design.semantics.scopes()[instance.scope.value()].unit,
                            instance.source));
                    }
                }
            };
            add(design.systemverilog_hir.instances());
            add(design.vhdl_hir.instances());
            return result;
        }

        static bool instance_reference(const InstanceSources& instances,
            const semantic::CompiledReference& reference)
        {
            return instances.contains(
                instance_source_key(reference.owner, reference.source));
        }

        void select_instances(const semantic::CompiledDesign& design)
        {
            for (const auto& instance : design.systemverilog_hir.instances()) {
                select_target(parse_target(instance.target.spelling), owner_library(design, instance.scope),
                    instance.udp ? std::string_view { "primitive" } : std::string_view { });
            }
            for (const auto& instance : design.vhdl_hir.instances()) {
                const auto library = owner_library(design, instance.scope);
                auto target = parse_target(instance.target.spelling);
                target.language = "vhdl";
                const auto owner = instance.scope.valid()
                    && instance.scope.value() < design.semantics.scopes().size()
                    ? design.semantics.scopes()[instance.scope.value()].unit
                    : semantic::UnitId { };
                // BD2 E1 R2: the references owned by `owner`, table order.
                const auto owned_references = design.references_of(owner);
                const auto find_owned = [&](const auto& predicate)
                    -> const semantic::CompiledReference* {
                    const semantic::CompiledReference* answer = nullptr;
                    for (const auto position : owned_references) {
                        const auto& candidate = design.references()[position];
                        if (predicate(candidate)) {
                            answer = &candidate;
                            break;
                        }
                    }
                    if (semantic::detail::verify_lookup_shadow()) {
                        // BD2 E2 shadow (verify only): the 2ca63ec8 find_if
                        // over every reference.
                        const auto old_found = std::ranges::find_if(
                            design.references(), predicate);
                        const auto* const old_answer
                            = old_found == design.references().end()
                            ? nullptr
                            : &*old_found;
                        if (old_answer != answer) {
                            semantic::detail::lookup_shadow_mismatch(
                                "application_workspace_selection.cpp:"
                                "select_instances: reference of an instance");
                        }
                    }
                    return answer;
                };
                const auto* const unit_reference = find_owned(
                    [&](const auto& reference) {
                        return reference.owner == owner
                            && reference.source == instance.source
                            && (reference.kind
                                    == semantic::CompiledReferenceKind::entity
                                || reference.kind
                                    == semantic::CompiledReferenceKind::configuration)
                            && reference.target.has_value();
                    });
                if (!instance.component
                    && unit_reference != nullptr) {
                    const auto target_unit
                        = design.find_unit(*unit_reference->target);
                    if (target_unit && target_unit->vhdl
                        && target_unit->identity) {
                        target.name = target_unit->vhdl->name;
                        target.name_form = target_unit->vhdl->extended_name
                            ? library::VhdlIdentifierForm::extended
                            : library::VhdlIdentifierForm::basic;
                        if (target.library.empty()
                            || workspace_name_equal(
                                target.library, "work", "vhdl")) {
                            target.library = target_unit->identity->library;
                        }
                        const auto* const architecture_reference
                            = find_owned([&](const auto& reference) {
                                    if (reference.owner != owner
                                        || reference.source != instance.source
                                        || reference.kind
                                            != semantic::CompiledReferenceKind::architecture
                                        || !reference.target) {
                                        return false;
                                    }
                                    const auto architecture
                                        = design.find_unit(*reference.target);
                                    return architecture && architecture->vhdl
                                        && architecture->vhdl->kind
                                            == semantic::vhdl::UnitKind::architecture
                                        && architecture->vhdl->primary_name
                                            == target_unit->vhdl->name
                                        && architecture->vhdl->extended_primary_name
                                            == target_unit->vhdl->extended_name;
                                });
                        if (architecture_reference != nullptr) {
                            const auto architecture = design.find_unit(
                                *architecture_reference->target);
                            if (architecture && architecture->vhdl) {
                                target.architecture = architecture->vhdl->name;
                                target.architecture_form
                                    = architecture->vhdl->extended_name
                                    ? library::VhdlIdentifierForm::extended
                                    : library::VhdlIdentifierForm::basic;
                            }
                        }
                    }
                }
                if (instance.component) {
                    // A selected component name may be package.member, not
                    // library.entity. Its default-bound entity is searched
                    // from the owning architecture's library. Default binding
                    // resolves the name across languages
                    // (docs/cross-language-semantics.md), so a same-named
                    // SystemVerilog module is loaded too.
                    target.library = library;
                    target.language.clear();
                } else {
                    if (workspace_name_equal(target.library, "work", "vhdl")) {
                        target.library = library;
                    }
                }
                select_target(target, library, instance.configuration ? "configuration"
                    : instance.component ? "" : "entity");
            }
        }

        // The library units that analysis stored references into (anchors)
        // are part of the design (IEEE 1076-2019 13.5), whether or not a use
        // clause or an instance names them: an expanded name
        // (`work.pkg.byte`) is enough.
        void select_anchors(const semantic::CompiledDesign& design)
        {
            using semantic::vhdl::UnitKind;
            for (const auto& unit : design.vhdl_units()) {
                for (const auto& anchor : unit.anchors) {
                    const auto form = vhdl_identifier_form(anchor.extended_primary);
                    if (anchor.kind == UnitKind::entity
                        || anchor.kind == UnitKind::architecture) {
                        Target target { "vhdl", anchor.library, anchor.primary, { } };
                        target.name_form = form;
                        (void)select_target(target, anchor.library, "entity", false);
                        if (anchor.kind == UnitKind::architecture) {
                            select_architectures(anchor.library, anchor.primary,
                                anchor.secondary, form,
                                vhdl_identifier_form(anchor.extended_secondary));
                        }
                        continue;
                    }
                    if (anchor.kind != UnitKind::package) {
                        continue;
                    }
                    if (semantic::detail::verify_lookup_shadow()) {
                        shadow_candidate_units(units_named(anchor.primary),
                            [&](const std::size_t index, const auto& candidate) {
                                return workspace_name_equal(
                                           location(index).name, anchor.library,
                                           "vhdl")
                                    && candidate.language == "vhdl"
                                    && candidate.kind == "package"
                                    && candidate.primary_name.empty()
                                    && vhdl_identifier_matches(candidate.name,
                                        candidate.name_form, anchor.primary,
                                        form);
                            },
                            "application_workspace_selection.cpp:"
                            "select_anchors: packages of an anchor");
                    }
                    for (const auto& reference : units_named(anchor.primary)) {
                        const auto index = reference.record;
                        if (!workspace_name_equal(
                                location(index).name, anchor.library, "vhdl")) {
                            continue;
                        }
                        {
                            const auto& candidate
                                = artifact(index).units[reference.unit].unit;
                            if (candidate.language == "vhdl"
                                && candidate.kind == "package"
                                && candidate.primary_name.empty()
                                && vhdl_identifier_matches(candidate.name,
                                    candidate.name_form, anchor.primary, form)) {
                                select_record(index);
                                select_package_body(location(index).name, candidate);
                            }
                        }
                    }
                }
            }
        }

        void select_reference(const semantic::CompiledDesign& design,
            const InstanceSources& instances,
            const semantic::CompiledReference& reference)
        {
            using Kind = semantic::CompiledReferenceKind;
            const auto owner = design.find_unit(reference.owner);
            const auto library = owner ? normalized_library(owner->identity->library) : "work";
            const auto language = owner && owner->vhdl ? std::string_view { "vhdl" }
                : std::string_view { "systemverilog" };
            // VHDL `work` denotes the library of the unit naming it (IEEE
            // 1076-2008 13.2).
            const std::string referenced_library = owner && owner->vhdl
                    && workspace_name_equal(reference.library, "work", "vhdl")
                ? std::string { library }
                : std::string { reference.library };
            if (owner && owner->vhdl && !owner->vhdl->standard_package_revision.empty()) {
                return;
            }
            const auto target_unit = reference.target ? design.find_unit(*reference.target) : std::nullopt;
            if (target_unit && target_unit->vhdl
                && !target_unit->vhdl->standard_package_revision.empty()) {
                return;
            }
            if (semantic::detail::verify_lookup_shadow()) {
                // BD2 E2 shadow (verify only): the 2ca63ec8 any_of over the
                // instances.
                const auto matches = [&](const auto& instance) {
                    return instance.source == reference.source
                        && instance.scope.valid()
                        && instance.scope.value()
                            < design.semantics.scopes().size()
                        && design.semantics.scopes()[instance.scope.value()].unit
                            == reference.owner;
                };
                const bool old_instance
                    = std::ranges::any_of(
                          design.systemverilog_hir.instances(), matches)
                    || std::ranges::any_of(design.vhdl_hir.instances(), matches);
                if (old_instance != instance_reference(instances, reference)) {
                    semantic::detail::lookup_shadow_mismatch(
                        "application_workspace_selection.cpp:"
                        "select_reference: reference names an instance");
                }
            }
            if ((reference.kind == Kind::module || reference.kind == Kind::entity
                    || reference.kind == Kind::architecture || reference.kind == Kind::configuration)
                && instance_reference(instances, reference)) {
                return;
            }
            // A class that extends or names a class of an exported library is
            // specialized from that library's compiled HIR (IEEE 1800-2023
            // 8.13, 8.25): the library is part of the design, so the class
            // specializer sees the classes it names.
            if (reference.kind == Kind::class_declaration) {
                use_exported(referenced_library);
            }
            if (reference.kind == Kind::package || reference.kind == Kind::import
                || reference.kind == Kind::context || reference.kind == Kind::class_declaration) {
                const std::string decoded_reference_name
                    = language == "vhdl" ? support::decode_vhdl_identifier(reference.name)
                                         : std::string { };
                // BD2 E1 R2: candidate units by the name the reference
                // names (a superset of the comparisons below, table order).
                const std::vector<UnitRef>* candidates = &no_units_;
                if (reference.kind == Kind::class_declaration) {
                    if (!reference.secondary_name.empty()) {
                        candidates = &units_named(reference.secondary_name);
                    } else if (const auto suffixed = class_name_suffixes_.find(
                                   "::" + reference.name);
                        suffixed != class_name_suffixes_.end()) {
                        candidates = &suffixed->second;
                    }
                } else if (language == "vhdl") {
                    candidates = &units_named(target_unit && target_unit->vhdl
                            ? std::string_view { target_unit->vhdl->name }
                            : std::string_view { decoded_reference_name });
                } else {
                    candidates = &units_named(reference.name);
                }
                if (semantic::detail::verify_lookup_shadow()) {
                    shadow_candidate_units(*candidates,
                        [&](const std::size_t index, const auto& unit) {
                            if (!workspace_name_equal(location(index).name,
                                    referenced_library, language)
                                || unit.language != language) {
                                return false;
                            }
                            const bool class_matches
                                = reference.kind == Kind::class_declaration
                                && unit.kind == "class"
                                && (unit.name == reference.secondary_name
                                    || (reference.secondary_name.empty()
                                        && unit.name.ends_with(
                                            "::" + reference.name)));
                            const bool unit_kind_matches
                                = reference.kind == Kind::context
                                ? unit.kind == "context"
                                : unit.kind == "package"
                                    && unit.primary_name.empty();
                            const bool unit_matches_form = unit.language == "vhdl"
                                ? (target_unit && target_unit->vhdl
                                        ? vhdl_identifier_matches(unit.name,
                                              unit.name_form,
                                              target_unit->vhdl->name,
                                              vhdl_identifier_form(
                                                  target_unit->vhdl
                                                      ->extended_name))
                                        : vhdl_identifier_matches(unit.name,
                                              unit.name_form,
                                              support::decode_vhdl_identifier(
                                                  reference.name),
                                              vhdl_identifier_form(
                                                  support::is_extended_vhdl_identifier(
                                                      reference.name))))
                                : workspace_name_equal(
                                      unit.name, reference.name, unit.language);
                            return reference.kind == Kind::class_declaration
                                ? class_matches
                                : unit_kind_matches && unit_matches_form;
                        },
                        "application_workspace_selection.cpp:select_reference: "
                        "units a reference names");
                }
                for (const auto& candidate : *candidates) {
                    const auto index = candidate.record;
                    if (!workspace_name_equal(location(index).name,
                            referenced_library, language)) {
                        continue;
                    }
                    {
                        const auto& unit = artifact(index).units[candidate.unit].unit;
                        if (unit.language != language) {
                            continue;
                        }
                        const bool class_matches
                            = reference.kind == Kind::class_declaration
                            && unit.kind == "class"
                            && (unit.name == reference.secondary_name
                                || (reference.secondary_name.empty()
                                    && unit.name.ends_with("::" + reference.name)));
                        const bool unit_kind_matches
                            = reference.kind == Kind::context
                            ? unit.kind == "context"
                            : unit.kind == "package" && unit.primary_name.empty();
                        // A reference to a package outside the object has no
                        // resolved target: it names the package.
                        const bool unit_matches_form = unit.language == "vhdl"
                            ? (target_unit && target_unit->vhdl
                                    ? vhdl_identifier_matches(unit.name,
                                          unit.name_form,
                                          target_unit->vhdl->name,
                                          vhdl_identifier_form(
                                              target_unit->vhdl->extended_name))
                                    : vhdl_identifier_matches(unit.name,
                                          unit.name_form,
                                          support::decode_vhdl_identifier(
                                              reference.name),
                                          vhdl_identifier_form(
                                              support::is_extended_vhdl_identifier(
                                                  reference.name))))
                            : workspace_name_equal(
                                  unit.name, reference.name, unit.language);
                        const bool matches = reference.kind == Kind::class_declaration
                            ? class_matches
                            : unit_kind_matches && unit_matches_form;
                        if (matches) {
                            select_record(index);
                            select_package_body(location(index).name, unit);
                        }
                    }
                }
                return;
            }
            Target target { { }, referenced_library, reference.name, { } };
            if (reference.kind == Kind::architecture) {
                if (target_unit && target_unit->vhdl
                    && target_unit->vhdl->kind
                        == semantic::vhdl::UnitKind::architecture) {
                    const auto& architecture = *target_unit->vhdl;
                    select_architectures(
                        referenced_library, architecture.primary_name,
                        architecture.name,
                        architecture.extended_primary_name
                            ? library::VhdlIdentifierForm::extended
                            : library::VhdlIdentifierForm::basic,
                        architecture.extended_name
                            ? library::VhdlIdentifierForm::extended
                            : library::VhdlIdentifierForm::basic);
                }
            } else if (reference.kind == Kind::entity) {
                // An architecture's reference to its own entity never pulls
                // the sibling architectures, whether or not the entity is
                // in this object.
                const bool architecture_owner = owner && owner->vhdl
                    && owner->vhdl->kind == semantic::vhdl::UnitKind::architecture
                    && reference.source == owner->vhdl->source
                    && (target_unit && target_unit->vhdl
                            ? owner->vhdl->primary_name == target_unit->vhdl->name
                                && owner->vhdl->extended_primary_name
                                    == target_unit->vhdl->extended_name
                            : owner->vhdl->primary_name
                                    == support::decode_vhdl_identifier(reference.name)
                                && owner->vhdl->extended_primary_name
                                    == support::is_extended_vhdl_identifier(
                                        reference.name));
                target.language = "vhdl";
                if (target_unit && target_unit->vhdl) {
                    target.name = target_unit->vhdl->name;
                    target.name_form = target_unit->vhdl->extended_name
                        ? library::VhdlIdentifierForm::extended
                        : library::VhdlIdentifierForm::basic;
                } else if (owner && owner->vhdl) {
                    // An entity aspect left unresolved at analysis (`work`
                    // of a named library) is found by its spelling.
                    target.name_form = vhdl_identifier_form(
                        support::is_extended_vhdl_identifier(reference.name));
                }
                const auto find_paired = [&](const auto& predicate)
                    -> const semantic::CompiledReference* {
                    const semantic::CompiledReference* answer = nullptr;
                    for (const auto position :
                        design.references_of(reference.owner)) {
                        const auto& candidate = design.references()[position];
                        if (predicate(candidate)) {
                            answer = &candidate;
                            break;
                        }
                    }
                    if (semantic::detail::verify_lookup_shadow()) {
                        // BD2 E2 shadow (verify only): the 2ca63ec8 find_if
                        // over every reference.
                        const auto old_found = std::ranges::find_if(
                            design.references(), predicate);
                        const auto* const old_answer
                            = old_found == design.references().end()
                            ? nullptr
                            : &*old_found;
                        if (old_answer != answer) {
                            semantic::detail::lookup_shadow_mismatch(
                                "application_workspace_selection.cpp:"
                                "select_reference: paired architecture "
                                "reference");
                        }
                    }
                    return answer;
                };
                const auto* const paired = find_paired([&](const auto& candidate) {
                    if (candidate.kind != Kind::architecture
                        || candidate.owner != reference.owner
                        || candidate.library != reference.library
                        || candidate.name != reference.name
                        || candidate.source != reference.source) {
                        return false;
                    }
                    const auto paired_unit = candidate.target
                        ? design.find_unit(*candidate.target) : std::nullopt;
                    if (!target_unit || !target_unit->vhdl
                        || !paired_unit || !paired_unit->vhdl) {
                        return false;
                    }
                    return paired_unit->vhdl->primary_name
                            == target_unit->vhdl->name
                        && paired_unit->vhdl->extended_primary_name
                            == target_unit->vhdl->extended_name;
                });
                if (paired != nullptr) {
                    target.architecture = paired->secondary_name;
                    const auto paired_unit = paired->target
                        ? design.find_unit(*paired->target) : std::nullopt;
                    if (paired_unit && paired_unit->vhdl) {
                        target.architecture = paired_unit->vhdl->name;
                        target.architecture_form
                            = paired_unit->vhdl->extended_name
                            ? library::VhdlIdentifierForm::extended
                            : library::VhdlIdentifierForm::basic;
                    }
                }
                select_target(target, library, "entity", !architecture_owner);
            } else if (reference.kind == Kind::configuration) {
                if (target_unit && target_unit->vhdl) {
                    target.language = "vhdl";
                    target.name = target_unit->vhdl->name;
                    target.name_form = target_unit->vhdl->extended_name
                        ? library::VhdlIdentifierForm::extended
                        : library::VhdlIdentifierForm::basic;
                }
                select_target(target, library, "configuration");
            } else if (reference.kind == Kind::module || reference.kind == Kind::bind) {
                select_target(target, library);
            }
        }

        bool scan_record(std::size_t index)
        {
            const auto& record = artifact(index);
            std::string error;
            const auto path = store_.artifact_path(location(index), record, error);
            if (!path) {
                return workspace_error(diagnostics_, std::move(error));
            }
            if (record.kind == workspace::ArtifactKind::SystemCPlugin) {
                const auto metadata = systemc::load_incremental_plugin_metadata(*path, diagnostics_);
                if (!metadata) {
                    return false;
                }
                if (metadata->link_digest != record.fingerprint
                    || metadata->logical_library != location(index).name) {
                    return workspace_error(diagnostics_, "SystemC plugin differs from its library catalog");
                }
                for (const auto& owned : record.units) {
                    if (owned.unit.language != "systemc" || owned.unit.kind != "module"
                        || std::ranges::none_of(metadata->factories, [&](const auto& factory) {
                            return factory.name == owned.unit.name;
                        })) {
                        return workspace_error(diagnostics_, "SystemC factory differs from its library catalog");
                    }
                }
                std::set<std::string> scopes = root_libraries_;
                scopes.insert(location(index).name);
                scopes.insert(config_.elaboration.search_libraries.begin(), config_.elaboration.search_libraries.end());
                for (const auto& library : scopes) {
                    select_hierarchy_scope(library);
                }
                return true;
            }
            if (record.kind != workspace::ArtifactKind::Hdl) {
                return true;
            }
            // An object written by an older fsim names the sources to recompile.
            const auto outdated = [&]() -> bool {
                const auto reason = outdated_object_reason(*path);
                if (!reason) {
                    return false;
                }
                report_outdated_object(diagnostics_,
                    { location(index).name, record.id, *path, *reason, record.sources, { } },
                    false);
                return true;
            };
            diagnostic::Engine metadata_diagnostics;
            const auto metadata = artifact::load_object_metadata(*path, metadata_diagnostics);
            if (!metadata) {
                if (!outdated()) {
                    for (const auto& diagnostic : metadata_diagnostics.diagnostics()) {
                        diagnostics_.report(diagnostic);
                    }
                }
                return false;
            }
            if (metadata->compilation_digest != record.fingerprint) {
                return workspace_error(diagnostics_, "compiled object fingerprint differs from its library catalog");
            }
            // The packages of an object compiled with a governed UVM release:
            // its library package is the one the native UVM services serve.
            if (metadata->uvm_release != "none") {
                for (const auto& owned : record.units) {
                    if (owned.unit.language == "systemverilog"
                        && owned.unit.kind == "package") {
                        select_target({ "systemverilog", { }, owned.unit.name, { } },
                            location(index).name, "package");
                    }
                }
            }
            WorkspaceObjectSelection selected { *path, { } };
            for (const auto& owned : record.units) {
                selected.active_units.push_back(owned.unit);
                select_package_body(location(index).name, owned.unit);
            }
            diagnostic::Engine load_diagnostics;
            const auto design = load_workspace_objects(
                std::array { selected }, load_diagnostics, false, config_.base_directory);
            if (!design) {
                if (!outdated()) {
                    for (const auto& diagnostic : load_diagnostics.diagnostics()) {
                        diagnostics_.report(diagnostic);
                    }
                }
                return false;
            }
            for (const auto& diagnostic : load_diagnostics.diagnostics()) {
                diagnostics_.report(diagnostic);
            }
            select_instances(*design);
            const auto instances = instance_sources(*design);
            for (const auto& reference : design->references()) {
                select_reference(*design, instances, reference);
            }
            select_anchors(*design);
            // A compilation unit that holds part of the design brings every
            // class of its $unit scope: their static properties are
            // initialized whether or not the design names the class (IEEE
            // 1800-2023 3.12.1, 6.21, 8.9).
            std::set<std::string> compilation_units;
            for (const auto& unit : design->systemverilog_units()) {
                if ((unit.kind == semantic::sv::UnitKind::module
                        || unit.kind == semantic::sv::UnitKind::interface
                        || unit.kind == semantic::sv::UnitKind::program)
                    && !unit.compilation_unit_identity.empty()) {
                    compilation_units.insert(unit.compilation_unit_identity);
                }
            }
            for (const auto& owned : record.units) {
                if (compilation_unit_class(owned.unit)) {
                    compilation_units.insert(owned.unit.primary_name);
                }
            }
            for (const auto& identity : compilation_units) {
                select_compilation_unit_classes(location(index).name, identity);
            }
            for (const auto& unit : design->systemverilog_units()) {
                select_configuration(unit);
            }
            for (const auto& unit : design->vhdl_units()) {
                if (unit.kind == semantic::vhdl::UnitKind::configuration && !unit.primary_name.empty()) {
                    Target target { "vhdl", normalized_library(unit.library), unit.primary_name, { } };
                    target.name_form = unit.extended_primary_name
                        ? library::VhdlIdentifierForm::extended
                        : library::VhdlIdentifierForm::basic;
                    if (unit.configuration) {
                        const auto spelling = unit.configuration->block.text();
                        target.architecture
                            = support::decode_vhdl_identifier(spelling);
                        target.architecture_form = vhdl_identifier_form(
                            support::is_extended_vhdl_identifier(spelling));
                    }
                    select_target(target, unit.library, "entity");
                }
            }
            return true;
        }

        std::optional<WorkspaceDesignSelection> finish()
        {
            WorkspaceDesignSelection result;
            result.exported_libraries.assign(
                used_exported_.begin(), used_exported_.end());
            for (std::size_t library = 0; library < catalogs_.size(); ++library) {
                workspace::LibraryCatalog catalog { catalogs_[library].location, { } };
                for (std::size_t index = 0; index < records_.size(); ++index) {
                    if (!selected_[index] || records_[index].library != library) {
                        continue;
                    }
                    const auto& record = artifact(index);
                    catalog.artifacts.push_back(record);
                    std::string error;
                    const auto path = store_.artifact_path(location(index), record, error);
                    if (!path) {
                        workspace_error(diagnostics_, std::move(error));
                        return std::nullopt;
                    }
                    if (record.kind == workspace::ArtifactKind::Hdl) {
                        WorkspaceObjectSelection object { *path, { } };
                        object.catalog_rank = library;
                        for (const auto& owned : record.units) {
                            object.active_units.push_back(owned.unit);
                        }
                        result.objects.push_back(std::move(object));
                    } else if (record.kind == workspace::ArtifactKind::SystemCPlugin) {
                        result.plugins.push_back(*path);
                    }
                }
                if (!catalog.artifacts.empty()) {
                    result.catalogs.push_back(std::move(catalog));
                }
            }
            return result;
        }

        const project::Config& config_;
        const workspace::Store& store_;
        const WorkspaceCatalogs& catalogs_;
        diagnostic::Engine& diagnostics_;
        std::vector<RecordLocation> records_;
        std::vector<bool> selected_;
        std::vector<std::size_t> pending_;
        std::set<std::string> root_libraries_;
        std::set<std::string> involved_libraries_;
        std::set<std::string> used_exported_;
        bool stale_dependency_ { false };
        // BD2 E1 R2 indexes (build_indexes).
        std::unordered_map<std::string, std::vector<UnitRef>> units_by_name_;
        std::unordered_map<std::string, std::vector<UnitRef>> units_by_primary_name_;
        std::unordered_map<std::string, std::vector<UnitRef>> class_name_suffixes_;
        std::unordered_map<std::string, std::vector<std::size_t>> bind_records_;
        std::unordered_map<std::string, std::vector<std::size_t>> hierarchy_records_;
        std::unordered_map<std::string, std::vector<std::size_t>>
            compilation_unit_class_records_;
        std::unordered_map<std::string, std::vector<std::size_t>>
            dependency_providers_;
        std::vector<UnitRef> no_units_;
        std::vector<std::size_t> no_records_;
    };

} // namespace

std::optional<WorkspaceDesignSelection> select_workspace_design(
    const project::Config& config, const workspace::Store& store,
    const WorkspaceCatalogs& catalogs, diagnostic::Engine& diagnostics)
{
    return Selector(config, store, catalogs, diagnostics).run();
}

} // namespace fsim::app::application_detail
