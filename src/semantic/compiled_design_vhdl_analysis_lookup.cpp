// SPDX-License-Identifier: Apache-2.0
#include "compiled_design_vhdl_analysis_internal.hpp"
#include "fsim/semantic/lookup_verify.hpp"
#include "fsim/project/project.hpp"
#include "fsim/semantic/compiled_design.hpp"
#include "fsim/semantic/vhdl_standard_declaration.hpp"
#include "fsim/support/vhdl_identifier.hpp"

#include <algorithm>
#include <cctype>
#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>

// Visibility over the declarative regions (IEEE 1076-2019 12.3, 12.4, 8.3).
// Names are compared as interned symbols; a declaration's profile is compared
// by type identity (the root type of each parameter and of the result), never
// by spelling.
namespace fsim::semantic::vhdl_names {

namespace {

constexpr std::size_t max_region_depth = 4096U;

/// Whether the point `before` lies before `at` for visibility: unordered
/// points (other files, generated text) are taken as already in force.
bool in_force(const TextPoint& before, const TextPoint& at) noexcept
{
    return !before.ordered || !at.ordered || !(before.file == at.file)
        || precedes(before, at);
}

/// 12.3: subprograms (functions, procedures, uninstantiated subprograms and
/// subprogram instances, 4.2.1, 4.4; subprogram aliases) and enumeration
/// literals are overloadable. An instance carries no callable record: its
/// profile is known after instantiation (BD2 V4), so it is no homograph of
/// another overloadable (profile_of).
bool overloadable(const vhdl::Declaration& declaration) noexcept
{
    using Form = vhdl::DeclarationForm;
    switch (declaration.form) {
    case Form::generic_function:
    case Form::generic_procedure:
    case Form::generic_function_template:
    case Form::generic_procedure_template:
    case Form::generic_function_instance:
    case Form::generic_procedure_instance:
    case Form::enumeration_literal:
        return true;
    default:
        return declaration.callable.has_value()
            || declaration.alias_signature.has_value();
    }
}

/// The base type of a subtype indication of a profile (4.5.1): the root of
/// the model type its type mark targets; for a mark without a model type
/// (a type or subtype of the compiler-served STD.STANDARD, e.g. INTEGER or
/// NATURAL, which name analysis stores as Name::standard; 16.3) the base
/// type the typing gives it (vhdl_base_type_of: NATURAL denotes INTEGER).
/// None when it is not known yet.
std::optional<vhdl::TypeIdentity> root_type_of(
    const CompiledDesign& design, const vhdl::SubtypeIndication& subtype)
{
    const auto target = subtype.type_mark.target;
    const auto root = target.valid() ? vhdl_root_type(design, target) : TypeId { };
    std::optional<CompiledTypeView> record;
    if (root.valid()) {
        record = design.find_type(root);
    }
    // A subtype chain that ends at a STANDARD type (`subtype word is
    // integer range ...`) has no model base type either.
    if (!root.valid()
        || (record && record->vhdl != nullptr
            && (record->vhdl->form == vhdl::TypeForm::subtype
                || record->vhdl->form == vhdl::TypeForm::alias))) {
        const auto type = vhdl_base_type_of(design, subtype);
        if (!type) {
            return std::nullopt;
        }
        return type;
    }
    vhdl::TypeIdentity type;
    type.kind = vhdl::TypeIdentity::Kind::declared;
    type.declared = root;
    return type;
}

/// The parameter and result type profile of an overloadable declaration
/// (12.3, 4.5.1), by root type identity (vhdl_profile_type). An
/// enumeration literal behaves as a parameterless function returning its
/// type (3.5.1).
struct Profile {
    bool function { };
    std::vector<VhdlProfileType> parameters;
    VhdlProfileType result;
};

/// 4.5.1: the same parameter and result type profile.
bool same_profile(const Profile& left, const Profile& right) noexcept
{
    return left.function == right.function
        && left.parameters.size() == right.parameters.size()
        && std::ranges::equal(left.parameters, right.parameters, same_vhdl_profile_type)
        && (!left.function || same_vhdl_profile_type(left.result, right.result));
}

/// nullopt when a type of the profile cannot be determined: the declaration
/// is then not a homograph of any other overloadable (no spelling fallback).
std::optional<Profile> profile_of(
    const CompiledDesign& design, const vhdl::Declaration& declaration)
{
    Profile profile;
    if (declaration.form == vhdl::DeclarationForm::enumeration_literal) {
        if (!declaration.subtype) {
            return std::nullopt;
        }
        const auto type = vhdl_profile_type(design, *declaration.subtype);
        if (!type) {
            return std::nullopt;
        }
        profile.function = true;
        profile.result = *type;
        return profile;
    }
    if (declaration.alias_signature.has_value()) {
        const auto& signature = *declaration.alias_signature;
        for (const auto& parameter : signature.parameters) {
            const auto type = vhdl_profile_type(design, parameter);
            if (!type) {
                return std::nullopt;
            }
            profile.parameters.push_back(*type);
        }
        if (signature.result) {
            const auto type = vhdl_profile_type(design, *signature.result);
            if (!type) {
                return std::nullopt;
            }
            profile.function = true;
            profile.result = *type;
        }
        return profile;
    }
    if (!declaration.callable) {
        return std::nullopt;
    }
    const auto& callable = *declaration.callable;
    profile.function = callable.function;
    for (const auto formal_id : callable.formals) {
        const auto formal = design.find_declaration(formal_id);
        if (!formal || formal->vhdl == nullptr || !formal->vhdl->subtype) {
            return std::nullopt;
        }
        const auto type = vhdl_profile_type(design, *formal->vhdl->subtype);
        if (!type) {
            return std::nullopt;
        }
        profile.parameters.push_back(*type);
    }
    if (callable.function) {
        if (!callable.return_type) {
            return std::nullopt;
        }
        const auto type = vhdl_profile_type(design, *callable.return_type);
        if (!type) {
            return std::nullopt;
        }
        profile.result = *type;
    }
    return profile;
}

/// The homograph test of one lookup, each declaration's profile built once
/// (C4: a designator with many overloads, as UVVM's to_string, tested every
/// inner/outer pair and rebuilt both profiles for each: 41% of the
/// uvvm_util compile). Valid while the design is unchanged: one lookup.
/// The profiles of declarations (by declaration id) that the homograph
/// test of one analysis run has determined: a profile, once its types are
/// known, does not change while the run lasts (the type marks it reads are
/// resolved once), so later lookups reuse it (C4: the profiles of UVVM's
/// to_string overloads were rebuilt by every lookup of to_string). A profile
/// not determined yet is computed again by each lookup.
using KnownProfiles = std::unordered_map<std::uint32_t, Profile>;

KnownProfiles& known_profiles(const Regions& regions)
{
    auto& slot = regions.lookup_cache();
    if (!slot) {
        slot = std::make_shared<KnownProfiles>();
    }
    return *static_cast<KnownProfiles*>(slot.get());
}

class ProfileMemo {
public:
    ProfileMemo(const CompiledDesign& design, KnownProfiles& known) noexcept
        : design_ { design }
        , known_ { known }
    {
    }

    /// 12.3: two declarations with the same designator are homographs when
    /// at least one is not overloadable, or both are and have the same
    /// profile. `a` and `b` carry the same designator (the caller's).
    bool homographs(const vhdl::Declaration& a, const vhdl::Declaration& b)
    {
        if (!overloadable(a) || !overloadable(b)) {
            return true;
        }
        const auto* const left = profile(a);
        if (left == nullptr) {
            return false;
        }
        const auto* const right = profile(b);
        return right != nullptr && same_profile(*left, *right);
    }

private:
    const Profile* profile(const vhdl::Declaration& declaration)
    {
        // (Node-based maps: a returned pointer survives later insertions.)
        const bool keyed = declaration.id.valid();
        if (keyed) {
            if (const auto found = known_.find(declaration.id.value());
                found != known_.end()) {
                if (lookup_verify_enabled()) {
                    const auto fresh = profile_of(design_, declaration);
                    if (!fresh || !same_profile(*fresh, found->second)) {
                        lookup_mismatch("compiled_design_vhdl_analysis_lookup.cpp:ProfileMemo");
                    }
                }
                return &found->second;
            }
        }
        auto [entry, inserted] = profiles_.try_emplace(&declaration);
        if (inserted) {
            entry->second = profile_of(design_, declaration);
            if (keyed && entry->second) {
                const auto stored = known_.try_emplace(
                    declaration.id.value(), std::move(*entry->second));
                entry->second.reset();
                profiles_.erase(entry);
                return &stored.first->second;
            }
        }
        return entry->second ? &*entry->second : nullptr;
    }

