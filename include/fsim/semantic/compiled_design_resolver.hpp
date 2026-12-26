// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "fsim/semantic/compiled_design_specialization.hpp"
#include "fsim/support/vhdl_standard_enumeration.hpp"

#include <cstdint>
#include <functional>
#include <optional>
#include <set>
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

using CompiledDeclarationPredicate =
    std::function<bool(const CompiledDeclarationView&)>;

/// The typedef `X::name` selects through type parameter X bound to a class,
/// and the actuals that class's parameters take, which the typedef is
/// resolved and sized under (SpecializedHirUnit::with_class_scope_actuals,
/// gate BD2 K4).
struct CompiledClassScopedTypedef {
    sv::TypeReference type;
    ScopeId scope;
    std::vector<SpecializedHirActualIdentity> actuals;
    // The type parameter X, the class type it denotes where the name is
    // resolved, and the type the typedef declares (its TypeDefinition).
    DeclarationId formal;
    sv::TypeReference owner;
    std::optional<TypeId> declared_type;
};

/// The type of a member of the structure or union `aggregate` names, as a
/// reader that walks the members takes it (IEEE 1800-2023 7.2, 7.3): when
/// `aggregate` was resolved in the unit a class scope's actuals derive
/// (`V::ps_t` with V bound to a class specialization, 8.25.1;
/// sv::TypeReference::class_scope_unit), the member typed in that unit: its
/// bounds folded there and the unit carried, so every resolver resolves it
/// there; otherwise the member as written. Every reader of member types takes
/// them from here (gate BD2 K4: analysis makes no per-specialization copies
/// of member types). It may hold the typed member it points to, so it is
/// neither copied nor moved.
class SystemVerilogMemberType {
public:
    SystemVerilogMemberType(
        const sv::TypeReference& aggregate, const sv::TypeReference& member);
    SystemVerilogMemberType(const SystemVerilogMemberType&) = delete;
    SystemVerilogMemberType& operator=(const SystemVerilogMemberType&) = delete;

    [[nodiscard]] const sv::TypeReference& operator*() const noexcept
    {
        return *type_;
    }
    [[nodiscard]] const sv::TypeReference* operator->() const noexcept
    {
        return type_;
    }

private:
    std::optional<sv::TypeReference> typed_;
    const sv::TypeReference* type_;
};

/// `type` with the names of vectors, of packed arrays and of other types
/// followed (6.18), up to written packed dimensions or to the declaration of
/// a structure, union or enumeration. `Unit` finds a type by its id.
template <typename Unit>
[[nodiscard]] sv::TypeReference follow_packed_typedefs(
    sv::TypeReference type, const Unit& unit)
{
    std::set<TypeId> visited;
    while (type.packed_dimensions.empty() && type.target.target.valid()
        && visited.insert(type.target.target).second) {
        const auto definition = unit.find_type(type.target.target);
        if (!definition || definition->systemverilog == nullptr
            || (definition->systemverilog->form != sv::TypeForm::alias
                && definition->systemverilog->form
                    != sv::TypeForm::packed_integral
                && !sv::declares_named_packed_array(
                    *definition->systemverilog))) {
            break;
        }
        // The definition can be a temporary that holds the base.
        type = sv::TypeReference { definition->systemverilog->base };
    }
    return type;
}

/// The width of the structure `aggregate` names: the sum of its members'
/// (IEEE 1800-2023 7.2.1), each as `width_of` gives it. None when a member has
/// none or the sum is over `limit`.
template <typename WidthOf>
[[nodiscard]] std::optional<std::size_t> packed_structure_bit_width(
    const sv::TypeReference& aggregate,
    const std::vector<sv::PackedMember>& members, const std::size_t limit,
    const WidthOf& width_of)
{
    std::size_t total { };
    for (const auto& member : members) {
        const SystemVerilogMemberType member_type { aggregate, member.type };
        const std::optional<std::size_t> width = width_of(*member_type);
        if (!width || *width == 0U || *width > limit - total) {
            return std::nullopt;
        }
        total += *width;
    }
    return total;
}

