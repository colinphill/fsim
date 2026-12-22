// SPDX-License-Identifier: Apache-2.0
#include "fsim/semantic/systemverilog_enumeration_methods.hpp"

#include "fsim/semantic/compiled_design_resolver.hpp"
#include "fsim/semantic/compiled_design_specialization.hpp"
#include "fsim/support/builtin_method.hpp"

#include <algorithm>
#include <cstddef>
#include <utility>

namespace fsim::semantic {

const std::vector<sv::EnumerationLiteral>*
systemverilog_enumeration_literals(
    const SpecializedHirUnit& unit, const DeclarationId declaration)
{
    const auto record = unit.find_declaration(declaration);
    if (!record || record->systemverilog == nullptr) {
        return nullptr;
    }
    std::optional<TypeId> type;
    if (record->systemverilog->type) {
        // A typedef of the compilation unit or a package is resolved
        // by name.
        auto reference = *record->systemverilog->type;
        if (!reference.target.target.valid()) {
            if (const auto effective = CompiledDesignResolver { unit }
                    .effective_systemverilog_type(
                        reference, record->systemverilog->scope)) {
                reference = *effective;
            }
        }
        if (reference.target.target.valid()) {
            type = reference.target.target;
        }
    }
    if (!type && record->systemverilog->declared_type) {
        type = record->systemverilog->declared_type;
    }
    std::vector<std::uint32_t> visited_types;
    while (type) {
        if (std::ranges::find(visited_types, type->value())
            != visited_types.end()) {
            return nullptr;
        }
        visited_types.push_back(type->value());
        const auto definition = unit.find_type(*type);
        if (!definition || definition->systemverilog == nullptr) {
            return nullptr;
        }
        if (definition->systemverilog->form
            == sv::TypeForm::enumeration) {
            return &definition->systemverilog->enumeration_literals;
        }
        if (definition->systemverilog->form != sv::TypeForm::alias
            || !definition->systemverilog->base.target.target.valid()) {
            return nullptr;
        }
        type = definition->systemverilog->base.target.target;
    }
    return nullptr;
}

std::optional<SystemVerilogEnumerationMethods>
systemverilog_enumeration_methods(
    const SpecializedHirUnit& unit, const sv::Expression& name)
{
    if (name.kind != sv::ExpressionKind::name || !name.hierarchical
        || name.hierarchical->start != sv::HierarchicalStart::data_object
        || name.hierarchical->components.size() < 2U) {
        return std::nullopt;
    }
    SystemVerilogEnumerationMethods result;
    result.declaration = name.hierarchical->declaration;
    using Method = support::BuiltinMethod;
    const auto& components = name.hierarchical->components;
    for (std::size_t index { 1U }; index < components.size(); ++index) {
        const auto method
            = support::builtin_method_named(components[index].name.spelling);
        // name() and num() give no enumerated value to call another on.
        const bool ends = method == Method::name || method == Method::num;
        if (!components[index].indices.empty()
            || (ends && index + 1U != components.size())
            || (!ends && method != Method::first && method != Method::last
                && method != Method::next && method != Method::prev)) {
            return std::nullopt;
        }
        result.methods.push_back(method);
    }
    return systemverilog_enumeration_literals(unit, result.declaration)
            != nullptr
        ? std::optional { std::move(result) } : std::nullopt;
}

} // namespace fsim::semantic