    const CompiledDesign& design_;
    KnownProfiles& known_;
    /// This lookup's: declarations without an id or without a known profile.
    std::unordered_map<const vhdl::Declaration*, std::optional<Profile>> profiles_;
};

/// The same entity: a declaration and its completion (a subprogram
/// specification and its body, a deferred constant and its full
/// declaration, an incomplete type and its full declaration, a package
/// declared as a declarative item and its body).
bool same_entity(const vhdl::Declaration& a, const vhdl::Declaration& b) noexcept
{
    return a.id == b.id || (a.completion && *a.completion == b.id)
        || (b.completion && *b.completion == a.id);
}

struct Gathered {
    bool non_overloadable { };
    std::vector<const vhdl::Declaration*> declarations;
};

/// The declarations of `designator` declared immediately in `region` that
/// `visible` accepts. A non-overloadable one is alone (the first: a later
/// one is its completion); otherwise every overloadable one, a completion
/// of an earlier one omitted.
template <typename Accept>
Gathered gather(const CompiledDesign& design, const Region& region,
    const support::SymbolId designator, const Accept& accept)
{
    Gathered result;
    const auto found = region.declared.find(designator.index());
    if (found == region.declared.end()) {
        return result;
    }
    for (const auto id : found->second) {
        const auto view = design.find_declaration(id);
        if (!view || view->vhdl == nullptr || !accept(*view->vhdl)) {
            continue;
        }
        const auto& declaration = *view->vhdl;
        if (!overloadable(declaration)) {
            result.non_overloadable = true;
            result.declarations.assign(1U, &declaration);
            return result;
        }
        const bool completion = std::ranges::any_of(result.declarations,
            [&](const vhdl::Declaration* earlier) {
                return same_entity(*earlier, declaration);
            });
        if (!completion) {
            result.declarations.push_back(&declaration);
        }
    }
    return result;
}

/// Whether region `outer` is `inner` or encloses it (12.1).
bool encloses(const Regions& regions, const ScopeId outer, const ScopeId inner)
{
    return regions.encloses(outer, inner);
}

/// A potentially visible entity (12.4): a declaration or a primary unit,
/// with the clause that makes it so.
struct Potential;

struct Potential {
    const vhdl::Declaration* declaration { };
    UnitId unit;
    SourceSpanId clause;
    /// A declaration of the compiler-served STD.STANDARD (declaration null,
    /// unit invalid).
    std::optional<StandardEntry> standard;
    /// `declaration` is a type declaration; the entity is an operation it
    /// implicitly declares (overloadable).
    bool implicit { };
    /// An entity of Region::undeclared of the region `region` (its value:
    /// whether overloadable).
    std::optional<bool> undeclared;
    std::optional<ScopeId> region;
    /// The compiler-served package STD.STANDARD itself (`use STD.STANDARD;`).
    bool standard_package { };
    /// Another compiler-served package of STD itself (`use STD.REFLECTION;`).
    support::SymbolId served_package;
    /// An entity of the compiler-served STD.REFLECTION (declaration null,
    /// unit invalid; 2019 16.12), of the package `served_unit`.
    std::optional<ServedEntry> served;
    support::SymbolId served_unit;

    [[nodiscard]] bool overloadable_entity() const noexcept
    {
        if (served) {
            return served->overloadable();
        }
        if (implicit) {
            return true;
        }
        if (undeclared) {
            return *undeclared;
        }
        if (standard) {
            return standard->overloadable();
        }
        return declaration != nullptr && overloadable(*declaration);
    }

    /// What same() compares, as one value: the entry's kind (the first of
    /// served, implicit, undeclared, STD.STANDARD itself, another served
    /// package, a STANDARD entry, a declaration or unit) and its identity
    /// within that kind. Two entries are the same exactly when their keys
    /// are equal.
    struct Key {
        std::uint8_t kind { };
        std::uintptr_t first { };
        std::uint32_t second { };
        bool operator==(const Key&) const = default;
    };
    struct KeyHash {
        std::size_t operator()(const Key& key) const noexcept
        {
            auto hash = static_cast<std::uint64_t>(key.first) * 0x9e3779b97f4a7c15ULL;
            hash ^= (static_cast<std::uint64_t>(key.second) << 8U) | key.kind;
            return static_cast<std::size_t>(hash ^ (hash >> 31U));
        }
    };
    [[nodiscard]] Key key() const noexcept
    {
        if (served) {
            return { 1U, static_cast<std::uintptr_t>(served->member),
                served->implicit ? 1U : 0U };
        }
        if (implicit) {
            return { 2U, reinterpret_cast<std::uintptr_t>(declaration), 0U };
        }
        if (undeclared) {
            return { 3U, region ? std::uintptr_t { 1U } : std::uintptr_t { 0U },
                region ? region->value() : 0U };
        }
        if (standard_package) {
            return { 4U, 0U, 0U };
        }
        if (served_package.valid()) {
            return { 5U, 0U, served_package.index() };
        }
        if (standard) {
            return { 6U, static_cast<std::uintptr_t>(standard->declaration),
                static_cast<std::uint32_t>(standard->kind) };
        }
        if (declaration != nullptr) {
            return { 7U, reinterpret_cast<std::uintptr_t>(declaration), 0U };
        }
        return { 8U, 0U, unit.value() };
    }

