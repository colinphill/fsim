// SPDX-License-Identifier: Apache-2.0
#include "application_workspace_internal.hpp"

#include "fsim/artifact/object.hpp"
#include "fsim/support/path.hpp"
#include "fsim/support/payload_checksum.hpp"

#include <algorithm>
#include <cctype>
#include <functional>
#include <set>
#include <optional>
#include <unordered_map>
#include <unordered_set>
#include <tuple>
#include <vector>

namespace fsim::app::application_detail {
namespace {

    // BD2 E1 R2: the objects owning each (library, unit identity), in
    // catalog and artifact order, built once per walk over fixed catalogs.
    // A unit of the catalogs with its position in catalog / artifact / unit
    // order.
    struct CatalogUnit {
        const workspace::LibraryCatalog* catalog { };
        const workspace::ArtifactRecord* artifact { };
        const workspace::OwnedUnit* owned { };
        std::size_t order { };
    };

    class ProviderIndex {
    public:
        explicit ProviderIndex(const WorkspaceCatalogs& catalogs)
            : catalogs_ { &catalogs }
        {
        }

        // The units of `library` whose lowercased name is one of `names`, in
        // catalog / artifact / unit order.
        std::vector<CatalogUnit> units_named(const std::string_view library,
            const std::vector<std::string>& names) const
        {
            std::vector<CatalogUnit> result;
            index_library(library);
            for (const auto& name : names) {
                const auto found = by_name_.find(std::string { library } + '\0'
                    + support::ascii_lower(name));
                if (found != by_name_.end()) {
                    result.insert(result.end(), found->second.begin(),
                        found->second.end());
                }
            }
            std::ranges::sort(result, {}, &CatalogUnit::order);
            result.erase(std::unique(result.begin(), result.end(),
                             [](const auto& left, const auto& right) {
                                 return left.order == right.order;
                             }),
                result.end());
            return result;
        }

        // The object that provides a dependency's unit: of the objects that
        // own it (copies of one header's unit have several), the one the
        // dependency was compiled against, else the first.
        const workspace::ArtifactRecord* provider(
            const workspace::UnitDependency& dependency) const
        {
            const auto* const result = indexed_provider(dependency);
            if (semantic::detail::verify_lookup_shadow()) {
                // BD2 E2 shadow (verify only): the 2ca63ec8 provider, a walk
                // over every catalog, artifact and owned unit.
                const auto identity = workspace::unit_identity(dependency.unit);
                const workspace::ArtifactRecord* first { };
                const workspace::ArtifactRecord* old_result { };
                for (const auto& catalog : *catalogs_) {
                    if (catalog.location.name != dependency.library) {
                        continue;
                    }
                    for (const auto& artifact : catalog.artifacts) {
                        if (std::ranges::none_of(
                                artifact.units, [&](const auto& owned) {
                                    return workspace::unit_identity(owned.unit)
                                        == identity;
                                })) {
                            continue;
                        }
                        if (artifact.fingerprint == dependency.fingerprint) {
                            old_result = &artifact;
                            break;
                        }
                        if (first == nullptr) {
                            first = &artifact;
                        }
                    }
                    if (old_result != nullptr) {
                        break;
                    }
                }
                if (old_result == nullptr) {
                    old_result = first;
                }
                if (old_result != result) {
                    semantic::detail::lookup_shadow_mismatch(
                        "application_workspace_catalogs.cpp:"
                        "ProviderIndex::provider: provider of a dependency");
                }
            }
            return result;
        }

