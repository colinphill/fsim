// SPDX-License-Identifier: Apache-2.0
#pragma once

// Interfaces between the files of compile-time VHDL name analysis (gate BD
// build D3). Frozen for the D3 worker round: a change goes through the lead.
//
//   compiled_design_vhdl_analysis_regions.cpp  Regions (12.1, 12.4 placement,
//                                              13.2 library clauses)
//   compiled_design_vhdl_analysis_lookup.cpp   Lookup (12.3, 12.4, 8.3)
//   compiled_design_vhdl_analysis_walk.cpp     visit_names, selected_parts
//   compiled_design_vhdl_analysis.cpp          analyze_vhdl_names (driver,
//                                              storing, diagnostics)
//
// Every comparison of names is a comparison of interned symbols
// (support::SymbolId, owner 11-19): text is interned once, where a region's
// table is built or a selected name is split, and never compared.

#include "fsim/semantic/compiled_design.hpp"
#include "fsim/semantic/compiled_design_vhdl_analysis.hpp"
#include "fsim/semantic/vhdl_hir.hpp"
#include "fsim/support/symbol.hpp"
#include "fsim/support/vhdl_identifier.hpp"
#include "fsim/support/vhdl_reflection_declarations.hpp"
#include "fsim/support/vhdl_standard_declaration.hpp"

#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <span>
#include <unordered_map>
#include <utility>
#include <vector>