    [[nodiscard]] bool same(const Potential& other) const noexcept
    {
        if (served || other.served) {
            return served && other.served && served->member == other.served->member
                && served->implicit == other.served->implicit;
        }
        if (implicit || other.implicit) {
            return implicit && other.implicit && declaration == other.declaration;
        }
        if (undeclared || other.undeclared) {
            return undeclared.has_value() && other.undeclared.has_value()
                && region == other.region;
        }
        if (standard_package || other.standard_package) {
            return standard_package && other.standard_package;
        }
        if (served_package.valid() || other.served_package.valid()) {
            return served_package == other.served_package;
        }
        if (standard || other.standard) {
            return standard && other.standard
                && standard->declaration == other.standard->declaration
                && standard->kind == other.standard->kind;
        }
        return declaration != nullptr
            ? other.declaration == declaration
            : other.declaration == nullptr && other.unit == unit;
    }
};

/// Where `declaration` takes effect within its own region (12.3): the end
/// of the declaration, or of the incomplete type declaration it completes
/// (5.4.2).
TextPoint declared_from(const Regions& regions, const vhdl::Declaration& declaration)
{
    return regions.end(declaration.incomplete_source.value_or(declaration.source));
}

/// The type declarations of `region` implicitly declaring `designator`
/// that `accept` takes.
template <typename Accept>
std::vector<const vhdl::Declaration*> implicit_in(const CompiledDesign& design,
    const Region& region, const support::SymbolId designator,
    const Accept& accept)
{
    std::vector<const vhdl::Declaration*> result;
    const auto found = region.implicit.find(designator.index());
    if (found == region.implicit.end()) {
        return result;
    }
    for (const auto id : found->second) {
        const auto view = design.find_declaration(id);
        if (view && view->vhdl != nullptr && accept(*view->vhdl)) {
            result.push_back(view->vhdl);
        }
    }
    return result;
}

/// What the prefix of a `selected` use clause (its path without the last
/// part) denotes at the clause (12.4, 8.3); defined after Lookup.
Denotation selected_prefix(const Regions& regions, const UseClause& clause);

/// The nesting of `selected` clause expansions on this thread: a clause's
/// prefix is looked up by visibility, which reads the clause again.
thread_local unsigned selected_depth = 0U;
constexpr unsigned max_selected_depth = 4U;

/// The entities of `designator` declared in `region` (a package's or a
/// package instance's), as potentially visible through `source` (12.4).
void expand_region(const CompiledDesign& design, const Region& region,
    const support::SymbolId designator, const SourceSpanId source,
    std::vector<Potential>& out)
{
    const auto gathered = gather(design, region, designator,
        [](const vhdl::Declaration&) { return true; });
    for (const auto* declaration : gathered.declarations) {
        Potential entry;
        entry.declaration = declaration;
        entry.clause = source;
        out.push_back(entry);
    }
    if (gathered.non_overloadable) {
        return;
    }
    for (const auto* type : implicit_in(design, region, designator,
             [](const vhdl::Declaration&) { return true; })) {
        Potential entry;
        entry.declaration = type;
        entry.clause = source;
        entry.implicit = true;
        out.push_back(entry);
    }
    if (const auto found = region.undeclared.find(designator.index());
        found != region.undeclared.end()) {
        Potential entry;
        entry.clause = source;
        entry.undeclared = found->second;
        entry.region = region.scope;
        out.push_back(entry);
    }
}

/// 12.4 (1076-2008 and later): `use P.T` where T denotes a type or subtype
/// also makes potentially visible the enumeration literals and units of
/// the base type and the implicit declarations of predefined operations for
/// the type (those of `designator` here).
void expand_type_member(const Regions& regions, const UseClause& clause,
    const support::SymbolId designator, const vhdl::Unit* from,
    std::vector<Potential>& out)
{
    if (from == nullptr) {
        return;
    }
    const auto standard = project::parse_vhdl_standard(from->standard);
    if (!standard || standard_year(*standard) < 2008U) {
        return;
    }
    const auto& design = regions.design();
    const auto scope = regions.unit_scope(clause.unit);
    const auto* const region
        = scope ? regions.find(*scope) : static_cast<const Region*>(nullptr);
    if (region == nullptr) {
        return;
    }
    const auto accept = [](const vhdl::Declaration&) { return true; };
    std::vector<TypeId> types;
    for (const auto* named : gather(design, *region, clause.member, accept).declarations) {
        if ((named->form != vhdl::DeclarationForm::type
                && named->form != vhdl::DeclarationForm::subtype)
            || !named->declared_type) {
            continue;
        }
        types.push_back(*named->declared_type);
        // A subtype's base type (5.1): its literals and units.
        if (const auto* definition = design.vhdl_hir.find_type(*named->declared_type);
            definition != nullptr && definition->form == vhdl::TypeForm::subtype
            && definition->base.type_mark.target.valid()) {
            types.push_back(definition->base.type_mark.target);
        }
    }
    if (types.empty()) {
        return;
    }
    const auto named_type = [&](const TypeId id) {
        return std::ranges::find(types, id) != types.end();
    };
    for (const auto* type : implicit_in(design, *region, designator, accept)) {
        if (type->declared_type && named_type(*type->declared_type)) {
            Potential entry;
            entry.declaration = type;
            entry.clause = clause.source;
            entry.implicit = true;
            out.push_back(entry);
        }
    }
    for (const auto* declaration : gather(design, *region, designator, accept).declarations) {
        bool of_type = declaration->form == vhdl::DeclarationForm::enumeration_literal
            && declaration->subtype && named_type(declaration->subtype->type_mark.target);
        for (const auto id : types) {
            const auto* definition = design.vhdl_hir.find_type(id);
            if (definition == nullptr) {
                continue;
            }
            for (const auto& unit : definition->physical_units) {
                of_type = of_type || unit.declaration == declaration->id;
            }
        }
        if (of_type) {
            Potential entry;
            entry.declaration = declaration;
            entry.clause = clause.source;
            out.push_back(entry);
        }
    }
}

void expand_use(const Regions& regions, const UseClause& clause,
    const support::SymbolId designator, const vhdl::Unit* from,
    std::vector<Potential>& out)
{
    const auto& design = regions.design();
    const auto unit_entry = [&](const UnitId unit) {
        Potential entry;
        entry.unit = unit;
        entry.clause = clause.source;
        out.push_back(entry);
    };
    // The entities of a compiler-served package of STD (2019 16.12) named
    // `designator`; `type`: only those a use clause naming that type of
    // the package makes visible (12.4: the type, the operations it
    // implicitly declares and its literals), else all.
    const auto served_entries = [&](const support::SymbolId package,
                                    const std::optional<support::SymbolId> type) {
        if (from == nullptr) {
            return;
        }
        const auto std_library = support::vhdl_symbol("std");
        auto named_type = support::VhdlReflectionMember::none;
        if (type) {
            for (const auto& entry :
                regions.served_declarations(std_library, package, *type, *from)) {
                if (!entry.implicit) {
                    named_type = support::vhdl_reflection_base_type(entry.member);
                }
            }
        }
        for (const auto& found :
            regions.served_declarations(std_library, package, designator, *from)) {
            if (type && !(designator == *type)
                && (named_type == support::VhdlReflectionMember::none
                    || found.type != named_type)) {
                continue;
            }
            Potential entry;
            entry.clause = clause.source;
            entry.served = found;
            entry.served_unit = package;
            out.push_back(entry);
        }
    };
    const auto standard_entries = [&]() {
        if (from == nullptr) {
            return;
        }
        for (const auto& found : regions.standard_declarations(designator, *from)) {
            Potential entry;
            entry.clause = clause.source;
            entry.standard = found;
            out.push_back(entry);
        }
    };
    switch (clause.kind) {
    case UseClause::Kind::member:
    case UseClause::Kind::all_of_package: {
        if (clause.kind == UseClause::Kind::member
            && !(clause.member == designator)) {
            expand_type_member(regions, clause, designator, from, out);
            return;
        }
        const auto scope = regions.unit_scope(clause.unit);
        const auto* const region
            = scope ? regions.find(*scope) : static_cast<const Region*>(nullptr);
        if (region != nullptr) {
            expand_region(design, *region, designator, clause.source, out);
        }
        return;
    }
    case UseClause::Kind::all_of_library: {
        const auto units = regions.primary_units(clause.library, designator, from);
        for (const auto unit : units) {
            unit_entry(unit);
        }
        if (units.empty() && regions.standard_served()
            && clause.library == support::vhdl_symbol("std")
            && designator == support::vhdl_symbol("standard")) {
            // `use STD.all;` makes the compiler-served STANDARD visible.
            Potential entry;
            entry.clause = clause.source;
            entry.standard_package = true;
            out.push_back(entry);
        }
        return;
    }
    case UseClause::Kind::unit_name:
        for (const auto unit : regions.primary_units(clause.library, designator, from)) {
            if (unit == clause.unit) {
                unit_entry(unit);
            }
        }
        return;
    case UseClause::Kind::standard_all:
    case UseClause::Kind::standard_member:
        if (clause.kind == UseClause::Kind::standard_member
            && !(clause.member == designator)) {
            return;
        }
        standard_entries();
        return;
    case UseClause::Kind::standard_name:
        if (designator == support::vhdl_symbol("standard")) {
            Potential entry;
            entry.clause = clause.source;
            entry.standard_package = true;
            out.push_back(entry);
        }
        return;
    case UseClause::Kind::served_all:
        served_entries(clause.served, std::nullopt);
        return;
    case UseClause::Kind::served_member:
        served_entries(clause.served, clause.member);
        return;
    case UseClause::Kind::served_name:
        if (designator == clause.served) {
            Potential entry;
            entry.clause = clause.source;
            entry.served_package = clause.served;
            out.push_back(entry);
        }
        return;
    case UseClause::Kind::selected: {
        if (clause.path.size() < 2U || selected_depth >= max_selected_depth) {
            return;
        }
        const auto last = clause.path.back();
        const bool all = last == support::vhdl_symbol("all");
        if (!all && !(last == designator)) {
            return;
        }
        ++selected_depth;
        struct Leave {
            ~Leave() { --selected_depth; }
        } leave;
        const auto prefix = selected_prefix(regions, clause);
        switch (prefix.kind) {
        case Denotation::Kind::unit:
        case Denotation::Kind::region: {
            const auto scope = prefix.kind == Denotation::Kind::unit
                ? regions.unit_scope(prefix.unit)
                : prefix.scope;
            const auto* const region = scope ? regions.find(*scope)
                                             : static_cast<const Region*>(nullptr);
            if (region != nullptr) {
                expand_region(design, *region, designator, clause.source, out);
            }
            return;
        }
        case Denotation::Kind::standard_package:
            standard_entries();
            return;
        case Denotation::Kind::served_package:
            served_entries(prefix.served,
                all ? std::nullopt : std::optional<support::SymbolId> { last });
            return;
        case Denotation::Kind::library:
            if (all) {
                for (const auto unit :
                    regions.primary_units(prefix.library, designator, from)) {
                    unit_entry(unit);
                }
            }
            return;
        case Denotation::Kind::object:
        case Denotation::Kind::none:
            return;
        }
        return;
    }
    }
}

/// directly and potentially visible entities of `designator` (12.3, 12.4).
/// `resolution.candidates` and `resolution.units` are filled.
void collect(const Regions& regions, const support::SymbolId designator,
    const ScopeId scope, const TextPoint& at, Resolution& resolution)
{
    const auto& design = regions.design();
    std::vector<const vhdl::Declaration*> direct;
    std::vector<const vhdl::Declaration*> direct_implicit;
    bool direct_undeclared = false;
    // The non-overloadable entity without a declaration that ended the walk.
    bool hidden_by_undeclared = false;
    std::vector<const Region*> chain;
    bool hidden_by_non_overloadable = false;
    ProfileMemo profiles { design, known_profiles(regions) };

    const auto* const use_scope = design.find_scope(scope);
    // 3.4.2, 12.3: in a block configuration of a configuration declaration,
    // a declaration whose scope includes the end of the declarative part of
    // the block it configures (the innermost one) is visible as there:
    // that block's regions are walked first, whole (another unit's), then
    // the configuration's own.
    const UnitId configuration = use_scope != nullptr ? use_scope->unit : UnitId { };
    const auto* const configured = use_scope != nullptr
        ? regions.configured_block(configuration, at)
        : nullptr;
    // A use clause written in a block configuration: in force only within
    // the block configurations around `at` (its scope ends with the block
    // configuration's `end for`, 12.2).
    const auto in_block_configuration = [&](const TextPoint& point) {
        return configured != nullptr && regions.configured_block(configuration, point) != nullptr;
    };
    const auto within_configured = [&](const TextPoint& point) {
        for (const auto* block = configured; block != nullptr;
             block = regions.configured_parent(configuration, *block)) {
            if (point.ordered && block->begin.file == point.file
                && block->begin.offset <= point.offset && point.offset < block->end.offset) {
                return true;
            }
        }
        return false;
    };

    // 12.3: directly visible declarations, innermost region first.
    const auto walk = [&](const ScopeId start, const bool extended) {
        ScopeId current = start;
        std::optional<ScopeId> previous;
        for (std::size_t steps = 0; steps < max_region_depth; ++steps) {
            const auto* const region = regions.find(current);
            if (region == nullptr) {
                break;
            }
            chain.push_back(region);
            // 12.2, 12.3: inside one design unit the scope of a declaration is
            // textual (from the declaration to the end of its region), so a
            // declaration of this or of an enclosing region of the same unit is
            // visible only after its end, also from a nested region (a
            // subprogram body before a later declaration). The regions of
            // another unit (an entity's for its architecture, a package's for
            // its body, 12.2 a) f) g) i)) are read whole. A loop parameter's
            // region declares it before the loop's statements (10.10), wherever
            // its HIR span ends.
            const auto* const named = design.find_scope(current);
            const bool own = !extended
                && !(named != nullptr && named->role == ScopeRole::loop_parameters)
                && (steps == 0U
                    || (named != nullptr && use_scope != nullptr
                        && named->unit == use_scope->unit));
            // The declaration whose own region holds the use (a subprogram
            // body around a recursive call, a protected type or local package
            // around its members) is visible there: its specification, which
            // acts as its declaration (12.2), or its reserved word `is` (12.3)
            // lies before that region.
            const auto gathered = gather(design, *region, designator,
                [&](const vhdl::Declaration& declaration) {
                    return !own || in_force(declared_from(regions, declaration), at)
                        || (previous && declaration.nested_scope == previous);
                });
            if (gathered.non_overloadable) {
                // A non-overloadable declaration hides every outer homograph;
                // an inner overloadable one hides it (it is their homograph).
                if (direct.empty()) {
                    direct.push_back(gathered.declarations.front());
                }
                hidden_by_non_overloadable = true;
                break;
            }
            for (const auto* type : implicit_in(design, *region, designator,
                     [&](const vhdl::Declaration& declaration) {
                         return !own
                             || in_force(declared_from(regions, declaration), at);
                     })) {
                direct_implicit.push_back(type);
            }
            if (const auto found = region->undeclared.find(designator.index());
                found != region->undeclared.end()) {
                if (!found->second) {
                    // A non-overloadable entity without a declaration (a
                    // generate parameter, GUARD, a label): like a declaration.
                    if (direct.empty() && direct_implicit.empty()
                        && !direct_undeclared) {
                        direct_undeclared = true;
                        hidden_by_undeclared = true;
                    }
                    hidden_by_non_overloadable = true;
                    for (const auto* declaration : gathered.declarations) {
                        direct.push_back(declaration);
                    }
                    break;
                }
                direct_undeclared = true;
            }
            const auto inner_count = direct.size();
            for (const auto* declaration : gathered.declarations) {
                const bool hidden = std::any_of(direct.begin(),
                    direct.begin() + static_cast<std::ptrdiff_t>(inner_count),
                    [&](const vhdl::Declaration* inner) {
                        return profiles.homographs(*inner, *declaration);
                    });
                if (!hidden) {
                    direct.push_back(declaration);
                }
            }
            if (!region->enclosing) {
                break;
            }
            previous = current;
            current = *region->enclosing;
        }
    };
    if (configured != nullptr) {
        walk(configured->block, true);
        // 3.4.2: a declaration of the configured block that is a homograph
        // of one a use clause in the block configuration makes potentially
        // directly visible is not directly visible there.
        std::vector<Potential> configuration_hits;
        if (const auto* const own = regions.find(scope)) {
            for (const auto& clause : own->uses) {
                if (in_force(clause.after, at) && within_configured(clause.after)) {
                    expand_use(regions, clause, designator, regions.unit_of(scope),
                        configuration_hits);
                }
            }
        }
        if (!configuration_hits.empty()) {
            const bool non_overloadable_hit = std::ranges::any_of(configuration_hits,
                [](const Potential& hit) { return !hit.overloadable_entity(); });
            std::erase_if(direct, [&](const vhdl::Declaration* declaration) {
                return std::ranges::any_of(configuration_hits, [&](const Potential& hit) {
                    return hit.declaration != nullptr && !hit.implicit
                        ? profiles.homographs(*declaration, *hit.declaration)
                        : !hit.overloadable_entity() || !overloadable(*declaration);
                });
            });
            if (non_overloadable_hit) {
                direct_implicit.clear();
            }
            if (hidden_by_undeclared) {
                direct_undeclared = false;
                hidden_by_undeclared = false;
            }
            hidden_by_non_overloadable = hidden_by_undeclared
                || std::ranges::any_of(direct, [](const vhdl::Declaration* declaration) {
                       return !overloadable(*declaration);
                   });
        }
        if (!hidden_by_non_overloadable) {
            walk(scope, false);
        }
    } else {
        walk(scope, false);
    }

    // 12.4: potentially visible declarations; a directly visible homograph
    // hides them, so a non-overloadable direct one hides all.
    std::vector<Potential> potential;
    if (!hidden_by_non_overloadable) {
        std::vector<Potential> hits;
        const auto* const from = regions.unit_of(scope);
        for (const auto* region : chain) {
            for (const auto& clause : region->uses) {
                if (in_force(clause.after, at)
                    && (!in_block_configuration(clause.after)
                        || within_configured(clause.after))) {
                    expand_use(regions, clause, designator, from, hits);
                }
            }
        }
        const bool direct_any = !direct.empty() || !direct_implicit.empty()
            || direct_undeclared;
        // 12.4 a): the simple name of the design unit the place is in is a
        // homograph whose immediate scope encloses the place (12.2: an
        // architecture body's scope is the body; a primary unit's encloses
        // its secondary units), so it hides a potentially visible
        // declaration of the same designator (`attribute foo of foo :
        // architecture` in architecture foo names no attribute foo). A
        // declaration of the compiler-served STD.STANDARD is hidden the
        // same way: in entity `ns`, `ns` is the entity, not the unit of
        // TIME (`wait for 1 ns` is an error; nvc and xsim agree).
        const bool own_unit_name = from != nullptr
            && (unit_name_symbol(from->name, from->extended_name) == designator
                || (!from->primary_name.empty()
                    && (from->kind == vhdl::UnitKind::architecture
                        || from->kind == vhdl::UnitKind::package)
                    && unit_name_symbol(from->primary_name,
                           from->extended_primary_name)
                        == designator));
        // The unit itself, or the primary unit of a secondary one (the
        // units of that name in its library: one per edition), made
        // visible by `use work.all;` is the same named entity, not a
        // homograph of its name.
        const auto denotes_own_unit = [&](const Potential& hit) {
            if (hit.declaration != nullptr || hit.standard || hit.served
                || hit.undeclared || hit.standard_package
                || hit.served_package.valid() || !hit.unit.valid()) {
                return false;
            }
            if (hit.unit == from->id) {
                return true;
            }
            const auto primaries = regions.primary_units(
                support::vhdl_symbol(from->library), designator, from);
            return std::ranges::find(primaries, hit.unit) != primaries.end();
        };
        constexpr std::size_t kPotentialScan = 16U;
        std::unordered_set<Potential::Key, Potential::KeyHash> potential_keys;
        for (const auto& hit : hits) {
            if (own_unit_name && !denotes_own_unit(hit)) {
                continue;
            }
            // A directly visible declaration hides a potentially visible
            // homograph (12.4). An overloadable entity without a
            // vhdl::Declaration (a STANDARD or implicit operation) is
            // hidden only by a homograph of the
            // same profile, which 12.5 decides.
            const bool hidden = hit.declaration != nullptr && !hit.implicit
                ? std::any_of(direct.begin(), direct.end(),
                      [&](const vhdl::Declaration* inner) {
                          return profiles.homographs(*inner, *hit.declaration);
                      })
                    || ((direct_implicit.size() > 0U || direct_undeclared)
                        && !overloadable(*hit.declaration))
                : direct_any && !hit.overloadable_entity();
            // A short list is searched; a long one (an operator use-visible
            // from many packages) through the keys of its entries.
            const auto duplicate = [&] {
                if (potential.size() < kPotentialScan) {
                    return std::ranges::any_of(potential,
                        [&](const Potential& earlier) { return earlier.same(hit); });
                }
                if (potential_keys.empty()) {
                    for (const auto& earlier : potential) {
                        potential_keys.insert(earlier.key());
                    }
                }
                const bool found = potential_keys.contains(hit.key());
                if (lookup_verify_enabled()
                    && found != std::ranges::any_of(potential,
                           [&](const Potential& earlier) { return earlier.same(hit); })) {
                    lookup_mismatch("vhdl collect: potentially visible duplicate by key");
                }
                return found;
            }();
            if (!hidden && !duplicate) {
                potential.push_back(hit);
                if (!potential_keys.empty()) {
                    potential_keys.insert(potential.back().key());
                }
            }
        }
        // 12.3: an occurrence whose visible declarations all denote the
        // same named entity is legal. Potentially visible declarations that
        // are that entity's declaration and aliases of it (6.6: `use P.all;`
        // with type T and `use Q.all;` with `alias T is P.T;`) are made
        // directly visible as the one entity, not refused by 12.4 c) (owner
        // 12-04; nvc and xsim agree). Different entities stay ambiguous.
        if (potential.size() > 1U) {
            const auto entity = [&](const vhdl::Declaration* declaration)
                -> std::optional<DeclarationId> {
                for (std::size_t steps { }; declaration != nullptr && steps < 64U; ++steps) {
                    if (declaration->form != vhdl::DeclarationForm::alias) {
                        return declaration->id;
                    }
                    // A whole-entity alias (no signature, no part, 6.6.2,
                    // 6.6.3) whose name analysis is stored.
                    // While names are analyzed, the parser's target
                    // expression of a selected name is still kept
                    // (Analysis::complete_whole_object_aliases drops it).
                    const auto* const written = declaration->initializer
                        ? design.vhdl_hir.find_expression(*declaration->initializer)
                        : nullptr;
                    if (declaration->alias_signature
                        || (declaration->initializer
                            && (written == nullptr
                                || written->kind != vhdl::ExpressionKind::name))
                        || !declaration->alias_target || !declaration->alias_target->analyzed
                        || !declaration->alias_target->selected
                        || declaration->alias_target->selected_parts != 0U) {
                        return std::nullopt;
                    }
                    declaration = design.vhdl_hir.find_declaration(
                        *declaration->alias_target->selected);
                }
                return std::nullopt;
            };
            std::optional<DeclarationId> common;
            bool same = true;
            for (const auto& entry : potential) {
                const auto denoted = entry.declaration != nullptr && !entry.implicit
                        && !entry.standard && !entry.served && !entry.undeclared
                    ? entity(entry.declaration)
                    : std::nullopt;
                if (!denoted || (common && *common != *denoted)) {
                    same = false;
                    break;
                }
                common = denoted;
            }
            if (same && common) {
                const auto own = std::ranges::find_if(potential, [&](const Potential& entry) {
                    return entry.declaration->id == *common;
                });
                const Potential kept = own != potential.end() ? *own : potential.front();
                potential.assign(1U, kept);
            }
        }
        // 12.4: with a non-overloadable potentially visible homograph beside
        // another potentially visible entity, neither is made visible.
        const bool any_non_overloadable = std::ranges::any_of(
            potential, [](const Potential& entry) {
                return !entry.overloadable_entity();
            });
        if (any_non_overloadable && potential.size() > 1U) {
            resolution.status = Visibility::ambiguous;
            for (const auto& hit : hits) {
                if (hit.clause.valid()
                    && std::ranges::find(resolution.conflicting_uses, hit.clause)
                        == resolution.conflicting_uses.end()) {
                    resolution.conflicting_uses.push_back(hit.clause);
                }
            }
            return;
        }
    }

    for (const auto* declaration : direct) {
        resolution.candidates.push_back(declaration->id);
    }
    for (const auto* type : direct_implicit) {
        resolution.implicit.push_back(type->id);
    }
    resolution.undeclared = direct_undeclared;
    for (const auto& entry : potential) {
        if (entry.served) {
            (entry.served->implicit ? resolution.served_implicit : resolution.served)
                .push_back(entry.served->member);
            resolution.served_unit = entry.served_unit;
        } else if (entry.undeclared) {
            resolution.undeclared = true;
        } else if (entry.standard_package) {
            resolution.standard_package = true;
        } else if (entry.served_package.valid()) {
            resolution.served_package = entry.served_package;
        } else if (entry.implicit) {
            resolution.implicit.push_back(entry.declaration->id);
        } else if (entry.standard) {
            resolution.standard.push_back(*entry.standard);
        } else if (entry.declaration != nullptr) {
            resolution.candidates.push_back(entry.declaration->id);
        } else {
            resolution.units.push_back(entry.unit);
        }
    }
    resolution.status = resolution.candidates.empty() && resolution.units.empty()
            && resolution.standard.empty() && resolution.implicit.empty()
            && !resolution.undeclared && !resolution.standard_package
            && !resolution.served_package.valid() && resolution.served.empty()
            && resolution.served_implicit.empty()
        ? Visibility::not_found
        : Visibility::found;
}

/// What the found declarations denote as a prefix (8.3). `from` is the scope
/// the name is written in, when known: a subprogram (or other construct)
/// whose region encloses it is a region prefix.
Denotation classify(const Regions& regions,
    const std::vector<DeclarationId>& candidates,
    const std::optional<ScopeId> from)
{
    Denotation result;
    const auto& design = regions.design();
    std::optional<ScopeId> package_scope;
    for (const auto id : candidates) {
        const auto view = design.find_declaration(id);
        if (!view || view->vhdl == nullptr) {
            continue;
        }
        const auto& declaration = *view->vhdl;
        const vhdl::Declaration* completion = nullptr;
        // A package declaration's completion is its package body (4.8): a
        // package prefix denotes the declaration's region (12.1 d), as does
        // the template a generic-mapped copy is made of (4.9).
        if (declaration.completion
            && declaration.form != vhdl::DeclarationForm::package_declaration) {
            const auto later = design.find_declaration(*declaration.completion);
            completion = later ? later->vhdl : nullptr;
        }
        for (const auto* owner : { &declaration, completion }) {
            if (owner == nullptr || !owner->nested_scope) {
                continue;
            }
            if (from && encloses(regions, *owner->nested_scope, *from)) {
                result.kind = Denotation::Kind::region;
                result.scope = owner->nested_scope;
                result.declaration = declaration.id;
                return result;
            }
            if (declaration.form == vhdl::DeclarationForm::package_instance
                || declaration.form == vhdl::DeclarationForm::generic_package
                || declaration.form == vhdl::DeclarationForm::package_declaration) {
                package_scope = owner->nested_scope;
            }
        }
    }
    if (package_scope && candidates.size() == 1U) {
        // A package instance or generic package: its declarations.
        result.kind = Denotation::Kind::region;
        result.scope = package_scope;
        result.declaration = candidates.front();
        return result;
    }
    // An object, a function call's result, or any other declaration: what
    // follows is selected by type, not visibility (8.3, 8.4).
    result.kind = Denotation::Kind::object;
    if (candidates.size() == 1U) {
        result.declaration = candidates.front();
    }
    return result;
}

Denotation of_unit(const UnitId unit)
{
    Denotation result;
    result.kind = Denotation::Kind::unit;
    result.unit = unit;
    return result;
}

} // namespace

bool same_overload_profile(const CompiledDesign& design, const vhdl::Declaration& a,
    const vhdl::Declaration& b)
{
    const auto left = profile_of(design, a);
    const auto right = profile_of(design, b);
    return left && right && same_profile(*left, *right);
}

Lookup::Lookup(const Regions& regions)
    : regions_ { regions }
{
}

Resolution Lookup::visible(const support::SymbolId designator,
    const ScopeId scope, const TextPoint& at) const
{
    Resolution resolution;
    collect(regions_, designator, scope, at, resolution);
    return resolution;
}

Resolution Lookup::member(const Denotation& prefix,
    const support::SymbolId designator, const ScopeId from) const
{
    Resolution resolution;
    switch (prefix.kind) {
    case Denotation::Kind::library: {
        // 8.3: a primary unit of the library (13.1); WORK denotes the
        // working library of the unit the name is written in (13.2).
        auto library = prefix.library;
        if (library == support::vhdl_symbol("work")) {
            if (const auto* const unit = regions_.unit_of(from)) {
                library = regions_.library_of(*unit);
            }
        }
        const auto units = regions_.primary_units(library, designator, regions_.unit_of(from));
        if (units.empty() && regions_.standard_served()
            && library == support::vhdl_symbol("std")
            && designator == support::vhdl_symbol("standard")) {
            // The compiler-served package STD.STANDARD (16.3).
            resolution.standard_package = true;
            resolution.status = Visibility::found;
            return resolution;
        }
        if (const auto* const unit = regions_.unit_of(from); units.empty()
            && unit != nullptr && regions_.served_package(library, designator, *unit)) {
            // A compiler-served package of STD (STD.REFLECTION, 16.6).
            resolution.served_package = designator;
            resolution.status = Visibility::found;
            return resolution;
        }
        if (units.empty() && regions_.available_primary(library, designator)) {
            resolution.available_unit = true;
            resolution.available_library = library;
            resolution.available_name = designator;
            resolution.status = Visibility::found;
            return resolution;
        }
        resolution.units.assign(units.begin(), units.end());
        resolution.status = units.empty() ? Visibility::not_found
            : units.size() == 1U          ? Visibility::found
                                          : Visibility::ambiguous;
        return resolution;
    }
    case Denotation::Kind::unit:
    case Denotation::Kind::region: {
        // 8.3: a declaration of the unit's or region's declarative part.
        std::optional<ScopeId> scope = prefix.scope;
        if (prefix.kind == Denotation::Kind::unit) {
            scope = regions_.unit_scope(prefix.unit);
        }
        const auto* const region
            = scope ? regions_.find(*scope) : static_cast<const Region*>(nullptr);
        if (region == nullptr) {
            return resolution;
        }
        // 1076-2008/2019 8.3, 12.3: within an architecture body, the
        // declarations of the corresponding entity declaration and of the
        // architecture body itself are visible by selection after a prefix
        // that denotes the entity declaration (both regions are one
        // extended region, 12.1, so they declare no homographs of each
        // other).
        const auto* const architecture = prefix.kind == Denotation::Kind::region && scope
            ? corresponding_architecture(*scope, from)
            : nullptr;
        // 12.1 d): a package declaration and its body are one declarative
        // region; the body's own name (8.3, `p.k` in the body of p) selects
        // the declarations of both. The body's region encloses in the
        // declaration's.
        const Region* package_declaration = nullptr;
        if (prefix.kind == Denotation::Kind::region && scope && region->enclosing) {
            if (const auto* const unit = regions_.unit_of(*scope); unit != nullptr
                && unit->kind == vhdl::UnitKind::package && !unit->primary_name.empty()
                && unit->scope == *scope) {
                package_declaration = regions_.find(*region->enclosing);
            }
        }
        for (const auto* const searched : { region, architecture, package_declaration }) {
            if (searched == nullptr) {
                continue;
            }
            const auto gathered = gather(regions_.design(), *searched, designator,
                [](const vhdl::Declaration&) { return true; });
            for (const auto* declaration : gathered.declarations) {
                resolution.candidates.push_back(declaration->id);
            }
            if (!gathered.non_overloadable) {
                for (const auto* type : implicit_in(regions_.design(), *searched,
                         designator, [](const vhdl::Declaration&) { return true; })) {
                    resolution.implicit.push_back(type->id);
                }
                resolution.undeclared = resolution.undeclared
                    || searched->undeclared.contains(designator.index());
            }
        }
        resolution.status = resolution.candidates.empty()
                && resolution.implicit.empty() && !resolution.undeclared
            ? Visibility::not_found
            : Visibility::found;
        return resolution;
    }
    case Denotation::Kind::standard_package: {
        const auto* const unit = regions_.unit_of(from);
        if (unit == nullptr) {
            return resolution;
        }
        for (const auto& entry : regions_.standard_declarations(designator, *unit)) {
            resolution.standard.push_back(entry);
        }
        resolution.status = resolution.standard.empty() ? Visibility::not_found
                                                        : Visibility::found;
        return resolution;
    }
    case Denotation::Kind::served_package: {
        // 8.3: a declaration of the package, or an operation one of its
        // types implicitly declares (2019 16.12).
        const auto* const unit = regions_.unit_of(from);
        if (unit == nullptr) {
            return resolution;
        }
        for (const auto& entry :
            regions_.served_declarations(prefix.library, prefix.served, designator, *unit)) {
            (entry.implicit ? resolution.served_implicit : resolution.served)
                .push_back(entry.member);
        }
        if (!resolution.served.empty() || !resolution.served_implicit.empty()) {
            resolution.served_unit = prefix.served;
            resolution.status = Visibility::found;
        }
        return resolution;
    }
    case Denotation::Kind::object:
    case Denotation::Kind::none:
        break;
    }
    return resolution;
}

Denotation Lookup::denote(const support::SymbolId designator,
    const ScopeId scope, const TextPoint& at, Resolution& resolution) const
{
    resolution = Resolution { };
    collect(regions_, designator, scope, at, resolution);
    if (resolution.status == Visibility::ambiguous) {
        return { };
    }
    // A visible declaration.
    if (!resolution.candidates.empty()) {
        if (resolution.candidates.size() == 1U) {
            const auto view
                = regions_.design().find_declaration(resolution.candidates.front());
            if (view && view->vhdl != nullptr && view->vhdl->package
                && !view->vhdl->nested_scope) {
                return template_of(*view->vhdl);
            }
            if (view && view->vhdl != nullptr) {
                if (auto through = aliased(*view->vhdl, scope)) {
                    return *through;
                }
            }
        }
        return classify(regions_, resolution.candidates, scope);
    }
    // An enclosing named construct (process, block, generate, loop label,
    // entity, architecture): 8.3 allows its simple name as a prefix inside
    // it. The scope's name is interned here, on this rare path only.
    ScopeId current = scope;
    for (std::size_t steps = 0; steps < max_region_depth; ++steps) {
        const auto* const region = regions_.find(current);
        if (region == nullptr) {
            break;
        }
        const auto* const named = regions_.design().find_scope(current);
        // The construct's identifier (15.4.3): a label as written, a unit's
        // name with its extended flag (the root scope of an entity or
        // architecture), so `\E\` names only the extended entity.
        const auto named_symbol = [&] {
            const auto unit = regions_.design().find_unit(named->unit);
            if (named->spelling.empty() && unit && unit->vhdl != nullptr
                && unit->vhdl->scope == named->id) {
                return unit_name_symbol(unit->vhdl->name,
                    unit->vhdl->extended_name);
            }
            return scope_label_symbol(*named);
        };
        if ((named != nullptr && named->role == ScopeRole::named
                && named_symbol() == designator)
            || region->label == designator) {
            Denotation result;
            result.kind = Denotation::Kind::region;
            result.scope = current;
            return result;
        }
        if (!region->enclosing) {
            break;
        }
        current = *region->enclosing;
    }
    // A primary unit made visible by a use clause (12.4).
    if (!resolution.units.empty()) {
        if (resolution.units.size() > 1U) {
            resolution.status = Visibility::ambiguous;
            return { };
        }
        return of_unit(resolution.units.front());
    }
    // The compiler-served STD.STANDARD made visible by `use STD.STANDARD;`.
    if (resolution.standard_package) {
        Denotation result;
        result.kind = Denotation::Kind::standard_package;
        result.library = support::vhdl_symbol("std");
        return result;
    }
    if (resolution.served_package.valid()) {
        Denotation result;
        result.kind = Denotation::Kind::served_package;
        result.library = support::vhdl_symbol("std");
        result.served = resolution.served_package;
        return result;
    }
    // A STANDARD declaration (type, function, literal), an implicitly
    // declared operation or an entity without a declaration: selected by
    // type.
    if (!resolution.standard.empty() || !resolution.implicit.empty()
        || resolution.undeclared || !resolution.served.empty()
        || !resolution.served_implicit.empty()) {
        Denotation result;
        result.kind = Denotation::Kind::object;
        return result;
    }
    // A visible library logical name (13.2).
    if (regions_.library_visible(designator, scope, at)) {
        Denotation result;
        result.kind = Denotation::Kind::library;
        result.library = designator;
        return result;
    }
    return { };
}

Denotation Lookup::denote(const Resolution& resolution) const
{
    if (resolution.status != Visibility::found) {
        return { };
    }
    if (resolution.candidates.size() == 1U) {
        const auto view = regions_.design().find_declaration(
            resolution.candidates.front());
        if (view && view->vhdl != nullptr && view->vhdl->package
            && !view->vhdl->nested_scope) {
            return template_of(*view->vhdl);
        }
        if (view && view->vhdl != nullptr) {
            if (auto through = aliased(*view->vhdl, std::nullopt)) {
                return *through;
            }
        }
    }
    if (!resolution.candidates.empty()) {
        return classify(regions_, resolution.candidates, std::nullopt);
    }
    if (resolution.available_unit) {
        // A unit without HIR: it declares nothing visible here.
        return of_unit(UnitId { });
    }
    if (resolution.units.size() == 1U) {
        return of_unit(resolution.units.front());
    }
    if (resolution.standard_package) {
        Denotation result;
        result.kind = Denotation::Kind::standard_package;
        result.library = support::vhdl_symbol("std");
        return result;
    }
    if (resolution.served_package.valid()) {
        Denotation result;
        result.kind = Denotation::Kind::served_package;
        result.library = support::vhdl_symbol("std");
        result.served = resolution.served_package;
        return result;
    }
    if (!resolution.standard.empty() || !resolution.implicit.empty()
        || resolution.undeclared || !resolution.served.empty()
        || !resolution.served_implicit.empty()) {
        // A STANDARD type, function or literal, an implicitly declared
        // operation or an entity without a declaration: what follows is
        // selected by type (8.3).
        Denotation result;
        result.kind = Denotation::Kind::object;
        return result;
    }
    return { };
}

namespace {

/// Whether `region` of `unit` declares a formal generic (4.7: a package
/// with a generic clause is an uninstantiated package; a generic clause has
/// at least one interface element, 6.5.6.1).
[[nodiscard]] bool declares_formal_generic(const CompiledDesign& design, const UnitId unit,
    const ScopeId region)
{
    const auto* const items = design.vhdl_unit_items(unit);
    if (items == nullptr) {
        return false;
    }
    for (const auto position : items->declarations) {
        const auto& declaration = design.vhdl_hir.declarations()[position];
        if (declaration.scope != region) {
            continue;
        }
        switch (declaration.form) {
        case vhdl::DeclarationForm::generic_constant:
        case vhdl::DeclarationForm::generic_type:
        case vhdl::DeclarationForm::generic_function:
        case vhdl::DeclarationForm::generic_procedure:
        case vhdl::DeclarationForm::generic_package:
            return true;
        default:
            break;
        }
    }
    return false;
}

} // namespace

std::optional<Lookup::TemplateRegion> Lookup::template_region(
    const Denotation& denotation) const
{
    if (denotation.kind == Denotation::Kind::unit) {
        // A primary package unit with a generic clause (4.7); not an
        // entity, a package body, a package instantiation (4.9) or a
        // package without generics.
        const auto scope = regions_.unit_scope(denotation.unit);
        const auto* const unit = scope ? regions_.unit_of(*scope) : nullptr;
        if (unit == nullptr || unit->kind != vhdl::UnitKind::package
            || !unit->primary_name.empty() || unit->package_instance
            || !declares_formal_generic(regions_.design(), denotation.unit, *scope)) {
            return std::nullopt;
        }
        return TemplateRegion { denotation.unit, *scope, std::nullopt };
    }
    if (denotation.kind != Denotation::Kind::region || !denotation.scope
        || !denotation.declaration) {
        return std::nullopt;
    }
    const auto view = regions_.design().find_declaration(*denotation.declaration);
    if (!view || view->vhdl == nullptr
        || view->vhdl->form != vhdl::DeclarationForm::package_declaration
        || view->vhdl->nested_scope != denotation.scope) {
        return std::nullopt;
    }
    const auto& scopes = regions_.design().semantics.scopes();
    if (denotation.scope->value() >= scopes.size()) {
        return std::nullopt;
    }
    const auto owner = scopes[denotation.scope->value()].unit;
    // A package declared as a declarative item is an uninstantiated
    // package when it has a generic clause (4.7).
    if (!declares_formal_generic(regions_.design(), owner, *denotation.scope)) {
        return std::nullopt;
    }
    return TemplateRegion { owner, *denotation.scope, denotation.declaration };
}

const Region* Lookup::corresponding_architecture(const ScopeId entity, const ScopeId from) const
{
    // The prefix denotes the entity declaration: its unit's scope.
    const auto* const entity_region = regions_.find(entity);
    const auto* const entity_unit = regions_.unit_of(entity);
    if (entity_region == nullptr || entity_unit == nullptr
        || entity_unit->kind != vhdl::UnitKind::entity
        || regions_.unit_scope(entity_region->unit) != entity) {
        return nullptr;
    }
    // The architecture body the name is written in: the region of `from`'s
    // chain the entity's region immediately encloses (an architecture
    // body's region extends its entity's, 12.1).
    ScopeId current = from;
    for (std::size_t steps = 0; steps < max_region_depth; ++steps) {
        const auto* const region = regions_.find(current);
        if (region == nullptr || !region->enclosing) {
            return nullptr;
        }
        if (*region->enclosing == entity) {
            const auto* const unit = regions_.unit_of(current);
            if (unit == nullptr || unit->kind != vhdl::UnitKind::architecture
                || unit->scope != current) {
                return nullptr;
            }
            const auto standard = project::parse_vhdl_standard(unit->standard);
            return standard && *standard >= project::VhdlStandard::vhdl_2008 ? region : nullptr;
        }
        current = *region->enclosing;
    }
    return nullptr;
}

std::optional<Denotation> Lookup::aliased(
    const vhdl::Declaration& alias, const std::optional<ScopeId> from) const
{
    // IEEE 1076-2019 6.6.1: an alias declares an alternate name for its
    // named entity; 6.6.2 (nonobject aliases): of a library unit, a
    // package, a package instance, ... 8.3: the alias's simple name as a
    // prefix denotes what the aliased name denotes (`alias k is work.p;`:
    // `k.c` is an expanded name of P's declaration C).
    const auto* current = &alias;
    for (std::size_t hop { }; hop < max_region_depth; ++hop) {
        if (current->form != vhdl::DeclarationForm::alias) {
            if (hop == 0U) {
                return std::nullopt;
            }
            if (current->package && !current->nested_scope) {
                return template_of(*current);
            }
            // An object (or type, subprogram, ...) is selected from by type
            // through the alias itself (classify of the alias).
            auto denoted = classify(regions_, { current->id }, from);
            if (denoted.kind == Denotation::Kind::object) {
                return std::nullopt;
            }
            return denoted;
        }
        if (current->alias_signature || !current->alias_target) {
            return std::nullopt;
        }
        const auto& target = *current->alias_target;
        switch (target.entity) {
        case vhdl::NameEntity::library: {
            // `alias l is work;`: the library analysis stored (WORK as the
            // working library where the alias is declared); its primary
            // units are the members (8.3).
            Denotation result;
            result.kind = Denotation::Kind::library;
            result.library = target.entity_library;
            return result;
        }
        case vhdl::NameEntity::library_unit: {
            const auto* const unit = regions_.unit_of(current->scope);
            const auto units
                = regions_.primary_units(target.entity_library, target.entity_unit, unit);
            if (units.size() == 1U) {
                return of_unit(units.front());
            }
            if (units.empty()
                && regions_.available_primary(target.entity_library, target.entity_unit)) {
                // A unit without HIR: it declares nothing visible here.
                return of_unit(UnitId { });
            }
            return std::nullopt;
        }
        case vhdl::NameEntity::standard_package: {
            Denotation result;
            result.kind = Denotation::Kind::standard_package;
            result.library = support::vhdl_symbol("std");
            return result;
        }
        case vhdl::NameEntity::served:
            if (target.served_member == support::VhdlReflectionMember::none
                && target.entity_unit.valid()) {
                Denotation result;
                result.kind = Denotation::Kind::served_package;
                result.library = support::vhdl_symbol("std");
                result.served = target.entity_unit;
                return result;
            }
            return std::nullopt;
        default:
            break;
        }
        if (!target.analyzed || !target.selected || target.selected_parts != 0U) {
            return std::nullopt;
        }
        const auto view = regions_.design().find_declaration(*target.selected);
        if (!view || view->vhdl == nullptr || view->vhdl == current) {
            return std::nullopt;
        }
        current = view->vhdl;
    }
    return std::nullopt;
}

Denotation Lookup::template_of(const vhdl::Declaration& declaration) const
{
    // An interface package's members are those of the instance of its
    // template that the actual denotes (6.5.5): by visibility, those the
    // template declares.
    thread_local unsigned depth = 0U;
    if (depth >= max_selected_depth) {
        return { };
    }
    ++depth;
    struct Leave {
        ~Leave() { --depth; }
    } leave;
    return denote_name(declaration.package->template_name, declaration.scope,
        regions_.end(declaration.source));
}

Denotation Lookup::denote_name(const vhdl::Name& name, const ScopeId scope,
    const TextPoint& at) const
{
    const auto parts = support::split_vhdl_selected_name(name.text());
    if (parts.empty()) {
        return { };
    }
    Resolution resolution;
    auto denotation = denote(support::vhdl_symbol(parts.front()),
        scope, at, resolution);
    for (std::size_t index = 1U; index < parts.size(); ++index) {
        if (denotation.kind == Denotation::Kind::none
            || denotation.kind == Denotation::Kind::object) {
            return { };
        }
        resolution = member(denotation, support::vhdl_symbol(parts[index]), scope);
        denotation = denote(resolution);
    }
    return denotation;
}

namespace {

Denotation selected_prefix(const Regions& regions, const UseClause& clause)
{
    const Lookup lookup { regions };
    Resolution resolution;
    auto denotation = lookup.denote(
        clause.path.front(), clause.scope, clause.after, resolution);
    for (std::size_t index = 1U; index + 1U < clause.path.size(); ++index) {
        if (denotation.kind == Denotation::Kind::none
            || denotation.kind == Denotation::Kind::object) {
            return { };
        }
        resolution = lookup.member(denotation, clause.path[index], clause.scope);
        if (resolution.status != Visibility::found) {
            return { };
        }
        denotation = lookup.denote(resolution);
    }
    return denotation;
}

} // namespace

} // namespace fsim::semantic::vhdl_names