    private:
        // Indexes the units of the catalogs of `library` on its first query
        // (BD2 E2: a design never pays for the standard libraries' catalogs
        // it does not depend on). Orders are catalog / artifact / unit
        // positions over all catalogs, so they compare across libraries.
        void index_library(const std::string_view library) const
        {
            if (!indexed_.emplace(library).second) {
                return;
            }
            std::size_t order { };
            for (const auto& catalog : *catalogs_) {
                if (catalog.location.name != library) {
                    for (const auto& artifact : catalog.artifacts) {
                        order += artifact.units.size();
                    }
                    continue;
                }
                for (const auto& artifact : catalog.artifacts) {
                    for (const auto& owned : artifact.units) {
                        // BD2 E1 R2b: units by (library, lowercased name), a
                        // superset of every unit name comparison.
                        by_name_[catalog.location.name + '\0'
                            + support::ascii_lower(owned.unit.name)]
                            .push_back({ &catalog, &artifact, &owned, order++ });
                        auto& owners = owners_[key(catalog.location.name,
                            workspace::unit_identity(owned.unit))];
                        if (owners.empty() || owners.back() != &artifact) {
                            owners.push_back(&artifact);
                        }
                    }
                }
            }
        }

        const workspace::ArtifactRecord* indexed_provider(
            const workspace::UnitDependency& dependency) const
        {
            index_library(dependency.library);
            const auto found = owners_.find(key(
                dependency.library, workspace::unit_identity(dependency.unit)));
            if (found == owners_.end()) {
                return nullptr;
            }
            for (const auto* artifact : found->second) {
                if (artifact->fingerprint == dependency.fingerprint) {
                    return artifact;
                }
            }
            return found->second.front();
        }

        const WorkspaceCatalogs* catalogs_;

        static std::string key(
            const std::string_view library, const std::string_view identity)
        {
            std::string result { library };
            result.push_back('\0');
            result.append(identity);
            return result;
        }

        // Built per library on first use (index_library); a ProviderIndex is
        // local to one walk on one thread.
        mutable std::set<std::string, std::less<>> indexed_;
        mutable std::unordered_map<std::string,
            std::vector<const workspace::ArtifactRecord*>>
            owners_;
        mutable std::unordered_map<std::string, std::vector<CatalogUnit>>
            by_name_;
    };

    bool dependency_reference(const semantic::CompiledReference& reference)
    {
        using Kind = semantic::CompiledReferenceKind;
        return reference.kind == Kind::package || reference.kind == Kind::import
            || reference.kind == Kind::entity
            || reference.kind == Kind::architecture
            || reference.kind == Kind::configuration
            || reference.kind == Kind::context
            || reference.kind == Kind::class_declaration;
    }

    std::optional<semantic::CompiledUnitView> reference_target(
        const semantic::CompiledDesign& design,
        const semantic::CompiledReference& reference)
    {
        return reference.target ? design.find_unit(*reference.target) : std::nullopt;
    }

    // Classes by declaration identity, with their owning unit, built once
    // per dependency walk instead of scanned per reference and unit.
    struct ClassOwnerEntry {
        semantic::UnitId owner;
        const semantic::sv::ClassDeclaration* declaration { };
    };
    using ClassIdentityIndex
        = std::unordered_multimap<std::string, ClassOwnerEntry>;

    ClassIdentityIndex class_identity_index(
        const semantic::CompiledDesign& design)
    {
        ClassIdentityIndex index;
        index.reserve(design.systemverilog_hir.classes().size());
        for (const auto& declaration : design.systemverilog_hir.classes()) {
            const auto* owner = compiled_class_owner(design, declaration);
            if (owner == nullptr) {
                continue;
            }
            index.emplace(semantic::sv::class_declaration_identity(declaration),
                ClassOwnerEntry { owner->id, &declaration });
        }
        return index;
    }

