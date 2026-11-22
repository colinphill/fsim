// SPDX-License-Identifier: Apache-2.0
#include "hierarchy_compiled_occurrence.hpp"

#include "elaborator_internal.hpp"

#include <algorithm>

namespace fsim::elaboration::elaboration_detail {
namespace {

struct HirInstanceIdentity {
    semantic::InstanceId instance;
    semantic::ScopeId scope;
    semantic::SourceSpanId source;
    semantic::OriginId origin;
    std::string_view name;
    std::string_view target;
    semantic::CompiledReferenceKind reference_kind;
    bool linkable { true };
    // A direct VHDL entity instantiation: the linker recorded the entity it
    // binds on the instance (`vhdl::Instance::linked_entity`), which is the
    // binding; the reference list is not searched by name again.
    bool entity_binding { };
    std::optional<semantic::UnitId> linked_entity;
};

std::optional<HirInstanceIdentity> hir_instance_identity(
    const semantic::CompiledInstanceView instance) noexcept
{
    if (!instance) {
        return std::nullopt;
    }
    if (instance.systemverilog != nullptr) {
        const auto& record = *instance.systemverilog;
        return HirInstanceIdentity {
            record.id,
            record.scope,
            record.source,
            record.origin,
            record.name,
            record.target.spelling,
            semantic::CompiledReferenceKind::module,
            !record.udp,
            false,
            std::nullopt,
        };
    }
    const auto& record = *instance.vhdl;
    return HirInstanceIdentity {
        record.id,
        record.scope,
        record.source,
        record.origin,
        record.name,
        record.target.spelling,
        record.configuration
            ? semantic::CompiledReferenceKind::configuration
            : semantic::CompiledReferenceKind::entity,
        true,
        !record.component && !record.configuration,
        record.linked_entity,
    };
}

std::string_view unqualified_target(std::string_view target) noexcept
{
    if (const auto open = target.find('(');
        open != std::string_view::npos) {
        target = target.substr(0, open);
    }
    const auto dot = target.rfind('.');
    const auto scope = target.rfind("::");
    const auto separator = scope == std::string_view::npos
        ? dot
        : dot == std::string_view::npos
            ? scope + 1U
            : std::max(dot, scope + 1U);
    return separator == std::string_view::npos
        ? target
        : target.substr(separator + 1U);
}

const semantic::CompiledReference* find_instance_reference(
    const semantic::CompiledDesign& design,
    const HirInstanceIdentity& instance,
    const semantic::UnitId owner) noexcept
{
    const semantic::CompiledReference* source_match = nullptr;
    const semantic::CompiledReference* named_match = nullptr;
    bool ambiguous_source = false;
    bool ambiguous_name = false;
    const auto target = unqualified_target(instance.target);
    // BD2 E1 R1: the references of this owner (the design's index, in
    // table order), not every reference.
    const auto references = design.references();
    for (const auto position : design.references_of(owner)) {
        const auto& reference = references[position];
        if (reference.owner != owner
            || reference.kind != instance.reference_kind
            || reference.source != instance.source) {
            continue;
        }
        if (source_match != nullptr
            && source_match->target != reference.target) {
            ambiguous_source = true;
        } else if (source_match == nullptr) {
            source_match = &reference;
        }
        if (!equal_ignoring_ascii_case(reference.name, target)) {
            continue;
        }
        if (named_match != nullptr
            && named_match->target != reference.target) {
            ambiguous_name = true;
        } else if (named_match == nullptr) {
            named_match = &reference;
        }
    }
    const auto* const result = named_match != nullptr && !ambiguous_name
        ? named_match
        : ambiguous_source ? nullptr : source_match;
    if (semantic::detail::verify_lookup_shadow()) {
        // BD2 E2 shadow (verify only): the 2ca63ec8 loop over every reference.
        const semantic::CompiledReference* old_source = nullptr;
        const semantic::CompiledReference* old_named = nullptr;
        bool old_ambiguous_source = false;
        bool old_ambiguous_name = false;
        for (const auto& reference : design.references()) {
            if (reference.owner != owner
                || reference.kind != instance.reference_kind
                || reference.source != instance.source) {
                continue;
            }
            if (old_source != nullptr
                && old_source->target != reference.target) {
                old_ambiguous_source = true;
            } else if (old_source == nullptr) {
                old_source = &reference;
            }
            if (!equal_ignoring_ascii_case(reference.name, target)) {
                continue;
            }
            if (old_named != nullptr
                && old_named->target != reference.target) {
                old_ambiguous_name = true;
            } else if (old_named == nullptr) {
                old_named = &reference;
            }
        }
        const auto* const old_result
            = old_named != nullptr && !old_ambiguous_name
            ? old_named
            : old_ambiguous_source ? nullptr : old_source;
        if (old_result != result) {
            semantic::detail::lookup_shadow_mismatch(
                "hierarchy_compiled_occurrence.cpp:find_instance_reference: "
                "references of the owner");
        }
    }
    return result;
}

} // namespace

std::optional<HierarchyCompiledOccurrence> resolve_compiled_occurrence(
    const semantic::SpecializedHirUnit& specialization,
    const semantic::CompiledInstanceView instance) noexcept
{
    const auto hir = hir_instance_identity(instance);
    if (!hir || !hir->instance.valid() || !hir->scope.valid()) {
        return std::nullopt;
    }
    const auto& design = specialization.design();
    if (hir->instance.value() >= design.semantics.instances().size()
        || hir->scope.value() >= design.semantics.scopes().size()) {
        return std::nullopt;
    }
    const auto& semantic_instance =
        design.semantics.instances()[hir->instance.value()];
    // Language HIR builders may reuse an existing semantic instance while
    // retaining a language-specific origin for the structural HIR record.
    // The stable occurrence identity is its ID, scope, source, and name; keep
    // the HIR origin below for direct source provenance.
    if (semantic_instance.id != hir->instance
        || semantic_instance.scope != hir->scope
        || semantic_instance.source != hir->source
        || semantic_instance.name != hir->name) {
        return std::nullopt;
    }
    const auto& semantic_scope =
        design.semantics.scopes()[hir->scope.value()];
    if (semantic_scope.id != hir->scope
        || !semantic_scope.unit.valid()) {
        return std::nullopt;
    }

    const semantic::CompiledReference* reference = nullptr;
    std::optional<semantic::CompiledUnitView> linked_target;
    if (hir->entity_binding) {
        if (hir->linked_entity) {
            linked_target = design.find_unit(*hir->linked_entity);
        }
    } else if (hir->linkable) {
        reference = find_instance_reference(
            design, *hir, semantic_scope.unit);
        if (reference != nullptr && reference->target) {
            linked_target = design.find_unit(*reference->target);
        }
    }
    return HierarchyCompiledOccurrence {
        hir->instance,
        hir->scope,
        semantic_scope.unit,
        hir->source,
        hir->origin,
        hir->name,
        hir->target,
        reference,
        linked_target,
    };
}

} // namespace fsim::elaboration::elaboration_detail