namespace fsim::semantic::vhdl_names {

/// The identifier a named scope's label is (IEEE 1076-2008 15.4.3): the
/// label as written when the scope keeps it (Scope::spelling: an extended
/// identifier with its reverse solidi), else the decoded name, which is the
/// identifier of a basic label (gate BE H6 risk probes s04/s07).
[[nodiscard]] inline support::SymbolId scope_label_symbol(const Scope& scope)
{
    return support::vhdl_symbol(
        scope.spelling.empty() ? scope.name : scope.spelling);
}

/// The identifier of a design unit's name (decoded, with its extended flag).
[[nodiscard]] inline support::SymbolId unit_name_symbol(
    const std::string_view name, const bool extended)
{
    return support::vhdl_symbol(
        extended ? support::encode_vhdl_identifier(name, true)
                 : std::string { name });
}

/// The identifier of an instance label (Instance::spelling as Scope's).
[[nodiscard]] inline support::SymbolId instance_label_symbol(
    const vhdl::Instance& instance)
{
    return support::vhdl_symbol(
        instance.spelling.empty() ? instance.name : instance.spelling);
}

/// A point of the source text the visibility rules order: a declaration is
/// visible only after its end (12.3), a use clause makes names visible after
/// it (12.4). Points of different files, or of macro/generated text (a span
/// with an expansion), are unordered.
struct TextPoint {
    SourceFileId file;
    std::uint64_t offset { };
    bool ordered { };
};

/// True when `before` is ordered with `after` and lies at or before it (a
/// span end is exclusive: a declaration ending where a name starts precedes
/// it).
/// Unordered points never precede each other; a caller treats an unordered
/// declaration as already visible.
[[nodiscard]] bool precedes(const TextPoint& before, const TextPoint& after) noexcept;

/// One use clause (12.4) in force in a region, from a context clause, a
/// declarative part, or a context declaration a context reference names
/// (13.4); also the implicit `use STD.STANDARD.all` (13.2).
struct UseClause {
    enum class Kind : std::uint8_t {
        /// `use L.P.X;`: the declarations X of package P.
        member,
        /// `use L.P.all;`: every declaration of package P.
        all_of_package,
        /// `use L.all;`: every primary unit of library L.
        all_of_library,
        /// `use L.P;`: the simple name P of the primary unit.
        unit_name,
        /// `use STD.STANDARD.all;` (also the implicit clause of 13.2) where
        /// STANDARD is compiler-served (no STD.STANDARD unit in the design):
        /// its declarations are support::StandardDeclaration rows (16.3).
        standard_all,
        /// `use STD.STANDARD.X;` where STANDARD is compiler-served.
        standard_member,
        /// `use STD.STANDARD;` where STANDARD is compiler-served: the simple
        /// name STANDARD denotes the package.
        standard_name,
        /// `use STD.REFLECTION.all;`, `.X;` and `use STD.REFLECTION;` of
        /// the compiler-served STD.REFLECTION (2019 16.6): `served` names
        /// the package.
        served_all,
        served_member,
        served_name,
        /// A clause whose prefix is not a library logical name (`use P.all`
        /// after `use L.P;` or `use L.all;`, a package instance or a nested
        /// package, 4.9 and 8.3): `path` is resolved by visibility at the
        /// clause, in `scope`, when a name is looked up.
        selected,
    };
    Kind kind { Kind::member };
    /// The package (member, all_of_package) or primary unit (unit_name).
    UnitId unit;
    /// The library logical name (all_of_library; the unit's otherwise).
    support::SymbolId library;
    /// The member designator (member).
    support::SymbolId member;
    /// Names are use-visible from here (the end of the clause); the implicit
    /// clause is unordered (visible everywhere).
    TextPoint after;
    /// The clause's span, for FSIM-VHDL-NAME-002 (invalid when implicit).
    SourceSpanId source;
    /// selected: the parts of the clause's selected name (the last may be
    /// `all`) and the region the clause is written in.
    std::vector<support::SymbolId> path;
    ScopeId scope;
    /// served_*: the compiler-served package's simple name.
    support::SymbolId served;
};

/// A declarative region (12.1) as a symbol table.
/// A block configuration of a configuration declaration whose configured
/// block analysis found (3.4.2): the text it spans, the region of the block
/// it configures, and the block configuration it is nested in (an index
/// into its unit's list), whose text encloses it.
struct ConfiguredBlock {
    TextPoint begin;
    TextPoint end;
    ScopeId block;
    std::optional<std::uint32_t> parent;
};

struct Region {
    ScopeId scope;
    /// The region immediately enclosing this one (12.1): the parent scope;
    /// for the unit scope of a secondary unit (architecture, package body,
    /// configuration's block), the unit scope of its primary unit, whose
    /// region it extends (12.1 c, d).
    std::optional<ScopeId> enclosing;
    UnitId unit;
    /// The declarations declared immediately within this region, by the
    /// index of their designator's symbol, each list in declaration order.
    std::unordered_map<std::uint32_t, std::vector<DeclarationId>> declared;
    /// The operations a type declaration of this region implicitly declares
    /// (5.2.6, 5.3.2.4, 5.4.3, 5.5.2, 5.6, 5.7: relational and arithmetic
    /// operators, MINIMUM, MAXIMUM, TO_STRING, DEALLOCATE, FILE_OPEN, READ,
    /// ... in the edition of the region's unit), by the index of the
    /// operation designator's symbol: the type declarations declaring them.
    /// They are overloadable and have no vhdl::Declaration of their own.
    std::unordered_map<std::uint32_t, std::vector<DeclarationId>> implicit;
    /// Entities this region declares that have no vhdl::Declaration, by the
    /// index of their designator's symbol, with whether each is
    /// overloadable: a generate parameter (11.8), a statement label (implicitly declared,
    /// 11.1), a member of a package the compiler projects (VITAL, fixed,
    /// float, Synopsys: VhdlStandardPackageForm::projection).
    std::unordered_map<std::uint32_t, bool> undeclared;
    /// The label naming this region when its scope has none of its own (a
    /// labeled loop statement, 10.10), for an expanded name (8.3).
    support::SymbolId label;
    /// The use clauses written in this region, in source order: a unit's
    /// context clause belongs to its unit scope; a use clause of a
    /// declarative part belongs to the innermost scope whose span contains
    /// it (the parser lists every clause in Unit::context, with its span).
    std::vector<UseClause> uses;
    /// The library logical names library clauses of this region make
    /// visible (13.2), with the point each becomes visible from.
    std::vector<std::pair<support::SymbolId, TextPoint>> libraries;
};

/// One declaration of the compiler-served STD.STANDARD (16.3) a designator
/// names: a catalog row (type, subtype, function, attribute) or a literal
/// of an enumeration type / a unit of TIME, given by its type's row.
struct StandardEntry {
    enum class Kind : std::uint8_t { type, function, attribute, literal, unit };
    support::StandardDeclaration declaration { };
    Kind kind { Kind::type };
    /// 12.3: functions and enumeration literals are overloadable.
    [[nodiscard]] bool overloadable() const noexcept
    {
        return kind == Kind::function || kind == Kind::literal;
    }
};

/// An entity of the compiler-served STD.REFLECTION (2019 16.12) a
/// designator names: one of its declarations (`member`), or an operation
/// the type `member` implicitly declares (`implicit`; 5.2.6, 5.3.2.4,
/// 5.4.3). `type` is the type whose use clause (`use STD.REFLECTION.T;`,
/// 12.4) also makes the entity visible: the declaring type of an implicit
/// operation, a literal's enumeration type; none for another declaration.
struct ServedEntry {
    support::VhdlReflectionMember member { support::VhdlReflectionMember::none };
    bool implicit { };
    support::VhdlReflectionMember type { support::VhdlReflectionMember::none };
    /// 12.3: implicit operations and enumeration literals are overloadable.
    [[nodiscard]] bool overloadable() const noexcept
    {
        return implicit || support::vhdl_reflection_declaration(member).overloadable;
    }
};

/// Every declarative region of a design (regions.cpp). Built once, eagerly,
/// from vhdl_hir declarations, Model scopes and Unit::context; read-only
/// afterwards.
class Regions {
public:
    Regions(const CompiledDesign& design,
        std::span<const VhdlAvailablePrimary> available);
    ~Regions();
    Regions(const Regions&) = delete;
    Regions& operator=(const Regions&) = delete;