    bool reference_matches(const semantic::CompiledDesign& design,
        const semantic::CompiledReference& reference,
        const library::UnitIndexEntry& unit,
        const ClassIdentityIndex& classes)
    {
        const auto target = reference_target(design, reference);
        if (!target || !target->identity) {
            return false;
        }
        const auto language = target->identity->language;
        const auto expected_language = language == semantic::Language::vhdl ? "vhdl"
            : language == semantic::Language::verilog ? "verilog" : "systemverilog";
        if (unit.language != expected_language) {
            return false;
        }
        using Kind = semantic::CompiledReferenceKind;
        switch (reference.kind) {
        case Kind::package:
        case Kind::import:
            // The declaration, never a VHDL package body (13.5).
            if (unit.kind != "package" || !unit.primary_name.empty()) {
                return false;
            }
            break;
        case Kind::entity:
            if (unit.kind != "entity") {
                return false;
            }
            break;
        case Kind::architecture:
            if (unit.kind != "architecture") {
                return false;
            }
            break;
        case Kind::configuration:
            if (unit.kind != "configuration") {
                return false;
            }
            break;
        case Kind::context:
            if (unit.kind != "context") {
                return false;
            }
            break;
        case Kind::class_declaration:
            if (unit.kind != "class") {
                return false;
            }
            {
                const auto [first, last] = classes.equal_range(unit.name);
                return std::any_of(first, last, [&](const auto& entry) {
                    return entry.second.owner == target->identity->id
                        && (unit.name == reference.secondary_name
                            || entry.second.declaration->canonical_identity
                                == reference.secondary_name);
                });
            }
        default:
            return false;
        }
        if (unit.language == "vhdl") {
            if (target->vhdl == nullptr) {
                return false;
            }
            const auto expected_name_form
                = vhdl_identifier_form(target->vhdl->extended_name);
            if ((reference.kind == Kind::architecture
                    || reference.kind == Kind::configuration)
                && (unit.primary_name.empty()
                    || target->vhdl->primary_name.empty())) {
                return false;
            }
            const auto expected_primary_form = unit.primary_name.empty()
                ? library::VhdlIdentifierForm::unknown
                : target->vhdl->primary_name.empty()
                    ? expected_name_form
                    : vhdl_identifier_form(
                        target->vhdl->extended_primary_name);
            const auto expected_primary_name
                = target->vhdl->primary_name.empty()
                ? std::string_view { target->vhdl->name }
                : std::string_view { target->vhdl->primary_name };
            if (unit.name_form != expected_name_form
                || unit.primary_name_form != expected_primary_form) {
                return false;
            }
            if (!vhdl_identifier_matches(target->vhdl->name,
                    expected_name_form, unit.name, unit.name_form)) {
                return false;
            }
            if (!unit.primary_name.empty()
                && !vhdl_identifier_matches(unit.primary_name,
                    unit.primary_name_form, expected_primary_name,
                    expected_primary_form)) {
                return false;
            }
            return true;
        }
        return workspace_name_equal(
            target->identity->name, unit.name, unit.language);
    }

    struct TopName {
        std::string language;
        std::string library;
        std::string name;
        std::string architecture;
        fsim::library::VhdlIdentifierForm name_form {
            fsim::library::VhdlIdentifierForm::unknown
        };
        fsim::library::VhdlIdentifierForm architecture_form {
            fsim::library::VhdlIdentifierForm::unknown
        };
    };

