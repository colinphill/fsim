// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "fsim/semantic/compiled_design_resolver.hpp"

#include <optional>

/// What the resolver's components read of a design and of the specialization
/// that is active in it.
namespace fsim::semantic {

[[nodiscard]] inline const Scope* find_scope(const CompiledDesign& design, const ScopeId id)
{
    if (!id.valid() || id.value() >= design.semantics.scopes().size()) {
        return nullptr;
    }
    const auto& candidate = design.semantics.scopes()[id.value()];
    return candidate.id == id ? &candidate : nullptr;
}

// The effective specialization's view of a type, expression or declaration
// when one is active and has it, else the design's.
[[nodiscard]] inline std::optional<CompiledTypeView> find_type(const CompiledDesign& design,
    const SpecializedHirUnit* effective, const TypeId id)
{
    if (effective != nullptr) {
        if (const auto type = effective->find_type(id)) {
            return type;
        }
    }
    return design.find_type(id);
}

[[nodiscard]] inline std::optional<CompiledExpressionView> find_expression(
    const CompiledDesign& design, const SpecializedHirUnit* effective,
    const ExpressionId id)
{
    if (effective != nullptr) {
        if (const auto expression = effective->find_expression(id)) {
            return expression;
        }
    }
    return design.find_expression(id);
}

[[nodiscard]] inline std::optional<CompiledDeclarationView> find_declaration(
    const CompiledDesign& design, const SpecializedHirUnit* effective,
    const DeclarationId id)
{
    if (effective != nullptr) {
        if (const auto declaration = effective->find_declaration(id)) {
            return declaration;
        }
    }
    return design.find_declaration(id);
}

/// The subtype the actual of a formal generic gives it in the active
/// specialization; the actual's declaration first with `prefer_actual_subtype`.
[[nodiscard]] std::optional<vhdl::SubtypeIndication> vhdl_bound_type(
    const CompiledDesign& design, const CompiledDesignResolver& resolver,
    const SpecializedHirUnit* effective, DeclarationId formal,
    bool prefer_actual_subtype);

} // namespace fsim::semantic