    /// Whether the package `name` of library `library` is compiler-served
    /// for the unit `from` (STD.REFLECTION in VHDL-2019, when the design
    /// has no unit of it; 16.12).
    [[nodiscard]] bool served_package(support::SymbolId library, support::SymbolId name,
        const vhdl::Unit& from) const;
    /// The entities named `designator` of the compiler-served package
    /// `name` of library `library` for the unit `from` (O(1)): its
    /// declaration of that designator, and the types of it that implicitly
    /// declare an operation of that designator (12.4); empty when the
    /// package is not served for `from` or declares none.
    [[nodiscard]] std::span<const ServedEntry> served_declarations(support::SymbolId library,
        support::SymbolId name, support::SymbolId designator, const vhdl::Unit& from) const;

    /// Whether `library` holds the primary unit `name` that the design has
    /// no HIR of (VhdlAvailablePrimary).
    [[nodiscard]] bool available_primary(
        support::SymbolId library, support::SymbolId name) const;

    /// Whether `unit` is a secondary unit whose primary unit the design has
    /// no HIR of (compiled elsewhere or in another edition): its names may
    /// denote the primary's declarations, so they are resolved when linked.
    [[nodiscard]] bool primary_missing(UnitId unit) const;

    /// Whether `scope` belongs to a 4.9 copy region (the design's persisted
    /// copy index, CompiledDesign::vhdl_copy_region): its names and
    /// expressions keep the template's analysis results and are not
    /// analyzed again.
    [[nodiscard]] bool instance_copy(ScopeId scope) const noexcept;
    /// The package body unit of the package unit `package` (12.1 d).
    [[nodiscard]] std::optional<UnitId> package_body(UnitId package) const noexcept;
    /// 3.4.2, 12.3: records that the block configuration spanning [begin,
    /// end) of configuration declaration `configuration` configures the
    /// block whose region is `block`. Registered in source order as the
    /// block specifications are resolved (outer before inner); a block
    /// configuration registered already is kept.
    void configure_block(UnitId configuration, const TextPoint& begin,
        const TextPoint& end, ScopeId block);
    /// The innermost registered block configuration of `configuration`
    /// whose text contains `at`, or nullptr (O(log n) plus its nesting).
    [[nodiscard]] const ConfiguredBlock* configured_block(
        UnitId configuration, const TextPoint& at) const noexcept;
    /// The block configuration `block` (of `configuration`) is nested in,
    /// or nullptr.
    [[nodiscard]] const ConfiguredBlock* configured_parent(
        UnitId configuration, const ConfiguredBlock& block) const noexcept;
    /// The architecture body named `name` (a simple name's symbol) of the
    /// entity unit `entity` (13.1; the block specification of a block
    /// configuration, 3.4.2), or none.
    [[nodiscard]] std::optional<UnitId> architecture(
        UnitId entity, support::SymbolId name) const noexcept;
    /// The package body of a package declaration that is a declarative
    /// item (4.7, 4.8), or none.
    [[nodiscard]] std::optional<DeclarationId> local_package_body(
        DeclarationId package) const noexcept;
    /// Whether `scope` is the region of a generic package declaration that
    /// is a declarative item (an uninstantiated package, 4.9) or its body.
    [[nodiscard]] bool generic_local_package(ScopeId scope) const noexcept;
    /// Whether the region `outer` is `inner` or encloses it, by the chain
    /// of enclosing regions (12.1: a secondary unit's region extends its
    /// primary unit's).
    [[nodiscard]] bool encloses(ScopeId outer, ScopeId inner) const noexcept;
    /// The protected type declaration a protected type body completes
    /// (5.6.3: the declaration of its designator in the body's region or a
    /// region it extends, 12.1), by the body's declaration; none when no
    /// such declaration is visible.
    [[nodiscard]] std::optional<DeclarationId> protected_type_of_body(
        DeclarationId body) const noexcept;
    /// Every package declaration that is a declarative item and has a
    /// body: package declaration id -> its package body declaration.
    [[nodiscard]] const std::unordered_map<std::uint32_t, DeclarationId>&
    local_package_bodies() const noexcept;

