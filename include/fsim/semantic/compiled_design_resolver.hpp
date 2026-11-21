// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "fsim/semantic/compiled_design_specialization.hpp"
#include "fsim/support/vhdl_standard_enumeration.hpp"

#include <cstdint>
#include <functional>
#include <optional>
#include <span>
#include <string_view>
#include <unordered_map>
#include <vector>

namespace fsim::semantic {

enum class CompiledResolutionStatus : std::uint8_t {
    not_found,
    unique,
    ambiguous,
    invalid,
};

/// One parser-independent actual binding. The same record is used by
/// specialization overlays and by nested generic callable/package frames so
/// formal-to-actual forwarding has one semantic representation.
struct CompiledActualBinding {
    DeclarationId formal;
    std::optional<ExpressionId> expression;
    std::optional<DeclarationId> actual_declaration;
    std::optional<sv::TypeReference> systemverilog_type;
    std::optional<vhdl::SubtypeIndication> vhdl_type;

    friend bool operator==(const CompiledActualBinding&,
        const CompiledActualBinding&) = default;
};

using CompiledBindingFrame = std::vector<CompiledActualBinding>;
using CompiledDeclarationPredicate =
    std::function<bool(const CompiledDeclarationView&)>;

/// The typedef `X::name` selects through type parameter X bound to a class,
/// and the frame binding that class's parameters to its actuals.
struct CompiledClassScopedTypedef {
    sv::TypeReference type;
    ScopeId scope;
    CompiledBindingFrame frame;
};

/// A VHDL type, subtype or generic type declaration.
[[nodiscard]] inline bool is_vhdl_type_declaration(
    const CompiledDeclarationView& candidate) noexcept
{
    return candidate.vhdl != nullptr
        && (candidate.vhdl->form == vhdl::DeclarationForm::type
            || candidate.vhdl->form == vhdl::DeclarationForm::subtype
            || candidate.vhdl->form == vhdl::DeclarationForm::generic_type);
}

/// A VHDL declaration that denotes a type.
[[nodiscard]] inline bool declares_vhdl_type(
    const CompiledDeclarationView& candidate) noexcept
{
    return candidate.vhdl != nullptr
        && candidate.vhdl->declared_type.has_value();
}

struct CompiledDeclarationResolution {
    CompiledResolutionStatus status {
        CompiledResolutionStatus::not_found
    };
    std::vector<DeclarationId> candidates;

