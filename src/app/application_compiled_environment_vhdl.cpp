// SPDX-License-Identifier: Apache-2.0
#include "application_compiled_environment_vhdl.hpp"
#include "application_compiled_source.hpp"
#include "application_internal.hpp"

#include "fsim/diagnostic/diagnostic.hpp"
#include "fsim/semantic/compiled_design.hpp"
#include "fsim/semantic/compiled_design_resolver.hpp"
#include "fsim/semantic/compiled_design_vhdl_analysis.hpp"
#include "fsim/semantic/lookup_verify.hpp"
#include "fsim/semantic/vhdl_native_intrinsics.hpp"
#include "fsim/support/symbol.hpp"
#include "fsim/support/vhdl_identifier.hpp"

#include <cstdint>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>

namespace fsim::app::application_detail {
namespace {

    namespace vh = semantic::vhdl;

    std::string package_key(const vh::Unit& unit)
    {
        const auto library = unit.library.empty()
            ? std::string_view { "work" }
            : std::string_view { unit.library };
        return support::canonical_vhdl_spelling(library) + '\n'
            + support::canonical_vhdl_spelling(unit.name);
    }

    diagnostic::SourceSpan source_span(const semantic::CompiledDesign& design,
        const semantic::SourceSpanId source)
    {
        return compiled_source_span(design.semantics, source);
    }

    const vh::Declaration* declaration(const semantic::CompiledDesign& design,
        const semantic::DeclarationId id)
    {
        const auto found = design.find_declaration(id);
        return found ? found->vhdl : nullptr;
    }

    /// The constant declarations of a package body, by designator (15.4:
    /// one interned symbol per identifier; 4.8: a deferred constant's full
    /// declaration has its identifier), built once per body. Each entry
    /// is the first such declaration of `region` (any region when none).
    using BodyConstants = std::unordered_map<std::uint32_t, const vh::Declaration*>;

    [[nodiscard]] BodyConstants body_constants(const semantic::CompiledDesign& design,
        const std::vector<semantic::DeclarationId>& declarations,
        const std::optional<semantic::ScopeId> region)
    {
        BodyConstants result;
        for (const auto id : declarations) {
            const auto* candidate = declaration(design, id);
            if (candidate != nullptr && candidate->form == vh::DeclarationForm::constant
                && (!region || candidate->scope == *region)) {
                result.try_emplace(vh::declared_identifier_symbol(*candidate).index(), candidate);
            }
        }
        return result;
    }

    [[nodiscard]] const vh::Declaration* body_constant(
        const BodyConstants& constants, const vh::Declaration& specification)
    {
        const auto found = constants.find(vh::declared_identifier_symbol(specification).index());
        return found != constants.end() ? found->second : nullptr;
    }

    struct Package {
        const vh::Unit* specification { };
        const vh::Unit* body { };
    };

    struct Completion {
        semantic::DeclarationId declaration;
        semantic::DeclarationId completion;
        semantic::SourceSpanId source;
    };

    // Which part of the package checks a pass makes (IEEE 1076-2019 4.8):
    // pairing each deferred constant with its full declaration (13.5: the
    // body's analysis reads the completion), and the conformance of the
    // pairs and of the subprogram bodies, decided on what compile-time
    // analysis stored (12.3, 12.4).
    enum class PackagePass : std::uint8_t { completions, conformance, both };

    [[nodiscard]] bool pairs(const PackagePass pass) noexcept
    {
        return pass != PackagePass::conformance;
    }

    [[nodiscard]] bool conforms(const PackagePass pass) noexcept
    {
        return pass != PackagePass::completions;
    }