namespace fsim::semantic {

std::optional<VhdlProfileType> vhdl_profile_type(
    const CompiledDesign& design, const vhdl::SubtypeIndication& subtype)
{
    // An unspecified type indication (2019 5.8, 6.5.2) has the same base
    // type as any type for the profile (4.5.1).
    if (subtype.unspecified_class != vhdl::UnspecifiedTypeClass::none) {
        return VhdlProfileType { { }, true };
    }
    const auto type = vhdl_names::root_type_of(design, subtype);
    if (!type) {
        return std::nullopt;
    }
    return VhdlProfileType { *type, false };
}

bool same_vhdl_profile_type(const VhdlProfileType& left, const VhdlProfileType& right) noexcept
{
    return left.unspecified || right.unspecified || left.type == right.type;
}

namespace {

    /// The '\x1f'-separated lexical elements a declaration stores.
    [[nodiscard]] std::vector<std::string_view> lexical_elements(const std::string_view text)
    {
        std::vector<std::string_view> result;
        std::size_t begin { };
        while (!text.empty()) {
            const auto end = text.find('\x1f', begin);
            result.push_back(text.substr(begin, end == std::string_view::npos ? end : end - begin));
            if (end == std::string_view::npos) {
                break;
            }
            begin = end + 1U;
        }
        return result;
    }