    [[nodiscard]] std::optional<DeclarationId> unique() const noexcept;
};

/// Compiler-owned STD.STANDARD scalar base types whose declarations may be
/// absent from compiled HIR. This transient resolver identity is separate
/// from the persisted HIR builtin-array identity enum.
enum class CompiledVhdlStandardScalarIdentity : std::uint8_t {
    none,
    bit,
    boolean,
    character,
    file_open_kind,
    file_open_status,
    integer,
    range_direction,
    real,
    severity_level,
    time,
};

/// The predefined subtypes of STD.STANDARD's scalar types (IEEE 1076-2019
/// 16.3): NATURAL and POSITIVE of INTEGER, DELAY_LENGTH of TIME.
enum class CompiledVhdlStandardScalarSubtype : std::uint8_t {
    none,
    natural,
    positive,
    delay_length,
};

/// The simple name of the declaration of STD.STANDARD a scalar identity
/// denotes (IEEE 1076-2019 16.3): its type, or the predefined subtype of it.
[[nodiscard]] constexpr std::string_view vhdl_standard_scalar_declaration_name(
    const CompiledVhdlStandardScalarIdentity identity,
    const CompiledVhdlStandardScalarSubtype subtype
    = CompiledVhdlStandardScalarSubtype::none) noexcept
{
    using Identity = CompiledVhdlStandardScalarIdentity;
    using Subtype = CompiledVhdlStandardScalarSubtype;
    switch (subtype) {
    case Subtype::natural: return "natural";
    case Subtype::positive: return "positive";
    case Subtype::delay_length: return "delay_length";
    case Subtype::none: break;
    }
    switch (identity) {
    case Identity::bit: return "bit";
    case Identity::boolean: return "boolean";
    case Identity::character: return "character";
    case Identity::file_open_kind: return "file_open_kind";
    case Identity::file_open_status: return "file_open_status";
    case Identity::range_direction: return "range_direction";
    case Identity::integer: return "integer";
    case Identity::real: return "real";
    case Identity::severity_level: return "severity_level";
    case Identity::time: return "time";
    case Identity::none: break;
    }
    return { };
}

/// A type or subtype whose declaration the compiler provides (see
/// vhdl::ProvidedType).
using CompiledVhdlProvidedType = vhdl::ProvidedType;

/// The simple name of the declaration a provided type identity denotes in
/// its package (the resolved form for a vector type).
[[nodiscard]] constexpr std::string_view vhdl_provided_type_name(
    const CompiledVhdlProvidedType type) noexcept
{
    using Type = CompiledVhdlProvidedType;
    switch (type) {
    case Type::none: return { };
    case Type::boolean: return "boolean";
    case Type::bit: return "bit";
    case Type::character: return "character";
    case Type::severity_level: return "severity_level";
    case Type::integer: return "integer";
    case Type::natural: return "natural";
    case Type::positive: return "positive";
    case Type::real: return "real";
    case Type::time: return "time";
    case Type::delay_length: return "delay_length";
    case Type::file_open_kind: return "file_open_kind";
    case Type::file_open_status: return "file_open_status";
    case Type::range_direction: return "range_direction";
    case Type::string: return "string";
    case Type::bit_vector: return "bit_vector";
    case Type::boolean_vector: return "boolean_vector";
    case Type::integer_vector: return "integer_vector";
    case Type::real_vector: return "real_vector";
    case Type::time_vector: return "time_vector";
    case Type::std_ulogic: return "std_ulogic";
    case Type::std_logic: return "std_logic";
    case Type::std_ulogic_vector: return "std_ulogic_vector";
    case Type::std_logic_vector: return "std_logic_vector";
    case Type::numeric_std_unsigned:
    case Type::numeric_bit_unsigned:
    case Type::std_logic_arith_unsigned: return "unsigned";
    case Type::numeric_std_signed:
    case Type::numeric_bit_signed:
    case Type::std_logic_arith_signed: return "signed";
    case Type::sfixed: return "sfixed";
    case Type::ufixed: return "ufixed";
    case Type::ieee_float: return "float";
    case Type::textio_line: return "line";
    case Type::textio_text: return "text";
    case Type::textio_side: return "side";
    case Type::textio_width: return "width";
    case Type::textio_line_vector: return "line_vector";
    }
    return { };
}

struct CompiledVhdlTypeIdentityResolution {
    CompiledResolutionStatus status {
        CompiledResolutionStatus::not_found
    };
    std::optional<TypeId> type;
    vhdl::BuiltinTypeIdentity builtin_type {
        vhdl::BuiltinTypeIdentity::none
    };
    CompiledVhdlStandardScalarIdentity standard_scalar_type {
        CompiledVhdlStandardScalarIdentity::none
    };
    // The subtype of `standard_scalar_type` the name denotes, when it
    // denotes one of STANDARD's predefined subtypes.
    CompiledVhdlStandardScalarSubtype standard_scalar_subtype {
        CompiledVhdlStandardScalarSubtype::none
    };
};

struct CompiledSystemVerilogLetResolution {
    CompiledResolutionStatus status {
        CompiledResolutionStatus::not_found
    };
    std::vector<const sv::LetDeclaration*> candidates;

    [[nodiscard]] const sv::LetDeclaration* unique() const noexcept;
};

struct CompiledSystemVerilogClassResolution {
    CompiledResolutionStatus status {
        CompiledResolutionStatus::not_found
    };
    std::vector<const sv::ClassDeclaration*> candidates;

    [[nodiscard]] const sv::ClassDeclaration* unique() const noexcept;
};

struct CompiledSystemVerilogClassPropertyResolution {
    CompiledResolutionStatus status {
        CompiledResolutionStatus::not_found
    };
    std::vector<const sv::ClassProperty*> candidates;

    [[nodiscard]] const sv::ClassProperty* unique() const noexcept;
};

struct CompiledSystemVerilogClassMethodResolution {
    CompiledResolutionStatus status {
        CompiledResolutionStatus::not_found
    };
    std::vector<const sv::ClassMethod*> candidates;

    [[nodiscard]] const sv::ClassMethod* unique() const noexcept;
};

struct CompiledVhdlPackageMember {
    DeclarationId member;
    std::optional<DeclarationId> package_instance;
    // The package instances whose templates declare `package_instance`,
    // outermost first (`g1.nb.m`: g1), each elaborated per enclosing
    // instance (IEEE 1076-2008 4.9).
    std::vector<DeclarationId> enclosing_package_instances;
    UnitId template_unit;
    CompiledBindingFrame generic_bindings;

    friend bool operator==(const CompiledVhdlPackageMember&,
        const CompiledVhdlPackageMember&) = default;
};

struct CompiledVhdlPackageResolution {
    CompiledResolutionStatus status {
        CompiledResolutionStatus::not_found
    };
    std::vector<CompiledVhdlPackageMember> candidates;