/// The unit the expressions written in the structure or union `aggregate`
/// names evaluate in, its member initializers among them (IEEE 1800-2023
/// 7.2.2): the class unit it was resolved in (`V::s_t`, 8.25.1;
/// sv::TypeReference::class_scope_unit), otherwise `unit`.
[[nodiscard]] inline const SpecializedHirUnit& systemverilog_member_unit(
    const sv::TypeReference& aggregate,
    const SpecializedHirUnit& unit) noexcept
{
    const auto* const class_unit = aggregate.class_scope_unit.unit();
    return class_unit != nullptr ? *class_unit : unit;
}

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
    // The STANDARD row (16.3) the name denotes; the one identity of a
    // STANDARD type with no scalar or builtin array identity
    // (FILE_OPEN_STATE, FILE_ORIGIN_KIND).
    support::StandardDeclaration standard_row {
        support::StandardDeclaration::none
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

    friend bool operator==(const CompiledVhdlPackageMember&,
        const CompiledVhdlPackageMember&) = default;
};

/// The package units and declarations the use clauses of a VHDL unit make
/// potentially visible (CompiledDesignResolver::vhdl_use_clause_targets).
struct CompiledVhdlUseClauseTargets {
    std::vector<UnitId> packages;
    std::vector<DeclarationId> declarations;
};

struct CompiledVhdlPackageResolution {
    CompiledResolutionStatus status {
        CompiledResolutionStatus::not_found
    };
    std::vector<CompiledVhdlPackageMember> candidates;

    [[nodiscard]] std::optional<CompiledVhdlPackageMember>
    unique() const;
};

struct CompiledVhdlCallableResolution {
    DeclarationId key;
    DeclarationId body;
    std::optional<DeclarationId> package_instance;
    std::vector<DeclarationId> enclosing_package_instances;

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

/// Non-owning lookup over immutable compiled HIR and, when supplied, one
/// effective specialization, whose actual identities bind every formal a
/// reader sees: instance generics and parameters, derived parameter units
/// and class specialization units alike (gate BD2 K4).
/// Candidate vectors remain available for overload and ambiguity diagnostics.
// Whether the genvar of a loop generate between `use_scope` and the scope
// of a declaration named `name` hides that declaration (IEEE 1800-2017
// 27.4).
[[nodiscard]] bool systemverilog_genvar_hides(const CompiledDesign& design,
    ScopeId use_scope, ScopeId declaration_scope, std::string_view name);

/// Gate BD D6': an elaboration site found no stored result (vhdl::Name::
/// analyzed/selected/overloads/standard, Expression::type/resolved_*, a
/// written type mark) for `text` in an analyzed VHDL unit: an internal
/// error (std::logic_error; owner 11-20, strict default). Recorded first on
/// the vhdl-lookup trace channel (FSIM_TRACE=vhdl-lookup).
void note_vhdl_unstored_reference(
    std::string_view site, std::string_view text, ScopeId scope);

/// The same for a stored Name: a name analysis resolved to an entity
/// without a declaration (vhdl::NameEntity: a served package member, a
/// library unit) is counted and never throws.
void note_vhdl_unstored_name(
    std::string_view site, const vhdl::Name& name, ScopeId scope);

class CompiledDesignResolver final {
public:
    CompiledDesignResolver(const CompiledDesign&, UnitId selected_unit,
        const SpecializedHirUnit* effective = nullptr);
    explicit CompiledDesignResolver(const SpecializedHirUnit&);

    // Gives what the specialization does not know of a VHDL range, such as
    // that of a formal whose actual a caller knows: the value of a bound's
    // expression, and whether the range descends.
    using VhdlRangeDirection = std::function<std::optional<bool>(
        const vhdl::RangeConstraint&)>;
    struct BoundaryFallback {
        std::function<std::optional<std::int64_t>(ExpressionId)> bound;
        VhdlRangeDirection descending;
    };
    // The fallback is borrowed and must outlive this resolver.
    void set_boundary_fallback(const BoundaryFallback* fallback) noexcept
    {
        boundary_fallback_ = fallback;
    }

