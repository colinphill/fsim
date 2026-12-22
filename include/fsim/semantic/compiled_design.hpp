// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "fsim/semantic/model.hpp"
#include "fsim/semantic/systemverilog_hir.hpp"
#include "fsim/semantic/vhdl_hir.hpp"

#include <functional>
#include <initializer_list>
#include <array>
#include <atomic>
#include <optional>
#include <memory>
#include <set>
#include <mutex>
#include <span>
#include <string>
#include <string_view>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace fsim::semantic {

enum class CompiledReferenceKind : std::uint8_t {
    package,
    import,
    entity,
    architecture,
    module,
    class_declaration,
    configuration,
    bind,
    context,
};

/// Source identity for a package callable whose declaration ID is removed
/// when its caller object is projected. Logical package identity is included
/// because different libraries can provide the same package/member spelling.
struct CompiledSystemVerilogPackageDeclarationIdentity {
    std::string library;
    std::string package;
    sv::DeclarationForm form { sv::DeclarationForm::function };
    std::string name;
    std::string source_digest;
    std::uint64_t source_begin { };
    std::uint64_t source_end { };

    friend auto operator<=>(
        const CompiledSystemVerilogPackageDeclarationIdentity&,
        const CompiledSystemVerilogPackageDeclarationIdentity&) = default;
};

struct CompiledSystemVerilogPackageOverloadIdentity {
    std::uint32_t position { };
    std::optional<DeclarationId> retained_declaration;
    std::optional<CompiledSystemVerilogPackageDeclarationIdentity>
        package_declaration;

    friend auto operator<=>(
        const CompiledSystemVerilogPackageOverloadIdentity&,
        const CompiledSystemVerilogPackageOverloadIdentity&) = default;
};

/// Exact external callable targets associated with one retained HIR callsite.
/// The callsite ID relocates with the consumer object; declaration identities
/// are source-backed and are resolved only after the provider package is linked.
struct CompiledSystemVerilogPackageMemberUse {
    std::optional<ExpressionId> expression;
    std::optional<StatementId> statement;
    bool selected_present { };
    bool selected_complete { true };
    std::optional<DeclarationId> retained_selected;
    std::optional<CompiledSystemVerilogPackageDeclarationIdentity>
        package_selected;
    std::uint32_t overload_count { };
    bool overloads_complete { true };
    std::vector<CompiledSystemVerilogPackageOverloadIdentity> overloads;

    friend auto operator<=>(const CompiledSystemVerilogPackageMemberUse&,
        const CompiledSystemVerilogPackageMemberUse&) = default;
};

/// A type slot of a SystemVerilog HIR record whose stored target is a
/// typedef another library object owns: a package's or a compilation-unit
/// scope's (IEEE 1800-2023 26.3, 3.12.1). Projecting the record's object
/// drops the target (it is not retained there); the link restores it from
/// this anchor (gate BD2 K3), so that no reader looks the type up by its
/// spelling. The holder is the record: exactly one of the ids (they relocate
/// with the consumer object), or a class by its class_declaration_identity
/// (a class has no id). `slot` is the slot's position among the record's
/// type slots (each TypeId and optional TypeId field, in field order). The
/// target is the typedef by its source-backed identity, resolved once its
/// provider is linked: the type that declaration declares, or with
/// `written_type` the type its written data type names (the anonymous
/// structure, union or enumeration a typedef renames, 6.18, which a packed
/// array over the typedef selects as its element, 7.4.1).
struct CompiledSystemVerilogTypeTarget {
    std::optional<UnitId> unit;
    std::optional<DeclarationId> declaration;
    std::optional<TypeId> type;
    std::optional<ExpressionId> expression;
    std::optional<StatementId> statement;
    std::optional<ProcessId> process;
    std::optional<InstanceId> instance;
    std::string class_identity;
    std::uint32_t slot { };
    CompiledSystemVerilogPackageDeclarationIdentity typedef_declaration;
    bool written_type { };

    friend auto operator<=>(const CompiledSystemVerilogTypeTarget&,
        const CompiledSystemVerilogTypeTarget&) = default;
};

/// One deterministic link edge retained by a compiled HIR bundle. Names are
/// canonical logical-library identities; physical checkout paths never
/// participate in linking or artifact identity.
struct CompiledReference {
    CompiledReferenceKind kind { CompiledReferenceKind::module };
    UnitId owner;
    std::string library;
    std::string name;
    std::string secondary_name;
    SourceSpanId source;
    std::optional<UnitId> target;
    std::optional<CompiledSystemVerilogPackageMemberUse>
        systemverilog_package_member { };
    std::optional<CompiledSystemVerilogTypeTarget>
        systemverilog_type_target { };

    friend bool operator==(const CompiledReference&,
        const CompiledReference&) = default;
};

struct CompiledDependency {
    UnitId owner;
    std::string logical_name;
    std::string content_digest;

    friend bool operator==(const CompiledDependency&,
        const CompiledDependency&) = default;
};

/// Positions in the VHDL HIR collections of the items whose scope belongs
/// to one design unit, in collection order. A type belongs to the unit of
/// its declaration.
struct CompiledVhdlUnitItems {
    std::vector<std::uint32_t> declarations;
    std::vector<std::uint32_t> types;
    std::vector<std::uint32_t> expressions;
    std::vector<std::uint32_t> statements;
    std::vector<std::uint32_t> processes;
    std::vector<std::uint32_t> instances;


    bool operator==(const CompiledVhdlUnitItems&) const = default;
};

/// The SystemVerilog HIR items of one design unit: positions in the HIR
/// tables, in table order (gate BD2 E1 H1; mirror of CompiledVhdlUnitItems).
/// A class belongs to the unit of its enclosing scope.
struct CompiledSystemVerilogUnitItems {
    std::vector<std::uint32_t> declarations;
    std::vector<std::uint32_t> types;
    std::vector<std::uint32_t> expressions;
    std::vector<std::uint32_t> statements;
    std::vector<std::uint32_t> processes;
    std::vector<std::uint32_t> classes;
    std::vector<std::uint32_t> instances;

    bool operator==(const CompiledSystemVerilogUnitItems&) const = default;
};

/// A SystemVerilog class member found by its declaration (gate BD2 E1 H3):
/// positions of the class in `systemverilog_hir.classes()` and of the
/// member in its `methods` or `properties`.
struct CompiledSystemVerilogClassMember {
    std::uint32_t class_position { };
    std::uint32_t member_position { };
    bool method { };

    bool operator==(const CompiledSystemVerilogClassMember&) const = default;
};

/// The class constant a class-scoped name (`C::p`, `C#(7)::W`) denotes: the
/// class that declares it and either its parameter property (a localparam or a
/// parameter of the class body) or its value parameter (IEEE 1800-2017 8.25).
/// Every reader of a class constant's value finds it here.
struct CompiledSystemVerilogClassConstant {
    const sv::ClassDeclaration* owner { };
    const sv::ClassProperty* property { };
    const sv::ClassParameter* formal { };

    bool operator==(const CompiledSystemVerilogClassConstant&) const = default;
};

/// Canonical package visibility retained in the compiled-design lookup
/// indexes. The strings are owned by the index so resolver reads remain
/// allocation-free after linking and normalization.
struct CompiledVhdlImport {
    std::string library;
    std::string package;
    std::string member;


    bool operator==(const CompiledVhdlImport&) const = default;
};

/// One package member retained in the non-owning compiled-design lookup
/// indexes. The declaration remains owned by the VHDL HIR.
struct CompiledVhdlPackageMemberIndexEntry {
    std::string_view library;
    std::string_view package;
    UnitId template_unit;
    DeclarationId member;


    bool operator==(const CompiledVhdlPackageMemberIndexEntry&) const = default;
};

/// One enumeration literal or physical unit of a VHDL type definition in the
/// non-owning lookup indexes: positions in `vhdl_hir.types()` and in that
/// type's literal or unit list.
struct CompiledVhdlTypeMemberIndexEntry {
    std::uint32_t type_position { };
    std::uint32_t member_position { };


    bool operator==(const CompiledVhdlTypeMemberIndexEntry&) const = default;
};

/// The SystemVerilog generate regions, outermost first, that hold one
/// declaration of `unit`, in the non-owning lookup indexes.
struct CompiledSystemVerilogGeneratePath {
    UnitId unit;
    std::vector<const sv::GenerateRegion*> regions;


    bool operator==(const CompiledSystemVerilogGeneratePath&) const = default;
};

/// The genvar of a loop generate whose block or process opens a scope, in
/// the non-owning lookup indexes.
struct CompiledSystemVerilogScopeGenvar {
    UnitId unit;
    std::string_view iterator;


    bool operator==(const CompiledSystemVerilogScopeGenvar&) const = default;
};

/// Link-phase annotations for one existing VHDL expression identity.
struct CompiledVhdlExpressionAnnotation {
    ExpressionId expression;
    vhdl::BuiltinOperatorIdentity builtin_operator {
        vhdl::BuiltinOperatorIdentity::none
    };
};

/// Non-owning language dispatch returned by CompiledDesign. Exactly one unit
/// pointer is present. Shared elaboration code may inspect this view but may
/// not retain or mutate it.
struct CompiledUnitView {
    Language language { Language::system_verilog };
    const Unit* identity { };
    const sv::Unit* systemverilog { };
    const vhdl::Unit* vhdl { };

    [[nodiscard]] explicit operator bool() const noexcept
    {
        return identity != nullptr
            && (systemverilog != nullptr) != (vhdl != nullptr);
    }
};

template <typename SystemVerilogRecord, typename VhdlRecord>
struct CompiledLanguageView {
    const SystemVerilogRecord* systemverilog { };
    const VhdlRecord* vhdl { };

    [[nodiscard]] explicit operator bool() const noexcept
    {
        return (systemverilog != nullptr) != (vhdl != nullptr);
    }
};

using CompiledDeclarationView =
    CompiledLanguageView<sv::Declaration, vhdl::Declaration>;