    [[nodiscard]] std::optional<CompiledVhdlPackageMember>
    unique() const;
};

/// A package instance's template and its generic map bound to the template's
/// generics (IEEE 1076-2008 4.9).
struct CompiledVhdlPackageInstanceBinding {
    UnitId template_unit;
    CompiledBindingFrame generic_bindings;
};

struct CompiledVhdlCallableResolution {
    DeclarationId key;
    DeclarationId body;
    std::optional<DeclarationId> package_instance;
    std::vector<DeclarationId> enclosing_package_instances;
    CompiledBindingFrame generic_bindings;

    friend bool operator==(const CompiledVhdlCallableResolution&,
        const CompiledVhdlCallableResolution&) = default;
};

struct CompiledVhdlCallableResolutionResult {
    CompiledResolutionStatus status {
        CompiledResolutionStatus::not_found
    };
    std::vector<CompiledVhdlCallableResolution> candidates;

    [[nodiscard]] std::optional<CompiledVhdlCallableResolution>
    unique() const;
};

/// Put callable resolutions in deterministic order and collapse declaration
/// aliases which denote the same executable body in the same instantiated
/// package and generic environment. Distinct bodies remain distinct overloads.
void normalize_vhdl_callable_resolutions(
    std::vector<CompiledVhdlCallableResolution>&);

struct CompiledVhdlDuplicateCallableProfile {
    DeclarationId first;
    DeclarationId duplicate;
    bool function { };
};

/// Non-owning lookup over immutable compiled HIR and, when supplied, one
/// effective specialization. Binding frames are ordered outermost to
/// innermost; the newest frame has precedence over the specialization overlay.
/// Candidate vectors remain available for overload and ambiguity diagnostics.
// Whether the genvar of a loop generate between `use_scope` and the scope
// of a declaration named `name` hides that declaration (IEEE 1800-2017
// 27.4).
[[nodiscard]] bool systemverilog_genvar_hides(const CompiledDesign& design,
    ScopeId use_scope, ScopeId declaration_scope, std::string_view name);

/// Gate BD D6': an elaboration site found no stored result (vhdl::Name::
/// analyzed/selected/overloads/standard, Expression::type/resolved_*, a
/// written type mark) for `text` in an analyzed VHDL unit: an internal
/// error (std::logic_error; owner 11-20, strict default). Recorded first in
/// FSIM_D6_LOOKUP_CENSUS=<file> when set.
void note_vhdl_unstored_reference(
    std::string_view site, std::string_view text, ScopeId scope);

/// The same for a stored Name: a name analysis exempted (owner 11-20:
/// package instances, projected packages; vhdl::AnalysisExemption) is
/// counted as recorded BD2 residue and never throws.
void note_vhdl_unstored_name(
    std::string_view site, const vhdl::Name& name, ScopeId scope);

class CompiledDesignResolver final {
public:
    CompiledDesignResolver(const CompiledDesign&, UnitId selected_unit,
        const SpecializedHirUnit* effective = nullptr,
        std::span<const CompiledBindingFrame> binding_frames = { });
    explicit CompiledDesignResolver(const SpecializedHirUnit&,
        std::span<const CompiledBindingFrame> binding_frames = { });

    // Folds a VHDL bound expression the specialization cannot evaluate,
    // such as an attribute of a formal whose actual a caller knows.
    using BoundaryFallback
        = std::function<std::optional<std::int64_t>(ExpressionId)>;
    // The fallback is borrowed and must outlive this resolver.
    void set_boundary_fallback(const BoundaryFallback* fallback) noexcept
    {
        boundary_fallback_ = fallback;
    }

    [[nodiscard]] std::optional<DeclarationId>
    actual_declaration(DeclarationId formal) const;

    [[nodiscard]] CompiledDeclarationResolution
    resolve_expression_name(ExpressionId,
        const CompiledDeclarationPredicate& predicate = { },
        bool systemverilog_same_library_fallback = true) const;

    /// Resolve one retained SystemVerilog name, preferring valid linked
    /// identities before applying lexical and package visibility.
    [[nodiscard]] CompiledDeclarationResolution
    resolve_systemverilog_name(const sv::Name&, ScopeId use_scope,
        const CompiledDeclarationPredicate& predicate = { },
        bool same_library_fallback = true) const;

    /// Resolve the declaration denoted by a SystemVerilog name expression.
    /// Decoded dotted packed aggregate names return their root declaration
    /// after the complete member path has been validated.
    [[nodiscard]] CompiledDeclarationResolution
    resolve_systemverilog_expression(ExpressionId,
        const CompiledDeclarationPredicate& predicate = { },
        bool same_library_fallback = true) const;

    /// Resolve the root declaration of a SystemVerilog assignment target,
    /// peeling packed index and slice expressions before name resolution.
    [[nodiscard]] CompiledDeclarationResolution
    resolve_systemverilog_target(ExpressionId,
        const CompiledDeclarationPredicate& predicate = { },
        bool same_library_fallback = true) const;