    // `completion`: the constant declaration of the package body with the
    // specification's identifier, or for a deferred constant of a package
    // that is a declarative item, the full declaration analysis linked.
    void validate_constant(const semantic::CompiledDesign& design,
        const vh::Declaration* completion,
        const vh::Declaration& specification, diagnostic::Engine& diagnostics,
        std::vector<Completion>& completions, const PackagePass pass)
    {
        if (!specification.deferred) {
            if (completion != nullptr && pairs(pass)) {
                diagnostics.error("FSIM-FE-VHDECL-003",
                    "VHDL package body redeclares nondeferred constant '"
                        + specification.name + "' from the package declaration",
                    source_span(design, completion->source));
            }
            return;
        }
        if (completion == nullptr || completion->deferred || !completion->initializer) {
            if (pairs(pass)) {
                diagnostics.error("FSIM-FE-VHDECL-001",
                    "deferred VHDL package constant '" + specification.name
                        + "' has no full declaration in the package body",
                    source_span(design, specification.source));
            }
            return;
        }
        if (conforms(pass)) {
            if (!semantic::vhdl_specifications_conform(design, specification, *completion)) {
                diagnostics.error("FSIM-FE-VHDECL-002",
                    "full declaration of deferred VHDL package constant '"
                        + specification.name
                        + "' does not conform to its subtype indication",
                    source_span(design, completion->source));
                return;
            }
        }
        if (pairs(pass)) {
            completions.push_back({ specification.id, completion->id, completion->source });
        }
    }

    void validate_callable(const semantic::CompiledDesign& design,
        const vh::Unit& package, const vh::Declaration& specification,
        diagnostic::Engine& diagnostics)
    {
        const semantic::CompiledDesignResolver resolver { design, package.id };
        const auto resolution = resolver.resolve_vhdl_callable(specification.id);
        const vh::Declaration* body = nullptr;
        if (resolution.status == semantic::CompiledResolutionStatus::unique
            && resolution.candidates.size() == 1U) {
            body = declaration(design, resolution.candidates.front().body);
        }
        // The body's specification conforms to the declaration's (IEEE
        // 1076-2019 4.10; 1076-1993 2.7).
        if (body == nullptr || !body->callable
            || !semantic::vhdl_specifications_conform(design, specification, *body)) {
            diagnostics.error("FSIM-FE-VHDECL-004",
                "VHDL package subprogram '" + specification.name
                    + "' has no unique conforming body",
                source_span(design, specification.source));
        }
    }

    /// The subprogram bodies of a package body (IEEE 1076-2019 4.8), by
    /// designator (15.4: one symbol per identifier).
    using SubprogramBodies = std::unordered_map<std::uint32_t,
        std::vector<const vh::Declaration*>>;

    [[nodiscard]] SubprogramBodies subprogram_bodies(
        const semantic::CompiledDesign& design, const vh::Unit& body)
    {
        SubprogramBodies result;
        for (const auto id : body.declarations) {
            const auto* item = declaration(design, id);
            if (item != nullptr
                && (item->form == vh::DeclarationForm::function
                    || item->form == vh::DeclarationForm::procedure)
                && item->callable && item->callable->defined) {
                result[vh::declared_identifier_symbol(*item).index()].push_back(item);
            }
        }
        return result;
    }

    /// 4.8, 4.10: the subprogram body of the package body that completes
    /// subprogram declaration `specification` of its package: the one of
    /// its designator and kind whose specification conforms to it. Stored
    /// as the declaration's completion, so the callable resolver reads the
    /// body from the link instead of searching the package body by name
    /// (gate BD2 E5, as analysis links the subprograms of a package that
    /// is a declarative item; REPLAN R6 S5). In verify mode the link is
    /// checked against that search.
    void link_callable(const semantic::CompiledDesign& design,
        const vh::Unit& package, const vh::Declaration& specification,
        const SubprogramBodies& bodies, std::vector<Completion>& completions)
    {
        const auto found = bodies.find(
            vh::declared_identifier_symbol(specification).index());
        const vh::Declaration* linked = nullptr;
        if (found != bodies.end()) {
            for (const auto* const body : found->second) {
                if (body->callable->function == specification.callable->function
                    && semantic::vhdl_specifications_conform(
                        design, specification, *body)) {
                    linked = body;
                    break;
                }
            }
        }
        if (semantic::lookup_verify_enabled()) {
            const semantic::CompiledDesignResolver resolver { design, package.id };
            const auto searched
                = resolver.resolve_vhdl_callable(specification.id).unique();
            const auto* const body = searched
                ? declaration(design, searched->body)
                : nullptr;
            const auto* const conforming = body != nullptr && body->callable
                    && semantic::vhdl_specifications_conform(design, specification, *body)
                ? body
                : nullptr;
            if (conforming != linked) {
                semantic::lookup_mismatch(
                    "application_compiled_environment_vhdl.cpp:link_callable: "
                    "package subprogram completion");
            }
        }
        if (linked != nullptr) {
            completions.push_back({ specification.id, linked->id, linked->source });
        }
    }