using CompiledTypeView =
    CompiledLanguageView<sv::TypeDefinition, vhdl::TypeDefinition>;
using CompiledExpressionView =
    CompiledLanguageView<sv::Expression, vhdl::Expression>;
using CompiledStatementView =
    CompiledLanguageView<sv::Statement, vhdl::Statement>;
using CompiledProcessView =
    CompiledLanguageView<sv::Process, vhdl::Process>;
using CompiledInstanceView =
    CompiledLanguageView<sv::Instance, vhdl::Instance>;

class SpecializedHirUnit;
class ValidatedCompiledDesign;

/// Complete parser-independent compilation product. The semantic model owns
/// every shared identity; both language HIRs and all link metadata use only
/// those identities and owned strings.
class CompiledDesign {
public:
    CompiledDesign() = default;
    CompiledDesign(const CompiledDesign&);
    // Never throws, so a growing std::vector<CompiledDesign> moves its
    // designs instead of copying them (C4).
    CompiledDesign(CompiledDesign&&) noexcept;
    CompiledDesign& operator=(const CompiledDesign&);
    CompiledDesign& operator=(CompiledDesign&&) noexcept;
    CompiledDesign(Model semantics, sv::Hir systemverilog,
        vhdl::Hir vhdl,
        std::vector<CompiledDependency> dependencies = {},
        std::vector<CompiledReference> references = {});

    [[nodiscard]] std::span<const CompiledDependency>
    dependencies() const noexcept;
    [[nodiscard]] std::span<const CompiledReference>
    references() const noexcept;
    [[nodiscard]] std::span<const Unit> units() const noexcept;
    [[nodiscard]] std::span<const sv::Unit>
    systemverilog_units() const noexcept;
    [[nodiscard]] std::span<const vhdl::Unit> vhdl_units() const noexcept;

    /// The content digests of VHDL design files in the order they were last
    /// analyzed (a workspace catalog's order), for the most recently analyzed
    /// architecture of an entity (IEEE 1076-2008 7.3.3). Linking orders its
    /// inputs by content, so this order is kept beside the HIR, not in it;
    /// empty when unknown.
    void set_vhdl_analysis_order(std::vector<std::string> content_digests);
    [[nodiscard]] const std::vector<std::string>&
    vhdl_analysis_order() const noexcept
    {
        return vhdl_analysis_order_;
    }
    /// The position of a file's last analysis in that order.
    [[nodiscard]] std::optional<std::size_t> vhdl_analysis_rank(
        std::string_view content_digest) const noexcept;

    /// Whether STD.STANDARD.INTEGER, and every type derived from its range,
    /// is 64 bits wide in this design: true when any VHDL unit in it was
    /// analyzed as VHDL-2019. IEEE 1076-2019 5.2.3.1 makes INTEGER's range
    /// implementation dependent and requires it to include +-2**63; IEEE
    /// 1076-2008 5.2.3.1 sets only the minimum +-(2**31-1), so a VHDL-2008
    /// unit may see a 64-bit INTEGER too. One INTEGER serves the whole
    /// design: units of different standards share the STD package types.
    [[nodiscard]] bool vhdl_wide_integer() const noexcept;

    /// The VHDL units that own a scope and its enclosing scopes, innermost
    /// first and without repeats; null unless the lookup indexes are current.
    [[nodiscard]] const std::vector<const vhdl::Unit*>* vhdl_scope_units(
        ScopeId scope) const noexcept;

    /// Return the unique entity or package declaration for one VHDL
    /// architecture or package body. A stale or foreign lookup falls back to
    /// the complete VHDL unit collection.
    [[nodiscard]] std::optional<const vhdl::Unit*> vhdl_primary_unit(
        const vhdl::Unit& secondary) const;

    [[nodiscard]] std::optional<CompiledUnitView>
    find_unit(UnitId id) const noexcept;
    /// For a VHDL architecture, name is the entity and secondary_name is the
    /// architecture. Other unit kinds use their stored primary and secondary
    /// identities directly.
    [[nodiscard]] std::optional<CompiledUnitView> find_unit(
        UnitKind kind, std::string_view library,
        std::string_view name,
        std::string_view secondary_name = {}) const noexcept;
    /// Returns every unit with this exact semantic identity. Unlike find_unit,
    /// this preserves external declarations and ambiguous definitions so
    /// callers that diagnose collisions can inspect the complete candidate set.
    [[nodiscard]] std::vector<CompiledUnitView> find_units(
        UnitKind kind, std::string_view library,
        std::string_view name,
        std::string_view secondary_name = {}) const noexcept;
    [[nodiscard]] std::optional<CompiledUnitView> find_unit(
        Language language, std::string_view library,
        std::string_view name,
        std::string_view secondary_name = {}) const;
    [[nodiscard]] std::optional<CompiledDeclarationView>
    find_declaration(DeclarationId id) const noexcept;
    [[nodiscard]] std::optional<CompiledTypeView>
    find_type(TypeId id) const noexcept;
    [[nodiscard]] std::optional<CompiledExpressionView>
    find_expression(ExpressionId id) const noexcept;
    [[nodiscard]] std::optional<CompiledStatementView>
    find_statement(StatementId id) const noexcept;
    [[nodiscard]] std::optional<CompiledProcessView>
    find_process(ProcessId id) const noexcept;
    [[nodiscard]] std::optional<CompiledInstanceView>
    find_instance(InstanceId id) const noexcept;
    /// The semantic scope with this identity, or null.
    [[nodiscard]] const Scope* find_scope(ScopeId id) const noexcept;
    /// The VHDL unit that owns a scope, or null.
    [[nodiscard]] const vhdl::Unit* vhdl_scope_unit(
        ScopeId scope) const noexcept;
    /// Whether a VHDL scope belongs to the package STD.STANDARD (IEEE
    /// 1076-2019 16.3): its unit is the library unit STANDARD (a basic
    /// identifier) of the library STD, the identity analysis gives it
    /// (13.1, 13.2; identifiers compared as symbols, 15.4).
    [[nodiscard]] bool vhdl_scope_in_standard_package(ScopeId scope) const;
    /// Return the compiled declaration identities owned by one semantic
    /// scope. A disengaged result means that the non-owning lookup indexes are
    /// stale, so callers which must remain correct during mutation fall back
    /// to the complete HIR collection.
    [[nodiscard]] std::optional<std::span<const DeclarationId>>
    systemverilog_declarations_in_scope(ScopeId scope) const noexcept;
    /// Return the SystemVerilog declaration identities named `name` in one
    /// scope, preserving HIR declaration order. A disengaged result means the
    /// lookup indexes are stale or the scope is invalid; an engaged empty span
    /// means a current index found no declarations.
    [[nodiscard]] std::optional<std::span<const DeclarationId>>
    systemverilog_declarations_named_in_scope(
        ScopeId scope, std::string_view name) const noexcept;
    /// The generate region paths of every region of `unit` that holds
    /// `declaration`, in region order; disengaged when the lookup indexes
    /// are stale.
    [[nodiscard]] std::optional<
        std::span<const CompiledSystemVerilogGeneratePath>>
    systemverilog_generate_paths(DeclarationId declaration) const noexcept;
    /// The genvars of the loop generates whose block or one of whose
    /// processes opens `scope`; disengaged when the lookup indexes are
    /// stale or a scope is both, which the index does not order.
    [[nodiscard]] std::optional<
        std::span<const CompiledSystemVerilogScopeGenvar>>
    systemverilog_scope_genvars(ScopeId scope) const noexcept;
    /// The package holding the compilation-unit declarations
    /// visible to `unit` (IEEE 1800-2017 3.12.1), or null when there is
    /// none or more than one; disengaged when the lookup indexes are stale.
    [[nodiscard]] std::optional<const sv::Unit*>
    systemverilog_compilation_unit_package(
        const sv::Unit& unit) const noexcept;
    /// Positions in `systemverilog_hir.statements()` of the statements with
    /// import items that open `scope`, in statement order; disengaged when
    /// the lookup indexes are stale.
    [[nodiscard]] std::optional<std::span<const std::uint32_t>>
    systemverilog_import_statements_in_scope(ScopeId scope) const noexcept;
    [[nodiscard]] std::optional<std::span<const DeclarationId>>
    vhdl_declarations_in_scope(ScopeId scope) const noexcept;
    /// The VHDL HIR items of one design unit; null when the lookup indexes
    /// are stale.
    [[nodiscard]] const CompiledVhdlUnitItems* vhdl_unit_items(
        UnitId unit) const noexcept;
    /// Return VHDL declaration identities with this identifier in one scope,
    /// preserving HIR declaration order. A disengaged result means the
    /// non-owning lookup indexes are stale or the scope is invalid; an
    /// engaged empty span means a current index found no declarations.
    [[nodiscard]] std::optional<std::span<const DeclarationId>>
    vhdl_declarations_named_in_scope(
        ScopeId scope, std::string_view name) const noexcept;
    /// Return every VHDL type, subtype, or generic-type declaration with this
    /// identifier. An engaged empty span proves that no lexical or imported
    /// lookup can attach nominal type identity for the name.
    [[nodiscard]] std::optional<std::span<const DeclarationId>>
    vhdl_type_declarations_named(std::string_view name) const noexcept;
    /// The enumeration literals (or physical units) of VHDL type
    /// definitions whose declaration is `declaration`, or whose spelling
    /// matches `name` ignoring ASCII case (a caller compares character
    /// literals exactly); disengaged when the lookup indexes are stale.
    [[nodiscard]] std::optional<std::span<const CompiledVhdlTypeMemberIndexEntry>>
    vhdl_enumeration_literals_declared_by(
        DeclarationId declaration) const noexcept;
    [[nodiscard]] std::optional<std::span<const CompiledVhdlTypeMemberIndexEntry>>
    vhdl_enumeration_literals_spelled(std::string_view name) const noexcept;
    [[nodiscard]] std::optional<std::span<const CompiledVhdlTypeMemberIndexEntry>>
    vhdl_physical_units_declared_by(
        DeclarationId declaration) const noexcept;
    [[nodiscard]] std::optional<std::span<const CompiledVhdlTypeMemberIndexEntry>>
    vhdl_physical_units_named(std::string_view name) const noexcept;
    [[nodiscard]] std::optional<std::span<const CompiledVhdlImport>>
    vhdl_linked_imports(UnitId owner) const noexcept;
    [[nodiscard]] std::optional<
        std::span<const CompiledVhdlPackageMemberIndexEntry>>
    vhdl_package_members(std::string_view member) const noexcept;