    [[nodiscard]] bool identifier_element(const std::string_view element) noexcept
    {
        return !element.empty()
            && (std::isalpha(static_cast<unsigned char>(element.front())) != 0
                || element.front() == '\\');
    }

    [[nodiscard]] bool numeric_element(const std::string_view element) noexcept
    {
        return !element.empty() && std::isdigit(static_cast<unsigned char>(element.front())) != 0;
    }

    /// An abstract literal (15.5) as digits of its base and the power of the
    /// base they are scaled by: value = digits * base^scale.
    struct AbstractLiteral {
        std::vector<std::uint8_t> digits;
        std::uint32_t base { 10U };
        std::int64_t scale { };
        bool real { };
    };

    [[nodiscard]] std::optional<AbstractLiteral> abstract_literal(const std::string_view written)
    {
        std::string text;
        for (const auto character : written) {
            if (character != '_') {
                text.push_back(character);
            }
        }
        AbstractLiteral result;
        std::string_view mantissa { text };
        std::string_view exponent;
        if (const auto sharp = text.find('#'); sharp != std::string::npos) {
            const auto close = text.find('#', sharp + 1U);
            if (sharp == 0U || sharp > 2U || close == std::string::npos) {
                return std::nullopt;
            }
            result.base = static_cast<std::uint32_t>(std::stoul(text.substr(0U, sharp)));
            mantissa = std::string_view { text }.substr(sharp + 1U, close - sharp - 1U);
            const auto rest = std::string_view { text }.substr(close + 1U);
            if (!rest.empty()) {
                if (rest.front() != 'e' && rest.front() != 'E') {
                    return std::nullopt;
                }
                exponent = rest.substr(1U);
            }
        } else if (const auto mark = text.find_first_of("eE"); mark != std::string::npos) {
            mantissa = std::string_view { text }.substr(0U, mark);
            exponent = std::string_view { text }.substr(mark + 1U);
        }
        if (result.base < 2U || result.base > 16U) {
            return std::nullopt;
        }
        std::int64_t power { };
        bool negative { };
        if (!exponent.empty() && (exponent.front() == '+' || exponent.front() == '-')) {
            negative = exponent.front() == '-';
            exponent.remove_prefix(1U);
        }
        if (exponent.size() > 6U) {
            return std::nullopt;
        }
        for (const auto character : exponent) {
            if (std::isdigit(static_cast<unsigned char>(character)) == 0) {
                return std::nullopt;
            }
            power = power * 10 + (character - '0');
        }
        std::int64_t fraction { };
        for (const auto character : mantissa) {
            if (character == '.') {
                if (result.real) {
                    return std::nullopt;
                }
                result.real = true;
                continue;
            }
            const auto lower = static_cast<char>(std::tolower(static_cast<unsigned char>(character)));
            const auto digit = std::isdigit(static_cast<unsigned char>(lower)) != 0
                ? lower - '0'
                : (lower >= 'a' && lower <= 'f' ? lower - 'a' + 10 : 99);
            if (static_cast<std::uint32_t>(digit) >= result.base) {
                return std::nullopt;
            }
            result.digits.push_back(static_cast<std::uint8_t>(digit));
            fraction += result.real ? 1 : 0;
        }
        result.scale = (negative ? -power : power) - fraction;
        return result;
    }