    /// The region of `scope`, or nullptr when the scope is not VHDL.
    [[nodiscard]] const Region* find(ScopeId scope) const noexcept;
    /// The design unit whose text `scope` belongs to, or nullptr.
    [[nodiscard]] const vhdl::Unit* unit_of(ScopeId scope) const noexcept;
    /// 6.6.3: the implicit aliases (literals, units, predefined operations)
    /// a nonobject alias `alias` declares once its name is resolved to an
    /// enumeration or physical type or subtype; nothing for another alias.
    void declare_type_alias(const vhdl::Declaration& alias);
    /// The library logical name of `unit` (WORK denotes it, 13.2).
    [[nodiscard]] support::SymbolId library_of(const vhdl::Unit& unit) const noexcept;
    /// The primary units of library `library` named `name` (13.1): entity,
    /// package, configuration, context, package instance declarations; of the
    /// compiler-served units only those of `from`'s edition when the design
    /// holds several editions' (owner 11-23).
    [[nodiscard]] std::span<const UnitId> primary_units(
        support::SymbolId library, support::SymbolId name, const vhdl::Unit* from) const;
    /// The scope a primary unit's declarations are declared in.
    [[nodiscard]] std::optional<ScopeId> unit_scope(UnitId unit) const noexcept;
    /// The innermost scope of `unit` whose text contains `span` (a
    /// declarative item the HIR lists at the unit, such as a configuration
    /// specification of a block, 7.3.1); the unit scope when none does.
    [[nodiscard]] ScopeId innermost_scope(
        const vhdl::Unit& unit, SourceSpanId span) const;
    /// The child scope of `scope` (a component declaration, a block, a
    /// process of it) holding the text `span` begins in, if any.
    [[nodiscard]] std::optional<ScopeId> child_scope_holding(
        ScopeId scope, SourceSpanId span) const;
    /// Whether library logical name `library` is visible at `at` in
    /// `scope`: STD and WORK always (13.2), the predefined environment's
    /// implicit libraries, and every library clause of an enclosing region
    /// in force at `at`.
    [[nodiscard]] bool library_visible(
        support::SymbolId library, ScopeId scope, const TextPoint& at) const;
    /// The declarations of the compiler-served STD.STANDARD (16.3) named
    /// `designator` in the edition of `unit` (catalog rows available in its
    /// standard, plus STANDARD's enumeration literals and TIME's units).
    [[nodiscard]] std::span<const StandardEntry> standard_declarations(
        support::SymbolId designator, const vhdl::Unit& unit) const;
    /// Whether STD.STANDARD is compiler-served for `unit`'s design (the
    /// design holds no STD.STANDARD unit).
    [[nodiscard]] bool standard_served() const noexcept;
    /// The begin and end points of a span.
    [[nodiscard]] TextPoint begin(SourceSpanId span) const noexcept;
    [[nodiscard]] TextPoint end(SourceSpanId span) const noexcept;
    /// The design.
    [[nodiscard]] const CompiledDesign& design() const noexcept;