    [[nodiscard]] CompiledDeclarationResolution
    resolve_systemverilog(std::string_view name, ScopeId use_scope,
        const CompiledDeclarationPredicate& predicate = { },
        bool same_library_fallback = true,
        std::optional<ScopeId> stop_scope = std::nullopt,
        std::uint64_t source_order = 0U) const;

    /// Resolve a callable or signal selected through an interface instance or
    /// interface port. A selected modport restricts the visible member set.
    [[nodiscard]] CompiledDeclarationResolution
    resolve_systemverilog_interface_member(std::string_view receiver,
        std::string_view member, ScopeId use_scope,
        const CompiledDeclarationPredicate& predicate = { },
        // The interface type bound to a generic `interface` port, which
        // the port declaration itself does not name (IEEE 1800-2017 25.4).
        std::string_view generic_interface = { }) const;

    /// Resolve the constant-expression declaration classes with their shared
    /// semantic rank: enumeration literals hide parameters/localparams;
    /// duplicate declarations at the winning rank remain ambiguous.
    [[nodiscard]] CompiledDeclarationResolution
    resolve_systemverilog_constant(
        std::string_view name, ScopeId use_scope,
        bool same_library_fallback = false,
        std::uint64_t source_order = 0U) const;

    [[nodiscard]] CompiledDeclarationResolution
    resolve_systemverilog_named_type(
        std::string_view name, ScopeId use_scope,
        bool same_library_fallback = true,
        std::uint64_t source_order = 0U) const;

    /// Resolve a VHDL named type through source-stable identity, lexical and
    /// associated-entity visibility, package use clauses, and generic-package
    /// instances. Ambiguous names deliberately have no selected result.
    [[nodiscard]] std::optional<TypeId> resolve_vhdl_named_type(
        std::string_view spelling,
        std::optional<ScopeId> owner_scope = std::nullopt) const;

    /// Resolve a source-declared VHDL type first, preserving ambiguity, then
    /// an exact compiler-owned STD.STANDARD type identity from the owning
    /// unit's predefined environment. Unqualified scalar fallback
    /// respects the context-declaration and package-STANDARD exceptions to
    /// implicit visibility. Scalar identities are transient and do not alter
    /// the persisted HIR builtin-array schema.
    [[nodiscard]] CompiledVhdlTypeIdentityResolution
    resolve_vhdl_type_identity(
        std::string_view spelling,
        std::optional<ScopeId> owner_scope = std::nullopt) const;

    /// What a type mark written in an analyzed unit denotes, as compile-time
    /// name analysis stored it (gate BD D3/D6', IEEE 1076-2019 12.3, 12.4):
    /// the STANDARD type or subtype (Name::standard, 16.3) or the type of the
    /// declaration it selects. No value when `use_scope`'s unit is not
    /// analyzed or the mark carries no stored result; the caller then has
    /// only its spelling.
    [[nodiscard]] std::optional<CompiledVhdlTypeIdentityResolution>
    stored_vhdl_type_identity(const vhdl::Name& mark, ScopeId use_scope) const;

    /// Whether `scope` belongs to a VHDL unit compile-time analysis
    /// resolved (vhdl::Unit::analyzed; gate BD D3/D4): its names and
    /// expressions carry stored results.
    [[nodiscard]] bool vhdl_scope_analyzed(ScopeId scope) const;

    /// The same for a subtype indication: its written type mark, else the
    /// type its type mark targets.
    [[nodiscard]] std::optional<CompiledVhdlTypeIdentityResolution>
    stored_vhdl_type_identity(
        const vhdl::SubtypeIndication& subtype, ScopeId use_scope) const;

    /// The predefined enumeration type a VHDL type mark denotes when the
    /// compiler provides that type's declaration and the design retains none:
    /// BOOLEAN, BIT or CHARACTER of STD.STANDARD (IEEE 1076-2019 16.3), or
    /// STD_ULOGIC, or its subtype STD_LOGIC, of IEEE.STD_LOGIC_1164 (16.7).
    /// The mark is resolved by the visibility rules at `use_scope` (12.3,
    /// 12.4): a simple name through the implicit context clause (13.2), a use
    /// clause or the package's own region, an expanded name through its
    /// prefix. No value for a mark denoting a retained declaration, whose
    /// type the caller follows, nor for any other type.
    [[nodiscard]] std::optional<support::VhdlIntrinsicEnumeration>
    resolve_vhdl_intrinsic_enumeration(
        std::string_view spelling, ScopeId use_scope) const;

