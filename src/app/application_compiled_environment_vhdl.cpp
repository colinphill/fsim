// SPDX-License-Identifier: Apache-2.0
#include "application_compiled_environment_vhdl.hpp"
#include "application_compiled_source.hpp"
#include "application_internal.hpp"

#include "fsim/diagnostic/diagnostic.hpp"
#include "fsim/semantic/compiled_design.hpp"
#include "fsim/semantic/compiled_design_resolver.hpp"
#include "fsim/semantic/vhdl_native_intrinsics.hpp"
#include "fsim/support/vhdl_identifier.hpp"

#include <cstdint>
#include <map>
#include <optional>
#include <set>
#include <string>
#include <string_view>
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

    const vh::Declaration* package_constant(const semantic::CompiledDesign& design,
        const vh::Unit& package, const std::string_view name)
    {
        const auto key = support::canonical_vhdl_spelling(name);
        for (const auto id : package.declarations) {
            const auto* candidate = declaration(design, id);
            if (candidate != nullptr && candidate->form == vh::DeclarationForm::constant
                && support::canonical_vhdl_spelling(candidate->name) == key) {
                return candidate;
            }
        }
        return nullptr;
    }

    bool same_expression(const semantic::CompiledDesign& design,
        const std::optional<semantic::ExpressionId> left,
        const std::optional<semantic::ExpressionId> right)
    {
        if (!left || !right) {
            return left.has_value() == right.has_value();
        }
        using Pair = std::pair<semantic::ExpressionId, semantic::ExpressionId>;
        std::vector<Pair> pending { { *left, *right } };
        std::set<Pair> visited;
        while (!pending.empty()) {
            const auto pair = pending.back();
            pending.pop_back();
            if (pair.first == pair.second || !visited.insert(pair).second) {
                continue;
            }
            const auto a = design.find_expression(pair.first);
            const auto b = design.find_expression(pair.second);
            if (!a || !b || a->vhdl == nullptr || b->vhdl == nullptr) {
                return false;
            }
            const auto& x = *a->vhdl;
            const auto& y = *b->vhdl;
            if (x.kind != y.kind || x.decoded_string != y.decoded_string
                || x.marker != y.marker
                || x.marker_argument != y.marker_argument
                || x.operands.size() != y.operands.size()
                || x.associations.size() != y.associations.size()
                || x.argument_names.size() != y.argument_names.size()) {
                return false;
            }
            if (x.kind == vh::ExpressionKind::string_literal) {
                if (x.text != y.text) {
                    return false;
                }
            } else if (support::canonical_vhdl_spelling(x.text)
                != support::canonical_vhdl_spelling(y.text)) {
                return false;
            }
            for (std::size_t index = 0; index < x.argument_names.size(); ++index) {
                if (support::canonical_vhdl_spelling(x.argument_names[index])
                    != support::canonical_vhdl_spelling(
                        y.argument_names[index])) {
                    return false;
                }
            }
            for (std::size_t index = 0; index < x.operands.size(); ++index) {
                pending.emplace_back(x.operands[index], y.operands[index]);
            }
            for (std::size_t index = 0; index < x.associations.size(); ++index) {
                const auto& x_association = x.associations[index];
                const auto& y_association = y.associations[index];
                if (x_association.choices.size() != y_association.choices.size()
                    || support::canonical_vhdl_spelling(
                           x_association.choice_spelling)
                        != support::canonical_vhdl_spelling(
                            y_association.choice_spelling)) {
                    return false;
                }
                pending.emplace_back(x_association.value, y_association.value);
                for (std::size_t choice = 0; choice < x_association.choices.size(); ++choice) {
                    pending.emplace_back(x_association.choices[choice],
                        y_association.choices[choice]);
                }
            }
        }
        return true;
    }

    bool same_constraints(const semantic::CompiledDesign& design,
        const vh::SubtypeIndication& left, const vh::SubtypeIndication& right)
    {
        if (left.constraints.size() != right.constraints.size()) {
            return false;
        }
        for (std::size_t index = 0; index < left.constraints.size(); ++index) {
            const auto& a = left.constraints[index];
            const auto& b = right.constraints[index];
            if (a.kind != b.kind || a.left != b.left || a.right != b.right
                || a.descending != b.descending || a.null != b.null
                || !same_expression(design, a.left_expression, b.left_expression)
                || !same_expression(design, a.right_expression, b.right_expression)) {
                return false;
            }
        }
        return true;
    }

    bool subtype_conforms(const semantic::CompiledDesign& design,
        const semantic::CompiledDesignResolver& resolver,
        const vh::Declaration& specification, const vh::Declaration& body)
    {
        if (!specification.subtype || !body.subtype) {
            return false;
        }
        const auto& a = *specification.subtype;
        const auto& b = *body.subtype;
        if (!resolver.vhdl_subtype_profiles_match(
                a, specification.scope, b, body.scope)
            || support::canonical_vhdl_spelling(a.type_mark.spelling)
                != support::canonical_vhdl_spelling(b.type_mark.spelling)
            || support::canonical_vhdl_spelling(a.resolution_function.spelling)
                != support::canonical_vhdl_spelling(
                    b.resolution_function.spelling)) {
            return false;
        }
        const auto effective_a = resolver.effective_vhdl_subtype(a, specification.scope).value_or(a);
        const auto effective_b = resolver.effective_vhdl_subtype(b, body.scope).value_or(b);
        return same_constraints(design, effective_a, effective_b);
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

    void validate_constant(const semantic::CompiledDesign& design,
        const vh::Unit& package, const vh::Unit* body,
        const vh::Declaration& specification, diagnostic::Engine& diagnostics,
        std::vector<Completion>& completions, const PackagePass pass)
    {
        const auto* completion = body != nullptr
            ? package_constant(design, *body, specification.name)
            : nullptr;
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
            const semantic::CompiledDesignResolver resolver { design, package.id };
            if (!subtype_conforms(design, resolver, specification, *completion)) {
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

    bool callable_names_conform(const semantic::CompiledDesign& design,
        const vh::Declaration& specification, const vh::Declaration& body,
        const bool lexical)
    {
        const auto& a = *specification.callable;
        const auto& b = *body.callable;
        if (a.pure != b.pure || a.formals.size() != b.formals.size()) {
            return false;
        }
        // Before VHDL-2008 the specifications are formed by the same
        // sequence of lexical elements (IEEE 1076-1993 2.7).
        if (lexical && !a.specification_lexemes.empty()
            && !b.specification_lexemes.empty()
            && a.specification_lexemes != b.specification_lexemes) {
            return false;
        }
        for (std::size_t index = 0; index < a.formals.size(); ++index) {
            const auto* left = declaration(design, a.formals[index]);
            const auto* right = declaration(design, b.formals[index]);
            if (left == nullptr || right == nullptr
                || support::canonical_vhdl_spelling(left->name)
                    != support::canonical_vhdl_spelling(right->name)) {
                return false;
            }
        }
        return true;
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
        if (body == nullptr || !body->callable
            || !callable_names_conform(design, specification, *body,
                package.standard < std::string_view { "2008" })) {
            diagnostics.error("FSIM-FE-VHDECL-004",
                "VHDL package subprogram '" + specification.name
                    + "' has no unique conforming body",
                source_span(design, specification.source));
        }
    }

} // namespace

namespace {

    bool check_vhdl_packages(semantic::CompiledDesign& design,
        diagnostic::Engine& diagnostics, const bool allow_missing_package_bodies,
        const PackagePass pass)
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
                    validate_constant(design, specification, package.body, *item,
                        diagnostics, completions, pass);
                } else if ((item->form == vh::DeclarationForm::function
                               || item->form == vh::DeclarationForm::procedure)
                    && item->callable && !item->callable->defined
                    && conforms(pass)) {
                    validate_callable(design, specification, *item, diagnostics);
                }
            }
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
    const bool allow_missing_package_bodies)
{
    return check_vhdl_packages(design, diagnostics,
        allow_missing_package_bodies, PackagePass::conformance);
}

} // namespace fsim::app::application_detail