    /// A slot for compiled_design_vhdl_analysis_lookup.cpp's run-wide
    /// cache (the profiles its homograph test has determined), owned with
    /// the regions: one analysis run.
    [[nodiscard]] std::shared_ptr<void>& lookup_cache() const noexcept;

private:
    struct State;
    std::unique_ptr<State> state_;
};

enum class Visibility : std::uint8_t {
    found,
    not_found,
    /// 12.4: two potentially visible non-overloadable homographs (neither
    /// is directly visible); also a library unit name visible as two units.
    ambiguous,
};

struct Resolution {
    Visibility status { Visibility::not_found };
    /// `found` means candidates, units, standard or implicit is non-empty.
    /// found: the one non-overloadable declaration, or every visible
    /// overloadable declaration of the designator (12.3: overloadable
    /// homographs do not hide each other; an explicit declaration hides an
    /// implicit predefined operation it is a homograph of, 12.3 b).
    std::vector<DeclarationId> candidates;
    /// found: the primary units (13.1) the name denotes: `L.P` through a
    /// library prefix, or ones `use L.P;` / `use L.all;` make potentially
    /// visible; for 12.4 a unit is a non-overloadable entity. `found` means
    /// candidates or units is non-empty.
    std::vector<UnitId> units;
    /// found: declarations of the compiler-served STD.STANDARD the name
    /// denotes (no vhdl::Declaration exists for them).
    std::vector<StandardEntry> standard;
    /// found: the name denotes the compiler-served package STD.STANDARD
    /// itself (`STD.STANDARD` as a prefix, 8.3).
    bool standard_package { };
    /// found: the name denotes entities of Region::undeclared.
    bool undeclared { };
    /// found: the name denotes a primary unit the design has no HIR of
    /// (another VHDL edition's unit, 13.1): `available_library`.`available_name`.
    bool available_unit { };
    support::SymbolId available_library;
    support::SymbolId available_name;
    /// found: the name denotes this compiler-served package of STD (when
    /// valid; Regions::served_declarations).
    support::SymbolId served_package;
    /// found: declarations of the compiler-served STD.REFLECTION the name
    /// denotes (no vhdl::Declaration exists for them; 2019 16.12), and
    /// its types whose implicitly declared operations have the designator
    /// (overloadable); `served_unit` is the package's simple name.
    std::vector<support::VhdlReflectionMember> served;
    std::vector<support::VhdlReflectionMember> served_implicit;
    support::SymbolId served_unit;
    /// found: type declarations whose implicitly declared operations have
    /// the designator (Region::implicit); overloadable.
    std::vector<DeclarationId> implicit;
    /// ambiguous: the spans of the conflicting use clauses.
    std::vector<SourceSpanId> conflicting_uses;
};

/// What a prefix of an expanded or selected name denotes (8.3).
struct Denotation {
    enum class Kind : std::uint8_t {
        none,
        /// A library logical name: its primary units are the members.
        library,
        /// A primary unit (package, entity, ...): its declarations.
        unit,
        /// The compiler-served package STD.STANDARD: its declarations are
        /// Regions::standard_declarations.
        standard_package,
        /// A compiler-served package of STD other than STANDARD (`served`):
        /// its declarations are Regions::served_declarations.
        served_package,
        /// A named construct enclosing the name (process, block, generate,
        /// subprogram, loop label) or a package instance / generic package:
        /// the declarations of `scope`.
        region,
        /// An object, or a value of a record or protected type: what
        /// follows is an element or method selected by type, not by
        /// visibility (8.3, 8.4); the walk stops resolving there.
        object,
    };
    Kind kind { Kind::none };
    support::SymbolId library;
    UnitId unit;
    std::optional<ScopeId> scope;
    std::optional<DeclarationId> declaration;
    /// served_package: the package's simple name.
    support::SymbolId served;
};

/// The base type of a subtype indication as the typing gives it
/// (Types::of_subtype, compiled_design_vhdl_typing_types.cpp): the root of
/// its type mark's target, else the STANDARD declaration its written type
/// mark denotes (16.3: NATURAL denotes INTEGER), else the declaration it
/// selects (6.3). A disengaged identity when it is not known.
[[nodiscard]] vhdl::TypeIdentity vhdl_base_type_of(
    const CompiledDesign& design, const vhdl::SubtypeIndication& subtype);

/// 12.3, 4.5.1: whether two overloadable declarations (subprograms,
/// enumeration literals, subprogram aliases) have the same parameter and
/// result type profile, by root type identity (lookup.cpp profile_of).
/// False when either profile is not known yet (a generic subprogram
/// instance, a type not determined).
[[nodiscard]] bool same_overload_profile(const CompiledDesign& design,
    const vhdl::Declaration& a, const vhdl::Declaration& b);

/// Visibility over Regions (lookup.cpp).
class Lookup {
public:
    explicit Lookup(const Regions& regions);

