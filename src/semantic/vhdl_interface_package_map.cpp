// SPDX-License-Identifier: Apache-2.0
#include "fsim/semantic/vhdl_interface_package_map.hpp"

#include "fsim/support/symbol.hpp"

#include <algorithm>
#include <vector>

namespace fsim::semantic {

namespace {

// Region nesting is finite (a copy never contains itself); the bound only
// keeps a malformed table from looping.
constexpr unsigned maximum_region_depth = 64U;

} // namespace

std::vector<DeclarationId> VhdlInterfacePackageMap::owners_of(const DeclarationId member) const
{
    // The copy regions around `member` (the design's copy index), innermost
    // first: each is owned by a package instantiation or interface package
    // declaration (an instance unit's region has no owning declaration).
    const auto* const declaration = design_->vhdl_hir.find_declaration(member);
    std::vector<DeclarationId> owners;
    auto scope = declaration != nullptr ? declaration->scope : ScopeId { };
    for (unsigned depth { }; scope.valid() && depth < maximum_region_depth; ++depth) {
        const auto region = design_->vhdl_copy_region(scope);
        if (!region || !region->declaration) {
            break;
        }
        owners.push_back(*region->declaration);
        const auto* const root = design_->find_scope(region->root);
        if (root == nullptr || !root->parent) {
            break;
        }
        scope = *root->parent;
    }
    std::ranges::reverse(owners);
    return owners;
}

std::optional<DeclarationId> VhdlInterfacePackageMap::interface_of(
    const DeclarationId member) const
{
    const auto owners = owners_of(member);
    if (owners.empty()) {
        return std::nullopt;
    }
    const auto* const outermost = design_->vhdl_hir.find_declaration(owners.front());
    // A formal copy is the region of an interface package (6.5.5), which is
    // not itself a copy; a package instance's region is an instance's.
    if (outermost == nullptr || outermost->form != vhdl::DeclarationForm::generic_package
        || outermost->instance_origin) {
        return std::nullopt;
    }
    return owners.front();
}

std::optional<ScopeId> VhdlInterfacePackageMap::region_of(
    const VhdlPackageInstanceActual& instance) const
{
    if (instance.declaration) {
        // A local instance's copy region is the nested scope of its
        // declaration (4.9).
        const auto* const declaration = design_->vhdl_hir.find_declaration(*instance.declaration);
        return declaration != nullptr ? declaration->nested_scope : std::nullopt;
    }
    // A design-unit instance's copies are the declarations of its unit scope.
    const auto unit = design_->find_unit(*instance.unit);
    return unit && unit->identity != nullptr ? std::optional { unit->identity->scope }
                                             : std::nullopt;
}

std::optional<VhdlPackageInstanceActual> VhdlInterfacePackageMap::actual_of_expression(
    const semantic::ExpressionId expression, const VhdlInterfaceActualOf& actual_of) const
{
    const auto* const node = design_->vhdl_hir.find_expression(expression);
    if (node == nullptr || !node->referenced_name) {
        return std::nullopt;
    }
    const auto& name = *node->referenced_name;
    if (!name.selected) {
        // A library-level package instance (a design unit, 4.9): the
        // library unit the name analysis stored, found by the unit name
        // index (no spelling resolution).
        if (name.entity != vhdl::NameEntity::library_unit || !name.entity_unit.valid()
            || !name.entity_library.valid()) {
            return std::nullopt;
        }
        const auto& table = support::SymbolTable::global();
        const auto units = design_->vhdl_hir.units();
        for (const auto position :
            design_->vhdl_units_named_ignoring_case(table.text(name.entity_unit))) {
            const auto& unit = units[position];
            if (unit.package_instance && unit.kind == vhdl::UnitKind::package
                && support::vhdl_symbol(unit.library) == name.entity_library
                && support::vhdl_symbol(unit.name) == name.entity_unit) {
                return VhdlPackageInstanceActual { std::nullopt, unit.id };
            }
        }
        return std::nullopt;
    }
    const auto* const selected
        = design_->vhdl_hir.find_declaration(*node->referenced_name->selected);
    if (selected == nullptr) {
        return std::nullopt;
    }
    if (selected->form == vhdl::DeclarationForm::package_instance) {
        return VhdlPackageInstanceActual { selected->id, std::nullopt };
    }
    // An interface package of the enclosing context forwarded as the actual
    // (6.5.7.2): the instance it is associated with.
    if (selected->form == vhdl::DeclarationForm::generic_package && actual_of) {
        return actual_of(selected->id);
    }
    return std::nullopt;
}

VhdlInterfaceActuals VhdlInterfacePackageMap::instance_actuals(
    const std::span<const vhdl::Association> generic_map,
    const std::span<const DeclarationId> generics, const VhdlInterfaceActualOf& enclosing) const
{
    VhdlInterfaceActuals actuals;
    const auto associate = [&](const DeclarationId formal, const vhdl::Association& association) {
        const auto* const declaration = design_->vhdl_hir.find_declaration(formal);
        if (declaration == nullptr || declaration->form != vhdl::DeclarationForm::generic_package
            || !association.expression) {
            return;
        }
        if (const auto actual = actual_of_expression(*association.expression, enclosing)) {
            actuals.emplace(formal.value(), *actual);
        }
    };
    std::size_t position { };
    for (const auto& association : generic_map) {
        if (association.formal) {
            if (association.formal->selected) {
                associate(*association.formal->selected, association);
            }
        } else if (position < generics.size()) {
            associate(generics[position], association);
        }
        ++position;
    }
    return actuals;
}

VhdlInterfaceActualOf VhdlInterfacePackageMap::actual_of(const VhdlInterfaceActuals& actuals)
{
    return [&actuals](const DeclarationId interface_declaration)
               -> std::optional<VhdlPackageInstanceActual> {
        const auto found = actuals.find(interface_declaration.value());
        return found == actuals.end() ? std::nullopt : std::optional { found->second };
    };
}

std::optional<DeclarationId> VhdlInterfacePackageMap::counterpart(
    const DeclarationId member, const VhdlInterfaceActualOf& actual_of) const
{
    const auto owners = owners_of(member);
    const auto interface_declaration = interface_of(member);
    const auto* const declaration = design_->vhdl_hir.find_declaration(member);
    if (!interface_declaration || !actual_of || declaration == nullptr
        || !declaration->instance_origin) {
        return std::nullopt;
    }
    const auto actual = actual_of(*interface_declaration);
    if (!actual || !*actual) {
        return std::nullopt;
    }
    auto region = region_of(*actual);
    // Each further owner (a kept formal package, or a package instance, of
    // the template) is the declaration of the current region recording the
    // same origin; its nested scope is the next region.
    for (std::size_t link = 1U; region && link < owners.size(); ++link) {
        const auto* const owner = design_->vhdl_hir.find_declaration(owners[link]);
        const auto found = owner != nullptr && owner->instance_origin
            ? design_->vhdl_copy_of(*region, *owner->instance_origin)
            : std::nullopt;
        const auto* const next = found ? design_->vhdl_hir.find_declaration(*found) : nullptr;
        region = next != nullptr ? next->nested_scope : std::nullopt;
    }
    if (!region) {
        return std::nullopt;
    }
    return design_->vhdl_copy_of(*region, *declaration->instance_origin);
}

std::optional<semantic::TypeId> VhdlInterfacePackageMap::counterpart_type(
    const semantic::TypeId type, const VhdlInterfaceActualOf& actual_of) const
{
    const auto* const definition = design_->vhdl_hir.find_type(type);
    if (definition == nullptr || !definition->declaration.valid()) {
        return std::nullopt;
    }
    const auto mapped = counterpart(definition->declaration, actual_of);
    if (!mapped) {
        return std::nullopt;
    }
    const auto* const declaration = design_->vhdl_hir.find_declaration(*mapped);
    if (declaration == nullptr) {
        return std::nullopt;
    }
    // A type declaration's copy declares the type; the copy of a formal
    // generic type is `subtype T is <actual>` (6.5.3): the actual's type.
    if (declaration->form != vhdl::DeclarationForm::subtype && declaration->declared_type) {
        return declaration->declared_type;
    }
    if (declaration->subtype && declaration->subtype->type_mark.target.valid()) {
        return declaration->subtype->type_mark.target;
    }
    return declaration->declared_type;
}

} // namespace fsim::semantic