    /// digits * base^up * other^other_up, as base-2^32 limbs without
    /// leading zeros.
    [[nodiscard]] std::vector<std::uint32_t> scaled_value(const AbstractLiteral& literal,
        const std::int64_t up, const std::uint32_t other, const std::int64_t other_up)
    {
        std::vector<std::uint32_t> limbs;
        const auto multiply_add = [&](const std::uint32_t factor, const std::uint32_t addend) {
            std::uint64_t carry { addend };
            for (auto& limb : limbs) {
                const auto product = std::uint64_t { limb } * factor + carry;
                limb = static_cast<std::uint32_t>(product);
                carry = product >> 32U;
            }
            if (carry != 0U) {
                limbs.push_back(static_cast<std::uint32_t>(carry));
            }
        };
        for (const auto digit : literal.digits) {
            multiply_add(literal.base, digit);
        }
        for (std::int64_t step { }; step < up; ++step) {
            multiply_add(literal.base, 0U);
        }
        for (std::int64_t step { }; step < other_up; ++step) {
            multiply_add(other, 0U);
        }
        while (!limbs.empty() && limbs.back() == 0U) {
            limbs.pop_back();
        }
        return limbs;
    }

    /// 4.10: a numeric literal may be replaced by one of the same value
    /// (an integer literal by an integer literal, a real by a real).
    [[nodiscard]] bool same_numeric_value(const std::string_view left, const std::string_view right)
    {
        const auto a = abstract_literal(left);
        const auto b = abstract_literal(right);
        if (!a || !b || a->real != b->real) {
            return false;
        }
        constexpr std::int64_t limit { 4096 };
        if (a->scale > limit || a->scale < -limit || b->scale > limit || b->scale < -limit) {
            return false;
        }
        // a * A^sa == b * B^sb, with every power moved to be non-negative.
        return scaled_value(*a, std::max<std::int64_t>(a->scale, 0), b->base,
                   std::max<std::int64_t>(-b->scale, 0))
            == scaled_value(*b, std::max<std::int64_t>(b->scale, 0), a->base,
                std::max<std::int64_t>(-a->scale, 0));
    }