    /// Resolve an unresolved named type through lexical visibility, package
    /// imports, and package re-exports, then apply the active type-parameter
    /// actual or default. The returned reference remains HIR-owned data by
    /// value; ordinary typedef targets stay nominal so callers can inspect
    /// their TypeDefinition without repeating name lookup.
    [[nodiscard]] std::optional<sv::TypeReference>
    effective_systemverilog_type(
        const sv::TypeReference&, ScopeId use_scope) const;
    /// effective_systemverilog_type() that keeps a typedef which renames
    /// another type as itself instead of the renamed type (IEEE 1800-2023
    /// 6.18), for the typedef chains of VPI typespecs (37.25).
    [[nodiscard]] std::optional<sv::TypeReference>
    named_systemverilog_type(
        const sv::TypeReference&, ScopeId use_scope) const;

    /// `X::name` where type parameter X is bound to a class: the typedef
    /// that class declares, to be resolved under the returned frame (IEEE
    /// 1800-2017 8.25.1).
    [[nodiscard]] std::optional<CompiledClassScopedTypedef>
    systemverilog_type_parameter_scoped_typedef(
        const sv::TypeReference&, ScopeId use_scope) const;

    /// Resolve type parameters and aliases to their executable base while
    /// retaining declarators contributed at each use site. Concrete aggregate
    /// identities remain intact so callers can inspect their member layouts.
    /// Unlike effective_systemverilog_type(), this deliberately removes
    /// ordinary typedef identity and is intended for scalar/layout
    /// classification.
    [[nodiscard]] std::optional<sv::TypeReference>
    underlying_systemverilog_type(
        const sv::TypeReference&, ScopeId use_scope) const;

    /// Resolve a VHDL subtype through lexical/package visibility and the
    /// active generic-type and interface-package bindings.  Array and record
    /// layouts are completed when every residual bound is locally static.
    [[nodiscard]] std::optional<vhdl::SubtypeIndication>
    effective_vhdl_subtype(
        const vhdl::SubtypeIndication&, ScopeId use_scope) const;

    /// Resolve a constant object's subtype and infer per-dimension bounds
    /// from a positional nested aggregate when every unconstrained index is
    /// the exact predefined STD.STANDARD NATURAL subtype.
    [[nodiscard]] std::optional<vhdl::SubtypeIndication>
    effective_vhdl_constant_object_subtype(
        DeclarationId, ScopeId use_scope) const;

    /// Resolve an enumeration literal against an expected nominal type.
    /// Context is required because distinct VHDL enumeration types may expose
    /// the same literal spelling in one package.
    [[nodiscard]] std::optional<std::int64_t>
    vhdl_enumeration_literal_ordinal(
        TypeId expected_type, ExpressionId expression) const;

    /// Compare the retained constraints of two array subtypes after applying
    /// lexical/package visibility and active generic bindings.  A disengaged
    /// result means that the pair is not an array pair or still has a
    /// residual shape; false identifies a complete, incompatible shape.
    [[nodiscard]] std::optional<bool> vhdl_array_shapes_match(
        const vhdl::SubtypeIndication& left, ScopeId left_scope,
        const vhdl::SubtypeIndication& right, ScopeId right_scope) const;

    /// Compare array lengths dimension by dimension for parameter value
    /// association. Index bounds and directions may differ; rank must match.
    [[nodiscard]] std::optional<bool> vhdl_array_lengths_match(
        const vhdl::SubtypeIndication& left, ScopeId left_scope,
        const vhdl::SubtypeIndication& right, ScopeId right_scope) const;

    /// Compare complete VHDL subtype profiles through the same effective
    /// generic/package bindings used by callable and hierarchy resolution.
    /// Residual array bounds do not make otherwise conforming profiles
    /// incompatible, while complete array shapes must match exactly.
    [[nodiscard]] bool vhdl_subtype_profiles_match(
        const vhdl::SubtypeIndication& left, ScopeId left_scope,
        const vhdl::SubtypeIndication& right, ScopeId right_scope) const;

    /// Resolve a package member through the package's explicit export graph.
    /// Direct declarations hide re-exported declarations of the same name.
    [[nodiscard]] CompiledDeclarationResolution
    resolve_systemverilog_package_member(std::string_view library,
        std::string_view package, std::string_view member,
        const CompiledDeclarationPredicate& predicate = { }) const;

    /// Resolve SystemVerilog let declarations with the same lexical,
    /// package-qualified, import, and re-export ordering as declarations.
    [[nodiscard]] CompiledSystemVerilogLetResolution
    resolve_systemverilog_let(
        std::string_view name, ScopeId use_scope) const;

    [[nodiscard]] CompiledSystemVerilogLetResolution
    resolve_systemverilog_package_let(std::string_view library,
        std::string_view package, std::string_view member) const;

