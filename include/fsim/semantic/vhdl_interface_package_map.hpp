// SPDX-License-Identifier: Apache-2.0
#pragma once

// Names through an interface package (IEEE 1076-2019 6.5.5; gate BD2 E3
// round B, W4).
//
// Analysis stores a name `p.m` (or `use p.all`) written in a design entity,
// component or block as a member of the FORMAL COPY of the generic package
// `p`: a copy of the uninstantiated package G made in the interface
// declaration's nested scope, every declaration recording the G declaration
// it was copied from (Declaration::instance_origin, 4.9). At elaboration the
// interface package of an instance is associated with an actual package
// instance A (6.5.7.2): a local package instantiation declaration, whose copy
// of G is its nested scope, or a design-unit instance, whose unit
// declarations are the copy. A declaration F of the formal copy denotes the
// declaration of A's copy that records the same G declaration. Nothing here
// reads a spelling, a template name or a binding frame: the mapping is the
// stored origin (CompiledDesign::vhdl_copy_of).

#include "fsim/semantic/compiled_design.hpp"
#include "fsim/semantic/vhdl_hir.hpp"

#include <cstdint>
#include <functional>
#include <optional>
#include <span>
#include <unordered_map>
#include <vector>

namespace fsim::semantic {

/// An actual package instance (6.5.7.2): the package instantiation
/// declaration of a local instance, or the design unit of a library-level
/// one (whose unit declarations are the copies). Exactly one is set.
struct VhdlPackageInstanceActual {
    std::optional<semantic::DeclarationId> declaration;
    std::optional<semantic::UnitId> unit;

    [[nodiscard]] explicit operator bool() const noexcept
    {
        return declaration.has_value() != unit.has_value();
    }
};

/// The actual instance associated with an interface package declaration of
/// the current design entity instance (its generic map's actual); none when
/// the interface is not associated here.
using VhdlInterfaceActualOf = std::function<std::optional<VhdlPackageInstanceActual>(
    semantic::DeclarationId interface_declaration)>;

/// The actual package instances one generic map associates with interface
/// packages, keyed by the interface package declaration (6.5.7.2).
using VhdlInterfaceActuals = std::unordered_map<std::uint32_t, VhdlPackageInstanceActual>;

class VhdlInterfacePackageMap {
public:
    explicit VhdlInterfacePackageMap(const semantic::CompiledDesign& design) noexcept
        : design_ { &design }
    {
    }

    /// The interface package declaration (form generic_package, of an
    /// entity's, a component's or a block header's generic clause) whose
    /// formal copy holds `member`, at any depth of nested regions; none when
    /// `member` is not in a formal copy.
    [[nodiscard]] std::optional<semantic::DeclarationId> interface_of(
        semantic::DeclarationId member) const;

    /// The declaration of the actual instance's copy that corresponds to
    /// `member` of an interface package's formal copy (4.9), or none.
    /// `actual_of` supplies the actual associated with the interface
    /// package. A member of a nested formal copy (a kept formal package q of
    /// the template, with its own formal copy) is found by following, from
    /// the actual's region, the declaration with q's instance_origin and its
    /// nested scope, once per link of the chain.
    [[nodiscard]] std::optional<semantic::DeclarationId> counterpart(
        semantic::DeclarationId member, const VhdlInterfaceActualOf& actual_of) const;

    /// The type a type of a formal copy denotes in the actual instance
    /// (6.5.5): the actual instance's copy of the type declaration (the copy
    /// of a formal generic type is a subtype of the actual: the actual's
    /// type). None when `type` is not a type of a formal copy or has no
    /// counterpart.
    [[nodiscard]] std::optional<semantic::TypeId> counterpart_type(
        semantic::TypeId type, const VhdlInterfaceActualOf& actual_of) const;

    /// The instance an association expression of a generic map denotes: the
    /// stored resolution of its name (a package instantiation declaration,
    /// or an interface package of the enclosing context, which `actual_of`
    /// resolves).
    [[nodiscard]] std::optional<VhdlPackageInstanceActual> actual_of_expression(
        semantic::ExpressionId expression, const VhdlInterfaceActualOf& actual_of) const;

    /// The one environment builder (gate BD2 K2a, D2): the actual instance
    /// each interface package of an instantiated entity or component is
    /// associated with by `generic_map` (6.5.7.2). A named association
    /// reads its formal's stored resolution; a positional one its position
    /// among `generics` (the target's generic formals in order; empty when
    /// the caller does not know the target, positional associations are
    /// then left out). `enclosing` resolves an interface package of the
    /// enclosing context forwarded as the actual.
    [[nodiscard]] VhdlInterfaceActuals instance_actuals(
        std::span<const vhdl::Association> generic_map,
        std::span<const semantic::DeclarationId> generics,
        const VhdlInterfaceActualOf& enclosing) const;

    /// A lookup of `actuals` as a VhdlInterfaceActualOf.
    [[nodiscard]] static VhdlInterfaceActualOf actual_of(const VhdlInterfaceActuals& actuals);

private:
    [[nodiscard]] std::optional<semantic::ScopeId> region_of(
        const VhdlPackageInstanceActual& instance) const;
    // The declarations owning the regions around `member`, outermost first
    // (generic_package and package_instance declarations with a nested
    // scope); empty when none.
    [[nodiscard]] std::vector<semantic::DeclarationId> owners_of(
        semantic::DeclarationId member) const;

    const semantic::CompiledDesign* design_;
};

} // namespace fsim::semantic