    /// The number of elements `p1 . ... pn .` at `at` that precede `name`
    /// when the elements there are an expanded name `p1 . ... pn . name`
    /// (4.10: a simple name replaced by an expanded name whose suffix it is);
    /// 0 when they are not.
    [[nodiscard]] std::size_t expanded_prefix(const std::vector<std::string_view>& elements,
        const std::size_t at, const std::string_view name) noexcept
    {
        for (auto index = at; index + 2U < elements.size()
             && identifier_element(elements[index]) && elements[index + 1U] == ".";) {
            index += 2U;
            if (elements[index] == name) {
                return index - at;
            }
        }
        return 0U;
    }

    /// 4.10: the same sequence of lexical elements apart from the two
    /// allowed variations (the meaning of the names is checked apart).
    [[nodiscard]] bool same_lexical_elements(const std::string_view left, const std::string_view right)
    {
        const auto a = lexical_elements(left);
        const auto b = lexical_elements(right);
        std::size_t i { };
        std::size_t j { };
        while (i < a.size() && j < b.size()) {
            if (a[i] == b[j]
                || (numeric_element(a[i]) && numeric_element(b[j]) && same_numeric_value(a[i], b[j]))) {
                ++i;
                ++j;
                continue;
            }
            if (!identifier_element(a[i]) || !identifier_element(b[j])) {
                return false;
            }
            if (const auto skip = expanded_prefix(b, j, a[i]); skip != 0U) {
                j += skip;
            } else if (const auto skip_left = expanded_prefix(a, i, b[j]); skip_left != 0U) {
                i += skip_left;
            } else {
                return false;
            }
        }
        return i == a.size() && j == b.size();
    }