    [[nodiscard]] std::optional<DeclarationId>
    actual_declaration(DeclarationId formal) const;

    [[nodiscard]] CompiledDeclarationResolution
    resolve_expression_name(ExpressionId,
        const CompiledDeclarationPredicate& predicate = { }) const;

    /// The declarations one retained SystemVerilog name denotes, as
    /// analysis stored them (Name::selected, Name::overloads; gate BD2 K3):
    /// those `predicate` accepts, of declarations in generate blocks the
    /// one the specialization keeps. Never looks the spelling up: a name
    /// with no stored result is not_found, recorded on the sv-lookup trace
    /// channel with `reader`.
    [[nodiscard]] CompiledDeclarationResolution
    resolve_systemverilog_name(const sv::Name&, ScopeId use_scope,
        const CompiledDeclarationPredicate& predicate = { },
        std::string_view reader = "unnamed reader") const;

    /// Analysis only (the binder that stores Name::selected): what one
    /// retained SystemVerilog name denotes by visibility (IEEE 1800-2023
    /// 23.9, 26.3, 3.12.1), checking the parse-time selection against the
    /// imports and compilation-unit declarations that hide it.
    [[nodiscard]] CompiledDeclarationResolution
    analyze_systemverilog_name(const sv::Name&, ScopeId use_scope,
        const CompiledDeclarationPredicate& predicate = { }) const;

    /// Analysis only: whether a genvar of a generate block around
    /// `use_scope` hides the declaration the name selected at parse time
    /// (IEEE 1800-2023 27.4): the name then denotes the genvar.
    [[nodiscard]] bool systemverilog_selection_hidden_by_genvar(
        const sv::Name&, ScopeId use_scope) const;

    /// Resolve the declaration denoted by a SystemVerilog name expression.
    /// Decoded dotted packed aggregate names return their root declaration
    /// after the complete member path has been validated.
    [[nodiscard]] CompiledDeclarationResolution
    resolve_systemverilog_expression(ExpressionId,
        const CompiledDeclarationPredicate& predicate = { }) const;

    /// Resolve the root declaration of a SystemVerilog assignment target,
    /// peeling packed index and slice expressions before name resolution.
    [[nodiscard]] CompiledDeclarationResolution
    resolve_systemverilog_target(ExpressionId,
        const CompiledDeclarationPredicate& predicate = { }) const;