    /// What `designator` denotes at `at` in `scope` by visibility:
    /// directly visible declarations of the enclosing regions, innermost
    /// first (12.3: a nonoverloadable declaration hides an outer homograph;
    /// a declaration is visible only after its end within its own region),
    /// then use-visible ones (12.4: potentially visible declarations a
    /// directly visible homograph does not hide; two non-overloadable
    /// potentially visible homographs make neither visible => ambiguous).
    [[nodiscard]] Resolution visible(support::SymbolId designator,
        ScopeId scope, const TextPoint& at) const;

    /// `designator` selected within what `prefix` denotes (8.3): a primary
    /// unit of a library, a declaration of a unit's or a region's
    /// declarative part. Not found when `prefix` is an object.
    /// `from` is the scope the name is written in (STANDARD's members are
    /// those of its unit's edition).
    [[nodiscard]] Resolution member(const Denotation& prefix,
        support::SymbolId designator, ScopeId from) const;

    /// What the first simple name of a selected name denotes at `at` in
    /// `scope`: a visible declaration (unit, region, object), else a
    /// visible library logical name (13.2), else none. `resolution` gets
    /// the declaration resolution when it is one.
    [[nodiscard]] Denotation denote(support::SymbolId designator,
        ScopeId scope, const TextPoint& at, Resolution& resolution) const;

    /// What a member resolution denotes (unit, region or object), for the
    /// next selection of a selected name.
    [[nodiscard]] Denotation denote(const Resolution& resolution) const;

    /// What the uninstantiated package name of a package instantiation or
    /// interface package `declaration` denotes (4.9, 6.5.5).
    [[nodiscard]] Denotation instance_template(
        const vhdl::Declaration& declaration) const
    {
        return template_of(declaration);
    }

    /// What the simple or expanded name `name`, written at `at` in `scope`,
    /// denotes by visibility and selection (8.3, 12.3, 12.4).
    [[nodiscard]] Denotation denote_name(const vhdl::Name& name, ScopeId scope,
        const TextPoint& at) const;

    /// The region of an uninstantiated package a denotation names (4.9):
    /// a primary package unit's scope, or the nested region of a package
    /// declaration that is a declarative item (4.7), held by the unit that
    /// owns that region. None for anything else.
    struct TemplateRegion {
        UnitId unit;
        ScopeId scope;
        /// The package declaration of a declarative-item template.
        std::optional<DeclarationId> declaration;
    };
    [[nodiscard]] std::optional<TemplateRegion> template_region(
        const Denotation& denotation) const;

private:
    /// What an interface package `declaration` (6.5.5, no region of its
    /// own) denotes: the region of its generic package template.
    [[nodiscard]] Denotation template_of(const vhdl::Declaration& declaration) const;

    /// What the alias `alias` without a signature denotes as a prefix
    /// (6.6.1, 6.6.2, 8.3): what its aliased name denotes, through aliases
    /// of aliases. None when `alias` is no such alias or its aliased name
    /// has no stored result.
    [[nodiscard]] std::optional<Denotation> aliased(
        const vhdl::Declaration& alias, std::optional<ScopeId> from) const;

    /// The declarations of the architecture body `from` is written in
    /// named `designator`, when `entity` is the region of the entity
    /// declaration that architecture body corresponds to (VHDL-2008 on:
    /// 8.3, 12.3); none otherwise.
    [[nodiscard]] const Region* corresponding_architecture(
        ScopeId entity, ScopeId from) const;