    /// 4.10: corresponding names of two specifications given the same
    /// meaning by the visibility rules, read from the stored analysis
    /// results; a formal or generic of one specification corresponds to the
    /// one at the same position of the other.
    class SameMeaning {
    public:
        explicit SameMeaning(const CompiledDesign& design) noexcept
            : design_ { design }
        {
        }

        void correspond(const DeclarationId left, const DeclarationId right)
        {
            corresponding_[left.value()] = right.value();
        }

        [[nodiscard]] bool declaration(const std::optional<DeclarationId> left,
            const std::optional<DeclarationId> right) const
        {
            if (!left || !right) {
                return left.has_value() == right.has_value();
            }
            const auto found = corresponding_.find(left->value());
            return found != corresponding_.end() ? found->second == right->value() : *left == *right;
        }

        [[nodiscard]] bool name(const vhdl::Name& left, const vhdl::Name& right) const
        {
            return declaration(left.selected, right.selected) && left.standard == right.standard
                && left.predefined_operation == right.predefined_operation
                && left.served_member == right.served_member;
        }

        [[nodiscard]] bool expression(const std::optional<ExpressionId> left,
            const std::optional<ExpressionId> right) const
        {
            if (!left || !right) {
                return left.has_value() == right.has_value();
            }
            std::vector<std::pair<ExpressionId, ExpressionId>> pending { { *left, *right } };
            while (!pending.empty()) {
                const auto [l, r] = pending.back();
                pending.pop_back();
                const auto* const a = design_.vhdl_hir.find_expression(l);
                const auto* const b = design_.vhdl_hir.find_expression(r);
                if (a == nullptr || b == nullptr) {
                    if (a != b) {
                        return false;
                    }
                    continue;
                }
                if (a->kind != b->kind || a->operands.size() != b->operands.size()
                    || a->associations.size() != b->associations.size()
                    || !declaration(a->resolved_declaration, b->resolved_declaration)
                    || a->resolved_standard != b->resolved_standard
                    || a->predefined_operation != b->predefined_operation
                    || a->referenced_name.has_value() != b->referenced_name.has_value()
                    || (a->referenced_name && !name(*a->referenced_name, *b->referenced_name))) {
                    return false;
                }
                for (std::size_t index { }; index < a->operands.size(); ++index) {
                    pending.emplace_back(a->operands[index], b->operands[index]);
                }
                for (std::size_t index { }; index < a->associations.size(); ++index) {
                    const auto& x = a->associations[index];
                    const auto& y = b->associations[index];
                    if (x.choices.size() != y.choices.size()) {
                        return false;
                    }
                    pending.emplace_back(x.value, y.value);
                    for (std::size_t choice { }; choice < x.choices.size(); ++choice) {
                        pending.emplace_back(x.choices[choice], y.choices[choice]);
                    }
                }
            }
            return true;
        }

        [[nodiscard]] bool ranges(const std::vector<vhdl::RangeConstraint>& left,
            const std::vector<vhdl::RangeConstraint>& right) const
        {
            if (left.size() != right.size()) {
                return false;
            }
            for (std::size_t index { }; index < left.size(); ++index) {
                if (!expression(left[index].left_expression, right[index].left_expression)
                    || !expression(left[index].right_expression, right[index].right_expression)) {
                    return false;
                }
            }
            return true;
        }

        [[nodiscard]] bool subtype(const vhdl::SubtypeIndication& left,
            const vhdl::SubtypeIndication& right) const
        {
            if (left.written_type_mark.has_value() != right.written_type_mark.has_value()
                || (left.written_type_mark && !name(*left.written_type_mark, *right.written_type_mark))
                || !name(left.resolution_function, right.resolution_function)
                || !expression(left.predefined_attribute_dimension, right.predefined_attribute_dimension)
                || !ranges(left.constraints, right.constraints)
                || left.element_constraints.size() != right.element_constraints.size()) {
                return false;
            }
            for (std::size_t index { }; index < left.element_constraints.size(); ++index) {
                if (!ranges(left.element_constraints[index].constraints,
                        right.element_constraints[index].constraints)) {
                    return false;
                }
            }
            return true;
        }

        /// A formal, generic or object declaration of the two specifications.
        [[nodiscard]] bool object(const vhdl::Declaration& left, const vhdl::Declaration& right)
        {
            if (left.form != right.form || left.subtype.has_value() != right.subtype.has_value()
                || (left.subtype && !subtype(*left.subtype, *right.subtype))
                || !expression(left.initializer, right.initializer)
                || left.callable.has_value() != right.callable.has_value()) {
                return false;
            }
            return !left.callable || callable(left, right);
        }

        [[nodiscard]] bool callable(const vhdl::Declaration& left, const vhdl::Declaration& right)
        {
            const auto& a = *left.callable;
            const auto& b = *right.callable;
            if (a.function != b.function || a.pure != b.pure || a.formals.size() != b.formals.size()
                || a.return_type.has_value() != b.return_type.has_value()
                || a.default_box != b.default_box
                || a.default_callable.has_value() != b.default_callable.has_value()
                || (a.default_callable && !name(*a.default_callable, *b.default_callable))) {
                return false;
            }
            for (std::size_t index { }; index < a.formals.size(); ++index) {
                correspond(a.formals[index], b.formals[index]);
            }
            for (std::size_t index { }; index < a.formals.size(); ++index) {
                const auto* const x = design_.vhdl_hir.find_declaration(a.formals[index]);
                const auto* const y = design_.vhdl_hir.find_declaration(b.formals[index]);
                if (x == nullptr || y == nullptr || !object(*x, *y)) {
                    return false;
                }
            }
            return !a.return_type || subtype(*a.return_type, *b.return_type);
        }

    private:
        const CompiledDesign& design_;
        std::unordered_map<std::uint32_t, std::uint32_t> corresponding_;
    };

    /// Both stored element sequences conform (4.10); a declaration whose
    /// elements are unknown conforms lexically only to another such.
    [[nodiscard]] bool same_stored_elements(const std::string_view left, const std::string_view right)
    {
        if (left.empty() || right.empty()) {
            return left.empty() == right.empty();
        }
        return same_lexical_elements(left, right);
    }

} // namespace

bool vhdl_specifications_conform(const CompiledDesign& design,
    const vhdl::Declaration& left, const vhdl::Declaration& right)
{
    using Form = vhdl::DeclarationForm;
    SameMeaning meaning { design };
    if (left.form == Form::generic_function_template || left.form == Form::generic_procedure_template) {
        if (right.form != left.form) {
            return false;
        }
        // A generic subprogram: its generic clause, then its subprogram
        // (4.2.1); the generic clause's elements lead the subprogram's.
        const auto parts = [&](const vhdl::Declaration& declaration) {
            std::vector<const vhdl::Declaration*> generics;
            const vhdl::Declaration* subprogram = nullptr;
            for (const auto child : declaration.children) {
                const auto* const record = design.vhdl_hir.find_declaration(child);
                if (record == nullptr) {
                    continue;
                }
                if (vhdl::is_generic_formal(record->form)) {
                    generics.push_back(record);
                } else if (record->form == Form::function || record->form == Form::procedure) {
                    subprogram = record;
                }
            }
            return std::pair { std::move(generics), subprogram };
        };
        const auto [left_generics, left_subprogram] = parts(left);
        const auto [right_generics, right_subprogram] = parts(right);
        if (left_subprogram == nullptr || right_subprogram == nullptr
            || left_generics.size() != right_generics.size()
            || !left_subprogram->callable || !right_subprogram->callable
            || !same_stored_elements(left_subprogram->callable->specification_lexemes,
                right_subprogram->callable->specification_lexemes)) {
            return false;
        }
        for (std::size_t index { }; index < left_generics.size(); ++index) {
            meaning.correspond(left_generics[index]->id, right_generics[index]->id);
        }
        for (std::size_t index { }; index < left_generics.size(); ++index) {
            if (!meaning.object(*left_generics[index], *right_generics[index])) {
                return false;
            }
        }
        return meaning.callable(*left_subprogram, *right_subprogram);
    }
    if (left.callable && right.callable) {
        return same_stored_elements(left.callable->specification_lexemes,
                   right.callable->specification_lexemes)
            && meaning.callable(left, right);
    }
    if (left.form == Form::constant && right.form == Form::constant && left.subtype && right.subtype) {
        return same_stored_elements(left.subtype_lexemes ? std::string_view { *left.subtype_lexemes }
                                                         : std::string_view { },
                   right.subtype_lexemes ? std::string_view { *right.subtype_lexemes }
                                         : std::string_view { })
            && meaning.subtype(*left.subtype, *right.subtype);
    }
    return false;
}

} // namespace fsim::semantic