    // Gate BD2 E1 scan-free indexes (H1-H7). Every accessor answers from
    // indexes built once per structure (storage, size, structure
    // generation; see Hir::note_structure_changed) and never walks a table.
    // Positions index the named HIR table; spans stay valid until the next
    // structural change.
    /// H1: the SystemVerilog HIR items of `unit` (empty for an unknown unit).
    [[nodiscard]] const CompiledSystemVerilogUnitItems& systemverilog_unit_items(
        UnitId unit) const noexcept;
    /// H2: positions of the expressions / processes whose scope is `scope`.
    [[nodiscard]] std::span<const std::uint32_t>
    systemverilog_expressions_in_scope(ScopeId scope) const noexcept;
    [[nodiscard]] std::span<const std::uint32_t>
    vhdl_expressions_in_scope(ScopeId scope) const noexcept;
    [[nodiscard]] std::span<const std::uint32_t>
    systemverilog_processes_in_scope(ScopeId scope) const noexcept;
    [[nodiscard]] std::span<const std::uint32_t>
    vhdl_processes_in_scope(ScopeId scope) const noexcept;
    /// H2: the semantic scopes whose parent is `scope`, in scope order.
    [[nodiscard]] std::span<const ScopeId> scope_children(
        ScopeId scope) const noexcept;
    /// H3: classes (positions in systemverilog_hir.classes()) by canonical
    /// identity (more than one = a duplicate), by name, by enclosing
    /// scope, by enclosing scope and name, by the canonical identity of
    /// their base class, and by UVM role.
    [[nodiscard]] std::span<const std::uint32_t>
    systemverilog_classes_with_identity(
        std::string_view canonical_identity) const noexcept;
    /// The classes (positions, table order) whose class_declaration_identity
    /// (canonical identity, plus "@alternative[d]" for a conditional
    /// alternative) is `identity` (exact; gate BD2 E1).
    [[nodiscard]] std::span<const std::uint32_t>
    systemverilog_classes_with_declaration_identity(
        std::string_view identity) const noexcept;
    /// The unique class with this canonical identity, or null.
    [[nodiscard]] const sv::ClassDeclaration* systemverilog_class(
        std::string_view canonical_identity) const noexcept;
    /// The unique class whose class_declaration_identity is `identity`, or
    /// null.
    [[nodiscard]] const sv::ClassDeclaration*
    systemverilog_class_with_declaration_identity(
        std::string_view identity) const noexcept;
    [[nodiscard]] std::span<const std::uint32_t> systemverilog_classes_named(
        std::string_view name) const noexcept;
    [[nodiscard]] std::span<const std::uint32_t>
    systemverilog_classes_in_scope(ScopeId scope) const noexcept;
    [[nodiscard]] std::span<const std::uint32_t>
    systemverilog_classes_named_in_scope(
        ScopeId scope, std::string_view name) const noexcept;
    /// The class `name` selects in class `outer` (`outer::name`, IEEE
    /// 1800-2023 8.23): declared in its body, else in the nearest class it
    /// extends (8.13); null when there is none or it is ambiguous.
    [[nodiscard]] const sv::ClassDeclaration* systemverilog_nested_class(
        const sv::ClassDeclaration& outer, std::string_view name) const;
    [[nodiscard]] std::span<const std::uint32_t>
    systemverilog_classes_derived_from(
        std::string_view base_canonical_identity) const noexcept;
    [[nodiscard]] std::span<const std::uint32_t>
    systemverilog_classes_with_role(support::UvmRole role) const noexcept;
    /// H3: the class whose member declarations live in `scope` (its body),
    /// or null.
    [[nodiscard]] const sv::ClassDeclaration* systemverilog_class_of_body_scope(
        ScopeId scope) const noexcept;
    /// H3: the class method or property declared by `declaration`.
    [[nodiscard]] std::optional<CompiledSystemVerilogClassMember>
    systemverilog_class_member(DeclarationId declaration) const noexcept;
    /// Whether `declaration` is a constant: a parameter, a local parameter
    /// (also a class's, IEEE 1800-2023 6.20, 8.25) or an enumeration literal.
    [[nodiscard]] bool systemverilog_constant_declaration(
        DeclarationId declaration) const noexcept;
    /// H4: SystemVerilog units (positions in systemverilog_hir.units()) by
    /// exact name in any library, and by library (support::normalized_library:
    /// empty = work; exact otherwise) + compilation-unit identity; UDPs (positions in udps()) by
    /// library + name; whether any unit of either language is in a library
    /// (SV units/UDPs: normalized library == `library` as written; VHDL
    /// units: normalized libraries equal ignoring ASCII case).
    [[nodiscard]] std::span<const std::uint32_t> systemverilog_units_named(
        std::string_view name) const noexcept;
    [[nodiscard]] std::span<const std::uint32_t>
    systemverilog_units_of_compilation_unit(std::string_view library,
        std::string_view compilation_unit_identity) const noexcept;
    [[nodiscard]] std::span<const std::uint32_t> systemverilog_udps_named(
        std::string_view library, std::string_view name) const noexcept;
    [[nodiscard]] bool has_logical_library(
        std::string_view library) const noexcept;
    /// H5: positions in references() of the references owned by `owner`.
    [[nodiscard]] std::span<const std::uint32_t> references_of(
        UnitId owner) const noexcept;
    /// H6: design-wide declarations by name (VHDL: every form, identifier
    /// rules of 15.4; SystemVerilog: exact), and SV type definitions
    /// (positions in systemverilog_hir.types()) by name.
    [[nodiscard]] std::span<const DeclarationId> vhdl_declarations_named(
        std::string_view name) const noexcept;
    /// VHDL declarations (table order) whose name equals `name` ignoring
    /// ASCII case: a superset of every VHDL name comparison (callers keep
    /// their own predicate, so results equal a walk over the table).
    [[nodiscard]] std::span<const DeclarationId>
    vhdl_declarations_named_ignoring_case(std::string_view name) const noexcept;
    [[nodiscard]] std::span<const DeclarationId>
    systemverilog_declarations_named(std::string_view name) const noexcept;
    [[nodiscard]] std::span<const std::uint32_t> systemverilog_types_named(
        std::string_view name) const noexcept;
    /// H7: reverse maps. The type definition (position) a declaration
    /// declares; the SV declarations whose declared_type is `type`; the
    /// declaration listing `child` among its children; the callable whose
    /// nested scope is `scope` (enclosing_callable walks the parents);
    /// the VHDL constant/variable/signal declaration initialized by
    /// `expression`; the VHDL loop statement (position) bounded by
    /// `expression`.
    [[nodiscard]] std::optional<std::uint32_t> systemverilog_type_of(
        DeclarationId declaration) const noexcept;
    [[nodiscard]] std::optional<std::uint32_t> vhdl_type_of(
        DeclarationId declaration) const noexcept;
    [[nodiscard]] std::span<const DeclarationId>
    systemverilog_declarations_of_type(TypeId type) const noexcept;
    [[nodiscard]] std::optional<DeclarationId> declaration_owner(
        DeclarationId child) const noexcept;
    [[nodiscard]] std::optional<DeclarationId> callable_of_scope(
        ScopeId nested_scope) const noexcept;
    [[nodiscard]] std::optional<DeclarationId> enclosing_callable(
        ScopeId scope) const noexcept;
    [[nodiscard]] std::optional<DeclarationId> vhdl_declaration_initialized_by(
        ExpressionId expression) const noexcept;
    [[nodiscard]] std::optional<std::uint32_t> vhdl_loop_bounded_by(
        ExpressionId expression) const noexcept;
    /// H9 (lead, R1 kept rows): SV class properties / methods (class and
    /// member position) by their canonical identity, in table order; every
    /// VHDL type definition (position, table order) declared by
    /// `declaration` (a protected type and its body share one); VHDL units
    /// (positions in vhdl_hir.units(), table order) whose name equals
    /// `name` ignoring ASCII case. The last is a superset of every 15.4
    /// comparison (basic and extended identifiers): callers keep their own
    /// name predicate, so results equal a walk over the units table.
    [[nodiscard]] std::span<const CompiledSystemVerilogClassMember>
    systemverilog_class_properties_with_identity(
        std::string_view canonical_identity) const noexcept;
    /// The class constant `identity` (a member's canonical identity) names,
    /// `member` its identifier: the first declared (not forward) class
    /// holding the property (with its value parameter when the class
    /// retains one as the property), or, named by the identity's class, the
    /// value parameter. Empty when there is none.
    [[nodiscard]] CompiledSystemVerilogClassConstant systemverilog_class_constant(
        std::string_view identity, std::string_view member) const;
    [[nodiscard]] std::span<const CompiledSystemVerilogClassMember>
    systemverilog_class_methods_with_identity(
        std::string_view canonical_identity) const noexcept;
    [[nodiscard]] std::span<const std::uint32_t> vhdl_types_declared_by(
        DeclarationId declaration) const noexcept;
    /// Every class (table order) listing `declaration` among its methods or
    /// properties (systemverilog_class_member answers the first only).
    [[nodiscard]] std::span<const CompiledSystemVerilogClassMember>
    systemverilog_classes_holding_member(DeclarationId declaration) const noexcept;
    /// Classes (positions, table order, each once) declaring a method named
    /// `name` (exact); classes listing `interface_identity` among their
    /// implemented / extended interfaces (ClassRelation::declaration_identity);
    /// the class (position) and parameter index of a class parameter
    /// declaration.
    [[nodiscard]] std::span<const std::uint32_t>
    systemverilog_classes_with_method_symbol(support::SymbolId name) const noexcept;
    [[nodiscard]] std::span<const std::uint32_t>
    systemverilog_classes_implementing(
        std::string_view interface_identity) const noexcept;
    [[nodiscard]] std::span<const std::uint32_t>
    systemverilog_classes_extending_interface(
        std::string_view interface_identity) const noexcept;
    [[nodiscard]] std::optional<std::pair<std::uint32_t, std::uint32_t>>
    systemverilog_class_parameter(DeclarationId declaration) const noexcept;
    [[nodiscard]] std::span<const std::uint32_t> vhdl_units_named_ignoring_case(
        std::string_view name) const noexcept;
    /// Same, keyed by the unit's primary_name (architectures, package bodies).
    [[nodiscard]] std::span<const std::uint32_t>
    vhdl_units_with_primary_name_ignoring_case(std::string_view name) const noexcept;
    /// H10 (W4, elaboration hierarchy scan conversion). SystemVerilog units
    /// (positions in systemverilog_hir.units(), table order): packages with
    /// exports; compilation units and binds. Class methods (class/member
    /// position, table order) by non-empty profile_identity. Whether some
    /// class canonical_identity ends with `suffix` (a suffix beginning at a
    /// "::" of the identity). Whether a declaration's type or default type
    /// reference with this source and spelling is resolved. The first
    /// declaration (table order) whose declared_type, type target or default
    /// type target is `type`. The first enumeration type (position in
    /// systemverilog_hir.types(), table order) listing `literal`. Whether
    /// an SV instance has this source. Whether a statement id is the action
    /// of a deferred assertion, and whether that assertion is final. SV
    /// callable declarations (table order) whose nested scope is `scope`.
    /// VHDL declarations (table order) whose declared_type is `type`.
    /// Whether an origin is the origin of an SV statement or declaration
    /// made below a method call's origin (a copied method body), and whether
    /// any exists. SV classes (positions, table order) whose generate_owner
    /// is `declaration`. Whether `scope` is the nested scope of a generic
    /// subprogram template. Whether a VHDL expression is the actual of a
    /// generic map association / the path operand of an external name.
    [[nodiscard]] std::span<const std::uint32_t>
    systemverilog_export_packages() const noexcept;
    [[nodiscard]] std::span<const std::uint32_t>
    systemverilog_bind_units() const noexcept;
    [[nodiscard]] std::span<const CompiledSystemVerilogClassMember>
    systemverilog_class_methods_with_profile(
        std::string_view profile_identity) const noexcept;
    /// Whether some class's identity ends in the identifiers `suffix`
    /// (`p::C` of `work::p::C`), at least one identifier shorter than it
    /// (gate BE R5: identity_components, never a split identity).
    [[nodiscard]] bool systemverilog_class_identity_has_suffix(
        const support::ScopedName& suffix) const;
    [[nodiscard]] bool systemverilog_resolved_type_reference(
        SourceSpanId source, std::string_view spelling) const noexcept;
    [[nodiscard]] std::optional<DeclarationId>
    systemverilog_first_declaration_using_type(TypeId type) const noexcept;
    [[nodiscard]] std::optional<std::uint32_t>
    systemverilog_first_enumeration_type_of_literal(
        DeclarationId literal) const noexcept;
    [[nodiscard]] bool systemverilog_instance_with_source(
        SourceSpanId source) const noexcept;
    [[nodiscard]] std::optional<bool> systemverilog_deferred_action_statement(
        StatementId statement) const noexcept;
    [[nodiscard]] std::span<const DeclarationId>
    systemverilog_callables_with_nested_scope(ScopeId scope) const noexcept;
    [[nodiscard]] std::span<const DeclarationId> vhdl_declarations_of_type(
        TypeId type) const noexcept;
    [[nodiscard]] bool systemverilog_has_method_copy_origins() const noexcept;
    [[nodiscard]] bool systemverilog_method_copy_origin(
        std::uint32_t origin) const noexcept;
    [[nodiscard]] std::span<const std::uint32_t>
    systemverilog_classes_with_generate_owner(
        DeclarationId declaration) const noexcept;
    [[nodiscard]] bool vhdl_generic_template_scope(ScopeId scope) const noexcept;
    [[nodiscard]] bool vhdl_generic_association_actual(
        ExpressionId expression) const noexcept;
    [[nodiscard]] bool vhdl_external_path_expression(
        ExpressionId expression) const noexcept;
    /// H11 (lead, R2 keys): every VHDL loop statement (position, table
    /// order, each once) with `expression` as loop_initial or loop_limit
    /// (vhdl_loop_bounded_by answers the first); VHDL type definitions
    /// (positions, table order) of a form; whether any SystemVerilog
    /// interface unit declares a modport named `name` (exact).
    [[nodiscard]] std::span<const std::uint32_t> vhdl_loops_with_bound(
        ExpressionId expression) const noexcept;
    [[nodiscard]] std::span<const std::uint32_t> vhdl_types_of_form(
        vhdl::TypeForm form) const noexcept;
    /// The protected type bodies (positions in vhdl_hir.types(), table
    /// order) whose stored completed type (base.type_mark.target, set by
    /// the analysis's link of a body to the protected type it completes,
    /// IEEE 1076-2019 5.6.3) is `type`.
    [[nodiscard]] std::span<const std::uint32_t> vhdl_protected_bodies_of(
        TypeId type) const noexcept;
    [[nodiscard]] bool systemverilog_modport_declared(
        std::string_view name) const noexcept;
    /// Every VHDL declaration (table order) whose initializer is
    /// `expression` (vhdl_declaration_initialized_by answers the first);
    /// semantic model declarations (ids, model order) whose name equals
    /// `name` ignoring ASCII case; semantic scopes (ids, scope order) of
    /// `unit` whose name equals `name` ignoring ASCII case. The folded keys
    /// are supersets: callers keep their own predicate.
    [[nodiscard]] std::span<const DeclarationId> vhdl_declarations_initialized_by(
        ExpressionId expression) const noexcept;
    [[nodiscard]] std::span<const DeclarationId>
    model_declarations_named_ignoring_case(std::string_view name) const noexcept;
    [[nodiscard]] std::span<const ScopeId> scopes_of_unit_named_ignoring_case(
        UnitId unit, std::string_view name) const noexcept;
    /// The named scopes (named blocks, labeled statements, IEEE 1800-2023
    /// 9.3.5, 23.6) whose nearest named enclosing scope is `parent`, named
    /// `symbol`: unnamed blocks and processes add no level to a
    /// hierarchical name.
    [[nodiscard]] std::span<const ScopeId> named_child_scopes(
        ScopeId parent, support::SymbolId symbol) const noexcept;
    /// VHDL type definitions (positions, table order) whose declaration's
    /// scope belongs to `unit` (semantic scope's unit).
    [[nodiscard]] std::span<const std::uint32_t> vhdl_types_of_declaring_unit(
        UnitId unit) const noexcept;
    /// A region made by a 4.9 copy of an uninstantiated package (IEEE
    /// 1076-2019 4.9, 6.5.5): the nested scope of a package instantiation
    /// declaration, the scope of a library-level instance unit, or the formal
    /// copy of an interface package (a generic_package declaration's nested
    /// scope). `root` is the copy's own region; scopes nested in it (copied
    /// subprograms and bodies, nested instances' regions) belong to the
    /// nearest enclosing root.
    struct VhdlCopyRegion {
        ScopeId root;
        std::optional<DeclarationId> declaration;
        std::optional<UnitId> unit;
        bool formal { };
    };
    /// The copy region whose root is `scope` or nearest encloses it; none
    /// for a scope outside every copy.
    [[nodiscard]] std::optional<VhdlCopyRegion> vhdl_copy_region(
        ScopeId scope) const noexcept;
    /// The declaration of the copy region rooted at `root` (or of a copy
    /// region nested in it) copied from `origin`, any declaration of its
    /// instance_origin chain; the region's own declaration is preferred over
    /// a nested region's. For a replaced formal generic subprogram it is the
    /// alias of the actual the copy declares (6.5.4, 6.5.5).
    [[nodiscard]] std::optional<DeclarationId> vhdl_copy_of(
        ScopeId root, DeclarationId origin) const noexcept;
    /// The copy declarations (table order) of the copy region rooted at
    /// `root` and of the copy regions nested in it, without the aliases of
    /// replaced formal generic subprograms (no copies of them, 6.5.4).
    [[nodiscard]] std::span<const DeclarationId> vhdl_copy_declarations(
        ScopeId root) const noexcept;
    /// The copies made in the copy region rooted at `root` (and the copy
    /// regions nested in it), by id value of every record of their origin
    /// chains (4.9): declarations, and the TypeDefinitions (paired in order
    /// per declaration) and values those declarations own. `counterparts`
    /// also holds the alias standing for each replaced formal generic
    /// subprogram (6.5.4: the formal's counterpart, no copy of it), as
    /// vhdl_copy_of answers. Valid until the design changes.
    struct VhdlCopyMaps {
        std::unordered_map<std::uint32_t, std::uint32_t> declarations;
        std::unordered_map<std::uint32_t, std::uint32_t> counterparts;
        std::unordered_map<std::uint32_t, std::uint32_t> types;
        std::unordered_map<std::uint32_t, std::uint32_t> values;

