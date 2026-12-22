// SPDX-License-Identifier: Apache-2.0
#include "fsim/semantic/compiled_design_resolver.hpp"
#include "fsim/semantic/compiled_design_specialization.hpp"

#include <algorithm>
#include <optional>
#include <vector>

namespace fsim::semantic {

bool systemverilog_type_signed(const SpecializedHirUnit& unit,
    const sv::TypeReference& type, const std::optional<ScopeId> use_scope)
{
    if (type.signed_value) {
        return true;
    }
    // The type a type parameter of the unit is bound to (6.20.3).
    const CompiledDesignResolver resolver { unit };
    const auto bound = [&](const TypeId id) -> std::optional<sv::TypeReference> {
        const auto definition = unit.find_type(id);
        const auto declaration
            = definition && definition->systemverilog != nullptr
            ? unit.find_declaration(definition->systemverilog->declaration)
            : std::nullopt;
        if (!declaration || declaration->systemverilog == nullptr
            || declaration->systemverilog->form
                != sv::DeclarationForm::type_parameter) {
            return std::nullopt;
        }
        sv::TypeReference named;
        named.target.target = id;
        auto effective
            = resolver.effective_systemverilog_type(named, unit.scope());
        return effective && *effective != named ? effective : std::nullopt;
    };
    const auto scope = use_scope.value_or(unit.scope());
    auto current = type;
    // A type parameter or typedef can name itself again: stop on a repeat.
    std::vector<sv::TypeReference> visited;
    while (!current.signed_value) {
        if (std::ranges::find(visited, current) != visited.end()) {
            return false;
        }
        visited.push_back(current);
        auto next = current.target.target.valid()
            ? bound(current.target.target) : std::nullopt;
        if (!next) {
            next = resolver.effective_systemverilog_type(current, scope);
        }
        if (!next || *next == current) {
            return false;
        }
        current = std::move(*next);
    }
    return true;
}

} // namespace fsim::semantic