    /// `name` by its identifiers (`m`, `p::m`, `lib::p::m`, `C::m`; gate
    /// BE R5). The string_view form names one identifier, never split.
    [[nodiscard]] CompiledDeclarationResolution
    resolve_systemverilog(const support::ScopedName& name, ScopeId use_scope,
        const CompiledDeclarationPredicate& predicate = { },
        std::optional<ScopeId> stop_scope = std::nullopt,
        std::uint64_t source_order = 0U) const;
    [[nodiscard]] CompiledDeclarationResolution
    resolve_systemverilog(std::string_view identifier, ScopeId use_scope,
        const CompiledDeclarationPredicate& predicate = { },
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
    /// The same for a receiver already bound to its declaration (an
    /// interface port, a virtual interface variable or property), through
    /// the nested interface instances `steps` names in turn (`vif.sub.f`,
    /// IEEE 1800-2023 25.3, 25.9; gate BE R5).
    [[nodiscard]] CompiledDeclarationResolution
    resolve_systemverilog_interface_member(DeclarationId receiver,
        std::span<const std::string> steps, std::string_view member,
        const CompiledDeclarationPredicate& predicate = { },
        std::string_view generic_interface = { }) const;

    /// The type of an object that may designate an interface: the virtual
    /// interface type a typedef names (IEEE 1800-2023 6.18, 25.9), else the
    /// declared type.
    [[nodiscard]] std::optional<sv::TypeReference> interface_object_type(
        const sv::Declaration& declaration) const;

    /// Resolve the constant-expression declaration classes with their shared
    /// semantic rank: enumeration literals hide parameters/localparams;
    /// duplicate declarations at the winning rank remain ambiguous.
    [[nodiscard]] CompiledDeclarationResolution
    resolve_systemverilog_constant(
        const support::ScopedName& name, ScopeId use_scope,
        std::uint64_t source_order = 0U) const;
    [[nodiscard]] CompiledDeclarationResolution
    resolve_systemverilog_constant(
        std::string_view identifier, ScopeId use_scope,
        std::uint64_t source_order = 0U) const;

    [[nodiscard]] CompiledDeclarationResolution
    resolve_systemverilog_named_type(
        const support::ScopedName& name, ScopeId use_scope,
        std::uint64_t source_order = 0U) const;
    [[nodiscard]] CompiledDeclarationResolution
    resolve_systemverilog_named_type(
        std::string_view identifier, ScopeId use_scope,
        std::uint64_t source_order = 0U) const;

    /// What a type mark written in an analyzed unit denotes, as compile-time
    /// name analysis stored it (gate BD D3/D6', IEEE 1076-2019 12.3, 12.4):
    /// the STANDARD type or subtype (Name::standard, 16.3) or the type of the
    /// declaration it selects. No value when `use_scope`'s unit is not
    /// analyzed or the mark carries no stored result; no type mark is looked
    /// up by its spelling (gate BD2 K3).
    ///
    /// A STANDARD row has no model `type`, by construction rather than by
    /// omission (gate BD2 K3): STD.STANDARD is served by the compiler, so no
    /// design holds a declaration of it. The precompiled STD library carries
    /// TEXTIO and ENV only, a project cannot compile into STD (FSIM-WS-001),
    /// and a row is never a TypeDefinition; the row (with its scalar or
    /// builtin array identity) is the type's one identity, and a reader
    /// needing a TypeId target has none to look up, by spelling or
    /// otherwise.
    [[nodiscard]] std::optional<CompiledVhdlTypeIdentityResolution>
    stored_vhdl_type_identity(const vhdl::Name& mark, ScopeId use_scope) const;

    /// Whether `scope` belongs to a VHDL unit compile-time analysis
    /// resolved (vhdl::Unit::analyzed; gate BD D3/D4): its names and
    /// expressions carry stored results.
    [[nodiscard]] bool vhdl_scope_analyzed(ScopeId scope) const;

    /// The operator name of a unary/binary `expression` of an analyzed unit
    /// whose operation compile-time typing decided (12.5): the written
    /// operator symbol, analyzed, selecting the stored declaration (none
    /// for a predefined operation: only implicit operations / STANDARD rows
    /// apply). Otherwise the expression's referenced name unchanged (or the
    /// operator text when it has none).
    [[nodiscard]] vhdl::Name stored_vhdl_operator_name(
        const vhdl::Expression& expression) const;

    /// The same for a subtype indication: its written type mark, else the
    /// type its type mark targets.
    [[nodiscard]] std::optional<CompiledVhdlTypeIdentityResolution>
    stored_vhdl_type_identity(
        const vhdl::SubtypeIndication& subtype, ScopeId use_scope) const;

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

    /// `X::name` where type parameter X is bound to a class, or
    /// `C #(...)::name` written with the class's actuals: the typedef that
    /// class declares, to be resolved in the unit its actuals derive (IEEE
    /// 1800-2023 8.25.1). The one class-scope path (owner Q-m45-25 R3b).
    [[nodiscard]] std::optional<CompiledClassScopedTypedef>
    systemverilog_class_scoped_typedef(
        const sv::TypeReference&, ScopeId use_scope) const;

    /// The class handle type of the class whose class_declaration_identity
    /// is `identity` (Name::selected_class: a class name as a type actual,
    /// IEEE 1800-2023 8.25), written at `source`.
    [[nodiscard]] std::optional<sv::TypeReference>
    systemverilog_class_handle_type(
        std::string_view identity, SourceSpanId source) const;

    /// The type a dependent name `V::t` (V a type parameter, analysis marks
    /// it Name::class_scoped) denotes in this resolver's specialization,
    /// where V is bound (IEEE 1800-2023 8.25.1, 6.20.3): the typedef of the
    /// class V's actual binds, resolved in that class's specialization unit
    /// and sized there, so the type means the same in any unit it is passed
    /// to. None when V is not bound here.
    [[nodiscard]] std::optional<sv::TypeReference>
    systemverilog_dependent_type(const sv::Name&, ScopeId use_scope) const;

    /// The class scope a name `X::n` (or `X::c::n`) selects its last
    /// segment in, where X is the type parameter `formal` analysis stored as
    /// the name's qualifier (gate BD2 K3): the class X's actual binds in this
    /// resolver's specialization (IEEE 1800-2023 8.25.1), then each nested
    /// class the middle segments name (8.23). `member` views `spelling`.
    /// None when X is not visible at `use_scope` or binds no class here.
    struct DependentClassScope {
        const sv::ClassDeclaration* bound { };
        const sv::ClassDeclaration* scope { };
        std::string member;
        sv::TypeReference owner;
    };
    [[nodiscard]] std::optional<DependentClassScope>
    systemverilog_dependent_class_scope(DeclarationId formal,
        const support::ScopedName& path, std::uint64_t source_order,
        ScopeId use_scope, std::string_view reader) const;

    /// The declared type `declared` (at `declared_scope`) of a member of
    /// the class whose canonical identity is `declaring` (a property, a
    /// method's return type) as a value of the class handle type
    /// `receiver` sees it (IEEE 1800-2023 8.25, 8.13): resolved in the unit
    /// the receiver's actuals derive along its extends clauses up to
    /// `declaring`. None when no actual binds on the way (the declared type
    /// holds) or `declaring` is not the receiver's class or a base of it.
    [[nodiscard]] std::optional<sv::TypeReference>
    systemverilog_receiver_member_type(const sv::TypeReference& receiver,
        std::string_view declaring, const sv::TypeReference& declared,
        ScopeId declared_scope) const;
    /// The class among the class of the handle type `receiver` and its
    /// bases (IEEE 1800-2023 8.13) that `accepts`, nearest first: a base
    /// named by a type parameter (`extends T`) is the class the receiver's
    /// actuals bind T to (8.25). Null when none accepts. `self`: the
    /// receiver is `this` (8.11) of the specialization this resolver's unit
    /// binds, which binds the class's own parameters.
    [[nodiscard]] const sv::ClassDeclaration* systemverilog_receiver_class(
        const sv::TypeReference& receiver,
        const std::function<bool(const sv::ClassDeclaration&)>& accepts,
        bool self = false) const;

    /// The actuals the class type `owner` (`E#(e_t)`) binds the parameters
    /// of its class `declaration` to, for the unit its members resolve in
    /// (SpecializedHirUnit::with_class_scope_actuals, IEEE 1800-2023 8.25).
    /// A parameter left to its default has none.
    [[nodiscard]] std::vector<SpecializedHirActualIdentity>
    systemverilog_class_scope_actuals(const sv::ClassDeclaration& declaration,
        const sv::TypeReference& owner) const;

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
    /// specialization's generic-type and interface-package actuals.  Array
    /// and record layouts are completed when every residual bound is
    /// locally static.
    [[nodiscard]] std::optional<vhdl::SubtypeIndication>
    effective_vhdl_subtype(
        const vhdl::SubtypeIndication&, ScopeId use_scope) const;

    /// Whether a range descends (5.2.1); of a range written as a name, the
    /// range it denotes decides (16.2.3). None when only run time knows.
    /// `elaborated` answers for the range the declarations leave open, which
    /// may be reached through others (`subtype ix is natural range x'range`).
    [[nodiscard]] std::optional<bool> vhdl_range_descending(
        const vhdl::RangeConstraint&,
        const VhdlRangeDirection& elaborated = { }) const;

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
    /// lexical/package visibility and the specialization's generic actuals.
    /// A disengaged result means that the pair is not an array pair or
    /// still has a residual shape; false identifies a complete,
    /// incompatible shape.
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
    /// `package`: `p`, or `lib::p` as analysis bound it (gate BE R5).
    [[nodiscard]] CompiledDeclarationResolution
    resolve_systemverilog_package_member(std::string_view library,
        const support::ScopedName& package, std::string_view member,
        const CompiledDeclarationPredicate& predicate = { }) const;
    [[nodiscard]] CompiledDeclarationResolution
    resolve_systemverilog_package_member(std::string_view library,
        std::string_view package, std::string_view member,
        const CompiledDeclarationPredicate& predicate = { }) const;

    /// Resolve SystemVerilog let declarations with the same lexical,
    /// package-qualified, import, and re-export ordering as declarations.
    [[nodiscard]] CompiledSystemVerilogLetResolution
    resolve_systemverilog_let(const support::ScopedName& name,
        ScopeId use_scope, std::uint64_t source_order) const;

    [[nodiscard]] CompiledSystemVerilogLetResolution
    resolve_systemverilog_package_let(std::string_view library,
        const support::ScopedName& package, std::string_view member) const;
    [[nodiscard]] CompiledSystemVerilogLetResolution
    resolve_systemverilog_package_let(std::string_view library,
        std::string_view package, std::string_view member) const;

    /// Resolve class names with the same lexical/import/package-export
    /// precedence as ordinary SystemVerilog declarations.
    [[nodiscard]] CompiledSystemVerilogClassResolution
    resolve_systemverilog_class(const support::ScopedName& name, ScopeId use_scope,
        std::uint64_t source_order = 0U) const;
    [[nodiscard]] CompiledSystemVerilogClassResolution
    resolve_systemverilog_class(std::string_view identifier, ScopeId use_scope,
        std::uint64_t source_order = 0U) const;

    [[nodiscard]] CompiledSystemVerilogClassResolution
    resolve_systemverilog_package_class(std::string_view library,
        const support::ScopedName& package, std::string_view member) const;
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

    /// The declarations analysis stored on an analyzed name, as package
    /// members (gate BD2 K3: a member of a package instance is its 4.9 copy,
    /// which analysis selects; no generic environment, no spelling lookup).
    /// Nothing for a name analysis did not resolve.
    [[nodiscard]] CompiledVhdlPackageResolution
    resolve_vhdl_package_members(const vhdl::Name&, ScopeId use_scope,
        const CompiledDeclarationPredicate& predicate = { }) const;

    /// Complete a generic type actual's subtype indication where it is
    /// written: the type its mark denotes when analysis selected none
    /// (including a member of a package instance a use clause makes
    /// visible), and the provided type that type is.
    void complete_vhdl_type_actual(
        vhdl::SubtypeIndication& subtype, ScopeId scope) const;

    /// The library package unit that the interface-package actual
    /// `actual` names, as name analysis stored it, when no package instance
    /// declaration does: a library-level instance of a generic package is
    /// itself a package unit (IEEE 1076-2008 6.5.5, 6.5.7.2), whose members
    /// are the members of the interface package. Null when the actual names
    /// no such unit.
    [[nodiscard]] const vhdl::Unit* vhdl_library_package_actual(
        ExpressionId actual) const;
    /// Whether the name, as name analysis stored it, denotes an
    /// uninstantiated generic package (4.9): a library package unit or a
    /// package declaration with a generic clause.
    [[nodiscard]] bool vhdl_names_generic_package_template(
        const vhdl::Name& name) const;

    /// What the use clauses of `lookup_unit` and of its primary unit make
    /// potentially visible (IEEE 1076-2019 12.4), with the use clauses of
    /// every context declaration their context references name (13.4,
    /// transitively), as compile-time name analysis stored them (gate BD2
    /// K3): the package units a clause `L.P.all` names and the declarations
    /// a clause `L.P.X` names, each once, in clause order. No clause is
    /// read by its spelling; a clause analysis did not resolve adds nothing.
    [[nodiscard]] CompiledVhdlUseClauseTargets vhdl_use_clause_targets(
        const vhdl::Unit& lookup_unit) const;

    /// The compiler-provided type a retained type declaration is (16.4,
    /// 16.7, 16.8): its simple name in the package that declares it.
    [[nodiscard]] CompiledVhdlProvidedType vhdl_provided_type_of(
        TypeId type) const;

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

    /// Whether two callables conform (IEEE 1076-2019 4.10) after the
    /// specialization's generic type actuals are applied: both functions or
    /// both procedures, each parameter of the same class and mode and of
    /// the same subtype (vhdl_subtype_profiles_match), and, with
    /// `include_function_result`, the same result subtype.
    [[nodiscard]] bool vhdl_callable_profile_matches(
        DeclarationId expected, DeclarationId candidate,
        bool include_function_result = true) const;

    /// Canonical interface-package checks over compiled HIR and the active
    /// specialization environment.
    [[nodiscard]] bool vhdl_package_templates_match(
        DeclarationId expected, DeclarationId actual) const;
    /// Whether the package instance `actual` conforms to the generic map of
    /// the interface package `expected` (IEEE 1076-2008 6.5.7.2). The formal
    /// map is read in `formal_side`, the specialization of the unit that
    /// declares `expected` (its generic actuals bind the earlier generics
    /// the map reads, 6.5.6.2), or in this resolver's when null; the
    /// actual's map is read in this resolver's.
    [[nodiscard]] bool vhdl_package_generic_maps_match(
        DeclarationId expected, DeclarationId actual,
        const SpecializedHirUnit* formal_side = nullptr) const;

    /// Interface procedure actuals are required to be time-free and may not
    /// perform signal assignment. This walks nested HIR statements.
    [[nodiscard]] bool vhdl_procedure_is_time_free(
        DeclarationId procedure) const;

    [[nodiscard]] std::optional<CompiledUnitView>
    find_systemverilog_package(std::string_view library,
        const support::ScopedName& package) const;
    [[nodiscard]] std::optional<CompiledUnitView>
    find_systemverilog_package(std::string_view library,
        std::string_view name) const;

private:
    // The class among `start` and its bases (extends clauses, IEEE
    // 1800-2023 8.13) that `stop` accepts, and the actuals the class type
    // `owner` of `start` and the clauses bind on the way, each clause's
    // folded in the unit the actuals so far derive (8.25). `self`: `owner`
    // is `this` of the specialization of `start` this resolver's unit binds.
    struct ClassChainScope {
        const sv::ClassDeclaration* declaring { };
        std::vector<SpecializedHirActualIdentity> actuals;
    };
    [[nodiscard]] std::optional<ClassChainScope>
    systemverilog_class_chain_scope(const sv::ClassDeclaration& start,
        const sv::TypeReference& owner,
        const std::function<bool(const sv::ClassDeclaration&)>& stop,
        bool self = false) const;
    // The class unit `actuals` derive from this resolver's unit; null when
    // there are none.
    [[nodiscard]] std::shared_ptr<const SpecializedHirUnit>
    derive_class_scope_unit(
        std::span<const SpecializedHirActualIdentity> actuals) const;
    /// `stored_declaration`: the declaration the reference names, as analysis
    /// stored it (a scoped name's type-parameter qualifier, gate BD2 K3),
    /// selected instead of looking the reference's spelling up.
    [[nodiscard]] std::optional<sv::TypeReference> systemverilog_type(
        const sv::TypeReference&, ScopeId use_scope, bool keep_renaming,
        std::optional<DeclarationId> stored_declaration = std::nullopt) const;
    [[nodiscard]] std::optional<bool> vhdl_array_shapes_match(
        const vhdl::SubtypeIndication& left, ScopeId left_scope,
        const vhdl::SubtypeIndication& right, ScopeId right_scope,
        bool compare_lengths) const;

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

    // Whether results read only the design and the specialization, so the
    // specialization's memo can keep them.
    [[nodiscard]] bool resolutions_memoizable() const noexcept;


    const CompiledDesign* design_ { };
    const SpecializedHirUnit* effective_ { };
    // effective_ when it is a class unit (sv::ClassScopeUnit) this resolver
    // resolves in: a class scope whose actuals it already binds selects in
    // it again, not in a unit derived from it (resolution is idempotent).
    std::shared_ptr<const SpecializedHirUnit> class_unit_;
    UnitId selected_unit_;
    const BoundaryFallback* boundary_fallback_ { };
    mutable std::vector<ExpressionId> resolving_expression_names_;
};

/// Whether a value of `type`, named in `use_scope` (the unit's scope when
/// none), is signed: a typedef, enumeration or type parameter has the sign of
/// the type it names (IEEE 1800-2023 6.18, 6.19, 6.20.3).
[[nodiscard]] bool systemverilog_type_signed(const SpecializedHirUnit& unit,
    const sv::TypeReference& type,
    std::optional<ScopeId> use_scope = std::nullopt);

/// CompiledDesignResolver::vhdl_range_descending of a range of the unit, or
/// of the design outside any specialization.
[[nodiscard]] std::optional<bool> vhdl_range_descending(
    const SpecializedHirUnit&, const vhdl::RangeConstraint&,
    const CompiledDesignResolver::VhdlRangeDirection& elaborated = { });
[[nodiscard]] std::optional<bool> vhdl_range_descending(
    const CompiledDesign&, const vhdl::RangeConstraint&);

/// The effective subtype a VHDL object declaration gives its object, in the
/// scope that declares it.
[[nodiscard]] inline std::optional<vhdl::SubtypeIndication>
vhdl_declared_subtype(const SpecializedHirUnit& specialization,
    const vhdl::Declaration& declaration)
{
    return declaration.subtype
        ? CompiledDesignResolver { specialization }.effective_vhdl_subtype(
              *declaration.subtype, declaration.scope)
        : std::nullopt;
}

/// The declaration that gives a VHDL constant its value: the full
/// declaration, in the package body, of a deferred constant (IEEE 1076-2019
/// 6.4.2.2), and any other declaration itself.
[[nodiscard]] inline std::optional<CompiledDeclarationView>
vhdl_full_declaration(const SpecializedHirUnit& specialization,
    const DeclarationId id)
{
    const auto declaration = specialization.find_declaration(id);
    if (declaration && declaration->vhdl != nullptr
        && declaration->vhdl->deferred && !declaration->vhdl->initializer
        && declaration->vhdl->completion) {
        return specialization.find_declaration(*declaration->vhdl->completion);
    }
    return declaration;
}

/// The subtype a qualified expression or external name names (9.3.5, 8.7):
/// the type or subtype declaration analysis resolved its type mark to (6.3,
/// 12.3, 12.4), which keeps its own constraint; a mark that denotes a
/// compiler-provided type keeps its written name.
[[nodiscard]] inline std::optional<vhdl::SubtypeIndication> vhdl_marked_subtype(
    const SpecializedHirUnit& specialization,
    const vhdl::Expression& expression)
{
    if (!expression.qualified_type_mark) {
        return std::nullopt;
    }
    const auto& mark = *expression.qualified_type_mark;
    vhdl::SubtypeIndication subtype;
    subtype.type_mark.spelling = mark.spelling;
    if (mark.analyzed) {
        // The mark's stored result (12.3, 12.4): a STANDARD row has no
        // declaration to take a target from.
        subtype.written_type_mark = mark;
    }
    if (mark.selected) {
        if (const auto declaration
            = specialization.find_declaration(*mark.selected);
            declaration && declaration->vhdl != nullptr
            && declaration->vhdl->declared_type) {
            subtype.type_mark.target = *declaration->vhdl->declared_type;
        }
    }
    return subtype;
}

} // namespace fsim::semantic
