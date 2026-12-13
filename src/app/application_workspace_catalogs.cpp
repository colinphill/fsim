// SPDX-License-Identifier: Apache-2.0
#include "application_workspace_internal.hpp"

#include "fsim/artifact/object.hpp"
#include "fsim/support/path.hpp"
#include "fsim/support/payload_checksum.hpp"
#include "fsim/support/sha256.hpp"

#include <source_location>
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
        // Without a language, a target whose unit is a closed extended
        // identifier is a VHDL target (`\a.b\`, `work.\a.b\(arch)`,
        // IEEE 1076-2008 15.4.3); an unclosed Verilog escaped identifier
        // (`\esc.mod`) does not split so and stays a Verilog name.
        support::VhdlTargetSpelling vhdl_spelling;
        const bool vhdl_extended_target
            = support::split_vhdl_target(target, vhdl_spelling)
            && support::is_extended_vhdl_identifier(vhdl_spelling.unit);
        if (result.language == "vhdl" || vhdl_extended_target) {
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

    // The key of a unit name under which the top index files it: a VHDL
    // identifier by its lexical identity (IEEE 1076-2019 15.4: a basic
    // identifier case-folded, an extended one exact, the two forms apart),
    // any other language's name exactly; empty for a VHDL name of no known
    // form, which names nothing (vhdl_identifier_matches).
    std::string top_index_key(const std::string_view language,
        const std::string_view name, const library::VhdlIdentifierForm form)
    {
        if (language != "vhdl") {
            return "x" + std::string { name };
        }
        switch (form) {
        case library::VhdlIdentifierForm::basic:
            return "b" + support::ascii_lower(name);
        case library::VhdlIdentifierForm::extended:
            return "e" + std::string { name };
        default:
            return { };
        }
    }

    // The units of one library catalog a requested top can name, built
    // once per top resolution over fixed catalogs: by the key of the
    // unit's name, and the VHDL architectures by the key of their entity's
    // name; the same for the units a compile removed as obsolete (13.5).
    // Each list keeps catalog order (artifact, then unit; obsolete order).
    struct TopIndex {
        std::unordered_map<std::string, std::vector<const library::UnitIndexEntry*>>
            named;
        std::unordered_map<std::string, std::vector<const library::UnitIndexEntry*>>
            architectures;
        std::unordered_map<std::string,
            std::vector<std::pair<std::size_t, const workspace::ObsoleteUnit*>>>
            obsolete_named;
        std::unordered_map<std::string,
            std::vector<std::pair<std::size_t, const workspace::ObsoleteUnit*>>>
            obsolete_architectures;
    };

    TopIndex top_index(const workspace::LibraryCatalog& catalog)
    {
        TopIndex result;
        const auto architecture_key = [](const library::UnitIndexEntry& unit) {
            return unit.language == "vhdl" && unit.kind == "architecture"
                ? top_index_key(unit.language, unit.primary_name,
                      unit.primary_name_form)
                : std::string { };
        };
        for (std::size_t position = 0; position < catalog.obsolete.size();
             ++position) {
            const auto& obsolete = catalog.obsolete[position];
            if (auto key = top_index_key(obsolete.unit.language,
                    obsolete.unit.name, obsolete.unit.name_form);
                !key.empty()) {
                result.obsolete_named[std::move(key)].emplace_back(
                    position, &obsolete);
            }
            if (auto key = architecture_key(obsolete.unit); !key.empty()) {
                result.obsolete_architectures[std::move(key)].emplace_back(
                    position, &obsolete);
            }
        }
        for (const auto& artifact : catalog.artifacts) {
            for (const auto& owned : artifact.units) {
                const auto& unit = owned.unit;
                if (auto key = top_index_key(
                        unit.language, unit.name, unit.name_form);
                    !key.empty()) {
                    result.named[std::move(key)].push_back(&unit);
                }
                if (auto key = architecture_key(unit); !key.empty()) {
                    result.architectures[std::move(key)].push_back(&unit);
                }
            }
        }
        return result;
    }

    // A VHDL library unit as a message names it.
    std::string described_vhdl_name(const std::string& name,
        const library::VhdlIdentifierForm form)
    {
        return support::encode_vhdl_identifier(
            name, form == library::VhdlIdentifierForm::extended);
    }

    // A requested unit a compile removed as obsolete (IEEE 1076-2019 13.5),
    // with the unit whose re-analysis made it so, in the words of the
    // dependency check (FSIM-WS-002).
    void report_obsolete_unit(diagnostic::Engine& diagnostics,
        const std::string& library, const workspace::ObsoleteUnit& obsolete)
    {
        const auto& unit = obsolete.unit;
        const auto unit_text = unit.kind == "architecture"
            ? "architecture '" + described_vhdl_name(unit.name, unit.name_form)
                + "' of '" + described_vhdl_name(unit.primary_name, unit.primary_name_form)
                + "'"
            : unit.kind + " '" + described_vhdl_name(unit.name, unit.name_form) + "'";
        const auto& dependency = obsolete.dependency;
        const auto dependency_text = dependency.kind == "architecture"
            ? described_vhdl_name(dependency.primary_name, dependency.primary_name_form)
                + "(" + described_vhdl_name(dependency.name, dependency.name_form) + ")"
            : described_vhdl_name(dependency.name, dependency.name_form);
        diagnostics.error("FSIM-WS-002",
            "library '" + library + "' " + unit_text + " must be recompiled: dependency '"
                + obsolete.dependency_library + "." + dependency_text
                + "' has changed or was deleted");
    }

} // namespace