    /// The generic subprogram bodies of a package body (IEEE 1076-2019
    /// 4.2.1, 4.8), by designator.
    using TemplateBodies = std::unordered_map<std::uint32_t,
        std::vector<const vh::Declaration*>>;

    [[nodiscard]] TemplateBodies template_bodies(
        const semantic::CompiledDesign& design, const vh::Unit& body)
    {
        TemplateBodies result;
        for (const auto id : body.declarations) {
            const auto* item = declaration(design, id);
            if (item != nullptr
                && (item->form == vh::DeclarationForm::generic_function_template
                    || item->form == vh::DeclarationForm::generic_procedure_template)) {
                result[vh::declared_identifier_symbol(*item).index()].push_back(item);
            }
        }
        return result;
    }

    /// A generic subprogram declared in a package: one of the generic
    /// subprograms of its designator and kind its package body declares is
    /// its body, whose generic list and subprogram specification conform to
    /// it (IEEE 1076-2019 4.8, 4.10), as for a subprogram
    /// (validate_callable).
    void validate_template(const semantic::CompiledDesign& design,
        const vh::Declaration& specification, const TemplateBodies& bodies,
        diagnostic::Engine& diagnostics)
    {
        const auto found = bodies.find(vh::declared_identifier_symbol(specification).index());
        if (found != bodies.end()) {
            for (const auto* body : found->second) {
                if (body->form == specification.form
                    && semantic::vhdl_specifications_conform(design, specification, *body)) {
                    return;
                }
            }
        }
        diagnostics.error("FSIM-FE-VHDECL-004",
            "VHDL package subprogram '" + specification.name
                + "' has no unique conforming body",
            source_span(design, specification.source));
    }

    // Each subprogram a protected type declaration declares has one body in
    // its protected type body whose specification conforms to it (IEEE
    // 1076-2019 5.6.2, 5.6.3, 4.10), decided as a package subprogram's body
    // is (validate_callable): the designator, the profile and the formal
    // names. A body may declare more subprograms, private to it.
    void validate_protected_bodies(const semantic::CompiledDesign& design,
        diagnostic::Engine& diagnostics)
    {
        for (const auto& body : design.vhdl_hir.types()) {
            if (body.form != vh::TypeForm::protected_body
                || !body.base.written_type_mark
                || !body.base.written_type_mark->analyzed
                || !body.base.written_type_mark->selected) {
                continue;
            }
            const auto* const body_declaration = declaration(design, body.declaration);
            // A generic-mapped copy (4.9) is completed as its template is.
            if (body_declaration == nullptr || body_declaration->instance_origin) {
                continue;
            }
            const auto* const scope = design.find_scope(body_declaration->scope);
            const auto unit = scope != nullptr ? design.find_unit(scope->unit) : std::nullopt;
            if (!unit || unit->vhdl == nullptr
                || !unit->vhdl->standard_package_revision.empty()) {
                continue;
            }
            const auto* const type_declaration
                = declaration(design, *body.base.written_type_mark->selected);
            const auto* const type = type_declaration != nullptr
                    && type_declaration->declared_type
                ? design.vhdl_hir.find_type(*type_declaration->declared_type)
                : nullptr;
            if (type == nullptr || type->form != vh::TypeForm::protected_type) {
                continue;
            }
            // The body's subprograms by designator (15.4: one interned
            // symbol per identifier).
            std::unordered_multimap<std::uint32_t, const vh::Declaration*> bodies;
            for (const auto id : body.protected_members) {
                const auto* const candidate = declaration(design, id);
                if (candidate != nullptr && candidate->callable
                    && candidate->callable->defined) {
                    bodies.emplace(vh::declared_identifier_symbol(*candidate).index(), candidate);
                }
            }
            for (const auto id : type->protected_members) {
                const auto* const member = declaration(design, id);
                if (member == nullptr || !member->callable || member->callable->defined
                    || (member->form != vh::DeclarationForm::function
                        && member->form != vh::DeclarationForm::procedure)) {
                    continue;
                }
                std::size_t conforming { };
                const auto [first, last]
                    = bodies.equal_range(vh::declared_identifier_symbol(*member).index());
                for (auto candidate = first; candidate != last; ++candidate) {
                    if (candidate->second->form == member->form
                        && semantic::vhdl_specifications_conform(
                            design, *member, *candidate->second)) {
                        ++conforming;
                    }
                }
                if (conforming != 1U) {
                    diagnostics.error("FSIM-FE-VHDECL-005",
                        std::string { "VHDL protected " }
                            + (member->form == vh::DeclarationForm::function ? "function"
                                                                             : "procedure")
                            + " '" + member->name + "' of protected type '" + type_declaration->name
                            + "' has no unique conforming body in its protected type body",
                        source_span(design, member->source));
                }
            }
        }
    }