    /// Resolve class names with the same lexical/import/package-export
    /// precedence as ordinary SystemVerilog declarations.
    [[nodiscard]] CompiledSystemVerilogClassResolution
    resolve_systemverilog_class(std::string_view name, ScopeId use_scope,
        bool same_library_fallback = true,
        std::uint64_t source_order = 0U) const;

    [[nodiscard]] CompiledSystemVerilogClassResolution
    resolve_systemverilog_package_class(std::string_view library,
        std::string_view package, std::string_view member) const;

    /// Canonical identity lookup for lowered class accesses. Optional storage
    /// and callable-kind filters keep static/instance and function/task
    /// selection policy in one place.
    [[nodiscard]] CompiledSystemVerilogClassPropertyResolution
    resolve_systemverilog_class_property(std::string_view identity,
        std::optional<bool> static_storage = std::nullopt) const;

    [[nodiscard]] CompiledSystemVerilogClassMethodResolution
    resolve_systemverilog_class_method(std::string_view identity,
        std::optional<bool> static_method = std::nullopt,
        std::optional<sv::ClassMethodKind> kind = std::nullopt) const;

    [[nodiscard]] CompiledDeclarationResolution
    resolve_vhdl(const vhdl::Name&, ScopeId use_scope,
        const CompiledDeclarationPredicate& predicate = { }) const;

    [[nodiscard]] CompiledVhdlPackageResolution
    resolve_vhdl_package_members(const vhdl::Name&, ScopeId use_scope,
        const CompiledDeclarationPredicate& predicate = { }) const;

    /// Complete a generic type actual's subtype indication where it is
    /// written: the type its mark denotes when analysis selected none
    /// (including a member of a package instance a use clause makes
    /// visible), and the provided type that type is.
    void complete_vhdl_type_actual(
        vhdl::SubtypeIndication& subtype, ScopeId scope) const;

    /// The template and generic bindings of the package instance declared by
    /// `instance`; `use_scope` gives the library of an unprefixed template.
    [[nodiscard]] std::optional<CompiledVhdlPackageInstanceBinding>
    vhdl_package_instance_binding(DeclarationId instance,
        ScopeId use_scope) const;

    /// The library package unit that the interface-package actual
    /// `actual` (`library.package`) names when no package instance
    /// declaration does: a library-level instance of a generic package is
    /// itself a package unit (IEEE 1076-2008 6.5.5, 6.5.7.2), whose members
    /// are the members of the interface package. Null when the actual names
    /// no such unit.
    [[nodiscard]] const vhdl::Unit* vhdl_library_package_actual(
        ExpressionId actual) const;

    /// Return whether a package member is visible from a VHDL unit. Governed
    /// standard packages expose a compact declaration-name surface instead of
    /// synthetic callable declarations; this is the canonical visibility
    /// predicate for both forms.
    [[nodiscard]] bool vhdl_package_member_visible(
        const vhdl::Unit& lookup_unit, const vhdl::Unit& package,
        std::string_view member) const;
    /// The VHDL units (ids, table order, each once) for which
    /// vhdl_package_member_visible(lookup_unit, unit, m) can be true for some
    /// member m: STD.STANDARD, the package of a package body lookup_unit,
    /// and every unit a use clause `L.P.X` / `P.X` of lookup_unit or its
    /// primary unit names (through referenced contexts, as that predicate
    /// visits them). A superset: callers re-apply the predicate (BD2 E1).
    [[nodiscard]] std::vector<UnitId> vhdl_use_clause_package_units(
        const vhdl::Unit& lookup_unit) const;

    /// Return whether a simple library name is directly visible at a VHDL
    /// use site through the implicit STD/WORK libraries, an explicit library
    /// clause, or a referenced context declaration.
    [[nodiscard]] bool vhdl_library_name_visible(
        std::string_view name, ScopeId use_scope) const;

    /// Resolve visibility of a governed standard-package member, including
    /// compiler-owned VHDL-2019 std.env and std.reflection packages which do
    /// not have synthetic owning HIR units.
    [[nodiscard]] bool vhdl_standard_package_member_visible(
        const vhdl::Name&, ScopeId use_scope) const;

    /// Whether the name denotes a member that a projected standard package
    /// (fixed, float, Synopsys, VITAL: VhdlStandardPackageForm::projection)
    /// exports without a declaration in the HIR. The overloads such a use
    /// clause makes visible are then not all enumerable here (gate BD2
    /// gives those packages real declarations).
    [[nodiscard]] bool vhdl_projected_package_member_visible(
        const vhdl::Name&, ScopeId use_scope) const;