bool workspace_error(diagnostic::Engine& diagnostics, std::string message,
    const std::source_location where)
{
    diagnostics.error("FSIM-WS-001", std::move(message), {}, where);
    return false;
}

std::optional<WorkspaceCatalogs> workspace_catalogs(const workspace::Store& store,
    const workspace::LibraryCatalog* target, diagnostic::Engine& diagnostics,
    const std::unordered_set<std::string>* const library_names)
{
    std::string error;
    // Each catalog is read (and so validated) below, except the target's,
    // which its transaction already holds (gate BE V8).
    auto locations = store.library_locations(
        error, workspace::Store::CatalogCheck::caller_reads);
    if (!locations) {
        workspace_error(diagnostics, std::move(error));
        return std::nullopt;
    }
    WorkspaceCatalogs result;
    if (target) {
        result.push_back(*target);
    }
    if (library_names == nullptr) {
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
    // The named libraries, then the libraries the artifacts read so far
    // depend on, in workspace order each round.
    std::unordered_set<std::string> wanted;
    for (const auto& location : *locations) {
        if (library_names->contains(support::ascii_lower(location.name))) {
            wanted.insert(location.name);
        }
    }
    std::unordered_set<std::string> read;
    if (target) {
        read.insert(target->location.name);
    }
    const auto want_dependencies = [&](const workspace::LibraryCatalog& catalog) {
        for (const auto& artifact : catalog.artifacts) {
            for (const auto& dependency : artifact.dependencies) {
                wanted.insert(dependency.library);
            }
        }
    };
    if (target) {
        want_dependencies(*target);
    }
    for (bool more = true; more;) {
        more = false;
        for (const auto& location : *locations) {
            if (read.contains(location.name) || !wanted.contains(location.name)) {
                continue;
            }
            auto catalog = store.read_library(location.name, error);
            if (!catalog) {
                workspace_error(diagnostics, std::move(error));
                return std::nullopt;
            }
            read.insert(location.name);
            want_dependencies(*catalog);
            result.push_back(std::move(*catalog));
            more = true;
        }
    }
    // In workspace order after the target, as reading every catalog gives
    // them (the environment's object order follows it).
    std::unordered_map<std::string, std::size_t> position;
    for (std::size_t at = 0; at < locations->size(); ++at) {
        position.emplace((*locations)[at].name, at);
    }
    std::stable_sort(result.begin() + (target ? 1 : 0), result.end(),
        [&](const workspace::LibraryCatalog& left, const workspace::LibraryCatalog& right) {
            return position.at(left.location.name) < position.at(right.location.name);
        });
    return result;
}

std::string catalog_dependency_digest(const workspace::ArtifactRecord& artifact)
{
    if (artifact.dependencies.empty()) {
        return { };
    }
    std::vector<std::string> lines;
    lines.reserve(artifact.dependencies.size());
    for (const auto& dependency : artifact.dependencies) {
        lines.push_back(dependency.library + '\x1f'
            + workspace::unit_identity(dependency.unit) + '\x1f'
            + dependency.fingerprint + '\n');
    }
    std::ranges::sort(lines);
    support::Sha256 hash;
    for (const auto& line : lines) {
        hash.update(line);
    }
    return support::Sha256::hex(hash.finish());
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
            auto metadata = artifact::load_object_metadata(selection.path, diagnostics);
            if (!metadata || metadata->compilation_digest != artifact.fingerprint) {
                if (!diagnostics.has_error()) {
                    workspace_error(diagnostics, "compiled object fingerprint differs from the library catalog: " + catalog.location.name + "." + artifact.id);
                }
                return { };
            }
            selection.metadata
                = std::make_shared<const artifact::ObjectMetadata>(std::move(*metadata));
            selection.dependency_digest = catalog_dependency_digest(artifact);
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
                // A unit of another library analyzed again made this one
                // obsolete (IEEE 1076-2019 13.5): the commit that analyzed it
                // records obsolete units of its own library only, so the
                // unit is found here, and reported in the same words.
                if (!artifact.units.empty()) {
                    report_obsolete_unit(diagnostics, catalog.location.name,
                        workspace::ObsoleteUnit { artifact.units.front().unit,
                            dependency.library, dependency.unit });
                    return false;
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

namespace {

// A VHDL package body, which the catalog records as a package unit naming
// its primary unit.
bool vhdl_package_body(const library::UnitIndexEntry& unit)
{
    return unit.language == "vhdl"
        && (unit.kind == "package_body"
            || (unit.kind == "package" && !unit.primary_name.empty()));
}

// An object of another library than the compile's that holds only VHDL
// package bodies. A compile never reads one: a unit depends on the package
// declarations it names, not on their bodies (IEEE 1076-2019 13.5), and the
// declarations of a package body are visible only within it (4.8, 12.2),
// an instance of an uninstantiated package taking its body at elaboration
// (4.9). Elaboration loads the bodies.
bool foreign_package_bodies_only(const workspace::ArtifactRecord& artifact,
    const std::string_view library, const std::string_view work_library)
{
    return library != work_library && !artifact.units.empty()
        && std::ranges::all_of(artifact.units, [](const workspace::OwnedUnit& owned) {
               return vhdl_package_body(owned.unit);
           });
}

} // namespace

void narrow_to_referenced_objects(WorkspaceCatalogs& catalogs,
    const CompileReferences& references, const std::string_view work_library)
{
    const ProviderIndex providers { catalogs };
    const std::vector<std::string> names { references.names.begin(),
        references.names.end() };
    std::unordered_set<const workspace::ArtifactRecord*> selected;
    std::vector<const workspace::ArtifactRecord*> pending;
    const auto select = [&](const workspace::ArtifactRecord* artifact) {
        if (artifact != nullptr && selected.insert(artifact).second) {
            pending.push_back(artifact);
        }
    };
    std::unordered_set<std::string_view> queried;
    for (const auto& catalog : catalogs) {
        const auto& library = catalog.location.name;
        const bool whole = references.whole_libraries.contains(
                               support::ascii_lower(library))
            || (library == work_library
                && references.whole_libraries.contains("work"));
        if (whole) {
            for (const auto& artifact : catalog.artifacts) {
                if (!foreign_package_bodies_only(artifact, library, work_library)) {
                    select(&artifact);
                }
            }
            continue;
        }
        if (references.libraries_by_name && library != work_library
            && !references.names.contains(support::ascii_lower(library))) {
            continue;
        }
        // units_named covers every catalog of the library at once.
        if (!queried.insert(library).second) {
            continue;
        }
        for (const auto& candidate : providers.units_named(library, names)) {
            if (!foreign_package_bodies_only(*candidate.artifact, library, work_library)) {
                select(candidate.artifact);
            }
        }
    }
    while (!pending.empty()) {
        const auto* artifact = pending.back();
        pending.pop_back();
        for (const auto& dependency : artifact->dependencies) {
            select(providers.provider(dependency));
        }
    }
    for (auto& catalog : catalogs) {
        std::erase_if(catalog.artifacts, [&](const workspace::ArtifactRecord& artifact) {
            return artifact.kind == workspace::ArtifactKind::Hdl
                && !selected.contains(&artifact);
        });
    }
}

std::string workspace_bindings_digest(const std::span<const project::Binding> bindings)
{
    // Each binding by its instance path exactly as written: analysis and
    // elaboration decide which instance a path names by the language of
    // each part (support::binding_path_part_names), so any edit of a
    // path's spelling, case included, is another set of bindings.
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
    std::vector<TopIndex> top_indexes;
    top_indexes.reserve(catalogs.size());
    for (const auto& catalog : catalogs) {
        top_indexes.push_back(top_index(catalog));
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
        // A VHDL unit the requested top names that a compile removed as
        // obsolete (13.5): the top itself, or an architecture of the entity
        // it names, when the library holds no other architecture of it.
        const workspace::ObsoleteUnit* obsolete_top { };
        const workspace::ObsoleteUnit* obsolete_architecture { };
        std::string obsolete_top_library;
        std::string obsolete_architecture_library;
        const library::UnitIndexEntry* entity { };
        bool architecture { };
        const auto names_top = [&](const library::UnitIndexEntry& unit) {
            return unit.language == "vhdl"
                ? vhdl_identifier_matches(unit.name, unit.name_form, parsed->name,
                      parsed->name_form)
                : workspace_name_equal(parsed->name, unit.name, unit.language);
        };
        // An architecture of the entity the top names (the one it selects,
        // when it selects one).
        const auto top_architecture = [&](const library::UnitIndexEntry& unit) {
            return unit.language == "vhdl" && unit.kind == "architecture"
                && (parsed->language.empty() || parsed->language == "vhdl")
                && vhdl_identifier_matches(unit.primary_name, unit.primary_name_form,
                    parsed->name, parsed->name_form)
                && (parsed->architecture.empty()
                    || vhdl_identifier_matches(unit.name, unit.name_form,
                        parsed->architecture, parsed->architecture_form));
        };
        // The top's name under the key of each language's identity: the
        // index gives every unit a walk over the catalogs would match.
        const auto vhdl_key = top_index_key("vhdl", parsed->name,
            parsed->name_form);
        const auto other_key = top_index_key({ }, parsed->name,
            parsed->name_form);
        for (std::size_t library = 0; library < catalogs.size(); ++library) {
            const auto& catalog = catalogs[library];
            if (!parsed->library.empty() && parsed->library != catalog.location.name) {
                continue;
            }
            const auto& index = top_indexes[library];
            const auto listed = [](const auto& map, const std::string& key)
                -> const auto* {
                using List = typename std::decay_t<decltype(map)>::mapped_type;
                static const List none;
                if (key.empty()) {
                    return &none;
                }
                const auto found = map.find(key);
                return found != map.end() ? &found->second : &none;
            };
            // The last obsolete top in catalog order (either language).
            const workspace::ObsoleteUnit* last_obsolete_top { };
            std::size_t last_obsolete_position { };
            for (const auto* const list : { listed(index.obsolete_named, vhdl_key),
                     listed(index.obsolete_named, other_key) }) {
                for (const auto& [position, obsolete] : *list) {
                    if (is_top(obsolete->unit) && names_top(obsolete->unit)
                        && (parsed->language.empty()
                            || parsed->language == obsolete->unit.language)
                        && (last_obsolete_top == nullptr
                            || position > last_obsolete_position)) {
                        last_obsolete_top = obsolete;
                        last_obsolete_position = position;
                    }
                }
            }
            if (last_obsolete_top != nullptr) {
                obsolete_top = last_obsolete_top;
                obsolete_top_library = catalog.location.name;
            }
            for (const auto& [position, obsolete] :
                *listed(index.obsolete_architectures, vhdl_key)) {
                if (top_architecture(obsolete->unit)) {
                    obsolete_architecture = obsolete;
                    obsolete_architecture_library = catalog.location.name;
                }
            }
            for (const auto* const unit : *listed(index.architectures, vhdl_key)) {
                architecture = architecture || top_architecture(*unit);
            }
            for (const auto* const list : { listed(index.named, vhdl_key),
                     listed(index.named, other_key) }) {
                for (const auto* const named : *list) {
                    const auto& unit = *named;
                    if (unit.language == "vhdl" && unit.kind == "entity"
                        && names_top(unit)) {
                        entity = &unit;
                    }
                    if (!is_top(unit)
                        || (!parsed->language.empty()
                            && parsed->language != unit.language)
                        || !names_top(unit)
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
        if (candidates.empty() && obsolete_top != nullptr) {
            report_obsolete_unit(diagnostics, obsolete_top_library, *obsolete_top);
            return false;
        }
        if (candidates.size() == 1U && entity != nullptr && !architecture
            && obsolete_architecture != nullptr) {
            report_obsolete_unit(diagnostics, obsolete_architecture_library,
                *obsolete_architecture);
            return false;
        }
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