        bool operator==(const VhdlCopyMaps&) const = default;
    };
    [[nodiscard]] const VhdlCopyMaps* vhdl_copy_maps(ScopeId root) const noexcept;
    /// The type `edition`'s copy of a compiler-served package declares under
    /// the name the copy of another edition declares `type` under (every
    /// edition mixes, owner 11-23: canonical types); nullopt when `type` is
    /// no compiler-served package's type or `edition`'s copy has none.
    [[nodiscard]] std::optional<TypeId> vhdl_edition_type(
        TypeId type, std::string_view edition) const;
    /// Whether root types `left` and `right` of one elaboration check are one
    /// type across editions (every edition mixes, owner 11-23): equal, or
    /// compiler-served types of two editions where the older one's
    /// counterpart in the newer edition has the newer one as its root
    /// (`root` follows a type to the root the check compares). Types of one
    /// edition are compared as they are: in a mixed design a VHDL-1993 check
    /// keeps STD_LOGIC_VECTOR and STD_ULOGIC_VECTOR apart.
    [[nodiscard]] bool vhdl_same_root_across_editions(TypeId left, TypeId right,
        const std::function<std::optional<TypeId>(TypeId)>& root) const;
    /// VHDL declarations (ids, table order) stamped with a native intrinsic
    /// of (package, name), keyed (package << 32) | name; use
    /// vhdl_native_declarations (vhdl_native_identity.hpp).
    [[nodiscard]] std::span<const DeclarationId> vhdl_declarations_with_native_key(
        std::uint64_t key) const noexcept;
    [[nodiscard]] bool valid() const;