    std::optional<TopName> parse_top(std::string_view target)
    {
        TopName result;
        if (const auto colon = target.find(':'); colon != std::string_view::npos) {
            result.language = target.substr(0, colon);
            target.remove_prefix(colon + 1);
            if (result.language == "sv") {
                result.language = "systemverilog";
            } else if (result.language != "verilog" && result.language != "vhdl"
                && result.language != "systemverilog" && result.language != "systemc") {
                return std::nullopt;
            }
        }
        if (result.language == "vhdl"
            || support::is_extended_vhdl_identifier(target)) {
            if (result.language.empty()) {
                result.language = "vhdl";
            }
            support::VhdlTargetSpelling spelling;
            if (!support::split_vhdl_target(target, spelling)) {
                return std::nullopt;
            }
            if (spelling.has_architecture) {
                result.architecture_form = vhdl_identifier_form(
                    support::is_extended_vhdl_identifier(
                        spelling.architecture));
                result.architecture
                    = support::decode_vhdl_identifier(spelling.architecture);
            }
            if (spelling.has_library) {
                result.library
                    = support::decode_vhdl_identifier(spelling.library);
            }
            result.name_form = vhdl_identifier_form(
                support::is_extended_vhdl_identifier(spelling.unit));
            result.name = support::decode_vhdl_identifier(spelling.unit);
            return result.name.empty()
                ? std::nullopt : std::optional { result };
        }
        // A Verilog escaped identifier (`\\esc.mod`) keeps its dots and
        // parentheses (IEEE 1800-2017 5.6.1); only a library prefix
        // precedes it.
        if (const auto escape = target.find('\\'); escape != std::string_view::npos) {
            if (escape != 0U) {
                if (escape < 2U || target[escape - 1U] != '.') {
                    return std::nullopt;
                }
                result.library = target.substr(0, escape - 1U);
            }
            result.name = target.substr(escape);
            result.name_form = library::VhdlIdentifierForm::basic;
            if (result.name.size() < 2U) {
                return std::nullopt;
            }
            // The argument's end terminates the name (5.6.1). The compiled
            // unit keeps the terminating space of a name that is not a
            // simple identifier (the parser's spelling, `\$top `); a simple
            // one was stored without its backslash.
            const auto body = std::string_view { result.name }.substr(1U);
            const bool simple = (std::isalpha(
                                     static_cast<unsigned char>(body.front()))
                                    || body.front() == '_')
                && std::ranges::all_of(body, [](const char character) {
                       return std::isalnum(
                                  static_cast<unsigned char>(character))
                           || character == '_' || character == '$';
                   });
            if (simple) {
                result.name = std::string { body };
            } else if (result.name.back() != ' ') {
                result.name.push_back(' ');
            }
            return result;
        }
        if (const auto open = target.find('('); open != std::string_view::npos) {
            if (target.empty() || target.back() != ')' || open + 2 >= target.size()) {
                return std::nullopt;
            }
            result.architecture = target.substr(open + 1, target.size() - open - 2);
            target = target.substr(0, open);
        }
        if (const auto dot = target.rfind('.'); dot != std::string_view::npos) {
            result.library = target.substr(0, dot);
            target.remove_prefix(dot + 1);
        }
        result.name = target;
        result.name_form = library::VhdlIdentifierForm::basic;
        if (!result.architecture.empty()) {
            result.architecture_form = library::VhdlIdentifierForm::basic;
        }
        return result.name.empty() ? std::nullopt : std::optional { result };
    }

