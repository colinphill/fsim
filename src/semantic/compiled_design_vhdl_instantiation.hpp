// SPDX-License-Identifier: Apache-2.0
#pragma once

// The generic-mapped package of a package instantiation (IEEE 1076-2019 4.9;
// gate BD2 E3): a copy of the analyzed, typed uninstantiated package whose
// names keep the meaning they have in it.

#include "fsim/semantic/compiled_design.hpp"
#include "fsim/semantic/vhdl_hir.hpp"

#include <span>

#include <optional>
#include <string>
#include <unordered_map>
#include <vector>

namespace fsim::semantic {

struct VhdlInstantiationResult;

/// The actual of one formal generic of the uninstantiated package (6.5.7.2),
/// written at the instantiation and analyzed there, or its default.
struct VhdlGenericActual {
    /// The formal generic declaration of the uninstantiated package.
    DeclarationId formal;
    /// A generic constant's actual expression (the instantiation's own).
    std::optional<ExpressionId> value;
    /// A generic type's actual subtype (6.5.3): the instantiation's
    /// association subtype, its mark resolved at the instantiation.
    std::optional<vhdl::SubtypeIndication> type;
    /// Its type (base type identity).
    vhdl::TypeIdentity type_identity;
    /// The operations of the actual type that the formal type's implicitly
    /// declared "=" and "/=" denote (5.8.2, 6.5.3; project ruling: the
    /// operation of a generic type is the actual's): an explicit function
    /// declared with the actual type, in its region, with the predefined
    /// operation's profile (a homograph hiding the predefined one, 12.3),
    /// by PredefinedOperation.
    std::unordered_map<std::uint8_t, DeclarationId> type_operations;
    /// A generic subprogram's actual (6.5.4, 6.5.6.2).
    std::optional<DeclarationId> subprogram;
    /// Or the predefined operation it denotes, which has no declaration: a
    /// STANDARD function row (16.3) or an implicitly declared operation of
    /// a type (5.x, 9.2), written with operator designator
    /// `subprogram_designator` (calls of the formal in the copy become
    /// operations of that designator, 6.5.4).
    support::StandardDeclaration subprogram_standard { support::StandardDeclaration::none };
    vhdl::PredefinedOperation subprogram_operation { vhdl::PredefinedOperation::none };
    std::string subprogram_designator;
    /// The actual's identifier when it is a function, not an operator
    /// (TO_STRING, MINIMUM, ...): calls of the formal keep their call form,
    /// naming it.
    std::string subprogram_identifier;
    /// A generic package's actual: the instance declaration it denotes
    /// (6.5.5; none for a design-unit instance), and that instance's copy
    /// maps (4.9): its copy of each template declaration, TypeDefinition
    /// and value.
    std::optional<DeclarationId> package;
    const VhdlInstantiationResult* package_copy { };
    /// The actual instance's copied region (a local instance's nested
    /// scope, a design-unit instance's unit scope): the copy declares the
    /// formal package as a declaration denoting that region (6.5.5).
    std::optional<ScopeId> package_region;
    /// A formal copy (6.5.5: an interface package `generic map (<>)` of an
    /// entity, component or block, whose actual is bound at elaboration):
    /// the formal generic is copied as a formal generic, unbound.
    bool keep_formal { };
    /// The formal generic types of the actual instance's template: by the
    /// declaration id value, the subtype its actual is (the instance's copy
    /// `subtype T is <actual>`), and by the TypeDefinition id value, the
    /// actual's type (6.5.5: `g.T` denotes the actual instance's T).
    std::unordered_map<std::uint32_t, const vhdl::SubtypeIndication*> package_type_subtypes;
    std::unordered_map<std::uint32_t, vhdl::TypeIdentity> package_type_identities;
    /// A generic type's anonymous parts (interface_type_part, 6.5.3): each
    /// denotes the corresponding part of the actual type (5.8.8-5.8.10).
    struct Part {
        DeclarationId declaration;
        vhdl::SubtypeIndication type;
        vhdl::TypeIdentity identity;
    };
    std::vector<Part> parts;
};

namespace vhdl_names {
class Types;
}
/// The parts of `actual` that the anonymous parts of formal generic type
/// `formal` denote (6.5.3, 5.8.8-5.8.10), with the subtype indications
/// denoting them.
[[nodiscard]] std::vector<VhdlGenericActual::Part> vhdl_generic_type_parts(
    const CompiledDesign& design, const vhdl_names::Types& types,
    const vhdl::Declaration& formal, const vhdl::TypeIdentity& actual);

struct VhdlPackageInstantiation {
    /// The uninstantiated package's unit and the scope of its declarations.
    UnitId template_unit;
    ScopeId template_scope;
    /// The unit the copies belong to.
    UnitId target_unit;
    /// The scope the copied package region is declared in (a local instance:
    /// the instance declaration's scope); a new scope is made for it.
    std::optional<ScopeId> target_parent;
    /// Or the existing scope that receives the declarations of the
    /// template's unit scope (a design-unit instance: its unit scope).
    std::optional<ScopeId> target_scope;
    /// Its simple name (the instance's identifier).
    std::string name;
    std::vector<VhdlGenericActual> actuals;
    /// For the copy of the uninstantiated package's body: the copies the
    /// package declaration's copy made (VhdlInstantiationResult maps), by
    /// template id value.
    const std::unordered_map<std::uint32_t, std::uint32_t>* declaration_copies { };
    const std::unordered_map<std::uint32_t, std::uint32_t>* type_copies { };
    const std::unordered_map<std::uint32_t, std::uint32_t>* value_copies { };
};

struct VhdlInstantiationResult {
    /// The copied package region.
    ScopeId scope;
    /// Every scope the copy made (the region and those within it).
    std::vector<ScopeId> scopes;
    /// The copies, in template order (declarations of the region and those
    /// within it).
    std::vector<DeclarationId> declarations;
    /// Template declaration id value -> its copy's id value (4.9: the
    /// corresponding declaration of the generic-mapped package).
    std::unordered_map<std::uint32_t, std::uint32_t> origin;
    /// Template TypeDefinition / value id value -> its copy's.
    std::unordered_map<std::uint32_t, std::uint32_t> types;
    std::unordered_map<std::uint32_t, std::uint32_t> values;
};

/// Copies the uninstantiated package's declarative region under the
/// instantiation's generic actuals. Names, overload picks and expression
/// types are those of the template (4.9: "the meaning of any identifier ...
/// is that associated with the corresponding occurrence ... in the
/// uninstantiated package"), with every reference to a template declaration
/// mapped to its copy, to a formal generic mapped to its actual, and to a
/// member of a formal generic package mapped to the actual instance's copy.
/// The template must be analyzed and typed. Returns nullopt with `error` set
/// when the template has a construct the copy does not carry.
[[nodiscard]] std::optional<VhdlInstantiationResult> instantiate_vhdl_package(
    CompiledDesign& design, const VhdlPackageInstantiation& request,
    std::string& error);

class SpecializedHirUnit;
struct SpecializedHirActualIdentity;

/// Substitute mode of the copy engine (6.5.3-6.5.5, 6.5.7.2): for the
/// generic `actuals` of an elaborated design entity, component or block
/// (interface packages associated with actual package instances, generic
/// types, generic subprograms), every record of `units` (entity,
/// architecture) that names a formal is replaced in `specialization` by a
/// copy naming the actual (a member of the actual instance, the actual's
/// subtype and type, the actual type's explicit operation, the actual
/// subprogram); ids are unchanged. Readers then see the actual
/// declarations; the formals themselves (and formal copies) stay, a constant
/// with the subtype of the value its actual was elaborated to.
void substitute_vhdl_interface_actuals(SpecializedHirUnit& specialization,
    std::span<const UnitId> units, std::span<const SpecializedHirActualIdentity> actuals);

/// The subprogram that the subprogram instance `instance` declares (4.4:
/// the instantiation is equivalent to that subprogram's declaration under
/// the generic map): the subprogram of the instance's copy region; nullptr
/// for any other declaration or before the copy is made.
[[nodiscard]] const vhdl::Declaration* vhdl_instance_subprogram(
    const CompiledDesign& design, const vhdl::Declaration& instance);

} // namespace fsim::semantic