    const Regions& regions_;
};

/// How a visited name is resolved.
enum class NameRole : std::uint8_t {
    /// A simple or selected name in an expression, alias target, subtype
    /// indication, profile, mode view, attribute specification, group,
    /// disconnection specification: resolved by visibility at its site.
    ordinary,
    /// A use clause's selected name (`L.P.X`, `L.P.all`, `L.P`): resolved
    /// from its library, never against the region it is written in.
    use_clause,
    /// An entity/configuration/component name of an instance, binding
    /// indication, block or component configuration.
    unit_reference,
    /// The `f` of a formal part `f(s)` in a binding indication's port map
    /// (6.5.7.1): a function name visible at the binding indication when
    /// `f` is no port of the bound entity (a conversion), which the linker
    /// decides; resolved by visibility without an error when nothing is
    /// found (`f` is then the port, indexed).
    conversion_function,
    /// A name actual of a binding indication's generic map (7.3.2.2): a
    /// local generic of the component, which the linker binds, or a type
    /// mark visible at the binding indication (a generic type's actual,
    /// 6.5.7.2); only a type or subtype found by visibility is stored,
    /// without an error when nothing is found.
    binding_type_actual,
    /// A choice of an aggregate written as a simple name (9.3.3): an
    /// element simple name of a record aggregate (selected by the
    /// aggregate's type, which typing decides) or a name of an array
    /// aggregate's choice (a constant, literal or discrete subtype, 12.3).
    /// Resolved by visibility without an error; only a result found is
    /// stored.
    aggregate_choice,
    /// The mode view name of a view-based interface (IEEE 1076-2019
    /// 6.5.2): a mode view declaration visible at the interface (12.3,
    /// 12.4). Resolved by visibility without the visibility errors; a name
    /// that is not visible, is ambiguous or denotes no mode view is
    /// FSIM-VHDL-SEM-109, reported from that resolution (the interface is
    /// NameSite::declaration). Only a mode view found is stored.
    mode_view,
    /// The component name of a configuration specification (7.3.1): a
    /// component visible where the specification is written, which is the
    /// innermost region containing it (the HIR lists block specifications
    /// at the unit).
    specification_component,
    /// The block specification of a block configuration of a configuration
    /// declaration (3.4.2): an architecture of the entity the enclosing
    /// item configures (3.4.1, 3.4.3), or the label of a block or generate
    /// statement of the enclosing block (NameSite::within). Another unit's
    /// region: nothing is stored on the name; the region is given back
    /// through NameSite::region.
    block_specification,
    /// The component name of a component configuration of a configuration
    /// declaration (3.4.3, 7.3.1): a component declaration visible at the
    /// end of the declarative part of the configured block, whose region is
    /// NameSite::scope.
    configuration_component,
    /// The implied name GUARD of a guarded assignment (11.6; the HIR keeps
    /// it as the statement's guard): resolved by visibility at the
    /// statement without an error; only a signal found is stored (a
    /// guarded block's implicit GUARD, 11.2, or an explicitly declared
    /// signal GUARD). Nothing stored: no GUARD signal is visible, which
    /// elaboration reports (FSIM-ELAB-VHDLGUARD-001).
    implicit_guard,
    /// The attribute designator of an attribute specification (7.2): an
    /// attribute declaration visible at the specification (a user one, or
    /// FOREIGN of STD.STANDARD). Resolved by visibility without the
    /// visibility errors; a designator that is not visible, is ambiguous
    /// or denotes no attribute is FSIM-VHDL-SEM-099, reported from that
    /// resolution. Only an attribute found is stored.
    attribute_designator,
    /// The generate specification of a block configuration written as a
    /// name (3.4.2): a constant or other value visible where the enclosing
    /// block configuration's items are (12.3), or an alternative label of
    /// the configured if or case generate statement, which visibility does
    /// not find. Resolved by visibility without an error; only a result
    /// found is stored.
    generate_specification,
};

/// One visibility-resolved name and the site it is resolved at (a Name
/// carries no scope of its own).
struct NameSite {
    vhdl::Name* name { };
    ScopeId scope;
    NameRole role { NameRole::ordinary };
    /// The instantiation whose target `name` is (unit_reference only).
    vhdl::Instance* instance { };
    /// The subtype indication whose written type mark `name` is.
    vhdl::SubtypeIndication* indication { };
    /// The declaration whose own subtype indication `indication` is (not a
    /// part of it, nor a profile's or a type definition's indication); the
    /// view-based interface whose mode view name `name` is (mode_view).
    std::optional<DeclarationId> declaration { };
    /// The generic map of the package instantiation whose uninstantiated
    /// package `name` is (4.9): its formal designators are bound in that
    /// package's generic clause once `name` resolves.
    std::vector<vhdl::Association>* generic_map { };
    /// The binding indication whose entity aspect `name` is (unit_reference
    /// only): its named formals are bound to the entity's formal generics
    /// and ports once `name` resolves (12.3 m, n).
    vhdl::BindingIndication* binding { };
    /// Set by the resolution: the region the name denotes for the walk (a
    /// block_specification's block; the entity scope of a binding's entity
    /// aspect).
    std::optional<ScopeId>* region { };
    /// block_specification: the region of the enclosing block, or of the
    /// entity whose architecture is named; none for the outermost block
    /// configuration of a configuration declaration (its entity's).
    std::optional<ScopeId> within { };
    /// block_specification: the text of its block configuration, registered
    /// with the block it configures (Regions::configure_block, 3.4.2).
    SourceSpanId configured_text { };
    /// A name in the actual part of a binding indication's association: the
    /// component region whose local generics and ports are visible by
    /// selection there (12.3 k, l), hiding any directly visible homograph.
    std::optional<ScopeId> locals { };
    /// The walk delivered a Name of the same source text in the same region
    /// before (the same occurrence projected into the HIR twice: a type
    /// declaration's own subtype indication and its type definition's base,
    /// scalar range and index constraints). It is resolved as the first was,
    /// and reported only there.
    bool repeated { };
};

/// Every visibility-resolved Name of `unit` (walk.cpp): its expressions
/// (with operands and associations), statements, declarations and their
/// profiles and subtypes, type definitions, processes, instances, generate
/// regions, context, disconnection specifications and configurations.
/// Context-resolved names (see analyze_vhdl_names) are not visited, nor is
/// the suffix part of an expression that selects record elements or names
/// an attribute (the walk visits only the Name; the driver stops at an
/// object prefix).
void visit_names(vhdl::Hir& hir, const vhdl::Unit& unit,
    const std::function<void(const NameSite&)>& visit);

/// IEEE 1076-2019 16.2.2, 16.2.3 (object_subtype.cpp): every subtype
/// indication of `unit` whose analyzed written type mark denotes an object
/// (or a record element of one, 8.3) becomes that object's subtype, an
/// index range the object's subtype leaves open constrained by the
/// object's own range (O'LEFT(d), O'RIGHT(d)), keeping its subtype
/// attribute; its written mark becomes the object's. Run after name
/// analysis, before typing.
void complete_vhdl_object_subtypes(CompiledDesign& design, UnitId unit);

/// Every visibility-resolved Name of the declaration `id` and its profile
/// (a package instantiation: its uninstantiated package name and generic
/// map actuals, 4.9).
void visit_declaration_names(vhdl::Hir& hir, DeclarationId id,
    const std::function<void(const NameSite&)>& visit);

/// As above, also setting Statement::loop_target of every exit and next
/// statement of `unit` (10.11, 10.12); the statements whose label names no
/// enclosing loop are appended to `unresolved_loop_controls`. After the
/// actuals of a configuration specification's binding indication are
/// resolved, `move_scope` (when given) is called with each actual that is
/// a simple name of a local of the component and the component's region,
/// the region it is read in (7.3.2.2, 12.3 k, l).
void visit_names(vhdl::Hir& hir, const vhdl::Unit& unit,
    const std::function<void(const NameSite&)>& visit,
    std::vector<StatementId>& unresolved_loop_controls,
    const std::function<void(ExpressionId, ScopeId)>* move_scope = nullptr);

/// The simple names of a selected name's text (`a.b.c`, `P."+"`,
/// `\ext.id\.x`), each interned with support::vhdl_symbol; empty for a
/// malformed text. A simple name is one part.
[[nodiscard]] std::vector<support::SymbolId> selected_parts(const vhdl::Name& name);

/// The symbol of a declaration's designator as its region declares it
/// (Region::declared): an extended identifier keeps its spelling (15.4.3),
/// a basic one is case folded.
[[nodiscard]] support::SymbolId declaration_symbol(const vhdl::Declaration& d);

} // namespace fsim::semantic::vhdl_names