    Model& mutable_semantics() noexcept;
    sv::Hir& mutable_systemverilog() noexcept;
    vhdl::Hir& mutable_vhdl() noexcept;
    std::vector<CompiledDependency>& mutable_dependencies() noexcept;
    std::vector<CompiledReference>& mutable_references() noexcept;
    /// Rebuild non-owning dense-ID indexes after a completed HIR mutation
    /// phase and before sharing the design with parallel readers.
    void refresh_lookup_indexes();
    /// Whether every lookup-index section built in the design's own indexes
    /// matches its HIR tables (same storage, size and structure
    /// generation) and no section was rebuilt into a copy since the last
    /// refresh.
    [[nodiscard]] bool lookup_indexes_current() const noexcept;
    /// Looks up the lookup section named `name` (its LookupSection
    /// enumerator) and returns whether it holds anything; false for an unknown
    /// name. The section guards (fsim.semantic.verify-lookup-section-guard-*)
    /// use it: with FSIM_VERIFY_LOOKUP_CORRUPT naming the section, its
    /// verify-mode check aborts.
    [[nodiscard]] bool lookup_section_has_content(std::string_view name);
    /// Apply only linker-owned VHDL expression annotations. The input must
    /// contain one record per expression, in collection order, with matching
    /// identities. Only builtin_operator is changed (names keep what
    /// compile-time analysis stored; gate BD2 K3); the expression vector and
    /// all lookup-index inputs remain untouched, so a current index may
    /// retain its addresses while this method advances only its VHDL
    /// revision stamp. Returns false without mutation if the indexes are
    /// stale or the identity contract does not match.
    [[nodiscard]] bool apply_linked_vhdl_expression_annotations(
        std::vector<CompiledVhdlExpressionAnnotation>& annotations);

    Model semantics;
    sv::Hir systemverilog_hir;
    vhdl::Hir vhdl_hir;

private:
    friend class SpecializedHirUnit;
    friend class ValidatedCompiledDesign;


    struct RecordPositions {
        struct Record {
            // The record's position in its language's table.
            std::uint32_t position { };
            std::uint8_t language { };
        };
        std::vector<Record> records;
        // Gate BD2 E1, V8: no lookup scans a table. Positions are table
        // positions, so they survive in-place mutation and reallocation; a
        // grown table is indexed over its new records only. A shrunk table
        // or a changed HIR id generation (Hir::note_structure_changed: ids
        // rewritten or records reordered in place) is indexed again.
        bool built { };
        std::size_t systemverilog_size { };
        std::size_t vhdl_size { };
        std::uint64_t systemverilog_generation { };
        std::uint64_t vhdl_generation { };
        // The storage of the last full index: a miss in other storage (a
        // table replaced as a whole) indexes again, once per storage.
        const void* full_systemverilog_data { };
        const void* full_vhdl_data { };
        // The storage the positions were last caught up with (gate BD2 E2,
        // V8): the lock-free lookup compares these two tables only.
        const void* systemverilog_data { };
        const void* vhdl_data { };
    };

    // Gate BD2 E2 (owner 11-21, V8): the derived lookup tables are built in
    // sections, each on first use and each from the tables it declares
    // (lookup_section_dependencies); a lookup compares only its section's
    // tables (storage, size, structure generation). The verify-mode
    // cross-check compares one section with a fresh build of it.
    struct LookupVhdlIdentifierHash {
        using is_transparent = void;

        [[nodiscard]] std::size_t operator()(
            std::string_view) const noexcept;
    };

    struct LookupVhdlIdentifierEqual {
        using is_transparent = void;

        [[nodiscard]] bool operator()(
            std::string_view, std::string_view) const noexcept;
    };
    using LookupPositions = std::vector<std::uint32_t>;

    using LookupVhdlDeclarationsByName = std::unordered_map<
        std::string_view, std::vector<DeclarationId>,
        LookupVhdlIdentifierHash, LookupVhdlIdentifierEqual>;
    using LookupVhdlTypeMembersByDeclaration = std::unordered_map<std::uint32_t,
        std::vector<CompiledVhdlTypeMemberIndexEntry>>;
    using LookupVhdlTypeMembersByName = std::unordered_map<std::string_view,
        std::vector<CompiledVhdlTypeMemberIndexEntry>,
        LookupVhdlIdentifierHash, LookupVhdlIdentifierEqual>;

    enum class LookupSection : std::uint8_t {
        vhdl_units,
        unit_checks,
        vhdl_scope_units,
        systemverilog_scopes,
        systemverilog_generates,
        systemverilog_compilation_unit_packages,
        systemverilog_import_statements,
        vhdl_scopes,
        vhdl_type_members,
        vhdl_unit_items,
        vhdl_imports,
        vhdl_package_members,
        scope_children,
        systemverilog_unit_items,
        systemverilog_scope_items,
        vhdl_scope_items,
        systemverilog_classes,
        systemverilog_units,
        references_by_owner,
        declaration_owners,
        vhdl_declaration_maps,
        systemverilog_declaration_maps,
        systemverilog_type_maps,
        vhdl_type_maps,
        vhdl_loops,
        systemverilog_instance_sources,
        systemverilog_statement_maps,
        vhdl_generic_actuals,
        vhdl_external_paths,
        model_declaration_names,
        model_scope_names,
        vhdl_types_by_unit,
        vhdl_copy_regions,
        vhdl_edition_types,
        count_,
    };
    static constexpr std::size_t lookup_section_count
        = static_cast<std::size_t>(LookupSection::count_);
    /// The owner name of each lookup section's guard
    /// (FSIM_VERIFY_LOOKUP_CORRUPT), in LookupSection order.
    [[nodiscard]] static const std::array<std::string_view,
        lookup_section_count>& lookup_section_names() noexcept;

    // Section vhdl_units (reads V:units).
    struct VhdlUnitsLookup {
        // Primary units (entities, package declarations) by kind, library
        // and canonical name, with the number of units holding the key.
        std::unordered_map<std::string,
            std::pair<const vhdl::Unit*, std::uint32_t>>
            vhdl_primary_units_by_key;
        bool vhdl_wide_integer { };
        std::unordered_set<std::string> vhdl_folded_libraries;
        std::unordered_map<std::string, LookupPositions> vhdl_units_by_folded_name;
        std::unordered_map<std::string, LookupPositions> vhdl_units_by_folded_primary_name;

        bool operator==(const VhdlUnitsLookup&) const = default;
    };
    // Section unit_checks (reads M:units S:units V:units).
    // find_unit's answer for one unit identity, decided once when the
    // section is built: whether the identity check holds and the unit's HIR
    // record then (gate BD2 E2, V8: one section currency check per lookup).
    struct UnitIdentityCheck {
        const sv::Unit* systemverilog { };
        const vhdl::Unit* vhdl { };
        bool holds { };

        bool operator==(const UnitIdentityCheck&) const = default;
    };
    struct UnitChecksLookup {
        // By unit identity.
        std::vector<UnitIdentityCheck> unit_identity_checks;

        bool operator==(const UnitChecksLookup&) const = default;
    };
    // Section vhdl_scope_units (reads M:scopes M:units S:units V:units).
    struct VhdlScopeUnitsLookup {
        // By scope identity: see vhdl_scope_units.
        std::vector<std::vector<const vhdl::Unit*>> vhdl_scope_units;

        bool operator==(const VhdlScopeUnitsLookup&) const = default;
    };
    // Section systemverilog_scopes (reads M:scopes S:declarations).
    struct SystemverilogScopesLookup {
        std::vector<std::vector<DeclarationId>>
            systemverilog_declarations_by_scope;
        std::vector<std::unordered_map<std::string_view,
            std::vector<DeclarationId>>>
            systemverilog_declarations_by_scope_and_name;
        // Declarations without a scope (asked for with an invalid scope).
        std::vector<DeclarationId> systemverilog_unscoped_declarations;
        std::unordered_map<std::string_view, std::vector<DeclarationId>>
            systemverilog_unscoped_declarations_by_name;

        bool operator==(const SystemverilogScopesLookup&) const = default;
    };
    // Section systemverilog_generates (reads S:processes S:units).
    struct SystemverilogGeneratesLookup {
        std::unordered_map<std::uint32_t,
            std::vector<CompiledSystemVerilogGeneratePath>>
            systemverilog_generate_paths;
        std::unordered_map<std::uint32_t,
            std::vector<CompiledSystemVerilogScopeGenvar>>
            systemverilog_scope_genvars;
        // Scopes opened both by a generate block and by a process; their
        // genvar visibility follows region order (systemverilog_genvar_scope).
        std::unordered_set<std::uint32_t> systemverilog_genvar_unordered_scopes;

