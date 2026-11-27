// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "fsim/diagnostic/diagnostic.hpp"
#include "fsim/semantic/compiled_design.hpp"

#include "fsim/support/symbol.hpp"

#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

// Compile-time VHDL name analysis (gate BD build D3, IEEE 1076-2019 12.1-12.4
// and 8.3): every name of a newly analyzed unit that visibility resolves is
// resolved once, through declarative-region symbol tables keyed by interned
// symbols, and the result is stored in the unit's HIR.
namespace fsim::semantic {

/// A primary unit of a library that the design holds no HIR of (a unit
/// compiled in another VHDL edition, known by its workspace metadata): an
/// expanded name L.U may denote it (13.1, 8.3); nothing it declares is
/// visible.
struct VhdlAvailablePrimary {
    support::SymbolId library;
    support::SymbolId name;
};

/// A project binding of an instance (project::Binding, made by the Tcl
/// configuration command `fsim::bind add INSTANCE ?-target ...?`) as name
/// analysis sees it: the last label of the instance path, and the unit the
/// binding retargets the instance to, by its stored symbols.
struct VhdlInstanceBinding {
    enum class Target : std::uint8_t {
        /// No target (a resolver only): the instance keeps its entity aspect.
        none,
        /// `vhdl:[L.]E[(A)]`: an entity of a VHDL library.
        vhdl,
        /// `sv:` or `systemc:`: a unit that is no VHDL entity.
        foreign,
        /// A target spelled as no unit (elaboration reports it).
        malformed,
    };
    /// The label and the path part before it (invalid for a one-part path)
    /// by their symbols, and as written: a part names an instance label or
    /// unit name of its symbol when support::binding_path_part_names holds
    /// (a VHDL basic identifier ignoring case, any other spelling exactly).
    /// parent_is_top: the parent is the path's first part, the top design
    /// unit, whose units then hold the instance (a longer path's parent is
    /// an instance label, whose unit name analysis does not know).
    support::SymbolId label;
    support::SymbolId parent;
    std::string label_spelling;
    std::string parent_spelling;
    bool parent_is_top { };
    Target target { Target::none };
    /// Target::vhdl: the library logical name written (invalid when none is
    /// written: WORK, 13.2), the entity simple name, and the architecture
    /// simple name (invalid when none is written).
    support::SymbolId library;
    support::SymbolId entity;
    support::SymbolId architecture;
};

/// The VhdlInstanceBinding of a project binding of the instance `instance`
/// (a hierarchical path whose parts are separated by '.') to `target`
/// (`vhdl:`, `sv:` or `systemc:` and the unit; none for a binding with a
/// resolver only).
[[nodiscard]] VhdlInstanceBinding vhdl_instance_binding(
    std::string_view instance, std::optional<std::string_view> target);

/// Resolves every visibility-resolved vhdl::Name of the VHDL units `units` of
/// `design` (the units this compilation analyzed; every other unit of
/// `design` — standard libraries, mapped libraries, primary units of these
/// secondary units — is visible to them as already analyzed):
///  - a name denoting one non-overloadable declaration gets `selected`;
///  - a name denoting overloadable declarations (subprograms, enumeration
///    literals) gets every visible one in `overloads` (`selected` too when
///    exactly one is visible); choosing among them by type is 12.5's
///    business (VhdlResolution), not this pass's.
/// Names resolved by context rather than visibility (record element and
/// formal designators, attribute designators, choices of record aggregates,
/// a physical unit after an abstract literal, labels at their statements,
/// architecture names of binding indications) are left unchanged.
/// Reports FSIM-VHDL-NAME-001 (no visible declaration), FSIM-VHDL-NAME-002
/// (ambiguous: potentially visible through two use clauses, 12.4) and
/// FSIM-VHDL-NAME-003 (an expanded name's prefix has no such member, 8.3).
/// Returns false when it reported an error.
/// `bindings`: the project bindings (project::Binding) that retarget
/// instances at elaboration. The entity aspect of a direct entity
/// instantiation that a binding with a target names is left unresolved (the
/// binding names the unit elaboration instantiates). A binding `TOP.L` names the
/// instance when each of its parts names the instance path's
/// (support::binding_path_part_names). When exactly one binding names it and
/// that binding names a VHDL entity, the instance's formals are that
/// entity's and its box defaults (IEEE 1076-2019 6.5.6.2) are decided at the
/// instantiation, as for an instance of that entity. When two or more name
/// it (paths differing only in case), nothing is decided from any of them:
/// elaboration reports the duplicate (FSIM-ELAB-BIND-010).
/// `library_named_type_marks` (when given) receives every declaration of
/// `units` whose own subtype indication's type mark is a simple name that
/// analysis resolved to a declaration while a library logical name of that
/// designator is visible at the mark (13.2; the check pass decides from the
/// stored result whether the library name hides it, FSIM-ELAB-VHTYPE-006).
[[nodiscard]] bool analyze_vhdl_names(CompiledDesign& design,
    std::span<const UnitId> units, diagnostic::Engine& diagnostics,
    std::span<const VhdlAvailablePrimary> available = { },
    std::span<const VhdlInstanceBinding> bindings = { },
    std::vector<DeclarationId>* library_named_type_marks = nullptr);

/// One position of a parameter and result type profile (IEEE 1076-2019
/// 4.5.1): the base type of the subtype indication written there, by type
/// identity, or an unspecified type indication (5.8), which has the same
/// base type as any for the profile. The one profile equality: name
/// analysis' homographs (12.3) and the resolver's profile matches compare
/// with it.
struct VhdlProfileType {
    vhdl::TypeIdentity type;
    bool unspecified { };
};

/// The profile type of `subtype`; nullopt when its type is not known yet
/// (a mark analysis left unresolved). No spelling is read.
[[nodiscard]] std::optional<VhdlProfileType> vhdl_profile_type(
    const CompiledDesign& design, const vhdl::SubtypeIndication& subtype);

/// 4.5.1: the same base type at one profile position.
[[nodiscard]] bool same_vhdl_profile_type(
    const VhdlProfileType& left, const VhdlProfileType& right) noexcept;

/// IEEE 1076-2019 4.10 lexical conformance of two declarations: a
/// subprogram declaration and its body (a generic subprogram's generic clause
/// included), or a deferred constant and its full declaration (4.8, their
/// subtype indications). They conform when their stored lexical elements
/// (CallableProfile::specification_lexemes, Declaration::subtype_lexemes)
/// are the same sequence, identifiers compared as 15.4 identifiers, apart
/// from the two allowed variations: a numeric literal replaced by one of the
/// same value, and a simple name replaced by an expanded name whose suffix
/// it is (also within a prefix); and when corresponding names are given the
/// same meaning by the visibility rules: each stored analysis result (a type
/// mark's or resolution function's selected declaration or STANDARD row, an
/// expression's resolved declaration) denotes the same declaration, or the
/// corresponding formal or generic of the other specification. An alias or
/// subtype respelling of a type mark does not conform. Profile conformance
/// (a generic subprogram actual, 6.5.6.2) is same_vhdl_profile_type's.
[[nodiscard]] bool vhdl_specifications_conform(const CompiledDesign& design,
    const vhdl::Declaration& left, const vhdl::Declaration& right);

/// The bodies of the generic-mapped packages (IEEE 1076-2019 4.9: the
/// generic-mapped package has a body when the uninstantiated package has
/// one): for every package instantiation of the design (a local
/// instantiation's copy region, a design-unit instantiation's unit) whose
/// uninstantiated package has a body in the design, a copy of that body
/// under the instance's actuals, completing the copied subprograms (4.10)
/// and deferred constants (4.8); instantiations inside a copied body get
/// theirs in turn. Made when the design is elaborated (14.4.1), never
/// stored with a compiled unit: an instantiation depends on the
/// uninstantiated package, not on its body (13.5), so a replaced body is
/// the one elaborated. Returns false when it reported an error.
[[nodiscard]] bool instantiate_vhdl_package_bodies(CompiledDesign& design,
    diagnostic::Engine& diagnostics);

} // namespace fsim::semantic