    /// Whether a name denotes `member` of the compiler-provided package
    /// `library.package` where it is written (IEEE 1076-2019 12.3, 12.4):
    /// its expanded name `library.package.member`, `package.member` where
    /// the package name is visible, or the simple name made visible by a use
    /// clause that no declaration hides.
    [[nodiscard]] bool vhdl_denotes_provided_package_member(
        std::string_view spelling, std::string_view library,
        std::string_view package, std::string_view member,
        ScopeId use_scope) const;

    /// The compiler-provided type or subtype a type mark denotes where it is
    /// written (IEEE 1076-2019 12.3, 12.4, 16.3-16.8): a type of a retained
    /// copy of a provided package, or one whose declaration is not retained;
    /// none for any other type, a source type of the same simple name
    /// included.
    [[nodiscard]] CompiledVhdlProvidedType resolve_vhdl_provided_type(
        std::string_view spelling, ScopeId use_scope) const;

    /// The compiler-provided type a retained type declaration is (16.4,
    /// 16.7, 16.8): its simple name in the package that declares it.
    [[nodiscard]] CompiledVhdlProvidedType vhdl_provided_type_of(
        TypeId type) const;

    /// Whether a simple name denotes package STD.STANDARD at a use site: a
    /// use clause `use std.standard;` of the unit makes the package name
    /// directly visible and no declaration of that name hides it (IEEE
    /// 1076-2019 12.3, 12.4).
    [[nodiscard]] bool vhdl_standard_package_name_visible(
        std::string_view name, ScopeId use_scope) const;

    /// Return whether an exact compiler-owned package member is imported
    /// into a VHDL use scope. Unlike the generic governed-package query,
    /// this does not accept a same-spelled member from another package.
    [[nodiscard]] bool vhdl_builtin_package_member_imported(
        std::string_view library, std::string_view package,
        std::string_view member, ScopeId use_scope) const;

    /// Whether a use clause of the unit's context (its primary unit's, and the
    /// contexts they reference) names `library.package.member` or
    /// `library.package.all` (IEEE 1076-2019 12.4). Says nothing about
    /// whether the package declares `member`.
    [[nodiscard]] bool vhdl_package_member_use_clause_names(
        std::string_view library, std::string_view package,
        std::string_view member, ScopeId use_scope) const;

    /// Whether `member` of the package is directly visible in `use_scope`
    /// through a use clause and not hidden there (12.3, 12.4): a selected-name
    /// use clause or `.all` names it, and no nonoverloadable declaration of the
    /// designator in a region around the use hides it. With `overloadable`
    /// (a subprogram, operator or enumeration literal) a homograph-free
    /// declaration of an overloadable kind does not hide it. The package may be
    /// compiler-served: the caller says whether it declares the member.
    [[nodiscard]] bool vhdl_package_member_use_visible(
        std::string_view library, std::string_view package,
        std::string_view member, ScopeId use_scope,
        bool overloadable) const;

    /// Return whether a compiler-owned type spelling, whether retained as
    /// `std.env.time_record`, selected, or directly imported,
    /// denotes a visible governed package member in the selected unit's
    /// context.
    [[nodiscard]] bool vhdl_builtin_type_visible(
        std::string_view spelling, ScopeId use_scope) const;

    /// Whether a character literal may denote this enumeration literal
    /// declaration (IEEE 1076-2019 9.3.2, 12.5): the context-typed pass
    /// records the literal's type on the expression, and a same-spelled
    /// literal of another type (a VITAL symbol enumeration's 'Z' beside
    /// STD_ULOGIC's) is a homograph that does not name it. Anything else,
    /// and an expression the pass left untyped, fits.
    [[nodiscard]] bool vhdl_character_literal_fits_context(
        const vhdl::Expression& expression, DeclarationId declaration) const;

    [[nodiscard]] CompiledDeclarationResolution
    resolve_vhdl_callable_candidates(
        const vhdl::Name&, ScopeId use_scope) const;

    [[nodiscard]] CompiledVhdlCallableResolutionResult
    resolve_vhdl_callables(const vhdl::Name&, ScopeId use_scope) const;

    /// Whether `callable`'s parameter and result base types are those of
    /// `signature`, whose type marks are named in `signature_scope` (IEEE
    /// 1076-2008 4.5.3).
    [[nodiscard]] bool vhdl_callable_matches_signature(
        const vhdl::AliasSignature& signature, ScopeId signature_scope,
        DeclarationId callable) const;

    [[nodiscard]] CompiledVhdlCallableResolutionResult
    resolve_vhdl_callable(DeclarationId requested) const;

    /// Resolve a named default callable, or all conforming directly visible
    /// callables when `name` is null (the VHDL box default).
    [[nodiscard]] CompiledVhdlCallableResolutionResult
    resolve_vhdl_default_callable(DeclarationId expected,
        ScopeId use_scope, const vhdl::Name* name = nullptr) const;