        bool operator==(const SystemverilogGeneratesLookup&) const = default;
    };
    // Section systemverilog_compilation_unit_packages (reads S:units M:units).
    struct SystemverilogCompilationUnitPackagesLookup {
        // By unit identity: see systemverilog_compilation_unit_package.
        std::vector<const sv::Unit*> systemverilog_compilation_unit_packages;

        bool operator==(const SystemverilogCompilationUnitPackagesLookup&) const = default;
    };
    // Section systemverilog_import_statements (reads S:statements M:scopes).
    struct SystemverilogImportStatementsLookup {
        std::vector<std::vector<std::uint32_t>>
            systemverilog_import_statements_by_scope;

        bool operator==(const SystemverilogImportStatementsLookup&) const = default;
    };
    // Section vhdl_scopes (reads V:declarations M:scopes).
    struct VhdlScopesLookup {
        std::vector<std::vector<DeclarationId>>
            vhdl_declarations_by_scope;
        std::vector<LookupVhdlDeclarationsByName>
            vhdl_declarations_by_scope_and_name;
        std::vector<DeclarationId> vhdl_unscoped_declarations;
        LookupVhdlDeclarationsByName vhdl_unscoped_declarations_by_name;
        std::unordered_map<std::string_view,
            std::vector<DeclarationId>,
            LookupVhdlIdentifierHash, LookupVhdlIdentifierEqual>
            vhdl_type_declarations_by_name;

        bool operator==(const VhdlScopesLookup&) const = default;
    };
    // Section vhdl_type_members (reads V:types).
    struct VhdlTypeMembersLookup {
        LookupVhdlTypeMembersByDeclaration vhdl_enumeration_literals_by_declaration;
        LookupVhdlTypeMembersByName vhdl_enumeration_literals_by_spelling;
        LookupVhdlTypeMembersByDeclaration vhdl_physical_units_by_declaration;
        LookupVhdlTypeMembersByName vhdl_physical_units_by_name;

        bool operator==(const VhdlTypeMembersLookup&) const = default;
    };
    // Section vhdl_unit_items (reads M:scopes M:units V:declarations V:expressions V:statements V:processes V:instances V:types).
    struct VhdlUnitItemsLookup {
        std::vector<CompiledVhdlUnitItems> vhdl_unit_items;

        bool operator==(const VhdlUnitItemsLookup&) const = default;
    };
    // Section vhdl_imports (reads M:units M:references V:units).
    struct VhdlImportsLookup {
        std::vector<std::vector<CompiledVhdlImport>>
            vhdl_imports_by_unit;

        bool operator==(const VhdlImportsLookup&) const = default;
    };
    // Section vhdl_package_members (reads V:units V:declarations V:types M:declarations S:declarations).
    struct VhdlPackageMembersLookup {
        std::unordered_map<std::string_view,
            std::vector<CompiledVhdlPackageMemberIndexEntry>,
            LookupVhdlIdentifierHash, LookupVhdlIdentifierEqual>
            vhdl_package_members;

        bool operator==(const VhdlPackageMembersLookup&) const = default;
    };
    // Section scope_children (reads M:scopes).
    struct ScopeChildrenLookup {
        std::vector<std::vector<ScopeId>> scope_children;

        bool operator==(const ScopeChildrenLookup&) const = default;
    };
    // Section systemverilog_unit_items (reads M:scopes M:units S:declarations S:expressions S:statements S:processes S:instances S:classes S:types).
    struct SystemverilogUnitItemsLookup {
        // Gate BD2 E1 H1-H7 (compiled_design_lookup_extended.cpp).
        std::vector<CompiledSystemVerilogUnitItems> systemverilog_unit_items;

        bool operator==(const SystemverilogUnitItemsLookup&) const = default;
    };
    // Section systemverilog_scope_items (reads M:scopes S:expressions S:processes).
    struct SystemverilogScopeItemsLookup {
        std::vector<std::vector<std::uint32_t>> systemverilog_expressions_by_scope;
        std::vector<std::vector<std::uint32_t>> systemverilog_processes_by_scope;

        bool operator==(const SystemverilogScopeItemsLookup&) const = default;
    };
    // Section vhdl_scope_items (reads M:scopes V:expressions V:processes).
    struct VhdlScopeItemsLookup {
        std::vector<std::vector<std::uint32_t>> vhdl_expressions_by_scope;
        std::vector<std::vector<std::uint32_t>> vhdl_processes_by_scope;

        bool operator==(const VhdlScopeItemsLookup&) const = default;
    };
    // Section systemverilog_classes (reads M:scopes S:classes S:declarations).
    struct SystemverilogClassesLookup {
        std::unordered_map<std::string_view, LookupPositions>
            systemverilog_classes_by_identity;
        std::unordered_map<std::string, LookupPositions>
            systemverilog_classes_by_declaration_identity;
        std::unordered_map<std::string_view, LookupPositions>
            systemverilog_classes_by_name;
        std::unordered_map<std::uint32_t, LookupPositions>
            systemverilog_classes_by_scope;
        std::unordered_map<std::string, LookupPositions>
            systemverilog_classes_by_scope_and_name;
        std::unordered_map<std::string_view, LookupPositions>
            systemverilog_classes_by_base;
        std::unordered_map<std::uint32_t, LookupPositions>
            systemverilog_classes_by_role;
        std::unordered_map<std::uint32_t, std::uint32_t>
            systemverilog_class_by_body_scope;
        std::unordered_map<std::uint32_t, CompiledSystemVerilogClassMember>
            systemverilog_class_members;
        // H9 (owned keys: member strings live in vectors inside class
        // records, which grow without moving the classes table).
        std::unordered_map<std::string, std::vector<CompiledSystemVerilogClassMember>>
            systemverilog_class_properties_by_identity;
        std::unordered_map<std::string, std::vector<CompiledSystemVerilogClassMember>>
            systemverilog_class_methods_by_identity;
        std::unordered_map<std::uint32_t, std::vector<CompiledSystemVerilogClassMember>>
            systemverilog_member_holders;
        // By the interned name of a method the class declares (its
        // SymbolId's process-local index).
        std::unordered_map<std::uint32_t, LookupPositions> systemverilog_classes_by_method_symbol;
        std::unordered_map<std::string, LookupPositions> systemverilog_classes_by_implemented;
        std::unordered_map<std::string, LookupPositions> systemverilog_classes_by_extended_interface;
        std::unordered_map<std::uint32_t, std::pair<std::uint32_t, std::uint32_t>>
            systemverilog_class_parameters;
        std::unordered_map<std::string, std::vector<CompiledSystemVerilogClassMember>>
            systemverilog_class_methods_by_profile;
        std::set<support::ScopedName> systemverilog_class_identity_suffixes;
        std::unordered_map<std::uint32_t, LookupPositions>
            systemverilog_classes_by_generate_owner;

        bool operator==(const SystemverilogClassesLookup&) const = default;
    };
    // Section systemverilog_units (reads S:units S:udps).
    struct SystemverilogUnitsLookup {
        std::unordered_map<std::string_view, LookupPositions>
            systemverilog_units_by_name;
        std::unordered_map<std::string, LookupPositions>
            systemverilog_units_by_compilation_unit;
        std::unordered_map<std::string, LookupPositions> systemverilog_udps_by_name;
        std::unordered_set<std::string> logical_libraries;
        // H10 (W4).
        LookupPositions systemverilog_export_packages;
        LookupPositions systemverilog_bind_units;
        std::unordered_set<std::string> systemverilog_modport_names;

        bool operator==(const SystemverilogUnitsLookup&) const = default;
    };
    // Section references_by_owner (reads M:references M:units).
    struct ReferencesByOwnerLookup {
        std::vector<LookupPositions> references_by_owner;

        bool operator==(const ReferencesByOwnerLookup&) const = default;
    };
    // Section declaration_owners (reads V:declarations S:declarations).
    struct DeclarationOwnersLookup {
        std::unordered_map<std::uint32_t, DeclarationId> declaration_owners;
        std::unordered_map<std::uint32_t, DeclarationId> callables_by_scope;

        bool operator==(const DeclarationOwnersLookup&) const = default;
    };
    // Section vhdl_declaration_maps (reads V:declarations).
    struct VhdlDeclarationMapsLookup {
        LookupVhdlDeclarationsByName vhdl_declarations_by_name;
        std::unordered_map<std::string, std::vector<DeclarationId>>
            vhdl_declarations_by_folded_name;
        std::unordered_map<std::uint32_t, DeclarationId>
            vhdl_declarations_by_initializer;
        std::unordered_map<std::uint32_t, std::vector<DeclarationId>>
            vhdl_declarations_by_declared_type;
        std::unordered_set<std::uint32_t> vhdl_template_scopes;
        std::unordered_map<std::uint32_t, std::vector<DeclarationId>>
            vhdl_all_declarations_by_initializer;
        std::unordered_map<std::uint64_t, std::vector<DeclarationId>>
            vhdl_declarations_by_native;

        bool operator==(const VhdlDeclarationMapsLookup&) const = default;
    };
    // Section systemverilog_declaration_maps (reads S:declarations).
    struct SystemverilogDeclarationMapsLookup {
        std::unordered_map<std::string_view, std::vector<DeclarationId>>
            systemverilog_declarations_by_name;
        std::unordered_map<std::uint32_t, std::vector<DeclarationId>>
            systemverilog_declarations_by_type;
        std::unordered_set<std::string> systemverilog_resolved_type_references;
        std::unordered_map<std::uint32_t, DeclarationId>
            systemverilog_first_declaration_by_used_type;
        std::unordered_map<std::uint32_t, std::vector<DeclarationId>>
            systemverilog_callables_by_nested_scope;

        bool operator==(const SystemverilogDeclarationMapsLookup&) const = default;
    };
    // Section systemverilog_type_maps (reads S:types).
    struct SystemverilogTypeMapsLookup {
        std::unordered_map<std::string_view, LookupPositions>
            systemverilog_types_by_name;
        std::unordered_map<std::uint32_t, std::uint32_t>
            systemverilog_type_by_declaration;
        std::unordered_map<std::uint32_t, std::uint32_t>
            systemverilog_enumeration_type_by_literal;