    // Gate BD2 E5: each package declaration that is a declarative item
    // (IEEE 1076-2019 4.7: of a package declaration or body, an
    // architecture, a block or generate statement, a process or subprogram)
    // has its package body in the same declarative part (4.8), which
    // completes its deferred constants (VHDECL-001..003) and its subprogram
    // declarations (4.10, VHDECL-004), as for a library package. The body
    // and the completions are the ones compile-time analysis linked
    // (Declaration::completion: name analysis pairs the body with the
    // package, 12.1 d; complete_local_packages); none is found by name.
    // `checked` holds the units whose packages are checked: those whose
    // bodies this compile analyzed (a package declared in a library package
    // declaration has its body in that package's body, 13.5: analyzed
    // with it or later).
    void validate_local_packages(const semantic::CompiledDesign& design,
        diagnostic::Engine& diagnostics,
        const std::unordered_set<std::uint32_t>& checked)
    {
        std::vector<Completion> linked;
        for (const auto& unit : design.vhdl_units()) {
            if (!unit.standard_package_revision.empty()
                || !checked.contains(unit.id.value())) {
                continue;
            }
            const auto* const items = design.vhdl_unit_items(unit.id);
            if (items == nullptr) {
                continue;
            }
            for (const auto position : items->declarations) {
                const auto& package = design.vhdl_hir.declarations()[position];
                // A generic-mapped copy (4.9) is completed as its template.
                if (package.form != vh::DeclarationForm::package_declaration
                    || package.instance_origin || !package.nested_scope) {
                    continue;
                }
                const auto* body = package.completion
                    ? declaration(design, *package.completion)
                    : nullptr;
                if (body != nullptr
                    && (body->form != vh::DeclarationForm::package_body
                        || !body->nested_scope)) {
                    body = nullptr;
                }
                const auto constants = body != nullptr
                    ? body_constants(design, body->children, body->nested_scope)
                    : BodyConstants { };
                // The generic subprogram bodies of the package body, by
                // designator (validate_template, as for a library package).
                TemplateBodies templates;
                if (body != nullptr) {
                    for (const auto id : body->children) {
                        const auto* const candidate = declaration(design, id);
                        if (candidate != nullptr && candidate->scope == *body->nested_scope
                            && (candidate->form == vh::DeclarationForm::generic_function_template
                                || candidate->form
                                    == vh::DeclarationForm::generic_procedure_template)) {
                            templates[vh::declared_identifier_symbol(*candidate).index()].push_back(
                                candidate);
                        }
                    }
                }
                for (const auto id : package.children) {
                    const auto* const item = declaration(design, id);
                    if (item == nullptr || item->scope != *package.nested_scope
                        || item->instance_origin) {
                        continue;
                    }
                    if (item->form == vh::DeclarationForm::constant) {
                        const auto* completion = item->deferred
                            ? (item->completion ? declaration(design, *item->completion)
                                                : nullptr)
                            : body_constant(constants, *item);
                        validate_constant(design, completion, *item, diagnostics, linked,
                            PackagePass::both);
                    } else if ((item->form == vh::DeclarationForm::function
                                   || item->form == vh::DeclarationForm::procedure)
                        && item->callable && !item->callable->defined) {
                        const auto* const completion = item->completion
                            ? declaration(design, *item->completion)
                            : nullptr;
                        // Its body conforms to it (4.10).
                        if (completion == nullptr || !completion->callable
                            || !completion->callable->defined
                            || !semantic::vhdl_specifications_conform(
                                design, *item, *completion)) {
                            diagnostics.error("FSIM-FE-VHDECL-004",
                                "VHDL package subprogram '" + item->name
                                    + "' has no unique conforming body",
                                source_span(design, item->source));
                        }
                    } else if (item->form == vh::DeclarationForm::generic_function_template
                        || item->form == vh::DeclarationForm::generic_procedure_template) {
                        validate_template(design, *item, templates, diagnostics);
                    }
                }
            }
        }
    }

} // namespace

namespace {