    /// Compare callable profiles after applying the active generic type
    /// bindings. This is the canonical profile predicate for visibility,
    /// duplicate-profile, and interface-subprogram binding decisions.
    [[nodiscard]] bool vhdl_callable_profile_matches(
        DeclarationId expected, DeclarationId candidate,
        bool include_function_result = true) const;

    /// Return whether two callable declarations are homographs. Interface
    /// modes and object classes do not distinguish VHDL overload profiles;
    /// unspecified formals overlap every concrete subtype they accept.
    [[nodiscard]] bool vhdl_callable_profiles_homographic(
        DeclarationId left, DeclarationId right) const;

    /// Canonical interface-package checks over compiled HIR and the active
    /// specialization environment.
    [[nodiscard]] bool vhdl_package_templates_match(
        DeclarationId expected, DeclarationId actual) const;
    [[nodiscard]] bool vhdl_package_generic_maps_match(
        DeclarationId expected, DeclarationId actual) const;

    /// Interface procedure actuals are required to be time-free and may not
    /// perform signal assignment. This walks nested HIR statements.
    [[nodiscard]] bool vhdl_procedure_is_time_free(
        DeclarationId procedure) const;

    [[nodiscard]] std::vector<CompiledVhdlDuplicateCallableProfile>
    duplicate_vhdl_callable_profiles(
        std::span<const DeclarationId> declarations) const;

    [[nodiscard]] std::optional<CompiledBindingFrame>
    bind_vhdl_generics(std::span<const DeclarationId> formals,
        std::span<const vhdl::Association> associations,
        ScopeId use_scope = { }) const;

    [[nodiscard]] std::optional<CompiledUnitView>
    find_systemverilog_package(std::string_view library,
        std::string_view name) const;

private:
    [[nodiscard]] bool vhdl_standard_package_member_visible_in(
        const vhdl::Name&, ScopeId use_scope, bool projected_only) const;
    [[nodiscard]] std::optional<sv::TypeReference> systemverilog_type(
        const sv::TypeReference&, ScopeId use_scope, bool keep_renaming) const;
    [[nodiscard]] std::optional<bool> vhdl_array_shapes_match(
        const vhdl::SubtypeIndication& left, ScopeId left_scope,
        const vhdl::SubtypeIndication& right, ScopeId right_scope,
        bool compare_lengths) const;

    [[nodiscard]] bool vhdl_callable_profiles_match(
        DeclarationId expected, DeclarationId candidate,
        bool include_function_result, bool compare_interface_modes) const;

    // SystemVerilog statements with import items that open `scope`, in
    // statement order: the design's lookup index, or a local index built
    // on first use while the design's indexes are stale.
    [[nodiscard]] std::vector<const sv::Statement*>
    systemverilog_import_statements(ScopeId scope) const;

    // effective_vhdl_subtype without the specialization's memo.
    [[nodiscard]] std::optional<vhdl::SubtypeIndication>
    compute_effective_vhdl_subtype(
        const vhdl::SubtypeIndication&, ScopeId use_scope) const;

    // Whether the generate iterations sharing `family` all give the subtype
    // the same effective subtype at `use_scope`.
    [[nodiscard]] bool vhdl_subtype_iteration_independent(
        const vhdl::SubtypeIndication&, ScopeId use_scope,
        detail::ResolutionMemo& family) const;

    // The explicit operators `name` denotes for the actual types of the
    // generic types visible at `use_scope` under the binding frames: those
    // declared with each actual's type in its declarative region (IEEE
    // 1076-2019 5.8, 6.5.3.1, 12.3).
    [[nodiscard]] std::vector<DeclarationId>
    vhdl_generic_type_actual_operations(
        const vhdl::Name& name, ScopeId use_scope) const;

    // Whether results read only the design, the specialization and the
    // binding frames, so the specialization's memo can keep them.
    [[nodiscard]] bool resolutions_memoizable() const noexcept;

    // resolve_vhdl_provided_type without the specialization's memo.
    [[nodiscard]] CompiledVhdlProvidedType compute_provided_type(
        std::string_view spelling, ScopeId use_scope) const;
    // resolve_vhdl_type_identity without the specialization's memo.
    [[nodiscard]] CompiledVhdlTypeIdentityResolution
    compute_vhdl_type_identity(
        std::string_view spelling, std::optional<ScopeId> owner_scope) const;

    const CompiledDesign* design_ { };
    const SpecializedHirUnit* effective_ { };
    UnitId selected_unit_;
    std::span<const CompiledBindingFrame> binding_frames_;
    const BoundaryFallback* boundary_fallback_ { };
    mutable std::vector<ExpressionId> resolving_expression_names_;
};

} // namespace fsim::semantic