        bool operator==(const SystemverilogTypeMapsLookup&) const = default;
    };
    // Section vhdl_type_maps (reads V:types).
    struct VhdlTypeMapsLookup {
        std::unordered_map<std::uint32_t, std::uint32_t>
            vhdl_type_by_declaration;
        std::unordered_map<std::uint32_t, LookupPositions> vhdl_types_by_declaration;
        std::unordered_map<std::uint32_t, LookupPositions> vhdl_types_by_form;
        // Protected type bodies by the type id value they complete.
        std::unordered_map<std::uint32_t, LookupPositions>
            vhdl_protected_bodies_by_type;

        bool operator==(const VhdlTypeMapsLookup&) const = default;
    };
    // Section vhdl_loops (reads V:statements).
    struct VhdlLoopsLookup {
        std::unordered_map<std::uint32_t, std::uint32_t> vhdl_loops_by_bound;
        // H11 (lead).
        std::unordered_map<std::uint32_t, LookupPositions> vhdl_loops_by_any_bound;

        bool operator==(const VhdlLoopsLookup&) const = default;
    };
    // Section systemverilog_instance_sources (reads S:instances).
    struct SystemverilogInstanceSourcesLookup {
        std::unordered_set<std::uint32_t> systemverilog_instance_sources;

        bool operator==(const SystemverilogInstanceSourcesLookup&) const = default;
    };
    // Section systemverilog_statement_maps (reads S:statements S:declarations M:origins).
    struct SystemverilogStatementMapsLookup {
        std::unordered_map<std::uint32_t, bool> systemverilog_deferred_actions;
        std::unordered_set<std::uint32_t> systemverilog_method_copy_origins;

        bool operator==(const SystemverilogStatementMapsLookup&) const = default;
    };
    // Section vhdl_generic_actuals (reads V:instances).
    struct VhdlGenericActualsLookup {
        std::unordered_set<std::uint32_t> vhdl_generic_association_actuals;

        bool operator==(const VhdlGenericActualsLookup&) const = default;
    };
    // Section vhdl_external_paths (reads V:expressions).
    struct VhdlExternalPathsLookup {
        std::unordered_set<std::uint32_t> vhdl_external_path_expressions;

        bool operator==(const VhdlExternalPathsLookup&) const = default;
    };
    // Section model_declaration_names (reads M:declarations).
    struct ModelDeclarationNamesLookup {
        std::unordered_map<std::string, std::vector<DeclarationId>>
            model_declarations_by_folded_name;

        bool operator==(const ModelDeclarationNamesLookup&) const = default;
    };
    // Section model_scope_names (reads M:scopes M:declarations).
    struct ModelScopeNamesLookup {
        std::unordered_map<std::string, std::vector<ScopeId>>
            scopes_by_unit_and_folded_name;
        std::unordered_map<std::uint64_t, std::vector<ScopeId>>
            named_scopes_by_naming_parent;

        bool operator==(const ModelScopeNamesLookup&) const = default;
    };
    // Section vhdl_types_by_unit (reads V:types V:declarations M:scopes).
    struct VhdlTypesByUnitLookup {
        std::unordered_map<std::uint32_t, LookupPositions> vhdl_types_by_declaring_unit;

        bool operator==(const VhdlTypesByUnitLookup&) const = default;
    };
    // Section vhdl_copy_regions (reads V:units V:declarations M:scopes).
    struct VhdlCopyRegionsLookup {
        // Owner of a copy region root: declaration / unit id value + 1
        // (0 = none), and whether it is an interface package's formal copy.
        struct CopyRoot {
            std::uint32_t declaration { };
            std::uint32_t unit { };
            bool formal { };

            bool operator==(const CopyRoot&) const = default;
        };
        std::unordered_map<std::uint32_t, CopyRoot> vhdl_copy_roots;
        // Every scope of a copy region -> its nearest root scope id value.
        std::unordered_map<std::uint32_t, std::uint32_t> vhdl_copy_scope_roots;
        // Root scope id value -> its copies by every record of their origin
        // chains (declarations, TypeDefinitions, values).
        std::unordered_map<std::uint32_t, VhdlCopyMaps> vhdl_copy_maps;
        // Root scope id value -> copy declarations of the region and of the
        // regions nested in it (table order).
        std::unordered_map<std::uint32_t, std::vector<DeclarationId>> vhdl_copy_declarations;

        bool operator==(const VhdlCopyRegionsLookup&) const = default;
    };
    // Section vhdl_edition_types (reads V:units V:declarations V:types).
    struct VhdlEditionTypesLookup {
        // A type or subtype declared immediately in a compiler-served package
        // (TypeId value) -> "library\0package\0name" (lowercase).
        std::unordered_map<std::uint32_t, std::string> vhdl_edition_type_keys;
        // "library\0package\0name\0edition" -> the TypeId value that
        // edition's copy declares under that name.
        std::unordered_map<std::string, std::uint32_t> vhdl_edition_types;
        // The same types (TypeId value) -> the edition of their copy.
        std::unordered_map<std::uint32_t, std::string> vhdl_edition_type_editions;

        bool operator==(const VhdlEditionTypesLookup&) const = default;
    };

    struct LookupIndexContent
        : VhdlUnitsLookup,
          UnitChecksLookup,
          VhdlScopeUnitsLookup,
          SystemverilogScopesLookup,
          SystemverilogGeneratesLookup,
          SystemverilogCompilationUnitPackagesLookup,
          SystemverilogImportStatementsLookup,
          VhdlScopesLookup,
          VhdlTypeMembersLookup,
          VhdlUnitItemsLookup,
          VhdlImportsLookup,
          VhdlPackageMembersLookup,
          ScopeChildrenLookup,
          SystemverilogUnitItemsLookup,
          SystemverilogScopeItemsLookup,
          VhdlScopeItemsLookup,
          SystemverilogClassesLookup,
          SystemverilogUnitsLookup,
          ReferencesByOwnerLookup,
          DeclarationOwnersLookup,
          VhdlDeclarationMapsLookup,
          SystemverilogDeclarationMapsLookup,
          SystemverilogTypeMapsLookup,
          VhdlTypeMapsLookup,
          VhdlLoopsLookup,
          SystemverilogInstanceSourcesLookup,
          SystemverilogStatementMapsLookup,
          VhdlGenericActualsLookup,
          VhdlExternalPathsLookup,
          ModelDeclarationNamesLookup,
          ModelScopeNamesLookup,
          VhdlTypesByUnitLookup,
          VhdlCopyRegionsLookup,
          VhdlEditionTypesLookup {
        using VhdlIdentifierHash = LookupVhdlIdentifierHash;
        using VhdlIdentifierEqual = LookupVhdlIdentifierEqual;
        using Positions = LookupPositions;
        using VhdlDeclarationsByName = LookupVhdlDeclarationsByName;
        using VhdlTypeMembersByDeclaration = LookupVhdlTypeMembersByDeclaration;
        using VhdlTypeMembersByName = LookupVhdlTypeMembersByName;

        bool operator==(const LookupIndexContent&) const = default;
    };

    static constexpr std::size_t lookup_vhdl_table_count
        = static_cast<std::size_t>(vhdl::HirTable::count_);
    // units, declarations, statements, processes, types, expressions,
    // classes, udps, instances.
    static constexpr std::size_t lookup_systemverilog_table_count = 9U;
    // Model units, scopes, declarations, references(), origins.
    static constexpr std::size_t lookup_model_table_count = 5U;

    // The tables a section was built from: storage and size of each table,
    // the HIRs' structure generations (Hir::note_structure_changed) and, for
    // the verify-mode cross-check only, the revisions.
    struct LookupSnapshot {
        std::array<const void*, lookup_vhdl_table_count> vhdl_data { };
        std::array<std::size_t, lookup_vhdl_table_count> vhdl_sizes { };
        std::array<std::uint64_t, lookup_vhdl_table_count> vhdl_revisions { };
        std::array<const void*, lookup_systemverilog_table_count>
            systemverilog_data { };
        std::array<std::size_t, lookup_systemverilog_table_count>
            systemverilog_sizes { };
        std::array<const void*, lookup_model_table_count> model_data { };
        std::array<std::size_t, lookup_model_table_count> model_sizes { };
        std::uint64_t systemverilog_revision { };
        std::uint64_t systemverilog_generation { };
        std::uint64_t vhdl_generation { };
    };

    struct LookupSectionState {
        std::atomic<bool> built { };
        // Verify mode: compared with a fresh build since it was built (at
        // the snapshot's revisions).
        std::atomic<bool> verified { };
        LookupSnapshot snapshot;

        LookupSectionState() = default;
        LookupSectionState(const LookupSectionState& other) noexcept
            : built { other.built.load(std::memory_order_relaxed) }
            , verified { other.verified.load(std::memory_order_relaxed) }
            , snapshot { other.snapshot }
        {
        }
        LookupSectionState& operator=(
            const LookupSectionState& other) noexcept
        {
            built.store(other.built.load(std::memory_order_relaxed),
                std::memory_order_relaxed);
            verified.store(other.verified.load(std::memory_order_relaxed),
                std::memory_order_relaxed);
            snapshot = other.snapshot;
            return *this;
        }
    };

    struct LookupIndexes : LookupIndexContent {
        mutable std::array<LookupSectionState, lookup_section_count>
            sections { };
        RecordPositions units;
        RecordPositions declarations;
        RecordPositions types;
        RecordPositions expressions;
        RecordPositions statements;
        RecordPositions processes;
        RecordPositions instances;
    };