    bool check_vhdl_packages(semantic::CompiledDesign& design,
        diagnostic::Engine& diagnostics, const bool allow_missing_package_bodies,
        const PackagePass pass, const std::span<const semantic::UnitId> source_units = { })
    {
        std::map<std::string, Package> packages;
        for (const auto& unit : design.vhdl_units()) {
            if (unit.kind != vh::UnitKind::package
                || !unit.standard_package_revision.empty()) {
                continue;
            }
            auto& package = packages[package_key(unit)];
            if (unit.primary_name.empty()) {
                package.specification = &unit;
            } else {
                package.body = &unit;
            }
        }
        std::vector<Completion> completions;
        for (const auto& [key, package] : packages) {
            if (package.specification == nullptr) {
                if (pairs(pass)) {
                    diagnostics.error("FSIM-FE-VHORDER-002",
                        "VHDL package '" + package.body->library + "."
                            + package.body->name + "' must be analyzed before its body",
                        source_span(design, package.body->source));
                }
                continue;
            }
            const auto& specification = *package.specification;
            if (package.body == nullptr && allow_missing_package_bodies) {
                continue;
            }
            if (package.body != nullptr
                && (specification.standard != package.body->standard
                    || specification.compatibility_profile
                        != package.body->compatibility_profile)) {
                if (pairs(pass)) {
                    diagnostics.error("FSIM-FE-VHORDER-011",
                        "VHDL package body '" + specification.library + "."
                            + specification.name
                            + "' uses a different standard or compatibility profile from its declaration",
                        source_span(design, package.body->source));
                }
                continue;
            }
            const auto bodies = package.body != nullptr && conforms(pass)
                ? template_bodies(design, *package.body)
                : TemplateBodies { };
            const auto constants = package.body != nullptr
                ? body_constants(design, package.body->declarations, std::nullopt)
                : BodyConstants { };
            // Subprogram completions are linked on the analyzed design the
            // elaboration lowers (validate_and_link_vhdl_compiled_environment):
            // the compile-time pairing pass runs before name analysis, when
            // the profiles' type marks are not yet resolved.
            const bool link_subprograms = pass == PackagePass::both;
            const auto subprograms = package.body != nullptr && link_subprograms
                ? subprogram_bodies(design, *package.body)
                : SubprogramBodies { };
            for (const auto id : specification.declarations) {
                const auto* item = declaration(design, id);
                // A copy of a generic-mapped package (IEEE 1076-2019 4.9: a
                // design-unit package instance, or a package instance declared
                // in this package) is completed by the copy of its template's
                // body, not by this package's body; the template body is
                // validated with the template.
                if (item == nullptr || item->instance_origin) {
                    continue;
                }
                if (item->form == vh::DeclarationForm::constant) {
                    validate_constant(design,
                        package.body != nullptr ? body_constant(constants, *item) : nullptr,
                        *item, diagnostics, completions, pass);
                } else if ((item->form == vh::DeclarationForm::function
                               || item->form == vh::DeclarationForm::procedure)
                    && item->callable && !item->callable->defined) {
                    if (conforms(pass)) {
                        validate_callable(design, specification, *item, diagnostics);
                    }
                    if (link_subprograms && package.body != nullptr && !item->completion) {
                        link_callable(design, specification, *item, subprograms,
                            completions);
                    }
                } else if ((item->form == vh::DeclarationForm::generic_function_template
                               || item->form == vh::DeclarationForm::generic_procedure_template)
                    && conforms(pass)) {
                    validate_template(design, *item, bodies, diagnostics);
                }
            }
        }
        if (conforms(pass)) {
            validate_protected_bodies(design, diagnostics);
        }
        // The packages that are declarative items are checked where
        // compile-time analysis linked them, after the analysis of the
        // units that declare them and their bodies (13.5). A library unit
        // keeps no link into another one (a package declared in a library
        // package declaration and its body in the package body): the design
        // an elaboration loads has none until its instance-body copy links
        // them again (complete_local_packages), so the check is not repeated
        // there.
        if (pass == PackagePass::conformance) {
            // The analyzed units other than library package declarations,
            // and the library package declaration of each analyzed package
            // body (13.5).
            std::unordered_set<std::uint32_t> analyzed;
            for (const auto unit : source_units) {
                analyzed.insert(unit.value());
            }
            std::unordered_set<std::uint32_t> checked;
            for (const auto& unit : design.vhdl_units()) {
                if (analyzed.contains(unit.id.value())
                    && !(unit.kind == vh::UnitKind::package && unit.primary_name.empty())) {
                    checked.insert(unit.id.value());
                }
            }
            for (const auto& [key, package] : packages) {
                if (package.specification != nullptr && package.body != nullptr
                    && analyzed.contains(package.body->id.value())) {
                    checked.insert(package.specification->id.value());
                }
            }
            validate_local_packages(design, diagnostics, checked);
        }
        if (diagnostics.has_error()) {
            return false;
        }
        if (!completions.empty()) {
            std::map<semantic::DeclarationId, Completion> indexed;
            for (const auto& completion : completions) {
                indexed.emplace(completion.declaration, completion);
            }
            for (auto& item : design.mutable_vhdl().mutable_declarations()) {
                if (const auto found = indexed.find(item.id); found != indexed.end()) {
                    item.completion = found->second.completion;
                    item.completion_source = found->second.source;
                }
            }
            design.refresh_lookup_indexes();
        }
        return true;
    }

} // namespace

bool validate_and_link_vhdl_compiled_environment(
    semantic::CompiledDesign& design, diagnostic::Engine& diagnostics,
    const bool allow_missing_package_bodies)
{
    return check_vhdl_packages(design, diagnostics,
        allow_missing_package_bodies, PackagePass::both);
}

bool link_vhdl_package_completions(
    semantic::CompiledDesign& design, diagnostic::Engine& diagnostics,
    const bool allow_missing_package_bodies)
{
    return check_vhdl_packages(design, diagnostics,
        allow_missing_package_bodies, PackagePass::completions);
}

bool validate_vhdl_package_conformance(
    semantic::CompiledDesign& design, diagnostic::Engine& diagnostics,
    const bool allow_missing_package_bodies,
    const std::span<const semantic::UnitId> source_units)
{
    return check_vhdl_packages(design, diagnostics,
        allow_missing_package_bodies, PackagePass::conformance, source_units);
}

} // namespace fsim::app::application_detail