    bool is_top(const library::UnitIndexEntry& unit)
    {
        return unit.kind == "module" || unit.kind == "entity"
            || unit.kind == "configuration" || unit.kind == "program";
    }

} // namespace

bool workspace_error(diagnostic::Engine& diagnostics, std::string message)
{
    diagnostics.error("FSIM-WS-001", std::move(message));
    return false;
}

std::optional<WorkspaceCatalogs> workspace_catalogs(const workspace::Store& store,
    const workspace::LibraryCatalog* target, diagnostic::Engine& diagnostics)
{
    std::string error;
    auto locations = store.library_locations(error);
    if (!locations) {
        workspace_error(diagnostics, std::move(error));
        return std::nullopt;
    }
    WorkspaceCatalogs result;
    if (target) {
        result.push_back(*target);
    }
    for (const auto& location : *locations) {
        if (target && location.name == target->location.name) {
            continue;
        }
        auto catalog = store.read_library(location.name, error);
        if (!catalog) {
            workspace_error(diagnostics, std::move(error));
            return std::nullopt;
        }
        result.push_back(std::move(*catalog));
    }
    return result;
}

std::vector<WorkspaceObjectSelection> workspace_object_selections(
    const workspace::Store& store, const WorkspaceCatalogs& catalogs,
    std::string_view replacement_library, std::span<const std::string> replaced_sources,
    diagnostic::Engine& diagnostics)
{
    std::vector<WorkspaceObjectSelection> result;
    // BD2 E1 R2: the replaced source keys as a set.
    const std::unordered_set<std::string_view> replaced_keys {
        replaced_sources.begin(), replaced_sources.end() };
    for (std::size_t rank = 0; rank < catalogs.size(); ++rank) {
        const auto& catalog = catalogs[rank];
        for (const auto& artifact : catalog.artifacts) {
            if (artifact.kind != workspace::ArtifactKind::Hdl) {
                continue;
            }
            WorkspaceObjectSelection selection;
            for (const auto& owned : artifact.units) {
                if (semantic::detail::verify_lookup_shadow()
                    && (std::ranges::find(replaced_sources, owned.source_key)
                           != replaced_sources.end())
                        != replaced_keys.contains(owned.source_key)) {
                    // BD2 E2 shadow (verify only): the 2ca63ec8 find.
                    semantic::detail::lookup_shadow_mismatch(
                        "application_workspace_catalogs.cpp:"
                        "workspace_object_selections: replaced source key");
                }
                if (catalog.location.name == replacement_library
                    && replaced_keys.contains(owned.source_key)) {
                    continue;
                }
                selection.active_units.push_back(owned.unit);
            }
            if (selection.active_units.empty()) {
                continue;
            }
            std::string error;
            auto path = store.artifact_path(catalog.location, artifact, error);
            if (!path) {
                workspace_error(diagnostics, std::move(error));
                return { };
            }
            selection.path = std::move(*path);
            selection.catalog_rank = rank;
            const auto metadata = artifact::load_object_metadata(selection.path, diagnostics);
            if (!metadata || metadata->compilation_digest != artifact.fingerprint) {
                if (!diagnostics.has_error()) {
                    workspace_error(diagnostics, "compiled object fingerprint differs from the library catalog: " + catalog.location.name + "." + artifact.id);
                }
                return { };
            }
            result.push_back(std::move(selection));
        }
    }
    return result;
}

std::vector<OutdatedObject> find_outdated_objects(
    const workspace::Store& store, const WorkspaceCatalogs& catalogs)
{
    std::vector<OutdatedObject> result;
    for (const auto& catalog : catalogs) {
        for (const auto& artifact : catalog.artifacts) {
            if (artifact.kind != workspace::ArtifactKind::Hdl || artifact.units.empty()) {
                continue;
            }
            std::string error;
            auto path = store.artifact_path(catalog.location, artifact, error);
            if (!path) {
                continue;
            }
            auto reason = outdated_object_reason(*path);
            if (!reason) {
                continue;
            }
            OutdatedObject object { catalog.location.name, artifact.id, std::move(*path),
                std::move(*reason), artifact.sources, { } };
            for (const auto& owned : artifact.units) {
                object.units.push_back(owned.unit.name);
            }
            result.push_back(std::move(object));
        }
    }
    return result;
}

void report_outdated_object(diagnostic::Engine& diagnostics, const OutdatedObject& object,
    const bool skipped)
{
    std::string sources;
    for (const auto& source : object.sources) {
        sources += (sources.empty() ? "" : ", ") + source;
    }
    auto message = "object '" + support::path_to_utf8(object.path.filename())
        + "' of library '" + object.library + "' was written by an older fsim ("
        + object.reason + ")";
    if (skipped) {
        message += " and was left out of this compile; if the error above concerns one of "
            "its units, recompile " + sources;
        diagnostics.note("FSIM-WS-003", std::move(message));
        return;
    }
    diagnostics.error("FSIM-WS-003", message + "; recompile " + sources);
}

bool validate_workspace_dependencies(const WorkspaceCatalogs& catalogs,
    diagnostic::Engine& diagnostics)
{
    const ProviderIndex providers { catalogs };
    for (const auto& catalog : catalogs) {
        for (const auto& artifact : catalog.artifacts) {
            for (const auto& dependency : artifact.dependencies) {
                const auto* current = providers.provider(dependency);
                if (current && current->fingerprint == dependency.fingerprint) {
                    continue;
                }
                diagnostics.error("FSIM-WS-002",
                    "library '" + catalog.location.name + "' object '" + artifact.id
                        + "' must be recompiled: dependency '" + dependency.library
                        + "." + dependency.unit.name + "' has changed or was deleted");
                return false;
            }
        }
    }
    return true;
}

std::string workspace_bindings_digest(const std::span<const project::Binding> bindings)
{
    std::vector<const project::Binding*> ordered;
    ordered.reserve(bindings.size());
    for (const auto& binding : bindings) {
        ordered.push_back(&binding);
    }
    std::ranges::sort(ordered, [](const project::Binding* left, const project::Binding* right) {
        return std::tie(left->instance, left->target, left->resolver)
            < std::tie(right->instance, right->target, right->resolver);
    });
    support::Xxh64 hasher;
    const auto text = [&](const std::string_view value) {
        hasher.update(std::to_string(value.size()));
        hasher.update(":");
        hasher.update(value);
    };
    const auto optional_text = [&](const std::optional<std::string>& value) {
        if (!value) {
            hasher.update("-");
            return;
        }
        hasher.update("+");
        text(*value);
    };
    hasher.update("fsim-bindings-v1;");
    for (const auto* binding : ordered) {
        text(binding->instance);
        optional_text(binding->target);
        optional_text(binding->resolver);
    }
    return support::payload_checksum(hasher);
}

bool vhdl_units_read_bindings(const semantic::CompiledDesign& design,
    const std::span<const semantic::UnitId> units)
{
    const auto& instances = design.vhdl_hir.instances();
    for (const auto unit : units) {
        const auto* const items = design.vhdl_unit_items(unit);
        if (items == nullptr) {
            continue;
        }
        for (const auto position : items->instances) {
            const auto& instance = instances[position];
            if (!instance.component && !instance.configuration) {
                return true;
            }
        }
    }
    return false;
}

bool validate_workspace_bindings(const WorkspaceCatalogs& catalogs,
    const std::span<const project::Binding> bindings, diagnostic::Engine& diagnostics)
{
    const auto current = workspace_bindings_digest(bindings);
    bool valid = true;
    for (const auto& catalog : catalogs) {
        for (const auto& artifact : catalog.artifacts) {
            if (artifact.kind != workspace::ArtifactKind::Hdl
                || artifact.bindings_digest.empty()
                || artifact.bindings_digest == current) {
                continue;
            }
            std::string sources;
            for (const auto& source : artifact.sources) {
                sources += (sources.empty() ? "" : ", ") + source;
            }
            diagnostics.error("FSIM-WS-004",
                "object '" + support::path_to_utf8(artifact.path.filename())
                    + "' of library '" + catalog.location.name
                    + "' was analyzed under other project bindings (fsim::bind) "
                      "than this elaboration's: the bindings changed since it was "
                      "compiled; recompile " + sources);
            valid = false;
        }
    }
    return valid;
}

std::vector<workspace::UnitDependency> workspace_dependencies(
    const semantic::CompiledDesign& design,
    std::span<const semantic::UnitId> owners, const WorkspaceCatalogs& catalogs)
{
    std::vector<workspace::UnitDependency> result;
    const ProviderIndex providers { catalogs };
    std::set<std::tuple<std::string, std::string, std::string>> seen;
    std::vector<semantic::UnitId> pending_units(owners.begin(), owners.end());
    std::set<semantic::UnitId> visited_units;
    std::vector<const workspace::ArtifactRecord*> pending_artifacts;
    std::set<const workspace::ArtifactRecord*> visited_artifacts;
    const auto append = [&](const workspace::UnitDependency& dependency) {
        if (seen.emplace(dependency.library, workspace::unit_identity(dependency.unit),
                    dependency.fingerprint)
                .second) {
            result.push_back(dependency);
        }
    };
    std::unordered_map<std::uint32_t,
        std::vector<const semantic::CompiledReference*>>
        references_by_owner;
    for (const auto& reference : design.references()) {
        if (dependency_reference(reference)) {
            references_by_owner[reference.owner.value()].push_back(&reference);
        }
    }
    std::optional<ClassIdentityIndex> classes;
    std::set<std::tuple<semantic::CompiledReferenceKind, std::uint32_t,
        std::string>>
        scanned_targets;
    for (std::size_t index = 0; index < pending_units.size(); ++index) {
        const auto owner = pending_units[index];
        if (!visited_units.insert(owner).second) {
            continue;
        }
        const auto owned_references = references_by_owner.find(owner.value());
        if (owned_references == references_by_owner.end()) {
            continue;
        }
        for (const auto* reference_pointer : owned_references->second) {
            const auto& reference = *reference_pointer;
            const auto target = reference_target(design, reference);
            if (!target || !target->identity) {
                continue;
            }
            pending_units.push_back(target->identity->id);
            // References differing only in owner or source select the same
            // providers; scan the catalogs once per distinct target.
            if (!scanned_targets
                     .emplace(reference.kind, target->identity->id.value(),
                         reference.secondary_name)
                     .second) {
                continue;
            }
            const auto library = target->identity->library.empty()
                ? std::string_view { "work" }
                : std::string_view { target->identity->library };
            // A VHDL package user depends on the package declaration only
            // (IEEE 1076-2019 13.5): nothing of the body is folded into it
            // (compiled_design_normalization defined_pure_function), so a
            // new body leaves it current.
            // BD2 E1 R2b: the candidate unit names reference_matches can
            // accept (a superset), then the old predicate in the old order.
            std::vector<std::string> names;
            if (reference.kind == semantic::CompiledReferenceKind::class_declaration) {
                names.push_back(reference.secondary_name);
                for (const auto position :
                    design.systemverilog_classes_with_identity(
                        reference.secondary_name)) {
                    const auto& declaration
                        = design.systemverilog_hir.classes()[position];
                    const auto* class_owner
                        = compiled_class_owner(design, declaration);
                    if (class_owner != nullptr
                        && class_owner->id == target->identity->id) {
                        names.push_back(
                            semantic::sv::class_declaration_identity(declaration));
                    }
                }
            } else if (target->identity->language == semantic::Language::vhdl) {
                if (target->vhdl != nullptr) {
                    names.push_back(target->vhdl->name);
                }
            } else {
                names.push_back(target->identity->name);
            }
            if (semantic::detail::verify_lookup_shadow()) {
                // BD2 E2 shadow (verify only): the 2ca63ec8 walk over every
                // catalog, artifact and unit, against the named candidates.
                if (!classes) {
                    classes = class_identity_index(design);
                }
                std::vector<const workspace::OwnedUnit*> old_matches;
                for (const auto& catalog : catalogs) {
                    if (catalog.location.name != library) {
                        continue;
                    }
                    for (const auto& artifact : catalog.artifacts) {
                        for (const auto& owned : artifact.units) {
                            if (reference_matches(
                                    design, reference, owned.unit, *classes)) {
                                old_matches.push_back(&owned);
                            }
                        }
                    }
                }
                std::vector<const workspace::OwnedUnit*> matches;
                for (const auto& candidate :
                    providers.units_named(library, names)) {
                    if (reference_matches(
                            design, reference, candidate.owned->unit, *classes)) {
                        matches.push_back(candidate.owned);
                    }
                }
                if (old_matches != matches) {
                    semantic::detail::lookup_shadow_mismatch(
                        "application_workspace_catalogs.cpp:"
                        "workspace_dependencies: units providing a reference "
                        "target");
                }
            }
            for (const auto& candidate : providers.units_named(library, names)) {
                const auto& catalog = *candidate.catalog;
                const auto& artifact = *candidate.artifact;
                const auto& owned = *candidate.owned;
                if (!classes) {
                    classes = class_identity_index(design);
                }
                if (!reference_matches(
                        design, reference, owned.unit, *classes)) {
                    continue;
                }
                append({ catalog.location.name, owned.unit, artifact.fingerprint });
                pending_artifacts.push_back(&artifact);
            }
        }
    }
    for (std::size_t index = 0; index < pending_artifacts.size(); ++index) {
        const auto* artifact = pending_artifacts[index];
        if (!visited_artifacts.insert(artifact).second) {
            continue;
        }
        for (const auto& dependency : artifact->dependencies) {
            // A provider may already contain values folded from an older
            // dependency. Preserve that fingerprint instead of blessing the
            // current provider during a later consumer compilation.
            append(dependency);
            const auto* current = providers.provider(dependency);
            if (current && current->fingerprint == dependency.fingerprint) {
                pending_artifacts.push_back(current);
            }
        }
    }
    return result;
}

bool resolve_workspace_tops(project::Config& config,
    const WorkspaceCatalogs& catalogs, diagnostic::Engine& diagnostics)
{
    if (config.project.tops.empty() && !config.project.top.empty()) {
        config.project.tops.push_back({ config.project.top, { } });
    }
    if (config.project.tops.empty()) {
        return workspace_error(diagnostics, "elaboration requires at least one top-level name");
    }
    for (auto& top : config.project.tops) {
        const auto parsed = parse_top(top.target);
        if (!parsed) {
            return workspace_error(diagnostics, "invalid top-level name '" + top.target + "'");
        }
        // A top in an exported library names it; the import checks the unit.
        if (!parsed->library.empty()
            && std::ranges::any_of(config.library_mappings,
                [&](const auto& mapping) { return mapping.library == parsed->library; })) {
            continue;
        }
        std::vector<std::string> candidates;
        for (const auto& catalog : catalogs) {
            if (!parsed->library.empty() && parsed->library != catalog.location.name) {
                continue;
            }
            for (const auto& artifact : catalog.artifacts) {
                for (const auto& owned : artifact.units) {
                    const auto& unit = owned.unit;
                    if (!is_top(unit)
                        || (!parsed->language.empty()
                            && parsed->language != unit.language)
                        || (unit.language == "vhdl"
                                ? !vhdl_identifier_matches(unit.name,
                                      unit.name_form, parsed->name,
                                      parsed->name_form)
                                : !workspace_name_equal(
                                      parsed->name, unit.name, unit.language))
                        || (!parsed->architecture.empty()
                            && unit.language != "vhdl")) {
                        continue;
                    }
                    const auto language = unit.language == "systemverilog" ? "sv" : unit.language;
                    auto candidate = language + ":" + catalog.location.name
                        + "."
                        + (unit.language == "vhdl"
                                ? support::encode_vhdl_identifier(unit.name,
                                      unit.name_form
                                          == library::VhdlIdentifierForm::
                                              extended)
                                : unit.name);
                    if (!parsed->architecture.empty()) {
                        candidate += "("
                            + support::encode_vhdl_identifier(
                                parsed->architecture,
                                parsed->architecture_form
                                    == library::VhdlIdentifierForm::extended)
                            + ")";
                    }
                    candidates.push_back(std::move(candidate));
                }
            }
        }
        std::ranges::sort(candidates);
        candidates.erase(std::unique(candidates.begin(), candidates.end()), candidates.end());
        if (candidates.empty()) {
            return workspace_error(diagnostics, "top-level '" + top.target
                + "' was not found in the workspace libraries");
        }
        if (candidates.size() > 1) {
            std::string alternatives;
            for (const auto& candidate : candidates) {
                alternatives += (alternatives.empty() ? "" : ", ") + candidate;
            }
            return workspace_error(diagnostics, "top-level '" + top.target
                + "' is ambiguous; select one of: " + alternatives);
        }
        top.target = std::move(candidates.front());
    }
    config.project.top = config.project.tops.front().target;
    return true;
}

} // namespace fsim::app::application_detail