    [[nodiscard]] CompiledDeclarationView
    indexed_declaration(const DeclarationId id) const noexcept
    {
        return find_declaration(id).value_or(CompiledDeclarationView { });
    }
    [[nodiscard]] CompiledTypeView
    indexed_type(const TypeId id) const noexcept
    {
        return find_type(id).value_or(CompiledTypeView { });
    }
    [[nodiscard]] CompiledExpressionView
    indexed_expression(const ExpressionId id) const noexcept
    {
        return find_expression(id).value_or(CompiledExpressionView { });
    }
    [[nodiscard]] CompiledStatementView
    indexed_statement(const StatementId id) const noexcept
    {
        return find_statement(id).value_or(CompiledStatementView { });
    }
    [[nodiscard]] CompiledProcessView
    indexed_process(const ProcessId id) const noexcept
    {
        return find_process(id).value_or(CompiledProcessView { });
    }
    [[nodiscard]] CompiledInstanceView
    indexed_instance(const InstanceId id) const noexcept
    {
        return find_instance(id).value_or(CompiledInstanceView { });
    }

    std::vector<CompiledDependency> dependencies_;
    std::vector<CompiledReference> references_;
    std::vector<std::string> vhdl_analysis_order_;
    // Record positions are caught up by const lookups after an in-place
    // mutation (find_indexed); the mutex serializes that catch-up.
    mutable LookupIndexes lookup_indexes_;
    mutable std::mutex record_positions_mutex_;
    // Sections built after a change of their tables since the last refresh
    // (gate BD2 E1: a changed HIR is indexed again, never searched) live in
    // further LookupIndexes objects, kept until the next refresh so
    // handed-out spans stay valid; lookup_section_holders_[s] names the
    // object holding the latest build of section s (null: lookup_indexes_).
    // Builders may look up other sections (recursive mutex).
    mutable std::recursive_mutex lookup_sections_mutex_;
    mutable std::vector<std::unique_ptr<LookupIndexes>> stale_lookup_indexes_;
    mutable std::array<std::atomic<const LookupIndexes*>, lookup_section_count>
        lookup_section_holders_ { };
    // The indexes holding a current build of `section` (built on first use).
    [[nodiscard]] const LookupIndexes& lookup_section(
        LookupSection section) const noexcept;
    [[nodiscard]] bool lookup_section_current(
        const LookupSectionState& state, LookupSection section) const noexcept;
    [[nodiscard]] LookupSnapshot lookup_snapshot() const noexcept;
    struct LookupDependencies;
    [[nodiscard]] static const LookupDependencies& dependencies_of(
        LookupSection section) noexcept;
    [[nodiscard]] std::pair<const void*, std::size_t>
    systemverilog_table_storage(std::size_t index) const noexcept;
    [[nodiscard]] std::pair<const void*, std::size_t>
    model_table_storage(std::size_t index) const noexcept;
    template <typename Visitor>
    static decltype(auto) visit_lookup_section(
        LookupSection section, Visitor&& visitor);
    // Builds `section` into `indexes` (its fields empty) and records the
    // snapshot; caller holds lookup_sections_mutex_.
    void build_lookup_section(
        LookupIndexes& indexes, LookupSection section) const;
    // The sections built in compiled_design.cpp / _lookup_extended.cpp;
    // false: not this file's section.
    [[nodiscard]] bool build_core_lookup_section(
        LookupIndexes& indexes, LookupSection section) const;
    [[nodiscard]] bool build_extended_lookup_section(
        LookupIndexes& indexes, LookupSection section) const;
    // FSIM_VERIFY_LOOKUP_INDEXES (lookup_verify.hpp): once after each build
    // and again after each in-place change of its tables, a section equals
    // a fresh build of it, bucket by bucket (else std::abort). This covers
    // every lookup answered from a section, so the lookups themselves keep
    // no per-query old-scan shadow (gate BD2 K6).
    void verify_lookup_section(
        const LookupIndexes& indexes, LookupSection section) const noexcept;
    // Every section empty and unbuilt, record positions unbuilt.
    void reset_lookup_indexes() noexcept;
    // Before a move: sections of lookup_indexes_ that are not current (or
    // whose latest build lives in another object) are emptied, so moved
    // indexes hold current sections only.
    void drop_stale_lookup_sections() noexcept;
    // find_unit's identity checks while their section is current: built on
    // the first call after a refresh, never rebuilt on a change (the full
    // identity comparison answers then, as before).
    [[nodiscard]] const std::vector<UnitIdentityCheck>*
    current_unit_identity_checks() const noexcept;
    // find_unit by the full identity comparison (no checks section).
    [[nodiscard]] std::optional<CompiledUnitView> find_unit_checked(
        UnitId id) const noexcept;
    // Unit positions in semantics.units() by lookup identity (kind,
    // library, name, secondary name), caught up from the table's storage
    // like the record positions (gate BD2 E1: find_unit by identity never
    // scans the units).
    struct UnitIdentityIndex {
        const void* data { };
        std::size_t size { };
        std::unordered_map<std::string, std::vector<std::uint32_t>> positions;
        std::unordered_map<std::string, std::vector<std::uint32_t>> by_language;
    };
    mutable UnitIdentityIndex unit_identity_index_;
    // Extends the index over units appended since the last call (all of
    // them after a move or shrink of the unit storage); caller holds
    // record_positions_mutex_.
    void catch_up_unit_identity_index() const;
    [[nodiscard]] std::vector<std::uint32_t> unit_positions(UnitKind kind,
        std::string_view library, std::string_view name,
        std::string_view secondary_name) const;
    [[nodiscard]] std::vector<std::uint32_t> unit_language_positions(
        Language language, std::string_view library, std::string_view name,
        std::string_view secondary_name) const;

    template <typename Identities, typename SystemVerilogRecords,
        typename VhdlRecords, typename Id>
    [[nodiscard]] auto find_indexed(const Identities& identities,
        RecordPositions& positions, vhdl::HirTable table, Id id,
        const SystemVerilogRecords& systemverilog_records,
        const VhdlRecords& vhdl_records) const noexcept;
};

/// Proof that one immutable compiled design passed its complete structural
/// validation with current lookup indexes at an elaboration boundary. The
/// token borrows the design and is intentionally constructible only through
/// validate_compiled_design().
namespace detail {
struct VhdlInitializerMemoContext;
[[nodiscard]] std::shared_ptr<VhdlInitializerMemoContext>
make_vhdl_initializer_memo_context(const CompiledDesign& design);
}

class ValidatedCompiledDesign final {
public:
    [[nodiscard]] const CompiledDesign& design() const noexcept;
    /// Shared only by validated specializations derived from this design token.
    [[nodiscard]] const std::shared_ptr<detail::VhdlInitializerMemoContext>&
    initializer_memo_context() const noexcept;

private:
    friend std::optional<ValidatedCompiledDesign>
    validate_compiled_design(const CompiledDesign&);

    [[nodiscard]] static bool can_validate(
        const CompiledDesign&) noexcept;
    explicit ValidatedCompiledDesign(const CompiledDesign&) noexcept;

    const CompiledDesign* design_ { };
    std::shared_ptr<detail::VhdlInitializerMemoContext>
        initializer_memo_context_;
};

[[nodiscard]] std::optional<ValidatedCompiledDesign>
validate_compiled_design(const CompiledDesign&);

/// Empty when every VHDL instance record is claimed exactly once by its owning
/// unit or nested generate region and the semantic scope chain agrees.
[[nodiscard]] std::string vhdl_instance_ownership_error(
    const CompiledDesign&);

/// A VHDL declaration identity `source:offset:name`, as the parser spells
/// nominal types.
struct VhdlDeclarationIdentity {
    std::string_view source;
    std::uint64_t offset { };
    std::string_view name;
};
[[nodiscard]] std::optional<VhdlDeclarationIdentity>
parse_vhdl_declaration_identity(std::string_view spelling);

/// Whether `type`, declared at `identity`'s position, is the type it names:
/// one of the unit whose text declares it.
[[nodiscard]] bool vhdl_type_in_identity_unit(const CompiledDesign& design,
    const vhdl::TypeDefinition& type, const VhdlDeclarationIdentity& identity);

/// The type among `named` (definitions carrying the identity's simple name)
/// that `identity` designates: `ambiguous` when several remain, `none` when
/// no definition sits at its position.
struct VhdlIdentityTypeSelection {
    enum class Status : std::uint8_t { none, unique, ambiguous };
    Status status { Status::none };
    TypeId type;
};
[[nodiscard]] VhdlIdentityTypeSelection select_vhdl_identity_type(
    const CompiledDesign& design,
    std::span<const vhdl::TypeDefinition* const> named,
    const VhdlDeclarationIdentity& identity);

/// The definition at the end of a VHDL type's subtype/alias chain: the
/// first that is neither a subtype nor an alias. Null for a missing link or
/// a cycle. `Hir` is CompiledDesign or SpecializedHirUnit.
template <typename Hir>
[[nodiscard]] const vhdl::TypeDefinition* vhdl_base_type_definition(
    const Hir& hir, TypeId type)
{
    std::unordered_set<std::uint32_t> visited;
    while (type.valid() && visited.insert(type.value()).second) {
        const auto record = hir.find_type(type);
        if (!record || record->vhdl == nullptr) {
            return nullptr;
        }
        if (record->vhdl->form != vhdl::TypeForm::subtype
            && record->vhdl->form != vhdl::TypeForm::alias) {
            return record->vhdl;
        }
        type = record->vhdl->base.type_mark.target;
    }
    return nullptr;
}

/// The last type along a VHDL subtype/alias chain whose base is still
/// resolved; `type` itself when it is not a subtype or alias.
template <typename Hir>
[[nodiscard]] TypeId vhdl_root_type(const Hir& hir, TypeId type)
{
    std::unordered_set<std::uint32_t> visited;
    while (type.valid() && visited.insert(type.value()).second) {
        const auto record = hir.find_type(type);
        if (!record || record->vhdl == nullptr
            || (record->vhdl->form != vhdl::TypeForm::subtype
                && record->vhdl->form != vhdl::TypeForm::alias)
            || !record->vhdl->base.type_mark.target.valid()) {
            break;
        }
        type = record->vhdl->base.type_mark.target;
    }
    return type;
}

} // namespace fsim::semantic
