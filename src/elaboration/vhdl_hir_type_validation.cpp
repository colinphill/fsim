// SPDX-License-Identifier: Apache-2.0
#include "fsim/semantic/vhdl_subtype_marks.hpp"
#include "vhdl_hir_type_validation.hpp"
#include "vhdl_analysis_rules.hpp"
#include "fsim/semantic/vhdl_interface_package_map.hpp"
#include "fsim/support/stack_growth.hpp"
#include "fsim/support/symbol.hpp"
#include "fsim/support/vhdl_identifier.hpp"
#include "fsim/support/vhdl_standard_enumeration.hpp"

#include "elaborator_internal.hpp"

#include "fsim/elaboration/elaborator.hpp"
#include "fsim/semantic/compiled_design_resolver.hpp"
#include "fsim/semantic/lookup_verify.hpp"
#include "fsim/semantic/vhdl_native_identity.hpp"
#include "fsim/semantic/vhdl_standard_declaration.hpp"
#include "fsim/project/project.hpp"

#include <deque>
#include <algorithm>
#include <array>
#include <bit>
#include <charconv>
#include <cctype>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <functional>
#include <iostream>
#include <iterator>
#include <set>
#include <tuple>
#include <limits>
#include <map>
#include <numeric>
#include <optional>
#include <ranges>
#include <span>
#include <utility>
#include <string>
#include <string_view>
#include <unordered_map>
#include <unordered_set>

namespace fsim::elaboration {

// STD.ENV's TIME_RECORD (vhdl_environment_types.cpp).
[[nodiscard]] bool vhdl_environment_time_record_subtype(
    const semantic::SpecializedHirUnit&,
    const semantic::vhdl::SubtypeIndication&,
    semantic::ScopeId use_scope);

namespace {

using elaboration_detail::equal_ignoring_ascii_case;
using elaboration_detail::lowercase_ascii;
using elaboration_detail::lowercase_ascii_copy;
using elaboration_detail::simple_name_of;
using semantic::vhdl::RangeConstraint;
using semantic::vhdl::RangeKind;
using semantic::vhdl::SubtypeIndication;
using semantic::vhdl::TypeDefinition;
using semantic::vhdl::TypeForm;

// The number of values from `low` through `high` (low <= high), or nothing
// when it does not fit in 64 bits.
[[nodiscard]] constexpr std::optional<std::uint64_t> inclusive_extent(
    const std::int64_t low, const std::int64_t high) noexcept
{
    const auto distance = static_cast<std::uint64_t>(high)
        - static_cast<std::uint64_t>(low);
    return distance == std::numeric_limits<std::uint64_t>::max()
        ? std::nullopt
        : std::optional<std::uint64_t> { distance + 1U };
}

// A library unit fsim serves for STD or IEEE (IEEE 1076-2019 16; a
// precompiled artifact or a compiler projection), identified by how it was
// made, never by its library's spelling: a user unit is an ordinary design
// unit whatever library it is analyzed into.
[[nodiscard]] bool compiler_served_unit(const semantic::vhdl::Unit& unit) noexcept
{
    return unit.standard_package_form != support::VhdlStandardPackageForm::none
        || !unit.standard_package_revision.empty();
}

// A type mark analysis resolved to a type or subtype of the compiler-served
// STD.REFLECTION (IEEE 1076-2019 16.12): the entity it denotes has no
// declaration, so its stored result is the served member (12.3, 13.1), not
// a selection (gate BD2 K3). A TYPE_CLASS literal is no type mark.
[[nodiscard]] bool served_type_mark(const semantic::vhdl::Name& mark) noexcept
{
    return mark.entity == semantic::vhdl::NameEntity::served
        && mark.served_member != support::VhdlReflectionMember::none
        && support::vhdl_reflection_declaration(mark.served_member).kind
            != support::VhdlReflectionKind::literal;
}

enum class ProfileKind : std::uint8_t {
    unknown,
    scalar,
    integer,
    enumeration,
    array,
    record,
    string,
};

struct ArrayDimensionProfile {
    std::optional<std::int64_t> minimum;
    std::optional<std::int64_t> maximum;
    bool constrained { };
    bool descending { };
    bool null { };
    std::optional<std::int64_t> left { };
    std::optional<std::int64_t> right { };
    bool bounds_known { };
    bool direction_known { };
    bool null_known { };
};

struct TypeProfile {
    ProfileKind kind { ProfileKind::unknown };
    std::optional<std::int64_t> minimum;
    std::optional<std::int64_t> maximum;
    std::vector<ArrayDimensionProfile> dimensions;
    bool indefinite_element { };
};

class Validator final {
public:
    Validator(
        const semantic::SpecializedHirUnit& specialization,
        const semantic::vhdl::Unit& entity,
        const semantic::vhdl::Unit& architecture)
        : specialization_ { specialization }
        , entity_ { entity }
        , architecture_ { architecture }
    {
    }

    // Share the design-wide sets with the other validators of this design.
    void set_lowering_index(VhdlLoweringIndex* index) noexcept
    {
        lowering_index_ = index;
    }

    // Analysis mode (`fsim compile`): the validator decides only from the
    // unit as analyzed. Generic constants (even with a default, 9.4.3),
    // generic types, actuals and the bounds of unconstrained interface
    // objects (6.5.6.2, 6.5.7) are unknown, and an unknown value or type
    // reports nothing. Elaboration leaves the mode off.
    void set_analysis_mode(const bool analysis) noexcept
    {
        analysis_ = analysis;
    }

    // An analysis-only validator: the expression rules it answers read no
    // entity or architecture state.
    explicit Validator(const semantic::SpecializedHirUnit& specialization)
        : Validator { specialization, detached_unit(), detached_unit() }
    {
    }

    [[nodiscard]] bool locally_static(const semantic::ExpressionId id) const
    {
        std::unordered_set<std::uint32_t> active_expressions;
        std::unordered_set<std::uint32_t> active_declarations;
        return locally_static_expression(
            id, active_expressions, active_declarations);
    }

    // IEEE 1076-2019 9.4.3: whether an expression is globally static, by
    // the locally_static_expression rules with the primaries 9.4.3 adds
    // (globally_).
    [[nodiscard]] bool globally_static(const semantic::ExpressionId id) const
    {
        const bool saved = globally_;
        globally_ = true;
        std::unordered_set<std::uint32_t> active_expressions;
        std::unordered_set<std::uint32_t> active_declarations;
        const bool result = locally_static_expression(
            id, active_expressions, active_declarations);
        globally_ = saved;
        return result;
    }

    // The set evaluated_before_run answers from (one walk).
    [[nodiscard]] std::unordered_set<std::uint32_t> take_evaluated_before_run()
    {
        if (!evaluated_expressions_) {
            collect_evaluated_expressions();
        }
        auto result = std::move(*evaluated_expressions_);
        evaluated_expressions_.reset();
        return result;
    }

    [[nodiscard]] std::vector<VhdlHirTypeValidationIssue> run()
    {
        collect_unit_types(entity_);
        collect_unit_types(architecture_);
        validate_unit_objects(entity_);
        validate_unit_objects(architecture_);
        validate_actual_types();
        for (const auto id : relevant_types_) {
            const auto type = specialization_.find_type(
                semantic::TypeId::from_index(id));
            // At analysis a package's types are its own analysis's
            // (run_declared_types): reported once, in the package.
            if (type && type->vhdl != nullptr
                && !(analysis_ && declared_in_package(*type->vhdl))) {
                validate_type_definition(*type->vhdl);
            }
        }
        validate_operations();
        validate_instance_boundaries();
        if (analysis_) {
            validate_generate_staticness(architecture_.generates);
            validate_generic_map_subtypes();
        }
        return std::move(issues_);
    }

    // A package declaration or body (4.7, 4.8) as analyzed, by the rules
    // run() applies to an architecture: the objects the unit declares
    // (5.2.1, 6.4.2), each type it declares whether or not an object uses
    // it (5.2, 5.3.2; a type of another unit is that unit's to check), and
    // the declarations, statements and expressions of its subprograms,
    // nested packages and protected type bodies, all regions of this one
    // unit (selected_scope compares the unit). The template of a generic
    // package is checked as written: a rule that needs the value of a
    // formal generic (9.4.3) or its actual type reports nothing at
    // analysis.
    [[nodiscard]] std::vector<VhdlHirTypeValidationIssue> run_package()
    {
        collect_unit_types(entity_);
        validate_unit_objects(entity_);
        for (const auto id : relevant_types_) {
            const auto type = specialization_.find_type(
                semantic::TypeId::from_index(id));
            if (type && type->vhdl != nullptr
                && declaring_unit(*type->vhdl) == entity_.id) {
                validate_type_definition(*type->vhdl);
            }
        }
        validate_operations();
        return std::move(issues_);
    }

    // The generic-mapped packages (4.9) of a package unit as elaborated
    // (14.4.1, 14.2): the regions of its package instantiations' copies,
    // under the instances' actuals (a design-unit instance is one copy;
    // the body copy is made at elaboration, 13.5), by the rules run()
    // applies to an architecture at elaboration. Each object declared in a
    // copy region (6.4.2) and each type a copy declares or an object of it
    // uses (5.2, 5.3.2), then the declarations, statements and expressions
    // of the copies' subprograms, nested packages and protected bodies. A
    // formal copy (6.5.5) is not elaborated; subprogram completion (4.10)
    // is the template's rule.
    [[nodiscard]] std::vector<VhdlHirTypeValidationIssue> run_package_copies()
    {
        copies_ = true;
        const auto& design = specialization_.design();
        for (const auto position : selected_items().declarations) {
            // The declarations of the copied package and package body
            // regions (and of nested packages and protected type bodies),
            // as an architecture's declarative part; not a subprogram's.
            const auto& stored = design.vhdl_hir.declarations()[position];
            if (within_subprogram(stored.scope)) {
                continue;
            }
            if (stored.declared_type) {
                collect_type(*stored.declared_type);
            }
            if (stored.subtype) {
                collect_subtype(*stored.subtype);
            }
            using Form = semantic::vhdl::DeclarationForm;
            if (stored.form == Form::signal || stored.form == Form::constant
                || stored.form == Form::variable) {
                validate_object(stored);
            }
        }
        for (const auto id : relevant_types_) {
            const auto type = specialization_.find_type(
                semantic::TypeId::from_index(id));
            if (type && type->vhdl != nullptr
                && selected_scope(type_declaration_scope(*type->vhdl))) {
                validate_type_definition(*type->vhdl);
            }
        }
        validate_operations();
        return std::move(issues_);
    }

private:
    // Whether a scope is one this run validates: a region of the entity or
    // the architecture (one unit for a package); for run_package_copies,
    // within a copy region of a package instantiation, not a formal copy.
    [[nodiscard]] bool selected_scope(const semantic::ScopeId scope) const
    {
        const auto& scopes = specialization_.design().semantics.scopes();
        if (!scope.valid() || scope.value() >= scopes.size()
            || (scopes[scope.value()].unit != entity_.id
                && scopes[scope.value()].unit != architecture_.id)) {
            return false;
        }
        if (!copies_) {
            return true;
        }
        const auto region = specialization_.design().vhdl_copy_region(scope);
        return region && !region->formal;
    }

    // The design unit whose region declares a type (its declaration's
    // scope's unit); invalid for a type no declaration declares.
    semantic::UnitId declaring_unit(const TypeDefinition& type) const
    {
        const auto* scope
            = specialization_.design().find_scope(type_declaration_scope(type));
        return scope != nullptr ? scope->unit : semantic::UnitId { };
    }

    bool declared_in_package(const TypeDefinition& type) const
    {
        const auto unit = specialization_.design().find_unit(declaring_unit(type));
        return unit && unit->vhdl != nullptr
            && unit->vhdl->kind == semantic::vhdl::UnitKind::package;
    }

    // The whole-HIR sets that do not depend on the specialization's actuals,
    // derived on first use and kept on the shared lowering index when there
    // is one.
    const VhdlLoweringIndex::ValidationFacts& validation_facts() const
    {
        const auto& hir = specialization_.design().vhdl_hir;
        auto& slot = lowering_index_ != nullptr
            ? lowering_index_->current(hir).validation_facts
            : local_validation_facts_;
        if (slot) {
            return *slot;
        }
        auto& facts = slot.emplace();
        // A protected type's methods have their bodies in the protected type
        // body, which may be in a package body.
        for (const auto& type : hir.types()) {
            for (const auto member : type.protected_members) {
                facts.protected_methods.insert(member.value());
            }
        }
        for (const auto& instance : hir.instances()) {
            for (const auto& association : instance.port_map) {
                if (association.expression) {
                    facts.linkage_uses.insert(
                        association.expression->value());
                }
            }
        }
        for (const auto& stored : hir.expressions()) {
            if (stored.kind == semantic::vhdl::ExpressionKind::call
                && stored.text.starts_with('\'')
                && !stored.operands.empty()) {
                facts.linkage_uses.insert(stored.operands.front().value());
            }
            if (stored.kind == semantic::vhdl::ExpressionKind::index
                && !stored.operands.empty()) {
                facts.inner_indices.insert(stored.operands.front().value());
            }
        }
        return facts;
    }

    const TypeDefinition* type_definition(const semantic::TypeId id) const
    {
        const auto type = specialization_.find_type(id);
        return type && type->vhdl != nullptr ? type->vhdl : nullptr;
    }

    semantic::ScopeId type_declaration_scope(
        const TypeDefinition& definition) const
    {
        if (!definition.declaration.valid()) {
            return {};
        }
        const auto declaration = specialization_.find_declaration(
            definition.declaration);
        return declaration && declaration->vhdl != nullptr
                && declaration->vhdl->scope.valid()
            ? declaration->vhdl->scope
            : semantic::ScopeId { };
    }

    // The model type a name of an analyzed unit denotes as a type mark, as
    // analysis stored it (gate BD2 K3, 12.3): the type of the type or
    // subtype declaration it selects; empty for a STANDARD row (16.3: no
    // model type) and for a name that denotes no type (an object prefix of
    // an attribute, a function). No value when the name is not analyzed or
    // selects a generic type (its actual is the binding frames'): the caller
    // then reads the spelling, the half K3 deletes.
    std::optional<std::optional<semantic::TypeId>> stored_mark_type(
        const semantic::vhdl::Name& name, const semantic::ScopeId use_scope) const
    {
        using Form = semantic::vhdl::DeclarationForm;
        if (!name.analyzed || !use_scope.valid()) {
            return std::nullopt;
        }
        if (!name.selected) {
            return std::optional<semantic::TypeId> { };
        }
        const auto declaration = specialization_.find_declaration(*name.selected);
        if (!declaration || declaration->vhdl == nullptr
            || declaration->vhdl->form == Form::generic_type) {
            return std::nullopt;
        }
        // An alias of a type (6.6.3) declares its type; an alias of an
        // object does not.
        if (declaration->vhdl->form != Form::type
            && declaration->vhdl->form != Form::subtype
            && !(declaration->vhdl->form == Form::alias
                && declaration->vhdl->declared_type)) {
            return std::optional<semantic::TypeId> { };
        }
        const auto stored = semantic::CompiledDesignResolver { specialization_ }
                                .stored_vhdl_type_identity(name, use_scope);
        if (!stored) {
            return std::nullopt;
        }
        return std::optional<std::optional<semantic::TypeId>> {
            std::in_place, stored->type };
    }

    // The scope a type mark is judged in: the unit that wrote it (a formal
    // of a callee read while validating a call is the callee's, 12.3).
    semantic::ScopeId mark_scope() const
    {
        return mark_scope_.value_or(specialization_.scope());
    }

    std::optional<semantic::TypeId> subtype_type(
        const SubtypeIndication& subtype) const
    {
        // A type mark that is a type-yielding attribute name keeps its
        // prefix as the written mark (IEEE 1076-2019 16.2.2, 16.2.3): it
        // denotes the attribute's subtype, not the prefix's type.
        if (subtype.predefined_attribute) {
            using Attribute = semantic::vhdl::PredefinedAttribute;
            const auto attribute = *subtype.predefined_attribute;
            if (attribute == Attribute::index) {
                // T'INDEX(N): an index subtype of array T, which is
                // discrete (5.3.2.1) and has no array, access or file
                // model type.
                return std::nullopt;
            }
            if (attribute == Attribute::element
                || attribute == Attribute::designated_subtype) {
                auto prefix = subtype;
                prefix.predefined_attribute.reset();
                prefix.predefined_attribute_dimension.reset();
                const auto* definition
                    = root_type_definition(subtype_type(prefix));
                if (definition == nullptr) {
                    return std::nullopt;
                }
                // A'ELEMENT: the element subtype of array A (5.3.2.1);
                // T'DESIGNATED_SUBTYPE: the designated subtype of access
                // or file type T (5.4.1, 5.5.1).
                const auto& part = attribute == Attribute::element
                    ? definition->element_subtype
                    : definition->designated_subtype;
                return part ? subtype_type(*part) : std::nullopt;
            }
        }
        if (subtype.type_mark.target.valid()) {
            return subtype.type_mark.target;
        }
        // A STD.REFLECTION type mark (2019 16.12) denotes a served type,
        // which no declaration declares: its stored result is the served
        // member, never a declared type.
        if (subtype.written_type_mark
            && served_type_mark(*subtype.written_type_mark)) {
            return std::nullopt;
        }
        // A mark of an analyzed unit carries what name analysis resolved
        // (gate BD D3): a STANDARD mark (16.3) denotes no stored type.
        if (subtype.written_type_mark && mark_scope().valid()) {
            if (const auto stored = semantic::CompiledDesignResolver {
                    specialization_ }.stored_vhdl_type_identity(
                    *subtype.written_type_mark, mark_scope())) {
                if (stored->type) {
                    return stored->type;
                }
                // Any other stored result is a STANDARD row (scalar,
                // builtin, or an enumeration such as FILE_OPEN_STATE /
                // FILE_ORIGIN_KIND, 16.3): no declared type.
                return std::nullopt;
            } else if (subtype.written_type_mark->analyzed) {
                // Name analysis found no type, STANDARD or declared, for
                // the mark (12.3).
                return std::nullopt;
            }
        }
        // The compiler-provided type the resolution pass stamped on the
        // indication (12.3, 16.3).
        if (mark_scope().valid()
            && (subtype.provided_type != semantic::CompiledVhdlProvidedType::none
                || subtype.builtin_type
                    != semantic::vhdl::BuiltinTypeIdentity::none)) {
            return std::nullopt;
        }
        // A mark that denotes a type the compiler provides, where the unit
        // sees it, is that type: a source type of the same simple name that
        // is not visible there is another type (IEEE 1076-2019 12.3, 13.2,
        // 16.3, 16.7).
        // A declaration identity (a compiler-built mark naming its
        // declaration by position) denotes that declaration, never a
        // compiler-provided type.
        if (!semantic::parse_vhdl_declaration_identity(
                subtype.type_mark.spelling)
            && compiler_provided_mark(subtype.type_mark.spelling,
                subtype.written_type_mark ? &*subtype.written_type_mark : nullptr)) {
            return std::nullopt;
        }
        // A mark with nothing stored denotes no type here: it is never
        // looked up by its spelling (gate BD2 K3).
        return std::nullopt;
    }

    // Whether a type mark without a target denotes, at the unit's scope, a
    // compiler-provided STD.STANDARD or IEEE.STD_LOGIC_1164 type by the
    // resolver's identity.
    bool compiler_provided_mark(const std::string_view spelling,
        const semantic::vhdl::Name* written = nullptr) const
    {
        const auto scope = mark_scope();
        if (spelling.empty() || !scope.valid()) {
            return false;
        }
        const semantic::CompiledDesignResolver resolver { specialization_ };
        if (written != nullptr) {
            semantic::note_vhdl_unstored_name(
                "Validator::compiler_provided_mark", *written, scope);
        } else {
            semantic::note_vhdl_unstored_reference(
                "Validator::compiler_provided_mark", spelling, scope);
        }
        // Gate BD2 K3: no mark is looked up by its spelling.
        return false;
    }

    // The subtype of record element `element` of an object of subtype
    // `owner`, refined by the element constraints that `owner` and the
    // named subtypes it denotes impose (IEEE 1076-2008 5.3.3.1).
    // The position of the element of `record` an element-name choice of a
    // record aggregate names (9.3.3.2): the element whose identifier has the
    // choice's lexical identity as written (15.4.3), as typing selects it;
    // `spelling` for a choice without a node.
    std::optional<std::uint32_t> choice_element(const TypeDefinition& record,
        const semantic::vhdl::Expression* choice, const std::string_view spelling) const
    {
        if (choice != nullptr && choice->referenced_name) {
            const auto& name = *choice->referenced_name;
            return record_elements_.position(record, support::vhdl_symbol(
                name.spelling.empty() ? std::string_view { choice->text }
                                      : std::string_view { name.spelling }));
        }
        if (choice != nullptr && !choice->text.empty()) {
            return record_elements_.position(record, support::vhdl_symbol(choice->text));
        }
        return spelling.empty() ? std::nullopt
                                : record_elements_.position(record, support::vhdl_symbol(spelling));
    }

    SubtypeIndication record_member_subtype(
        const SubtypeIndication& owner,
        const semantic::vhdl::RecordElement& element) const
    {
        return constrained_element(owner,
            semantic::vhdl::record_element_identifier(element), element.subtype);
    }

    // The element subtype `element` of `owner` at `step` ("" for an array
    // element), refined by the element constraints of `owner` and of the
    // named subtypes it denotes.
    SubtypeIndication constrained_element(
        const SubtypeIndication& owner,
        const std::string_view step,
        const SubtypeIndication& element) const
    {
        auto collected = owner;
        auto target = owner.type_mark.target;
        std::unordered_set<std::uint32_t> visited;
        while (target.valid() && visited.insert(target.value()).second) {
            const auto* definition = type_definition(target);
            if (definition == nullptr
                || (definition->form != TypeForm::subtype
                    && definition->form != TypeForm::alias)) {
                break;
            }
            collected.element_constraints.insert(
                collected.element_constraints.begin(),
                definition->base.element_constraints.begin(),
                definition->base.element_constraints.end());
            target = definition->base.type_mark.target;
        }
        return specialized_subtype(semantic::vhdl::constrained_element_subtype(
            collected, step, element));
    }

    const SubtypeIndication& specialized_subtype(const SubtypeIndication& subtype) const
    {
        return specialized_subtype(subtype, specialization_.scope());
    }

    // A subtype written in a nested region (a block's `p'subtype`) names
    // that region's declarations (IEEE 1076-2008 12.1).
    // The specialization is fixed for this validator, so each subtype and
    // scope resolves once.
    // (By reference: a validated package asked for the same subtypes
    // ~10^5 times and copied each one in and out, deep dive F4/E. An entry
    // stays where it is: the buckets are deques.)
    const SubtypeIndication& specialized_subtype(const SubtypeIndication& subtype,
        const semantic::ScopeId scope) const
    {
        const auto use_scope = scope.valid() ? scope : specialization_.scope();
        // (The whole indication's hash: instances' constraints differ in
        // their expressions, so a mark's hash alone made long buckets.)
        auto hash = semantic::vhdl::subtype_indication_hash(subtype);
        hash ^= std::size_t { use_scope.value() } + 0x9e3779b97f4a7c15ULL
            + (hash << 6U) + (hash >> 2U);
        auto& bucket = specialized_subtypes_[hash];
        for (const auto& entry : bucket) {
            if (entry.scope == use_scope && entry.subtype == subtype) {
                return entry.result;
            }
        }
        auto result = semantic::CompiledDesignResolver { specialization_ }
                          .effective_vhdl_subtype(subtype, use_scope)
                          .value_or(subtype);
        bucket.push_back({ subtype, use_scope, std::move(result) });
        return bucket.back().result;
    }

    // Whether `candidate` is a callable declaration whose return identifier
    // or formal list holds `id`. BD2 E1 R1: reached through the child's owner
    // and the callable of the child's own scope, never a table walk.
    // Positions in the design's VHDL HIR of the items of the validated
    // entity and architecture, in HIR order; every position when the lookup
    // indexes are stale. Loops over them still check selected_scope.
    struct SelectedItems {
        std::vector<std::uint32_t> declarations;
        std::vector<std::uint32_t> types;
        std::vector<std::uint32_t> expressions;
        std::vector<std::uint32_t> statements;
        std::vector<std::uint32_t> processes;
        std::vector<std::uint32_t> instances;
    };

    [[nodiscard]] const SelectedItems& selected_items() const
    {
        if (selected_items_) {
            return *selected_items_;
        }
        const auto& design = specialization_.design();
        const auto* entity = design.vhdl_unit_items(entity_.id);
        const auto* architecture = design.vhdl_unit_items(architecture_.id);
        auto& items = selected_items_.emplace();
        const auto select = [&](std::vector<std::uint32_t> SelectedItems::*
                                    result,
                                const std::vector<std::uint32_t>
                                    semantic::CompiledVhdlUnitItems::*member) {
            auto& positions = items.*result;
            if (entity_.id == architecture_.id) {
                positions = entity->*member;
            } else {
                std::ranges::merge(entity->*member, architecture->*member,
                    std::back_inserter(positions));
            }
        };
        using Items = semantic::CompiledVhdlUnitItems;
        select(&SelectedItems::declarations, &Items::declarations);
        select(&SelectedItems::types, &Items::types);
        select(&SelectedItems::expressions, &Items::expressions);
        select(&SelectedItems::statements, &Items::statements);
        select(&SelectedItems::processes, &Items::processes);
        select(&SelectedItems::instances, &Items::instances);
        if (copies_) {
            // run_package_copies: only the items of the copy regions.
            const auto& hir = design.vhdl_hir;
            const auto keep = [&](std::vector<std::uint32_t>& positions,
                                  const auto& collection, const auto scope_of) {
                std::erase_if(positions, [&](const std::uint32_t position) {
                    return !selected_scope(scope_of(collection[position]));
                });
            };
            const auto scope = [](const auto& item) { return item.scope; };
            keep(items.declarations, hir.declarations(), scope);
            keep(items.expressions, hir.expressions(), scope);
            keep(items.statements, hir.statements(), scope);
            keep(items.processes, hir.processes(), scope);
            keep(items.instances, hir.instances(), scope);
            keep(items.types, hir.types(), [&](const TypeDefinition& type) {
                return type_declaration_scope(type);
            });
        }
        return items;
    }

    // The items of `collection` at `positions`.
    template <typename Item>
    [[nodiscard]] static auto selected(const std::vector<Item>& collection,
        const std::vector<std::uint32_t>& positions)
    {
        return positions
            | std::views::transform(
                [&collection](const std::uint32_t position) -> const Item& {
                    return collection[position];
                });
    }
    [[nodiscard]] auto unit_declarations() const
    {
        return selected(specialization_.design().vhdl_hir.declarations(),
            selected_items().declarations);
    }
    [[nodiscard]] auto unit_types() const
    {
        return selected(specialization_.design().vhdl_hir.types(),
            selected_items().types);
    }
    [[nodiscard]] auto unit_expressions() const
    {
        return selected(specialization_.design().vhdl_hir.expressions(),
            selected_items().expressions);
    }
    [[nodiscard]] auto unit_statements() const
    {
        return selected(specialization_.design().vhdl_hir.statements(),
            selected_items().statements);
    }
private:
    [[nodiscard]] auto unit_processes() const
    {
        return selected(specialization_.design().vhdl_hir.processes(),
            selected_items().processes);
    }
    [[nodiscard]] auto unit_instances() const
    {
        return selected(specialization_.design().vhdl_hir.instances(),
            selected_items().instances);
    }

    // BD2 E1 R1b: the positions (HIR order) of the design's VHDL units whose
    // name equals `name` ignoring ASCII case, from the hub index: a superset
    // of every VHDL name rule; a caller applies the exact rule (library,
    // extended identifiers) itself.
    [[nodiscard]] std::span<const std::uint32_t> units_named(
        const std::string_view name) const
    {
        return specialization_.design().vhdl_units_named_ignoring_case(name);
    }
    [[nodiscard]] const semantic::vhdl::Unit& unit_at(
        const std::uint32_t position) const
    {
        return specialization_.design().vhdl_hir.units()[position];
    }

    bool callable_lists(const std::optional<semantic::DeclarationId> candidate,
        const semantic::DeclarationId id, const bool return_identifier) const
    {
        if (!candidate) {
            return false;
        }
        const auto declaration = specialization_.find_declaration(*candidate);
        if (!declaration || declaration->vhdl == nullptr
            || !declaration->vhdl->callable) {
            return false;
        }
        const auto& callable = *declaration->vhdl->callable;
        return return_identifier
            ? callable.return_identifier && *callable.return_identifier == id
            : std::ranges::find(callable.formals, id) != callable.formals.end();
    }

    bool callable_lists_child(
        const semantic::DeclarationId id, const bool return_identifier) const
    {
        const auto& design = specialization_.design();
        if (callable_lists(design.declaration_owner(id), id, return_identifier)) {
            return true;
        }
        const auto child = specialization_.find_declaration(id);
        return child && child->vhdl != nullptr && child->vhdl->scope.valid()
            && callable_lists(design.callable_of_scope(child->vhdl->scope), id,
                return_identifier);
    }

    bool contextual_result_declaration(
        const semantic::DeclarationId id) const
    {
        return callable_lists_child(id, true);
    }

    bool subprogram_formal(const semantic::DeclarationId id) const
    {
        return callable_lists_child(id, false);
    }

    bool contextual_result_prefix(
        const semantic::ExpressionId prefix_id,
        const SubtypeIndication& subtype) const
    {
        const auto prefix = specialization_.find_expression(prefix_id);
        if (prefix && prefix->vhdl != nullptr
            && prefix->vhdl->referenced_name
            && prefix->vhdl->referenced_name->selected
            && contextual_result_declaration(
                *prefix->vhdl->referenced_name->selected)) {
            return true;
        }
        // An element of a record result object (`result.f'range`, a
        // dotted name or a member selection) takes its bounds from the
        // call's context too (IEEE 1076-2019 4.2.1).
        const auto result_object = [&](const auto& candidate) {
            if (!candidate || candidate->vhdl == nullptr) {
                return false;
            }
            std::optional<semantic::DeclarationId> selected;
            if (candidate->vhdl->referenced_name
                && candidate->vhdl->referenced_name->selected) {
                selected = candidate->vhdl->referenced_name->selected;
            } else if (const auto dot = candidate->vhdl->text.find('.');
                dot != std::string::npos) {
                // A dotted name's root object (`result` of `result.f`).
                semantic::vhdl::Name root;
                root.spelling = candidate->vhdl->text.substr(0U, dot);
                root.canonical = root.spelling;
                semantic::note_vhdl_unstored_reference(
                    "Validator::dotted_root_object", root.spelling,
                    candidate->vhdl->scope);
                std::ranges::transform(root.canonical,
                    root.canonical.begin(), [](const unsigned char c) {
                        return static_cast<char>(std::tolower(c));
                    });
                selected = semantic::CompiledDesignResolver { specialization_ }
                               .resolve_vhdl(root, candidate->vhdl->scope)
                               .unique();
            }
            if (!selected) {
                return false;
            }
            const auto object = specialization_.find_declaration(*selected);
            if (!object || object->vhdl == nullptr || !object->vhdl->subtype) {
                return false;
            }
            const auto type = subtype_type(
                specialized_subtype(*object->vhdl->subtype));
            const auto* definition = type ? type_definition(*type) : nullptr;
            return definition != nullptr
                && contextual_result_declaration(definition->declaration);
        };
        auto root = prefix;
        while (root && root->vhdl != nullptr) {
            if (root->vhdl->kind == semantic::vhdl::ExpressionKind::name
                && root->vhdl->text.find('.') != std::string::npos) {
                return result_object(root);
            }
            if (root->vhdl->kind != semantic::vhdl::ExpressionKind::call
                || root->vhdl->marker != support::ExpressionMarker::vhdl_member
                || root->vhdl->operands.empty()) {
                break;
            }
            root = specialization_.find_expression(
                root->vhdl->operands.front());
            if (result_object(root)) {
                return true;
            }
        }
        // A direct call returning an unconstrained array is only a candidate
        // for contextual range deferral here. The lowerer must still prove
        // the call's concrete result shape before emitting the attribute,
        // or read it from the result at run time. An operator a user
        // function overloads (`"+"(a, b)`) is such a call too.
        // The called function is the one typing chose (12.5;
        // Expression::resolved_declaration), also for an overloaded name.
        const auto called = [&]() -> std::optional<semantic::DeclarationId> {
            if (!prefix || prefix->vhdl == nullptr
                || (prefix->vhdl->kind != semantic::vhdl::ExpressionKind::call
                    && prefix->vhdl->kind != semantic::vhdl::ExpressionKind::unary
                    && prefix->vhdl->kind != semantic::vhdl::ExpressionKind::binary)) {
                return std::nullopt;
            }
            if (prefix->vhdl->resolved_declaration) {
                return prefix->vhdl->resolved_declaration;
            }
            return prefix->vhdl->referenced_name
                ? operator_name_of(*prefix->vhdl, *prefix->vhdl->referenced_name).selected
                : std::nullopt;
        }();
        if (called) {
            const auto function = specialization_.find_declaration(*called);
            if (function && function->vhdl != nullptr
                && function->vhdl->form
                    == semantic::vhdl::DeclarationForm::function
                && function->vhdl->callable
                && function->vhdl->callable->return_type) {
                const auto& return_subtype = specialized_subtype(
                    *function->vhdl->callable->return_type);
                const auto& actual_subtype = specialized_subtype(subtype);
                const auto return_type = subtype_type(return_subtype);
                const auto actual_type = subtype_type(actual_subtype);
                const auto return_root = return_type
                    ? array_root(*return_type) : std::nullopt;
                const auto actual_root = actual_type
                    ? array_root(*actual_type) : std::nullopt;
                bool same_root = return_root && actual_root
                    && same_type_root(*return_root, *actual_root);
                if (!return_root || !actual_root) {
                    // Targetless predefined vectors (BIT_VECTOR, STRING)
                    // have no TypeId; compare their predefined identity.
                    const auto return_identity = predefined_array_identity(
                        return_subtype, function->vhdl->scope);
                    const auto actual_identity = predefined_array_identity(
                        actual_subtype, prefix->vhdl->scope);
                    same_root = return_identity && actual_identity
                        && *return_identity == *actual_identity;
                }
                if (same_root) {
                    const auto return_profile = profile(return_subtype);
                    const auto actual_profile = profile(actual_subtype);
                    const auto is_unconstrained_rank_one_array
                        = [](const TypeProfile& candidate) {
                              return candidate.kind == ProfileKind::array
                                  && candidate.dimensions.size() == 1U
                                  && !candidate.dimensions.front().constrained;
                          };
                    if (is_unconstrained_rank_one_array(return_profile)
                        && is_unconstrained_rank_one_array(actual_profile)) {
                        return true;
                    }
                }
            }
        }
        const auto type = subtype_type(specialized_subtype(subtype));
        const auto* definition = type ? type_definition(*type) : nullptr;
        return definition != nullptr
            && contextual_result_declaration(definition->declaration);
    }

    // The integral value of an expression for a compile-time rule. In
    // analysis mode only a locally static expression has one (9.4.2): a
    // generic constant is globally static only (9.4.3), whatever its
    // default.
    std::optional<std::int64_t> evaluate_integral(
        const semantic::ExpressionId id) const
    {
        if (analysis_ && !locally_static(id)) {
            return std::nullopt;
        }
        return specialization_.evaluate_integral_expression(id);
    }

    std::optional<std::int64_t> static_integer(
        const semantic::ExpressionId id,
        std::unordered_set<std::uint32_t>& active) const
    {
        // The outermost call decides whether the value is known at analysis;
        // the recursion below then folds parts of a locally static value.
        if (analysis_ && active.empty() && !locally_static(id)) {
            return std::nullopt;
        }
        if (const auto folded
            = specialization_.evaluate_integral_expression(id)) {
            return folded;
        }
        if (!active.insert(id.value()).second) {
            return std::nullopt;
        }
        const auto guard = [&] {
            active.erase(id.value());
        };
        const auto expression = specialization_.find_expression(id);
        if (!expression || expression->vhdl == nullptr) {
            guard();
            return std::nullopt;
        }
        const auto& value = *expression->vhdl;
        if (value.kind == semantic::vhdl::ExpressionKind::name) {
            const semantic::CompiledDeclarationPredicate constant
                = [](const semantic::CompiledDeclarationView& candidate) {
                      if (candidate.vhdl == nullptr) {
                          return false;
                      }
                      using Form = semantic::vhdl::DeclarationForm;
                      return candidate.vhdl->form
                              == Form::generic_constant
                          || candidate.vhdl->form == Form::constant
                          || candidate.vhdl->form
                              == Form::enumeration_literal;
                  };
            const semantic::CompiledDesignResolver resolver {
                specialization_ };
            // The constant analysis stored on the name (gate BD2 K3; a
            // member of a package instance is its 4.9 copy).
            const auto declaration = resolver
                                         .resolve_expression_name(
                                             id, constant, false)
                                         .unique();
            const auto record = declaration
                ? specialization_.find_declaration(*declaration)
                : std::nullopt;
            if (record && record->vhdl != nullptr
                && record->vhdl->initializer) {
                const auto result = static_integer(
                    *record->vhdl->initializer, active);
                guard();
                return result;
            }
        }
        if (value.kind == semantic::vhdl::ExpressionKind::integer_literal) {
            std::string spelling;
            spelling.reserve(value.text.size());
            std::ranges::copy_if(value.text,
                std::back_inserter(spelling),
                [](const char character) { return character != '_'; });
            std::int64_t result { };
            const auto parsed = std::from_chars(
                spelling.data(), spelling.data() + spelling.size(), result);
            guard();
            return parsed.ec == std::errc { }
                    && parsed.ptr == spelling.data() + spelling.size()
                ? std::optional { result }
                : std::nullopt;
        }
        // An operator folds as the predefined operation typing chose for it
        // (12.5; vhdl::applied_operator, gate BD2 E7): an explicitly
        // declared "+" or "-" (a user function, which may be impure) and a
        // node typing left undecided are not folded.
        const auto applied = semantic::vhdl::applied_operator(value);
        const auto predefined = [&](const semantic::vhdl::PredefinedOperation operation) {
            return applied.application == semantic::vhdl::OperatorApplication::predefined
                && applied.operation == operation;
        };
        using Operation = semantic::vhdl::PredefinedOperation;
        if (value.kind == semantic::vhdl::ExpressionKind::unary
            && value.operands.size() == 1U) {
            if (!predefined(Operation::negation) && !predefined(Operation::identity)) {
                guard();
                return std::nullopt;
            }
            const auto operand = static_integer(value.operands.front(), active);
            guard();
            if (!operand || (predefined(Operation::negation)
                    && *operand == std::numeric_limits<std::int64_t>::min())) {
                return std::nullopt;
            }
            return predefined(Operation::negation) ? -*operand : *operand;
        }
        if (value.kind == semantic::vhdl::ExpressionKind::binary
            && value.operands.size() == 2U
            && (predefined(Operation::add) || predefined(Operation::subtract))) {
            const auto left = static_integer(value.operands[0], active);
            const auto right = static_integer(value.operands[1], active);
            guard();
            if (!left || !right) {
                return std::nullopt;
            }
            if (predefined(Operation::add)) {
                if ((*right > 0
                        && *left > std::numeric_limits<std::int64_t>::max()
                                - *right)
                    || (*right < 0
                        && *left < std::numeric_limits<std::int64_t>::min()
                                - *right)) {
                    return std::nullopt;
                }
                return *left + *right;
            }
            if ((*right < 0
                    && *left > std::numeric_limits<std::int64_t>::max()
                            + *right)
                || (*right > 0
                    && *left < std::numeric_limits<std::int64_t>::min()
                            + *right)) {
                return std::nullopt;
            }
            return *left - *right;
        }
        const auto attribute = value.kind
                == semantic::vhdl::ExpressionKind::call
            && !value.operands.empty()
            && (semantic::vhdl::is_scalar_bound_attribute(value.text)
                || value.text == "'length"
                || value.text == "'ascending");
        if (!attribute) {
            guard();
            return std::nullopt;
        }
        auto prefix = expression_subtype(value.operands.front());
        if (!prefix) {
            const auto prefix_expression = specialization_.find_expression(
                value.operands.front());
            std::optional<semantic::TypeId> type;
            if (prefix_expression
                && prefix_expression->vhdl != nullptr) {
                const semantic::CompiledDeclarationPredicate type_declaration
                    = semantic::declares_vhdl_type;
                const semantic::CompiledDesignResolver resolver {
                    specialization_
                };
                const auto declaration
                    = resolver.resolve_expression_name(
                                  value.operands.front(),
                                  type_declaration, true)
                          .unique();
                const auto view = declaration
                    ? specialization_.find_declaration(*declaration)
                    : std::nullopt;
                type = view && view->vhdl != nullptr
                        && view->vhdl->declared_type
                    ? view->vhdl->declared_type
                    : std::nullopt;
            }
            const auto* definition = type ? type_definition(*type) : nullptr;
            if (definition != nullptr) {
                prefix = definition->base;
                prefix->type_mark.target = definition->id;
            }
        }
        if (!prefix) {
            guard();
            return std::nullopt;
        }
        const auto prefix_profile = profile(*prefix);
        std::int64_t dimension { 1 };
        if (value.operands.size() == 2U) {
            const auto selected = static_integer(value.operands[1], active);
            if (!selected) {
                guard();
                return std::nullopt;
            }
            dimension = *selected;
        }
        if (prefix_profile.kind != ProfileKind::array || dimension <= 0
            || static_cast<std::uint64_t>(dimension)
                > prefix_profile.dimensions.size()) {
            guard();
            return std::nullopt;
        }
        const auto& range = prefix_profile.dimensions[
            static_cast<std::size_t>(dimension - 1)];
        const auto prefix_expression = specialization_.find_expression(
            value.operands.front());
        const bool prefix_is_object
            = prefix_expression && prefix_expression->vhdl != nullptr
            && name_object_subtype(*prefix_expression->vhdl).has_value();
        if (prefix_is_object && !range.constrained) {
            guard();
            return std::nullopt;
        }
        guard();
        if (value.text == "'left") {
            if (range.left) {
                return range.left;
            }
            if (range.constrained && !range.bounds_known) {
                return std::nullopt;
            }
            if (!range.minimum || !range.maximum) {
                return std::nullopt;
            }
            if (!range.direction_known) {
                return std::nullopt;
            }
            return range.descending ? range.maximum : range.minimum;
        }
        if (value.text == "'right") {
            if (range.right) {
                return range.right;
            }
            if (range.constrained && !range.bounds_known) {
                return std::nullopt;
            }
            if (!range.minimum || !range.maximum) {
                return std::nullopt;
            }
            if (!range.direction_known) {
                return std::nullopt;
            }
            return range.descending ? range.minimum : range.maximum;
        }
        if (value.text == "'low") {
            if (range.constrained && !range.bounds_known) {
                return std::nullopt;
            }
            return range.minimum;
        }
        if (value.text == "'high") {
            if (range.constrained && !range.bounds_known) {
                return std::nullopt;
            }
            return range.maximum;
        }
        if (value.text == "'ascending") {
            if (!range.direction_known) {
                return std::nullopt;
            }
            return range.descending ? 0 : 1;
        }
        if (range.null_known && range.null) {
            return 0;
        }
        if (range.bounds_known && range.left && range.right
            && !range.null_known && *range.left != *range.right) {
            return std::nullopt;
        }
        if (range.left && range.right && *range.left == *range.right) {
            return 1;
        }
        if (range.constrained && !range.null_known) {
            return std::nullopt;
        }
        if (!range.minimum || !range.maximum) {
            return std::nullopt;
        }
        const auto distance = static_cast<std::uint64_t>(*range.maximum)
            - static_cast<std::uint64_t>(*range.minimum);
        return distance < static_cast<std::uint64_t>(
                              std::numeric_limits<std::int64_t>::max())
            ? std::optional { static_cast<std::int64_t>(distance + 1U) }
            : std::nullopt;
    }

    std::optional<std::int64_t> bound(
        const std::optional<std::int64_t> value,
        const std::optional<semantic::ExpressionId> expression) const
    {
        // In analysis mode a written bound is decided from its expression:
        // the specialization folds bounds with generic defaults when it has
        // no actuals, and a generic is not locally static (9.4.2, 9.4.3).
        if ((value && !(analysis_ && expression)) || !expression) {
            return value;
        }
        std::unordered_set<std::uint32_t> active;
        return static_integer(*expression, active);
    }

    std::optional<std::int64_t> array_dimension_bound(
        const TypeDefinition& array,
        const std::size_t dimension_index,
        const std::optional<std::int64_t> value,
        const std::optional<semantic::ExpressionId> expression) const
    {
        if (!expression) {
            return value;
        }
        if (const auto index_subtype = array_dimension_index_subtype(
                array, dimension_index)) {
            if (subtype_operand_type(*index_subtype, 0U).kind
                == OperandClass::enumeration) {
                // A digit character can also parse as an integer, but an
                // enumerated index uses its declared literal ordinal.
                if (const auto ordinal = enumeration_index_value(
                        *index_subtype, *expression)) {
                    return ordinal;
                }
                const auto attribute = specialization_.find_expression(
                    *expression);
                if (attribute && attribute->vhdl != nullptr
                    && (semantic::vhdl::is_scalar_bound_attribute(
                        attribute->vhdl->text))
                    && attribute->vhdl->kind
                        == semantic::vhdl::ExpressionKind::call
                    && attribute->vhdl->operands.size() == 1U) {
                    const auto prefix = expression_subtype(
                        attribute->vhdl->operands.front());
                    const auto prefix_type = prefix
                        ? subtype_type(*prefix)
                        : std::nullopt;
                    const auto prefix_root = prefix_type
                        ? enumeration_root_type(*prefix_type)
                        : std::nullopt;
                    const auto index_type = subtype_type(*index_subtype);
                    const auto index_root = index_type
                        ? enumeration_root_type(*index_type)
                        : std::nullopt;
                    if (prefix_root && index_root
                        && same_type_root(*prefix_root, *index_root)
                        && locally_static(*expression)) {
                        return bound(std::nullopt, expression);
                    }
                }
                return std::nullopt;
            }
        }
        return bound(value, expression);
    }

    // An unconstrained index of the ascending range `minimum to maximum`.
    static ArrayDimensionProfile ascending_index_profile(
        const std::int64_t minimum, const std::int64_t maximum)
    {
        auto result = ArrayDimensionProfile { minimum, maximum, false, false };
        result.left = minimum;
        result.right = maximum;
        result.bounds_known = true;
        result.direction_known = true;
        result.null_known = true;
        return result;
    }

    // The index range of a compiler-provided index subtype (IEEE 1076-2019
    // 16.3), by its identity.
    static ArrayDimensionProfile index_profile(
        const semantic::CompiledVhdlProvidedType provided)
    {
        using Provided = semantic::CompiledVhdlProvidedType;
        constexpr auto maximum = std::numeric_limits<std::int64_t>::max();
        switch (provided) {
        case Provided::natural:
            return ascending_index_profile(0, maximum);
        case Provided::positive:
            return ascending_index_profile(1, maximum);
        case Provided::integer:
            return ascending_index_profile(
                std::numeric_limits<std::int64_t>::min(), maximum);
        case Provided::boolean:
        case Provided::bit:
            return ascending_index_profile(0, 1);
        case Provided::character:
            return ascending_index_profile(0, 255);
        default:
            break;
        }
        return { };
    }

    ArrayDimensionProfile index_profile(
        const semantic::vhdl::Name& index_subtype,
        const semantic::ScopeId scope) const
    {
        auto result = index_profile(index_subtype.selected
                ? semantic::CompiledVhdlProvidedType::none
                : provided_type(index_subtype, scope));
        const auto declaration = index_subtype.selected
            ? specialization_.find_declaration(*index_subtype.selected)
            : std::nullopt;
        if (!declaration || declaration->vhdl == nullptr
            || !declaration->vhdl->declared_type) {
            return result;
        }
        auto type_id = *declaration->vhdl->declared_type;
        std::unordered_set<std::uint32_t> visited;
        while (type_id.valid() && visited.insert(type_id.value()).second) {
            const auto* definition = type_definition(type_id);
            if (definition == nullptr) {
                break;
            }
            if (!definition->enumeration_literals.empty()) {
                const auto last
                    = definition->enumeration_literals.size() - 1U;
                if (last > static_cast<std::size_t>(
                        std::numeric_limits<std::int64_t>::max())) {
                    break;
                }
                return ascending_index_profile(
                    0, static_cast<std::int64_t>(last));
            }
            if (definition->scalar_range) {
                const auto& range = *definition->scalar_range;
                SubtypeIndication index_type;
                index_type.type_mark.target = type_id;
                index_type.type_mark.spelling = definition->name;
                const auto index_operand_type
                    = subtype_operand_type(index_type, 0U);
                const auto range_bound = [&](
                                             const std::optional<std::int64_t> value,
                                             const std::optional<semantic::ExpressionId> expression) {
                    if (index_operand_type.kind == OperandClass::enumeration
                        && expression) {
                        return enumeration_index_value(
                            index_type, *expression);
                    }
                    return bound(value, expression);
                };
                const auto left = range_bound(
                    range.left, range.left_expression);
                const auto right = range_bound(
                    range.right, range.right_expression);
                if (left && right) {
                    result.minimum = std::min(*left, *right);
                    result.maximum = std::max(*left, *right);
                }
                result.left = left;
                result.right = right;
                result.bounds_known = left && right;
                result.direction_known = !range.direction_from_bounds;
                result.descending = range.descending;
                if (!range.direction_from_bounds && left && right) {
                    result.null = range.null
                        || (range.descending
                            ? *left < *right
                            : *left > *right);
                    result.null_known = true;
                } else if (range.direction_from_bounds && left && right
                    && *left == *right) {
                    result.null = false;
                    result.null_known = true;
                } else {
                    result.null = false;
                    result.null_known = false;
                }
                return result;
            }
            if (definition->form != TypeForm::subtype
                && definition->form != TypeForm::alias) {
                break;
            }
            type_id = definition->base.type_mark.target;
        }
        return result;
    }

    std::optional<semantic::TypeId> enumeration_root_type(
        semantic::TypeId type) const
    {
        const auto* base
            = semantic::vhdl_base_type_definition(specialization_, type);
        return base != nullptr && base->form == TypeForm::enumeration
            ? std::optional { base->id }
            : std::nullopt;
    }

    std::optional<std::int64_t> enumeration_index_value(
        const SubtypeIndication& expected_subtype,
        const semantic::ExpressionId expression_id,
        const std::size_t depth = 0U) const
    {
        const auto expected_type = subtype_type(expected_subtype);
        const auto expected_root = expected_type
            ? enumeration_root_type(*expected_type)
            : std::nullopt;
        const auto* expected_definition = expected_root
            ? type_definition(*expected_root)
            : nullptr;
        const auto expression = specialization_.find_expression(
            expression_id);
        if (expected_root == std::nullopt
            || expected_definition == nullptr
            || expected_definition->form != TypeForm::enumeration
            || expression == std::nullopt
            || expression->vhdl == nullptr) {
            return std::nullopt;
        }

        const auto& value = *expression->vhdl;
        using Kind = semantic::vhdl::ExpressionKind;
        if (value.kind == Kind::call
            && value.marker == support::ExpressionMarker::vhdl_qualified
            && value.operands.size() == 1U) {
            const auto qualified_subtype = expression_subtype(expression_id);
            const auto qualified_type = qualified_subtype
                ? subtype_type(*qualified_subtype)
                : std::nullopt;
            const auto qualified_root = qualified_type
                ? enumeration_root_type(*qualified_type)
                : std::nullopt;
            if (!qualified_root || !same_type_root(*qualified_root, *expected_root)) {
                return std::nullopt;
            }
            if (!locally_static(expression_id)) {
                return std::nullopt;
            }
            return support::with_stack([&] { return enumeration_index_value(
                expected_subtype, value.operands.front(), depth + 1U); });
        }
        const auto direct_literal
            = value.kind == Kind::logic_literal
            || (value.kind == Kind::name
                && value.text.starts_with('\''));
        // The literal typing decided (12.5; anchored, rebound at link),
        // else the name's stored selection.
        const auto selected = value.resolved_declaration
            ? value.resolved_declaration
            : value.referenced_name ? value.referenced_name->selected
                                    : std::nullopt;
        // The endpoint attributes are the stored predefined attribute
        // (16.2); a node without one keeps its spelling.
        using Attribute = semantic::vhdl::PredefinedAttribute;
        const bool stored_attribute = value.predefined_attribute.has_value();
        const bool endpoint_attribute = stored_attribute
            ? (*value.predefined_attribute == Attribute::low
                  || *value.predefined_attribute == Attribute::high
                  || *value.predefined_attribute == Attribute::left
                  || *value.predefined_attribute == Attribute::right)
            : (value.text == "'low" || value.text == "'high"
                  || value.text == "'left" || value.text == "'right");
        if (value.kind == Kind::call && value.operands.size() == 1U
            && endpoint_attribute) {
            const auto prefix = specialization_.find_expression(
                value.operands.front());
            if (prefix && prefix->vhdl != nullptr
                && prefix->vhdl->kind == Kind::name) {
                const auto& prefix_name = prefix->vhdl->referenced_name;
                std::optional<semantic::TypeId> prefix_type;
                if (prefix_name && prefix_name->selected) {
                    const auto declaration = specialization_.find_declaration(
                        *prefix_name->selected);
                    if (declaration && declaration->vhdl != nullptr) {
                        using Form = semantic::vhdl::DeclarationForm;
                        const auto form = declaration->vhdl->form;
                        if (form == Form::type || form == Form::subtype
                            || form == Form::generic_type
                            || (form == Form::alias
                                && declaration->vhdl->declared_type)) {
                            prefix_type = declaration->vhdl->declared_type;
                        }
                    }
                } else if (prefix_name && prefix_name->analyzed) {
                    // Name analysis found no retained type declaration
                    // for the prefix (a STANDARD type or not a type).
                } else {
                    const auto spelling = prefix_name
                        ? (prefix_name->text())
                        : std::string_view { prefix->vhdl->text };
                    semantic::note_vhdl_unstored_reference(
                        "Validator::enumeration_endpoint_ordinal",
                        spelling, prefix->vhdl->scope);
                }
                if (prefix_type && *prefix_type == *expected_root
                    && !expected_definition->enumeration_literals.empty()) {
                    const bool low_endpoint = stored_attribute
                        ? (*value.predefined_attribute == Attribute::low
                            || *value.predefined_attribute == Attribute::left)
                        : (value.text == "'low" || value.text == "'left");
                    return low_endpoint
                        ? expected_definition->enumeration_literals.front().ordinal
                        : expected_definition->enumeration_literals.back().ordinal;
                }
            }
        }
        const auto expected_operand_type
            = subtype_operand_type(expected_subtype, 0U);

        if (value.kind == Kind::name && !direct_literal && !selected) {
            return std::nullopt;
        }
        if (selected) {
            const auto declaration = specialization_.find_declaration(
                *selected);
            if (!declaration || declaration->vhdl == nullptr) {
                return std::nullopt;
            }
            using Form = semantic::vhdl::DeclarationForm;
            if (declaration->vhdl->form == Form::enumeration_literal) {
                const auto literal = std::ranges::find(
                    expected_definition->enumeration_literals, *selected,
                    &semantic::vhdl::EnumerationLiteral::declaration);
                if (literal
                    == expected_definition->enumeration_literals.end()) {
                    return std::nullopt;
                }
            } else if (value.kind == Kind::name
                && (declaration->vhdl->form == Form::constant
                    || declaration->vhdl->form == Form::generic_constant)) {
                const auto actual_operand_type = operand_type(
                    expression_id);
                if (actual_operand_type.kind != OperandClass::enumeration
                    || expected_operand_type.kind
                        != OperandClass::enumeration
                    || actual_operand_type.root.empty()
                    || expected_operand_type.root.empty()
                    || actual_operand_type.root
                        != expected_operand_type.root) {
                    return std::nullopt;
                }
                if (!locally_static(expression_id)) {
                    return std::nullopt;
                }
                // Keep the selected enum identity through the initializer;
                // generic integral folding reads a literal such as '1' as 1.
                return declaration->vhdl->initializer
                    ? support::with_stack([&] { return enumeration_index_value(
                          expected_subtype,
                          *declaration->vhdl->initializer, depth + 1U); })
                    : std::nullopt;
            } else if (!direct_literal
                || declaration->vhdl->form
                    != Form::enumeration_literal) {
                return std::nullopt;
            }
        } else if (!direct_literal) {
            return std::nullopt;
        }

        return semantic::CompiledDesignResolver { specialization_ }
            .vhdl_enumeration_literal_ordinal(
                *expected_root, expression_id);
    }

    std::optional<SubtypeIndication> array_dimension_index_subtype(
        const TypeDefinition& array,
        const std::size_t dimension_index) const
    {
        if (array.form != TypeForm::array
            || dimension_index >= array.array_dimensions.size()) {
            return std::nullopt;
        }
        const auto& index_name
            = array.array_dimensions[dimension_index].index_subtype;
        std::optional<semantic::TypeId> type;
        if (index_name.selected) {
            const auto declaration = specialization_.find_declaration(
                *index_name.selected);
            if (!declaration || declaration->vhdl == nullptr
                || !declaration->vhdl->declared_type) {
                return std::nullopt;
            }
            using Form = semantic::vhdl::DeclarationForm;
            const auto form = declaration->vhdl->form;
            if (form != Form::type && form != Form::subtype
                && form != Form::generic_type) {
                return std::nullopt;
            }
            type = declaration->vhdl->declared_type;
        } else if (!index_name.spelling.empty()
            && !index_name.analyzed && !served_type_mark(index_name)) {
            const auto scope = type_declaration_scope(array);
            const auto spelling = index_name.text();
            semantic::note_vhdl_unstored_reference(
                "Validator::index_subtype_of", spelling, scope);
        }
        if (!type) {
            return std::nullopt;
        }
        SubtypeIndication result;
        result.type_mark.target = *type;
        result.type_mark.spelling = index_name.spelling;
        return result;
    }

    bool implicit_standard_character_index(
        const TypeDefinition& array,
        const std::size_t dimension_index) const
    {
        if (array.form != TypeForm::array
            || dimension_index >= array.array_dimensions.size()) {
            return false;
        }
        const auto& index_name
            = array.array_dimensions[dimension_index].index_subtype;
        if (index_name.selected || !index_name.overloads.empty()
            || !equal_ignoring_ascii_case(
                index_name.spelling, "character")
            || (!index_name.canonical.empty()
                && !equal_ignoring_ascii_case(
                    index_name.canonical, "character"))) {
            return false;
        }

        const auto scope = type_declaration_scope(array);
        const auto& scopes = specialization_.design().semantics.scopes();
        if (!scope.valid() || scope.value() >= scopes.size()
            || scopes[scope.value()].id != scope) {
            return false;
        }
        const semantic::CompiledDesignResolver resolver { specialization_ };
        if (index_name.analyzed) {
            // Visibility resolved the mark to exactly STD.STANDARD's
            // CHARACTER (12.3, 16.3), or to something else.
            return index_name.standard
                == support::StandardDeclaration::character;
        }
        semantic::note_vhdl_unstored_reference(
            "Validator::implicit_standard_character_index",
            index_name.spelling, scope);
        // Gate BD2 K3: an index name analysis did not resolve is never
        // looked up by its spelling.
        return false;
        const auto is_type_declaration = [](
            const semantic::CompiledDeclarationView& candidate) {
            if (candidate.vhdl == nullptr) {
                return false;
            }
            using Form = semantic::vhdl::DeclarationForm;
            const auto form = candidate.vhdl->form;
            return form == Form::type || form == Form::subtype
                || form == Form::generic_type;
        };
        const auto visible_type = resolver.resolve_vhdl(
            index_name, scope, is_type_declaration);
        if (visible_type.status
                != semantic::CompiledResolutionStatus::not_found
            || !visible_type.candidates.empty()) {
            return false;
        }
        const auto visible_name = resolver.resolve_vhdl(
            index_name, scope,
            [](const semantic::CompiledDeclarationView&) { return true; });
        return visible_name.status
                == semantic::CompiledResolutionStatus::not_found
            && visible_name.candidates.empty();
    }

    std::optional<unsigned char> targetless_untyped_character_literal(
        const semantic::ExpressionId expression_id) const
    {
        const auto expression = specialization_.find_expression(
            expression_id);
        if (!expression || expression->vhdl == nullptr) {
            return std::nullopt;
        }
        const auto& value = *expression->vhdl;
        using Kind = semantic::vhdl::ExpressionKind;
        const bool direct_character_literal
            = value.kind == Kind::logic_literal
            || (value.kind == Kind::name
                && value.text.size() == 3U
                && value.text.front() == '\''
                && value.text.back() == '\'');
        if (!direct_character_literal
            || value.text.size() != 3U
            || value.text.front() != '\''
            || value.text.back() != '\''
            || !value.nominal_type.empty()
            || (value.referenced_name
                && (value.referenced_name->selected
                    || !value.referenced_name->overloads.empty()))) {
            return std::nullopt;
        }
        return static_cast<unsigned char>(value.text[1]);
    }

    std::optional<std::int64_t> targetless_standard_character_index_literal(
        const TypeDefinition& array, const std::size_t dimension_index,
        const semantic::ExpressionId expression_id) const
    {
        if (!implicit_standard_character_index(
                array, dimension_index)) {
            return std::nullopt;
        }
        const auto character
            = targetless_untyped_character_literal(expression_id);
        return character
            ? std::optional { static_cast<std::int64_t>(*character) }
            : std::nullopt;
    }

    std::optional<std::int64_t> array_aggregate_index_value(
        const TypeDefinition* array,
        const std::size_t dimension_index,
        const semantic::ExpressionId expression) const
    {
        if (array == nullptr
            || dimension_index >= array->array_dimensions.size()) {
            return bound(std::nullopt, expression);
        }
        const auto index_subtype = array_dimension_index_subtype(
            *array, dimension_index);
        if (!index_subtype) {
            if (const auto ordinal
                = targetless_standard_character_index_literal(
                    *array, dimension_index, expression)) {
                return ordinal;
            }
            return bound(std::nullopt, expression);
        }
        const auto index_type = subtype_operand_type(*index_subtype, 0U);
        if (index_type.kind == OperandClass::enumeration) {
            return enumeration_index_value(*index_subtype, expression);
        }
        if (index_type.kind == OperandClass::integer) {
            const auto actual_type = operand_type(expression);
            if (actual_type.kind != OperandClass::unknown
                && (actual_type.kind != OperandClass::integer
                    || roots_conflict(index_type.root, actual_type.root))) {
                return std::nullopt;
            }
            return bound(std::nullopt, expression);
        }
        if (index_type.kind == OperandClass::unknown) {
            return bound(std::nullopt, expression);
        }
        return std::nullopt;
    }

    // The profile of a compiler-provided type (IEEE 1076-2019 16.3, 16.4,
    // 16.7, 16.8, G), by its identity.
    static TypeProfile builtin_profile(
        const semantic::CompiledVhdlProvidedType provided)
    {
        using Provided = semantic::CompiledVhdlProvidedType;
        switch (provided) {
        case Provided::integer:
            return { ProfileKind::integer, std::nullopt, std::nullopt,
                { }, false };
        case Provided::natural:
            return { ProfileKind::integer, 0,
                std::numeric_limits<std::int64_t>::max(), { }, false };
        case Provided::positive:
            return { ProfileKind::integer, 1,
                std::numeric_limits<std::int64_t>::max(), { }, false };
        case Provided::string:
            return { ProfileKind::string, std::nullopt, std::nullopt,
                { }, false };
        case Provided::bit_vector:
        case Provided::boolean_vector:
        case Provided::integer_vector:
        case Provided::real_vector:
        case Provided::time_vector:
        case Provided::std_logic_vector:
        case Provided::std_ulogic_vector:
        case Provided::numeric_std_unsigned:
        case Provided::numeric_std_signed:
        case Provided::numeric_bit_unsigned:
        case Provided::numeric_bit_signed:
        case Provided::std_logic_arith_unsigned:
        case Provided::std_logic_arith_signed:
        case Provided::sfixed:
        case Provided::ufixed:
        case Provided::ieee_float: {
            TypeProfile result { ProfileKind::array, std::nullopt,
                std::nullopt, { }, false };
            result.dimensions.push_back(index_profile(Provided::integer));
            return result;
        }
        case Provided::bit:
        case Provided::boolean:
        case Provided::character:
        case Provided::std_logic:
        case Provided::std_ulogic:
        case Provided::real:
        case Provided::time:
        case Provided::severity_level:
        case Provided::file_open_kind:
        case Provided::file_open_status:
        case Provided::range_direction:
            return { ProfileKind::scalar, std::nullopt, std::nullopt,
                { }, false };
        default:
            break;
        }
        return { };
    }

    // The type mark of `subtype` as a name to resolve at `scope`: the
    // written mark with what name analysis resolved (12.3, 12.4), else one
    // built from its spelling.
    semantic::vhdl::Name written_mark(const SubtypeIndication& subtype,
        const semantic::ScopeId scope, const std::string_view site) const
    {
        if (subtype.written_type_mark) {
            return *subtype.written_type_mark;
        }
        semantic::note_vhdl_unstored_reference(
            site, subtype.type_mark.spelling, scope);
        semantic::vhdl::Name reference;
        reference.spelling = subtype.type_mark.spelling;
        reference.canonical = reference.spelling;
        return reference;
    }

    // The compiler-provided type a type mark denotes where it is written,
    // from what name analysis stored on it in an analyzed unit (12.3, 12.4,
    // 16.3): a STANDARD type (Name::standard) or a retained declaration
    // (Name::selected, which is no compiler-provided type). A mark with
    // nothing stored takes the lookup by spelling.
    semantic::CompiledVhdlProvidedType provided_type(
        const semantic::vhdl::Name& mark, const semantic::ScopeId scope) const
    {
        if (!scope.valid()) {
            return semantic::CompiledVhdlProvidedType::none;
        }
        const semantic::CompiledDesignResolver resolver { specialization_ };
        if (mark.standard != support::StandardDeclaration::none) {
            return semantic::provided_type_of(mark.standard).value_or(
                semantic::CompiledVhdlProvidedType::none);
        }
        if (mark.selected || mark.analyzed) {
            // Analysis found a retained declaration, or nothing that is a
            // compiler-provided type, visible for the mark (12.3).
            return semantic::CompiledVhdlProvidedType::none;
        }
        // A subtype without a mark (a generic type's own subtype, 6.5.3)
        // names no provided type.
        if (mark.text().empty()) {
            return semantic::CompiledVhdlProvidedType::none;
        }
        semantic::note_vhdl_unstored_name("Validator::provided_type", mark, scope);
        return semantic::CompiledVhdlProvidedType::none;
    }

    // The same for a subtype indication: the provided type the resolution
    // pass stamped on it.
    semantic::CompiledVhdlProvidedType provided_type(
        const SubtypeIndication& subtype, const semantic::ScopeId scope) const
    {
        if (!scope.valid()) {
            return semantic::CompiledVhdlProvidedType::none;
        }
        const semantic::CompiledDesignResolver resolver { specialization_ };
        if (subtype.provided_type != semantic::CompiledVhdlProvidedType::none) {
            return subtype.provided_type;
        }
        if (subtype.written_type_mark) {
            return provided_type(*subtype.written_type_mark, scope);
        }
        // A subtype without a mark (a generic type's own subtype, 6.5.3)
        // names no provided type.
        if (subtype.type_mark.spelling.empty()) {
            return semantic::CompiledVhdlProvidedType::none;
        }
        semantic::note_vhdl_unstored_reference(
            "Validator::provided_type", subtype.type_mark.spelling, scope);
        return semantic::CompiledVhdlProvidedType::none;
    }

    // The same for a name expression (the prefix TIME of TIME'VALUE).
    semantic::CompiledVhdlProvidedType provided_type(
        const semantic::vhdl::Expression& expression) const
    {
        if (!expression.scope.valid()) {
            return semantic::CompiledVhdlProvidedType::none;
        }
        if (expression.denoted_provided_type) {
            return *expression.denoted_provided_type;
        }
        if (expression.referenced_name) {
            return provided_type(*expression.referenced_name, expression.scope);
        }
        // Analysis stores the provided type a type-denoting name
        // expression denotes (12.3, 12.4): a node without one denotes
        // no compiler-provided type.
        return semantic::CompiledVhdlProvidedType::none;
    }

    // A subtype indication for a type mark written at `scope` (a qualified
    // expression's or a nominal type's mark), with the type it denotes
    // there: a retained declaration, or the provided type it names.
    SubtypeIndication mark_subtype(
        const std::string_view mark, const semantic::ScopeId scope,
        const bool predefined = false,
        const semantic::vhdl::Name* written = nullptr,
        const bool generic_actual = false) const
    {
        SubtypeIndication subtype;
        subtype.type_mark.spelling = std::string { mark };
        subtype.type_mark.builtin_declaration = predefined;
        // A generic type's actual is bound by the binding frames (6.5.3): the
        // spelling path below reads them (BD2 V4), nothing is missing.
        if (!generic_actual) {
            if (written != nullptr) {
                semantic::note_vhdl_unstored_name(
                    "Validator::mark_subtype", *written, scope);
            } else {
                semantic::note_vhdl_unstored_reference(
                    "Validator::mark_subtype", mark, scope);
            }
        }
        if (written != nullptr) {
            // The provided type analysis stored for the written mark (a
            // STANDARD row, 16.3); a mark with nothing stored names none.
            subtype.provided_type = provided_type(*written, scope);
        }
        return subtype;
    }

    // The same for a mark name that carries what name
    // analysis resolved (12.3, 12.4, 16.3): the declaration it selects or
    // the STANDARD type it denotes; any other mark takes its spelling.
    SubtypeIndication mark_subtype(
        const semantic::vhdl::Name& mark, const std::string_view spelling,
        const semantic::ScopeId scope, const bool predefined = false) const
    {
        SubtypeIndication subtype;
        subtype.type_mark.spelling = std::string { spelling };
        subtype.type_mark.builtin_declaration = predefined;
        if (mark.selected) {
            const auto declaration
                = specialization_.find_declaration(*mark.selected);
            if (declaration && declaration->vhdl != nullptr
                && declaration->vhdl->declared_type
                && declaration->vhdl->form
                    != semantic::vhdl::DeclarationForm::generic_type) {
                subtype.type_mark.target = *declaration->vhdl->declared_type;
                subtype.written_type_mark = mark;
                return subtype;
            }
            // A subtype declaration naming no model type (the copy of a
            // formal generic type in a generic-mapped package, 4.9, 6.5.3)
            // denotes its own subtype indication: the actual's.
            if (declaration && declaration->vhdl != nullptr
                && declaration->vhdl->form == semantic::vhdl::DeclarationForm::subtype
                && !declaration->vhdl->declared_type && declaration->vhdl->subtype) {
                return *declaration->vhdl->subtype;
            }
        } else if (mark.standard != support::StandardDeclaration::none) {
            if (const auto provided = semantic::provided_type_of(mark.standard)) {
                subtype.provided_type = *provided;
            }
            // A STANDARD mark that is no provided type (NATURAL, ...)
            // denotes no retained type (16.3).
            subtype.written_type_mark = mark;
            return subtype;
        } else if (served_type_mark(mark)) {
            // A STD.REFLECTION type mark (2019 16.12): analysis stored the
            // served member it denotes, which has no declaration.
            subtype.written_type_mark = mark;
            return subtype;
        } else if (mark.analyzed && mark.overloads.empty()) {
            // Name analysis found no type visible for the mark (12.3).
            subtype.written_type_mark = mark;
            return subtype;
        }
        const auto selected = mark.selected
            ? specialization_.find_declaration(*mark.selected)
            : std::nullopt;
        const bool generic_actual = selected && selected->vhdl != nullptr
            && selected->vhdl->form == semantic::vhdl::DeclarationForm::generic_type;
        return mark_subtype(spelling, scope, predefined, &mark, generic_actual);
    }

    // The same for the nominal type of an expression of an analyzed unit
    // whose type compile-time typing stored (12.5): a predefined nominal
    // type that is a STD.STANDARD type (16.3) denotes that row, which is no
    // retained declaration.
    SubtypeIndication mark_subtype(const std::string_view spelling,
        const semantic::ScopeId scope, const bool predefined,
        const semantic::vhdl::TypeIdentity& stored,
        const support::StandardDeclaration resolved_standard
        = support::StandardDeclaration::none) const
    {
        // A literal of a STD.STANDARD physical type (`10 ns`) stores the
        // type's row as its resolved standard (5.2.4, 16.3).
        // A literal of a STANDARD physical type stores that type's row both
        // as its type and as its resolved standard: its subtype is the type.
        const auto row
            = stored.kind == semantic::vhdl::TypeIdentity::Kind::standard
            ? (predefined || resolved_standard == stored.standard
                      ? stored.standard
                      : support::StandardDeclaration::none)
            : resolved_standard;
        if (row != support::StandardDeclaration::none) {
            SubtypeIndication subtype;
            subtype.type_mark.spelling = std::string { spelling };
            subtype.type_mark.builtin_declaration = predefined;
            if (const auto provided = semantic::provided_type_of(row)) {
                subtype.provided_type = *provided;
            }
            semantic::vhdl::set_standard_mark(subtype, row);
            return subtype;
        }
        return mark_subtype(spelling, scope, predefined);
    }

    TypeProfile builtin_profile(
        const SubtypeIndication& subtype,
        const semantic::ScopeId scope) const
    {
        // The type the mark denotes where it is written (12.3, 12.4): a
        // retained declaration of a provided package, or one the compiler
        // provides without one. A same-named source type, or an ambiguous
        // name, is none of them.
        return builtin_profile(subtype.type_mark.target.valid()
                ? semantic::CompiledDesignResolver { specialization_ }
                      .vhdl_provided_type_of(subtype.type_mark.target)
                : provided_type(subtype, scope));
    }

    TypeProfile profile(const SubtypeIndication& original,
        const semantic::ScopeId use_scope = {}) const
    {
        std::unordered_set<std::uint32_t> visiting;
        return profile(original, visiting, use_scope);
    }

    TypeProfile profile(
        const SubtypeIndication& original,
        std::unordered_set<std::uint32_t>& visiting,
        const semantic::ScopeId use_scope = {}) const
    {
        const auto profile_scope = use_scope.valid()
            ? use_scope
            : specialization_.scope();
        const auto& subtype = specialized_subtype(original);
        auto result = builtin_profile(subtype, profile_scope);
        if (result.kind == ProfileKind::unknown) {
            result = builtin_profile(original, profile_scope);
        }
        auto id = subtype_type(subtype);
        if (!id) {
            id = subtype_type(original);
        }
        const auto* definition = id ? type_definition(*id) : nullptr;
        if (definition != nullptr
            && visiting.insert(definition->id.value()).second) {
            const auto definition_scope
                = type_declaration_scope(*definition);
            const auto nested_scope = definition_scope.valid()
                ? definition_scope
                : profile_scope;
            switch (definition->form) {
            case TypeForm::subtype:
            case TypeForm::alias:
                result = profile(definition->base, visiting, nested_scope);
                break;
            case TypeForm::enumeration:
                result.kind = ProfileKind::enumeration;
                if (definition->scalar_range) {
                    result.minimum = bound(
                        definition->scalar_range->left,
                        definition->scalar_range->left_expression);
                    result.maximum = bound(
                        definition->scalar_range->right,
                        definition->scalar_range->right_expression);
                } else if (!definition->enumeration_literals.empty()) {
                    result.minimum = 0;
                    result.maximum = static_cast<std::int64_t>(
                        definition->enumeration_literals.size() - 1U);
                }
                break;
            case TypeForm::array: {
                result.kind = ProfileKind::array;
                // The array part of a profile is a function of the
                // definition, the scope its bounds are read in and the
                // static mode: a nested array type (`array (TWO) of A8`)
                // is profiled once, not again for every indexed name that
                // selects through it.
                const ArrayProfileKey key {
                    definition->id.value(), nested_scope.value(), globally_,
                    mark_scope_ ? mark_scope_->value()
                                : std::numeric_limits<std::uint32_t>::max() };
                if (const auto found = array_profiles_.find(key);
                    found != array_profiles_.end()) {
                    result.dimensions = found->second.dimensions;
                    result.indefinite_element
                        = found->second.indefinite_element;
                    break;
                }
                result.dimensions.clear();
                for (std::size_t dimension_index { };
                    dimension_index < definition->array_dimensions.size();
                    ++dimension_index) {
                    const auto& dimension
                        = definition->array_dimensions[dimension_index];
                    auto converted = index_profile(
                        dimension.index_subtype, nested_scope);
                    converted.constrained = !dimension.unconstrained
                        || dimension.constraint.has_value();
                    if (dimension.constraint) {
                        const auto left = array_dimension_bound(
                            *definition, dimension_index,
                            dimension.constraint->left,
                            dimension.constraint->left_expression);
                        const auto right = array_dimension_bound(
                            *definition, dimension_index,
                            dimension.constraint->right,
                            dimension.constraint->right_expression);
                        if (left && right) {
                            converted.minimum = std::min(*left, *right);
                            converted.maximum = std::max(*left, *right);
                        }
                        converted.left = left;
                        converted.right = right;
                        converted.bounds_known = left && right;
                        converted.direction_known
                            = !dimension.constraint->direction_from_bounds;
                        converted.descending
                            = dimension.constraint->descending;
                        if (!dimension.constraint->direction_from_bounds
                            && left && right) {
                            converted.null = dimension.constraint->null
                                || (dimension.constraint->descending
                                    ? *left < *right
                                    : *left > *right);
                            converted.null_known = true;
                        } else if (
                            dimension.constraint->direction_from_bounds
                            && left && right && *left == *right) {
                            converted.null = false;
                            converted.null_known = true;
                        } else {
                            converted.null = false;
                            converted.null_known = false;
                        }
                    }
                    result.dimensions.push_back(converted);
                }
                if (definition->element_subtype) {
                    const auto element = profile(
                        *definition->element_subtype, nested_scope);
                    result.indefinite_element
                        = element.kind == ProfileKind::unknown
                        || element.kind == ProfileKind::integer
                        || element.kind == ProfileKind::string
                        || (element.kind == ProfileKind::array
                            && std::ranges::any_of(
                                element.dimensions,
                                [](const auto& dimension) {
                                    return !dimension.constrained;
                                }));
                } else {
                    result.indefinite_element = true;
                }
                array_profiles_.emplace(key,
                    ArrayProfile { result.dimensions,
                        result.indefinite_element });
                break;
            }
            case TypeForm::record:
                result.kind = ProfileKind::record;
                break;
            case TypeForm::access:
            case TypeForm::file:
            case TypeForm::protected_type:
            case TypeForm::protected_body:
            case TypeForm::physical:
            case TypeForm::scalar:
                result.kind = ProfileKind::scalar;
                break;
            case TypeForm::unresolved:
                result.kind = ProfileKind::unknown;
                break;
            }
            visiting.erase(definition->id.value());
        }
        const auto* array_definition = result.kind == ProfileKind::array
            ? root_definition(subtype)
            : nullptr;
        apply_constraints_to_profile(
            result, subtype.constraints, array_definition);
        return result;
    }

    void apply_constraints_to_profile(
        TypeProfile& profile_value,
        const std::span<const RangeConstraint> constraints,
        const TypeDefinition* array_definition) const
    {
        if (profile_value.kind == ProfileKind::array) {
            for (std::size_t index { };
                index < constraints.size()
                    && index < profile_value.dimensions.size();
                ++index) {
                profile_value.dimensions[index].constrained = true;
                auto& dimension = profile_value.dimensions[index];
                const auto left = array_definition != nullptr
                    ? array_dimension_bound(
                          *array_definition, index,
                          constraints[index].left,
                          constraints[index].left_expression)
                    : bound(
                          constraints[index].left,
                          constraints[index].left_expression);
                const auto right = array_definition != nullptr
                    ? array_dimension_bound(
                          *array_definition, index,
                          constraints[index].right,
                          constraints[index].right_expression)
                    : bound(
                          constraints[index].right,
                          constraints[index].right_expression);
                if (left && right) {
                    dimension.minimum = std::min(*left, *right);
                    dimension.maximum = std::max(*left, *right);
                }
                dimension.left = left;
                dimension.right = right;
                dimension.bounds_known = left && right;
                dimension.direction_known
                    = !constraints[index].direction_from_bounds;
                dimension.descending = constraints[index].descending;
                if (!constraints[index].direction_from_bounds
                    && left && right) {
                    dimension.null = constraints[index].null
                        || (constraints[index].descending
                            ? *left < *right
                            : *left > *right);
                    dimension.null_known = true;
                } else if (constraints[index].direction_from_bounds
                    && left && right && *left == *right) {
                    dimension.null = false;
                    dimension.null_known = true;
                } else {
                    dimension.null = false;
                    dimension.null_known = false;
                }
            }
            return;
        }
        if (constraints.empty()) {
            return;
        }
        const auto& constraint = constraints.front();
        if (profile_value.kind == ProfileKind::integer
            || profile_value.kind == ProfileKind::enumeration) {
            profile_value.minimum = bound(
                constraint.left, constraint.left_expression);
            profile_value.maximum = bound(
                constraint.right, constraint.right_expression);
        }
    }

    void report(
        std::string code,
        std::string message,
        const semantic::SourceSpanId source,
        const std::source_location where = std::source_location::current())
    {
        const auto key = code + ":" + std::to_string(source.value());
        if (reported_.insert(key).second) {
            issues_.push_back({
                std::move(code), std::move(message), source, where });
        }
    }

    // A warning: reported, the design accepted.
    void warn(
        std::string code,
        std::string message,
        const semantic::SourceSpanId source,
        const std::source_location where = std::source_location::current())
    {
        const auto key = code + ":" + std::to_string(source.value());
        if (reported_.insert(key).second) {
            issues_.push_back({
                std::move(code), std::move(message), source, where, true });
        }
    }

    bool source_is_within(
        const semantic::SourceSpanId inner,
        const semantic::SourceSpanId outer) const
    {
        if (!inner.valid() || !outer.valid()) {
            return true;
        }
        const auto& spans
            = specialization_.design().semantics.source_spans();
        if (inner.value() >= spans.size() || outer.value() >= spans.size()) {
            return true;
        }
        const auto& inner_span = spans[inner.value()];
        const auto& outer_span = spans[outer.value()];
        return inner_span.file == outer_span.file
            && inner_span.logical_name == outer_span.logical_name
            && inner_span.begin.offset >= outer_span.begin.offset
            && inner_span.end.offset <= outer_span.end.offset;
    }

    void validate_ambiguous_type_mark(
        const SubtypeIndication& subtype,
        const semantic::SourceSpanId fallback,
        const semantic::ScopeId use_scope)
    {
        if (subtype.type_mark.spelling.empty()) {
            return;
        }
        const auto mark_scope
            = use_scope.valid() ? use_scope : specialization_.scope();
        const semantic::CompiledDesignResolver resolver { specialization_ };
        // Name analysis stored a unique denotation (12.3, 12.4): not
        // ambiguous.
        if (resolver.stored_vhdl_type_identity(subtype, mark_scope)) {
            return;
        }
        // The resolution pass stamped the one compiler-provided type
        // the mark denotes (12.3, 16.3).
        if (subtype.provided_type != semantic::CompiledVhdlProvidedType::none
            || subtype.builtin_type
                != semantic::vhdl::BuiltinTypeIdentity::none) {
            return;
        }
        if (subtype.written_type_mark) {
            semantic::note_vhdl_unstored_name(
                "Validator::validate_ambiguous_type_mark",
                *subtype.written_type_mark, mark_scope);
        } else {
            semantic::note_vhdl_unstored_reference(
                "Validator::validate_ambiguous_type_mark",
                subtype.type_mark.spelling, mark_scope);
        }
        // Gate BD2 K3: a mark without a stored result is not looked up by
        // its spelling; analysis reports a mark it cannot resolve (12.3,
        // FSIM-ELAB-VHTYPE-006 at compile time).
        (void)fallback;
    }

    // The lowest index of a STD.STANDARD array type, whose index subtype is
    // POSITIVE (STRING) or NATURAL (IEEE 1076-2008 16.3).
    static std::optional<std::int64_t> standard_array_index_minimum(
        const SubtypeIndication& subtype)
    {
        const auto row = semantic::standard_declaration_of(subtype.provided_type);
        if (!row) {
            return std::nullopt;
        }
        switch (semantic::vhdl::standard_array_index(*row)) {
        case support::StandardDeclaration::positive:
            return 1;
        case support::StandardDeclaration::natural:
            return 0;
        default:
            return std::nullopt;
        }
    }

    // The constraints `original` gives subelements of its type
    // (`rec(a(-1 to 2))`, `rows(1 to 2)(7 downto 0)`, IEEE 1076-2008 5.3.2.2,
    // 5.3.3, 6.3), each against its subelement's own subtype.
    void validate_element_constraints(
        const SubtypeIndication& original,
        const semantic::SourceSpanId fallback,
        const semantic::ScopeId constraint_scope)
    {
        for (const auto& element : original.element_constraints) {
            if (element.constraints.empty() || !element.constraints.front().source.valid()
                || (fallback.valid()
                    && !source_is_within(element.constraints.front().source, fallback))) {
                continue;
            }
            auto subelement = std::optional { original };
            for (const std::string_view step : element.path) {
                const auto* const definition = root_definition(*subelement);
                subelement.reset();
                if (definition == nullptr) {
                    break;
                }
                if (step.empty()) {
                    if (definition->form == TypeForm::array) {
                        subelement = definition->element_subtype;
                    }
                } else if (definition->form == TypeForm::record) {
                    const auto named = std::ranges::find_if(definition->record_elements,
                        [&](const auto& candidate) {
                            return semantic::vhdl::step_names_element(step, candidate);
                        });
                    if (named != definition->record_elements.end()) {
                        subelement = named->subtype;
                    }
                }
                if (!subelement) {
                    break;
                }
            }
            if (!subelement) {
                continue;
            }
            if (const auto minimum = standard_array_index_minimum(*subelement);
                minimum && element.constraints.size() == 1U) {
                const auto& range = element.constraints.front();
                const auto left = bound(range.left, range.left_expression);
                const auto right = bound(range.right, range.right_expression);
                if (left && right && !range.null && !range.direction_from_bounds
                    && !(range.descending ? *left < *right : *left > *right)
                    && std::min(*left, *right) < *minimum) {
                    report("FSIM-ELAB-VHARRAY-003",
                        "VHDL array constraint lies outside its index subtype",
                        range.source);
                    continue;
                }
            }
            subelement->constraints = element.constraints;
            subelement->element_constraints.clear();
            validate_constraints(*subelement,
                element.constraints.front().source, constraint_scope);
        }
    }

    void validate_constraints(
        const SubtypeIndication& original,
        const semantic::SourceSpanId fallback,
        const semantic::ScopeId use_scope = {})
    {
        const auto constraint_scope = use_scope.valid()
            ? use_scope
            : specialization_.scope();
        validate_ambiguous_type_mark(
            original, fallback, constraint_scope);
        validate_element_constraints(original, fallback, constraint_scope);
        // Constraints inherited while resolving a named subtype describe the
        // referenced subtype itself, not a second constraint at this use.
        // Only syntax-owned constraints participate in reconstraining
        // legality; their residual bounds are still evaluated below through
        // the specialization overlay.
        if (original.constraints.empty()) {
            return;
        }
        auto subtype = original;
        std::erase_if(subtype.constraints, [&](const auto& constraint) {
            return constraint.source.valid()
                && fallback.valid()
                && !source_is_within(constraint.source, fallback);
        });
        if (subtype.constraints.empty()) {
            return;
        }
        auto unconstrained = original;
        unconstrained.constraints.clear();
        // The index constraint of an access subtype constrains the
        // designated subtype (IEEE 1076-2019 5.4.1, 6.3): no constraint of
        // the access type itself.
        if (const auto* access = root_definition(unconstrained);
            access != nullptr && access->form == TypeForm::access) {
            return;
        }
        const auto base = profile(unconstrained, constraint_scope);
        const auto source = subtype.constraints.front().source.valid()
            ? subtype.constraints.front().source
            : fallback;
        if (base.kind == ProfileKind::array) {
            const auto* array_definition = root_definition(unconstrained);
            if (subtype.constraints.size() != base.dimensions.size()) {
                report(
                    "FSIM-ELAB-VHARRAY-008",
                    "a VHDL array subtype constraint has "
                        + std::to_string(subtype.constraints.size())
                        + " dimensions but its base type has "
                        + std::to_string(base.dimensions.size()),
                    source);
                return;
            }
            if (std::ranges::any_of(
                    base.dimensions,
                    &ArrayDimensionProfile::constrained)) {
                report(
                    "FSIM-ELAB-VHSUBTYPE-004",
                    "a constrained VHDL array dimension cannot be "
                    "constrained again",
                    source);
                return;
            }
            for (std::size_t index { };
                index < subtype.constraints.size(); ++index) {
                const auto& constraint = subtype.constraints[index];
                const auto left = array_definition != nullptr
                    ? array_dimension_bound(
                          *array_definition, index,
                          constraint.left, constraint.left_expression)
                    : bound(
                          constraint.left, constraint.left_expression);
                const auto right = array_definition != nullptr
                    ? array_dimension_bound(
                          *array_definition, index,
                          constraint.right, constraint.right_expression)
                    : bound(
                          constraint.right, constraint.right_expression);
                if (!left || !right) {
                    continue;
                }
                // A null range is compatible with any index subtype
                // (IEEE 1076-2019 5.2.1).
                if (constraint.null
                    || (!constraint.direction_from_bounds
                        && (constraint.descending ? *left < *right
                                                  : *left > *right))) {
                    continue;
                }
                const auto& dimension = base.dimensions[index];
                if ((dimension.minimum && *left < *dimension.minimum)
                    || (dimension.maximum && *left > *dimension.maximum)
                    || (dimension.minimum && *right < *dimension.minimum)
                    || (dimension.maximum && *right > *dimension.maximum)) {
                    report(
                        "FSIM-ELAB-VHARRAY-003",
                        "VHDL array constraint lies outside its index "
                        "subtype",
                        constraint.source.valid()
                            ? constraint.source
                            : source);
                }
            }
            return;
        }
        // STRING is an unbounded one-dimensional array of CHARACTER.
        if (base.kind == ProfileKind::string) {
            if (subtype.constraints.size() != 1U) {
                report(
                    "FSIM-ELAB-VHARRAY-008",
                    "a VHDL array subtype constraint has "
                        + std::to_string(subtype.constraints.size())
                        + " dimensions but its base type has 1",
                    source);
            }
            return;
        }
        const auto array_constraint = std::ranges::any_of(
            subtype.constraints, [](const auto& constraint) {
                return constraint.kind == RangeKind::array_index;
            });
        // A base this pass cannot profile (a natively provided standard
        // subtype such as FLOAT32, whose range the frontend supplies) gives
        // no ground to reject the constraint.
        if (array_constraint) {
            if (base.kind != ProfileKind::unknown) {
                report(
                    "FSIM-ELAB-VHSUBTYPE-003",
                    "a derived VHDL packed index constraint requires an "
                    "unconstrained one-dimensional packed-array base",
                    source);
            }
            return;
        }
        const auto& constraint = subtype.constraints.front();
        // An enumeration bound is its literal's position in the type
        // (5.2.2.1): '0' of STD_ULOGIC is 2, never its BIT value 0, against
        // a base profile of positions (R62-5: `my01 range '0' to '1'` of
        // `std_ulogic range 'X' to '1'` was rejected).
        const auto enumeration_bound = [&](const std::optional<std::int64_t> value,
                                           const std::optional<semantic::ExpressionId> expression) {
            if (base.kind == ProfileKind::enumeration && expression) {
                if (const auto ordinal = enumeration_index_value(subtype, *expression)) {
                    return ordinal;
                }
            }
            return bound(value, expression);
        };
        const auto left = enumeration_bound(
            constraint.left, constraint.left_expression);
        const auto right = enumeration_bound(
            constraint.right, constraint.right_expression);
        if (!left || !right || !base.minimum || !base.maximum) {
            return;
        }
        // A range constraint that defines a null range is compatible with
        // any subtype of its type (IEEE 1076-2008 5.2.1), as for an index
        // constraint above.
        if (constraint.null
            || (!constraint.direction_from_bounds
                && (constraint.descending ? *left < *right : *left > *right))) {
            return;
        }
        const auto base_low = std::min(*base.minimum, *base.maximum);
        const auto base_high = std::max(*base.minimum, *base.maximum);
        const auto derived_low = std::min(*left, *right);
        const auto derived_high = std::max(*left, *right);
        if (derived_low >= base_low && derived_high <= base_high) {
            return;
        }
        if (base.kind == ProfileKind::enumeration) {
            report(
                "FSIM-ELAB-VHENUMRANGE-003",
                "derived VHDL enumeration subtype constraint lies "
                "outside its resolved base subtype range",
                source);
        } else if (base.kind == ProfileKind::integer) {
            report(
                "FSIM-ELAB-VHSUBTYPE-002",
                "derived VHDL integer subtype constraint lies outside "
                "its resolved base subtype range",
                source);
        }
    }

    void collect_subtype(const SubtypeIndication& original)
    {
        const auto& subtype = specialized_subtype(original);
        if (const auto id = subtype_type(subtype)) {
            collect_type(*id);
        }
    }

    void collect_type(const semantic::TypeId id)
    {
        if (!id.valid() || !relevant_types_.insert(id.value()).second) {
            return;
        }
        const auto* type = type_definition(id);
        if (type == nullptr) {
            return;
        }
        collect_subtype(type->base);
        if (type->element_subtype) {
            collect_subtype(*type->element_subtype);
        }
        for (const auto& element : type->record_elements) {
            collect_subtype(element.subtype);
        }
    }

    void collect_unit_types(const semantic::vhdl::Unit& unit)
    {
        for (const auto declaration_id : unit.declarations) {
            const auto declaration = specialization_.find_declaration(
                declaration_id);
            if (!declaration || declaration->vhdl == nullptr) {
                continue;
            }
            if (declaration->vhdl->declared_type) {
                collect_type(*declaration->vhdl->declared_type);
            }
            if (declaration->vhdl->subtype) {
                collect_subtype(*declaration->vhdl->subtype);
            }
        }
    }

    // IEEE 1076-2008 5.5.1: the element of a file type is neither a file,
    // access or protected type nor a composite containing one.
    bool contains_indirect(const SubtypeIndication& subtype, std::size_t depth) const
    {
        const auto* definition = root_definition(subtype);
        if (definition == nullptr) {
            return false;
        }
        switch (definition->form) {
        case TypeForm::file:
        case TypeForm::access:
        case TypeForm::protected_type:
        case TypeForm::protected_body:
            return true;
        case TypeForm::array:
            return definition->element_subtype
                && support::with_stack([&] { return contains_indirect(*definition->element_subtype, depth + 1U); });
        case TypeForm::record:
            return std::ranges::any_of(definition->record_elements,
                [&](const semantic::vhdl::RecordElement& element) {
                    return support::with_stack([&] { return contains_indirect(element.subtype, depth + 1U); });
                });
        default:
            return false;
        }
    }

    // IEEE 1076-2008 5.6.2: whether a subtype is of an access type or has
    // a subelement of an access type.
    bool access_or_access_subelement(const SubtypeIndication& subtype) const
    {
        const auto* definition = root_definition(subtype);
        if (definition == nullptr) {
            return false;
        }
        switch (definition->form) {
        case TypeForm::access:
            return true;
        case TypeForm::array:
            return definition->element_subtype
                && support::with_stack([&] {
                       return access_or_access_subelement(*definition->element_subtype);
                   });
        case TypeForm::record:
            return std::ranges::any_of(definition->record_elements,
                [&](const semantic::vhdl::RecordElement& element) {
                    return support::with_stack(
                        [&] { return access_or_access_subelement(element.subtype); });
                });
        default:
            return false;
        }
    }

    // Whether a subtype indication names the return identifier of a
    // function (IEEE 1076-2019 4.2.1): the identifier denotes the subtype
    // the call's context constrains, so it is not unconstrained here.
    bool return_identifier_subtype(const SubtypeIndication& subtype) const
    {
        if (subtype.written_type_mark && subtype.written_type_mark->selected
            && contextual_result_declaration(
                *subtype.written_type_mark->selected)) {
            return true;
        }
        auto type = subtype_type(subtype);
        std::unordered_set<std::uint32_t> visiting;
        while (type && visiting.insert(type->value()).second) {
            const auto* definition = type_definition(*type);
            if (definition == nullptr) {
                return false;
            }
            if (contextual_result_declaration(definition->declaration)) {
                return true;
            }
            if (definition->form != TypeForm::subtype
                && definition->form != TypeForm::alias) {
                return false;
            }
            type = subtype_type(definition->base);
        }
        return false;
    }

    // Whether a subtype indication denotes an array subtype without an
    // index constraint (its type mark names an unconstrained array type and
    // no constraint is given here or by a subtype on the way).
    bool unconstrained_array_subtype(const SubtypeIndication& subtype) const
    {
        if (!subtype.constraints.empty()) {
            return false;
        }
        auto type = subtype_type(subtype);
        if (!type) {
            // The provided type of an attribute mark is its prefix's
            // (subtype_type): it says nothing of the attribute's subtype.
            return !subtype.predefined_attribute
                && (subtype.provided_type
                        == semantic::CompiledVhdlProvidedType::string
                    || subtype.provided_type
                        == semantic::CompiledVhdlProvidedType::bit_vector);
        }
        std::unordered_set<std::uint32_t> visiting;
        while (type && visiting.insert(type->value()).second) {
            const auto* definition = type_definition(*type);
            if (definition == nullptr) {
                return false;
            }
            if (definition->form == TypeForm::array) {
                return std::ranges::any_of(definition->array_dimensions,
                    [](const semantic::vhdl::ArrayDimension& dimension) {
                        return dimension.unconstrained;
                    });
            }
            if ((definition->form != TypeForm::subtype
                    && definition->form != TypeForm::alias)
                || !definition->base.constraints.empty()) {
                return false;
            }
            type = subtype_type(definition->base);
        }
        return false;
    }

    // Whether an expression reads an object that is not locally static (a
    // port, signal, variable, file or generic).
    bool reads_nonstatic_object(const semantic::ExpressionId id, const std::size_t depth = 0U) const
    {
        const auto found = specialization_.find_expression(id);
        if (!found || found->vhdl == nullptr) {
            return false;
        }
        const auto& value = *found->vhdl;
        if (value.kind == semantic::vhdl::ExpressionKind::name && value.referenced_name
            && value.referenced_name->selected) {
            const auto declaration = specialization_.find_declaration(
                *value.referenced_name->selected);
            using Form = semantic::vhdl::DeclarationForm;
            if (declaration && declaration->vhdl != nullptr
                && (declaration->vhdl->form == Form::port || declaration->vhdl->form == Form::signal
                    || declaration->vhdl->form == Form::variable
                    || declaration->vhdl->form == Form::file
                    || declaration->vhdl->form == Form::generic_constant)) {
                return true;
            }
        }
        return std::ranges::any_of(value.operands, [&](const semantic::ExpressionId operand) {
            return support::with_stack([&] { return reads_nonstatic_object(operand, depth + 1U); });
        });
    }

    // Whether an expression reads a port, signal or variable.
    bool reads_signal_or_variable(const semantic::ExpressionId id, const std::size_t depth = 0U) const
    {
        const auto found = specialization_.find_expression(id);
        if (!found || found->vhdl == nullptr) {
            return false;
        }
        const auto& value = *found->vhdl;
        if (value.kind == semantic::vhdl::ExpressionKind::name && value.referenced_name
            && value.referenced_name->selected) {
            const auto declaration = specialization_.find_declaration(
                *value.referenced_name->selected);
            using Form = semantic::vhdl::DeclarationForm;
            if (declaration && declaration->vhdl != nullptr
                && (declaration->vhdl->form == Form::port || declaration->vhdl->form == Form::signal
                    || declaration->vhdl->form == Form::variable)) {
                return true;
            }
        }
        return std::ranges::any_of(value.operands, [&](const semantic::ExpressionId operand) {
            return support::with_stack([&] { return reads_signal_or_variable(operand, depth + 1U); });
        });
    }

    void validate_type_bounds(const TypeDefinition& type)
    {
        const auto static_bound = [&](const std::optional<std::int64_t> value,
                                      const std::optional<semantic::ExpressionId> id)
            -> std::optional<std::int64_t> {
            return value ? value
                : id     ? evaluate_integral(*id)
                         : std::nullopt;
        };
        // IEEE 1076-1993 3.1.1, 3.1.2, 3.1.4: the range of an integer,
        // floating or physical type definition is locally static.
        {
            const auto declaration = specialization_.find_declaration(type.declaration);
            const auto* range = type.form == TypeForm::subtype && type.base.constraints.size() == 1U
                ? &type.base.constraints.front()
                : type.scalar_range ? &*type.scalar_range
                                    : nullptr;
            // `type T is range ...` is retained as a subtype declaration of
            // a new semantic type.
            const auto& semantic_types = specialization_.design().semantics.types();
            const auto new_type = declaration && declaration->vhdl != nullptr
                && (declaration->vhdl->form == semantic::vhdl::DeclarationForm::type
                    || (declaration->vhdl->form == semantic::vhdl::DeclarationForm::subtype
                        && type.id.valid() && type.id.value() < semantic_types.size()
                        && semantic_types[type.id.value()].kind
                            == semantic::TypeKind::declaration));
            if (new_type
                && (type.form == TypeForm::subtype || type.form == TypeForm::scalar
                    || type.form == TypeForm::physical)
                && range != nullptr
                && ((range->left_expression && reads_nonstatic_object(*range->left_expression))
                    || (range->right_expression
                        && reads_nonstatic_object(*range->right_expression)))) {
                report("FSIM-ELAB-VHRANGE-004",
                    "the range of a VHDL integer, floating or physical type definition must "
                    "be locally static",
                    range->source.valid() ? range->source : type.source);
            }
        }
        // IEEE 1076-2008 5.3.1: an element of a composite type is not of a
        // file or protected type.
        const auto file_or_protected = [&](const SubtypeIndication& element) {
            const auto* definition = root_definition(element);
            return definition != nullptr
                && (definition->form == TypeForm::file
                    || definition->form == TypeForm::protected_type);
        };
        if ((type.form == TypeForm::array && type.element_subtype
                && file_or_protected(*type.element_subtype))
            || (type.form == TypeForm::record
                && std::ranges::any_of(type.record_elements,
                    [&](const semantic::vhdl::RecordElement& element) {
                        return file_or_protected(element.subtype);
                    }))) {
            report("FSIM-ELAB-VHFILE-014",
                "an element of a VHDL composite type cannot be of a file or "
                "protected type",
                type.source);
        }
        // IEEE 1076-2008 5.4.1: an access type does not designate a file
        // type; 5.5.1: a file element is not a multidimensional array.
        if (type.form == TypeForm::access && type.designated_subtype) {
            const auto* designated = root_definition(*type.designated_subtype);
            if (designated != nullptr && designated->form == TypeForm::file) {
                report("FSIM-ELAB-VHACCESS-032",
                    "a VHDL access type cannot designate a file type", type.source);
            }
        }
        if (type.form == TypeForm::file && type.element_subtype) {
            const auto* element = root_definition(*type.element_subtype);
            if (element != nullptr && element->form == TypeForm::array
                && element->array_dimensions.size() > 1U) {
                report("FSIM-ELAB-VHFILE-015",
                    "the element of a VHDL file type cannot be a multidimensional "
                    "array",
                    type.source);
            }
        }
        // IEEE 1076-1993 3.2.1.1, 3.2.2: an element of an array or record is
        // of a constrained subtype before VHDL-2008.
        if (architecture_.standard < std::string_view { "2008" }) {
            const auto unconstrained = [&](const SubtypeIndication& element) {
                return unconstrained_array_subtype(element);
            };
            if ((type.form == TypeForm::array && type.element_subtype
                    && unconstrained(*type.element_subtype))
                || (type.form == TypeForm::record
                    && std::ranges::any_of(type.record_elements,
                        [&](const semantic::vhdl::RecordElement& element) {
                            return unconstrained(element.subtype);
                        }))) {
                report("FSIM-ELAB-VHARRAY-009",
                    "an element of a VHDL composite type must have a constrained "
                    "subtype before VHDL-2008",
                    type.source);
            }
        }
        if (type.form == TypeForm::file && type.element_subtype
            && contains_indirect(*type.element_subtype, 0U)) {
            report("FSIM-ELAB-VHFILE-013",
                "the element of a VHDL file type cannot be a file, access or "
                "protected type, or contain one",
                type.source);
        }
        // IEEE 1076-2008 5.6.2 (1076-2000/2002 3.5.1): a formal parameter of
        // a method, a subprogram declared in a protected type declaration, is
        // neither of an access or file type nor has an access subelement, and
        // a function method does not return one. A subprogram declared only
        // in the protected type body is not a method; a parameter of a
        // protected type is allowed. VHDL-2019 lifts the rule (5.6.2).
        if (type.form == TypeForm::protected_type
            && architecture_.standard < std::string_view { "2019" }) {
            for (const auto member_id : type.protected_members) {
                const auto member = specialization_.find_declaration(member_id);
                if (!member || member->vhdl == nullptr || !member->vhdl->callable) {
                    continue;
                }
                const auto& method = *member->vhdl->callable;
                for (const auto formal_id : method.formals) {
                    const auto formal = specialization_.find_declaration(formal_id);
                    if (!formal || formal->vhdl == nullptr || !formal->vhdl->subtype) {
                        continue;
                    }
                    const auto* const root = root_definition(*formal->vhdl->subtype);
                    if ((root != nullptr && root->form == TypeForm::file)
                        || access_or_access_subelement(*formal->vhdl->subtype)) {
                        report("FSIM-ELAB-VHPROTECTED-026",
                            "formal parameter '" + formal->vhdl->name
                                + "' of protected method '" + member->vhdl->name
                                + "' is of an access or file type or has an "
                                  "access subelement; VHDL-2019 allows it",
                            formal->vhdl->source);
                    }
                }
                if (method.return_type
                    && access_or_access_subelement(*method.return_type)) {
                    report("FSIM-ELAB-VHPROTECTED-026",
                        "protected function method '" + member->vhdl->name
                            + "' returns an access type or a type with an access "
                              "subelement; VHDL-2019 allows it",
                        member->vhdl->source);
                }
            }
        }
        // The bound types of a range (5.2.1, 5.2.3.1, 5.2.5.1, 5.3.2.2) are
        // typing's decision (FSIM-VHDL-RANGE-001, FSIM-VHDL-TYPE-001/002;
        // gate BD2 K5).
        if (type.form == TypeForm::array) {
            for (const auto& dimension : type.array_dimensions) {
                if (dimension.constraint) {
                    const auto& range = *dimension.constraint;
                    // An anonymous discrete range (`array (a to b)`) carries a
                    // placeholder index subtype spanning its left bound.
                    const auto implicit_index = [&] {
                        const auto left = range.left_expression
                            ? specialization_.find_expression(*range.left_expression)
                            : std::nullopt;
                        const auto& spans = specialization_.design().semantics.source_spans();
                        const auto index_source = dimension.index_subtype.source;
                        if (!left || left->vhdl == nullptr || !index_source.valid()
                            || !left->vhdl->source.valid() || index_source.value() >= spans.size()
                            || left->vhdl->source.value() >= spans.size()) {
                            return !range.left_expression;
                        }
                        const auto& a = spans[index_source.value()];
                        const auto& b = spans[left->vhdl->source.value()];
                        return a.begin.line == b.begin.line && a.begin.column == b.begin.column
                            && a.end.line == b.end.line && a.end.column == b.end.column;
                    }();
                    // The type of an anonymous discrete range and whether a
                    // bound is an expression (5.3.2.2, 5.2.1) are typing's
                    // decisions (FSIM-VHDL-TYPE-002, FSIM-VHDL-NAME-007).
                    const auto source = range.source.valid() ? range.source
                        : dimension.source.valid()          ? dimension.source
                                                            : type.source;
                    // The bounds of an index constraint have the index type.
                    using Provided = semantic::CompiledVhdlProvidedType;
                    const auto index_provided
                        = implicit_index || dimension.index_subtype.selected
                        ? Provided::none
                        : provided_type(dimension.index_subtype,
                              type_declaration_scope(type));
                    // (An anonymous range's placeholder index is INTEGER, so
                    // INTEGER itself is not checked.)
                    const auto integer_index = index_provided == Provided::natural
                        || index_provided == Provided::positive;
                    const auto enumeration_index = index_provided == Provided::character
                        || index_provided == Provided::boolean
                        || index_provided == Provided::bit;
                    const auto bound_kind = [&](const std::optional<semantic::ExpressionId> id) {
                        return id ? operand_type(*id).kind : OperandClass::unknown;
                    };
                    for (const auto kind :
                        { bound_kind(range.left_expression), bound_kind(range.right_expression) }) {
                        if ((integer_index && kind == OperandClass::enumeration)
                            || (enumeration_index && kind == OperandClass::integer)) {
                            report("FSIM-ELAB-VHRANGE-001",
                                "the bounds of a VHDL index constraint must have the index type",
                                source);
                            break;
                        }
                    }
                    const std::optional<std::int64_t> minimum
                        = index_provided == Provided::natural ? std::optional<std::int64_t> { 0 }
                        : index_provided == Provided::positive
                        ? std::optional<std::int64_t> { 1 }
                        : std::nullopt;
                    const auto left = static_bound(range.left, range.left_expression);
                    const auto right = static_bound(range.right, range.right_expression);
                    if (minimum && left && right
                        && !(range.descending ? *left < *right : *left > *right)
                        && std::min(*left, *right) < *minimum) {
                        report("FSIM-ELAB-VHARRAY-011",
                            "an index constraint bound of VHDL array type '" + type.name
                                + "' is outside the index subtype",
                            source);
                    }
                }
                // An index subtype is discrete (IEEE 1076-1993 3.2.1).
                const auto index_declaration = dimension.index_subtype.selected
                    ? specialization_.find_declaration(*dimension.index_subtype.selected)
                    : std::nullopt;
                const auto index_mark_source
                    = dimension.index_subtype.source.valid()
                    ? dimension.index_subtype.source
                    : dimension.source.valid() ? dimension.source
                                               : type.source;
                // An object alias retains its object's subtype for value
                // operations, but its identifier does not denote that type
                // when used as an array index type mark (IEEE 1076-2008
                // 6.6.2, 12.3). Type and subtype declarations, including
                // TypeForm::alias, have different declaration forms.
                if (index_declaration && index_declaration->vhdl != nullptr
                    && index_declaration->vhdl->form
                        == semantic::vhdl::DeclarationForm::alias) {
                    report(
                        "FSIM-ELAB-VHTYPE-006",
                        "VHDL type mark '" + dimension.index_subtype.spelling
                            + "' denotes an object alias, not a type",
                        index_mark_source);
                    continue;
                }
                if (!index_declaration) {
                    using Provided = semantic::CompiledVhdlProvidedType;
                    const auto provided = provided_type(
                        dimension.index_subtype,
                        type_declaration_scope(type));
                    const auto kind = builtin_operand_class(provided);
                    if (kind == OperandClass::array
                        || provided == Provided::real
                        || provided == Provided::time) {
                        report("FSIM-ELAB-VHARRAY-012",
                            "a VHDL array index subtype must be discrete",
                            dimension.source.valid() ? dimension.source : type.source);
                    }
                }
                if (index_declaration && index_declaration->vhdl != nullptr
                    && index_declaration->vhdl->declared_type) {
                    SubtypeIndication index;
                    index.type_mark.spelling = dimension.index_subtype.spelling;
                    index.type_mark.target = *index_declaration->vhdl->declared_type;
                    const auto kind = subtype_operand_type(index, 0U).kind;
                    if (kind == OperandClass::array || kind == OperandClass::record
                        || kind == OperandClass::floating) {
                        report("FSIM-ELAB-VHARRAY-012",
                            "a VHDL array index subtype must be discrete",
                            dimension.source.valid() ? dimension.source : type.source);
                    }
                }
            }
        }
    }

    void validate_type_definition(const TypeDefinition& type)
    {
        if (type.form == TypeForm::subtype
            || type.form == TypeForm::alias) {
            validate_constraints(
                type.base, type.source,
                type_declaration_scope(type));
        }
        // IEEE 1076-2008 4.6: a resolution function returns a value of the
        // resolved subtype's type.
        if (type.form == TypeForm::subtype && !type.base.resolution_function.spelling.empty()) {
            const auto declaration = specialization_.find_declaration(type.declaration);
            const auto candidates = declaration && declaration->vhdl != nullptr
                ? visible_declarations(type.base.resolution_function,
                      declaration->vhdl->scope, "vhdl resolution function")
                : std::vector<semantic::DeclarationId> { };
            auto resolved = type.base;
            resolved.resolution_function = { };
            // `(f) T` resolves T's elements, `((f)) T` their elements: the
            // depth analysis recorded (gate BE H6).
            const std::size_t levels = type.base.resolution_depth;
            if (semantic::lookup_verify_enabled()
                && type.base.resolution_function.spelling.find_first_not_of('(')
                    != levels) {
                std::fprintf(stderr,
                    "validate_type_definition: '%s' recorded depth %zu\n",
                    type.base.resolution_function.spelling.c_str(), levels);
                semantic::lookup_mismatch("vhdl resolution depth");
            }
            for (std::size_t level { }; level < levels; ++level) {
                const auto* definition = root_definition(resolved);
                if (definition == nullptr || definition->form != TypeForm::array
                    || !definition->element_subtype) {
                    resolved = { };
                    break;
                }
                resolved = *definition->element_subtype;
            }
            const auto expected = subtype_operand_type(resolved, 0U);
            const auto mismatched = [&](const semantic::DeclarationId id) {
                const auto function = specialization_.find_declaration(id);
                if (!function || function->vhdl == nullptr || !function->vhdl->callable
                    || !function->vhdl->callable->function
                    || !function->vhdl->callable->return_type) {
                    return false;
                }
                const auto returned = subtype_operand_type(*function->vhdl->callable->return_type, 0U);
                return returned.kind != OperandClass::unknown
                    && expected.kind != OperandClass::unknown
                    && types_conflict(returned, expected);
            };
            if (!candidates.empty() && std::ranges::all_of(candidates, mismatched)) {
                report("FSIM-ELAB-VHRESOLVE-002",
                    "VHDL resolution function '" + type.base.resolution_function.spelling
                        + "' does not return the type of subtype '" + type.name + "'",
                    type.source);
            }
        }
        validate_type_bounds(type);
        // IEEE 1076-1993 3.2.2: a name that denotes a record element is not
        // allowed within the record type definition that declares it.
        // The mark names an earlier element when its identifier has that
        // element's lexical identity (15.4.3).
        if (type.form == TypeForm::record) {
            std::unordered_set<std::uint32_t> earlier;
            for (std::size_t index = 0; index < type.record_elements.size(); ++index) {
                const auto& subtype = type.record_elements[index].subtype;
                const auto& mark = subtype.type_mark;
                const std::string_view written = subtype.written_type_mark
                        && !subtype.written_type_mark->spelling.empty()
                    ? std::string_view { subtype.written_type_mark->spelling }
                    : std::string_view { mark.spelling };
                if (!mark.spelling.empty()
                    && mark.spelling.find('.') == std::string::npos
                    && earlier.contains(support::vhdl_symbol(written).index())) {
                    report("FSIM-ELAB-VHRECORD-003",
                        "record element name '" + mark.spelling
                            + "' cannot be used within the record type definition",
                        mark.source.valid() ? mark.source : type.source);
                }
                earlier.insert(type.record_elements[index].symbol.index());
                validate_constraints(subtype, type.source, type_declaration_scope(type));
            }
        }
        if (type.form != TypeForm::array) {
            return;
        }
        if (type.element_subtype) {
            validate_constraints(
                *type.element_subtype, type.source, type_declaration_scope(type));
        }
        if (!type.element_subtype) {
            // An element subtype this unit does not retain is unknown at
            // analysis.
            if (!analysis_) {
                report(
                    "FSIM-ELAB-VHARRAY-001",
                    "VHDL array type '" + type.name
                        + "' does not retain a concrete element subtype",
                    type.source);
            }
            return;
        }
        // The element subtype names what is visible at the type
        // declaration, not in the unit that uses the type (IEEE 1076-2019
        // 12.3).
        const auto element = profile(
            *type.element_subtype, type_declaration_scope(type));
        // VHDL-2008 permits an unbounded element subtype that object
        // declarations constrain (IEEE 1076-2008 5.3.2.1).
        const bool unbounded_elements
            = architecture_.standard >= std::string_view { "2008" };
        // A STRING element is bounded by its own index constraint or by
        // that of the subtype it names.
        const auto constrained_string = [&] {
            const SubtypeIndication* current = &*type.element_subtype;
            std::unordered_set<std::uint32_t> seen;
            while (current != nullptr) {
                if (!current->constraints.empty()) {
                    return true;
                }
                const auto id = subtype_type(*current);
                const auto* definition = id ? type_definition(*id) : nullptr;
                if (definition == nullptr
                    || !seen.insert(definition->id.value()).second
                    || (definition->form != TypeForm::subtype
                        && definition->form != TypeForm::alias)) {
                    return false;
                }
                current = &definition->base;
            }
            return false;
        };
        // A generic type or an unprofiled subtype is an unknown element at
        // analysis (6.5.3); only a known unbounded element is reported.
        if ((element.kind == ProfileKind::unknown && !analysis_)
            || (element.kind == ProfileKind::string && !unbounded_elements
                && !constrained_string())
            || (element.kind == ProfileKind::array && !unbounded_elements
                && std::ranges::any_of(
                    element.dimensions,
                    [](const auto& dimension) {
                        return !dimension.constrained;
                    }))) {
            report(
                "FSIM-ELAB-VHARRAY-001",
                "VHDL array type '" + type.name
                    + "' requires a concrete bounded scalar or packed "
                    "composite element subtype",
                type.element_subtype->type_mark.source.valid()
                    ? type.element_subtype->type_mark.source
                    : type.source);
        }
    }

    // The initial value of an object is of the object's type (IEEE
    // 1076-2019 6.4.2.1, 6.4.2.3, 6.4.2.4): a value of another nominal
    // composite type, even one with the same structure, is not.
    void validate_composite_initializer(
        const semantic::vhdl::Declaration& declaration,
        const SubtypeIndication& subtype)
    {
        using Form = semantic::vhdl::DeclarationForm;
        if (!declaration.initializer
            || (declaration.form != Form::signal
                && declaration.form != Form::variable
                && declaration.form != Form::constant)) {
            return;
        }
        const auto composite = [](const OperandType& type) {
            return (type.kind == OperandClass::array
                       || type.kind == OperandClass::record)
                && !type.root.empty() && !type.literal;
        };
        const auto target = subtype_operand_type(subtype, 0U);
        if (!composite(target)) {
            return;
        }
        // A function call has its function's result type (9.3.4); a name
        // that may denote any of several functions conflicts only when
        // every one of them returns another type.
        const auto expression
            = specialization_.find_expression(*declaration.initializer);
        std::vector<semantic::DeclarationId> candidates;
        // An operator symbol may denote a predefined operator that is not
        // retained as a declaration.
        if (expression && expression->vhdl != nullptr
            && expression->vhdl->referenced_name
            && !expression->vhdl->referenced_name->text().empty()
            && !expression->vhdl->referenced_name->spelling.starts_with('"')
            // An attribute designator names no function (16.2).
            && !expression->vhdl->referenced_name->spelling.starts_with('\'')
            && (expression->vhdl->kind == semantic::vhdl::ExpressionKind::name
                || expression->vhdl->kind
                    == semantic::vhdl::ExpressionKind::index
                || expression->vhdl->kind
                    == semantic::vhdl::ExpressionKind::call)) {
            const auto& name = *expression->vhdl->referenced_name;
            if (name.selected) {
                candidates.push_back(*name.selected);
            } else if (!name.overloads.empty()) {
                candidates = name.overloads;
            } else if (name.analyzed) {
                // Name analysis found no declaration visible (12.3): only
                // STANDARD or implicit operations remain.
            } else {
                semantic::note_vhdl_unstored_reference(
                    "Validator::validate_alias_result", name.text(),
                    expression->vhdl->scope);
                for (const auto& candidate :
                    semantic::CompiledDesignResolver { specialization_ }
                        .resolve_vhdl_callables(name, expression->vhdl->scope)
                        .candidates) {
                    candidates.push_back(candidate.key);
                }
            }
        }
        const auto result_conflicts = [&](const semantic::DeclarationId id) {
            const auto function = specialization_.find_declaration(id);
            if (!function || function->vhdl == nullptr
                || !function->vhdl->callable
                || !function->vhdl->callable->function
                || !function->vhdl->callable->return_type) {
                return false;
            }
            const auto result = subtype_operand_type(
                *function->vhdl->callable->return_type, 0U);
            return composite(result) && types_conflict(target, result);
        };
        const auto callable = [&](const semantic::DeclarationId id) {
            const auto function = specialization_.find_declaration(id);
            return function && function->vhdl != nullptr
                && function->vhdl->callable;
        };
        const bool conflicts = !candidates.empty()
                && std::ranges::all_of(candidates, callable)
            ? std::ranges::all_of(candidates, result_conflicts)
            : [&] {
                  const auto value = operand_type(*declaration.initializer);
                  return composite(value) && types_conflict(target, value);
              }();
        const auto source = expression && expression->vhdl != nullptr
            ? expression->vhdl->source
            : declaration.source;
        if (conflicts) {
            report("FSIM-ELAB-VHINIT-002",
                "the initial value of VHDL object '" + declaration.name
                    + "' does not have the object's type",
                source);
            return;
        }
        // The value converts to a constrained array subtype only with its
        // lengths (14.4.2.5, 9.3.6): a function result or an object of
        // another statically constrained length does not belong to it.
        if (target.kind != OperandClass::array) {
            return;
        }
        const semantic::CompiledDesignResolver resolver { specialization_ };
        const auto value_subtype = [&]()
            -> std::optional<std::pair<SubtypeIndication, semantic::ScopeId>> {
            if (candidates.size() != 1U) {
                return std::nullopt;
            }
            const auto named = specialization_.find_declaration(
                candidates.front());
            if (!named || named->vhdl == nullptr) {
                return std::nullopt;
            }
            if (named->vhdl->callable) {
                if (!named->vhdl->callable->function
                    || !named->vhdl->callable->return_type) {
                    return std::nullopt;
                }
                return std::pair { *named->vhdl->callable->return_type,
                    named->vhdl->scope };
            }
            if (named->vhdl->subtype
                && semantic::vhdl::is_value_object_form(named->vhdl->form)
                && expression->vhdl->kind
                    == semantic::vhdl::ExpressionKind::name) {
                return std::pair { *named->vhdl->subtype, named->vhdl->scope };
            }
            return std::nullopt;
        }();
        const auto constrained = [&](const SubtypeIndication& indication,
                                     const semantic::ScopeId scope) {
            const auto effective
                = resolver.effective_vhdl_subtype(indication, scope);
            return effective && !effective->unconstrained;
        };
        // At analysis the lengths of the two subtypes are compared only when
        // both have locally static bounds (9.4.2): a bound that reads a
        // generic is known at elaboration.
        const auto static_at_analysis = [&](const SubtypeIndication& indication,
                                            const semantic::ScopeId scope) {
            std::unordered_set<std::uint32_t> active_expressions;
            std::unordered_set<std::uint32_t> active_declarations;
            return !analysis_
                || locally_static_subtype(indication, scope,
                    active_expressions, active_declarations, 0U);
        };
        if (value_subtype
            && static_at_analysis(*declaration.subtype, declaration.scope)
            && static_at_analysis(value_subtype->first, value_subtype->second)
            && constrained(*declaration.subtype, declaration.scope)
            && constrained(value_subtype->first, value_subtype->second)
            && !resolver
                    .vhdl_array_lengths_match(*declaration.subtype,
                        declaration.scope, value_subtype->first,
                        value_subtype->second)
                    .value_or(true)) {
            report("FSIM-ELAB-VHINIT-002",
                "the initial value of VHDL object '" + declaration.name
                    + "' does not have the length of the object's subtype",
                source);
        }
    }

    void validate_object(
        const semantic::vhdl::Declaration& declaration)
    {
        if (!declaration.subtype) {
            return;
        }
        const auto& subtype = specialized_subtype(*declaration.subtype);
        // Legality belongs to the syntax-owned subtype indication.  The
        // effective subtype deliberately inherits constraints from named
        // subtypes and generic-type actuals; validating that flattened view
        // makes every object of a constrained subtype look like an illegal
        // reconstraining declaration.  Profile the effective view below for
        // executable-layout checks, but retain the original indication for
        // the reconstraining decision.
        validate_constraints(
            *declaration.subtype, declaration.source,
            declaration.scope);
        validate_composite_initializer(declaration, subtype);
        const auto object = profile(subtype, declaration.scope);
        // The driving and effective values of a scalar signal belong to its
        // subtype (IEEE 1076-2019 14.7.3.4), from initialization on
        // (14.7.5.2 c): a signal of a null range subtype has no value they
        // can take.
        if (object.kind == ProfileKind::integer
            && (declaration.form == semantic::vhdl::DeclarationForm::signal
                || declaration.form == semantic::vhdl::DeclarationForm::port)
            && null_scalar_range(*declaration.subtype)) {
            report("FSIM-ELAB-INTEGER-002",
                "VHDL signal '" + declaration.name
                    + "' has a null integer subtype: no value belongs to it "
                      "(IEEE 1076-2019 14.7.3.4)",
                declaration.source);
            return;
        }
        if (object.kind != ProfileKind::array) {
            return;
        }
        // An unconstrained interface array acquires its bounds from the
        // associated actual at each occurrence.  It is therefore legal (and
        // intentionally not concrete yet) in the unit specialization.  The
        // hierarchy boundary validates the actual and the lowerer consumes
        // the aliased signal's concrete array metadata.
        if (declaration.form
            == semantic::vhdl::DeclarationForm::port) {
            return;
        }
        // An unconstrained constant takes its bounds from its value (IEEE
        // 1076-2008 5.3.2.2); a deferred constant from the value of its full
        // declaration in the package body (4.8).
        if (declaration.form == semantic::vhdl::DeclarationForm::constant
            && (declaration.initializer || declaration.deferred)) {
            return;
        }
        // So do a VHDL-2019 signal and variable (6.4.2.3, 6.4.2.4).
        if ((declaration.form == semantic::vhdl::DeclarationForm::signal
                || declaration.form
                    == semantic::vhdl::DeclarationForm::variable)
            && declaration.initializer
            && architecture_.standard == "2019") {
            return;
        }
        const auto unconstrained = object.dimensions.empty()
            || std::ranges::any_of(
                object.dimensions,
                [](const auto& dimension) {
                    return !dimension.constrained;
                });
        if (unconstrained) {
            report(
                "FSIM-ELAB-VHARRAY-005",
                "VHDL object '" + declaration.name
                    + "' requires a concrete array subtype",
                declaration.source);
        }
    }

    // Whether the range constraint that applies to a scalar subtype
    // indication (its own, else the nearest of the named subtypes and the
    // type it denotes) is a null range with static bounds (5.2.1).
    bool null_scalar_range(const SubtypeIndication& indication) const
    {
        const auto is_null = [&](const semantic::vhdl::RangeConstraint& range) {
            const auto left = bound(range.left, range.left_expression);
            const auto right = bound(range.right, range.right_expression);
            return !range.direction_from_bounds && left && right
                && (range.descending ? *left < *right : *left > *right);
        };
        const auto scalar = [](const semantic::vhdl::RangeConstraint& range) {
            return range.kind != semantic::vhdl::RangeKind::array_index;
        };
        const SubtypeIndication* current = &indication;
        std::unordered_set<std::uint32_t> visiting;
        while (current != nullptr) {
            for (const auto& range : current->constraints) {
                if (scalar(range)) {
                    return is_null(range);
                }
            }
            const auto id = subtype_type(*current);
            const auto* const definition = id ? type_definition(*id) : nullptr;
            if (definition == nullptr || !visiting.insert(definition->id.value()).second) {
                return false;
            }
            if (definition->form == TypeForm::subtype || definition->form == TypeForm::alias) {
                current = &definition->base;
                continue;
            }
            return definition->scalar_range && is_null(*definition->scalar_range);
        }
        return false;
    }

    // The range or index constraint of the subtype indication of each
    // constant, signal and variable `select` chooses is compatible with the
    // subtype its type mark denotes (IEEE 1076-2019 5.2.1, 5.3.2.2; IEEE
    // 1076-1993 3.1, 3.2.1.1): validate_constraints, the rule
    // validate_object applies to the objects the unit declares itself.
    // At analysis a bound that is not locally static is unknown; at
    // elaboration a globally static bound has its elaborated value.
    template <typename Select>
    void validate_object_constraints(const Select& select)
    {
        using Form = semantic::vhdl::DeclarationForm;
        for (const auto& stored : unit_declarations()) {
            if (!stored.subtype
                || (stored.form != Form::constant
                    && stored.form != Form::signal
                    && stored.form != Form::variable)
                || !select(stored)) {
                continue;
            }
            const auto declaration
                = specialization_.find_declaration(stored.id);
            if (!declaration || declaration->vhdl == nullptr
                || !declaration->vhdl->subtype) {
                continue;
            }
            validate_constraints(*declaration->vhdl->subtype,
                declaration->vhdl->source, declaration->vhdl->scope);
        }
    }

    void validate_unit_objects(const semantic::vhdl::Unit& unit)
    {
        for (const auto declaration_id : unit.declarations) {
            const auto declaration = specialization_.find_declaration(
                declaration_id);
            if (!declaration || declaration->vhdl == nullptr) {
                continue;
            }
            using Form = semantic::vhdl::DeclarationForm;
            const auto form = declaration->vhdl->form;
            if (form == Form::port || form == Form::signal
                || form == Form::constant || form == Form::variable) {
                validate_object(*declaration->vhdl);
            }
        }
    }

    void validate_actual_types()
    {
        for (const auto& actual :
            specialization_.specialization().actual_identities) {
            if (!actual.vhdl_type) {
                continue;
            }
            collect_subtype(*actual.vhdl_type);
            const auto actual_expression = actual.actual_expression
                ? specialization_.find_expression(
                      *actual.actual_expression)
                : std::nullopt;
            const auto actual_source = actual.source.valid()
                ? actual.source
                : actual_expression
                    && actual_expression->vhdl != nullptr
                ? actual_expression->vhdl->source
                : actual.vhdl_type->type_mark.source;
            validate_constraints(
                *actual.vhdl_type,
                actual_source,
                specialization_.scope());
        }
    }

    // The subtype indication a generic map associates with a formal generic
    // type (IEEE 1076-2019 6.5.7.2) obeys the rules of any subtype
    // indication (5.2.1, 5.3.2.2): decided at analysis from the instance's
    // own association, the rule validate_actual_types applies to each
    // specialization's actuals at elaboration.
    void validate_generic_map_subtypes()
    {
        for (const auto instance_id : architecture_.instances) {
            const auto instance = specialization_.find_instance(
                instance_id);
            if (!instance || instance->vhdl == nullptr) {
                continue;
            }
            for (const auto& association : instance->vhdl->generic_map) {
                if (association.kind != semantic::vhdl::AssociationKind::type
                    || !association.type) {
                    continue;
                }
                validate_constraints(*association.type, association.source,
                    instance->vhdl->scope);
            }
        }
    }

    std::optional<semantic::TypeId> array_root(
        const semantic::TypeId id) const
    {
        const auto* root = root_type_definition(id);
        return root != nullptr && root->form == TypeForm::array
            ? std::optional { root->id }
            : std::nullopt;
    }

    std::optional<semantic::TypeId> expression_array_root(
        const semantic::ExpressionId id) const
    {
        const auto expression = specialization_.find_expression(id);
        if (!expression || expression->vhdl == nullptr) {
            return std::nullopt;
        }
        if (expression->vhdl->kind == semantic::vhdl::ExpressionKind::unary
            || expression->vhdl->kind == semantic::vhdl::ExpressionKind::binary) {
            const auto subtype = operator_result_subtype(*expression->vhdl);
            const auto type = subtype ? subtype_type(*subtype) : std::nullopt;
            return type ? array_root(*type) : std::nullopt;
        }
        if (expression->vhdl->user_attribute_value) {
            const auto subtype = expression_subtype(id);
            const auto type = subtype ? subtype_type(*subtype) : std::nullopt;
            return type ? array_root(*type) : std::nullopt;
        }
        if (expression->vhdl->kind == semantic::vhdl::ExpressionKind::index
            || expression->vhdl->kind
                == semantic::vhdl::ExpressionKind::slice
            || (expression->vhdl->kind
                    == semantic::vhdl::ExpressionKind::call
                && expression->vhdl->marker
                    == support::ExpressionMarker::vhdl_member)) {
            if (const auto subtype = expression_subtype(id)) {
                const auto type = subtype_type(*subtype);
                if (type) {
                    return array_root(*type);
                }
            }
        }
        if (!expression->vhdl->nominal_type.empty()) {
            // The type the compile-time typing stored (12.5): a declared
            // type has its definition; a STANDARD or universal type (16.3)
            // has none.
            if (const auto& typed = expression->vhdl->type) {
                return typed.kind == semantic::vhdl::TypeIdentity::Kind::declared
                    ? array_root(typed.declared)
                    : std::nullopt;
            }
            // An untyped node's nominal type spelling is never looked up
            // (gate BD2 K3).
        }
        if (!expression->vhdl->referenced_name
            || !expression->vhdl->referenced_name->selected) {
            return std::nullopt;
        }
        const auto declaration = specialization_.find_declaration(
            *expression->vhdl->referenced_name->selected);
        if (!declaration || declaration->vhdl == nullptr
            || !declaration->vhdl->subtype) {
            return std::nullopt;
        }
        // An indexed name of an object denotes an element, whose type is
        // the element subtype once every dimension is selected.
        // A discrete range operand (`b(1 to 2)`) makes the name a slice,
        // which keeps the prefix's type.
        const auto slice_operand = std::ranges::any_of(
            expression->vhdl->operands,
            [&](const semantic::ExpressionId operand) {
                const auto selector = specialization_.find_expression(operand);
                return selector && selector->vhdl != nullptr
                    && ((selector->vhdl->kind
                                == semantic::vhdl::ExpressionKind::binary
                            && (selector->vhdl->range_direction != semantic::vhdl::WrittenRangeDirection::none))
                        || selector->vhdl->text.ends_with("'range")
                        || selector->vhdl->text.ends_with("'reverse_range"));
            });
        using Form = semantic::vhdl::DeclarationForm;
        const auto object
            = semantic::vhdl::is_value_object_form(declaration->vhdl->form)
            || declaration->vhdl->form == Form::alias;
        if ((expression->vhdl->kind == semantic::vhdl::ExpressionKind::index
                || (expression->vhdl->kind
                        == semantic::vhdl::ExpressionKind::call
                    && object && !declaration->vhdl->callable))
            && !expression->vhdl->operands.empty() && !slice_operand) {
            const auto selected = expression->vhdl->kind
                    == semantic::vhdl::ExpressionKind::index
                ? expression_subtype(id)
                : indexed_subtype(
                      specialized_subtype(*declaration->vhdl->subtype),
                      expression->vhdl->operands.size());
            const auto type = selected ? subtype_type(*selected)
                                       : std::nullopt;
            return type ? array_root(*type) : std::nullopt;
        }
        const auto type = subtype_type(specialized_subtype(
            *declaration->vhdl->subtype, declaration->vhdl->scope));
        return type ? array_root(*type) : std::nullopt;
    }

    // The operator Name of an operator expression (unary, binary) as 12.5
    // chose it: it selects the declared function
    // (Expression::resolved_declaration) the operator applies, or nothing
    // when it applies an implicitly declared or a STANDARD operation, which
    // have no declaration. `name` is returned unchanged for any other
    // expression; the operator symbol is then looked up by spelling.
    semantic::vhdl::Name operator_name_of(
        const semantic::vhdl::Expression& expression,
        const semantic::vhdl::Name& name) const
    {
        if (expression.kind != semantic::vhdl::ExpressionKind::unary
            && expression.kind != semantic::vhdl::ExpressionKind::binary) {
            return name;
        }
        auto stored = name;
        stored.selected = expression.resolved_declaration;
        stored.overloads.clear();
        stored.analyzed = true;
        stored.selected_parts = 0;
        return stored;
    }

    // The result subtype of the function typing chose for the call or
    // operation (12.5; Expression::resolved_declaration, gate BD2 K5):
    // none for an implicitly declared operation or a node typing left
    // unmodeled. `matching_callable`: a declared function was chosen.
    std::optional<SubtypeIndication> function_result_subtype(
        const semantic::vhdl::Expression& expression,
        bool* matching_callable = nullptr) const
    {
        if (matching_callable != nullptr) {
            *matching_callable = false;
        }
        const bool operator_expression
            = expression.kind == semantic::vhdl::ExpressionKind::unary
            || expression.kind == semantic::vhdl::ExpressionKind::binary;
        if ((expression.kind != semantic::vhdl::ExpressionKind::call
                && !operator_expression)
            || expression.marker != support::ExpressionMarker::none
            || !expression.resolved_declaration) {
            return std::nullopt;
        }
        const auto declaration
            = specialization_.find_declaration(*expression.resolved_declaration);
        if (!declaration || declaration->vhdl == nullptr || !declaration->vhdl->callable
            || !declaration->vhdl->callable->function
            || !declaration->vhdl->callable->return_type) {
            return std::nullopt;
        }
        if (matching_callable != nullptr) {
            *matching_callable = true;
        }
        return specialized_subtype(*declaration->vhdl->callable->return_type);
    }

    std::optional<SubtypeIndication> operator_result_subtype(
        const semantic::vhdl::Expression& expression) const
    {
        bool matching_callable { };
        const auto result = function_result_subtype(
            expression, &matching_callable);
        if (result || matching_callable) {
            return result;
        }
        // IEEE 1076-2008 9.2.2: predefined logical array results retain
        // the array operand's type and range (the left array for two arrays).
        // An inapplicable visible overload does not remove that result type.
        // The written operator (Expression::operator_symbol, gate BD2 E7);
        // no callable of its designator matched (function_result_subtype).
        const auto operation = expression.operator_symbol;
        const bool unary_not = expression.kind
                == semantic::vhdl::ExpressionKind::unary
            && operation == support::VhdlOperator::not_
            && expression.operands.size() == 1U;
        const bool binary_logical = expression.kind
                == semantic::vhdl::ExpressionKind::binary
            && expression.operands.size() == 2U
            && support::is_logical(operation);
        if (!unary_not && !binary_logical) {
            return std::nullopt;
        }
        for (const auto operand : expression.operands) {
            const auto subtype = expression_subtype(operand);
            const auto element = subtype
                ? array_element_subtype(*subtype) : std::nullopt;
            if (!subtype || !element) {
                continue;
            }
            const auto shape = profile(*subtype);
            const auto element_type = subtype_operand_type(*element, 0U);
            if (shape.kind != ProfileKind::array
                || shape.dimensions.size() != 1U
                || element_type.kind != OperandClass::enumeration
                || (element_type.provided != semantic::CompiledVhdlProvidedType::bit
                    && element_type.provided != semantic::CompiledVhdlProvidedType::boolean)) {
                continue;
            }
            const auto array_type = subtype_operand_type(*subtype, 0U);
            const bool compatible = std::ranges::all_of(
                expression.operands, [&](const auto other) {
                    const auto other_subtype = expression_subtype(other);
                    const auto type = other_subtype
                        ? subtype_operand_type(*other_subtype, 0U)
                        : operand_type(other);
                    return !types_conflict(type, array_type)
                        || !types_conflict(type, element_type);
                });
            return compatible ? subtype : std::nullopt;
        }
        return std::nullopt;
    }

    // The subtype of the object a name denotes, by analysis's record (gate
    // BE H6): the object name analysis selected (12.3, 8.3), then each
    // stored suffix of the selected name in order, a record element by its
    // position (schema 38). Decided for every name analysis resolved; the
    // text walk below only verifies it, and answers a name analysis left
    // unresolved.
    struct KeyedNameObjectSubtype {
        bool decided { };
        std::optional<SubtypeIndication> subtype;
    };
    KeyedNameObjectSubtype keyed_name_object_subtype(
        const semantic::vhdl::Expression& value) const
    {
        if (value.kind != semantic::vhdl::ExpressionKind::name
            || !value.referenced_name || !value.referenced_name->analyzed) {
            return { value.kind != semantic::vhdl::ExpressionKind::name,
                std::nullopt };
        }
        const auto& name = *value.referenced_name;
        if (value.predefined_attribute || !name.selected) {
            return { true, std::nullopt };
        }
        // The stored object is only a prefix (`pt.method`, 8.3, 4.5.1) and
        // typing did not read the whole name as an object: no object.
        if (name.selected_parts != 0U && name.part_count == 0U) {
            return { true, std::nullopt };
        }
        auto subtype = object_declaration_subtype(*name.selected, value.scope);
        if (!subtype || name.part_count == 0U) {
            return { true, subtype };
        }
        const auto suffix_count = name.element_positions.size()
            + static_cast<std::size_t>(std::popcount(name.all_suffixes));
        std::size_t element { };
        for (std::size_t index { }; index < suffix_count && index < 64U;
             ++index) {
            // A designated object (`p.all`) is not walked here.
            if ((name.all_suffixes >> index) & 1U) {
                return { true, std::nullopt };
            }
            const auto* record = root_definition(*subtype);
            if (record == nullptr || record->form != TypeForm::record
                || element >= name.element_positions.size()
                || name.element_positions[element]
                    >= record->record_elements.size()) {
                return { true, std::nullopt };
            }
            subtype = record_member_subtype(*subtype,
                record->record_elements[name.element_positions[element++]]);
        }
        return { true, subtype };
    }

    // The subtype of a value object, alias or file declaration (6.4.2):
    // its subtype indication, or its declared type; a constant's object
    // subtype (5.3.2.2).
    std::optional<SubtypeIndication> object_declaration_subtype(
        const semantic::DeclarationId selected_object,
        const semantic::ScopeId scope) const
    {
        using Form = semantic::vhdl::DeclarationForm;
        const auto declaration = specialization_.find_declaration(
            selected_object);
        if (!declaration || declaration->vhdl == nullptr) {
            return std::nullopt;
        }
        const auto form = declaration->vhdl->form;
        if (form != Form::variable && form != Form::signal
            && form != Form::constant && form != Form::port
            && form != Form::alias && form != Form::generic_constant
            && form != Form::file) {
            return std::nullopt;
        }
        std::optional<SubtypeIndication> subtype;
        if (declaration->vhdl->subtype) {
            subtype = specialized_subtype(*declaration->vhdl->subtype);
        } else if (declaration->vhdl->declared_type) {
            const auto* definition = type_definition(
                *declaration->vhdl->declared_type);
            if (definition == nullptr) {
                return std::nullopt;
            }
            auto declared_subtype = definition->base;
            declared_subtype.type_mark.target = definition->id;
            if (declared_subtype.type_mark.spelling.empty()) {
                declared_subtype.type_mark.spelling = definition->name;
            }
            // The base's written mark denotes the base, not this type.
            declared_subtype.written_type_mark.reset();
            if (definition->declaration.valid()) {
                semantic::vhdl::set_declared_mark(declared_subtype, definition->declaration);
            }
            subtype = specialized_subtype(std::move(declared_subtype));
        }
        if (!subtype) {
            return std::nullopt;
        }
        if (form == Form::constant) {
            const auto resolver = semantic::CompiledDesignResolver {
                specialization_ };
            if (const auto object_subtype
                = resolver.effective_vhdl_constant_object_subtype(
                    selected_object, scope)) {
                subtype = *object_subtype;
            }
        }
        return subtype;
    }

    std::optional<SubtypeIndication> name_object_subtype(
        const semantic::vhdl::Expression& value) const
    {
        const auto keyed = keyed_name_object_subtype(value);
        // The keyed record decides; the text only verifies (gate BE H6
        // close-out: the text never decided over ctest, UVM and the
        // corpora).
        if (!keyed.decided) {
            return std::nullopt;
        }
        // The text oracle reads the decoded name, which loses the
        // boundaries of an extended identifier (one identifier, IEEE
        // 1076-2008 15.4.3): no oracle for a name written with one.
        const bool written_extended = value.referenced_name
            && value.referenced_name->spelling.find('\\') != std::string::npos;
        // A name analysis resolved the text search declines by design (it
        // searches only names analysis left unresolved, 12.3): its "none"
        // there is no answer to compare.
        const bool text_declines = value.referenced_name
            && value.referenced_name->analyzed;
        if (semantic::lookup_verify_enabled() && !written_extended) {
            const auto old = name_object_subtype_by_text(value);
            if (!(text_declines && !old)
                && (old.has_value() != keyed.subtype.has_value()
                    || (old && old->type_mark.target
                            != keyed.subtype->type_mark.target))) {
                std::fprintf(stderr,
                    "name_object_subtype: '%s': keyed %s, text %s\n",
                    value.text.c_str(), keyed.subtype ? "subtype" : "none",
                    old ? "subtype" : "none");
                semantic::lookup_mismatch("vhdl name_object_subtype");
            }
        }
        return keyed.subtype;
    }

    std::optional<SubtypeIndication> name_object_subtype_by_text(
        const semantic::vhdl::Expression& value) const
    {
        if (value.kind != semantic::vhdl::ExpressionKind::name
            || value.text.find('\'') != std::string::npos) {
            return std::nullopt;
        }

        using Form = semantic::vhdl::DeclarationForm;
        const semantic::CompiledDeclarationPredicate object_declaration
            = [](const semantic::CompiledDeclarationView& candidate) {
                  if (candidate.vhdl == nullptr) {
                      return false;
                  }
                  const auto form = candidate.vhdl->form;
                  return semantic::vhdl::is_value_object_form(form)
                      || form == Form::alias || form == Form::file;
              };
        const auto same_identifier = [](const std::string_view left,
                                         const std::string_view right) {
            const auto extended = [](const std::string_view name) {
                return support::is_extended_vhdl_identifier(name);
            };
            return extended(left) || extended(right)
                ? left == right
                : equal_ignoring_ascii_case(left, right);
        };
        struct NamePart {
            std::string_view spelling;
        };
        std::vector<NamePart> parts;
        const auto text = std::string_view { value.text };
        bool in_extended_identifier { };
        std::size_t begin { };
        for (std::size_t index { }; index < text.size(); ++index) {
            if (text[index] == '\\') {
                in_extended_identifier = !in_extended_identifier;
            } else if (text[index] == '.' && !in_extended_identifier) {
                parts.push_back({ text.substr(begin, index - begin) });
                begin = index + 1U;
            }
        }
        if (begin < text.size()) {
            parts.push_back({ text.substr(begin) });
        }
        if (parts.empty()) {
            return std::nullopt;
        }

        const auto resolver = semantic::CompiledDesignResolver {
            specialization_ };
        const auto resolve_object = [&](const std::string_view spelling) {
            // Name analysis stopped at the first object of the selected
            // name and stored it (12.3, 8.3), tried above: no other
            // object is denoted.
            if (value.referenced_name && value.referenced_name->analyzed) {
                return std::optional<semantic::DeclarationId> { };
            }
            // A name expression without a reference is no name: the
            // `open` actual of an association denotes no object
            // (6.5.7.1).
            if (!value.referenced_name) {
                return std::optional<semantic::DeclarationId> { };
            }
            semantic::note_vhdl_unstored_reference(
                "Validator::name_object_subtype", spelling, value.scope);
            semantic::vhdl::Name name;
            name.spelling = std::string { spelling };
            name.canonical = name.spelling;
            return resolver.resolve_vhdl(name, value.scope,
                object_declaration).unique();
        };
        auto selected_object = std::optional<semantic::DeclarationId> { };
        if (value.referenced_name && value.referenced_name->selected) {
            const auto selected = *value.referenced_name->selected;
            const auto declaration = specialization_.find_declaration(selected);
            if (declaration && object_declaration(*declaration)) {
                selected_object = selected;
            }
        }
        if (!selected_object && parts.size() == 1U) {
            selected_object = value.referenced_name
                ? resolver.resolve_vhdl(*value.referenced_name,
                      value.scope, object_declaration).unique()
                : resolve_object(parts.front().spelling);
        }
        if (!selected_object && parts.size() > 1U) {
            // Resolve the declaration prefix before interpreting later
            // components as record elements. Prefer an explicit package
            // prefix when it names a compiled package; otherwise use the
            // first component as the selected object.
            std::optional<std::size_t> prefix_size;
            if (parts.size() >= 3U) {
                // BD2 E1 R1b: packages by name (units_named), then the exact
                // identifier rule.
                const auto package = semantic::checked_find(
                    "vhdl_hir_type_validation.cpp:selected object prefix: "
                    "library.package",
                    [&] {
                        return std::ranges::any_of(
                            units_named(parts[1].spelling),
                            [&](const std::uint32_t position) {
                                const auto& unit = unit_at(position);
                                return unit.kind
                                        == semantic::vhdl::UnitKind::package
                                    && unit.primary_name.empty()
                                    && same_identifier(unit.library,
                                        parts[0].spelling)
                                    && same_identifier(unit.name,
                                        parts[1].spelling);
                            });
                    },
                    [&] {
                        const auto& units
                            = specialization_.design().vhdl_units();
                        return std::ranges::any_of(
                            units, [&](const semantic::vhdl::Unit& unit) {
                                return unit.kind
                                        == semantic::vhdl::UnitKind::package
                                    && unit.primary_name.empty()
                                    && same_identifier(unit.library,
                                        parts[0].spelling)
                                    && same_identifier(unit.name,
                                        parts[1].spelling);
                            });
                    });
                if (package) {
                    prefix_size = 3U;
                }
            }
            if (!prefix_size && parts.size() >= 2U) {
                const auto package = semantic::checked_find(
                    "vhdl_hir_type_validation.cpp:selected object prefix: "
                    "package",
                    [&] {
                        return std::ranges::any_of(
                            units_named(parts[0].spelling),
                            [&](const std::uint32_t position) {
                                const auto& unit = unit_at(position);
                                return unit.kind
                                        == semantic::vhdl::UnitKind::package
                                    && unit.primary_name.empty()
                                    && same_identifier(unit.name,
                                        parts[0].spelling);
                            });
                    },
                    [&] {
                        const auto& units
                            = specialization_.design().vhdl_units();
                        return std::ranges::any_of(
                            units, [&](const semantic::vhdl::Unit& unit) {
                                return unit.kind
                                        == semantic::vhdl::UnitKind::package
                                    && unit.primary_name.empty()
                                    && same_identifier(unit.name,
                                        parts[0].spelling);
                            });
                    });
                if (package) {
                    prefix_size = 2U;
                }
            }
            if (!prefix_size) {
                prefix_size = 1U;
            }
            std::string prefix;
            for (std::size_t index { }; index < *prefix_size; ++index) {
                if (!prefix.empty()) {
                    prefix.push_back('.');
                }
                prefix.append(parts[index].spelling.data(),
                    parts[index].spelling.size());
            }
            selected_object = resolve_object(prefix);
        }
        if (!selected_object) {
            return std::nullopt;
        }
        const auto declaration = specialization_.find_declaration(
            *selected_object);
        if (!declaration || declaration->vhdl == nullptr) {
            return std::nullopt;
        }
        const auto form = declaration->vhdl->form;
        if (form != Form::variable && form != Form::signal
            && form != Form::constant && form != Form::port
            && form != Form::alias && form != Form::generic_constant
            && form != Form::file) {
            return std::nullopt;
        }

        std::optional<SubtypeIndication> subtype;
        if (declaration->vhdl->subtype) {
            subtype = specialized_subtype(*declaration->vhdl->subtype);
        } else if (declaration->vhdl->declared_type) {
            const auto* definition = type_definition(
                *declaration->vhdl->declared_type);
            if (definition == nullptr) {
                return std::nullopt;
            }
            auto declared_subtype = definition->base;
            declared_subtype.type_mark.target = definition->id;
            if (declared_subtype.type_mark.spelling.empty()) {
                declared_subtype.type_mark.spelling = definition->name;
            }
            // The base's written mark denotes the base, not this type.
            declared_subtype.written_type_mark.reset();
            if (definition->declaration.valid()) {
                semantic::vhdl::set_declared_mark(declared_subtype, definition->declaration);
            }
            subtype = specialized_subtype(std::move(declared_subtype));
        }
        if (!subtype) {
            return std::nullopt;
        }
        if (form == Form::constant) {
            if (const auto object_subtype
                = resolver.effective_vhdl_constant_object_subtype(
                    *selected_object, value.scope)) {
                subtype = *object_subtype;
            }
        }

        // A package-qualified object is rooted at its package member. Keep
        // the declaration identity authoritative when names repeat.
        std::optional<std::string_view> package_name;
        std::optional<std::string_view> package_library;
        const auto scope_id = declaration->vhdl->scope;
        if (const auto* unit
            = specialization_.design().vhdl_scope_unit(scope_id);
            unit != nullptr && unit->kind == semantic::vhdl::UnitKind::package
            && scope_id == unit->scope) {
            package_name = unit->name;
            package_library = unit->library;
        }

        std::optional<std::size_t> object_component;
        if (package_name) {
            if (parts.size() >= 3U && package_library
                && same_identifier(parts[0].spelling, *package_library)
                && same_identifier(parts[1].spelling, *package_name)
                && same_identifier(parts[2].spelling,
                    declaration->vhdl->name)) {
                object_component = 2U;
            } else if (parts.size() >= 2U
                && same_identifier(parts[0].spelling, *package_name)
                && same_identifier(parts[1].spelling,
                    declaration->vhdl->name)) {
                object_component = 1U;
            }
        }
        if (!object_component
            && same_identifier(parts.front().spelling,
                declaration->vhdl->name)) {
            // A use-visible package member and a local object both begin at
            // the first component when they are unqualified.
            object_component = 0U;
        }
        if (!object_component) {
            return std::nullopt;
        }

        // The element suffixes as written (Name::spelling keeps an extended
        // identifier's backslashes; the text decodes it), each naming the
        // element of its lexical identity (8.3, 15.4.3).
        const auto written = value.referenced_name
            ? support::split_vhdl_selected_name(value.referenced_name->spelling)
            : std::vector<std::string_view> { };
        for (std::size_t index = *object_component + 1U;
             index < parts.size(); ++index) {
            const auto* record = root_definition(*subtype);
            if (record == nullptr || record->form != TypeForm::record) {
                return std::nullopt;
            }
            const auto* const member = record_elements_.find(*record,
                written.size() == parts.size() ? written[index]
                                               : parts[index].spelling);
            if (member == nullptr) {
                return std::nullopt;
            }
            subtype = record_member_subtype(*subtype, *member);
        }
        return subtype;
    }

    std::optional<SubtypeIndication> expression_subtype(
        const semantic::ExpressionId id) const
    {
        const auto expression = specialization_.find_expression(id);
        if (!expression || expression->vhdl == nullptr) {
            return std::nullopt;
        }
        const auto& value = *expression->vhdl;
        if (value.kind == semantic::vhdl::ExpressionKind::unary
            || value.kind == semantic::vhdl::ExpressionKind::binary) {
            // A retained operator selection may only be a visible candidate.
            // Its result subtype is usable after matching the operand types.
            // Each operator is typed once: overload matching types its
            // operands, and a nested operator chain would otherwise retype
            // every operand once per visible overload at each level.
            if (const auto found = operator_result_subtypes_.find(id.value());
                found != operator_result_subtypes_.end()) {
                return found->second;
            }
            auto result = operator_result_subtype(value);
            operator_result_subtypes_.emplace(id.value(), result);
            return result;
        }
        if (value.kind == semantic::vhdl::ExpressionKind::call) {
            if (const auto result = function_result_subtype(value)) {
                return result;
            }
            if (const auto selection = array_selection(id);
                selection && !selection->slice_result) {
                return selection_result_subtype(*selection);
            }
            if (value.marker == support::ExpressionMarker::vhdl_qualified
                && value.operands.size() == 1U) {
                const auto mark = std::string_view { value.marker_argument };
                if (mark.empty()) {
                    return std::nullopt;
                }
                return specialized_subtype(value.qualified_type_mark
                        ? mark_subtype(*value.qualified_type_mark, mark, value.scope)
                        : mark_subtype(mark, value.scope));
            }
        }
        if (value.referenced_name) {
            const semantic::CompiledDeclarationPredicate typed_declaration
                = [](const semantic::CompiledDeclarationView& candidate) {
                      if (candidate.vhdl == nullptr) {
                          return false;
                      }
                      using Form = semantic::vhdl::DeclarationForm;
                      const auto form = candidate.vhdl->form;
                      // Enumeration literals carry their exact declared enum type.
                      // Object-only name recovery below does not cover these values.
                      return form == Form::type
                          || form == Form::subtype
                          || form == Form::generic_type
                          || form == Form::enumeration_literal;
                  };
            const auto selected
                = semantic::CompiledDesignResolver { specialization_ }
                      .resolve_expression_name(
                          id, typed_declaration, true)
                      .unique();
            const auto declaration = selected
                ? specialization_.find_declaration(*selected)
                : std::nullopt;
            if (declaration && declaration->vhdl != nullptr) {
                SubtypeIndication subtype;
                if (declaration->vhdl->subtype) {
                    subtype = *declaration->vhdl->subtype;
                }
                if (declaration->vhdl->declared_type) {
                    subtype.type_mark.target
                        = *declaration->vhdl->declared_type;
                    subtype.type_mark.spelling
                        = declaration->vhdl->name;
                    // A copied indication's written mark denotes the
                    // copied subtype, not the declared type (12.3).
                    subtype.written_type_mark.reset();
                    semantic::vhdl::set_declared_mark(subtype, *selected);
                }
                return specialized_subtype(std::move(subtype));
            }
        }
        if (value.kind == semantic::vhdl::ExpressionKind::name) {
            if (const auto subtype = name_object_subtype(value)) {
                return subtype;
            }
        }
        if (value.kind == semantic::vhdl::ExpressionKind::call
            && value.marker == support::ExpressionMarker::vhdl_member
            && value.operands.size() == 1U) {
            const auto prefix = expression_subtype(value.operands.front());
            const auto* record = prefix ? root_definition(*prefix) : nullptr;
            if (record != nullptr && record->form == TypeForm::record) {
                // The suffix in its lexical form (15.4.3).
                if (const auto* const member = record_elements_.find(
                        *record, std::string_view { value.marker_argument })) {
                    return record_member_subtype(*prefix, *member);
                }
            }
        }
        if (!value.nominal_type.empty()) {
            auto subtype = mark_subtype(
                value.nominal_type, value.scope, value.builtin_nominal,
                value.type, value.resolved_standard);
            return specialized_subtype(std::move(subtype));
        }
        if (value.kind != semantic::vhdl::ExpressionKind::name) {
            // The object the reference selected (a selected name's prefix
            // is not resolved again here by its text: gate BE H6 close-out).
            auto selected_object = value.referenced_name
                ? value.referenced_name->selected
                : std::nullopt;
            if (selected_object) {
                const auto declaration = specialization_.find_declaration(
                    *selected_object);
                if (declaration && declaration->vhdl != nullptr
                    && declaration->vhdl->subtype) {
                    auto subtype = specialized_subtype(
                        *declaration->vhdl->subtype);
                    using Form = semantic::vhdl::DeclarationForm;
                    const auto form = declaration->vhdl->form;
                    if (form == Form::constant) {
                        if (const auto object_subtype
                            = semantic::CompiledDesignResolver {
                                  specialization_
                              }.effective_vhdl_constant_object_subtype(
                                  *selected_object, value.scope)) {
                            subtype = *object_subtype;
                        }
                    }
                    const auto object
                        = semantic::vhdl::is_value_object_form(form)
                        || form == Form::alias;
                    // An element selected from the object (`v.f`) is the
                    // member form's (vhdl_member marker, above); its text is
                    // not walked here (gate BE H6 close-out: never reached).
                    if (!object
                        || value.text.find('.') == std::string::npos) {
                        return subtype;
                    }
                    return std::nullopt;
                }
                if (declaration && declaration->vhdl != nullptr
                    && declaration->vhdl->declared_type) {
                    const auto* definition = type_definition(
                        *declaration->vhdl->declared_type);
                    if (definition != nullptr) {
                        auto subtype = definition->base;
                        subtype.type_mark.target = definition->id;
                        if (subtype.type_mark.spelling.empty()) {
                            subtype.type_mark.spelling = definition->name;
                        }
                        // The base's written mark denotes the base.
                        subtype.written_type_mark.reset();
                        if (definition->declaration.valid()) {
                            semantic::vhdl::set_declared_mark(
                                subtype, definition->declaration);
                        }
                        return specialized_subtype(std::move(subtype));
                    }
                }
            }
        }
        if ((value.kind == semantic::vhdl::ExpressionKind::index
                || value.kind
                    == semantic::vhdl::ExpressionKind::slice)
            && !value.operands.empty()) {
            if (value.kind == semantic::vhdl::ExpressionKind::index) {
                if (const auto selection = array_selection(id); selection) {
                    if (!selection->slice_result) {
                        return selection_result_subtype(*selection);
                    }
                    if (!selection->invalid_index_group
                        && selection->selectors.size() == 1U) {
                        const auto selector = specialization_.find_expression(
                            selection->selectors.front());
                        if (selector && selector->vhdl != nullptr
                            && selector->vhdl->kind
                                == semantic::vhdl::ExpressionKind::call
                            && (selector->vhdl->text == "'range"
                                || selector->vhdl->text
                                    == "'reverse_range")) {
                            // A range attribute used as the sole index is a
                            // slice value of the selected array's subtype.
                            // Keep the composite type instead of consuming
                            // the dimension as an element index.
                            return selection->subtype;
                        }
                    }
                }
            }
            const auto base = expression_subtype(value.operands.front());
            if (!base) {
                return std::nullopt;
            }
            if (value.kind == semantic::vhdl::ExpressionKind::slice) {
                if (value.operands.size() != 3U
                    || (value.range_direction == semantic::vhdl::WrittenRangeDirection::none)) {
                    return base;
                }
                // A slice keeps the array type but has its own index range.
                // In particular, its width is not the width of the prefix.
                auto sliced = *base;
                semantic::vhdl::RangeConstraint range;
                range.kind = semantic::vhdl::RangeKind::array_index;
                range.left_expression = value.operands[1];
                range.right_expression = value.operands[2];
                range.descending = value.range_direction == semantic::vhdl::WrittenRangeDirection::downto;
                range.source = value.source;
                if (sliced.constraints.empty()) {
                    sliced.constraints.push_back(range);
                } else {
                    sliced.constraints.front() = range;
                }
                sliced.executable_width.reset();
                sliced.unconstrained = false;
                return specialized_subtype(std::move(sliced));
            }
            return indexed_subtype(*base, value.operands.size() - 1U);
        }
        return std::nullopt;
    }

    // The subtype denoted by indexing `selectors` dimensions of an array
    // subtype: the remaining dimensions, or the element subtype once every
    // dimension is selected (IEEE 1076-2008 8.4).
    std::optional<SubtypeIndication> indexed_subtype(
        const SubtypeIndication& base, const std::size_t selectors) const
    {
        const auto type = subtype_type(base);
        const auto root = type ? array_root(*type) : std::nullopt;
        const auto* definition = root ? type_definition(*root) : nullptr;
        const auto dimensions = definition != nullptr
            ? definition->array_dimensions.size()
            : base.constraints.size();
        if (selectors < dimensions && selectors != 0U) {
            auto reduced = base;
            const auto erased = std::min(selectors, reduced.constraints.size());
            reduced.constraints.erase(reduced.constraints.begin(),
                reduced.constraints.begin()
                    + static_cast<std::ptrdiff_t>(erased));
            reduced.executable_width.reset();
            reduced.unconstrained = false;
            return specialized_subtype(std::move(reduced));
        }
        return array_element_subtype(base);
    }

    std::optional<TypeProfile> expression_profile(
        const semantic::ExpressionId id) const
    {
        const auto expression = specialization_.find_expression(id);
        if (!expression || expression->vhdl == nullptr) {
            return std::nullopt;
        }
        if (expression->vhdl->kind
            == semantic::vhdl::ExpressionKind::integer_literal) {
            return TypeProfile { ProfileKind::integer, std::nullopt,
                std::nullopt, { }, false };
        }
        if (const auto subtype = expression_subtype(id)) {
            return profile(*subtype, expression->vhdl->scope);
        }
        return std::nullopt;
    }

    enum class OperandClass : std::uint8_t {
        unknown,
        integer,
        floating,
        physical,
        enumeration,
        array,
        record,
        access,
        null,
        other,
    };

    // Scalar types are the enumeration, integer, physical and floating
    // types; integer, physical and floating types are the numeric types
    // (IEEE 1076-2008 5.2.1).
    static constexpr bool known_class(const OperandClass kind) noexcept
    {
        return kind != OperandClass::unknown;
    }
    static constexpr bool integer_or_floating_class(
        const OperandClass kind) noexcept
    {
        return kind == OperandClass::integer || kind == OperandClass::floating;
    }
    static constexpr bool numeric_class(const OperandClass kind) noexcept
    {
        return integer_or_floating_class(kind)
            || kind == OperandClass::physical;
    }
    static constexpr bool scalar_class(const OperandClass kind) noexcept
    {
        return numeric_class(kind) || kind == OperandClass::enumeration;
    }

    struct OperandType {
        OperandClass kind { OperandClass::unknown };
        // Root type identity; empty for universal literals and unknown roots.
        // `#<id>` names a retained type definition, a plain name a
        // predefined type without one.
        std::string root;
        // The type of a string literal, which only its context decides: it
        // has no root, but conflicts with any other root.
        bool literal { };
        // The compiler-provided root type (16.3, 16.7, 16.8) the root
        // names, from the provided type stored for the mark (or the typed
        // fact: BOOLEAN of a relation, CHARACTER of a control literal);
        // none for a design type and an unknown root. The operand rules
        // decide by it, never by the root's text.
        semantic::CompiledVhdlProvidedType provided {
            semantic::CompiledVhdlProvidedType::none
        };
    };

    // Two roots denote different types. Predefined types are named, types
    // declared in the design are definition identities.
    static bool roots_conflict(const std::string& left, const std::string& right)
    {
        return !left.empty() && !right.empty() && left != right;
    }

    // Two operand types differ: different classes or conflicting roots.
    static bool types_conflict(const OperandType& left, const OperandType& right)
    {
        if (left.literal != right.literal
            && !(left.literal ? right.root : left.root).empty()) {
            return true;
        }
        return left.kind != right.kind || roots_conflict(left.root, right.root);
    }

    // The type declared by the nearest `type` declaration on a subtype's
    // chain: `type x1 is range 1.0 to 9.0` is kept as a subtype of REAL.
    std::optional<std::string> declared_scalar_root(const SubtypeIndication& subtype) const
    {
        const auto root_for_type = [&](std::optional<semantic::TypeId> type)
            -> std::optional<std::string> {
            std::unordered_set<std::uint32_t> visiting;
            while (type && visiting.insert(type->value()).second) {
                const auto* definition = type_definition(*type);
                if (definition == nullptr) {
                    return std::nullopt;
                }
                const auto declaration = specialization_.find_declaration(
                    definition->declaration);
                const auto& semantic_types =
                    specialization_.design().semantics.types();
                // An integer or floating type definition is retained as a
                // subtype of INTEGER or REAL but recorded as a type declaration.
                const bool scalar_type_definition =
                    type->value() < semantic_types.size()
                    && semantic_types[type->value()].id == *type
                    && semantic_types[type->value()].kind
                        == semantic::TypeKind::declaration;
                if (declaration && declaration->vhdl != nullptr
                    && (declaration->vhdl->form
                            == semantic::vhdl::DeclarationForm::type
                        || scalar_type_definition)) {
                    return library_type(*definition)
                        ? std::nullopt
                        : std::optional {
                              "#" + std::to_string(definition->id.value()) };
                }
                if (definition->form != TypeForm::subtype
                    && definition->form != TypeForm::alias) {
                    return std::nullopt;
                }
                type = subtype_type(definition->base);
            }
            return std::nullopt;
        };
        // Preserve a retained source type declaration before resolving a
        // generic actual or reducing a named type to its predefined base.
        if (const auto source_root = root_for_type(subtype_type(subtype))) {
            return source_root;
        }
        return root_for_type(subtype_type(specialized_subtype(subtype)));
    }

    // The operand class of a compiler-provided type (IEEE 1076-2019 16.3,
    // 16.4, 16.7, 16.8); unknown for none and for the types of the fixed-
    // and floating-point packages, which classify by their retained
    // declarations.
    static OperandClass builtin_operand_class(
        const semantic::CompiledVhdlProvidedType type)
    {
        using Provided = semantic::CompiledVhdlProvidedType;
        switch (type) {
        case Provided::integer:
        case Provided::natural:
        case Provided::positive:
            return OperandClass::integer;
        case Provided::real:
            return OperandClass::floating;
        case Provided::time:
        case Provided::delay_length:
            return OperandClass::physical;
        case Provided::boolean:
        case Provided::bit:
        case Provided::character:
        case Provided::severity_level:
        case Provided::file_open_kind:
        case Provided::file_open_status:
        case Provided::range_direction:
        case Provided::std_ulogic:
        case Provided::std_logic:
            return OperandClass::enumeration;
        case Provided::string:
        case Provided::bit_vector:
        case Provided::boolean_vector:
        case Provided::integer_vector:
        case Provided::real_vector:
        case Provided::time_vector:
        case Provided::std_ulogic_vector:
        case Provided::std_logic_vector:
        case Provided::numeric_std_unsigned:
        case Provided::numeric_std_signed:
        case Provided::numeric_bit_unsigned:
        case Provided::numeric_bit_signed:
        case Provided::std_logic_arith_unsigned:
        case Provided::std_logic_arith_signed:
            return OperandClass::array;
        // STD.TEXTIO's TEXT is a file type and LINE an access type.
        case Provided::textio_text:
            return OperandClass::other;
        case Provided::textio_line:
            return OperandClass::access;
        default:
            return OperandClass::unknown;
        }
    }

    // The root type a compiler-provided type or subtype belongs to, named
    // as the operand checks compare roots.
    static std::string builtin_root(
        const semantic::CompiledVhdlProvidedType type)
    {
        using Provided = semantic::CompiledVhdlProvidedType;
        switch (type) {
        case Provided::natural:
        case Provided::positive:
            return "integer";
        case Provided::delay_length:
            return "time";
        case Provided::std_logic:
            // STD_LOGIC is a subtype of STD_ULOGIC (one root).
            return std::string { semantic::vhdl_provided_type_name(
                Provided::std_ulogic) };
        // Each package's UNSIGNED and SIGNED are distinct types (IEEE
        // 1076-2019 16.8.5.1; Synopsys STD_LOGIC_ARITH declares its own), so
        // an operation mixing two packages' types is a type error (9.2);
        // the roots are those of the retained declarations.
        // The root is the provided type's own number: distinct per package.
        case Provided::numeric_std_unsigned:
        case Provided::numeric_bit_unsigned:
        case Provided::std_logic_arith_unsigned:
        case Provided::numeric_std_signed:
        case Provided::numeric_bit_signed:
        case Provided::std_logic_arith_signed:
            return "provided:" + std::to_string(static_cast<unsigned>(type));
        case Provided::textio_line:
            return "line";
        case Provided::textio_text:
            return "text";
        default:
            return std::string {
                semantic::vhdl_provided_type_name(type) };
        }
    }

    // The provided root type of a provided type or subtype (16.3: INTEGER
    // of NATURAL and POSITIVE, TIME of DELAY_LENGTH; 16.7: STD_ULOGIC of
    // STD_LOGIC), the one builtin_root names.
    static semantic::CompiledVhdlProvidedType builtin_root_type(
        const semantic::CompiledVhdlProvidedType type)
    {
        using Provided = semantic::CompiledVhdlProvidedType;
        switch (type) {
        case Provided::natural:
        case Provided::positive:
            return Provided::integer;
        case Provided::delay_length:
            return Provided::time;
        case Provided::std_logic:
            return Provided::std_ulogic;
        default:
            return type;
        }
    }

    // The operand type of a provided type or subtype of class `kind`.
    static OperandType builtin_operand_type(const OperandClass kind,
        const semantic::CompiledVhdlProvidedType type)
    {
        return { kind, builtin_root(type), false, builtin_root_type(type) };
    }

    OperandType subtype_operand_type(
        const SubtypeIndication& subtype, const std::size_t depth) const
    {
        auto result = subtype_operand_class(subtype, depth);
        if (scalar_class(result.kind)) {
            if (const auto declared = declared_scalar_root(subtype)) {
                result.root = *declared;
                result.provided = semantic::CompiledVhdlProvidedType::none;
            }
        }
        return result;
    }

    OperandType subtype_operand_class(
        const SubtypeIndication& subtype, const std::size_t depth) const
    {
        const auto* definition = root_definition(subtype);
        if (definition == nullptr) {
            // The chain may end at a predefined type without a retained
            // definition (`subtype r is real range ...`).
            // The resolution pass stamped which provided type each mark
            // denotes where it is written; a source subtype's own name is
            // never consulted, so a local integer subtype named LINE does not
            // inherit STD.TEXTIO.LINE's access classification.
            const semantic::CompiledDesignResolver resolver { specialization_ };
            auto provided = subtype.provided_type;
            auto type = subtype_type(subtype);
            std::unordered_set<std::uint32_t> visiting;
            while (type && visiting.insert(type->value()).second) {
                const auto* link = type_definition(*type);
                if (link == nullptr) {
                    break;
                }
                if (link->form != TypeForm::subtype
                    && link->form != TypeForm::alias) {
                    provided = resolver.vhdl_provided_type_of(link->id);
                    break;
                }
                if (!link->base.type_mark.spelling.empty()) {
                    provided = link->base.provided_type;
                }
                type = subtype_type(link->base);
            }
            const auto kind = builtin_operand_class(provided);
            return kind == OperandClass::unknown
                ? OperandType { kind, std::string { } }
                : builtin_operand_type(kind, provided);
        }
        if (library_type(*definition)) {
            const auto provided = semantic::CompiledDesignResolver {
                specialization_ }.vhdl_provided_type_of(definition->id);
            const auto named = builtin_operand_class(provided);
            if (named != OperandClass::unknown) {
                return builtin_operand_type(named, provided);
            }
        }
        auto root = "#" + std::to_string(definition->id.value());
        if (library_type(*definition)) {
            root = "@" + root;
        }
        switch (definition->form) {
        case TypeForm::enumeration:
            return { OperandClass::enumeration, root };
        case TypeForm::array:
            return { OperandClass::array, root };
        case TypeForm::record:
            return { OperandClass::record, root };
        case TypeForm::access:
            return { OperandClass::access, root };
        case TypeForm::physical:
            return { OperandClass::physical, root };
        case TypeForm::file:
        case TypeForm::protected_type:
        case TypeForm::protected_body:
            return { OperandClass::other, root };
        case TypeForm::scalar: {
            if (!definition->scalar_range) {
                return { };
            }
            const auto bound_class = [&](const std::optional<semantic::ExpressionId> id) {
                return id ? support::with_stack([&] { return operand_type(*id, depth + 1U); }).kind : OperandClass::unknown;
            };
            const auto left = bound_class(definition->scalar_range->left_expression);
            const auto right = bound_class(definition->scalar_range->right_expression);
            if (left == OperandClass::floating || right == OperandClass::floating) {
                return { OperandClass::floating, root };
            }
            if (left == OperandClass::integer || right == OperandClass::integer
                || (definition->scalar_range->left && definition->scalar_range->right
                    && !definition->scalar_range->left_expression
                    && !definition->scalar_range->right_expression)) {
                return { OperandClass::integer, root };
            }
            return { };
        }
        default:
            return { };
        }
    }

    OperandType operand_type(
        const semantic::ExpressionId id, const std::size_t depth = 0U) const
    {
        const auto expression = specialization_.find_expression(id);
        if (!expression || expression->vhdl == nullptr) {
            return { };
        }
        const auto& value = *expression->vhdl;
        using Kind = semantic::vhdl::ExpressionKind;
        switch (value.kind) {
        case Kind::integer_literal:
            if (!value.nominal_type.empty()) {
                break;
            }
            return { OperandClass::integer, { } };
        case Kind::real_literal:
            if (!value.nominal_type.empty()) {
                break;
            }
            return { OperandClass::floating, { } };
        case Kind::boolean_literal:
            return builtin_operand_type(OperandClass::enumeration,
                semantic::CompiledVhdlProvidedType::boolean);
        case Kind::string_literal:
            return { OperandClass::array, { }, true };
        case Kind::logic_literal:
            if (value.text.starts_with('\'')) {
                return { OperandClass::enumeration, { } };
            }
            return { };
        case Kind::call:
            if (value.marker == support::ExpressionMarker::vhdl_null) {
                return { OperandClass::null, { } };
            }
            if (value.marker
                == support::ExpressionMarker::vhdl_new || value.marker == support::ExpressionMarker::vhdl_new_qualified) {
                return { OperandClass::access, { } };
            }
            // `10 ns`: a physical literal of the type declaring the unit.
            if (value.marker == support::ExpressionMarker::vhdl_physical) {
                return { OperandClass::physical, { } };
            }
            // T'(e) has the type of its type mark (9.3.5).
            if (value.marker == support::ExpressionMarker::vhdl_qualified
                && value.operands.size() == 1U) {
                const auto mark = std::string_view { value.marker_argument };
                const auto subtype = value.qualified_type_mark
                    ? mark_subtype(*value.qualified_type_mark, mark, value.scope)
                    : mark_subtype(mark, value.scope);
                return support::with_stack([&] { return subtype_operand_type(subtype, depth + 1U); });
            }
            // T'LEFT, T'RIGHT, T'LOW and T'HIGH of a scalar type mark have
            // the type of T (IEEE 1076-1993 14.1).
            if ((semantic::vhdl::is_scalar_bound_attribute(value.text))
                && value.operands.size() == 1U) {
                const auto prefix = specialization_.find_expression(
                    value.operands.front());
                if (prefix && prefix->vhdl != nullptr
                    && prefix->vhdl->kind == Kind::name) {
                    const auto stored = prefix->vhdl->referenced_name
                        ? stored_mark_type(*prefix->vhdl->referenced_name, value.scope)
                        : std::nullopt;
                    if (const auto type = stored
                            ? *stored
                            : std::optional<semantic::TypeId> { }) {
                        SubtypeIndication subtype;
                        subtype.type_mark.spelling = prefix->vhdl->text;
                        subtype.type_mark.target = *type;
                        const auto result
                            = support::with_stack([&] { return subtype_operand_type(subtype, depth + 1U); });
                        if (result.kind == OperandClass::enumeration
                            || result.kind == OperandClass::integer
                            || result.kind == OperandClass::physical
                            || result.kind == OperandClass::floating) {
                            return result;
                        }
                    }
                }
            }
            return { };
        case Kind::unary:
            if (value.operands.size() == 1U
                && (support::is_sign(value.operator_symbol)
                    || value.operator_symbol == support::VhdlOperator::abs)
                && predefined_operator(value)) {
                const auto operand = support::with_stack([&] { return operand_type(value.operands.front(), depth + 1U); });
                if (operand.kind == OperandClass::integer
                    || operand.kind == OperandClass::floating
                    || operand.kind == OperandClass::physical) {
                    return operand;
                }
            }
            return { };
        case Kind::binary: {
            if (value.operands.size() != 2U || !predefined_operator(value)) {
                return { };
            }
            const auto left = support::with_stack([&] { return operand_type(value.operands[0], depth + 1U); });
            const auto right = support::with_stack([&] { return operand_type(value.operands[1], depth + 1U); });
            const auto same = [&]() -> OperandType {
                if (types_conflict(left, right)) {
                    return { };
                }
                return { left.kind, left.root.empty() ? right.root : left.root,
                    left.literal || right.literal };
            };
            using Op = support::VhdlOperator;
            const auto operation = value.operator_symbol;
            if (support::is_sign(operation) || operation == Op::mod
                || operation == Op::rem) {
                return numeric_class(left.kind)
                    ? same()
                    : OperandType { };
            }
            if (operation == Op::times || operation == Op::divide) {
                if (integer_or_floating_class(left.kind)
                    && integer_or_floating_class(right.kind)) {
                    return same();
                }
                if (left.kind == OperandClass::physical
                    && integer_or_floating_class(right.kind)) {
                    return left;
                }
                if (operation == Op::times && right.kind == OperandClass::physical
                    && integer_or_floating_class(left.kind)) {
                    return right;
                }
                if (operation == Op::divide && left.kind == OperandClass::physical
                    && right.kind == OperandClass::physical) {
                    return { OperandClass::integer, { } };
                }
                return { };
            }
            // IEEE.MATH_REAL's "**"(INTEGER, REAL) is REAL (IEEE 1076.2).
            if (operation == Op::power && left.kind == OperandClass::integer
                && right.kind == OperandClass::floating) {
                return right;
            }
            if (operation == Op::power && integer_or_floating_class(left.kind)) {
                return left;
            }
            return { };
        }
        case Kind::name:
        case Kind::index:
        case Kind::slice:
            if (value.text.find('\'') != std::string::npos) {
                return { };
            }
            // `q(1 to 8)` may be retained as an index whose argument is a
            // range: a slice, not an element.
            if (value.kind == Kind::index
                && std::ranges::any_of(value.operands, [&](const semantic::ExpressionId id) {
                       const auto operand = specialization_.find_expression(id);
                       return operand && operand->vhdl != nullptr
                           && operand->vhdl->kind == Kind::binary
                           && (operand->vhdl->range_direction != semantic::vhdl::WrittenRangeDirection::none);
                   })) {
                return { };
            }
            // An enumeration literal the design's context-typed resolution
            // selected has the type declaring it (IEEE 1076-2008 9.3.2).
            if (value.kind == Kind::name && value.resolved_declaration) {
                const auto declaration = specialization_.find_declaration(
                    *value.resolved_declaration);
                if (declaration && declaration->vhdl != nullptr
                    && declaration->vhdl->form
                        == semantic::vhdl::DeclarationForm::enumeration_literal) {
                    const auto owners = specialization_
                        .vhdl_enumeration_literals_declared_by(
                            *value.resolved_declaration);
                    if (!owners.empty()) {
                        // Marked as a library type the way a declared
                        // object's type is, so the two compare.
                        const auto type = owners.front().type->id;
                        auto root = "#" + std::to_string(type.value());
                        if (const auto* definition = type_definition(type);
                            definition != nullptr && library_type(*definition)) {
                            root = "@" + root;
                        }
                        return { OperandClass::enumeration, root };
                    }
                }
            }
            // A CHARACTER control literal (NUL, ESC, ...) of STD.STANDARD,
            // which is not retained as a declaration.
            if (value.kind == Kind::name
                && (!value.referenced_name
                    || !value.referenced_name->selected)
                && vhdl_character_control_literal(value.text)) {
                return builtin_operand_type(OperandClass::enumeration,
                    semantic::CompiledVhdlProvidedType::character);
            }
            // A loop parameter is retained as an INTEGER constant without a
            // value, whatever its discrete range's type.
            if (value.kind == Kind::name && value.referenced_name
                && value.referenced_name->selected) {
                const auto declaration = specialization_.find_declaration(
                    *value.referenced_name->selected);
                if (declaration && declaration->vhdl != nullptr
                    && declaration->vhdl->form
                        == semantic::vhdl::DeclarationForm::constant
                    && !declaration->vhdl->initializer) {
                    return { };
                }
            }
            break;
        default:
            return { };
        }
        // A selected object hides a type of the same name (`a` formal and
        // type `A`); use the object's subtype.
        if (value.kind == Kind::name && value.referenced_name
            && value.referenced_name->selected
            && value.text.find('.') == std::string::npos) {
            const auto declaration = specialization_.find_declaration(
                *value.referenced_name->selected);
            if (declaration && declaration->vhdl != nullptr
                && declaration->vhdl->subtype
                && semantic::vhdl::is_value_object_form(
                    declaration->vhdl->form)) {
                const auto& declared_subtype = *declaration->vhdl->subtype;
                auto result = subtype_operand_type(
                    specialized_subtype(declared_subtype), depth);
                // Effective subtype resolution may reduce a named integer
                // type to INTEGER while retaining its bounds. Keep the
                // declaration's exact scalar type identity for nominal
                // comparisons such as array-index and slice-bound checks.
                // Predefined INTEGER and transparent INTEGER subtypes have
                // no declared scalar root and keep the effective result.
                if (result.kind == OperandClass::integer) {
                    if (const auto root = declared_scalar_root(declared_subtype)) {
                        result.root = *root;
                        result.provided
                            = semantic::CompiledVhdlProvidedType::none;
                    }
                }
                return result;
            }
        }
        const auto subtype = expression_subtype(id);
        if (!subtype) {
            return { };
        }
        return subtype_operand_type(*subtype, depth);
    }

    // A type declared in a compiler-served package (the units of STD and
    // IEEE fsim supplies, 16; Unit::standard_package_form), whose arithmetic
    // may be provided natively.
    bool library_type(const TypeDefinition& definition) const
    {
        const auto declaration = specialization_.find_declaration(definition.declaration);
        if (!declaration || declaration->vhdl == nullptr) {
            return true;
        }
        const auto& scopes = specialization_.design().semantics.scopes();
        const auto scope = declaration->vhdl->scope;
        if (!scope.valid() || scope.value() >= scopes.size()) {
            return true;
        }
        const auto unit = specialization_.design().find_unit(scopes[scope.value()].unit);
        if (!unit || unit->vhdl == nullptr) {
            return true;
        }
        return compiler_served_unit(*unit->vhdl);
    }

    // True when no function named like the operator is visible, so only the
    // predefined operator can apply.
    bool predefined_operator(const semantic::vhdl::Expression& expression) const
    {
        if (!expression.referenced_name) {
            return true;
        }
        if (expression.referenced_name->selected
            || !expression.referenced_name->overloads.empty()) {
            return false;
        }
        const semantic::CompiledDesignResolver resolver { specialization_ };
        if (!expression.referenced_name->analyzed
            && expression.kind != semantic::vhdl::ExpressionKind::unary
            && expression.kind != semantic::vhdl::ExpressionKind::binary) {
            // Name analysis leaves the designator of an attribute name, a
            // choice or a literal to its context (16.2): no function of that
            // name is visible.
            return true;
        }
        if (expression.referenced_name->analyzed
            && !expression.resolved_declaration
            && expression.predefined_operation
                != semantic::vhdl::PredefinedOperation::none) {
            // 12.5 chose the implicitly declared operation.
            return true;
        }
        return resolver.resolve_vhdl_callables(
                operator_name_of(expression, *expression.referenced_name),
                expression.scope)
            .candidates.empty();
    }

    // Whether a scope lies within a subprogram body or declaration.
    bool within_subprogram(const semantic::ScopeId scope)
    {
        return within_subprogram_indexed(scope);
    }

    bool within_subprogram_indexed(semantic::ScopeId scope)
    {
        const auto& scopes = specialization_.design().semantics.scopes();
        // Each step moves to the parent scope, so the walk ends.
        while (scope.valid() && scope.value() < scopes.size()) {
            // BD2 E1 R1: the callable whose nested scope this is, by index.
            if (specialization_.design().callable_of_scope(scope)) {
                return true;
            }
            const auto parent = scopes[scope.value()].parent;
            if (!parent) {
                break;
            }
            scope = *parent;
        }
        return false;
    }

    static bool vhdl_character_control_literal(const std::string_view name)
    {
        constexpr std::array literals {
            "nul", "soh", "stx", "etx", "eot", "enq", "ack", "bel", "bs", "ht",
            "lf", "vt", "ff", "cr", "so", "si", "dle", "dc1", "dc2", "dc3",
            "dc4", "nak", "syn", "etb", "can", "em", "sub", "esc", "fsp", "gsp",
            "rsp", "usp", "del", "c128", "c129", "c130", "c131", "c132", "c133",
            "c134", "c135", "c136", "c137", "c138", "c139", "c140", "c141",
            "c142", "c143", "c144", "c145", "c146", "c147", "c148", "c149",
            "c150", "c151", "c152", "c153", "c154", "c155", "c156", "c157",
            "c158", "c159",
        };
        return std::ranges::any_of(literals,
            [&](const char* literal) { return equal_ignoring_ascii_case(name, literal); });
    }

    // IEEE 1076-2008 9.3.7: the subtype indication of an allocator denotes a
    // constrained subtype; an unconstrained array type mark needs an index
    // constraint.
    void validate_allocator(const semantic::vhdl::Expression& expression)
    {
        if (expression.kind != semantic::vhdl::ExpressionKind::call
            || expression.marker
                != support::ExpressionMarker::vhdl_new || expression.operands.empty()) {
            return;
        }
        const auto subtype = specialization_.find_expression(expression.operands.front());
        if (!subtype || subtype->vhdl == nullptr
            || subtype->vhdl->marker != support::ExpressionMarker::vhdl_subtype
            || !subtype->vhdl->operands.empty()) {
            return;
        }
        const auto mark = std::string_view { subtype->vhdl->marker_argument };
        bool unconstrained { };
        const auto array_unconstrained = [&](const semantic::TypeId type) {
            const auto* definition = type_definition(type);
            return definition != nullptr && definition->form == TypeForm::array
                && std::ranges::any_of(definition->array_dimensions,
                    [](const semantic::vhdl::ArrayDimension& dimension) {
                        return dimension.unconstrained;
                    });
        };
        const semantic::CompiledDesignResolver resolver { specialization_ };
        if (subtype->vhdl->qualified_type_mark
            && subtype->vhdl->qualified_type_mark->analyzed) {
            // The mark of the allocator's subtype node as name analysis
            // resolved it (12.3, 12.4): a retained declaration, or a
            // STANDARD type (16.3).
            const auto stored = resolver.stored_vhdl_type_identity(
                *subtype->vhdl->qualified_type_mark, expression.scope);
            unconstrained = stored
                && (stored->type
                        ? array_unconstrained(*stored->type)
                        : semantic::vhdl::is_standard_array_builtin(
                              stored->builtin_type));
        } else {
            // The mark of an allocator's subtype node is kept as text only.
            semantic::note_vhdl_unstored_reference(
                "Validator::validate_allocator", mark, expression.scope);
        }
        if (unconstrained) {
            report("FSIM-ELAB-VHACCESS-031",
                "the subtype indication of a VHDL allocator must be constrained",
                expression.source);
        }
    }

    // The type of an array dimension's index: from the bounds of its index
    // constraint, else its index subtype name (which defaults to INTEGER).
    OperandType dimension_index_type(const semantic::vhdl::ArrayDimension& dimension,
        const semantic::ScopeId scope)
    {
        // The bounds of an index constraint give its type; the recorded
        // index subtype name defaults to INTEGER.
        if (dimension.constraint && dimension.constraint->left_expression) {
            if (const auto bound = operand_type(*dimension.constraint->left_expression);
                bound.kind != OperandClass::unknown) {
                return bound;
            }
        }
        const auto spelling = dimension.index_subtype.text();
        if (!spelling.empty()) {
            return subtype_operand_type(
                mark_subtype(dimension.index_subtype, spelling, scope), 0U);
        }
        if (dimension.constraint && dimension.constraint->left_expression) {
            return operand_type(*dimension.constraint->left_expression);
        }
        if (dimension.constraint && dimension.constraint->left) {
            return { OperandClass::integer, { } };
        }
        return { };
    }

    // IEEE 1076-2008 9.3.5: a qualified expression's operand has the type
    // of its type mark; 9.3.6: a type conversion's operand is not a string
    // literal, aggregate, allocator or null.
    void validate_conversion_and_qualification(const semantic::vhdl::Expression& expression)
    {
        if (expression.kind != semantic::vhdl::ExpressionKind::call) {
            return;
        }
        if (expression.operands.empty()) {
            return;
        }
        if (expression.marker == support::ExpressionMarker::vhdl_qualified
            && expression.operands.size() == 1U) {
            const auto mark
                = std::string_view { expression.marker_argument };
            const auto subtype = expression.qualified_type_mark
                ? mark_subtype(*expression.qualified_type_mark, mark, expression.scope)
                : mark_subtype(mark, expression.scope);
            const auto expected = subtype_operand_type(subtype, 0U);
            const auto actual = operand_type(expression.operands.front());
            if (const auto operand = specialization_.find_expression(
                    expression.operands.front());
                operand && operand->vhdl != nullptr
                && operand->vhdl->kind == semantic::vhdl::ExpressionKind::aggregate) {
                // 9.3.3.3: OTHERS needs the bounds of a constrained context,
                // also in the subaggregates of a multidimensional array.
                const auto* qualified_array = root_definition(subtype);
                const auto dimensions = qualified_array != nullptr
                        && qualified_array->form == TypeForm::array
                    ? qualified_array->array_dimensions.size()
                    : std::size_t { 1U };
                const auto has_others = [&](const auto& self, const semantic::vhdl::Expression& value,
                                            const std::size_t level) -> bool {
                    return std::ranges::any_of(value.associations,
                        [&](const semantic::vhdl::AggregateAssociation& association) {
                            if (choice_is_others(association)) {
                                return true;
                            }
                            const auto nested = specialization_.find_expression(association.value);
                            return level + 1U < dimensions && nested && nested->vhdl != nullptr
                                && nested->vhdl->kind == semantic::vhdl::ExpressionKind::aggregate
                                && support::with_stack([&] { return self(self, *nested->vhdl, level + 1U); });
                        });
                };
                const bool others = has_others(has_others, *operand->vhdl, 0U);
                if (others && unconstrained_array_subtype(subtype)) {
                    report("FSIM-ELAB-VHAGG-016",
                        "a VHDL aggregate with OTHERS requires a constrained array "
                        "context, not unconstrained type mark '" + std::string { mark } + "'",
                        expression.source);
                    return;
                }
                validate_aggregate(expression.operands.front(), subtype);
            }
            // A character literal operand must be a literal of the type mark's
            // predefined enumeration (BIT, STD_ULOGIC).
            if (const auto operand = specialization_.find_expression(
                    expression.operands.front());
                operand && operand->vhdl != nullptr
                && operand->vhdl->kind == semantic::vhdl::ExpressionKind::logic_literal) {
                auto literal = std::string_view { operand->vhdl->text };
                if (literal.size() == 3U && literal.front() == '\'' && literal.back() == '\'') {
                    literal = literal.substr(1U, 1U);
                }
                using Provided = semantic::CompiledVhdlProvidedType;
                const auto in = [&](const std::string_view literals) {
                    return literal.size() == 1U
                        && literals.find(literal.front()) != std::string_view::npos;
                };
                if ((subtype.provided_type == Provided::bit && !in("01"))
                    || ((subtype.provided_type == Provided::std_ulogic
                            || subtype.provided_type == Provided::std_logic)
                        && !in("UX01ZWLH-"))) {
                    report("FSIM-ELAB-VHQUAL-005",
                        "the operand of a VHDL qualified expression does not have "
                        "the type of its type mark",
                        expression.source);
                    return;
                }
            }
            // A constrained predefined STRING qualification is legal only
            // when the operand has the constrained subtype's exact length.
            // Check the fully static case while the type identity and bounds
            // are both available.
            const auto effective_qualified_type
                = semantic::CompiledDesignResolver { specialization_ }
                      .effective_vhdl_subtype(subtype, expression.scope);
            std::optional<semantic::CompiledVhdlProvidedType> qualified_array_identity;
            if (effective_qualified_type) {
                qualified_array_identity = predefined_array_identity(
                    *effective_qualified_type, expression.scope);
            }
            if (effective_qualified_type
                && !effective_qualified_type->constraints.empty()
                && qualified_array_identity
                && *qualified_array_identity
                    == semantic::CompiledVhdlProvidedType::string) {
                // A string value is known at analysis only when it is
                // locally static (9.4.2); a generic's default is not.
                const auto value = analysis_
                        && !locally_static(expression.operands.front())
                    ? std::optional<std::string> { }
                    : specialization_.evaluate_string_expression(
                        expression.operands.front());
                if (value
                    && effective_qualified_type->constraints.size() == 1U
                    && effective_qualified_type->constraints.front().kind
                        == semantic::vhdl::RangeKind::array_index) {
                    const auto& constraint
                        = effective_qualified_type->constraints.front();
                    const auto left = bound(
                        constraint.left, constraint.left_expression);
                    const auto right = bound(
                        constraint.right, constraint.right_expression);
                    if (left && right
                        && (!constraint.direction_from_bounds
                            || *left == *right)) {
                        const bool null_range
                            = !constraint.direction_from_bounds
                            && (constraint.null
                                || (constraint.descending
                                    ? *left < *right
                                    : *left > *right));
                        const auto extent = null_range
                            ? std::optional<std::uint64_t> { 0U }
                            : inclusive_extent(std::min(*left, *right),
                                  std::max(*left, *right));
                        if (extent && *extent != value->size()) {
                            report(
                                "FSIM-ELAB-VHQUAL-003",
                                "a VHDL qualified STRING operand does not "
                                "have the length required by its subtype",
                                expression.source);
                            return;
                        }
                    }
                }
            }
            // An operand typing selected against the type mark has its type
            // (9.3.5, 12.5; gate BD2 K5): only an unmodeled one is checked.
            const auto comparable = (scalar_class(expected.kind)
                                        || expected.kind == OperandClass::record)
                && expression.interpretation == semantic::vhdl::Interpretation::none;
            if (comparable && actual.kind != OperandClass::unknown
                && actual.kind != OperandClass::null
                && types_conflict(actual, expected)) {
                report("FSIM-ELAB-VHQUAL-005",
                    "the operand of a VHDL qualified expression does not have "
                    "the type of its type mark",
                    expression.source);
            }
            return;
        }
        // A type conversion's operand count and operand form (9.3.6) and its
        // index types (IEEE 1076-1993 7.3.5) are typing's decisions
        // (FSIM-VHDL-CONV-001/002, FSIM-VHDL-TYPE-002/003; gate BD2 K5).
    }

    bool locally_static_subtype(
        const SubtypeIndication& subtype,
        const semantic::ScopeId scope,
        std::unordered_set<std::uint32_t>& active_expressions,
        std::unordered_set<std::uint32_t>& active_declarations,
        const std::size_t depth) const
    {
        const auto range_is_static = [&](const RangeConstraint& constraint) {
            return (constraint.left_expression
                       ? support::with_stack([&] { return locally_static_expression(
                             *constraint.left_expression,
                             active_expressions, active_declarations,
                             depth + 1U); })
                       : constraint.left.has_value())
                && (constraint.right_expression
                    ? support::with_stack([&] { return locally_static_expression(
                          *constraint.right_expression,
                          active_expressions, active_declarations,
                          depth + 1U); })
                    : constraint.right.has_value());
        };
        const auto constraints_are_static = [&](const auto& candidate) {
            return std::ranges::all_of(
                       candidate.constraints, range_is_static)
                && std::ranges::all_of(
                    candidate.element_constraints,
                    [&](const auto& element) {
                        return std::ranges::all_of(
                            element.constraints, range_is_static);
                    });
        };
        const auto& design = specialization_.design();
        const auto source_resolver = semantic::CompiledDesignResolver {
            design, specialization_.unit()
        };
        const auto source_expression_depends_on_generic
            = [&](const auto& self, const semantic::ExpressionId id,
                  std::unordered_set<std::uint32_t>& active_expressions,
                  std::unordered_set<std::uint32_t>& active_declarations)
            -> bool {
            if (!active_expressions.insert(id.value()).second) {
                return true;
            }
            const auto expression = design.find_expression(id);
            if (!expression || expression->vhdl == nullptr) {
                active_expressions.erase(id.value());
                return true;
            }
            const auto& value = *expression->vhdl;
            using Kind = semantic::vhdl::ExpressionKind;
            using Form = semantic::vhdl::DeclarationForm;
            if (value.kind == Kind::name) {
                const auto declaration_id = value.referenced_name
                        && value.referenced_name->selected
                    ? value.referenced_name->selected
                    : source_resolver.resolve_expression_name(id).unique();
                if (declaration_id
                    && !active_declarations.insert(
                                               declaration_id->value())
                        .second) {
                    active_expressions.erase(id.value());
                    return true;
                }
                if (declaration_id) {
                    const auto declaration
                        = design.find_declaration(*declaration_id);
                    if (declaration && declaration->vhdl != nullptr) {
                        const auto& stored = *declaration->vhdl;
                        if (stored.form == Form::generic_constant) {
                            active_declarations.erase(
                                declaration_id->value());
                            active_expressions.erase(id.value());
                            return true;
                        }
                        if (stored.form == Form::constant
                            && stored.initializer
                            && self(self, *stored.initializer,
                                active_expressions, active_declarations)) {
                            active_declarations.erase(
                                declaration_id->value());
                            active_expressions.erase(id.value());
                            return true;
                        }
                    }
                    active_declarations.erase(declaration_id->value());
                }
            }
            const bool operand_depends = std::ranges::any_of(
                value.operands, [&](const semantic::ExpressionId operand) {
                    return self(self, operand, active_expressions,
                        active_declarations);
                });
            const bool association_depends = std::ranges::any_of(
                value.associations, [&](const auto& association) {
                    return self(self, association.value, active_expressions,
                               active_declarations)
                        || std::ranges::any_of(
                            association.choices,
                            [&](const semantic::ExpressionId choice) {
                                return self(self, choice, active_expressions,
                                    active_declarations);
                            });
                });
            active_expressions.erase(id.value());
            return operand_depends || association_depends;
        };
        const auto source_range_is_generic_free
            = [&](const RangeConstraint& constraint) {
                  std::unordered_set<std::uint32_t> active_expressions;
                  std::unordered_set<std::uint32_t> active_declarations;
                  return (!constraint.left_expression
                             || !source_expression_depends_on_generic(
                                 source_expression_depends_on_generic,
                                 *constraint.left_expression,
                                 active_expressions,
                                 active_declarations))
                      && (!constraint.right_expression
                          || !source_expression_depends_on_generic(
                              source_expression_depends_on_generic,
                              *constraint.right_expression,
                              active_expressions,
                              active_declarations));
              };
        const auto source_constraints_are_generic_free
            = [&](const auto& candidate) {
                  return std::ranges::all_of(
                             candidate.constraints,
                             source_range_is_generic_free)
                      && std::ranges::all_of(
                          candidate.element_constraints,
                          [&](const auto& element) {
                              return std::ranges::all_of(
                                  element.constraints,
                                  source_range_is_generic_free);
                          });
              };
        // Check every source declaration in the subtype/alias chain before
        // consulting the specialized view. That view can fold generic bounds.
        if (!constraints_are_static(subtype)
            || !source_constraints_are_generic_free(subtype)) {
            return false;
        }
        // The mark as analysis stored it (gate BD2 K3): the type of the
        // declaration it selects, or a STANDARD row (16.3), which has no
        // model type.
        std::optional<semantic::TypeId> type_id;
        if (const auto stored
            = source_resolver.stored_vhdl_type_identity(subtype, scope)) {
            type_id = stored->type;
        }
        if (!type_id && subtype.type_mark.target.valid()) {
            type_id = subtype.type_mark.target;
        }
        std::unordered_set<std::uint32_t> active_types;
        while (type_id) {
            if (!active_types.insert(type_id->value()).second) {
                return false;
            }
            const auto source_type = design.find_type(*type_id);
            const auto* definition
                = source_type && source_type->vhdl != nullptr
                ? source_type->vhdl
                : nullptr;
            if (definition == nullptr) {
                const auto* specialized_definition
                    = type_definition(*type_id);
                if (specialized_definition == nullptr
                    || specialized_definition->form == TypeForm::subtype
                    || specialized_definition->form == TypeForm::alias) {
                    return false;
                }
                break;
            }
            const auto declaration = design.find_declaration(
                definition->declaration);
            if (declaration && declaration->vhdl != nullptr
                && declaration->vhdl->form
                    == semantic::vhdl::DeclarationForm::generic_type) {
                return false;
            }
            if (!constraints_are_static(definition->base)
                || !source_constraints_are_generic_free(
                    definition->base)
                || (definition->scalar_range
                    && (!range_is_static(*definition->scalar_range)
                        || !source_range_is_generic_free(
                            *definition->scalar_range)))) {
                return false;
            }
            if (definition->form != TypeForm::subtype
                && definition->form != TypeForm::alias) {
                break;
            }
            const auto next = definition->base.type_mark.target;
            type_id = next.valid() ? std::optional { next } : std::nullopt;
        }
        const auto effective
            = semantic::CompiledDesignResolver { specialization_ }
                  .effective_vhdl_subtype(subtype, scope);
        return effective && !effective->unconstrained
            && constraints_are_static(*effective);
    }

    // A pure function declaration of the native IEEE packages that make
    // operators and conversions locally static (STD_LOGIC_1164, NUMERIC_BIT,
    // NUMERIC_STD and their UNSIGNED companions), by its native identity.
    bool declaration_is_native_ieee_function(
        const semantic::DeclarationId id) const
    {
        const auto declaration = specialization_.find_declaration(id);
        if (!declaration || declaration->vhdl == nullptr
            || !declaration->vhdl->callable
            || !declaration->vhdl->callable->function
            || !declaration->vhdl->callable->pure) {
            return false;
        }
        const auto* entry = semantic::vhdl_native_of(*declaration->vhdl);
        if (entry == nullptr
            || entry->kind != semantic::VhdlNativeKind::function) {
            return false;
        }
        using Package = semantic::VhdlNativePackage;
        switch (entry->package_id) {
        case Package::ieee_std_logic_1164:
        case Package::ieee_numeric_bit:
        case Package::ieee_numeric_std:
        case Package::ieee_numeric_bit_unsigned:
        case Package::ieee_numeric_std_unsigned:
            return true;
        default:
            return false;
        }
    }

    bool exact_ieee_callable(
        const semantic::CompiledVhdlCallableResolution& candidate) const
    {
        // Only package declarations carry the native stamp; the callable's
        // body is the body of that declaration.
        return declaration_is_native_ieee_function(candidate.key);
    }

    // Whether an operation of STD_LOGIC_1164, NUMERIC_BIT, NUMERIC_STD,
    // NUMERIC_BIT_UNSIGNED or NUMERIC_STD_UNSIGNED makes a locally static
    // primary in the unit that owns `scope`: from VHDL-2008 (9.4.2 e); in
    // VHDL-1987 to -2002 only an implicitly defined operator does (1076-1993
    // and -2002 7.4.1 d). A scope of no unit keeps the later rule.
    [[nodiscard]] bool ieee_operations_locally_static(const semantic::ScopeId scope) const
    {
        const auto* const unit = specialization_.design().vhdl_scope_unit(scope);
        if (unit == nullptr) {
            return true;
        }
        const auto standard = project::parse_vhdl_standard(unit->standard);
        return !standard || *standard >= project::VhdlStandard::vhdl_2008;
    }

    // Every candidate of a call or operator is a native IEEE function and
    // one of them takes `arity` operands (overload resolution picks among
    // them; every one is locally static), in a unit whose edition counts
    // such a call as locally static (ieee_operations_locally_static).
    bool native_ieee_callables_static(
        const std::vector<semantic::CompiledVhdlCallableResolution>& candidates,
        const std::size_t arity, const semantic::ScopeId scope) const
    {
        return !candidates.empty() && ieee_operations_locally_static(scope)
            && std::ranges::all_of(candidates,
                [&](const auto& candidate) {
                    return exact_ieee_callable(candidate);
                })
            && std::ranges::any_of(candidates, [&](const auto& candidate) {
                   return ieee_callable_arity_matches(candidate, arity);
               });
    }

    bool ieee_callable_arity_matches(
        const semantic::CompiledVhdlCallableResolution& candidate,
        const std::size_t arity) const
    {
        for (const auto id : { candidate.key, candidate.body }) {
            const auto declaration = specialization_.find_declaration(id);
            if (declaration && declaration->vhdl != nullptr
                && declaration->vhdl->callable
                && declaration->vhdl->callable->function) {
                return declaration->vhdl->callable->formals.size() == arity;
            }
        }
        return false;
    }

    bool locally_static_operator(
        const semantic::vhdl::Expression& expression) const
    {
        // What typing decided the operator applies (12.5;
        // vhdl::applied_operator, gate BD2 E7.1), never its symbol: an
        // implicitly defined operation is locally static with locally static
        // operands (9.4.2 b), as is an operation of the IEEE packages 9.4.2
        // names (native_ieee_callables_static, on the function typing
        // chose); any other declared function is not, nor is an operator
        // typing left undecided.
        if (expression.kind != semantic::vhdl::ExpressionKind::unary
            && expression.kind != semantic::vhdl::ExpressionKind::binary) {
            return false;
        }
        switch (semantic::vhdl::applied_operator(expression).application) {
        case semantic::vhdl::OperatorApplication::predefined:
            return true;
        case semantic::vhdl::OperatorApplication::declared: {
            const auto arity
                = expression.kind == semantic::vhdl::ExpressionKind::unary
                ? std::size_t { 1U }
                : std::size_t { 2U };
            return native_ieee_callables_static(
                semantic::CompiledDesignResolver { specialization_ }
                    .resolve_vhdl_callable(*expression.resolved_declaration)
                    .candidates,
                arity, expression.scope);
        }
        case semantic::vhdl::OperatorApplication::undecided:
            return false;
        }
        return false;
    }


    // IEEE 1076-2019 9.4.3 (globally_): whether the call node `expression`
    // (a function call, attribute name, selected element, qualified
    // expression, type conversion or physical literal) is a globally static
    // primary. The predefined attribute and the callee are typing's.
    bool globally_static_call(const semantic::ExpressionId id,
        const semantic::vhdl::Expression& expression,
        std::unordered_set<std::uint32_t>& active_expressions,
        std::unordered_set<std::uint32_t>& active_declarations,
        const std::size_t depth) const
    {
        (void)id;
        using Marker = support::ExpressionMarker;
        using A = semantic::vhdl::PredefinedAttribute;
        const auto operand_static = [&](const semantic::ExpressionId operand) {
            return support::with_stack([&] { return locally_static_expression(
                operand, active_expressions, active_declarations, depth + 1U); });
        };
        const auto operands_from = [&](const std::size_t first) {
            return std::ranges::all_of(
                std::span { expression.operands }.subspan(
                    std::min(first, expression.operands.size())),
                operand_static);
        };
        if (expression.predefined_attribute) {
            switch (*expression.predefined_attribute) {
            // 9.4.3 l): not the signal attributes that are functions; the
            // attributes that are signals (16.2.4) are no constants.
            case A::event: case A::active: case A::last_event:
            case A::last_active: case A::last_value: case A::driving:
            case A::driving_value: case A::stable: case A::quiet:
            case A::transaction: case A::delayed:
                return false;
            // 9.4.3 j), k): a value of the prefix's subtype or name; any
            // prefix appropriate for a globally static attribute (a signal,
            // a constant, a type, a variable) is taken as one.
            case A::left: case A::right: case A::high: case A::low:
            case A::range: case A::reverse_range: case A::length:
            case A::ascending: case A::simple_name: case A::instance_name:
            case A::path_name: case A::subtype: case A::element:
            case A::base: case A::index: case A::designated_subtype:
                return operands_from(1U);
            default:
                // A function of a type mark (T'POS(X)) or of an object's
                // value (O'IMAGE, 1076-2019 16.2.2): every operand.
                return operands_from(0U);
            }
        }
        // 9.4.3 s), n), a): a selected element, a qualified expression, a
        // physical literal.
        if (expression.marker == Marker::vhdl_member
            || expression.marker == Marker::vhdl_qualified
            || expression.marker == Marker::vhdl_physical) {
            return !expression.operands.empty() && operands_from(0U);
        }
        if (expression.marker != Marker::none) {
            return false;
        }
        // 9.4.3 o): a type conversion, as typing interpreted the node.
        if (expression.interpretation == semantic::vhdl::Interpretation::conversion) {
            return operands_from(0U);
        }
        // 9.4.3 s): an element of a constant indexed in the call form (the
        // object's name with one actual per index, 8.4).
        if (expression.interpretation == semantic::vhdl::Interpretation::index
            && expression.referenced_name && expression.referenced_name->selected) {
            const auto object = specialization_.find_declaration(
                *expression.referenced_name->selected);
            using Form = semantic::vhdl::DeclarationForm;
            return object && object->vhdl != nullptr
                && (object->vhdl->form == Form::constant
                    || object->vhdl->form == Form::generic_constant)
                && operands_from(0U);
        }
        // 9.4.3 i): a call of a pure function with globally static actuals;
        // NOW is impure (16.3).
        if (expression.resolved_declaration) {
            const auto callee = specialization_.find_declaration(
                *expression.resolved_declaration);
            return callee && callee->vhdl != nullptr && callee->vhdl->callable
                && callee->vhdl->callable->function && callee->vhdl->callable->pure
                && operands_from(0U);
        }
        if (expression.resolved_standard != support::StandardDeclaration::none) {
            return expression.resolved_standard != support::StandardDeclaration::now_time
                && expression.resolved_standard
                    != support::StandardDeclaration::now_delay_length
                && operands_from(0U);
        }
        return false;
    }

    // The operator of a unary or binary node `expression` (id `id`) in a
    // static expression: 9.4.2 (locally_static_operator; before VHDL-2008,
    // IEEE 1076-1993 7.4.1 / 2002 7.4.1, an implicitly defined operator
    // whose operands and result are scalar), or with globally_ 9.4.3 (an
    // operator that denotes a pure function).
    bool static_operator(const semantic::ExpressionId id,
        const semantic::vhdl::Expression& expression) const
    {
        if (globally_) {
            if (locally_static_operator(expression)) {
                return true;
            }
            const auto callee = expression.resolved_declaration
                ? specialization_.find_declaration(*expression.resolved_declaration)
                : std::nullopt;
            return callee && callee->vhdl != nullptr && callee->vhdl->callable
                && callee->vhdl->callable->function && callee->vhdl->callable->pure;
        }
        if (!locally_static_operator(expression)) {
            return false;
        }
        if (ieee_operations_locally_static(expression.scope)) {
            return true;
        }
        // An operand or result of a known class that is not scalar (5.1).
        const auto composite = [&](const semantic::ExpressionId node) {
            const auto kind = operand_type(node).kind;
            return known_class(kind) && !scalar_class(kind) && kind != OperandClass::null;
        };
        return !composite(id) && std::ranges::none_of(expression.operands, composite);
    }

    // Whether the object a name denotes is a locally static primary (IEEE
    // 1076-2008 9.4.2 b, d; 1993 7.4.1 b, c): a constant initialized with a
    // locally static expression, or an alias whose aliased name is a
    // locally static primary. An element or slice alias keeps its aliased
    // name as its expression; a simple alias names its object. `scope` is
    // that of the name referencing the object.
    bool locally_static_object(const semantic::vhdl::Declaration& stored,
        const semantic::ScopeId scope,
        std::unordered_set<std::uint32_t>& active_expressions,
        std::unordered_set<std::uint32_t>& active_declarations,
        const std::size_t depth) const
    {
        using Form = semantic::vhdl::DeclarationForm;
        if (stored.form == Form::alias && stored.alias_target
            && stored.alias_target->selected && !stored.alias_signature) {
            if (stored.initializer) {
                return support::with_stack([&] {
                    return locally_static_expression(*stored.initializer,
                        active_expressions, active_declarations, depth + 1U);
                });
            }
            const auto target_id = *stored.alias_target->selected;
            if (!active_declarations.insert(target_id.value()).second) {
                return false;
            }
            const auto target = specialization_.find_declaration(target_id);
            const bool result = target && target->vhdl != nullptr
                && support::with_stack([&] {
                       return locally_static_object(*target->vhdl, scope,
                           active_expressions, active_declarations,
                           depth + 1U);
                   });
            active_declarations.erase(target_id.value());
            return result;
        }
        if (stored.form != Form::constant || stored.deferred
            || !stored.initializer || !stored.subtype) {
            return false;
        }
        const auto& scopes = specialization_.design().semantics.scopes();
        if (stored.scope.valid() && stored.scope.value() < scopes.size()
            && scopes[stored.scope.value()].role
                == semantic::ScopeRole::loop_parameters) {
            return false;
        }
        // IEEE 1076-1993 7.4.1 b) (2002 7.4.1 b): a constant initialized
        // with a locally static expression, whatever its subtype (2008
        // 9.4.2 b adds the subtype).
        return (!ieee_operations_locally_static(scope)
                   || support::with_stack([&] { return locally_static_subtype(
                       *stored.subtype, stored.scope, active_expressions,
                       active_declarations, depth + 1U); }))
            && support::with_stack([&] { return locally_static_expression(
                *stored.initializer, active_expressions, active_declarations,
                depth + 1U); });
    }

    bool locally_static_expression(
        const semantic::ExpressionId id,
        std::unordered_set<std::uint32_t>& active_expressions,
        std::unordered_set<std::uint32_t>& active_declarations,
        const std::size_t depth = 0U) const
    {
        if (!active_expressions.insert(id.value()).second) {
            return false;
        }
        const auto finish = [&](const bool result) {
            active_expressions.erase(id.value());
            return result;
        };
        const auto view = specialization_.find_expression(id);
        if (!view || view->vhdl == nullptr) {
            return finish(false);
        }
        // A literal normalization folded from a function call keeps that
        // call (unfolded_call): the value is known, but the expression is
        // the call, static only as 9.4.2 makes the call (a call of a
        // user-declared function is not locally static, 9.4.2 g).
        const auto& expression
            = view->vhdl->folded && view->vhdl->unfolded_call != nullptr
            ? *view->vhdl->unfolded_call
            : *view->vhdl;
        const auto all_operands_static = [&] {
            return std::ranges::all_of(
                expression.operands,
                [&](const semantic::ExpressionId operand) {
                    return support::with_stack([&] { return locally_static_expression(
                        operand, active_expressions,
                        active_declarations, depth + 1U); });
                });
        };
        using Kind = semantic::vhdl::ExpressionKind;
        using Form = semantic::vhdl::DeclarationForm;
        switch (expression.kind) {
        case Kind::integer_literal:
        case Kind::real_literal:
        case Kind::boolean_literal:
        case Kind::logic_literal:
        case Kind::string_literal:
            // 9.4.3 a): a literal of type TIME is globally static.
            // The literal's type is the one typing stored (12.5), never
            // the spelling of its unit.
            return finish(globally_
                || expression.type.kind
                    != semantic::vhdl::TypeIdentity::Kind::standard
                || expression.type.standard
                    != support::StandardDeclaration::time);
        case Kind::name: {
            // 9.4.3: a type mark (the prefix of T'POS(X), T'IMAGE(X)) is no
            // primary that denotes an object or a function.
            if (globally_
                && expression.interpretation
                    == semantic::vhdl::Interpretation::type_mark) {
                return finish(true);
            }
            // An enumeration literal that compile-time typing chose is a
            // literal (9.4.2 a): one of STD.STANDARD (16.3: TRUE, NOTE,
            // '0', ...), a declared one, or a VALUE_CLASS / SUBTYPE_CLASS
            // literal of STD.REFLECTION (2019 16.12), which has no
            // declaration.
            if (expression.interpretation
                == semantic::vhdl::Interpretation::enumeration_literal) {
                return finish(true);
            }
            // 9.4.3 i): a call of a pure function without actual
            // parameters (a function name used as a value, 9.3.4), as
            // typing resolved it (NOW is impure, 16.3).
            if (globally_ && expression.resolved_declaration) {
                const auto callee = specialization_.find_declaration(
                    *expression.resolved_declaration);
                if (callee && callee->vhdl != nullptr && callee->vhdl->callable
                    && callee->vhdl->callable->function) {
                    return finish(callee->vhdl->callable->pure);
                }
            }
            const auto declaration_id = expression.referenced_name
                    && expression.referenced_name->selected
                ? expression.referenced_name->selected
                : semantic::CompiledDesignResolver { specialization_ }
                      .resolve_expression_name(id)
                      .unique();
            if (!declaration_id
                || !active_declarations.insert(
                                           declaration_id->value())
                    .second) {
                return finish(false);
            }
            const auto declaration
                = specialization_.find_declaration(*declaration_id);
            bool result { };
            if (declaration && declaration->vhdl != nullptr) {
                const auto& stored = *declaration->vhdl;
                const auto& scopes = specialization_.design().semantics.scopes();
                const bool loop_parameter = stored.scope.valid()
                    && stored.scope.value() < scopes.size()
                    && scopes[stored.scope.value()].role
                        == semantic::ScopeRole::loop_parameters;
                if (stored.form == Form::enumeration_literal) {
                    result = true;
                } else if (globally_) {
                    // 9.4.3 c), d), e), f): a generic constant, a generate
                    // parameter, a constant (deferred too; a loop parameter
                    // is none, 10.10), an alias of a globally static
                    // primary; a type or subtype names no object.
                    if (stored.form == Form::alias && stored.alias_target
                        && stored.alias_target->selected
                        && !stored.alias_signature) {
                        const auto target = specialization_.find_declaration(
                            *stored.alias_target->selected);
                        result = target && target->vhdl != nullptr
                            && (target->vhdl->form == Form::constant
                                || target->vhdl->form == Form::generic_constant
                                || target->vhdl->form == Form::generate_parameter);
                    } else {
                        // A subprogram's own constant is static only when
                        // it is locally static (9.4.2 b), decided by the
                        // locally static rules (audit r44 F5: decided
                        // globally, `v'high` of a formal passed 9.4.3 k).
                        const auto locally_static_constant = [&] {
                            const bool saved = std::exchange(globally_, false);
                            const bool local = locally_static_object(stored,
                                expression.scope, active_expressions,
                                active_declarations, depth);
                            globally_ = saved;
                            return local;
                        };
                        // Owner Q-R45-A5: accepted with a warning (the
                        // tools' reading) when its initial value is globally
                        // static and names no dynamically elaborated object.
                        const auto lenient_constant = [&] {
                            return lenient_constants_ && stored.initializer
                                && !names_dynamic_object(*stored.initializer, 0U)
                                && locally_static_object(stored, expression.scope,
                                    active_expressions, active_declarations, depth);
                        };
                        result = (stored.form == Form::constant && !loop_parameter
                                     && !(exclude_dynamic_
                                         && dynamically_elaborated(stored)
                                         && !locally_static_constant()
                                         && !lenient_constant()))
                            || (stored.callable && stored.callable->function
                                && stored.callable->pure)
                            || stored.form == Form::generic_constant
                            || stored.form == Form::generate_parameter
                            || stored.form == Form::type
                            || stored.form == Form::subtype;
                    }
                } else {
                    result = locally_static_object(stored, expression.scope,
                        active_expressions, active_declarations, depth);
                }
            }
            active_declarations.erase(declaration_id->value());
            return finish(result);
        }
        // Validator::predefined_operator rejects overloaded user-defined
        // operators unless they are the exact pure IEEE declarations.
        case Kind::unary:
            return finish(expression.operands.size() == 1U
                && static_operator(id, expression)
                && all_operands_static());
        case Kind::binary: {
            if (expression.operands.size() != 2U) {
                return finish(false);
            }
            if (expression.range_direction != semantic::vhdl::WrittenRangeDirection::none) {
                // Aggregate discrete ranges are encoded as binary nodes, but
                // their direction keyword is range syntax rather than a
                // callable operator. Only their bounds need to be locally
                // static. TO and DOWNTO are reserved words (15.10), never a
                // designator a declaration has: the node is no call, and
                // its direction is not looked up (gate BD2 K3).
                return finish(all_operands_static());
            }
            return finish(static_operator(id, expression)
                && all_operands_static());
        }
        case Kind::call: {
            if (globally_) {
                return finish(globally_static_call(id, expression,
                    active_expressions, active_declarations, depth));
            }
            // IEEE 1076-1993 7.4.1 (2002 7.4.1): a selected name is no
            // locally static primary before VHDL-2008 (9.4.2 p).
            if (expression.marker == support::ExpressionMarker::vhdl_member
                && !ieee_operations_locally_static(expression.scope)) {
                return finish(false);
            }
            const auto conversion_subtype = [&](const auto& name)
                -> std::optional<SubtypeIndication> {
                const auto selected = name.selected;
                if (selected) {
                    const auto declaration
                        = specialization_.find_declaration(*selected);
                    if (!declaration || declaration->vhdl == nullptr
                        || (declaration->vhdl->form != Form::type
                            && declaration->vhdl->form != Form::subtype)) {
                        return std::nullopt;
                    }
                    if (declaration->vhdl->subtype) {
                        return declaration->vhdl->subtype;
                    }
                    if (declaration->vhdl->declared_type) {
                        const auto* type = type_definition(
                            *declaration->vhdl->declared_type);
                        if (type != nullptr) {
                            auto result = type->base;
                            result.type_mark.target
                                = *declaration->vhdl->declared_type;
                            return result;
                        }
                    }
                    return std::nullopt;
                }
                // An analyzed name that selects no type or subtype
                // declaration denotes no type with a definition (12.3): a
                // function (its overloads), or a STANDARD row (16.3).
                // A name analysis did not resolve is not looked up by its
                // spelling either (gate BD2 K3).
                return std::nullopt;
            };
            // A type mark denoting a STANDARD scalar type or subtype
            // (16.3) denotes a locally static subtype (9.4.2: its range
            // is given by literals).
            const auto standard_scalar = [](const semantic::vhdl::Name& name) {
                using S = support::StandardDeclaration;
                switch (name.standard) {
                case S::boolean: case S::bit: case S::character:
                case S::severity_level: case S::integer: case S::real:
                case S::time: case S::delay_length: case S::natural:
                case S::positive: case S::file_open_kind:
                case S::file_open_status: case S::file_open_state:
                case S::file_origin_kind: case S::range_direction:
                    return !name.selected;
                default:
                    return false;
                }
            };
            const auto operand_static = [&](const semantic::ExpressionId operand) {
                return support::with_stack([&] { return locally_static_expression(
                    operand, active_expressions, active_declarations,
                    depth + 1U); });
            };
            const auto standard_scalar_name = [&](const semantic::ExpressionId id) {
                const auto named = specialization_.find_expression(id);
                return named && named->vhdl != nullptr
                    && named->vhdl->kind == Kind::name
                    && named->vhdl->referenced_name
                    && standard_scalar(*named->vhdl->referenced_name);
            };
            // A selected name whose prefix is a locally static primary
            // (9.4.2 p): `F.E` selects an element of a value, it calls
            // nothing, and its prefix decides.
            if (expression.marker == support::ExpressionMarker::vhdl_member) {
                return finish(expression.operands.size() == 1U
                    && all_operands_static());
            }
            // A physical literal of a type other than TIME (9.4.2 a).
            if (expression.marker == support::ExpressionMarker::vhdl_physical
                && expression.operands.size() == 1U
                && expression.type.kind != semantic::vhdl::TypeIdentity::Kind::none
                && !(expression.type.kind
                        == semantic::vhdl::TypeIdentity::Kind::standard
                    && expression.type.standard == support::StandardDeclaration::time)) {
                return finish(operand_static(expression.operands.front()));
            }
            if (expression.marker == support::ExpressionMarker::vhdl_qualified
                && expression.operands.size() == 1U
                && expression.qualified_type_mark
                && standard_scalar(*expression.qualified_type_mark)) {
                return finish(operand_static(expression.operands.front()));
            }
            if (expression.predefined_attribute
                && !expression.operands.empty()
                && standard_scalar_name(expression.operands.front())) {
                using A = semantic::vhdl::PredefinedAttribute;
                switch (*expression.predefined_attribute) {
                case A::left: case A::right: case A::low: case A::high:
                case A::ascending: case A::pos: case A::val: case A::succ:
                case A::pred: case A::leftof: case A::rightof:
                    // 9.4.2 e: a predefined attribute of a locally static
                    // subtype that is a value or a function, with locally
                    // static actual parameters.
                    return finish(std::ranges::all_of(
                        std::span { expression.operands }.subspan(1U),
                        operand_static));
                default:
                    break;
                }
            }
            if (expression.operands.size() == 1U && expression.referenced_name
                && standard_scalar(*expression.referenced_name)) {
                // A type conversion to a STANDARD scalar type (9.3.6).
                return finish(operand_static(expression.operands.front()));
            }
            if (expression.marker == support::ExpressionMarker::vhdl_qualified
                && expression.operands.size() == 1U) {
                // The type mark analysis resolved (9.3.5, 12.3, 12.4).
                const auto target = expression.qualified_type_mark
                    ? conversion_subtype(*expression.qualified_type_mark)
                    : std::nullopt;
                // IEEE 1076-1993 7.4.1 h) (2002 7.4.1 h): before VHDL-2008
                // only the operand decides (9.4.2 i adds the type mark).
                return finish((!ieee_operations_locally_static(expression.scope)
                                  || (target
                                      && support::with_stack([&] { return locally_static_subtype(
                                          *target, expression.scope, active_expressions,
                                          active_declarations, depth + 1U); })))
                    && support::with_stack([&] { return locally_static_expression(
                        expression.operands.front(), active_expressions,
                        active_declarations, depth + 1U); }));
            }
            // The predefined attribute typing stored (16.2, 12.5): a value
            // attribute of a locally static subtype (9.4.2 e), and a
            // function attribute of a locally static subtype whose actual
            // is locally static (9.4.2 f; IEEE 1076-1993 7.4.1 e): T'POS(X),
            // T'VAL(X), T'SUCC(X), T'PRED(X), T'LEFTOF(X), T'RIGHTOF(X).
            if (const auto attribute = expression.predefined_attribute;
                attribute
                && (*attribute == semantic::vhdl::PredefinedAttribute::left
                    || *attribute == semantic::vhdl::PredefinedAttribute::right
                    || *attribute == semantic::vhdl::PredefinedAttribute::low
                    || *attribute == semantic::vhdl::PredefinedAttribute::high
                    || *attribute == semantic::vhdl::PredefinedAttribute::length
                    || *attribute
                        == semantic::vhdl::PredefinedAttribute::ascending
                    || *attribute == semantic::vhdl::PredefinedAttribute::pos
                    || *attribute == semantic::vhdl::PredefinedAttribute::val
                    || *attribute == semantic::vhdl::PredefinedAttribute::succ
                    || *attribute == semantic::vhdl::PredefinedAttribute::pred
                    || *attribute == semantic::vhdl::PredefinedAttribute::leftof
                    || *attribute
                        == semantic::vhdl::PredefinedAttribute::rightof)) {
                if (expression.operands.empty()) {
                    return finish(false);
                }
                // 9.4.2 l): an object name of a locally static subtype. A
                // formal of a subprogram whose declared subtype is not
                // fully constrained has its actual's subtype (4.2.2.2),
                // known only when the call is elaborated (audit r44 F5:
                // `constant hi : integer := v'high; alias x is v(hi)` was
                // accepted for an unconstrained formal V).
                if (unconstrained_subprogram_formal(expression.operands.front())) {
                    return finish(false);
                }
                const auto prefix = expression_subtype(
                    expression.operands.front());
                if (!prefix
                    || !support::with_stack([&] { return locally_static_subtype(
                        *prefix, expression.scope, active_expressions,
                        active_declarations, depth + 1U); })) {
                    return finish(false);
                }
                return finish(std::ranges::all_of(
                    std::span { expression.operands }.subspan(1U),
                    [&](const semantic::ExpressionId operand) {
                        return support::with_stack([&] { return locally_static_expression(
                            operand, active_expressions,
                            active_declarations, depth + 1U); });
                    }));
            }
            if (!expression.referenced_name) {
                return finish(false);
            }
            const auto resolver
                = semantic::CompiledDesignResolver { specialization_ };
            // Only a one-operand call may be a type conversion. Preserve the
            // original arity for exact IEEE callable matching below.
            if (expression.operands.size() == 1U) {
                const auto target
                    = conversion_subtype(*expression.referenced_name);
                if (target) {
                    // IEEE 1076-1993 7.4.1 i) (2002 7.4.1 i): before
                    // VHDL-2008 only the expression decides (9.4.2 j).
                    return finish((!ieee_operations_locally_static(expression.scope)
                                      || support::with_stack([&] { return locally_static_subtype(
                                      *target, expression.scope,
                                      active_expressions,
                                      active_declarations, depth + 1U); }))
                        && support::with_stack([&] { return locally_static_expression(
                            expression.operands.front(),
                            active_expressions, active_declarations,
                            depth + 1U); }));
                }
            }
            const auto resolutions = resolver.resolve_vhdl_callables(
                *expression.referenced_name, expression.scope);
            return finish(native_ieee_callables_static(
                              resolutions.candidates,
                              expression.operands.size(), expression.scope)
                && all_operands_static());
        }
        // IEEE 1076-1993 7.4.1 (2002 7.4.1): an indexed name, a slice
        // name, an aggregate, and an operator whose operands are arrays (a
        // concatenation) are not locally static before VHDL-2008, which
        // adds them (9.4.2 l, m, n, o); each is globally static (9.4.3 g,
        // h, s) in every edition.
        case Kind::index:
            return finish(expression.operands.size() >= 2U
                && (globally_ || ieee_operations_locally_static(expression.scope))
                && all_operands_static());
        case Kind::slice:
            return finish(expression.operands.size() == 3U
                && (globally_ || ieee_operations_locally_static(expression.scope))
                && all_operands_static());
        case Kind::concatenation:
            return finish(!expression.operands.empty()
                && (globally_ || ieee_operations_locally_static(expression.scope))
                && all_operands_static());
        // A conditional expression (IEEE 1076-2019 9.4.2, 9.4.3: static when
        // its conditions and values are); before VHDL-2019 only the element
        // position of an alias view builds one (complete_part_alias_names:
        // `n(0)` of `alias n : slv(7 downto 0) is v` reads V'ASCENDING; audit
        // r44 F1 reported that name as not static).
        case Kind::conditional:
            return finish(expression.operands.size() == 3U && all_operands_static());
        case Kind::aggregate:
            if (!globally_ && !ieee_operations_locally_static(expression.scope)) {
                return finish(false);
            }
            return finish(std::ranges::all_of(
                expression.associations, [&](const auto& association) {
                    return support::with_stack([&] { return locally_static_expression(
                               association.value, active_expressions,
                               active_declarations, depth + 1U); })
                        && (association.choice_marker
                                == support::ExpressionMarker::vhdl_others_choice
                            || std::ranges::all_of(
                                association.choices,
                                [&](const semantic::ExpressionId choice) {
                                    return support::with_stack([&] { return locally_static_expression(
                                        choice, active_expressions,
                                        active_declarations,
                                        depth + 1U); });
                                }));
                }));
        default:
            return finish(false);
        }
    }

    bool aggregate_target_name_is_locally_static(
        const semantic::ExpressionId id,
        const std::size_t depth = 0U) const
    {
        const auto expression = specialization_.find_expression(id);
        if (!expression || expression->vhdl == nullptr) {
            return false;
        }
        const auto& value = *expression->vhdl;
        using Kind = semantic::vhdl::ExpressionKind;
        if (value.kind == Kind::aggregate) {
            return std::ranges::all_of(
                value.associations, [&](const auto& association) {
                    return support::with_stack([&] { return aggregate_target_name_is_locally_static(
                        association.value, depth + 1U); });
                });
        }
        if (value.kind == Kind::name) {
            return true;
        }
        if (value.kind == Kind::index && value.operands.size() >= 2U) {
            return std::ranges::all_of(
                       std::span { value.operands }.subspan(1U),
                       [&](const semantic::ExpressionId index) {
                           return locally_static(index);
                       })
                && support::with_stack([&] { return aggregate_target_name_is_locally_static(
                    value.operands.front(), depth + 1U); });
        }
        if (value.kind == Kind::slice && value.operands.size() == 3U) {
            return locally_static(value.operands[1])
                && locally_static(value.operands[2])
                && support::with_stack([&] { return aggregate_target_name_is_locally_static(
                    value.operands.front(), depth + 1U); });
        }
        if (value.kind == Kind::call
            && value.marker == support::ExpressionMarker::vhdl_member
            && value.operands.size() == 1U) {
            return support::with_stack([&] { return aggregate_target_name_is_locally_static(
                value.operands.front(), depth + 1U); });
        }
        return false;
    }

    // IEEE 1076-2008 10.5.2.1: the target of a signal assignment denotes a
    // signal.
    void validate_signal_target(semantic::ExpressionId target_id,
        const semantic::SourceSpanId source,
        const bool check_aggregate_names = true)
    {
        if (const auto aggregate = specialization_.find_expression(target_id);
            aggregate && aggregate->vhdl != nullptr
            && aggregate->vhdl->kind
                == semantic::vhdl::ExpressionKind::aggregate) {
            if (check_aggregate_names
                && !aggregate_target_name_is_locally_static(target_id)) {
                report(
                    "FSIM-ELAB-VHASSIGN-005",
                    "each element association of a VHDL signal aggregate "
                    "assignment target must be a locally static name "
                    "(IEEE 1076-2008 10.5.2.1)",
                    aggregate->vhdl->source.valid()
                        ? aggregate->vhdl->source
                        : source);
            }
            for (const auto& association : aggregate->vhdl->associations) {
                validate_signal_target(association.value, source, false);
            }
            return;
        }
        // An indexed or sliced target denotes part of its prefix.
        for (;;) {
            const auto part = specialization_.find_expression(target_id);
            if (!part || part->vhdl == nullptr
                || (part->vhdl->kind != semantic::vhdl::ExpressionKind::index
                    && part->vhdl->kind != semantic::vhdl::ExpressionKind::slice)
                || part->vhdl->operands.empty()) {
                break;
            }
            target_id = part->vhdl->operands.front();
        }
        const auto target = specialization_.find_expression(target_id);
        // A selected name (8.3) is checked by the object analysis stored for
        // it: the whole name's (an expanded name) or its prefix's (an
        // element of a record object, `r.f`: Name::selected_parts).
        if (!target || target->vhdl == nullptr
            || target->vhdl->kind != semantic::vhdl::ExpressionKind::name
            || !target->vhdl->referenced_name
            || (target->vhdl->text.find('.') != std::string::npos
                && !target->vhdl->referenced_name->selected)) {
            return;
        }
        const auto selected = target->vhdl->referenced_name->selected
            ? target->vhdl->referenced_name->selected
            : semantic::CompiledDesignResolver { specialization_ }
                  .resolve_vhdl(*target->vhdl->referenced_name, target->vhdl->scope)
                  .unique();
        // A unit name (typing stored it as a physical literal, 5.2.4.1) is
        // no object.
        if (!selected && (generate_parameter_name(target->vhdl->text)
                || target->vhdl->interpretation
                    == semantic::vhdl::Interpretation::physical_literal)) {
            report("FSIM-ELAB-VHASSIGN-002",
                "the target of a VHDL signal assignment must be a signal",
                target->vhdl->source.valid() ? target->vhdl->source : source);
            return;
        }
        const auto declaration = selected
            ? specialization_.find_declaration(*selected)
            : std::nullopt;
        using Form = semantic::vhdl::DeclarationForm;
        if (declaration && declaration->vhdl != nullptr
            && declaration->vhdl->form != Form::alias
            && declaration->vhdl->form != Form::signal
            && (declaration->vhdl->object_class == semantic::vhdl::ObjectClass::variable
                || declaration->vhdl->object_class == semantic::vhdl::ObjectClass::constant)) {
            report("FSIM-ELAB-VHASSIGN-002",
                "the target of a VHDL signal assignment must be a signal",
                target->vhdl->source.valid() ? target->vhdl->source : source);
            return;
        }
        // 6.5.2: a port or signal parameter of mode in is not updated by a
        // signal assignment (a force of its effective value, 10.5.2.1, is
        // another statement).
        if (declaration && declaration->vhdl != nullptr
            && declaration->vhdl->form == Form::port
            && declaration->vhdl->object_class == semantic::vhdl::ObjectClass::signal
            && declaration->vhdl->direction == semantic::vhdl::Direction::input
            && !declaration->vhdl->linkage) {
            report("FSIM-ELAB-VHASSIGN-002",
                "the target of a VHDL signal assignment cannot be '"
                    + declaration->vhdl->name + "', an interface signal of mode in",
                target->vhdl->source.valid() ? target->vhdl->source : source);
        }
    }

    // IEEE 1076-2008 4.2.2.2: the attributes 'STABLE, 'QUIET, 'TRANSACTION
    // and 'DELAYED of a formal signal parameter cannot be read.
    // Before VHDL-2008 an out port is not read: its signal attributes and
    // its use in a sensitivity list are errors (IEEE 1076-1993 1.1.1.2).
    [[nodiscard]] bool out_port_name(const semantic::ExpressionId id) const
    {
        return port_name(id, semantic::vhdl::Direction::output);
    }

    [[nodiscard]] bool linkage_port_name(const semantic::ExpressionId id) const
    {
        return port_name(id, semantic::vhdl::Direction::inout, true);
    }

    [[nodiscard]] bool port_name(const semantic::ExpressionId id,
        const semantic::vhdl::Direction direction, const bool linkage = false) const
    {
        const auto prefix = specialization_.find_expression(id);
        if (!prefix || prefix->vhdl == nullptr || !prefix->vhdl->referenced_name) {
            return false;
        }
        // A port is a name analysis selected (12.3, 12.4): a port is never
        // overloadable, so a name left with an overload set or none names
        // no port (gate BE H6). The spelling only verifies that.
        const auto& name = *prefix->vhdl->referenced_name;
        const std::optional<semantic::DeclarationId> selected = name.selected;
        if (!selected && semantic::lookup_verify_enabled()
            && (name.analyzed || !name.overloads.empty())
            && prefix->vhdl->predefined_operation
                == semantic::vhdl::PredefinedOperation::none
            && !prefix->vhdl->predefined_attribute
            && !prefix->vhdl->resolved_declaration
            && prefix->vhdl->kind != semantic::vhdl::ExpressionKind::unary
            && prefix->vhdl->kind != semantic::vhdl::ExpressionKind::binary) {
            const semantic::CompiledDesignResolver resolver { specialization_ };
            const auto old
                = resolver.resolve_vhdl(name, prefix->vhdl->scope).unique();
            const auto view = old ? specialization_.find_declaration(*old)
                                  : std::nullopt;
            if (view && view->vhdl != nullptr
                && view->vhdl->form == semantic::vhdl::DeclarationForm::port) {
                std::fprintf(stderr, "port_name: '%s' text selects a port\n",
                    name.spelling.c_str());
                semantic::lookup_mismatch("vhdl port_name");
            }
        }
        const auto declaration = selected
            ? specialization_.find_declaration(*selected)
            : std::nullopt;
        return declaration && declaration->vhdl != nullptr
            && declaration->vhdl->form == semantic::vhdl::DeclarationForm::port
            && declaration->vhdl->direction == direction
            && (!linkage || declaration->vhdl->linkage);
    }

    [[nodiscard]] bool before_2008() const
    {
        return architecture_.standard == "1987" || architecture_.standard == "1993"
            || architecture_.standard == "2000" || architecture_.standard == "2002";
    }

    // Whether an expression reads a port of mode out, other than through an
    // attribute.
    bool reads_out_port(const semantic::ExpressionId id, const std::size_t depth) const
    {
        const auto found = specialization_.find_expression(id);
        if (!found || found->vhdl == nullptr) {
            return false;
        }
        if (found->vhdl->kind == semantic::vhdl::ExpressionKind::call
            && found->vhdl->text.find('\'') != std::string::npos) {
            return false;
        }
        if (out_port_name(id)) {
            return true;
        }
        return std::ranges::any_of(found->vhdl->operands, [&](const semantic::ExpressionId operand) {
            return support::with_stack([&] { return reads_out_port(operand, depth + 1U); });
        });
    }

    void validate_out_port_attribute(const semantic::vhdl::Expression& expression)
    {
        if (expression.kind != semantic::vhdl::ExpressionKind::call
            || expression.operands.empty()) {
            return;
        }
        static constexpr std::array<std::string_view, 9> attributes { "'stable", "'quiet",
            "'delayed", "'transaction", "'event", "'active", "'last_event", "'last_active",
            "'last_value" };
        if (std::ranges::none_of(attributes, [&](const std::string_view attribute) {
                return equal_ignoring_ascii_case(expression.text, attribute);
            })) {
            return;
        }
        // The value of a linkage port is not read, including through its
        // signal attributes (IEEE 1076-1993 4.3.2).
        if (linkage_port_name(expression.operands.front())) {
            report("FSIM-ELAB-VHPORT-003",
                "the attribute " + expression.text
                    + " of a port of mode linkage cannot be read",
                expression.source);
            return;
        }
        if (before_2008() && out_port_name(expression.operands.front())) {
            report("FSIM-ELAB-VHPORT-003",
                "the attribute " + expression.text
                    + " of a port of mode out cannot be read before VHDL-2008",
                expression.source);
        }
    }

    void validate_out_port_sensitivity(const std::vector<semantic::vhdl::Sensitivity>& list,
        const semantic::ScopeId scope)
    {
        if (!before_2008()) {
            return;
        }
        for (const auto& entry : list) {
            // 10.2: a sensitivity list names signals statically.
            if (entry.expression) {
                const auto named = specialization_.find_expression(*entry.expression);
                if (named && named->vhdl != nullptr) {
                    const auto& value = *named->vhdl;
                    using Kind = semantic::vhdl::ExpressionKind;
                    bool static_name = value.kind == Kind::name
                        || (value.kind == Kind::call
                            && value.marker
                                == support::ExpressionMarker::vhdl_member);
                    if (value.kind == Kind::index || value.kind == Kind::slice) {
                        // Index expressions of a static name are globally
                        // static: literals, constants and generics, and
                        // operators over them (IEEE 1076-2008 8.1, 9.4.3).
                        const auto globally_static = [&](const auto& self,
                                                         const semantic::ExpressionId id,
                                                         const std::size_t depth) -> bool {
                            if (evaluate_integral(id)) {
                                return true;
                            }
                            const auto operand = specialization_.find_expression(id);
                            if (!operand || operand->vhdl == nullptr) {
                                return false;
                            }
                            const auto& node = *operand->vhdl;
                            if (node.kind == Kind::name && node.referenced_name
                                && node.referenced_name->selected) {
                                const auto declaration = specialization_.find_declaration(
                                    *node.referenced_name->selected);
                                if (!declaration || declaration->vhdl == nullptr) {
                                    return false;
                                }
                                // A loop parameter is a constant that is not
                                // globally static (IEEE 1076-2008 9.4.3).
                                const auto& scopes
                                    = specialization_.design().semantics.scopes();
                                const auto scope = declaration->vhdl->scope;
                                if (scope.valid() && scope.value() < scopes.size()
                                    && scopes[scope.value()].role
                                        == semantic::ScopeRole::loop_parameters) {
                                    return false;
                                }
                                // A generate parameter is globally static
                                // (IEEE 1076-1993 7.4.2).
                                return declaration->vhdl->form
                                        == semantic::vhdl::DeclarationForm::generic_constant
                                    || declaration->vhdl->form
                                        == semantic::vhdl::DeclarationForm::generate_parameter
                                    || declaration->vhdl->form
                                        == semantic::vhdl::DeclarationForm::constant;
                            }
                            return (node.kind == Kind::binary || node.kind == Kind::unary)
                                && !node.operands.empty()
                                && std::ranges::all_of(node.operands,
                                    [&](const semantic::ExpressionId child) {
                                        return support::with_stack([&] { return self(self, child, depth + 1U); });
                                    });
                        };
                        static_name = std::ranges::all_of(
                            std::span { value.operands }.subspan(1U),
                            [&](const semantic::ExpressionId operand) {
                                return globally_static(globally_static, operand, 0U);
                            });
                    }
                    if (!static_name
                        && (value.kind == Kind::aggregate
                            || value.kind == Kind::index
                            || value.kind == Kind::slice
                            || value.marker
                                == support::ExpressionMarker::vhdl_qualified
                            || value.kind == Kind::string_literal)) {
                        report("FSIM-ELAB-VHSENS-001",
                            "a VHDL sensitivity list names signals with static names",
                            entry.source);
                        continue;
                    }
                }
            }
            bool out_port = entry.expression && out_port_name(*entry.expression);
            if (!entry.expression && !entry.signal.empty()
                && entry.signal.find_first_of(".(") == std::string::npos) {
                semantic::vhdl::Name name;
                name.spelling = entry.signal;
                name.canonical = entry.signal;
                // The entry's name as name analysis resolved it (10.2).
                if (entry.name && entry.name->analyzed) {
                    name = *entry.name;
                } else {
                    semantic::note_vhdl_unstored_reference(
                        "Validator::validate_sensitivity_list", entry.signal,
                        scope);
                }
                const auto selected = semantic::CompiledDesignResolver { specialization_ }
                                          .resolve_vhdl(name, scope)
                                          .unique();
                const auto declaration = selected
                    ? specialization_.find_declaration(*selected)
                    : std::nullopt;
                out_port = declaration && declaration->vhdl != nullptr
                    && declaration->vhdl->form == semantic::vhdl::DeclarationForm::port
                    && declaration->vhdl->direction == semantic::vhdl::Direction::output;
            }
            if (out_port) {
                report("FSIM-ELAB-VHPORT-003",
                    "a port of mode out cannot be read in a sensitivity list "
                    "before VHDL-2008",
                    entry.source);
            }
        }
    }

    void validate_formal_signal_attribute(const semantic::vhdl::Expression& expression)
    {
        // The signal attribute typing stored (16.2.4, 12.5).
        using Attribute = semantic::vhdl::PredefinedAttribute;
        const auto attribute = expression.predefined_attribute;
        if (expression.kind != semantic::vhdl::ExpressionKind::call
            || expression.operands.empty() || !attribute
            || !(*attribute == Attribute::stable || *attribute == Attribute::quiet
                || *attribute == Attribute::transaction
                || *attribute == Attribute::delayed)) {
            return;
        }
        const auto prefix = specialization_.find_expression(expression.operands.front());
        if (!prefix || prefix->vhdl == nullptr || !prefix->vhdl->referenced_name) {
            return;
        }
        const auto selected = prefix->vhdl->referenced_name->selected
            ? prefix->vhdl->referenced_name->selected
            : semantic::CompiledDesignResolver { specialization_ }
                  .resolve_vhdl(*prefix->vhdl->referenced_name, prefix->vhdl->scope)
                  .unique();
        // BD2 E1 R1: a signal formal of some callable, asked of the one
        // candidate through the owner indexes.
        const auto selected_record = selected
            ? specialization_.find_declaration(*selected)
            : std::nullopt;
        const bool signal_formal = selected_record
            && selected_record->vhdl != nullptr
            && selected_record->vhdl->object_class
                == semantic::vhdl::ObjectClass::signal
            && subprogram_formal(*selected);
        if (signal_formal) {
            report("FSIM-ELAB-VHATTR-012",
                "the attribute " + expression.text
                    + " of a formal signal parameter cannot be read",
                expression.source);
        }
    }

    void validate_aggregate_actuals(
        const semantic::DeclarationId body,
        const std::vector<std::pair<std::string, semantic::ExpressionId>>& actuals)
    {
        const auto declaration = specialization_.find_declaration(body);
        if (!declaration || declaration->vhdl == nullptr
            || !declaration->vhdl->callable) {
            return;
        }
        const auto& formals = declaration->vhdl->callable->formals;
        std::vector<std::optional<semantic::ExpressionId>> associated(
            formals.size());
        std::size_t positional { };
        for (const auto& [name, actual] : actuals) {
            std::size_t index { };
            if (name.empty()) {
                index = positional++;
            } else {
                const auto base = std::string_view { name }.substr(
                    0U, std::string_view { name }.find_first_of(".("));
                const auto formal = std::ranges::find_if(
                    formals, [&](const auto id) {
                        const auto candidate
                            = specialization_.find_declaration(id);
                        return candidate && candidate->vhdl != nullptr
                            && equal_ignoring_ascii_case(
                                candidate->vhdl->name, base);
                    });
                if (formal == formals.end()
                    || name.find_first_of(".(") != std::string::npos) {
                    continue;
                }
                index = static_cast<std::size_t>(formal - formals.begin());
            }
            if (index < associated.size()) {
                associated[index] = actual;
            }
        }
        for (std::size_t index { }; index < associated.size(); ++index) {
            if (!associated[index]) {
                continue;
            }
            const auto actual = specialization_.find_expression(
                *associated[index]);
            const auto formal = specialization_.find_declaration(
                formals[index]);
            if (!actual || actual->vhdl == nullptr || formal == std::nullopt
                || formal->vhdl == nullptr || !formal->vhdl->subtype
                || actual->vhdl->kind
                    != semantic::vhdl::ExpressionKind::aggregate) {
                continue;
            }
            validate_aggregate(
                *associated[index], *formal->vhdl->subtype);
        }
    }

    // The aggregate actuals and variable formals of a procedure call, for
    // the procedure typing chose (12.5; Statement::resolved_procedure, gate
    // BD2 K5). Whether some procedure accepts the actuals is typing's
    // decision.
    void validate_procedure_call(const semantic::vhdl::Statement& statement)
    {
        if (statement.kind != semantic::vhdl::StatementKind::procedure_call
            || !statement.resolved_procedure) {
            return;
        }
        // Compiler-served STD and IEEE subprograms have overloads the
        // design does not retain (STD.TEXTIO); their calls are left alone.
        const auto declaration = specialization_.find_declaration(*statement.resolved_procedure);
        const auto& scopes = specialization_.design().semantics.scopes();
        if (!declaration || declaration->vhdl == nullptr
            || !declaration->vhdl->scope.valid()
            || declaration->vhdl->scope.value() >= scopes.size()) {
            return;
        }
        if (const auto unit = specialization_.design().find_unit(
                scopes[declaration->vhdl->scope.value()].unit);
            unit && unit->vhdl != nullptr && compiler_served_unit(*unit->vhdl)) {
            return;
        }
        std::vector<std::pair<std::string, semantic::ExpressionId>> actuals;
        for (const auto& association : statement.procedure_arguments) {
            actuals.emplace_back(association.formal
                    ? (association.formal->canonical.empty()
                            ? association.formal->spelling
                            : association.formal->canonical)
                    : std::string { },
                association.actual);
        }
        validate_aggregate_actuals(*statement.resolved_procedure, actuals);
        if (analysis_) {
            validate_variable_formal_actuals(statement);
        }
    }

    // Whether an actual is positively not a variable: a literal or an
    // operator result, or a name of a signal, constant, generic, enumeration
    // literal or generate parameter. A name or form this unit does not
    // classify is not decided (unknown reports nothing).
    bool actual_is_not_variable(
        const semantic::ExpressionId id, const std::size_t depth = 0U) const
    {
        const auto found = specialization_.find_expression(id);
        if (!found || found->vhdl == nullptr) {
            return false;
        }
        const auto& value = *found->vhdl;
        using Kind = semantic::vhdl::ExpressionKind;
        using Form = semantic::vhdl::DeclarationForm;
        switch (value.kind) {
        case Kind::integer_literal:
        case Kind::real_literal:
        case Kind::boolean_literal:
        case Kind::logic_literal:
        case Kind::string_literal:
        case Kind::unary:
        case Kind::binary:
        case Kind::concatenation:
            return true;
        case Kind::aggregate:
            return std::ranges::any_of(value.associations,
                [&](const semantic::vhdl::AggregateAssociation& item) {
                    return item.choices.size() <= 1U
                        && support::with_stack([&] { return actual_is_not_variable(
                            item.value, depth + 1U); });
                });
        case Kind::index:
        case Kind::slice:
            return !value.operands.empty()
                && support::with_stack([&] { return actual_is_not_variable(
                    value.operands.front(), depth + 1U); });
        case Kind::call:
            return value.marker == support::ExpressionMarker::vhdl_member
                && !value.operands.empty()
                && support::with_stack([&] { return actual_is_not_variable(
                    value.operands.front(), depth + 1U); });
        case Kind::name: {
            if (!value.referenced_name || !value.referenced_name->selected) {
                return false;
            }
            const auto declaration = specialization_.find_declaration(
                *value.referenced_name->selected);
            if (!declaration || declaration->vhdl == nullptr) {
                return false;
            }
            const auto form = declaration->vhdl->form;
            if (form == Form::port) {
                return declaration->vhdl->object_class
                    != semantic::vhdl::ObjectClass::variable
                    && declaration->vhdl->object_class
                        != semantic::vhdl::ObjectClass::file;
            }
            return form == Form::signal || form == Form::constant
                || form == Form::generic_constant
                || form == Form::generate_parameter
                || form == Form::enumeration_literal;
        }
        default:
            return false;
        }
    }

    // IEEE 1076-2008 4.2.2.3, 6.5.7.1 (IEEE 1076-1993 2.1.1.1): the actual
    // associated with a formal parameter of class variable is a variable,
    // whatever the formal's mode. This is decided from the actual's kind and
    // the class of the object it names, never from a value.
    void validate_variable_formal_actuals(const semantic::vhdl::Statement& statement)
    {
        // The procedure and the formal of each association that
        // compile-time typing chose (12.5; resolved_formals are positions).
        if (!statement.resolved_procedure
            || statement.resolved_formals.size()
                != statement.procedure_arguments.size()) {
            return;
        }
        const auto declaration
            = specialization_.find_declaration(*statement.resolved_procedure);
        if (!declaration || declaration->vhdl == nullptr
            || !declaration->vhdl->callable) {
            return;
        }
        const auto& formals = declaration->vhdl->callable->formals;
        for (std::size_t position { };
             position < statement.procedure_arguments.size(); ++position) {
            const auto index = statement.resolved_formals[position];
            if (index == semantic::vhdl::no_formal || index >= formals.size()) {
                continue;
            }
            const auto actual = statement.procedure_arguments[position].actual;
            const auto formal = specialization_.find_declaration(formals[index]);
            if (!formal || formal->vhdl == nullptr
                || formal->vhdl->object_class
                    != semantic::vhdl::ObjectClass::variable
                || !actual_is_not_variable(actual)) {
                continue;
            }
            const auto written = specialization_.find_expression(actual);
            report("FSIM-ELAB-VHPROC-018",
                "variable-class procedure formal '" + formal->vhdl->name
                    + "' requires a variable-class actual",
                written && written->vhdl != nullptr ? written->vhdl->source
                                                    : semantic::SourceSpanId { });
        }
    }

    // IEEE 1076-1993 2.1.1.1: before VHDL-2008 a formal of mode out is not
    // read, so an out access formal cannot be dereferenced (`x.f`).
    void validate_out_access_dereference(const semantic::vhdl::Expression& expression)
    {
        if (architecture_.standard >= std::string_view { "2008" }
            || expression.kind != semantic::vhdl::ExpressionKind::name) {
            return;
        }
        const auto dot = expression.text.find('.');
        if (dot == std::string::npos || dot == 0U) {
            return;
        }
        const auto prefix = std::string_view { expression.text }.substr(0U, dot);
        const auto& scopes = specialization_.design().semantics.scopes();
        // BD2 E1 R1: the declarations of this name (design name index); the
        // ones the loop goes on to test.
        const auto passes = [&](const semantic::vhdl::Declaration& declaration) {
            return !(declaration.direction != semantic::vhdl::Direction::output
                || !declaration.subtype
                || (declaration.form != semantic::vhdl::DeclarationForm::variable
                    && declaration.form != semantic::vhdl::DeclarationForm::port)
                || !equal_ignoring_ascii_case(declaration.name, prefix));
        };
        const auto candidates = semantic::checked_find(
            "vhdl_hir_type_validation.cpp:validate_out_access_dereference: "
            "declarations by name",
            [&] {
                std::vector<const semantic::vhdl::Declaration*> actual;
                for (const auto candidate_id : specialization_.design()
                         .vhdl_declarations_named_ignoring_case(prefix)) {
                    const auto* record = specialization_.design()
                                             .vhdl_hir.find_declaration(candidate_id);
                    if (record != nullptr && passes(*record)) {
                        actual.push_back(record);
                    }
                }
                return actual;
            },
            [&] {
                std::vector<const semantic::vhdl::Declaration*> expected;
                for (const auto& declaration :
                    specialization_.design().vhdl_hir.declarations()) {
                    if (passes(declaration)) {
                        expected.push_back(&declaration);
                    }
                }
                return expected;
            });
        for (const auto* candidate_record : candidates) {
            const auto& declaration = *candidate_record;
            const auto* definition = root_definition(*declaration.subtype);
            if (definition == nullptr || definition->form != TypeForm::access) {
                continue;
            }
            for (auto scope = expression.scope; scope.valid() && scope.value() < scopes.size();) {
                if (scope == declaration.scope) {
                    report("FSIM-ELAB-VHACCESS-034",
                        "a VHDL formal of mode out cannot be read to designate an object "
                        "before VHDL-2008",
                        expression.source);
                    return;
                }
                if (!scopes[scope.value()].parent) {
                    break;
                }
                scope = *scopes[scope.value()].parent;
            }
        }
    }

    // The declarations visible for a name: analysis's complete result
    // (12.3, 12.4; gate BE H6), the name lookup only for a name analysis
    // did not resolve, and in verify mode to cross-check it.
    // With `decision`, verify mode compares only what the caller decides
    // from the set (a name lookup stopping at the innermost region misses
    // overloads that are visible, 12.3).
    [[nodiscard]] std::vector<semantic::DeclarationId> visible_declarations(
        const semantic::vhdl::Name& name, const semantic::ScopeId scope,
        const char* const site,
        const std::function<bool(const std::vector<semantic::DeclarationId>&)>&
            decision = { }) const
    {
        std::vector<semantic::DeclarationId> visible;
        if (name.analyzed) {
            visible = name.overloads;
            if (visible.empty() && name.selected) {
                visible.push_back(*name.selected);
            }
        }
        if (name.analyzed && !semantic::lookup_verify_enabled()) {
            return visible;
        }
        const semantic::CompiledDesignResolver resolver { specialization_ };
        auto old = resolver.resolve_vhdl(name, scope).candidates;
        if (!name.analyzed) {
            return old;
        }
        auto keyed = visible;
        std::ranges::sort(keyed);
        std::ranges::sort(old);
        if (decision ? decision(keyed) != decision(old) : keyed != old) {
            std::fprintf(stderr, "%s: '%s' keyed %zu, text %zu\n", site,
                name.spelling.c_str(), keyed.size(), old.size());
            semantic::lookup_mismatch(site);
        }
        return visible;
    }

    void validate_call_arity(const semantic::vhdl::Expression& expression)
    {
        if (expression.kind != semantic::vhdl::ExpressionKind::call
            || !expression.referenced_name || expression.text.empty()
            || expression.marker != support::ExpressionMarker::none
            || expression.text.find('\'') != std::string::npos
            || expression.operands.empty()) {
            return;
        }
        // A call the typing resolved to an implicitly declared STANDARD
        // function (RISING_EDGE on BIT or BOOLEAN, 2008 16.3; 12.5) matches
        // no declared callable, so the visible declared set (here IEEE's
        // STD_ULOGIC overload) cannot refute it.
        if (expression.resolved_standard
                != support::StandardDeclaration::none
            && !expression.resolved_declaration) {
            return;
        }
        // IEEE 1076-2008 4.2: a procedure call is a statement, never an
        // expression.
        const auto only_procedures
            = [&](const std::vector<semantic::DeclarationId>& candidates) {
                  return !candidates.empty()
                      && std::ranges::all_of(candidates, [&](const auto id) {
                             const auto declaration
                                 = specialization_.find_declaration(id);
                             return declaration && declaration->vhdl != nullptr
                                 && declaration->vhdl->callable
                                 && !declaration->vhdl->callable->function;
                         });
              };
        const auto visible = visible_declarations(*expression.referenced_name,
            expression.scope, "vhdl validate_call_arity", only_procedures);
        if (only_procedures(visible)) {
            report("FSIM-ELAB-VHCALL-004",
                "a VHDL procedure cannot be called in an expression",
                expression.source);
            return;
        }
        // Whether a function accepts the actuals (FSIM-VHDL-TYPE-001), and
        // the signal and aggregate actuals of its formals
        // (FSIM-VHDL-ASSOC-002/003), are typing's decisions (gate BD2 K5);
        // the aggregates of the chosen function's formals are checked here.
        if (expression.interpretation != semantic::vhdl::Interpretation::function_call
            || !expression.resolved_declaration) {
            return;
        }
        std::vector<std::pair<std::string, semantic::ExpressionId>> actuals;
        for (std::size_t index { }; index < expression.operands.size(); ++index) {
            actuals.emplace_back(index < expression.argument_names.size()
                    ? expression.argument_names[index]
                    : std::string { },
                expression.operands[index]);
        }
        validate_aggregate_actuals(*expression.resolved_declaration, actuals);
    }

    // IEEE 1076-2019 4.2.1 (1076-2008 4.2.1): a subprogram declared in a
    // declarative part has its body in the same declarative part, a package
    // body's included. A package declaration's subprograms have their bodies
    // in its package body (4.8: FSIM-FE-VHDECL-004), a protected type
    // declaration's in its protected type body (5.6.3: FSIM-FE-VHDECL-005).
    // The body is the one compile-time analysis linked to the declaration
    // (Declaration::completion: the body of the same region with its
    // designator and a profile of the same types, 4.10; gate BD2 E5), or
    // for a generic-mapped copy the copy of its template's body (4.9). An
    // uninstantiated subprogram (a generic subprogram, 4.2.1) is completed
    // by the generic subprogram body analysis linked to it (4.10); the
    // subprogram specification in its own region is part of it, not a
    // declaration of the declarative part.
    void validate_subprogram_bodies(
        const std::function<bool(semantic::ScopeId)>& selected_scope)
    {
        const auto& hir = specialization_.design().vhdl_hir;
        const auto& protected_methods = validation_facts().protected_methods;
        // The regions of the package declarations that are declarative items
        // of the unit (4.7), and the unit's own region when it is a package
        // declaration.
        std::unordered_set<std::uint32_t> package_regions;
        for (const auto& declaration : unit_declarations()) {
            if (declaration.form == semantic::vhdl::DeclarationForm::package_declaration
                && declaration.nested_scope) {
                package_regions.insert(declaration.nested_scope->value());
            }
        }
        if (architecture_.kind == semantic::vhdl::UnitKind::package
            && architecture_.primary_name.empty() && architecture_.scope.valid()) {
            package_regions.insert(architecture_.scope.value());
        }
        using Form = semantic::vhdl::DeclarationForm;
        const auto generic_subprogram = [](const semantic::vhdl::Declaration& declaration) {
            return declaration.form == Form::generic_function_template
                || declaration.form == Form::generic_procedure_template;
        };
        // The subprogram specification of a subprogram, or of an
        // uninstantiated subprogram: the last declaration of its region.
        const auto specification = [&](const semantic::vhdl::Declaration& declaration)
            -> const semantic::vhdl::Declaration* {
            if (!generic_subprogram(declaration)) {
                return declaration.callable ? &declaration : nullptr;
            }
            const auto* const subprogram = declaration.children.empty()
                ? nullptr
                : hir.find_declaration(declaration.children.back());
            return subprogram != nullptr && subprogram->callable ? subprogram : nullptr;
        };
        // The regions of the unit's uninstantiated subprograms.
        std::unordered_set<std::uint32_t> template_regions;
        for (const auto& declaration : unit_declarations()) {
            if (generic_subprogram(declaration) && declaration.nested_scope) {
                template_regions.insert(declaration.nested_scope->value());
            }
        }
        for (const auto& declaration : unit_declarations()) {
            const auto* const subprogram = specification(declaration);
            if (subprogram == nullptr || subprogram->callable->defined
                || (declaration.form != Form::function && declaration.form != Form::procedure
                    && !generic_subprogram(declaration))
                || !selected_scope(declaration.scope)
                || protected_methods.contains(declaration.id.value())
                || package_regions.contains(declaration.scope.value())
                || template_regions.contains(declaration.scope.value())) {
                continue;
            }
            // A copy (4.9) of a natively implemented template subprogram:
            // the compiler provides the template body.
            if (semantic::vhdl_native_of(declaration) != nullptr) {
                continue;
            }
            // A subprogram of a generic-mapped package copy gets its body
            // when the design is elaborated (13.5: the instantiation does not
            // depend on the template body; instantiate_vhdl_package_bodies);
            // compile-time analysis does not require it.
            if (analysis_ && declaration.instance_origin) {
                continue;
            }
            // A subprogram of an interface package's formal copy (6.5.5) is
            // a declaration of the actual instance, whose copy has the body
            // (6.5.7.2); the formal copy never gets one.
            if (formal_copy(declaration.scope)) {
                continue;
            }
            const auto* const completion = declaration.completion
                ? hir.find_declaration(*declaration.completion)
                : nullptr;
            const auto* const body = completion != nullptr
                    && generic_subprogram(*completion) == generic_subprogram(declaration)
                ? specification(*completion)
                : nullptr;
            if (body == nullptr || !body->callable->defined) {
                report("FSIM-ELAB-VHBODY-001",
                    "VHDL subprogram '" + declaration.name
                        + "' is declared without a body in the same declarative part",
                    declaration.source);
            }
        }
    }

    // Whether the type mark of `subtype` denotes STD.TEXTIO's TEXT (16.4):
    // the declaration name analysis stored for it, through aliases (6.6.3),
    // is the native TEXT of the compiler-served TEXTIO package (its stored
    // native identity, never the mark's spelling).
    bool textio_text_mark(const SubtypeIndication& subtype) const
    {
        if (!subtype.written_type_mark || !subtype.written_type_mark->selected) {
            return false;
        }
        auto selected = subtype.written_type_mark->selected;
        std::unordered_set<std::uint32_t> visited;
        while (selected && visited.insert(selected->value()).second) {
            const auto declaration = specialization_.find_declaration(*selected);
            if (!declaration || declaration->vhdl == nullptr) {
                return false;
            }
            if (declaration->vhdl->form != semantic::vhdl::DeclarationForm::alias) {
                const auto* const native = semantic::vhdl_native_of(*declaration->vhdl);
                return native != nullptr
                    && semantic::vhdl_native_provided_type(*native)
                    == semantic::vhdl::ProvidedType::textio_text;
            }
            selected = declaration->vhdl->alias_target
                ? declaration->vhdl->alias_target->selected
                : std::nullopt;
        }
        return false;
    }

    // The VHDL revision of the design unit that contains a scope.
    std::string_view unit_standard(const semantic::ScopeId scope) const
    {
        return unit_standard_indexed(scope);
    }

    std::string_view unit_standard_indexed(const semantic::ScopeId scope) const
    {
        const auto& scopes = specialization_.design().semantics.scopes();
        if (!scope.valid() || scope.value() >= scopes.size()) {
            return architecture_.standard;
        }
        // BD2 E1 R1: the unit by identity.
        const auto unit
            = specialization_.design().find_unit(scopes[scope.value()].unit);
        if (unit && unit->vhdl != nullptr) {
            return unit->vhdl->standard;
        }
        return architecture_.standard;
    }

    // IEEE 1076-2008 10.5.2.1, 10.6.2.1: the value assigned to a target has
    // the target's type, which typing decides (FSIM-VHDL-TYPE-001); an
    // aggregate target's associations are checked here.
    void validate_assignment_type(const semantic::ExpressionId target_id,
        const semantic::ExpressionId value_id, const semantic::SourceSpanId source)
    {
        (void)source;
        const auto target_expression = specialization_.find_expression(target_id);
        if (!target_expression || target_expression->vhdl == nullptr) {
            return;
        }
        if (target_expression->vhdl->kind
            == semantic::vhdl::ExpressionKind::aggregate) {
            // The target aggregate has the composite type of the source
            // value. Its associations are checked against that type just as
            // for an ordinary aggregate expression; each association value
            // is a writable target rather than an element value.
            if (const auto source_type = expression_subtype(value_id)) {
                validate_aggregate(target_id, *source_type);
            } else if (const auto value = specialization_.find_expression(value_id);
                value && value->vhdl != nullptr
                && value->vhdl->kind
                    == semantic::vhdl::ExpressionKind::aggregate) {
                // An aggregate target cannot supply the context needed to
                // determine the type of another unqualified aggregate.
                report("FSIM-ELAB-VHAGG-001",
                    "a VHDL aggregate assigned to an aggregate target requires "
                    "an independently determined array or record type",
                    value->vhdl->source);
            }
        }
    }

    // IEEE 1076-2008 9.3.3: an aggregate in a context that determines its
    // type. Associations are all positional or all named (except a final
    // OTHERS); a choice is given once; each element value has the element
    // type; the elements of a multidimensional array aggregate are
    // aggregates or string literals of one dimension less.
    void validate_aggregate(const semantic::ExpressionId aggregate_id,
        const SubtypeIndication& context, const std::size_t depth = 0U)
    {
        const auto aggregate = specialization_.find_expression(aggregate_id);
        if (!aggregate || aggregate->vhdl == nullptr) {
            return;
        }
        auto expression = *aggregate->vhdl;
        if (depth == 0U
            && expression.kind
                == semantic::vhdl::ExpressionKind::aggregate) {
            if (profile(context).kind
                == ProfileKind::array) {
                // Function-return validation enters this legacy ExpressionId
                // overload. Run the rank-aware array walk here too.
                validate_aggregate(expression, context);
            }
        }
        if (expression.kind == semantic::vhdl::ExpressionKind::call
            && expression.marker == support::ExpressionMarker::vhdl_qualified
            && expression.operands.size() == 1U) {
            const auto operand = specialization_.find_expression(
                expression.operands.front());
            const auto context_kind = profile(
                context).kind;
            const bool aggregate_context
                = context_kind == ProfileKind::array
                || context_kind == ProfileKind::record;
            if (aggregate_context && operand && operand->vhdl != nullptr
                && operand->vhdl->kind
                    == semantic::vhdl::ExpressionKind::aggregate) {
                const auto* context_definition = root_definition(context);
                const auto expected_declaration_scope
                    = context_definition != nullptr
                        && context.type_mark.target.valid()
                    ? type_declaration_scope(*context_definition)
                    : semantic::ScopeId { };
                if (aggregate_element_compatible(
                        context, aggregate_id,
                        expected_declaration_scope)) {
                    const SubtypeIndication* validation_context = &context;
                    std::optional<SubtypeIndication> qualified_context;
                    const bool named_array_aggregate
                        = context_kind == ProfileKind::array
                        && !operand->vhdl->associations.empty()
                        && std::ranges::any_of(
                            operand->vhdl->associations,
                            [](const auto& association) {
                                return !association.positional();
                            });
                    if (named_array_aggregate) {
                        // Named choices establish an unconstrained source
                        // array's bounds. Validate them in that exact source
                        // type context; lowering still checks the packed
                        // extent against the target row width.
                        const auto actual_subtype
                            = expression_subtype(aggregate_id);
                        if (actual_subtype) {
                            const auto expected_profile = profile(context);
                            const auto actual_profile
                                = profile(*actual_subtype);
                            const auto named_choices_fit_index_subtype
                                = !actual_profile.dimensions.empty()
                                && actual_profile.dimensions.front().minimum
                                && actual_profile.dimensions.front().maximum
                                && std::ranges::all_of(
                                    operand->vhdl->associations,
                                    [&](const auto& association) {
                                        const auto& index_range
                                            = actual_profile.dimensions.front();
                                        return !association.choices.empty()
                                            && std::ranges::all_of(
                                                association.choices,
                                                [&](const auto choice) {
                                                    const auto index = bound(
                                                        std::nullopt, choice);
                                                    return index
                                                        && *index >= *index_range.minimum
                                                        && *index <= *index_range.maximum;
                                                });
                                    });
                            const auto expected_type = subtype_type(context);
                            const auto actual_type
                                = subtype_type(*actual_subtype);
                            const auto expected_root = expected_type
                                ? array_root(*expected_type)
                                : std::nullopt;
                            const auto actual_root = actual_type
                                ? array_root(*actual_type)
                                : std::nullopt;
                            const auto* actual_definition = actual_type
                                ? type_definition(*actual_type) : nullptr;
                            const bool unconstrained_actual_type
                                = actual_subtype->constraints.empty()
                                && !actual_subtype->executable_width
                                && actual_type && actual_root
                                && *actual_type == *actual_root
                                && actual_definition != nullptr
                                && actual_definition->form == TypeForm::array
                                && actual_definition->array_dimensions.size()
                                    == 1U
                                && actual_definition->array_dimensions.front()
                                       .unconstrained
                                && !actual_definition->array_dimensions.front()
                                        .constraint;
                            if (expected_profile.kind == ProfileKind::array
                                && actual_profile.kind == ProfileKind::array
                                && expected_profile.dimensions.size() == 1U
                                && actual_profile.dimensions.size() == 1U
                                && unconstrained_actual_type
                                && named_choices_fit_index_subtype
                                && expected_root && actual_root
                                && same_type_root(*expected_root, *actual_root)) {
                                qualified_context = *actual_subtype;
                                validation_context = &*qualified_context;
                            }
                        }
                    }
                    validate_aggregate(
                        *operand->vhdl, *validation_context);
                } else {
                    report(
                        "FSIM-ELAB-VHARRAYAGG-009",
                        "VHDL array aggregate element requires its exact "
                            "contextual subtype",
                        expression.source);
                }
            }
            return;
        }
        // 9.3.2: each character of a string literal is a literal of the
        // element type (BIT, STD_ULOGIC, CHARACTER).
        if (expression.kind == semantic::vhdl::ExpressionKind::string_literal
            && expression.decoded_string && expression.text.starts_with('"')) {
            const auto* array = root_definition(context);
            if (array != nullptr && array->form == TypeForm::array && array->element_subtype) {
                using Provided = semantic::CompiledVhdlProvidedType;
                const auto element = array->element_subtype->provided_type;
                const std::string_view allowed = element == Provided::bit ? "01"
                    : (element == Provided::std_ulogic || element == Provided::std_logic)
                        ? "UX01ZWLH-"
                        : std::string_view { };
                if (!allowed.empty()
                    && !std::ranges::all_of(*expression.decoded_string, [&](const char c) {
                           return allowed.find(c) != std::string_view::npos;
                       })) {
                    report("FSIM-ELAB-VHAGG-019",
                        "a character of a VHDL string literal is not a literal of the "
                        "array element type",
                        expression.source);
                }
            }
            return;
        }
        if (expression.kind != semantic::vhdl::ExpressionKind::aggregate) {
            return;
        }
        // IEEE 1076-2008 9.3.3.3: a named choice of a one-dimensional array
        // aggregate is given once.  Only with `others` do the bounds come
        // from the context, so only then must each choice lie in its range;
        // otherwise the choices give the bounds and the value converts by
        // length.
        {
            const bool has_others = std::ranges::any_of(
                expression.associations, [&](const auto& association) {
                    return association.choice_marker
                        == support::ExpressionMarker::vhdl_others_choice;
                });
            const auto shape = profile(context);
            if (shape.kind == ProfileKind::array && shape.dimensions.size() == 1U) {
                const auto& range = shape.dimensions.front();
                std::set<std::int64_t> chosen;
                for (const auto& association : expression.associations) {
                    for (const auto choice : association.choices) {
                        const auto found = specialization_.find_expression(choice);
                        if (!found || found->vhdl == nullptr
                            || found->vhdl->kind
                                != semantic::vhdl::ExpressionKind::integer_literal) {
                            continue;
                        }
                        const auto value = evaluate_integral(choice);
                        if (!value) {
                            continue;
                        }
                        if (!chosen.insert(*value).second) {
                            report("FSIM-ELAB-VHAGG-013",
                                "a VHDL aggregate choice is given more than once",
                                expression.source);
                            return;
                        }
                        if (has_others && range.constrained && range.minimum
                            && range.maximum
                            && *range.minimum <= *range.maximum
                            && (*value < *range.minimum || *value > *range.maximum)) {
                            report("FSIM-ELAB-VHARRAYAGG-003",
                                "VHDL array aggregate index is outside the contextual range",
                                found->vhdl->source);
                            return;
                        }
                    }
                }
            }
        }
        const auto* definition = root_definition(context);
        if (definition == nullptr
            || (definition->form != TypeForm::array
                && definition->form != TypeForm::record)) {
            return;
        }
        // Component subtype names are resolved where their containing array
        // or record type was declared, separately from an aggregate literal's
        // use scope.
        // A global name fallback is insufficient to establish the owner of
        // a targetless predefined mark; retain owner scope only for a resolved
        // contextual type identity.
        const auto expected_declaration_scope
            = context.type_mark.target.valid()
            ? type_declaration_scope(*definition)
            : semantic::ScopeId { };
        const auto is_others = [&](const semantic::vhdl::AggregateAssociation& association) {
            return choice_is_others(association);
        };
        const auto positional = [&](const semantic::vhdl::AggregateAssociation& association) {
            return association.positional();
        };
        bool any_positional { };
        bool any_named { };
        for (const auto& association : expression.associations) {
            if (positional(association)) {
                any_positional = true;
            } else if (!is_others(association)) {
                any_named = true;
            }
        }
        if (definition->form == TypeForm::array && any_positional && any_named) {
            report("FSIM-ELAB-VHAGG-012",
                "the element associations of a VHDL array aggregate are all positional "
                "or all named",
                expression.source);
            return;
        }
        const auto compatible = [&](const semantic::ExpressionId value,
                                    const SubtypeIndication& element) {
            const auto expression
                = specialization_.find_expression(value);
            if (expression && expression->vhdl != nullptr
                && expression->vhdl->kind
                    == semantic::vhdl::ExpressionKind::string_literal) {
                const auto scope = expression->vhdl->scope;
                // A string literal in an array-valued range association has
                // the enclosing array's context. In an array-of-arrays it
                // can instead have the element array's context.
                return contextual_string_array_value_for(
                           value, context, scope,
                           expected_declaration_scope)
                    || contextual_string_array_value_for(
                        value, element, scope,
                        expected_declaration_scope);
            }
            const auto expected = subtype_operand_type(element, 0U);
            auto actual = operand_type(value);
            if (scalar_class(expected.kind)
                && actual.kind == OperandClass::unknown) {
                const auto found = specialization_.find_expression(value);
                if (found && found->vhdl != nullptr
                    && (found->vhdl->kind == semantic::vhdl::ExpressionKind::unary
                        || found->vhdl->kind == semantic::vhdl::ExpressionKind::binary)) {
                    // `operand_type` intentionally recognizes only a subset of
                    // operators. For an overloaded operator, use its resolved
                    // callable's declared result subtype instead of treating
                    // an unclassified result as compatible with every scalar.
                    bool matching_callable { };
                    if (const auto subtype = function_result_subtype(
                            *found->vhdl, &matching_callable)) {
                        actual = subtype_operand_type(*subtype, 0U);
                    } else if (const auto operator_subtype = operator_result_subtype(
                                   *found->vhdl)) {
                        actual = subtype_operand_type(*operator_subtype, 0U);
                    }
                    // Scalar predefined NOT has the same discrete type as its
                    // BOOLEAN or BIT operand. The array-result rule is handled
                    // by operator_result_subtype.
                    if (actual.kind == OperandClass::unknown
                        && found->vhdl->kind == semantic::vhdl::ExpressionKind::unary
                        && found->vhdl->operator_symbol == support::VhdlOperator::not_
                        && found->vhdl->operands.size() == 1U
                        && !matching_callable) {
                        const auto operand = operand_type(
                            found->vhdl->operands.front());
                        if (operand.kind == OperandClass::enumeration
                            && (operand.provided == semantic::CompiledVhdlProvidedType::boolean
                                || operand.provided == semantic::CompiledVhdlProvidedType::bit)) {
                            actual = operand;
                        }
                    }
                }
            }
            // A relational operation is BOOLEAN (IEEE 1076-2008 9.2.3).
            if (const auto found = specialization_.find_expression(value);
                actual.kind == OperandClass::unknown && found && found->vhdl != nullptr
                && found->vhdl->kind == semantic::vhdl::ExpressionKind::binary
                && predefined_operator(*found->vhdl)
                && support::is_relational(found->vhdl->operator_symbol)) {
                actual = builtin_operand_type(OperandClass::enumeration,
                    semantic::CompiledVhdlProvidedType::boolean);
            }
            return !scalar_class(expected.kind)
                || actual.kind == OperandClass::unknown
                || (!types_conflict(actual, expected));
        };
        if (definition->form == TypeForm::array) {
            if (!definition->element_subtype) {
                return;
            }
            std::set<std::int64_t> chosen;
            for (const auto& association : expression.associations) {
                for (const auto choice : association.choices) {
                    const auto found = specialization_.find_expression(choice);
                    if (!found || found->vhdl == nullptr
                        || found->vhdl->kind != semantic::vhdl::ExpressionKind::integer_literal) {
                        continue;
                    }
                    const auto value = evaluate_integral(choice);
                    if (value && !chosen.insert(*value).second) {
                        report("FSIM-ELAB-VHAGG-013",
                            "a VHDL aggregate choice is given more than once",
                            expression.source);
                        return;
                    }
                }
            }
            const bool multidimensional = definition->array_dimensions.size() > 1U;
            for (const auto& association : expression.associations) {
                const auto value = specialization_.find_expression(association.value);
                if (!value || value->vhdl == nullptr) {
                    continue;
                }
                if (multidimensional) {
                    // Each subaggregate covers the remaining dimension.
                    const auto& inner = definition->array_dimensions[1];
                    if (value->vhdl->kind == semantic::vhdl::ExpressionKind::aggregate
                        && inner.constraint && inner.constraint->left && inner.constraint->right
                        && std::ranges::all_of(value->vhdl->associations,
                            [](const semantic::vhdl::AggregateAssociation& association) {
                                return association.positional();
                            })) {
                        const auto expected = (inner.constraint->descending
                                ? *inner.constraint->left - *inner.constraint->right
                                : *inner.constraint->right - *inner.constraint->left) + 1;
                        if (expected > 0
                            && static_cast<std::int64_t>(value->vhdl->associations.size())
                                != expected) {
                            report("FSIM-ELAB-VHAGG-017",
                                "a subaggregate of a multidimensional VHDL aggregate does not "
                                "match the length of its dimension",
                                value->vhdl->source);
                            return;
                        }
                    }
                    if (value->vhdl->kind != semantic::vhdl::ExpressionKind::aggregate
                        && value->vhdl->kind != semantic::vhdl::ExpressionKind::string_literal) {
                        report("FSIM-ELAB-VHAGG-015",
                            "an element association of a multidimensional VHDL array "
                            "aggregate is an aggregate of one dimension less",
                            expression.source);
                        return;
                    }
                    continue;
                }
                if (value->vhdl->kind == semantic::vhdl::ExpressionKind::aggregate) {
                    support::with_stack([&] { return validate_aggregate(association.value, *definition->element_subtype,
                        depth + 1U); });
                    continue;
                }
                if (positional(association)
                    && positional_array_segment_count(
                        association.value, context,
                        *definition->element_subtype,
                        value->vhdl->scope)) {
                    continue;
                }
                // IEEE 1076-2008 9.3.3.3: an element association whose
                // choices are discrete ranges may give an expression of
                // the aggregate's own array type, whose elements fill the
                // range (`15 downto 12 => v(11 downto 8)`, `11 downto 0 =>
                // c_a`). The segment helpers prove the exact nominal array
                // type and rank; an unknown length is not reported.
                if (!positional(association) && !is_others(association)
                    && (positional_array_segment_count(
                            association.value, context,
                            *definition->element_subtype,
                            value->vhdl->scope)
                        || dynamic_array_segment(
                            association.value, context,
                            *definition->element_subtype,
                            value->vhdl->scope))) {
                    continue;
                }
                // IEEE 1076-2008 9.3.3.3 permits an array-valued range
                // association to provide a zero-length segment for a null
                // choice. The legacy expression-ID validator below only
                // handles positional array segments, so recognize this
                // bounded case before comparing the array value with the
                // scalar element subtype. The shared segment helper proves
                // the exact nominal array type, rank, revision and zero
                // cardinality; require a null contextual range and the
                // aggregate's sole, single binary range choice as well.
                if (!positional(association)
                    && expression.associations.size() == 1U
                    && association.choices.size() == 1U) {
                    const auto choice = specialization_.find_expression(
                        association.choices.front());
                    if (choice && choice->vhdl != nullptr
                        && choice->vhdl->kind
                            == semantic::vhdl::ExpressionKind::binary
                        && choice->vhdl->operands.size() == 2U
                        && (choice->vhdl->range_direction != semantic::vhdl::WrittenRangeDirection::none)) {
                        const auto left = bound(
                            std::nullopt, choice->vhdl->operands[0]);
                        const auto right = bound(
                            std::nullopt, choice->vhdl->operands[1]);
                        const bool null_choice = left && right
                            && (choice->vhdl->range_direction == semantic::vhdl::WrittenRangeDirection::to ? *left > *right
                                : *left < *right);
                        const auto context_profile
                            = profile(context);
                        const bool null_context
                            = context_profile.kind
                                    == ProfileKind::array
                            && context_profile.dimensions.size() == 1U
                            && context_profile.dimensions.front().null_known
                            && context_profile.dimensions.front().null;
                        const auto segment_count = null_choice
                                && null_context
                            ? positional_array_segment_count(
                                  association.value, context,
                                  *definition->element_subtype,
                                  value->vhdl->scope)
                            : std::nullopt;
                        if (segment_count && *segment_count == 0U) {
                            continue;
                        }
                    }
                }
                if (!compatible(association.value, *definition->element_subtype)) {
                    report("FSIM-ELAB-VHAGG-014",
                        "a VHDL aggregate element does not have the element type",
                        value->vhdl->source);
                    return;
                }
            }
            return;
        }
        // 9.3.3.2: OTHERS (or several choices) in a record aggregate stands
        // for at least one element, all of the same type.
        {
            std::vector<bool> covered(definition->record_elements.size(), false);
            std::size_t next { };
            const semantic::vhdl::AggregateAssociation* others = nullptr;
            for (const auto& association : expression.associations) {
                if (positional(association)) {
                    if (next < covered.size()) {
                        covered[next] = true;
                    }
                    ++next;
                    continue;
                }
                if (is_others(association)) {
                    others = &association;
                    continue;
                }
                std::vector<const semantic::vhdl::RecordElement*> named;
                for (const auto choice : association.choices) {
                    const auto found = specialization_.find_expression(choice);
                    if (const auto index = choice_element(*definition,
                            found ? found->vhdl : nullptr, association.choice_spelling)) {
                        covered[*index] = true;
                        named.push_back(&definition->record_elements[*index]);
                    }
                }
                if (named.size() == 1U && !compatible(association.value, named.front()->subtype)) {
                    report("FSIM-ELAB-VHAGG-014",
                        "a VHDL aggregate element does not have the element type",
                        association.source);
                    return;
                }
                if (named.size() > 1U) {
                    const auto first = subtype_operand_type(named.front()->subtype, 0U);
                    if (std::ranges::any_of(named, [&](const auto* element) {
                            const auto type = subtype_operand_type(element->subtype, 0U);
                            return type.kind != first.kind
                                || roots_conflict(type.root, first.root);
                        })) {
                        report("FSIM-ELAB-VHAGG-018",
                            "the elements named by one choice of a VHDL record aggregate "
                            "must have the same type",
                            expression.source);
                        return;
                    }
                }
            }
            if (others != nullptr) {
                std::vector<const semantic::vhdl::RecordElement*> rest;
                for (std::size_t index { }; index < covered.size(); ++index) {
                    if (!covered[index]) {
                        rest.push_back(&definition->record_elements[index]);
                    }
                }
                const bool mixed = !rest.empty() && std::ranges::any_of(rest,
                    [&](const auto* element) {
                        const auto first = subtype_operand_type(rest.front()->subtype, 0U);
                        const auto type = subtype_operand_type(element->subtype, 0U);
                        return type.kind != first.kind || roots_conflict(type.root, first.root);
                    });
                if (rest.empty() || mixed) {
                    report("FSIM-ELAB-VHAGG-018",
                        "OTHERS in a VHDL record aggregate must stand for at least one "
                        "element, all of the same type",
                        expression.source);
                    return;
                }
            }
        }
        std::size_t position { };
        for (const auto& association : expression.associations) {
            const semantic::vhdl::RecordElement* element = nullptr;
            if (positional(association)) {
                if (position < definition->record_elements.size()) {
                    element = &definition->record_elements[position];
                }
                ++position;
            } else if (!is_others(association) && !association.choice_spelling.empty()) {
                const auto choice = association.choices.size() == 1U
                    ? specialization_.find_expression(association.choices.front())
                    : std::nullopt;
                if (const auto index = choice_element(*definition,
                        choice ? choice->vhdl : nullptr, association.choice_spelling)) {
                    element = &definition->record_elements[*index];
                }
            }
            if (element == nullptr) {
                continue;
            }
            const auto value = specialization_.find_expression(association.value);
            if (!value || value->vhdl == nullptr) {
                continue;
            }
            if (value->vhdl->kind == semantic::vhdl::ExpressionKind::aggregate) {
                support::with_stack([&] { return validate_aggregate(association.value, element->subtype, depth + 1U); });
                continue;
            }
            if (!compatible(association.value, element->subtype)) {
                report("FSIM-ELAB-VHAGG-014",
                    "a VHDL aggregate element does not have the element type",
                    value->vhdl->source);
                return;
            }
        }
    }

    bool generate_parameter_name(const std::string_view name) const
    {
        bool found { };
        const auto visit = [&](const auto& self,
                               const std::vector<semantic::vhdl::GenerateRegion>& regions)
            -> void {
            for (const auto& region : regions) {
                found = found || (!region.iterator.empty() && equal_ignoring_ascii_case(region.iterator, name));
                self(self, region.nested);
            }
        };
        visit(visit, architecture_.generates);
        return found;
    }

    // IEEE 1076-2008 10.6.2.1: the target of a variable assignment denotes a
    // variable (not a signal, constant or constant-class formal).
    void validate_variable_target(const semantic::ExpressionId target_id,
        const semantic::SourceSpanId source,
        const bool check_aggregate_names = true)
    {
        if (const auto aggregate = specialization_.find_expression(target_id);
            aggregate && aggregate->vhdl != nullptr
            && aggregate->vhdl->kind
                == semantic::vhdl::ExpressionKind::aggregate) {
            if (check_aggregate_names
                && !aggregate_target_name_is_locally_static(target_id)) {
                report(
                    "FSIM-ELAB-VHASSIGN-005",
                    "each element association of a VHDL variable aggregate "
                    "assignment target must be a locally static name "
                    "(IEEE 1076-2008 10.6.2.1)",
                    aggregate->vhdl->source.valid()
                        ? aggregate->vhdl->source
                        : source);
            }
            for (const auto& association : aggregate->vhdl->associations) {
                validate_variable_target(association.value, source, false);
            }
            return;
        }
        auto prefix_id = target_id;
        for (;;) {
            const auto target = specialization_.find_expression(prefix_id);
            if (!target || target->vhdl == nullptr) {
                return;
            }
            if ((target->vhdl->kind == semantic::vhdl::ExpressionKind::index
                    || target->vhdl->kind == semantic::vhdl::ExpressionKind::slice)
                && !target->vhdl->operands.empty()) {
                prefix_id = target->vhdl->operands.front();
                continue;
            }
            // A selected name (8.3) is checked by the object analysis stored
            // for it: the whole name's (an expanded name) or its prefix's (an
            // element of a record object, `r.f`: Name::selected_parts).
            if (target->vhdl->kind != semantic::vhdl::ExpressionKind::name
                || !target->vhdl->referenced_name
                || (target->vhdl->text.find('.') != std::string::npos
                    && !target->vhdl->referenced_name->selected)) {
                return;
            }
            if (!target->vhdl->referenced_name->selected) {
                // A generate parameter is a constant (11.8); a unit name
                // (typing stored it as a physical literal, 5.2.4.1) is not
                // an object.
                if (generate_parameter_name(target->vhdl->text)
                    || target->vhdl->interpretation
                        == semantic::vhdl::Interpretation::physical_literal) {
                    report("FSIM-ELAB-VHASSIGN-003",
                        "the target of a VHDL variable assignment must be a variable, not '"
                            + target->vhdl->text + "'",
                        source);
                }
                return;
            }
            const auto declaration = specialization_.find_declaration(
                *target->vhdl->referenced_name->selected);
            if (!declaration || declaration->vhdl == nullptr) {
                return;
            }
            using Form = semantic::vhdl::DeclarationForm;
            using Class = semantic::vhdl::ObjectClass;
            const auto& found = *declaration->vhdl;
            const bool not_variable = found.form == Form::signal
                || found.form == Form::constant || found.form == Form::generic_constant
                || found.form == Form::generate_parameter // a constant (11.8)
                || found.form == Form::function || found.form == Form::procedure
                || (found.form == Form::port && found.object_class != Class::variable);
            // An element selected through an access value (8.3: `p.f`, an
            // implicit dereference) is part of the designated object, a
            // variable whatever the access object's class or mode.
            if (target->vhdl->referenced_name->selected_parts != 0U && found.subtype) {
                const auto* const root = root_definition(*found.subtype);
                if (root != nullptr && root->form == TypeForm::access) {
                    return;
                }
            }
            if (not_variable) {
                report("FSIM-ELAB-VHASSIGN-003",
                    "the target of a VHDL variable assignment must be a variable, not '"
                        + found.name + "'",
                    source);
            } else if (found.form == Form::port && found.object_class == Class::variable
                && found.direction == semantic::vhdl::Direction::input) {
                // 6.5.2: a variable parameter of mode in is not updated.
                report("FSIM-ELAB-VHASSIGN-003",
                    "the target of a VHDL variable assignment cannot be '" + found.name
                        + "', an interface variable of mode in",
                    source);
            }
            return;
        }
    }

    // IEEE 1076-2008 5.2.1, 5.3.2.2, 14.4.2: a static initial value lies in
    // its scalar subtype; an INTEGER range lies in the implementation's
    // INTEGER (32 bits before VHDL-2019); an index constraint lies in the
    // index subtype (NATURAL or POSITIVE).
    void validate_declaration_ranges(const semantic::vhdl::Declaration& stored)
    {
        using Form = semantic::vhdl::DeclarationForm;
        const auto& subtype = *stored.subtype;
        const auto bound_value = [&](const std::optional<std::int64_t> value,
                                     const std::optional<semantic::ExpressionId> expression)
            -> std::optional<std::int64_t> {
            if (value && !(analysis_ && expression)) {
                return value;
            }
            return expression ? evaluate_integral(*expression)
                              : std::nullopt;
        };
        const auto type = subtype_operand_type(subtype, 0U);
        // A bare type mark takes its range from the nearest constrained
        // subtype or the integer/physical type definition.
        const semantic::vhdl::RangeConstraint* marked_range = nullptr;
        if (subtype.constraints.empty()
            && (type.kind == OperandClass::integer
                || type.kind == OperandClass::physical)) {
            auto link_type = subtype_type(subtype);
            std::unordered_set<std::uint32_t> visiting;
            while (link_type && visiting.insert(link_type->value()).second) {
                const auto* link = type_definition(*link_type);
                if (link == nullptr) {
                    break;
                }
                if (link->form == TypeForm::subtype
                    || link->form == TypeForm::alias) {
                    if (link->base.constraints.size() == 1U) {
                        marked_range = &link->base.constraints.front();
                        break;
                    }
                    link_type = subtype_type(link->base);
                    continue;
                }
                if ((link->form == TypeForm::scalar
                        || link->form == TypeForm::physical)
                    && link->scalar_range) {
                    marked_range = &*link->scalar_range;
                }
                break;
            }
        }
        if ((type.kind == OperandClass::integer && subtype.constraints.size() == 1U)
            || marked_range != nullptr) {
            const auto& range = marked_range != nullptr
                ? *marked_range
                : subtype.constraints.front();
            const auto left = bound_value(range.left, range.left_expression);
            const auto right = bound_value(range.right, range.right_expression);
            if (left && right) {
                const auto low = std::min(*left, *right);
                const auto high = std::max(*left, *right);
                if (!specialization_.design().vhdl_wide_integer()
                    && type.provided == semantic::CompiledVhdlProvidedType::integer
                    && (low < std::numeric_limits<std::int32_t>::min()
                        || high > std::numeric_limits<std::int32_t>::max())) {
                    report("FSIM-ELAB-VHRANGE-002",
                        "a VHDL INTEGER range exceeds the implementation's 32-bit INTEGER",
                        stored.source);
                    return;
                }
                const bool null_range = range.descending ? *left < *right : *left > *right;
                if ((stored.form == Form::constant || stored.form == Form::variable
                        || stored.form == Form::signal)
                    && stored.initializer && !null_range) {
                    if (const auto value = evaluate_integral(
                            *stored.initializer);
                        value && (*value < low || *value > high)) {
                        report("FSIM-ELAB-VHRANGE-003",
                            "the initial value of VHDL object '" + stored.name
                                + "' is outside its subtype's range",
                            stored.source);
                        return;
                    }
                }
            }
        }
        // Index constraints of the predefined NATURAL/POSITIVE-indexed arrays.
        const auto minimum = standard_array_index_minimum(subtype);
        if (minimum && subtype.constraints.size() == 1U) {
            // A range written as a name (`string(idx)`, `string(x'range)`)
            // has the named range's direction, which only the resolved
            // subtype knows: its bounds alone cannot tell a null range
            // from its reverse (no report when still unknown).
            const auto& written = subtype.constraints.front();
            const auto& resolved = written.direction_from_bounds
                ? specialized_subtype(subtype)
                : subtype;
            const auto& range = resolved.constraints.size() == 1U
                ? resolved.constraints.front() : written;
            const auto left = bound_value(range.left, range.left_expression);
            const auto right = bound_value(range.right, range.right_expression);
            const bool null_range = left && right
                && (range.descending ? *left < *right : *left > *right);
            if (left && right && !null_range && !range.direction_from_bounds
                && std::min(*left, *right) < *minimum) {
                report("FSIM-ELAB-VHARRAY-011",
                    "an index constraint bound of VHDL object '" + stored.name
                        + "' is outside the index subtype",
                    stored.source);
            }
        }
    }

    // IEEE 1076-2019 10.9: each simple expression given as a choice, and
    // each bound of a discrete range given as one, of a case statement (an
    // ordinary or a matching one, and the case statement a selected signal
    // or variable assignment is equivalent to, 10.5.4) is locally static,
    // by the 9.4.2 of the unit's edition (locally_static). A discrete
    // subtype indication or a range attribute name as a choice is not
    // decided here. Reports FSIM-ELAB-VHDLCASE-001 and is false when the
    // choice is not locally static.
    bool locally_static_choice(const semantic::ExpressionId choice)
    {
        const auto found = specialization_.find_expression(choice);
        if (!found || found->vhdl == nullptr) {
            return true;
        }
        const auto& expression = *found->vhdl;
        if (expression.interpretation == semantic::vhdl::Interpretation::type_mark
            || (expression.predefined_attribute
                && (*expression.predefined_attribute
                        == semantic::vhdl::PredefinedAttribute::range
                    || *expression.predefined_attribute
                        == semantic::vhdl::PredefinedAttribute::reverse_range))) {
            return true;
        }
        const bool range = expression.operands.size() == 2U
            && ((expression.kind == semantic::vhdl::ExpressionKind::binary
                    && expression.range_direction
                        != semantic::vhdl::WrittenRangeDirection::none)
                || (expression.kind == semantic::vhdl::ExpressionKind::call
                    && support::vhdl_case_range(expression.marker)));
        const bool is_static = range
            ? locally_static(expression.operands.front())
                && locally_static(expression.operands.back())
            : locally_static(choice);
        if (!is_static) {
            report("FSIM-ELAB-VHDLCASE-001",
                "a VHDL case choice is not a locally static expression "
                "(IEEE 1076-2019 10.9, 9.4.2)",
                expression.source);
        }
        return is_static;
    }

    // IEEE 1076-2019 11.8: the expression of a case generate statement and
    // each simple expression and bound of a discrete range given as one of
    // its choices are globally static (9.4.3), as is the condition of an if
    // generate statement. Reports FSIM-ELAB-GEN-016.
    void validate_generate_staticness(
        const std::vector<semantic::vhdl::GenerateRegion>& regions)
    {
        const auto check = [&](const semantic::ExpressionId id, const char* what) {
            if (globally_static(id)) {
                return;
            }
            const auto found = specialization_.find_expression(id);
            report("FSIM-ELAB-GEN-016",
                std::string { "the " } + what
                    + " is not a globally static expression (IEEE 1076-2019 11.8, 9.4.3)",
                found && found->vhdl != nullptr ? found->vhdl->source
                                                : semantic::SourceSpanId { });
        };
        for (const auto& region : regions) {
            if (region.kind == semantic::vhdl::GenerateKind::selection) {
                if (region.condition) {
                    check(*region.condition, "expression of a VHDL case generate statement");
                }
                for (const auto& alternative : region.alternatives) {
                    if (alternative.is_default) {
                        continue;
                    }
                    for (const auto& choice : alternative.choices) {
                        check(choice.left, "choice of a VHDL case generate alternative");
                        if (choice.right) {
                            check(*choice.right,
                                "choice of a VHDL case generate alternative");
                        }
                    }
                }
            } else if (region.kind == semantic::vhdl::GenerateKind::conditional
                && region.condition) {
                check(*region.condition, "condition of a VHDL if generate statement");
            }
            support::with_stack([&] { validate_generate_staticness(region.nested); });
        }
    }

    // IEEE 1076-2008 10.9: a case expression is discrete or a
    // one-dimensional character array; each choice has its type, lies in
    // its (locally static) subtype, and an array choice has its length.
    void validate_case(const semantic::vhdl::Statement& statement)
    {
        if (statement.kind != semantic::vhdl::StatementKind::selection
            || !statement.condition) {
            return;
        }
        if (statement.matching_case) {
            for (const auto& alternative : statement.alternatives) {
                for (const auto choice : alternative.choices) {
                    if (!alternative.is_default && !locally_static_choice(choice)) {
                        return;
                    }
                }
            }
            return;
        }
        const auto selector_type = operand_type(*statement.condition);
        // A concatenation of BOOLEAN values is an array whose element type
        // is not a character type.
        if (const auto selector = specialization_.find_expression(*statement.condition);
            selector && selector->vhdl != nullptr
            && selector->vhdl->kind == semantic::vhdl::ExpressionKind::binary
            && selector->vhdl->operator_symbol == support::VhdlOperator::concat
            && selector->vhdl->operands.size() == 2U
            && std::ranges::all_of(selector->vhdl->operands, [&](const semantic::ExpressionId id) {
                   const auto type = operand_type(id);
                   return type.kind == OperandClass::enumeration
                       && type.provided == semantic::CompiledVhdlProvidedType::boolean;
               })) {
            report("FSIM-ELAB-VHDLCASE-007",
                "a VHDL case expression must be of a discrete type or a one-dimensional "
                "character array type",
                statement.source);
            return;
        }
        if (selector_type.kind == OperandClass::floating) {
            report("FSIM-ELAB-VHDLCASE-007",
                "a VHDL case expression must be of a discrete type or a one-dimensional "
                "character array type",
                statement.source);
            return;
        }
        // The selector's subtype, when it names an object.
        std::optional<SubtypeIndication> selector_subtype;
        // Whether that subtype's bounds are locally static; bounds that
        // depend on a generic are only globally static (IEEE 1076-2008
        // 9.4.2, 9.4.3).
        bool selector_locally_static = true;
        if (const auto selector = specialization_.find_expression(*statement.condition);
            selector && selector->vhdl != nullptr
            && selector->vhdl->kind == semantic::vhdl::ExpressionKind::name
            && selector->vhdl->referenced_name
            && selector->vhdl->referenced_name->selected) {
            const auto declaration = specialization_.find_declaration(
                *selector->vhdl->referenced_name->selected);
            if (declaration && declaration->vhdl != nullptr && declaration->vhdl->subtype) {
                selector_subtype = specialized_subtype(*declaration->vhdl->subtype);
                // The subtype as declared: an unconstrained generic has its
                // actual's bounds here, which are only globally static.
                const auto written = specialization_.design().find_declaration(
                    *selector->vhdl->referenced_name->selected);
                const auto& indication = written && written->vhdl != nullptr
                        && written->vhdl->subtype
                    ? *written->vhdl->subtype
                    : *declaration->vhdl->subtype;
                if (const auto shape = profile(indication);
                    !shape.dimensions.empty() && !shape.dimensions.front().constrained) {
                    selector_locally_static = false;
                }
                for (const auto& constraint : indication.constraints) {
                    for (const auto bound : { constraint.left_expression,
                             constraint.right_expression }) {
                        if (bound
                            && !vhdl_locally_static_expression(specialization_, *bound)) {
                            selector_locally_static = false;
                        }
                    }
                }
            }
        }
        // The selector subtype's static range: its own constraint, else the
        // constraint of the subtype its type mark names.
        std::optional<std::pair<std::int64_t, std::int64_t>> range;
        if (selector_subtype
            && (selector_type.kind == OperandClass::integer
                || selector_type.kind == OperandClass::enumeration)) {
            auto current = *selector_subtype;
            std::unordered_set<std::uint32_t> visiting;
            while (!range) {
                if (current.constraints.size() == 1U) {
                    const auto& constraint = current.constraints.front();
                    const auto evaluate = [&](const std::optional<std::int64_t> value,
                                              const std::optional<semantic::ExpressionId> id)
                        -> std::optional<std::int64_t> {
                        return value ? value
                            : id ? evaluate_integral(*id)
                                 : std::nullopt;
                    };
                    const auto left = evaluate(constraint.left, constraint.left_expression);
                    const auto right = evaluate(constraint.right, constraint.right_expression);
                    if (left && right) {
                        range = std::pair { std::min(*left, *right), std::max(*left, *right) };
                    }
                    break;
                }
                const bool positive = current.provided_type
                    == semantic::CompiledVhdlProvidedType::positive;
                if (positive
                    || current.provided_type
                        == semantic::CompiledVhdlProvidedType::natural) {
                    range = std::pair {
                        std::int64_t { positive ? 1 : 0 },
                        elaboration_detail::vhdl_integer_maximum(
                            specialization_.design().vhdl_wide_integer()
                                ? 64U
                                : 32U)
                    };
                    break;
                }
                const auto type = subtype_type(current);
                if (!type || !visiting.insert(type->value()).second) {
                    break;
                }
                const auto* definition = type_definition(*type);
                if (definition == nullptr
                    || (definition->form != TypeForm::subtype
                        && definition->form != TypeForm::alias)) {
                    break;
                }
                current = definition->base;
            }
        }
        // A fixed selector length for a one-dimensional array selector.
        std::optional<std::int64_t> selector_length;
        if (selector_subtype && selector_type.kind == OperandClass::array) {
            if (const auto shape = profile(*selector_subtype);
                shape.dimensions.size() == 1U && shape.dimensions.front().constrained
                && !shape.dimensions.front().null
                && shape.dimensions.front().minimum
                && shape.dimensions.front().maximum) {
                selector_length = *shape.dimensions.front().maximum
                    - *shape.dimensions.front().minimum + 1;
            }
        }
        const auto check_value = [&](const semantic::ExpressionId choice) {
            const auto found = specialization_.find_expression(choice);
            if (!found || found->vhdl == nullptr) {
                return true;
            }
            if (found->vhdl->kind == semantic::vhdl::ExpressionKind::string_literal) {
                if (selector_length && selector_locally_static
                    && found->vhdl->decoded_string
                    && static_cast<std::int64_t>(found->vhdl->decoded_string->size())
                        != *selector_length) {
                    report("FSIM-ELAB-VHDLCASE-010",
                        "a VHDL case choice does not have the length of the case expression",
                        found->vhdl->source);
                    return false;
                }
                return true;
            }
            if (found->vhdl->kind == semantic::vhdl::ExpressionKind::name
                && found->vhdl->referenced_name && found->vhdl->referenced_name->selected) {
                const auto declaration = specialization_.find_declaration(
                    *found->vhdl->referenced_name->selected);
                if (declaration && declaration->vhdl != nullptr
                    && (declaration->vhdl->form == semantic::vhdl::DeclarationForm::variable
                        || declaration->vhdl->form == semantic::vhdl::DeclarationForm::signal
                        || declaration->vhdl->form == semantic::vhdl::DeclarationForm::port)) {
                    report("FSIM-ELAB-VHDLCASE-011",
                        "a VHDL case choice must be locally static; it names a "
                        "variable or signal",
                        found->vhdl->source);
                    return false;
                }
            }
            if (!locally_static_choice(choice)) {
                return false;
            }
            const auto type = operand_type(choice);
            if (type.kind != OperandClass::unknown && selector_type.kind != OperandClass::unknown
                && types_conflict(type, selector_type)) {
                report("FSIM-ELAB-VHDLCASE-008",
                    "a VHDL case choice does not have the type of the case expression",
                    found->vhdl->source);
                return false;
            }
            if (range) {
                if (const auto value = evaluate_integral(choice);
                    value && (*value < range->first || *value > range->second)) {
                    report("FSIM-ELAB-VHDLCASE-009",
                        "a VHDL case choice lies outside the subtype of the case expression",
                        found->vhdl->source);
                    return false;
                }
            }
            return true;
        };
        for (const auto& alternative : statement.alternatives) {
            if (alternative.is_default) {
                continue;
            }
            for (const auto choice : alternative.choices) {
                const auto found = specialization_.find_expression(choice);
                if (!found || found->vhdl == nullptr) {
                    continue;
                }
                const bool range_choice = found->vhdl->operands.size() == 2U
                    && ((found->vhdl->kind == semantic::vhdl::ExpressionKind::binary
                            && (found->vhdl->range_direction != semantic::vhdl::WrittenRangeDirection::none))
                        || (found->vhdl->kind == semantic::vhdl::ExpressionKind::call
                            && support::vhdl_case_range(found->vhdl->marker)));
                if (range_choice) {
                    if (!check_value(found->vhdl->operands.front())
                        || !check_value(found->vhdl->operands.back())) {
                        return;
                    }
                    continue;
                }
                if (!check_value(choice)) {
                    return;
                }
            }
        }
    }

    // IEEE 1076-2008 8.4: an indexed name has one index for each dimension
    // of its array prefix, and only an array object is indexed. A chain of
    // indices (`a(1)(2)`, or `a(1, 2)`, which the HIR keeps as a chain) is
    // consumed dimension by dimension through the element types.
    void validate_index_chain(const semantic::ExpressionId outer)
    {
        std::vector<semantic::ExpressionId> indices;
        auto current = outer;
        for (;;) {
            const auto found = specialization_.find_expression(current);
            if (!found || found->vhdl == nullptr) {
                return;
            }
            if (found->vhdl->kind == semantic::vhdl::ExpressionKind::index) {
                if (found->vhdl->operands.size() != 2U) {
                    return;
                }
                const auto index = specialization_.find_expression(
                    found->vhdl->operands.back());
                // A range or subtype name makes a slice, not an element; the
                // prefix of a slice is still an array.
                if (index && index->vhdl != nullptr
                    && index->vhdl->kind == semantic::vhdl::ExpressionKind::binary
                    && (index->vhdl->range_direction != semantic::vhdl::WrittenRangeDirection::none)) {
                    validate_slice_prefix(found->vhdl->operands.front(), found->vhdl->source);
                    if (index->vhdl->operands.size() == 2U) {
                        validate_slice_bounds(found->vhdl->operands.front(),
                            index->vhdl->operands[0], index->vhdl->operands[1],
                            found->vhdl->source);
                    }
                }
                if (!index || index->vhdl == nullptr
                    || (index->vhdl->kind == semantic::vhdl::ExpressionKind::binary
                        && (index->vhdl->range_direction != semantic::vhdl::WrittenRangeDirection::none))
                    || (index->vhdl->kind == semantic::vhdl::ExpressionKind::name
                        && index->vhdl->referenced_name
                        && index->vhdl->referenced_name->selected
                        && [&] {
                               const auto declaration = specialization_.find_declaration(
                                   *index->vhdl->referenced_name->selected);
                               return declaration && declaration->vhdl != nullptr
                                   && (declaration->vhdl->form
                                           == semantic::vhdl::DeclarationForm::type
                                       || declaration->vhdl->form
                                           == semantic::vhdl::DeclarationForm::subtype);
                           }())) {
                    return;
                }
                indices.push_back(found->vhdl->operands.back());
                current = found->vhdl->operands.front();
                continue;
            }
            if (found->vhdl->kind != semantic::vhdl::ExpressionKind::name
                || !found->vhdl->referenced_name
                || !found->vhdl->referenced_name->selected
                || found->vhdl->text.find_first_of(".'") != std::string::npos) {
                return;
            }
            break;
        }
        const auto base = specialization_.find_expression(current);
        const auto declaration = specialization_.find_declaration(
            *base->vhdl->referenced_name->selected);
        using Form = semantic::vhdl::DeclarationForm;
        if (!declaration || declaration->vhdl == nullptr || !declaration->vhdl->subtype
            || (declaration->vhdl->form != Form::variable
                && declaration->vhdl->form != Form::signal
                && declaration->vhdl->form != Form::constant)) {
            return;
        }
        std::ranges::reverse(indices);
        const auto source = specialization_.find_expression(outer);
        auto subtype = specialized_subtype(*declaration->vhdl->subtype);
        std::size_t position { };
        while (position < indices.size()) {
            const auto* definition = root_definition(subtype);
            if (definition == nullptr) {
                // A predefined scalar type (INTEGER, REAL, TIME, BOOLEAN,
                // CHARACTER) has no retained definition.
                const auto type = subtype_operand_type(subtype, 0U);
                if (numeric_class(type.kind)) {
                    report("FSIM-ELAB-VHARRAYSEL-005",
                        "a VHDL indexed name requires an array prefix",
                        source->vhdl->source);
                }
                return;
            }
            if (definition->form != TypeForm::array) {
                const auto type = subtype_operand_type(subtype, 0U);
                if (scalar_class(type.kind)
                    || type.kind == OperandClass::record) {
                    report("FSIM-ELAB-VHARRAYSEL-005",
                        "a VHDL indexed name requires an array prefix",
                        source->vhdl->source);
                }
                return;
            }
            const auto dimensions = definition->array_dimensions.size();
            if (indices.size() - position < dimensions) {
                report("FSIM-ELAB-VHARRAYSEL-005",
                    "a VHDL indexed name requires one index for each array dimension",
                    source->vhdl->source);
                return;
            }
            position += dimensions;
            if (!definition->element_subtype) {
                return;
            }
            subtype = constrained_element(
                subtype, "", *definition->element_subtype);
        }
    }

    // Whether `id` is a simple name of a formal of a subprogram (an
    // interface object of a callable's scope) whose declared subtype is
    // not fully constrained (4.2.2.2: it takes its actual's).
    [[nodiscard]] bool unconstrained_subprogram_formal(const semantic::ExpressionId id) const
    {
        const auto found = specialization_.find_expression(id);
        if (!found || found->vhdl == nullptr
            || found->vhdl->kind != semantic::vhdl::ExpressionKind::name
            || (found->vhdl->referenced_name
                && found->vhdl->referenced_name->selected_parts != 0U)) {
            return false;
        }
        // As the static walk resolves a name (Kind::name).
        const auto declaration_id = found->vhdl->referenced_name
                && found->vhdl->referenced_name->selected
            ? found->vhdl->referenced_name->selected
            : semantic::CompiledDesignResolver { specialization_ }
                  .resolve_expression_name(id)
                  .unique();
        const auto declaration = declaration_id
            ? specialization_.find_declaration(*declaration_id)
            : std::nullopt;
        if (!declaration || declaration->vhdl == nullptr
            || declaration->vhdl->form != semantic::vhdl::DeclarationForm::port
            || !declaration->vhdl->subtype || !dynamically_elaborated(*declaration->vhdl)) {
            return false;
        }
        const auto effective = semantic::CompiledDesignResolver { specialization_ }
                                   .effective_vhdl_subtype(
                                       *declaration->vhdl->subtype, declaration->vhdl->scope);
        return !effective || effective->unconstrained;
    }

    // Whether an expression names an object declared in a subprogram (a
    // formal, a variable, a constant: 14.6) anywhere in it.
    [[nodiscard]] bool names_dynamic_object(
        const semantic::ExpressionId id, const unsigned depth) const
    {
        const auto found = specialization_.find_expression(id);
        if (depth > 64U || !found || found->vhdl == nullptr) {
            return depth > 64U;
        }
        const auto& e = *found->vhdl;
        if (e.kind == semantic::vhdl::ExpressionKind::name
            && e.interpretation != semantic::vhdl::Interpretation::type_mark
            && e.interpretation != semantic::vhdl::Interpretation::enumeration_literal) {
            const auto declaration_id = e.referenced_name && e.referenced_name->selected
                ? e.referenced_name->selected
                : semantic::CompiledDesignResolver { specialization_ }
                      .resolve_expression_name(id)
                      .unique();
            const auto declaration = declaration_id
                ? specialization_.find_declaration(*declaration_id)
                : std::nullopt;
            using Form = semantic::vhdl::DeclarationForm;
            if (declaration && declaration->vhdl != nullptr
                && (declaration->vhdl->form == Form::port
                    || declaration->vhdl->form == Form::variable
                    || declaration->vhdl->form == Form::signal
                    || declaration->vhdl->form == Form::constant
                    || declaration->vhdl->form == Form::file
                    || declaration->vhdl->form == Form::alias)
                && dynamically_elaborated(*declaration->vhdl)) {
                // A subprogram constant whose own initial value names no
                // such object has the same value at every call (audit r49
                // reg/q46_v_k4: `constant k0 := G; constant k := k0`).
                if (declaration->vhdl->form != Form::constant
                    || !declaration->vhdl->initializer
                    || names_dynamic_object(*declaration->vhdl->initializer, depth + 1U)) {
                    return true;
                }
            }
        }
        return std::ranges::any_of(e.operands,
                   [&](const semantic::ExpressionId operand) {
                       return names_dynamic_object(operand, depth + 1U);
                   })
            || std::ranges::any_of(e.associations, [&](const auto& association) {
                   return names_dynamic_object(association.value, depth + 1U);
               });
    }

    // Whether a declaration is elaborated each time a subprogram is called
    // (14.6 b)): it is declared within a subprogram.
    [[nodiscard]] bool dynamically_elaborated(
        const semantic::vhdl::Declaration& declaration) const
    {
        const auto& design = specialization_.design();
        const auto& scopes = design.semantics.scopes();
        auto scope = declaration.scope;
        while (scope.valid() && scope.value() < scopes.size()) {
            if (design.callable_of_scope(scope)) {
                return true;
            }
            const auto parent = scopes[scope.value()].parent;
            if (!parent) {
                break;
            }
            scope = *parent;
        }
        return false;
    }

    // IEEE 1076-2008 6.6.2 c), 8.1 (1076-1993 4.3.3.1, 6.1): the name an
    // object alias declaration aliases is a static name: each expression
    // in it (an index, a slice's bounds) is a static expression, locally
    // (9.4.2) or globally (9.4.3) static, and no access value in it is
    // dereferenced, explicitly or implicitly. A globally static primary
    // denotes no dynamically elaborated object (9.4.3, 14.6): not a
    // subprogram's formal, nor its own constant unless that is locally
    // static. (Audit r43: `alias e : character is v(k)` of formals v and k
    // was accepted, its element chosen at each use; nvc "aliased name is
    // not static", xsim VRFC 10-8737.) A name form not decided here (a
    // range attribute as an index, a call) reports nothing. Reports
    // FSIM-ELAB-VHALIAS-005.
    void validate_alias_static_name(const semantic::vhdl::Declaration& alias)
    {
        using Kind = semantic::vhdl::ExpressionKind;
        const auto static_expression = [&](const semantic::ExpressionId id) {
            if (locally_static(id)) {
                return true;
            }
            const bool saved = exclude_dynamic_;
            exclude_dynamic_ = true;
            const bool result = globally_static(id);
            exclude_dynamic_ = saved;
            return result;
        };
        // A range attribute (`v(s'range)`) names a discrete range, not an
        // expression: not decided here.
        const auto range_attribute = [&](const semantic::ExpressionId id) {
            const auto found = specialization_.find_expression(id);
            return found && found->vhdl != nullptr
                && found->vhdl->kind == Kind::call
                && (found->vhdl->predefined_attribute
                        == semantic::vhdl::PredefinedAttribute::range
                    || found->vhdl->predefined_attribute
                        == semantic::vhdl::PredefinedAttribute::reverse_range);
        };
        // An index (or slice bound) of a view of a part (`xv(0)` of `alias xv
        // : iarr(len - 1 downto 0) is w`) analysis rewrote into the part's
        // index, part'LEFT +/- (i - view'LEFT), a conditional on 'ASCENDING
        // when a direction is not static (complete_part_alias_names,
        // view_index). Each node it built has the indexed name's own source;
        // the name as written is the view's, and only the index written in
        // it is judged (8.1): the view's bounds were fixed when the alias was
        // elaborated (14.4.2.6) and the part's name was judged with its own
        // alias (audit r45 A1, A2: the copied bound `len` made the name not
        // static).
        const auto written_index_static = [&](const auto& self, const semantic::ExpressionId id,
                                              const semantic::SourceSpanId name_source,
                                              const unsigned depth) -> bool {
            const auto found = specialization_.find_expression(id);
            if (depth > 64U || !found || found->vhdl == nullptr
                || !name_source.valid() || found->vhdl->source != name_source) {
                return range_attribute(id) || static_expression(id);
            }
            const auto& made = *found->vhdl;
            const auto generated = [&](const semantic::ExpressionId operand, const Kind kind) {
                const auto node = specialization_.find_expression(operand);
                return node && node->vhdl != nullptr && node->vhdl->source == name_source
                    && node->vhdl->kind == kind;
            };
            switch (made.kind) {
            case Kind::conditional:
                // The condition reads 'ASCENDING of the view and the part.
                return made.operands.size() == 3U
                    && self(self, made.operands[1], name_source, depth + 1U)
                    && self(self, made.operands[2], name_source, depth + 1U);
            case Kind::binary:
                if (made.operands.size() != 2U) {
                    return static_expression(id);
                }
                // part'LEFT +/- position: the position (built, a binary).
                if (generated(made.operands[1], Kind::binary)) {
                    return self(self, made.operands[1], name_source, depth + 1U);
                }
                // The position, index - view'LEFT: the index.
                return self(self, made.operands[0], name_source, depth + 1U);
            case Kind::call:
                // T'POS / T'VAL of an enumeration index's position: its
                // argument.
                if (made.operands.size() == 2U
                    && (made.predefined_attribute == semantic::vhdl::PredefinedAttribute::pos
                        || made.predefined_attribute
                            == semantic::vhdl::PredefinedAttribute::val)) {
                    return self(self, made.operands[1], name_source, depth + 1U);
                }
                // 'LEFT of the view or the part.
                return true;
            case Kind::integer_literal:
            case Kind::unary:
                // A folded index, a negative literal.
                return true;
            default:
                return static_expression(id);
            }
        };
        const auto static_name = [&](const auto& self, const semantic::ExpressionId id,
                                     const unsigned depth) -> bool {
            const auto found = specialization_.find_expression(id);
            if (depth > 64U || !found || found->vhdl == nullptr) {
                return true;
            }
            const auto& name = *found->vhdl;
            if (name.implicit_dereferences != 0U
                || name.marker == support::ExpressionMarker::vhdl_dereference) {
                return false;
            }
            switch (name.kind) {
            case Kind::index:
            case Kind::slice: {
                if (name.operands.empty() || !self(self, name.operands.front(), depth + 1U)) {
                    return name.operands.empty();
                }
                return std::all_of(name.operands.begin() + 1, name.operands.end(),
                    [&](const semantic::ExpressionId operand) {
                        return written_index_static(
                            written_index_static, operand, name.source, 0U);
                    });
            }
            case Kind::call:
                return name.marker != support::ExpressionMarker::vhdl_member
                    || name.operands.empty() || self(self, name.operands.front(), depth + 1U);
            default:
                return true;
            }
        };
        if (!static_name(static_name, *alias.initializer, 0U)) {
            // A subprogram's own constant with a globally static initial
            // value that names no dynamically elaborated object: not static
            // (9.4.3: it is dynamically elaborated; 9.4.2 b)), accepted with
            // a warning as other tools accept it (owner Q-R45-A5).
            lenient_constants_ = true;
            const bool lenient = static_name(static_name, *alias.initializer, 0U);
            lenient_constants_ = false;
            if (lenient) {
                warn("FSIM-ELAB-VHALIAS-006",
                    "the name VHDL alias '" + alias.name
                        + "' aliases is not a static name: an index or bound in it is a "
                          "constant declared in a subprogram, which is elaborated with "
                          "each call (IEEE 1076-2008 6.6.2, 8.1, 9.4.3, 14.6); accepted, "
                          "the element named when the alias is elaborated",
                    alias.source);
                return;
            }
            report("FSIM-ELAB-VHALIAS-005",
                "the name VHDL alias '" + alias.name
                    + "' aliases is not a static name: an index or bound in it is not a "
                      "static expression, or it dereferences an access value "
                      "(IEEE 1076-2008 6.6.2, 8.1, 9.4)",
                alias.source);
        }
    }

    void validate_object_alias(const semantic::vhdl::Declaration& alias)
    {
        const auto* alias_definition = root_definition(*alias.subtype);
        if (architecture_.standard < std::string_view { "2008" }
            && alias_definition != nullptr && alias_definition->form == TypeForm::array
            && alias_definition->array_dimensions.size() > 1U) {
            report("FSIM-ELAB-VHALIAS-001",
                "an object alias of a multidimensional array is not allowed before "
                "VHDL-2008",
                alias.source);
            return;
        }
        if (!alias.alias_target->selected) {
            return;
        }
        const auto target = specialization_.find_declaration(*alias.alias_target->selected);
        using Form = semantic::vhdl::DeclarationForm;
        // IEEE 1076-1993 4.3.3: only an object alias has a subtype
        // indication; a type cannot be aliased as an object.
        if (target && target->vhdl != nullptr
            && (target->vhdl->form == Form::type || target->vhdl->form == Form::subtype)) {
            report("FSIM-ELAB-VHALIAS-004",
                "a VHDL alias with a subtype indication must denote an object, not a type",
                alias.source);
            return;
        }
        if (!target || target->vhdl == nullptr || !target->vhdl->subtype
            || (target->vhdl->form != Form::signal && target->vhdl->form != Form::variable
                && target->vhdl->form != Form::constant && target->vhdl->form != Form::port
                && target->vhdl->form != Form::generic_constant)) {
            return;
        }
        // 6.6.2: an array alias has a matching element for each element of
        // the named object.
        if (alias.initializer) {
            const auto slice = specialization_.find_expression(*alias.initializer);
            if (slice && slice->vhdl != nullptr
                && slice->vhdl->kind == semantic::vhdl::ExpressionKind::slice
                && slice->vhdl->operands.size() == 3U) {
                const auto low = evaluate_integral(slice->vhdl->operands[1]);
                const auto high = evaluate_integral(slice->vhdl->operands[2]);
                std::optional<std::int64_t> alias_length;
                for (const auto& constraint : alias.subtype->constraints) {
                    if (constraint.kind != semantic::vhdl::RangeKind::array_index) {
                        continue;
                    }
                    const auto left = constraint.left ? constraint.left
                        : constraint.left_expression
                        ? evaluate_integral(*constraint.left_expression)
                        : std::nullopt;
                    const auto right = constraint.right ? constraint.right
                        : constraint.right_expression
                        ? evaluate_integral(*constraint.right_expression)
                        : std::nullopt;
                    if (left && right) {
                        alias_length = std::max<std::int64_t>(
                            0, (constraint.descending ? *left - *right : *right - *left) + 1);
                    }
                    break;
                }
                if (low && high && alias_length) {
                    const auto slice_length = std::max<std::int64_t>(0,
                        std::max(*low, *high) - std::min(*low, *high) + 1);
                    if (slice_length != *alias_length) {
                        report("FSIM-ELAB-VHALIAS-003",
                            "VHDL alias '" + alias.name
                                + "' does not have one element for each element of the named object",
                            alias.source);
                        return;
                    }
                }
            }
        }
        // 6.6.2 c) 2), 14.4.2.6 (1076-1993 4.3.3.1, 12.3.1.5): an alias of
        // a whole array object whose subtype indication defines index
        // ranges views the object with them, and has a matching element
        // for each element of the object: each such index range has the
        // length of the object's. Checked here when both are static; an
        // object whose range only the elaboration of a call gives (an
        // unconstrained formal) is checked when the alias is elaborated
        // (Lowerer::lower_hir_vhdl_alias_element_check).
        if (!alias.initializer) {
            const auto lengths = [&](const SubtypeIndication& written,
                                     const semantic::ScopeId scope) {
                std::vector<std::optional<std::int64_t>> result;
                const auto& effective = specialized_subtype(written, scope);
                for (const auto& constraint : effective.constraints) {
                    if (constraint.kind != semantic::vhdl::RangeKind::array_index) {
                        continue;
                    }
                    const auto left = constraint.left ? constraint.left
                        : constraint.left_expression
                        ? evaluate_integral(*constraint.left_expression)
                        : std::nullopt;
                    const auto right = constraint.right ? constraint.right
                        : constraint.right_expression
                        ? evaluate_integral(*constraint.right_expression)
                        : std::nullopt;
                    result.push_back(left && right && !constraint.direction_from_bounds
                            ? std::optional { std::max<std::int64_t>(0,
                                  (constraint.descending ? *left - *right : *right - *left) + 1) }
                            : std::nullopt);
                }
                return result;
            };
            const auto viewed = lengths(*alias.subtype, alias.scope);
            const auto object = lengths(*target->vhdl->subtype, target->vhdl->scope);
            if (viewed.size() == object.size()) {
                for (std::size_t dimension { }; dimension < viewed.size(); ++dimension) {
                    if (viewed[dimension] && object[dimension]
                        && *viewed[dimension] != *object[dimension]) {
                        report("FSIM-ELAB-VHALIAS-003",
                            "VHDL alias '" + alias.name
                                + "' does not have one element for each element of the named object",
                            alias.source);
                        return;
                    }
                }
            }
        }
        // An element or slice target has the type of that name.
        const auto expected = alias.initializer
            ? operand_type(*alias.initializer)
            : subtype_operand_type(*target->vhdl->subtype, 0U);
        const auto given = subtype_operand_type(*alias.subtype, 0U);
        if ((scalar_class(expected.kind) || scalar_class(given.kind))
            && expected.kind != OperandClass::unknown && given.kind != OperandClass::unknown
            && types_conflict(expected, given)) {
            report("FSIM-ELAB-VHALIAS-002",
                "the subtype of VHDL alias '" + alias.name
                    + "' does not have the type of the aliased object",
                alias.source);
        }
    }

    // The bound expressions and direction of a slice name, kept as a slice
    // or as an index whose argument is a range.
    struct SliceBounds {
        semantic::ExpressionId left;
        semantic::ExpressionId right;
        bool descending { };
    };
    std::optional<SliceBounds> slice_bounds(
        const semantic::vhdl::Expression& target) const
    {
        if (target.kind == semantic::vhdl::ExpressionKind::slice
            && target.operands.size() == 3U) {
            return SliceBounds { target.operands[1U], target.operands[2U],
                target.range_direction == semantic::vhdl::WrittenRangeDirection::downto };
        }
        if (target.kind != semantic::vhdl::ExpressionKind::index
            || target.operands.size() != 2U) {
            return std::nullopt;
        }
        const auto range = specialization_.find_expression(target.operands[1U]);
        if (!range || range->vhdl == nullptr
            || range->vhdl->kind != semantic::vhdl::ExpressionKind::binary
            || (range->vhdl->range_direction == semantic::vhdl::WrittenRangeDirection::none)
            || range->vhdl->operands.size() != 2U) {
            return std::nullopt;
        }
        return SliceBounds { range->vhdl->operands[0U],
            range->vhdl->operands[1U], range->vhdl->range_direction == semantic::vhdl::WrittenRangeDirection::downto };
    }

    // Return the subtype determined by a slice target. When its bounds are
    // dynamic, retain the symbolic outer range so aggregate element checking
    // remains contextual without asserting a whole-prefix length. Keep the
    // prefix's nested element constraints while replacing only the
    // selected outer array range (IEEE 1076-2008 9.3.3.3).
    std::optional<SubtypeIndication> slice_assignment_context(
        const semantic::ExpressionId target_id) const
    {
        const auto target = specialization_.find_expression(target_id);
        if (!target || target->vhdl == nullptr
            || target->vhdl->operands.empty()) {
            return std::nullopt;
        }
        const auto bounds = slice_bounds(*target->vhdl);
        if (!bounds) {
            return std::nullopt;
        }
        const auto [left, right, descending] = *bounds;
        const auto low = evaluate_integral(left);
        const auto high = evaluate_integral(right);
        auto context = expression_subtype(target->vhdl->operands.front());
        if (!context) {
            const auto prefix = specialization_.find_expression(
                target->vhdl->operands.front());
            if (prefix && prefix->vhdl != nullptr
                && prefix->vhdl->referenced_name
                && prefix->vhdl->referenced_name->selected) {
                const auto declaration = specialization_.find_declaration(
                    *prefix->vhdl->referenced_name->selected);
                if (declaration && declaration->vhdl != nullptr
                    && declaration->vhdl->subtype) {
                    context = specialized_subtype(
                        *declaration->vhdl->subtype);
                }
            }
        }
        if (!context) {
            return std::nullopt;
        }
        // The prefix may be an access value, implicitly dereferenced (8.1):
        // the slice is one of the designated array, a STRING for a LINE.
        if (const auto* const root = root_definition(*context);
            root != nullptr && root->form == TypeForm::access) {
            if (!root->designated_subtype) {
                return std::nullopt;
            }
            context = specialized_subtype(*root->designated_subtype);
        } else if (root == nullptr
            && subtype_operand_type(*context, 0U).kind == OperandClass::access) {
            context = SubtypeIndication { };
            context->type_mark.spelling = "std.standard.string";
            context->provided_type = semantic::CompiledVhdlProvidedType::string;
            if (const auto row = semantic::standard_declaration_of(
                    semantic::CompiledVhdlProvidedType::string)) {
                semantic::vhdl::set_standard_mark(*context, *row);
            }
        }
        RangeConstraint selected_range;
        selected_range.kind = semantic::vhdl::RangeKind::array_index;
        selected_range.left = low;
        selected_range.right = high;
        selected_range.left_expression = left;
        selected_range.right_expression = right;
        selected_range.descending = descending;
        selected_range.null = low && high
            && (descending ? *low < *high : *low > *high);
        selected_range.source = target->vhdl->source;
        const auto outer_range = std::ranges::find_if(
            context->constraints, [](const RangeConstraint& constraint) {
                return constraint.kind
                    == semantic::vhdl::RangeKind::array_index;
            });
        if (outer_range != context->constraints.end()) {
            *outer_range = std::move(selected_range);
        } else {
            context->constraints.insert(
                context->constraints.begin(), std::move(selected_range));
        }
        context->unconstrained = false;
        context->executable_width.reset();
        return context;
    }

    // IEEE 1076-2008 10.6.2.1: a slice target and an aggregate or string
    // value; the value has the target's element type and, when both are
    // static, its length.
    void validate_slice_assignment(const semantic::ExpressionId target_id,
        const semantic::ExpressionId value_id, const semantic::SourceSpanId source)
    {
        const auto target = specialization_.find_expression(target_id);
        if (!target || target->vhdl == nullptr || target->vhdl->operands.empty()) {
            return;
        }
        const auto bounds = slice_bounds(*target->vhdl);
        if (!bounds) {
            return;
        }
        const auto [left, right, descending] = *bounds;
        validate_slice_prefix(target->vhdl->operands.front(), source);
        if (const auto context = slice_assignment_context(target_id)) {
            validate_aggregate(value_id, *context);
        }
        const auto low = evaluate_integral(left);
        const auto high = evaluate_integral(right);
        if (!low || !high) {
            return;
        }
        const auto length = descending
            ? (*low >= *high ? *low - *high + 1 : 0)
            : (*high >= *low ? *high - *low + 1 : 0);
        const auto value = specialization_.find_expression(value_id);
        if (!value || value->vhdl == nullptr) {
            return;
        }
        std::optional<std::int64_t> value_length;
        if (value->vhdl->kind == semantic::vhdl::ExpressionKind::string_literal
            && value->vhdl->decoded_string) {
            value_length = static_cast<std::int64_t>(value->vhdl->decoded_string->size());
        } else if (value->vhdl->kind == semantic::vhdl::ExpressionKind::aggregate
            && !value->vhdl->associations.empty()
            && std::ranges::all_of(value->vhdl->associations,
                [](const semantic::vhdl::AggregateAssociation& association) {
                    return association.positional();
                })) {
            value_length = static_cast<std::int64_t>(value->vhdl->associations.size());
        }
        if (value_length && *value_length != length) {
            report("FSIM-ELAB-VHASSIGN-004",
                "the value assigned to a VHDL slice does not have the slice's length",
                source);
        }
    }

    // IEEE 1076-2008 10.13: the value of a return statement has the
    // function's result type.
    void validate_return_value(const semantic::vhdl::Statement& statement)
    {
        const auto& scopes = specialization_.design().semantics.scopes();
        // BD2 E1 R1: the nearest enclosing function body, walking the scope
        // chain once (the callable of each scope by index; the statement's
        // own scope first, then each parent).
        const semantic::vhdl::Declaration* function = nullptr;
        {
            auto scope = statement.scope;
            for (std::size_t depth { };
                 scope.valid() && scope.value() < scopes.size()
                 && depth <= scopes.size();
                 ++depth) {
                if (const auto callable
                    = specialization_.design().callable_of_scope(scope)) {
                    const auto* declaration
                        = specialization_.design().vhdl_hir.find_declaration(
                            *callable);
                    if (declaration != nullptr && declaration->callable
                        && declaration->callable->function
                        && declaration->callable->return_type
                        && declaration->nested_scope) {
                        function = declaration;
                        break;
                    }
                }
                if (!scopes[scope.value()].parent) {
                    break;
                }
                scope = *scopes[scope.value()].parent;
            }
        }
        if (function == nullptr) {
            return;
        }
        // An aggregate result takes the function's result subtype.
        validate_aggregate(*statement.value, *function->callable->return_type);
        const auto expected = subtype_operand_type(*function->callable->return_type, 0U);
        const auto given = operand_type(*statement.value);
        if (scalar_class(expected.kind) && scalar_class(given.kind)
            && types_conflict(given, expected)) {
            report("FSIM-ELAB-VHRETURN-001",
                "the value of a VHDL return statement does not have the function's "
                "result type",
                statement.source);
        }
    }

    void validate_slice_prefix(const semantic::ExpressionId prefix_id,
        const semantic::SourceSpanId source)
    {
        const auto prefix = specialization_.find_expression(prefix_id);
        if (!prefix || prefix->vhdl == nullptr
            || prefix->vhdl->kind != semantic::vhdl::ExpressionKind::name
            || !prefix->vhdl->referenced_name || !prefix->vhdl->referenced_name->selected
            || prefix->vhdl->text.find_first_of(".'") != std::string::npos) {
            return;
        }
        const auto declaration = specialization_.find_declaration(
            *prefix->vhdl->referenced_name->selected);
        using Form = semantic::vhdl::DeclarationForm;
        if (!declaration || declaration->vhdl == nullptr || !declaration->vhdl->subtype
            || (declaration->vhdl->form != Form::variable
                && declaration->vhdl->form != Form::signal
                && declaration->vhdl->form != Form::constant)) {
            return;
        }
        const auto type = subtype_operand_type(*declaration->vhdl->subtype, 0U);
        if (scalar_class(type.kind) || type.kind == OperandClass::record) {
            report("FSIM-ELAB-VHARRAYSEL-005",
                "a VHDL slice requires a one-dimensional array prefix", source);
        }
    }

    // IEEE 1076-1993 6.5: the bounds of a slice's discrete range have one
    // type, the index type of the prefix.
    // The type of an array dimension's explicitly named index subtype.
    OperandType index_operand_type(const semantic::vhdl::ArrayDimension& dimension,
        const semantic::ScopeId scope) const
    {
        const auto& index_name = dimension.index_subtype;
        if (index_name.selected) {
            const auto index_declaration = specialization_.find_declaration(*index_name.selected);
            if (index_declaration && index_declaration->vhdl != nullptr
                && index_declaration->vhdl->declared_type) {
                SubtypeIndication index;
                index.type_mark.spelling = index_name.spelling;
                index.type_mark.target = *index_declaration->vhdl->declared_type;
                return subtype_operand_type(index, 0U);
            }
            return { };
        }
        using Provided = semantic::CompiledVhdlProvidedType;
        const auto provided = provided_type(index_name, scope);
        if (provided == Provided::character || provided == Provided::boolean
            || provided == Provided::bit) {
            return builtin_operand_type(OperandClass::enumeration, provided);
        }
        return { };
    }

    // IEEE 1076-2008 5.3.2.2: each discrete range of an index constraint
    // has the type of the corresponding index.
    void validate_index_constraint_types(const semantic::vhdl::Declaration& declaration)
    {
        if (!declaration.subtype) {
            return;
        }
        const auto* array = root_definition(*declaration.subtype);
        if (array == nullptr || array->form != TypeForm::array
            || declaration.subtype->constraints.size() != array->array_dimensions.size()) {
            return;
        }
        for (std::size_t index { }; index < array->array_dimensions.size(); ++index) {
            const auto index_type = index_operand_type(
                array->array_dimensions[index], type_declaration_scope(*array));
            const auto& range = declaration.subtype->constraints[index];
            if (index_type.kind != OperandClass::integer
                && index_type.kind != OperandClass::enumeration) {
                continue;
            }
            bool conflict { };
            const auto bound_type = [&](const std::optional<std::int64_t> value,
                                        const std::optional<semantic::ExpressionId> id) {
                return id ? operand_type(*id)
                    : value ? OperandType { OperandClass::integer, { } }
                            : OperandType { };
            };
            for (const auto& type : { bound_type(range.left, range.left_expression),
                     bound_type(range.right, range.right_expression) }) {
                conflict = conflict
                    || (type.kind != OperandClass::unknown && types_conflict(type, index_type));
            }
            if (conflict) {
                report("FSIM-ELAB-VHRANGE-001",
                    "the bounds of a VHDL index constraint must have the index type",
                    range.source.valid() ? range.source : declaration.source);
                return;
            }
        }
    }

    void validate_slice_bounds(const semantic::ExpressionId prefix_id,
        const semantic::ExpressionId left_id, const semantic::ExpressionId right_id,
        const semantic::SourceSpanId source)
    {
        const auto left = operand_type(left_id);
        const auto right = operand_type(right_id);
        if (known_class(left.kind) && known_class(right.kind)
            && types_conflict(left, right)) {
            report("FSIM-ELAB-VHRANGE-001",
                "the bounds of a VHDL range must have the same type", source);
            return;
        }
        const auto prefix = specialization_.find_expression(prefix_id);
        if (!prefix || prefix->vhdl == nullptr
            || prefix->vhdl->kind != semantic::vhdl::ExpressionKind::name
            || !prefix->vhdl->referenced_name || !prefix->vhdl->referenced_name->selected) {
            return;
        }
        const auto declaration = specialization_.find_declaration(
            *prefix->vhdl->referenced_name->selected);
        if (!declaration || declaration->vhdl == nullptr || !declaration->vhdl->subtype) {
            return;
        }
        const auto* array = root_definition(*declaration->vhdl->subtype);
        if (array == nullptr || array->form != TypeForm::array
            || array->array_dimensions.size() != 1U) {
            return;
        }
        const auto& index_name = array->array_dimensions.front().index_subtype;
        const auto index_declaration = index_name.selected
            ? specialization_.find_declaration(*index_name.selected)
            : std::nullopt;
        if (!index_declaration || index_declaration->vhdl == nullptr
            || !index_declaration->vhdl->declared_type) {
            return;
        }
        SubtypeIndication index;
        index.type_mark.spelling = index_name.spelling;
        index.type_mark.target = *index_declaration->vhdl->declared_type;
        const auto index_type = subtype_operand_type(index, 0U);
        if (index_type.kind != OperandClass::integer
            && index_type.kind != OperandClass::enumeration) {
            return;
        }
        for (const auto& bound : { left, right }) {
            if (known_class(bound.kind) && known_class(index_type.kind)
                && types_conflict(bound, index_type)) {
                report("FSIM-ELAB-VHRANGE-001",
                    "a VHDL slice range must have the index type of its prefix",
                    source);
                return;
            }
        }
    }

    // IEEE 1076-2008 9.2.6-9.2.8: the predefined adding, multiplying,
    // remainder and exponentiation operators apply only to numeric operands.
    void validate_predefined_operator(const semantic::vhdl::Expression& expression)
    {
        // Only a node typing left unmodeled comes here (no operation was
        // chosen for it): its written operator (Expression::operator_symbol,
        // gate BD2 E7) names the predefined operator it is checked as.
        using Op = support::VhdlOperator;
        const auto operation = expression.operator_symbol;
        const bool logical = support::is_logical(operation) || operation == Op::not_;
        bool predefined = predefined_operator(expression);
        if (logical && !predefined) {
            bool matching_callable { };
            (void)function_result_subtype(expression, &matching_callable);
            predefined = !matching_callable;
        }
        if (!predefined
            || expression.builtin_operator
                != semantic::vhdl::BuiltinOperatorIdentity::none) {
            return;
        }
        const auto reject = [&] {
            report("FSIM-ELAB-VHOPER-001",
                "the predefined VHDL operator \""
                    + std::string { support::vhdl_operator_text(operation) }
                    + "\" is not defined for these operand types",
                expression.source);
        };
        // IEEE 1076-2008 9.2.2 predefines array logical operations only
        // for one-dimensional arrays. A qualified multidimensional value
        // must not acquire a logical operator from its packed representation.
        if (logical
            && (expression.kind == semantic::vhdl::ExpressionKind::unary
                || expression.kind == semantic::vhdl::ExpressionKind::binary)) {
            for (const auto operand : expression.operands) {
                const auto shape = expression_profile(operand);
                if (shape && shape->kind == ProfileKind::array
                    && shape->dimensions.size() > 1U) {
                    reject();
                    return;
                }
            }
        }
        if (expression.kind == semantic::vhdl::ExpressionKind::unary
            && expression.operands.size() == 1U) {
            if (!support::is_sign(operation) && operation != Op::abs) {
                return;
            }
            const auto operand = operand_type(expression.operands.front());
            // STRING has no arithmetic; other library arrays may have it
            // (NUMERIC_STD).
            if (known_class(operand.kind) && !numeric_class(operand.kind)
                && !(operand.kind == OperandClass::array
                    && !operand.root.starts_with('#')
                    && operand.provided != semantic::CompiledVhdlProvidedType::string)) {
                reject();
            }
            return;
        }
        if (expression.kind != semantic::vhdl::ExpressionKind::binary
            || expression.operands.size() != 2U) {
            return;
        }
        // IEEE 1076-2008 9.2.3: relational operands have the same type, and
        // no relational operator is predefined for file or protected types.
        if (support::is_relational(operation)) {
            const auto left = operand_type(expression.operands[0]);
            const auto right = operand_type(expression.operands[1]);
            if (left.kind == OperandClass::other || right.kind == OperandClass::other) {
                reject();
                return;
            }
            if (!known_class(left.kind) || !known_class(right.kind)) {
                return;
            }
            const auto library_array = [](const OperandType& operand) {
                return operand.kind == OperandClass::array
                    && !operand.root.starts_with('#');
            };
            const auto standard_vector = [](const OperandType& operand) {
                return operand.kind == OperandClass::array
                    && (operand.provided == semantic::CompiledVhdlProvidedType::string
                        || operand.provided == semantic::CompiledVhdlProvidedType::bit_vector);
            };
            if ((library_array(left) || library_array(right))
                && !(standard_vector(left) && standard_vector(right))) {
                return;
            }
            // Ordering is defined for scalar and discrete array types only
            // (9.2.3).
            if (operation != Op::eq && operation != Op::ne
                && (left.kind == OperandClass::record || right.kind == OperandClass::record
                    || left.kind == OperandClass::access
                    || right.kind == OperandClass::access)) {
                reject();
                return;
            }
            // A universal literal converts to any type of its class.
            const auto mismatch = left.kind != right.kind
                ? !(left.kind == OperandClass::null || right.kind == OperandClass::null)
                : roots_conflict(left.root, right.root);
            if (mismatch) {
                reject();
            }
            return;
        }
        const auto adding = support::is_sign(operation);
        const auto multiplying = operation == Op::times || operation == Op::divide;
        const auto remainder = operation == Op::mod || operation == Op::rem;
        const auto power = operation == Op::power;
        if (!adding && !multiplying && !remainder && !power) {
            return;
        }
        const auto left = operand_type(expression.operands[0]);
        const auto right = operand_type(expression.operands[1]);
        // Array arithmetic comes from library packages (numeric_std,
        // numeric_bit) whose operators the elaborator provides natively
        // rather than as visible declarations.
        const auto library_array = [&](const OperandType& operand,
                                       const semantic::ExpressionId id) {
            if (operand.kind != OperandClass::array) {
                return false;
            }
            if (!operand.root.starts_with('#')) {
                return true;
            }
            // A retained numeric_std type has a declaration-backed root ID.
            // Resolve its package identity in the operand's lexical scope;
            // the root's spelling alone cannot distinguish it from a user
            // array or a locally shadowed SIGNED/UNSIGNED declaration.
            const auto subtype = expression_subtype(id);
            const auto value = specialization_.find_expression(id);
            if (!subtype || !value || value->vhdl == nullptr) {
                return false;
            }
            const auto identity = predefined_array_identity(
                *subtype, value->vhdl->scope);
            using Provided = semantic::CompiledVhdlProvidedType;
            // E2 F3: STD_LOGIC_UNSIGNED and STD_LOGIC_SIGNED declare the
            // arithmetic of STD_LOGIC_VECTOR, whatever form the operand
            // has (a variable, a function call, a conversion).
            return identity == Provided::numeric_std_signed
                || identity == Provided::numeric_std_unsigned
                || identity == Provided::std_logic_arith_signed
                || identity == Provided::std_logic_arith_unsigned
                || identity == Provided::std_logic_vector
                || identity == Provided::std_ulogic_vector;
        };
        // STRING has no arithmetic, and BIT_VECTOR has none before
        // VHDL-2008 (NUMERIC_BIT_UNSIGNED); string and bit-string literals
        // take their type from the other operand.
        const auto pre_2008 = architecture_.standard == "1987"
            || architecture_.standard == "1993" || architecture_.standard == "2000"
            || architecture_.standard == "2002";
        const auto no_arithmetic = [&](const OperandType& operand) {
            return operand.kind == OperandClass::array
                && (operand.provided == semantic::CompiledVhdlProvidedType::string
                    || (pre_2008 && operand.provided == semantic::CompiledVhdlProvidedType::bit_vector));
        };
        const auto literal = [](const OperandType& operand) {
            return operand.kind == OperandClass::array && operand.literal;
        };
        if (no_arithmetic(left) || no_arithmetic(right)
            || (literal(left) && literal(right))) {
            reject();
            return;
        }
        if (library_array(left, expression.operands[0])
            || library_array(right, expression.operands[1])) {
            return;
        }
        const auto non_numeric = [&](const OperandType& operand) {
            return known_class(operand.kind) && !numeric_class(operand.kind);
        };
        if (non_numeric(left) || non_numeric(right)) {
            reject();
            return;
        }
        if (!known_class(left.kind) || !known_class(right.kind)) {
            return;
        }
        const auto same_type = !types_conflict(left, right);
        if (adding) {
            if (!same_type) {
                reject();
            }
            return;
        }
        if (remainder) {
            // VHDL-2008 also predefines mod and rem for physical types.
            const auto physical_remainder = left.kind == OperandClass::physical
                && architecture_.standard != "1987" && architecture_.standard != "1993"
                && architecture_.standard != "2000" && architecture_.standard != "2002";
            if ((left.kind != OperandClass::integer && !physical_remainder)
                || !same_type) {
                reject();
            }
            return;
        }
        if (power) {
            if (left.kind == OperandClass::physical
                || right.kind != OperandClass::integer
                || (!right.root.empty() && right.provided != semantic::CompiledVhdlProvidedType::integer)) {
                reject();
            }
            return;
        }
        // Multiplying operators.
        const auto left_physical = left.kind == OperandClass::physical;
        const auto right_physical = right.kind == OperandClass::physical;
        if (!left_physical && !right_physical) {
            const auto universal_mix = left.root.empty() && right.root.empty()
                && !left.literal && !right.literal;
            if (!same_type && !universal_mix) {
                reject();
            }
            return;
        }
        if (left_physical && right_physical) {
            if (operation != Op::divide || !same_type) {
                reject();
            }
            return;
        }
        if (right_physical && operation == Op::divide) {
            reject();
        }
    }

    std::optional<SubtypeIndication> array_element_subtype(
        const SubtypeIndication& original) const
    {
        auto subtype = specialized_subtype(original);
        auto type = subtype_type(subtype);
        if (!type) {
            type = subtype_type(original);
        }
        std::unordered_set<std::uint32_t> visiting;
        while (type && type->valid()
            && visiting.insert(type->value()).second) {
            const auto* definition = type_definition(*type);
            if (definition == nullptr) {
                return std::nullopt;
            }
            if (definition->form == TypeForm::array) {
                return definition->element_subtype
                    ? std::optional { constrained_element(
                          subtype, "", *definition->element_subtype) }
                    : std::nullopt;
            }
            if ((definition->form != TypeForm::subtype
                    && definition->form != TypeForm::alias)
                || !definition->base.type_mark.target.valid()) {
                return std::nullopt;
            }
            type = definition->base.type_mark.target;
        }
        return std::nullopt;
    }

    bool aggregate_element_compatible(
        const SubtypeIndication& expected,
        const semantic::ExpressionId actual_id,
        const semantic::ScopeId expected_declaration_scope = {}) const
    {
        const auto actual = specialization_.find_expression(actual_id);
        if (!actual || actual->vhdl == nullptr) {
            return true;
        }
        if (actual->vhdl->kind
            == semantic::vhdl::ExpressionKind::logic_literal) {
            return true;
        }
        if (actual->vhdl->kind
            == semantic::vhdl::ExpressionKind::string_literal) {
            return contextual_string_array_value_for(
                actual_id, expected, actual->vhdl->scope,
                expected_declaration_scope);
        }
        if (actual->vhdl->kind
            == semantic::vhdl::ExpressionKind::aggregate) {
            const auto expected_kind = profile(expected).kind;
            return expected_kind == ProfileKind::array
                || expected_kind == ProfileKind::string
                || expected_kind == ProfileKind::record;
        }
        const auto actual_subtype = expression_subtype(actual_id);
        if (!actual_subtype) {
            return true;
        }
        const auto expected_kind = profile(expected).kind;
        const auto actual_kind = profile(*actual_subtype).kind;
        // An array value cannot serve as a scalar aggregate element (or vice
        // versa). This also rejects a full-rank array where a nested
        // multidimensional aggregate requires a single scalar element.
        if (expected_kind != ProfileKind::unknown
            && actual_kind != ProfileKind::unknown) {
            const bool expected_array
                = expected_kind == ProfileKind::array;
            const bool actual_array = actual_kind == ProfileKind::array;
            const bool expected_record
                = expected_kind == ProfileKind::record;
            const bool actual_record
                = actual_kind == ProfileKind::record;
            if (expected_array != actual_array
                || expected_record != actual_record) {
                return false;
            }
        }
        const auto expected_type = subtype_type(expected);
        const auto actual_type = subtype_type(*actual_subtype);
        const auto expected_root = expected_type
            ? array_root(*expected_type)
            : std::nullopt;
        const auto actual_root = actual_type
            ? array_root(*actual_type)
            : std::nullopt;
        return !expected_root || !actual_root
            || same_type_root(*expected_root, *actual_root);
    }

    // A positional association whose value has the aggregate's nominal
    // one-dimensional array type but bounds known only at run time: an
    // array segment of unknown length (IEEE 1076-2008 9.3.3.3).
    bool dynamic_array_segment(
        const semantic::ExpressionId value_id,
        const SubtypeIndication& expected_array,
        const SubtypeIndication& expected_element,
        const semantic::ScopeId scope) const
    {
        if (unit_standard(scope) < std::string_view { "2008" }
            || positional_array_segment_count(
                value_id, expected_array, expected_element, scope)) {
            return false;
        }
        const auto value = specialization_.find_expression(value_id);
        if (!value || value->vhdl == nullptr
            || value->vhdl->kind
                == semantic::vhdl::ExpressionKind::string_literal
            || value->vhdl->kind
                == semantic::vhdl::ExpressionKind::aggregate) {
            return false;
        }
        const auto actual = expression_subtype(value_id);
        if (!actual
            || !same_nominal_array_type(expected_array, *actual, scope)) {
            return false;
        }
        const auto actual_profile = profile(*actual);
        return actual_profile.kind == ProfileKind::array
            && actual_profile.dimensions.size() == 1U;
    }

    std::optional<std::uint64_t> positional_array_segment_count(
        const semantic::ExpressionId value_id,
        const SubtypeIndication& expected_array,
        const SubtypeIndication& expected_element,
        const semantic::ScopeId scope,
        const std::size_t depth = 0U) const
    {
        // Array-valued positional segments and their nested positional form
        // are a VHDL-2008 aggregate extension, regardless of whether the
        // segment is written as a slice, a typed array object, or an
        // untyped nested aggregate.
        if (unit_standard(scope) < std::string_view { "2008" }) {
            return std::nullopt;
        }
        const auto expected_profile = profile(
            expected_array);
        if (expected_profile.kind != ProfileKind::array
            || expected_profile.dimensions.size() != 1U) {
            return std::nullopt;
        }
        const auto* expected_definition
            = expected_array.type_mark.target.valid()
            ? root_definition(expected_array)
            : nullptr;
        const auto expected_declaration_scope
            = expected_definition != nullptr
            ? type_declaration_scope(*expected_definition)
            : semantic::ScopeId { };
        const auto value = specialization_.find_expression(value_id);
        if (!value || value->vhdl == nullptr) {
            return std::nullopt;
        }
        if (value->vhdl->kind
            == semantic::vhdl::ExpressionKind::string_literal) {
            if (contextual_string_array_value_for(
                    value_id, expected_array, scope,
                    expected_declaration_scope)) {
                return literal_width(value_id);
            }
            return std::nullopt;
        }
        if (value->vhdl->kind
            == semantic::vhdl::ExpressionKind::slice) {
            if (value->vhdl->operands.size() != 3U
                || (value->vhdl->range_direction == semantic::vhdl::WrittenRangeDirection::none)
                || unit_standard(value->vhdl->scope)
                    < std::string_view { "2008" }) {
                return std::nullopt;
            }
            const auto prefix = expression_subtype(
                value->vhdl->operands.front());
            if (!prefix || !same_nominal_array_type(
                    expected_array, *prefix, scope)) {
                return std::nullopt;
            }
            const auto left = bound(
                std::nullopt, value->vhdl->operands[1]);
            const auto right = bound(
                std::nullopt, value->vhdl->operands[2]);
            if (!left || !right) {
                return std::nullopt;
            }
            const bool descending = value->vhdl->range_direction == semantic::vhdl::WrittenRangeDirection::downto;
            if ((descending && *left < *right)
                || (!descending && *left > *right)) {
                return std::uint64_t { 0U };
            }
            return inclusive_extent(
                std::min(*left, *right), std::max(*left, *right));
        }

        const auto actual = expression_subtype(value_id);
        if (actual) {
            if (!same_nominal_array_type(expected_array, *actual, scope)) {
                return std::nullopt;
            }
            const auto actual_profile = profile(*actual);
            if (actual_profile.kind != ProfileKind::array
                || actual_profile.dimensions.size() != 1U) {
                return std::nullopt;
            }
            const auto& dimension = actual_profile.dimensions.front();
            if (dimension.null_known && dimension.null) {
                return std::uint64_t { 0U };
            }
            if (dimension.constrained) {
                if (!dimension.bounds_known || !dimension.null_known
                    || !dimension.minimum || !dimension.maximum) {
                    return std::nullopt;
                }
                return inclusive_extent(
                    *dimension.minimum, *dimension.maximum);
            }

            // A qualified array aggregate may have an unconstrained subtype
            // in HIR even though its operand gives an exact positional
            // cardinality. Unwrap only the compiler's qualified-expression
            // marker after verifying exact nominal identity and rank above.
            if (value->vhdl->kind
                    == semantic::vhdl::ExpressionKind::call
                && value->vhdl->marker
                    == support::ExpressionMarker::vhdl_qualified
                && value->vhdl->operands.size() == 1U) {
                const auto operand_id = value->vhdl->operands.front();
                const auto operand
                    = specialization_.find_expression(operand_id);
                const auto operand_scope
                    = operand && operand->vhdl != nullptr
                        ? operand->vhdl->scope
                        : value->vhdl->scope;
                return support::with_stack([&] { return positional_array_segment_count(
                    operand_id, expected_array, expected_element,
                    operand_scope, depth + 1U); });
            }
            return std::nullopt;
        }

        // An untyped positional subaggregate can be counted recursively only
        // when its element values are scalar. For array-valued elements, each
        // nested aggregate is one element, not a flattened segment.
        if (value->vhdl->kind
                != semantic::vhdl::ExpressionKind::aggregate) {
            return std::nullopt;
        }
        const auto element_profile = profile(
            expected_element);
        const bool scalar_element
            = element_profile.kind == ProfileKind::scalar
            || element_profile.kind == ProfileKind::integer
            || element_profile.kind == ProfileKind::enumeration;
        if (!scalar_element
            || !std::ranges::all_of(
                value->vhdl->associations, [](const auto& association) {
                    return association.positional();
                })) {
            return std::nullopt;
        }
        std::uint64_t count { };
        for (const auto& association : value->vhdl->associations) {
            const auto child
                = specialization_.find_expression(association.value);
            const auto child_scope = child && child->vhdl != nullptr
                ? child->vhdl->scope
                : value->vhdl->scope;
            auto increment = support::with_stack([&] { return positional_array_segment_count(
                association.value, expected_array, expected_element,
                child_scope, depth + 1U); });
            if (!increment) {
                const auto child_type
                    = expression_subtype(association.value);
                if (child_type) {
                    if (profile(*child_type).kind
                        == ProfileKind::array) {
                        // Do not silently count an array-valued expression
                        // as one scalar element when its segment length is
                        // unavailable.
                        return std::nullopt;
                    }
                }
                if (!aggregate_element_compatible(
                        expected_element, association.value,
                        expected_declaration_scope)) {
                    return std::nullopt;
                }
                increment = 1U;
            }
            if (*increment
                > std::numeric_limits<std::uint64_t>::max() - count) {
                return std::nullopt;
            }
            count += *increment;
        }
        return count;
    }

    const TypeDefinition* root_definition(
        const SubtypeIndication& original) const
    {
        auto type = subtype_type(specialized_subtype(original));
        if (!type) {
            type = subtype_type(original);
        }
        return root_type_definition(type);
    }

    // The definition at the end of a subtype/alias chain, resolving each
    // base by its type mark (or spelling when the mark has no target).
    // Every edition mixes (owner 11-23): two root types one check compares
    // are one type when equal, or when they are compiler-served types of two
    // editions that meet in the newer one.
    bool same_type_root(const semantic::TypeId left, const semantic::TypeId right) const
    {
        return specialization_.design().vhdl_same_root_across_editions(left, right,
            [&](const semantic::TypeId type) -> std::optional<semantic::TypeId> {
                const auto* const root = root_type_definition(type);
                return root == nullptr ? std::nullopt : std::optional { root->id };
            });
    }

    const TypeDefinition* root_type_definition(
        std::optional<semantic::TypeId> type) const
    {
        std::unordered_set<std::uint32_t> visiting;
        while (type && visiting.insert(type->value()).second) {
            const auto* definition = type_definition(*type);
            if (definition == nullptr) {
                return nullptr;
            }
            if (definition->form != TypeForm::subtype
                && definition->form != TypeForm::alias) {
                return definition;
            }
            type = subtype_type(definition->base);
        }
        return nullptr;
    }

    // The predefined array identity of a native array type declaration of
    // IEEE.STD_LOGIC_1164, IEEE.NUMERIC_STD or IEEE.NUMERIC_BIT; the
    // UNRESOLVED_ forms of NUMERIC_STD denote the one UNSIGNED/SIGNED
    // identity (the resolved subtype is the same array, IEEE 1076-2019
    // 16.8.5.1).
    // The provided array type a compiler-owned predefined vector identity
    // denotes.
    static semantic::CompiledVhdlProvidedType provided_array_of_builtin(
        const semantic::vhdl::BuiltinTypeIdentity identity)
    {
        using Builtin = semantic::vhdl::BuiltinTypeIdentity;
        using Provided = semantic::CompiledVhdlProvidedType;
        switch (identity) {
        case Builtin::ieee_std_logic_1164_std_logic_vector:
            return Provided::std_logic_vector;
        case Builtin::ieee_std_logic_1164_std_ulogic_vector:
            return Provided::std_ulogic_vector;
        case Builtin::std_standard_string: return Provided::string;
        case Builtin::std_standard_bit_vector: return Provided::bit_vector;
        case Builtin::std_standard_boolean_vector:
            return Provided::boolean_vector;
        case Builtin::std_standard_integer_vector:
            return Provided::integer_vector;
        case Builtin::std_standard_real_vector: return Provided::real_vector;
        case Builtin::std_standard_time_vector: return Provided::time_vector;
        case Builtin::none: break;
        }
        return Provided::none;
    }

    static std::optional<semantic::CompiledVhdlProvidedType>
    native_array_identity(const semantic::VhdlNativeIntrinsic& entry)
    {
        using Package = semantic::VhdlNativePackage;
        using Name = semantic::VhdlNativeName;
        using Provided = semantic::CompiledVhdlProvidedType;
        if (entry.kind != semantic::VhdlNativeKind::type) {
            return std::nullopt;
        }
        if (entry.package_id == Package::ieee_std_logic_1164) {
            if (entry.name == Name::std_logic_vector) {
                return Provided::std_logic_vector;
            }
            if (entry.name == Name::std_ulogic_vector) {
                return Provided::std_ulogic_vector;
            }
            return std::nullopt;
        }
        // The Synopsys STD_LOGIC_ARITH package's array types carry its
        // arithmetic, as NUMERIC_STD's do.
        if (entry.package_id == Package::ieee_std_logic_arith) {
            if (entry.name == Name::signed_) {
                return Provided::std_logic_arith_signed;
            }
            if (entry.name == Name::unsigned_) {
                return Provided::std_logic_arith_unsigned;
            }
            return std::nullopt;
        }
        const bool numeric_std = entry.package_id == Package::ieee_numeric_std;
        if (!numeric_std && entry.package_id != Package::ieee_numeric_bit) {
            return std::nullopt;
        }
        if (entry.name == Name::signed_
            || (numeric_std && entry.name == Name::unresolved_signed)) {
            return numeric_std ? Provided::numeric_std_signed
                               : Provided::numeric_bit_signed;
        }
        if (entry.name == Name::unsigned_
            || (numeric_std && entry.name == Name::unresolved_unsigned)) {
            return numeric_std ? Provided::numeric_std_unsigned
                               : Provided::numeric_bit_unsigned;
        }
        return std::nullopt;
    }

    std::optional<semantic::CompiledVhdlProvidedType> predefined_array_identity(
        const SubtypeIndication& subtype,
        const semantic::ScopeId scope,
        std::unordered_set<std::uint32_t>* visiting = nullptr) const
    {
        std::unordered_set<std::uint32_t> local_visiting;
        if (visiting == nullptr) {
            visiting = &local_visiting;
        }
        std::optional<semantic::TypeId> target;
        // What name analysis stored for the mark (12.3, 12.4) in an
        // analyzed unit; a STANDARD mark has no retained type.
        std::optional<semantic::CompiledVhdlTypeIdentityResolution> stored;
        auto builtin_type = subtype.builtin_type;
        if (subtype.type_mark.target.valid()) {
            target = subtype.type_mark.target;
        } else if (scope.valid()) {
            // Some linked package subtype marks retain only their source
            // spelling. Resolve that spelling in the use scope before
            // classifying its base; a same-name hidden or sibling type must
            // not become a predefined vector by name alone.
            const semantic::CompiledDesignResolver resolver { specialization_ };
            stored = resolver.stored_vhdl_type_identity(subtype, scope);
            if (stored) {
                target = stored->type;
                if (!stored->type
                    && builtin_type == semantic::vhdl::BuiltinTypeIdentity::none) {
                    builtin_type = stored->builtin_type;
                }
            } else if (subtype.provided_type
                    != semantic::CompiledVhdlProvidedType::none
                || builtin_type
                    != semantic::vhdl::BuiltinTypeIdentity::none) {
                // The resolution pass stamped the compiler-provided type
                // the mark denotes: no retained declaration (12.3, 16.3).
            } else {
                if (subtype.written_type_mark) {
                    semantic::note_vhdl_unstored_name(
                        "Validator::predefined_array_identity",
                        *subtype.written_type_mark, scope);
                } else {
                    semantic::note_vhdl_unstored_reference(
                        "Validator::predefined_array_identity",
                        subtype.type_mark.spelling, scope);
                }
            }
        }
        if (target) {
            if (!visiting->insert(target->value()).second) {
                return std::nullopt;
            }
        }
        if (builtin_type != semantic::vhdl::BuiltinTypeIdentity::none) {
            return provided_array_of_builtin(builtin_type);
        }
        if (target) {
            const auto* retained = type_definition(*target);
            if (retained != nullptr
                && (retained->form == TypeForm::subtype
                    || retained->form == TypeForm::alias)) {
                const auto declaration = retained->declaration.valid()
                    ? specialization_.find_declaration(
                          retained->declaration)
                    : std::nullopt;
                const auto declaration_scope
                    = declaration && declaration->vhdl != nullptr
                        ? declaration->vhdl->scope
                        : semantic::ScopeId { };
                if (declaration_scope.valid()) {
                    // Resolve a retained subtype's base where that subtype
                    // was declared. A use-site scope or design-wide fallback
                    // can select an unrelated same-name array, while the
                    // subtype's lexical scope preserves both imported
                    // standard types and local shadows.
                    return predefined_array_identity(
                        retained->base, declaration_scope, visiting);
                }
                // A declaration-backed alias with no recoverable owner is
                // ambiguous; do not let a global same-name lookup establish
                // its predefined identity. Compiler-created aliases without
                // declarations can still use the ownerless-root path below.
                if (retained->declaration.valid()) {
                    return std::nullopt;
                }
            }
        }
        constexpr std::array standard_arrays {
            std::pair { std::string_view { "string" },
                semantic::CompiledVhdlProvidedType::string },
            std::pair { std::string_view { "bit_vector" },
                semantic::CompiledVhdlProvidedType::bit_vector },
            std::pair { std::string_view { "boolean_vector" },
                semantic::CompiledVhdlProvidedType::boolean_vector },
            std::pair { std::string_view { "integer_vector" },
                semantic::CompiledVhdlProvidedType::integer_vector },
            std::pair { std::string_view { "real_vector" },
                semantic::CompiledVhdlProvidedType::real_vector },
            std::pair { std::string_view { "time_vector" },
                semantic::CompiledVhdlProvidedType::time_vector },
        };
        const auto standard_array = [&](const std::string_view name) {
            return std::ranges::any_of(standard_arrays,
                [&](const auto& entry) { return entry.first == name; });
        };
        const auto standard_qualified_name = [&](const std::string_view name) {
            return std::ranges::find_if(standard_arrays,
                [&](const auto& entry) { return entry.first == name; })->second;
        };
        // BOOLEAN_VECTOR, INTEGER_VECTOR, REAL_VECTOR and TIME_VECTOR are
        // declared in STANDARD from VHDL-2008 on (16.3), by the provided
        // type the table entry is.
        const auto standard_revision_available = [&](const std::string_view name) {
            using Provided = semantic::CompiledVhdlProvidedType;
            const auto type = standard_qualified_name(name);
            return (type != Provided::boolean_vector
                       && type != Provided::integer_vector
                       && type != Provided::real_vector
                       && type != Provided::time_vector)
                || unit_standard(scope) >= std::string_view { "2008" };
        };
        if (target) {
            // A retained array declaration is authoritative, including a
            // user type that shadows a predefined spelling. A constrained
            // subtype can retain its own TypeDefinition while the linked
            // standard-library terminal type is omitted, so follow retained
            // subtype and alias bases before rejecting an unresolved root.
            const auto root = array_root(*target);
            if (root) {
                const auto* definition = type_definition(*root);
                if (definition == nullptr) {
                    return std::nullopt;
                }
                const auto declaration = specialization_.find_declaration(
                    definition->declaration);
                const semantic::vhdl::Unit* owner
                    = declaration && declaration->vhdl != nullptr
                    ? specialization_.design().vhdl_scope_unit(
                          declaration->vhdl->scope)
                    : nullptr;
                const auto type_name = lowercase_ascii_copy(
                    simple_name_of(definition->name));
                if (semantic::vhdl::is_package(owner, "std", "standard")
                    && standard_array(type_name)
                    && standard_revision_available(type_name)) {
                    return standard_qualified_name(type_name);
                }
                if (declaration && declaration->vhdl != nullptr) {
                    if (const auto* entry
                        = semantic::vhdl_native_of(*declaration->vhdl)) {
                        if (const auto identity
                            = native_array_identity(*entry)) {
                            return identity;
                        }
                    }
                }
                // Compiler-created predefined array roots can carry a
                // TypeDefinition without a source declaration or owner unit.
                // The resolved target chain above proves the referenced type;
                // only use this name fallback when there is no declaration
                // that could represent a user shadow.
                if (!definition->declaration.valid()
                    && standard_array(type_name)
                    && standard_revision_available(type_name)) {
                    return standard_qualified_name(type_name);
                }
                return std::nullopt;
            }
            const auto* retained = type_definition(*target);
            if (retained != nullptr) {
                if (retained->form == TypeForm::subtype
                    || retained->form == TypeForm::alias) {
                    if (const auto inherited = predefined_array_identity(
                            retained->base, scope, visiting)) {
                        return inherited;
                    }
                }
                return std::nullopt;
            }
        }
        // A mark analysis decided denotes the STANDARD declaration it
        // stored (12.3, 16.3): a predefined array, or no array at all.
        if (subtype.written_type_mark && subtype.written_type_mark->analyzed
            && subtype.written_type_mark->standard
                != support::StandardDeclaration::none) {
            using Provided = semantic::CompiledVhdlProvidedType;
            std::optional<Provided> provided;
            switch (subtype.written_type_mark->standard) {
            case support::StandardDeclaration::string:
                provided = Provided::string;
                break;
            case support::StandardDeclaration::bit_vector:
                provided = Provided::bit_vector;
                break;
            case support::StandardDeclaration::boolean_vector:
                provided = Provided::boolean_vector;
                break;
            case support::StandardDeclaration::integer_vector:
                provided = Provided::integer_vector;
                break;
            case support::StandardDeclaration::real_vector:
                provided = Provided::real_vector;
                break;
            case support::StandardDeclaration::time_vector:
                provided = Provided::time_vector;
                break;
            default:
                break;
            }
            if (!provided
                || ((*provided == Provided::boolean_vector
                        || *provided == Provided::integer_vector
                        || *provided == Provided::real_vector
                        || *provided == Provided::time_vector)
                    && unit_standard(scope) < std::string_view { "2008" })) {
                return std::nullopt;
            }
            return provided;
        }
        auto spelling = std::string_view { subtype.type_mark.spelling };
        const bool compiler_owned = subtype.type_mark.builtin_declaration;
        auto canonical = lowercase_ascii_copy(spelling);
        for (const auto prefix : { std::string_view { "standard." },
                 std::string_view { "std.standard." } }) {
            if (!canonical.starts_with(prefix)) {
                continue;
            }
            const auto name = std::string_view { canonical }.substr(
                prefix.size());
            if (standard_array(name) && standard_revision_available(name)) {
                return standard_qualified_name(name);
            }
            return std::nullopt;
        }
        // The native IEEE array types are real declarations: their marks
        // carry a target and take the retained-declaration path above.
        if (!standard_array(canonical)
            || !standard_revision_available(canonical)) {
            return std::nullopt;
        }
        if (compiler_owned) {
            return standard_qualified_name(canonical);
        }
        if (stored) {
            // The stored mark denotes no predefined array (12.3, 16.3): a
            // STANDARD array mark would have stored its builtin identity.
            return std::nullopt;
        }
        semantic::vhdl::Name reference;
        reference.spelling = canonical;
        reference.canonical = reference.spelling;
        if (subtype.written_type_mark) {
            semantic::note_vhdl_unstored_name("Validator::predefined_array_identity",
                *subtype.written_type_mark, scope);
        } else {
            semantic::note_vhdl_unstored_reference(
                "Validator::predefined_array_identity", canonical, scope);
        }
        const semantic::CompiledDeclarationPredicate type_declaration
            = semantic::is_vhdl_type_declaration;
        const auto resolution = semantic::CompiledDesignResolver {
            specialization_ }
                                      .resolve_vhdl(
                                          reference, scope,
                                          type_declaration);
        if (resolution.status
            == semantic::CompiledResolutionStatus::not_found) {
            return standard_qualified_name(canonical);
        }
        const auto declaration_id = resolution.unique();
        const auto declaration = declaration_id
            ? specialization_.find_declaration(*declaration_id)
            : std::nullopt;
        if (!declaration || declaration->vhdl == nullptr
            || !declaration->vhdl->declared_type) {
            return std::nullopt;
        }
        const auto root = array_root(
            *declaration->vhdl->declared_type);
        const auto* definition = root ? type_definition(*root) : nullptr;
        const auto definition_declaration = definition != nullptr
            ? specialization_.find_declaration(definition->declaration)
            : std::nullopt;
        const semantic::vhdl::Unit* owner
            = definition_declaration && definition_declaration->vhdl != nullptr
            ? specialization_.design().vhdl_scope_unit(
                  definition_declaration->vhdl->scope)
            : nullptr;
        return definition != nullptr
                && semantic::vhdl::is_package(owner, "std", "standard")
                && equal_ignoring_ascii_case(
                    simple_name_of(definition->name), canonical)
            ? std::optional { standard_qualified_name(canonical) }
            : std::nullopt;
    }

    // Whether every character of a string literal is a CHARACTER literal of
    // the enumeration type `element` denotes through unconstrained subtypes
    // and aliases; empty when `element` denotes no such type.
    std::optional<bool> string_enumeration_membership(const std::string& text,
        const SubtypeIndication& element,
        const semantic::ScopeId type_scope) const
    {
        auto element_type = element.type_mark.target;
        if (!element_type.valid()) {
            const auto reference = written_mark(
                element, type_scope, "Validator::string_enumeration_membership");
            const semantic::CompiledDeclarationPredicate type_declaration
                = semantic::declares_vhdl_type;
            const auto declaration
                = semantic::CompiledDesignResolver { specialization_ }
                      .resolve_vhdl(
                          reference, type_scope, type_declaration)
                      .unique();
            const auto view = declaration
                ? specialization_.find_declaration(*declaration)
                : std::nullopt;
            if (!view || view->vhdl == nullptr
                || !view->vhdl->declared_type) {
                return std::nullopt;
            }
            element_type = *view->vhdl->declared_type;
        }
        std::unordered_set<std::uint32_t> visited;
        while (element_type.valid()
            && visited.insert(element_type.value()).second) {
            const auto* definition = type_definition(element_type);
            if (definition == nullptr) {
                return std::nullopt;
            }
            if (definition->form == TypeForm::enumeration) {
                return std::ranges::all_of(
                    text, [&](const char character) {
                        std::string literal_spelling { '\'' };
                        literal_spelling.push_back(character);
                        literal_spelling.push_back('\'');
                        return std::ranges::any_of(
                            definition->enumeration_literals,
                            [&](const auto& literal) {
                                return literal.spelling
                                    == literal_spelling;
                            });
                    });
            }
            if (definition->form != TypeForm::subtype
                && definition->form != TypeForm::alias) {
                return std::nullopt;
            }
            if (definition->scalar_range
                || !definition->base.constraints.empty()) {
                return std::nullopt;
            }
            element_type = definition->base.type_mark.target;
        }
        return std::nullopt;
    }

    bool contextual_string_array_value_for(
        const semantic::ExpressionId value,
        const SubtypeIndication& expected_array,
        const semantic::ScopeId operand_scope,
        const semantic::ScopeId expected_declaration_scope = {}) const
    {
        const auto expression = specialization_.find_expression(value);
        if (!expression || expression->vhdl == nullptr
            || expression->vhdl->kind
                != semantic::vhdl::ExpressionKind::string_literal
            || !expression->vhdl->decoded_string) {
            return false;
        }
        const auto& text = *expression->vhdl->decoded_string;
        const auto type_scope = expected_declaration_scope.valid()
            ? expected_declaration_scope
            : operand_scope;
        if (const auto identity
            = predefined_array_identity(expected_array, type_scope)) {
            using Provided = semantic::CompiledVhdlProvidedType;
            if (*identity == Provided::string) {
                return true;
            }
            const auto allowed = *identity == Provided::bit_vector
                    || *identity == Provided::numeric_bit_signed
                    || *identity == Provided::numeric_bit_unsigned
                ? std::string_view { "01" }
                : (*identity == Provided::std_logic_vector
                      || *identity == Provided::std_ulogic_vector
                      || *identity == Provided::numeric_std_signed
                      || *identity == Provided::numeric_std_unsigned)
                ? std::string_view { "UX01ZWLH-" }
                : std::string_view { };
            return !allowed.empty()
                && std::ranges::all_of(text, [&](const char character) {
                       return allowed.find(character)
                           != std::string_view::npos;
                   });
        }

        const auto* array = root_definition(expected_array);
        if (array == nullptr || array->form != TypeForm::array
            || array->array_dimensions.size() != 1U
            || !array->element_subtype) {
            return false;
        }
        const auto element = array_element_subtype(expected_array);
        if (!element || !element->constraints.empty()) {
            return false;
        }
        if (profile(*element).kind
            != ProfileKind::enumeration) {
            // STD.STANDARD.CHARACTER and BIT may not have a retained
            // TypeDefinition (the STD_LOGIC_1164 logic types are real
            // enumeration declarations and take the enumeration path). Resolve the
            // spelling in the expected type's declaration scope before
            // accepting this compiler-owned implicit type, so a visible user
            // type of the same name never inherits the builtin identity.
            auto spelling = std::string_view {
                element->type_mark.spelling
            };
            const auto separator = spelling.find_last_of(".:");
            if (separator != std::string_view::npos) {
                spelling.remove_prefix(separator + 1U);
            }
            struct PredefinedCharacterElement {
                std::string_view name;
                std::string_view library;
                std::string_view package;
                std::string_view allowed;
            };
            constexpr std::array predefined_elements {
                PredefinedCharacterElement {
                    "character", "std", "standard", { } },
                PredefinedCharacterElement { "bit", "std", "standard", "01" },
            };
            const auto predefined = std::ranges::find_if(
                predefined_elements, [&](const auto& candidate) {
                    return equal_ignoring_ascii_case(
                        spelling, candidate.name);
                });
            if (predefined == predefined_elements.end()) {
                return false;
            }
            const auto members_allowed = [&] {
                return predefined->allowed.empty()
                    || std::ranges::all_of(text, [&](const char character) {
                           return predefined->allowed.find(character)
                               != std::string_view::npos;
                       });
            };
            const auto qualified
                = lowercase_ascii_copy(element->type_mark.spelling);
            const auto package_name = std::string { predefined->package }
                + "." + std::string { predefined->name };
            if (qualified == package_name
                || qualified == std::string { predefined->library } + "."
                        + package_name) {
                return members_allowed();
            }
            const auto reference = written_mark(*element, type_scope,
                "Validator::contextual_string_array_value_for");
            const semantic::CompiledDeclarationPredicate type_declaration
                = semantic::is_vhdl_type_declaration;
            const auto visible = semantic::CompiledDesignResolver {
                specialization_ }
                                      .resolve_vhdl(
                                          reference, type_scope, type_declaration);
            if (visible.status
                    == semantic::CompiledResolutionStatus::not_found
                && visible.candidates.empty()) {
                return members_allowed();
            }
            // A standard declaration can be present in the linked design.
            // Accept that exact owner while keeping a local or imported
            // user-defined type of the same name distinct.
            const auto visible_id = visible.unique();
            const auto declaration = visible_id
                ? specialization_.find_declaration(*visible_id)
                : std::nullopt;
            if (!declaration || declaration->vhdl == nullptr
                || !declaration->vhdl->scope.valid()
                || declaration->vhdl->scope.value()
                    >= specialization_.design().semantics.scopes().size()) {
                return false;
            }
            return specialization_.design().vhdl_scope_in_standard_package(
                       declaration->vhdl->scope)
                && equal_ignoring_ascii_case(
                    declaration->vhdl->name, predefined->name)
                && members_allowed();
        }

        return string_enumeration_membership(text, *element, type_scope)
            .value_or(false);
    }

    std::optional<bool> contextual_string_enum_membership_for(
        const semantic::ExpressionId value,
        const SubtypeIndication& expected_element,
        const semantic::ScopeId operand_scope,
        const semantic::ScopeId expected_declaration_scope = {}) const
    {
        const auto expression = specialization_.find_expression(value);
        if (!expression || expression->vhdl == nullptr
            || expression->vhdl->kind
                != semantic::vhdl::ExpressionKind::string_literal
            || !expression->vhdl->decoded_string
            || !expected_element.constraints.empty()) {
            return std::nullopt;
        }
        if (profile(expected_element).kind
            != ProfileKind::enumeration) {
            return std::nullopt;
        }

        const auto type_scope = expected_declaration_scope.valid()
            ? expected_declaration_scope
            : operand_scope;
        return string_enumeration_membership(
            *expression->vhdl->decoded_string, expected_element, type_scope);
    }

    std::optional<SubtypeIndication> predefined_array_element_subtype(
        const SubtypeIndication& array_subtype,
        const semantic::ScopeId scope) const
    {
        const auto identity = predefined_array_identity(
            array_subtype, scope);
        if (!identity) {
            return std::nullopt;
        }
        using Provided = semantic::CompiledVhdlProvidedType;
        // The element type of each predefined array (IEEE 1076-2019 5.3.2.2,
        // 16.3, 16.7, 16.8).
        Provided element = Provided::none;
        switch (*identity) {
        case Provided::string: element = Provided::character; break;
        case Provided::bit_vector: element = Provided::bit; break;
        case Provided::boolean_vector: element = Provided::boolean; break;
        case Provided::integer_vector: element = Provided::integer; break;
        case Provided::real_vector: element = Provided::real; break;
        case Provided::time_vector: element = Provided::time; break;
        case Provided::std_logic_vector: element = Provided::std_logic; break;
        case Provided::std_ulogic_vector:
        case Provided::numeric_std_signed:
        case Provided::numeric_std_unsigned:
            element = Provided::std_ulogic;
            break;
        default: return std::nullopt;
        }
        SubtypeIndication result;
        if (const auto row = semantic::standard_declaration_of(element)) {
            result.type_mark.spelling = "std.standard."
                + std::string { semantic::vhdl_provided_type_name(element) };
            result.provided_type = element;
            semantic::vhdl::set_standard_mark(result, *row);
            return result;
        }
        // An array the compiler identifies without its declaration (a
        // predefined vector identity, BuiltinTypeIdentity) has the element
        // type of IEEE.STD_LOGIC_1164 (16.7): the native declaration the
        // design holds, by identity (gate BD2 E2), never a spelled mark.
        // A design without the package keeps the provided type alone, which
        // decides the element's profile (builtin_profile).
        result.provided_type = element;
        const auto native_name = element == Provided::std_logic
            ? semantic::VhdlNativeName::std_logic
            : semantic::VhdlNativeName::std_ulogic;
        for (const auto id : semantic::vhdl_native_declarations(
                 specialization_.design(),
                 semantic::VhdlNativePackage::ieee_std_logic_1164,
                 native_name)) {
            const auto declaration = specialization_.find_declaration(id);
            if (declaration && declaration->vhdl != nullptr
                && declaration->vhdl->declared_type) {
                result.type_mark.target = *declaration->vhdl->declared_type;
                result.type_mark.spelling = declaration->vhdl->name;
                semantic::vhdl::set_declared_mark(result, *declaration->vhdl);
                break;
            }
        }
        return result;
    }

    bool same_nominal_array_type(
        const SubtypeIndication& expected,
        const SubtypeIndication& actual,
        const semantic::ScopeId scope) const
    {
        // Only resolved type marks carry a safe declaration identity here.
        // `subtype_type()` has a useful global fallback for validation, but
        // that fallback can guess across scopes and is unsuitable for deciding
        // whether two expressions have the same nominal type.
        const auto expected_root = expected.type_mark.target.valid()
            ? array_root(expected.type_mark.target)
            : std::nullopt;
        const auto actual_root = actual.type_mark.target.valid()
            ? array_root(actual.type_mark.target)
            : std::nullopt;
        const auto expected_predefined
            = predefined_array_identity(expected, scope);
        const auto actual_predefined
            = predefined_array_identity(actual, scope);
        if (expected_root && actual_root
            && same_type_root(*expected_root, *actual_root)) {
            const auto* definition = type_definition(*expected_root);
            return definition != nullptr
                && definition->form == TypeForm::array
                && definition->array_dimensions.size() == 1U;
        }
        if (expected_predefined && actual_predefined) {
            return *expected_predefined == *actual_predefined;
        }
        return false;
    }

    // Whether an element association is `others => ...`. OTHERS is a
    // reserved word, so a choice spelled or named `others` can be nothing
    // else.
    bool choice_is_others(
        const semantic::vhdl::AggregateAssociation& association) const
    {
        if (association.choice_marker
            == support::ExpressionMarker::vhdl_others_choice) {
            return true;
        }
        return std::ranges::any_of(association.choices,
            [&](const semantic::ExpressionId id) {
                const auto choice = specialization_.find_expression(id);
                return choice && choice->vhdl != nullptr
                    && (choice->vhdl->kind
                            == semantic::vhdl::ExpressionKind::default_choice
                        || choice->vhdl->marker
                            == support::ExpressionMarker::vhdl_others_choice);
            });
    }

    std::optional<std::size_t> literal_width(
        const semantic::ExpressionId id) const
    {
        const auto expression = specialization_.find_expression(id);
        if (!expression || expression->vhdl == nullptr) {
            return std::nullopt;
        }
        const auto& value = *expression->vhdl;
        if (value.kind == semantic::vhdl::ExpressionKind::logic_literal) {
            // A character literal takes its type, and so its width, from the
            // context: one bit for BIT, eight for CHARACTER (IEEE 1076-2008
            // 9.3.2).
            return value.text.starts_with('\'')
                ? std::nullopt
                : std::optional<std::size_t> { 1U };
        }
        if (value.kind == semantic::vhdl::ExpressionKind::string_literal) {
            if (value.decoded_string) {
                return value.decoded_string->size();
            }
            return value.text.size() >= 2U
                ? std::optional { value.text.size() - 2U }
                : std::nullopt;
        }
        if (const auto subtype = expression_subtype(id)) {
            // An unconstrained array subtype's executable width is no
            // property of the value (IEEE 1076-2008 5.3.2.2).
            if (subtype->executable_width && !subtype->unconstrained) {
                return static_cast<std::size_t>(
                    *subtype->executable_width);
            }
            // An array value without a static width (an unconstrained
            // function result, say) has the length of its value
            // (IEEE 1076-2008 5.3.2.2); it is not a one-bit scalar.
            auto scope = value.scope;
            if (!scope.valid() && value.referenced_name
                && value.referenced_name->selected) {
                if (const auto referenced = specialization_.find_declaration(
                        *value.referenced_name->selected);
                    referenced && referenced->vhdl != nullptr) {
                    scope = referenced->vhdl->scope;
                }
            }
            if (subtype->unconstrained || expression_array_root(id)
                || predefined_array_identity(*subtype, scope)
                || (value.kind == semantic::vhdl::ExpressionKind::call
                    && value.marker == support::ExpressionMarker::none)) {
                return std::nullopt;
            }
            // Only a scalar is one bit wide by its domain: a composite
            // without a static width (a constant of a partially constrained
            // record subtype takes its value's subtype, IEEE 1076-2008
            // 6.4.2.2) has no width here, whatever its elements' domain.
            if (const auto kind = profile(*subtype, scope).kind;
                kind == ProfileKind::array || kind == ProfileKind::record
                || kind == ProfileKind::string) {
                return std::nullopt;
            }
            if (subtype->domain == semantic::vhdl::ValueDomain::bit2
                || subtype->domain
                    == semantic::vhdl::ValueDomain::logic4
                || subtype->domain
                    == semantic::vhdl::ValueDomain::logic9
                || subtype->domain
                    == semantic::vhdl::ValueDomain::boolean) {
                return 1U;
            }
        }
        return std::nullopt;
    }

    void validate_aggregate_element(
        const SubtypeIndication& expected,
        const semantic::ExpressionId actual_id,
        const semantic::SourceSpanId source,
        const semantic::ScopeId expected_declaration_scope = {})
    {
        if (!aggregate_element_compatible(
                expected, actual_id, expected_declaration_scope)) {
            report(
                "FSIM-ELAB-VHARRAYAGG-009",
                "VHDL array aggregate element requires its exact "
                    "contextual subtype",
                source);
            return;
        }
        const auto actual = specialization_.find_expression(actual_id);
        if (actual && actual->vhdl != nullptr
            && actual->vhdl->kind
                == semantic::vhdl::ExpressionKind::logic_literal) {
            return;
        }
        const auto actual_subtype = expression_subtype(actual_id);
        if (actual && actual->vhdl != nullptr
            && actual->vhdl->kind
                != semantic::vhdl::ExpressionKind::string_literal) {
            const auto expected_operand = subtype_operand_type(expected, 0U);
            const auto actual_operand = operand_type(actual_id);
            if (scalar_class(expected_operand.kind)
                && scalar_class(actual_operand.kind)
                && types_conflict(actual_operand, expected_operand)) {
                report(
                    "FSIM-ELAB-VHARRAYAGG-014",
                    "VHDL aggregate element does not have the element type",
                    source);
                return;
            }
        }
        const auto context_compatible_bit_literal = actual
            && actual->vhdl != nullptr
            && actual->vhdl->kind
                == semantic::vhdl::ExpressionKind::logic_literal
            && actual->vhdl->text.size() == 3U
            && (actual->vhdl->text[1] == '0'
                || actual->vhdl->text[1] == '1');
        const bool context_compatible_string_literal
            = actual && actual->vhdl != nullptr
            && actual->vhdl->kind
                == semantic::vhdl::ExpressionKind::string_literal
            && contextual_string_array_value_for(
                actual_id, expected, actual->vhdl->scope,
                expected_declaration_scope);
        if (expected.domain == semantic::vhdl::ValueDomain::bit2
            && actual_subtype
            && actual_subtype->domain
                != semantic::vhdl::ValueDomain::unknown
            && actual_subtype->domain
                != semantic::vhdl::ValueDomain::bit2
            && !context_compatible_bit_literal
            && !context_compatible_string_literal) {
            report(
                "FSIM-ELAB-VHARRAYAGG-007",
                "two-state VHDL aggregate element requires an "
                    "explicit conversion",
                source);
        }
        if (actual && actual->vhdl != nullptr
            && actual->vhdl->kind
                == semantic::vhdl::ExpressionKind::string_literal) {
            const auto expected_profile = profile(
                expected);
            if (expected_profile.kind == ProfileKind::array
                && expected_profile.dimensions.size() == 1U) {
                const auto& dimension
                    = expected_profile.dimensions.front();
                const auto actual_characters = literal_width(actual_id);
                if (dimension.constrained && dimension.null_known
                    && dimension.null
                    && actual_characters && *actual_characters != 0U) {
                    report(
                        "FSIM-ELAB-VHARRAYAGG-006",
                        "VHDL array aggregate element width does not "
                            "match its context",
                        source);
                } else if (dimension.constrained && dimension.null_known
                    && !dimension.null && dimension.bounds_known
                    && dimension.minimum && dimension.maximum
                    && actual_characters) {
                    const auto extent = inclusive_extent(
                        *dimension.minimum, *dimension.maximum);
                    if (extent && *extent != *actual_characters) {
                        report(
                            "FSIM-ELAB-VHARRAYAGG-006",
                            "VHDL array aggregate element width does not "
                                "match its context",
                            source);
                    }
                }
                return;
            }
        }
        // Without an executable width a scalar of a bit or logic domain is
        // one bit; an array of them without bounds (an unconstrained element
        // subtype, IEEE 1076-2008 5.3.2.1: UVVM rand_tb_pkg's array of
        // t_unsigned_vector) takes its length from each element (9.3.3.3).
        const bool unbounded_array_element = !expected.executable_width
            && profile(expected).kind == ProfileKind::array;
        const auto expected_width = expected.executable_width
            ? std::optional<std::size_t> {
                  static_cast<std::size_t>(*expected.executable_width) }
            : unbounded_array_element ? std::nullopt
            : expected.domain == semantic::vhdl::ValueDomain::bit2
                    || expected.domain
                        == semantic::vhdl::ValueDomain::logic4
                    || expected.domain
                        == semantic::vhdl::ValueDomain::logic9
                    || expected.domain
                        == semantic::vhdl::ValueDomain::boolean
            ? std::optional<std::size_t> { 1U }
            : std::nullopt;
        const auto actual_width = literal_width(actual_id);
        // A STRING element holds 8 bits per CHARACTER; a literal or
        // concatenation of literals is counted in characters.
        const bool string_characters
            = expected.domain == semantic::vhdl::ValueDomain::string
            && expected_width && actual_width
            && *expected_width == 8U * *actual_width;
        if (expected_width && actual_width && !string_characters
            && *expected_width != *actual_width) {
            report(
                "FSIM-ELAB-VHARRAYAGG-006",
                "VHDL aggregate element width does not match its "
                    "context",
                source);
        }
    }

    void validate_record_aggregate(
        const semantic::vhdl::Expression& aggregate,
        const TypeDefinition& record)
    {
        for (const auto& association : aggregate.associations) {
            if ((!association.choice_spelling.empty()
                || association.choice_marker != support::ExpressionMarker::none)
                && association.choices.empty()) {
                report(
                    "FSIM-ELAB-VHAGG-002",
                    "record aggregate association is missing its "
                        "compiled choice metadata",
                    association.source);
                continue;
            }
            if (association.positional()) {
                continue;
            }
            if (choice_is_others(association)) {
                continue;
            }
            for (const auto choice_id : association.choices) {
                const auto choice = specialization_.find_expression(
                    choice_id);
                const auto named = choice && choice->vhdl != nullptr
                    && choice->vhdl->kind
                        == semantic::vhdl::ExpressionKind::name
                    && choice_element(record, choice->vhdl, { }).has_value();
                if (!named) {
                    report(
                        "FSIM-ELAB-VHAGG-008",
                        "record aggregate choices must be element names",
                        association.source);
                }
            }
        }
    }

    void validate_array_aggregate_element_types(
        const semantic::vhdl::Expression& aggregate,
        const TypeProfile& context,
        const SubtypeIndication& array_subtype,
        const SubtypeIndication& element,
        const semantic::ScopeId expected_declaration_scope,
        const std::size_t depth = 0U)
    {
        if (context.dimensions.empty()) {
            report(
                "FSIM-ELAB-VHARRAYAGG-009",
                "VHDL array aggregate element requires its exact "
                    "contextual subtype",
                aggregate.source);
            return;
        }
        const auto element_profile = profile(element);
        for (const auto& association : aggregate.associations) {
            const auto value = specialization_.find_expression(
                association.value);
            if (!value || value->vhdl == nullptr) {
                continue;
            }
            const auto& expression = *value->vhdl;
            if (depth == 0U && !context.dimensions.empty()
                && context.dimensions.front().null_known
                && context.dimensions.front().null) {
                const auto actual_subtype = expression_subtype(
                    association.value);
                const auto scope = expression.scope;
                if (actual_subtype
                    && same_nominal_array_type(
                        array_subtype, *actual_subtype, scope)) {
                    // This prepass sees the null outer context before
                    // individual choices are dispatched. Leave a same-type
                    // array value to that assignment path instead of
                    // treating it as one scalar element; null choices get
                    // segment-width validation there.
                    continue;
                }
            }
            if (context.dimensions.size() > 1U) {
                auto nested = context;
                nested.dimensions.erase(nested.dimensions.begin());
                if (expression.kind
                    == semantic::vhdl::ExpressionKind::aggregate) {
                    support::with_stack([&] { return validate_array_aggregate_element_types(
                        expression, nested, array_subtype, element,
                        expected_declaration_scope, depth + 1U); });
                    continue;
                }
                if (expression.kind
                        == semantic::vhdl::ExpressionKind::string_literal) {
                    continue;
                }
                if (expression.kind
                        == semantic::vhdl::ExpressionKind::call
                    && expression.marker
                        == support::ExpressionMarker::vhdl_qualified
                    && expression.operands.size() == 1U) {
                    const auto operand = specialization_.find_expression(
                        expression.operands.front());
                    const auto actual_subtype = expression_subtype(
                        association.value);
                    const auto actual_profile = actual_subtype
                        ? profile(*actual_subtype)
                        : TypeProfile { };
                    const auto expected_type = subtype_type(array_subtype);
                    const auto actual_type = actual_subtype
                        ? subtype_type(*actual_subtype)
                        : std::nullopt;
                    const auto expected_root = expected_type
                        ? array_root(*expected_type)
                        : std::nullopt;
                    const auto actual_root = actual_type
                        ? array_root(*actual_type)
                        : std::nullopt;
                    // A missing nominal root is not evidence that a
                    // qualified row has the expected array type.
                    const bool same_root = expected_root && actual_root
                        && same_type_root(*expected_root, *actual_root);
                    if (operand && operand->vhdl != nullptr
                        && operand->vhdl->kind
                            == semantic::vhdl::ExpressionKind::aggregate
                        && actual_profile.kind == ProfileKind::array
                        && actual_profile.dimensions.size()
                            == nested.dimensions.size()
                        && same_root) {
                        support::with_stack([&] { return validate_array_aggregate_element_types(
                            *operand->vhdl, nested, array_subtype, element,
                            expected_declaration_scope, depth + 1U); });
                    } else {
                        report(
                            "FSIM-ELAB-VHARRAYAGG-009",
                            "VHDL array aggregate element requires its exact "
                                "contextual subtype",
                            association.source);
                    }
                    continue;
                }
                report(
                    "FSIM-ELAB-VHAGG-015",
                    "an element association of a multidimensional VHDL "
                        "array aggregate is an aggregate of one dimension "
                        "less",
                    association.source);
                continue;
            }
            // VHDL-2008 9.3.3.3: a positional value of the aggregate's own
            // array type is a segment, including one of run-time length
            // (`(x, y) := f(n)`); segment widths are checked by the
            // bounded walk or at run time.
            if (association.positional()
                && expression.kind
                    != semantic::vhdl::ExpressionKind::aggregate
                && (positional_array_segment_count(association.value,
                        array_subtype, element, expression.scope)
                    || dynamic_array_segment(association.value,
                        array_subtype, element, expression.scope))) {
                continue;
            }

            if (expression.kind
                    == semantic::vhdl::ExpressionKind::call
                && expression.marker
                    == support::ExpressionMarker::vhdl_qualified
                && expression.operands.size() == 1U
                && (element_profile.kind == ProfileKind::array
                    || element_profile.kind == ProfileKind::record)) {
                const auto operand = specialization_.find_expression(
                    expression.operands.front());
                if (operand && operand->vhdl != nullptr
                    && operand->vhdl->kind
                        == semantic::vhdl::ExpressionKind::aggregate) {
                    if (!aggregate_element_compatible(
                            element, association.value,
                            expected_declaration_scope)) {
                        validate_aggregate_element(
                            element, association.value, association.source,
                            expected_declaration_scope);
                        continue;
                    }
                    if (element_profile.kind == ProfileKind::array) {
                        auto nested_element
                            = array_element_subtype(element);
                        if (!nested_element) {
                            nested_element = predefined_array_element_subtype(
                                element, expected_declaration_scope);
                        }
                        if (nested_element) {
                            support::with_stack([&] { return validate_array_aggregate_element_types(
                                *operand->vhdl, element_profile, element,
                                *nested_element, expected_declaration_scope,
                                depth + 1U); });
                        }
                    } else {
                        validate_aggregate(*operand->vhdl, element);
                    }
                    continue;
                }
            }
            if (expression.kind
                    == semantic::vhdl::ExpressionKind::aggregate
                && (element_profile.kind == ProfileKind::array
                    || element_profile.kind == ProfileKind::record)) {
                if (element_profile.kind == ProfileKind::array) {
                    auto nested_element
                        = array_element_subtype(element);
                    if (!nested_element) {
                        nested_element = predefined_array_element_subtype(
                            element, expected_declaration_scope);
                    }
                    if (nested_element) {
                        support::with_stack([&] { return validate_array_aggregate_element_types(
                            expression, element_profile, element,
                            *nested_element, expected_declaration_scope,
                            depth + 1U); });
                    }
                } else {
                    validate_aggregate(expression, element);
                }
                continue;
            }
            validate_aggregate_element(
                element, association.value, association.source,
                expected_declaration_scope);
        }
    }

    // An array aggregate whose length differs from its fully constrained
    // context's: the initial value of an object (14.4.2.5, 6.4.2.x) or
    // another value of the context's subtype (10.6.2.1, 9.3.5, 14.3.x).
    void report_aggregate_length(const semantic::vhdl::Expression& aggregate)
    {
        if (initial_value_ && aggregate.id == *initial_value_) {
            report("FSIM-ELAB-VHINIT-002",
                "the initial value of a VHDL object does not have the "
                "length of the object's subtype",
                aggregate.source);
            return;
        }
        report("FSIM-ELAB-VHARRAY-006",
            "VHDL array aggregate does not have the length of its "
            "context's subtype",
            aggregate.source);
    }

    void validate_array_aggregate(
        const semantic::vhdl::Expression& aggregate,
        TypeProfile context,
        const SubtypeIndication& array_subtype,
        const SubtypeIndication& element,
        const std::optional<semantic::TypeId> array_identity,
        const std::size_t array_dimension_index = 0U)
    {
        if (context.dimensions.empty()) {
            return;
        }
        const auto* array_definition
            = array_subtype.type_mark.target.valid()
            ? root_definition(array_subtype)
            : nullptr;
        // Preserve the declaration scope of element subtype marks only when
        // the expected array has a retained type identity; the aggregate
        // expression may live in a different design unit.
        const auto expected_declaration_scope
            = array_definition != nullptr
            ? type_declaration_scope(*array_definition)
            : semantic::ScopeId { };
        auto dimension = context.dimensions.front();
        if (!dimension.direction_known
            || (dimension.constrained
                && (!dimension.bounds_known || !dimension.null_known))) {
            validate_array_aggregate_element_types(
                aggregate, context, array_subtype, element,
                expected_declaration_scope);
            return;
        }
        // The direction is context-determined only if the original subtype
        // constrained it. Positional self-bounding below must not turn an
        // unconstrained profile into a fixed-direction context.
        const bool context_direction_determined
            = dimension.constrained && dimension.direction_known;
        const bool context_descending = dimension.descending;
        const auto positional_count = [&]() -> std::optional<std::uint64_t> {
            if (!semantic::vhdl::positional_aggregate(aggregate)) {
                return std::nullopt;
            }
            std::uint64_t count { };
            for (const auto& association : aggregate.associations) {
                const auto value
                    = specialization_.find_expression(association.value);
                const auto scope = value && value->vhdl != nullptr
                    ? value->vhdl->scope
                    : aggregate.scope;
                const auto segment_count = positional_array_segment_count(
                    association.value, array_subtype, element, scope);
                if (!segment_count
                    && dynamic_array_segment(
                        association.value, array_subtype, element, scope)) {
                    return std::nullopt;
                }
                const auto increment = segment_count.value_or(1U);
                if (increment
                    > std::numeric_limits<std::uint64_t>::max() - count) {
                    return std::nullopt;
                }
                count += increment;
            }
            return count;
        }();
        // A positional aggregate has as many elements as its associations
        // give (9.3.3.3): with another length than its fully constrained
        // context it does not belong to the context's subtype, a length
        // mismatch (14.4.2.5 for an initial value, 10.6.2.1, 9.3.5, 14.3.x
        // elsewhere), not an index left without a value.
        // Only a count every association proves: a segment of known
        // length, a row of a multidimensional aggregate, or one value that
        // is no literal, aggregate or array segment (an element). A string
        // literal or aggregate whose length is not known here is left to
        // the checks below.
        const auto proven_count = [&]() -> std::optional<std::uint64_t> {
            if (!positional_count) {
                return std::nullopt;
            }
            if (context.dimensions.size() > 1U) {
                return std::uint64_t { aggregate.associations.size() };
            }
            for (const auto& association : aggregate.associations) {
                const auto value
                    = specialization_.find_expression(association.value);
                if (!value || value->vhdl == nullptr) {
                    return std::nullopt;
                }
                if (positional_array_segment_count(association.value,
                        array_subtype, element, value->vhdl->scope)) {
                    continue;
                }
                if (value->vhdl->kind
                        == semantic::vhdl::ExpressionKind::string_literal
                    || value->vhdl->kind
                        == semantic::vhdl::ExpressionKind::aggregate) {
                    return std::nullopt;
                }
            }
            return positional_count;
        }();
        if (proven_count && dimension.constrained) {
            const auto contextual = dimension.null
                ? std::optional<std::uint64_t> { 0U }
                : dimension.minimum && dimension.maximum
                ? inclusive_extent(*dimension.minimum, *dimension.maximum)
                : std::nullopt;
            if (contextual && *contextual != *proven_count) {
                report_aggregate_length(aggregate);
                return;
            }
        }
        if (!dimension.constrained) {
            if (!positional_count || !dimension.minimum
                || *positional_count == 0U) {
                validate_array_aggregate_element_types(
                    aggregate, context, array_subtype, element,
                    expected_declaration_scope);
                return;
            }
            const auto last_offset = *positional_count - 1U;
            if (last_offset > static_cast<std::uint64_t>(
                    std::numeric_limits<std::int64_t>::max())) {
                report(
                    "FSIM-ELAB-VHARRAYAGG-003",
                    "VHDL array aggregate positional bounds exceed the "
                        "index subtype",
                    aggregate.associations.back().source);
                return;
            }
            const auto signed_offset = static_cast<std::int64_t>(last_offset);
            const auto first = dimension.descending
                ? dimension.maximum
                : dimension.minimum;
            const bool outside_index_subtype
                = !first || !dimension.maximum
                || (dimension.descending
                    ? static_cast<std::uint64_t>(*first)
                            - static_cast<std::uint64_t>(
                                *dimension.minimum)
                        < last_offset
                    : static_cast<std::uint64_t>(*dimension.maximum)
                            - static_cast<std::uint64_t>(*first)
                        < last_offset);
            if (outside_index_subtype) {
                report(
                    "FSIM-ELAB-VHARRAYAGG-003",
                    "VHDL array aggregate positional bounds exceed the "
                        "index subtype",
                    aggregate.associations.back().source);
                return;
            }
            const auto last = dimension.descending
                ? *first - signed_offset
                : *first + signed_offset;
            dimension.minimum = std::min(*first, last);
            dimension.maximum = std::max(*first, last);
            dimension.constrained = true;
            context.dimensions.front() = dimension;
        }
        struct AggregateChoiceRange {
            std::int64_t left { };
            std::int64_t right { };
            bool descending { };
            bool null { };
        };
        const auto range_choice = [&](const semantic::ExpressionId id)
            -> std::optional<AggregateChoiceRange> {
            const auto choice = specialization_.find_expression(id);
            if (!choice || choice->vhdl == nullptr
                || choice->vhdl->kind
                    != semantic::vhdl::ExpressionKind::call
                || (choice->vhdl->text != "'range"
                    && choice->vhdl->text != "'reverse_range")
                || choice->vhdl->operands.empty()
                || choice->vhdl->operands.size() > 2U) {
                return std::nullopt;
            }
            auto prefix = expression_subtype(
                choice->vhdl->operands.front());
            if (!prefix) {
                return std::nullopt;
            }
            const auto prefix_profile = profile(*prefix);
            if (prefix_profile.kind != ProfileKind::array) {
                return std::nullopt;
            }
            std::int64_t dimension { 1 };
            if (choice->vhdl->operands.size() == 2U) {
                std::unordered_set<std::uint32_t> active;
                const auto selected = static_integer(
                    choice->vhdl->operands[1], active);
                if (!selected) {
                    return std::nullopt;
                }
                dimension = *selected;
            }
            if (dimension <= 0
                || static_cast<std::uint64_t>(dimension)
                    > prefix_profile.dimensions.size()) {
                return std::nullopt;
            }
            const auto selected_index
                = static_cast<std::size_t>(dimension - 1);
            std::optional<RangeConstraint> selected_range;
            std::size_t constrained_dimension { };
            for (const auto& constraint : prefix->constraints) {
                if (constraint.kind != RangeKind::array_index) {
                    continue;
                }
                if (constrained_dimension++ == selected_index) {
                    selected_range = constraint;
                    break;
                }
            }
            if (!selected_range) {
                const auto* definition = root_definition(*prefix);
                if (definition != nullptr
                    && definition->form == TypeForm::array
                    && selected_index
                        < definition->array_dimensions.size()) {
                    const auto& array_dimension
                        = definition->array_dimensions[selected_index];
                    selected_range = array_dimension.constraint;
                }
            }
            if (!selected_range) {
                return std::nullopt;
            }
            const auto left = bound(
                selected_range->left,
                selected_range->left_expression);
            const auto right = bound(
                selected_range->right,
                selected_range->right_expression);
            if (!left || !right) {
                return std::nullopt;
            }
            auto selected_left = *left;
            auto selected_right = *right;
            auto descending = selected_range->descending;
            const auto null = selected_range->null
                || (descending ? *left < *right : *left > *right);
            if (choice->vhdl->text == "'reverse_range") {
                std::swap(selected_left, selected_right);
                descending = !descending;
            }
            return AggregateChoiceRange {
                selected_left, selected_right, descending, null };
        };
        // A named aggregate without `others` takes its bounds from its
        // smallest and largest choices; only its direction comes from the
        // context (IEEE 1076-2008 9.3.3.3).  It then converts to the
        // contextual subtype by length (9.3.3.3, 14.7.3.4 implicit subtype
        // conversion), so its choices are checked against its own bounds.
        const auto named_bounds = [&]()
            -> std::optional<std::pair<std::int64_t, std::int64_t>> {
            std::optional<std::int64_t> low;
            std::optional<std::int64_t> high;
            const auto include = [&](const std::int64_t index) {
                low = low ? std::min(*low, index) : index;
                high = high ? std::max(*high, index) : index;
            };
            const auto include_choice = [&](const semantic::ExpressionId id)
                -> bool {
                const auto choice = specialization_.find_expression(id);
                if (!choice || choice->vhdl == nullptr) {
                    return false;
                }
                const auto& value = *choice->vhdl;
                if (value.kind == semantic::vhdl::ExpressionKind::binary
                    && (value.range_direction != semantic::vhdl::WrittenRangeDirection::none)
                    && value.operands.size() == 2U) {
                    const auto left = array_aggregate_index_value(
                        array_definition, array_dimension_index,
                        value.operands[0]);
                    const auto right = array_aggregate_index_value(
                        array_definition, array_dimension_index,
                        value.operands[1]);
                    if (!left || !right
                        || (value.range_direction == semantic::vhdl::WrittenRangeDirection::to ? *left > *right
                                               : *left < *right)) {
                        return false;
                    }
                    include(*left);
                    include(*right);
                    return true;
                }
                if (value.kind == semantic::vhdl::ExpressionKind::call
                    && (value.text == "'range"
                        || value.text == "'reverse_range")) {
                    const auto bounds = range_choice(id);
                    if (!bounds || bounds->null) {
                        return false;
                    }
                    include(bounds->left);
                    include(bounds->right);
                    return true;
                }
                const auto index = array_aggregate_index_value(
                    array_definition, array_dimension_index, id);
                if (!index) {
                    return false;
                }
                include(*index);
                return true;
            };
            for (const auto& association : aggregate.associations) {
                if (association.positional() || association.choices.empty()
                    || choice_is_others(association)
                    || ((!association.choice_spelling.empty()
                        || association.choice_marker != support::ExpressionMarker::none)
                        && association.choice_marker
                            != support::ExpressionMarker::vhdl_array_choice)) {
                    return std::nullopt;
                }
                for (const auto choice : association.choices) {
                    if (!include_choice(choice)) {
                        return std::nullopt;
                    }
                }
            }
            if (!low || !high) {
                return std::nullopt;
            }
            return std::pair { *low, *high };
        };
        if (dimension.constrained && !dimension.null && dimension.minimum
            && dimension.maximum) {
            if (const auto natural = named_bounds()) {
                const auto contextual = inclusive_extent(
                    *dimension.minimum, *dimension.maximum);
                const auto own = inclusive_extent(
                    natural->first, natural->second);
                if (contextual && own && *contextual != *own) {
                    if (initial_value_ && aggregate.id == *initial_value_) {
                        report_aggregate_length(aggregate);
                    } else {
                        report(
                            "FSIM-ELAB-VHARRAYAGG-006",
                            "VHDL named array aggregate length does not "
                                "match its context",
                            aggregate.source);
                    }
                }
                dimension.minimum = natural->first;
                dimension.maximum = natural->second;
                context.dimensions.front() = dimension;
            }
        }
        if (!dimension.minimum || !dimension.maximum) {
            validate_array_aggregate_element_types(
                aggregate, context, array_subtype, element,
                expected_declaration_scope);
            return;
        }
        const auto minimum = *dimension.minimum;
        const auto maximum = *dimension.maximum;
        const auto distance = static_cast<std::uint64_t>(maximum)
            - static_cast<std::uint64_t>(minimum);
        if (distance == std::numeric_limits<std::uint64_t>::max()) {
            validate_array_aggregate_element_types(
                aggregate, context, array_subtype, element,
                expected_declaration_scope);
            return;
        }
        const auto element_count = dimension.null_known && dimension.null
            ? std::uint64_t { 0U }
            : distance + 1U;
        if (dimension.null) {
            validate_array_aggregate_element_types(
                aggregate, context, array_subtype, element,
                expected_declaration_scope);
        }
        std::unordered_set<std::int64_t> assigned;
        std::vector<std::pair<std::int64_t, std::int64_t>> assigned_segments;
        std::uint64_t assigned_segment_count { };
        bool has_others = false;
        bool dynamic_sole_choice = false;
        // After a positional segment of run-time length, later positions are
        // known only at run time.
        bool dynamic_positional_segment = false;
        bool positional_exhausted = dimension.null;
        auto positional = dimension.descending ? maximum : minimum;
        const auto covered_by_segment = [&](const std::int64_t index) {
            return std::ranges::any_of(
                assigned_segments, [&](const auto& segment) {
                    return index >= segment.first && index <= segment.second;
                });
        };

        const auto validate_value = [&](const semantic::ExpressionId value,
                                        const semantic::SourceSpanId source)
            -> void {
            const auto expression = specialization_.find_expression(value);
            if (expression && expression->vhdl != nullptr
                && expression->vhdl->kind
                    == semantic::vhdl::ExpressionKind::call
                && expression->vhdl->marker
                    == support::ExpressionMarker::vhdl_qualified
                && expression->vhdl->operands.size() == 1U) {
                const auto element_profile = profile(
                    element);
                const auto operand = specialization_.find_expression(
                    expression->vhdl->operands.front());
                if ((element_profile.kind == ProfileKind::array
                        || element_profile.kind == ProfileKind::string
                        || element_profile.kind == ProfileKind::record)
                    && operand && operand->vhdl != nullptr
                    && operand->vhdl->kind
                        == semantic::vhdl::ExpressionKind::aggregate) {
                    if (aggregate_element_compatible(
                            element, value, expected_declaration_scope)) {
                        validate_aggregate(value, element);
                    } else {
                        validate_aggregate_element(
                            element, value, source,
                            expected_declaration_scope);
                    }
                    return;
                }
            }
            if (context.dimensions.size() > 1U && expression
                && expression->vhdl != nullptr
                && expression->vhdl->kind
                    == semantic::vhdl::ExpressionKind::aggregate) {
                auto nested = context;
                nested.dimensions.erase(nested.dimensions.begin());
                validate_array_aggregate(
                    *expression->vhdl, std::move(nested), array_subtype,
                    element, array_identity, array_dimension_index + 1U);
                return;
            }
            if (expression && expression->vhdl != nullptr
                && expression->vhdl->kind
                    == semantic::vhdl::ExpressionKind::aggregate) {
                const auto element_profile = profile(
                    element);
                if (element_profile.kind == ProfileKind::array
                    || element_profile.kind == ProfileKind::string
                    || element_profile.kind == ProfileKind::record) {
                    validate_aggregate(value, element);
                    return;
                }
            }
            if (context.dimensions.size() > 1U && expression
                && expression->vhdl != nullptr
                && expression->vhdl->kind
                    == semantic::vhdl::ExpressionKind::string_literal) {
                // Enum membership does not depend on the row bounds. Check
                // it before an unconstrained dimension exits the width path.
                const auto string_enum_membership
                    = contextual_string_enum_membership_for(
                        value, element, expression->vhdl->scope,
                        expected_declaration_scope);
                if (string_enum_membership
                    && !*string_enum_membership) {
                    report(
                        "FSIM-ELAB-VHARRAYAGG-014",
                        "VHDL aggregate element does not have the element type",
                        source);
                    return;
                }
                std::uint64_t expected_elements { 1U };
                for (auto nested_dimension
                         = context.dimensions.begin() + 1;
                    nested_dimension != context.dimensions.end();
                    ++nested_dimension) {
                    // An unconstrained index subtype range does not fix a
                    // row's length. Only a constrained dimension supplies
                    // an exact width for this contextual string check.
                    if (!nested_dimension->constrained
                        || !nested_dimension->minimum
                        || !nested_dimension->maximum) {
                        return;
                    }
                    const auto extent = inclusive_extent(
                        *nested_dimension->minimum,
                        *nested_dimension->maximum);
                    if (!extent) {
                        return;
                    }
                    const auto count = *extent;
                    if (count != 0U
                        && expected_elements
                            > std::numeric_limits<std::uint64_t>::max()
                                / count) {
                        return;
                    }
                    expected_elements *= count;
                }
                const auto actual_width = literal_width(value);
                if (actual_width
                    && expected_elements != *actual_width) {
                    report(
                        "FSIM-ELAB-VHARRAYAGG-006",
                        "VHDL aggregate element width does not match its "
                            "context",
                        source);
                }
                return;
            }
            validate_aggregate_element(
                element, value, source, expected_declaration_scope);
        };
        const auto assign = [&](const std::int64_t index,
                                const semantic::ExpressionId value,
                                const semantic::SourceSpanId source) {
            if (dimension.null || index < minimum || index > maximum) {
                report(
                    "FSIM-ELAB-VHARRAYAGG-003",
                    "VHDL array aggregate index is outside the "
                        "contextual range",
                    source);
                return;
            }
            if (covered_by_segment(index)) {
                report(
                    "FSIM-ELAB-VHARRAYAGG-004",
                    "VHDL array aggregate index overlaps a positional "
                        "segment",
                    source);
                return;
            }
            if (!assigned.insert(index).second) {
                report(
                    "FSIM-ELAB-VHARRAYAGG-004",
                    "VHDL array aggregate index is assigned more than "
                        "once",
                    source);
                return;
            }
            validate_value(value, source);
        };
        const auto assign_positional_segment = [&](
                                                      const std::uint64_t count,
                                                      const semantic::SourceSpanId source) {
            if (count == 0U || positional_exhausted) {
                report(
                    "FSIM-ELAB-VHARRAYAGG-003",
                    "VHDL array aggregate segment is outside the "
                        "contextual range",
                    source);
                return;
            }
            const auto offset = count - 1U;
            if (offset > static_cast<std::uint64_t>(
                    std::numeric_limits<std::int64_t>::max())) {
                report(
                    "FSIM-ELAB-VHARRAYAGG-003",
                    "VHDL array aggregate segment exceeds the "
                        "contextual range",
                    source);
                return;
            }
            const bool index_overflow = dimension.descending
                ? static_cast<std::uint64_t>(positional)
                        - static_cast<std::uint64_t>(
                            std::numeric_limits<std::int64_t>::min())
                    < offset
                : static_cast<std::uint64_t>(
                          std::numeric_limits<std::int64_t>::max())
                        - static_cast<std::uint64_t>(positional)
                    < offset;
            if (index_overflow) {
                report(
                    "FSIM-ELAB-VHARRAYAGG-003",
                    "VHDL array aggregate segment exceeds the "
                        "contextual range",
                    source);
                return;
            }
            const auto signed_offset = static_cast<std::int64_t>(offset);
            const auto last = dimension.descending
                ? positional - signed_offset
                : positional + signed_offset;
            if (positional < minimum || positional > maximum
                || last < minimum || last > maximum) {
                report(
                    "FSIM-ELAB-VHARRAYAGG-003",
                    "VHDL array aggregate segment is outside the "
                        "contextual range",
                    source);
                return;
            }
            const auto low = std::min(positional, last);
            const auto high = std::max(positional, last);
            const bool overlaps_segment = std::ranges::any_of(
                assigned_segments, [&](const auto& segment) {
                    return low <= segment.second && high >= segment.first;
                });
            const bool overlaps_index = std::ranges::any_of(
                assigned, [&](const auto index) {
                    return index >= low && index <= high;
                });
            if (overlaps_segment || overlaps_index
                || count > std::numeric_limits<std::uint64_t>::max()
                    - assigned_segment_count) {
                report(
                    "FSIM-ELAB-VHARRAYAGG-004",
                    "VHDL array aggregate has overlapping positional "
                        "segments",
                    source);
                return;
            }
            assigned_segments.emplace_back(low, high);
            assigned_segment_count += count;
            if ((dimension.descending
                    && last
                        == std::numeric_limits<std::int64_t>::min())
                || (!dimension.descending
                    && last
                        == std::numeric_limits<std::int64_t>::max())) {
                positional_exhausted = true;
            } else {
                positional = last + (dimension.descending ? -1 : 1);
            }
        };

        const auto contextual_string_array_value =
            [&](const semantic::ExpressionId value,
                const semantic::ScopeId scope) {
                return contextual_string_array_value_for(
                    value, array_subtype, scope,
                    expected_declaration_scope);
            };
        const auto same_nominal_array_value =
            [&](const semantic::ExpressionId value) {
                const auto expression = specialization_.find_expression(value);
                const auto scope = expression && expression->vhdl != nullptr
                    ? expression->vhdl->scope
                    : aggregate.scope;
                if (expression && expression->vhdl != nullptr
                    && expression->vhdl->kind
                        == semantic::vhdl::ExpressionKind::string_literal) {
                    // Untyped string literals acquire the array context here;
                    // their parser-provided STRING placeholder is not a
                    // nominal type identity.
                    return contextual_string_array_value(value, scope);
                }
                const auto subtype = expression_subtype(value);
                return subtype && same_nominal_array_type(
                    array_subtype, *subtype, scope);
            };
        const auto validate_null_range_value = [&](
            const semantic::ExpressionId value,
            const semantic::SourceSpanId source) {
            const bool same_nominal = same_nominal_array_value(value);
            if (same_nominal) {
                const auto expression
                    = specialization_.find_expression(value);
                const auto scope = expression && expression->vhdl != nullptr
                    ? expression->vhdl->scope
                    : aggregate.scope;
                const auto segment_count = positional_array_segment_count(
                    value, array_subtype, element, scope);
                if (!segment_count || *segment_count != 0U) {
                    report(
                        "FSIM-ELAB-VHARRAYAGG-006",
                        "VHDL array aggregate element width does not match "
                            "its context",
                        source);
                }
                return;
            }
            const auto expression
                = specialization_.find_expression(value);
            std::optional<SubtypeIndication> actual_subtype;
            if (expression && expression->vhdl != nullptr
                && expression->vhdl->kind
                    != semantic::vhdl::ExpressionKind::string_literal) {
                actual_subtype = expression_subtype(value);
            }
            if (actual_subtype) {
                const auto actual_profile = profile(*actual_subtype);
                const auto element_profile = profile(element);
                const auto scope = expression->vhdl->scope;
                if (actual_profile.kind == ProfileKind::array
                    && (element_profile.kind != ProfileKind::array
                        || !same_nominal_array_type(
                            element, *actual_subtype, scope))) {
                    report(
                        "FSIM-ELAB-VHARRAYAGG-009",
                        "VHDL array aggregate element requires its exact "
                            "contextual subtype",
                        source);
                    return;
                }
            }
            validate_value(value, source);
        };
        const auto null_range_has_single_association =
            [&](const auto& association) {
                if (aggregate.associations.size() == 1U
                    && association.choices.size() == 1U) {
                    return true;
                }
                report(
                    "FSIM-ELAB-VHARRAYAGG-011",
                    "a VHDL array aggregate choice that is a null range "
                        "must be the sole association and have one choice "
                        "(IEEE 1076-2008 9.3.3.3)",
                    association.source);
                return false;
            };

        // Whether a range choice supplies a slice is distinct from whether
        // its value has the aggregate's nominal array type.
        const auto slice_value = [&](const semantic::ExpressionId value,
                                     const std::int64_t left,
                                     const std::int64_t right) {
            const auto extent = inclusive_extent(
                std::min(left, right), std::max(left, right));
            if (!extent) {
                return false;
            }
            const auto count = *extent;
            if (!same_nominal_array_value(value)) {
                return false;
            }
            const auto expression = specialization_.find_expression(value);
            if (!expression || expression->vhdl == nullptr) {
                return false;
            }
            const auto segment_count = positional_array_segment_count(
                value, array_subtype, element, expression->vhdl->scope);
            return segment_count && *segment_count == count;
        };
        const auto validate_array_range_direction =
            [&](const semantic::ExpressionId value,
                const bool choice_descending,
                const semantic::SourceSpanId source) {
                if (!context_direction_determined
                    || choice_descending == context_descending
                    || !same_nominal_array_value(value)) {
                    return true;
                }
                // IEEE 1076-2008/2019 9.3.3.3: an array-valued range
                // association of the aggregate's nominal array type follows
                // the direction fixed by the surrounding subtype.
                report(
                    "FSIM-ELAB-VHARRAYAGG-010",
                    "VHDL array-valued range choice direction differs from "
                        "the context-determined aggregate direction",
                    source);
                return false;
            };
        const auto validate_untyped_nested_segment =
            [&](const auto& self, const semantic::ExpressionId value_id)
                -> void {
            const auto expression
                = specialization_.find_expression(value_id);
            if (!expression || expression->vhdl == nullptr
                || expression->vhdl->kind
                    != semantic::vhdl::ExpressionKind::aggregate) {
                return;
            }
            for (const auto& association : expression->vhdl->associations) {
                const auto child
                    = specialization_.find_expression(association.value);
                const auto scope = child && child->vhdl != nullptr
                    ? child->vhdl->scope
                    : expression->vhdl->scope;
                if (child && child->vhdl != nullptr
                    && child->vhdl->kind
                        == semantic::vhdl::ExpressionKind::aggregate
                    && !expression_subtype(association.value)) {
                    self(self, association.value);
                    continue;
                }
                if (positional_array_segment_count(
                        association.value, array_subtype, element, scope)) {
                    continue;
                }
                validate_aggregate_element(
                    element, association.value, association.source,
                    expected_declaration_scope);
            }
        };

        for (const auto& association : aggregate.associations) {
            if ((!association.choice_spelling.empty()
                || association.choice_marker != support::ExpressionMarker::none)
                && association.choices.empty()) {
                report(
                    "FSIM-ELAB-VHARRAYAGG-002",
                    "VHDL array aggregate association is missing its "
                        "compiled choice metadata",
                    association.source);
                continue;
            }
            if (association.positional()) {
                const auto value
                    = specialization_.find_expression(association.value);
                const auto scope = value && value->vhdl != nullptr
                    ? value->vhdl->scope
                    : aggregate.scope;
                const auto segment_count = positional_array_segment_count(
                    association.value, array_subtype, element, scope);
                if (segment_count) {
                    if (*segment_count != 0U) {
                        assign_positional_segment(
                            *segment_count, association.source);
                    }
                    if (value && value->vhdl != nullptr
                        && value->vhdl->kind
                            == semantic::vhdl::ExpressionKind::aggregate
                        && !expression_subtype(association.value)) {
                        validate_untyped_nested_segment(
                            validate_untyped_nested_segment,
                            association.value);
                    }
                    continue;
                }
                if (dynamic_array_segment(
                        association.value, array_subtype, element, scope)) {
                    dynamic_positional_segment = true;
                    continue;
                }
                if (dynamic_positional_segment) {
                    validate_aggregate_element(element, association.value,
                        association.source, expected_declaration_scope);
                    continue;
                }
                if (positional_exhausted) {
                    report(
                        "FSIM-ELAB-VHARRAYAGG-003",
                        "VHDL array aggregate index is outside the "
                            "contextual range",
                        association.source);
                    continue;
                }
                assign(positional, association.value, association.source);
                if ((dimension.descending
                        && positional
                            == std::numeric_limits<std::int64_t>::min())
                    || (!dimension.descending
                        && positional
                            == std::numeric_limits<std::int64_t>::max())) {
                    positional_exhausted = true;
                } else {
                    positional += dimension.descending ? -1 : 1;
                }
                continue;
            }
            if (choice_is_others(association)) {
                if (association.choices.size() != 1U) {
                    report(
                        "FSIM-ELAB-VHARRAYAGG-008",
                        "an others array association cannot be "
                            "combined with another choice",
                        association.source);
                } else if (has_others) {
                    report(
                        "FSIM-ELAB-VHARRAYAGG-004",
                        "VHDL array aggregate has more than one others "
                            "association",
                        association.source);
                }
                has_others = true;
                validate_value(association.value, association.source);
                continue;
            }
            const auto assign_choice = [&](const semantic::ExpressionId choice_id)
                -> void {
                const auto choice = specialization_.find_expression(
                    choice_id);
                if (!choice || choice->vhdl == nullptr) {
                    return;
                }
                const auto& value = *choice->vhdl;
                if (value.kind
                        == semantic::vhdl::ExpressionKind::binary
                    && (value.range_direction != semantic::vhdl::WrittenRangeDirection::none)
                    && value.operands.size() == 2U) {
                    const auto left = array_aggregate_index_value(
                        array_definition, array_dimension_index,
                        value.operands[0]);
                    const auto right = array_aggregate_index_value(
                        array_definition, array_dimension_index,
                        value.operands[1]);
                    if (!left || !right) {
                        // A non-static range is allowed as the only choice
                        // of the only association (IEEE 1076-2008 9.3.3.3);
                        // its length is checked when it is evaluated.
                        if (aggregate.associations.size() == 1U
                            && association.choices.size() == 1U) {
                            dynamic_sole_choice = true;
                            validate_value(
                                association.value, association.source);
                            return;
                        }
                        report(
                            "FSIM-ELAB-DYNINDEX-002",
                            "VHDL aggregate choice requires a locally "
                                "static value of the declared index type",
                            value.source);
                        return;
                    }
                    const auto step = value.range_direction == semantic::vhdl::WrittenRangeDirection::downto ? -1 : 1;
                    if (!validate_array_range_direction(
                            association.value, step < 0, value.source)) {
                        return;
                    }
                    if ((step < 0 && *left < *right)
                        || (step > 0 && *left > *right)) {
                        // A null choice contributes no indices, but its
                        // expression still has the aggregate element or
                        // array-segment context and must be type-checked.
                        if (!null_range_has_single_association(
                                association)) {
                            return;
                        }
                        validate_null_range_value(
                            association.value, association.source);
                        return;
                    }
                    // An array-valued range choice supplies a slice (IEEE
                    // 1076-2008 9.3.3.3); its indices are assigned without
                    // the element check.
                    const bool slice = slice_value(
                        association.value, *left, *right);
                    for (auto index = *left;; index += step) {
                        if (slice) {
                            if (index < minimum || index > maximum
                                || covered_by_segment(index)
                                || !assigned.insert(index).second) {
                                report(
                                    "FSIM-ELAB-VHARRAYAGG-003",
                                    "VHDL array aggregate slice is outside "
                                        "the contextual range or overlaps "
                                        "another choice",
                                    association.source);
                                break;
                            }
                        } else {
                            assign(
                                index, association.value,
                                association.source);
                        }
                        if (index == *right) {
                            break;
                        }
                        if ((step < 0 && index < *right)
                            || (step > 0 && index > *right)) {
                            break;
                        }
                    }
                    return;
                }
                if (value.kind
                        == semantic::vhdl::ExpressionKind::call
                    && (value.text == "'range"
                        || value.text == "'reverse_range")) {
                    const auto bounds = range_choice(choice_id);
                    if (!bounds) {
                        report(
                            "FSIM-ELAB-VHARRAYAGG-003",
                            "VHDL array range choices require a concrete, "
                                "bounded array range",
                            value.source);
                        return;
                    }
                    const auto left = bounds->left;
                    const auto right = bounds->right;
                    if (!validate_array_range_direction(
                            association.value, bounds->descending,
                            value.source)) {
                        return;
                    }
                    if (bounds->null) {
                        // A null range contributes no indices, but the
                        // associated value still has to be type-correct and
                        // an array-valued slice must have zero elements.
                        if (!null_range_has_single_association(
                                association)) {
                            return;
                        }
                        validate_null_range_value(
                            association.value, association.source);
                        return;
                    }
                    const auto low = std::min(left, right);
                    const auto high = std::max(left, right);
                    if (low < minimum || high > maximum) {
                        report(
                            "FSIM-ELAB-VHARRAYAGG-003",
                            "VHDL array aggregate index is outside the "
                                "contextual range",
                            value.source);
                        return;
                    }
                    const auto distance
                        = static_cast<std::uint64_t>(high)
                        - static_cast<std::uint64_t>(low);
                    if (distance >= element_count) {
                        report(
                            "FSIM-ELAB-VHARRAYAGG-003",
                            "VHDL array range choice exceeds the contextual "
                                "range",
                            value.source);
                        return;
                    }
                    auto index = left;
                    while (true) {
                        assign(index, association.value, association.source);
                        if (index == right) {
                            break;
                        }
                        if (bounds->descending) {
                            if (index
                                == std::numeric_limits<std::int64_t>::min()) {
                                return;
                            }
                            --index;
                        } else {
                            if (index
                                == std::numeric_limits<std::int64_t>::max()) {
                                return;
                            }
                            ++index;
                        }
                    }
                    return;
                }
                // A discrete subtype name chooses its range (IEEE
                // 1076-2008 9.3.3.1, 9.3.3.3).
                if (value.kind == semantic::vhdl::ExpressionKind::name
                    && value.referenced_name
                    && value.referenced_name->selected) {
                    const auto declaration = specialization_.find_declaration(
                        *value.referenced_name->selected);
                    const auto type = declaration && declaration->vhdl != nullptr
                            && (declaration->vhdl->form
                                    == semantic::vhdl::DeclarationForm::subtype
                                || declaration->vhdl->form
                                    == semantic::vhdl::DeclarationForm::type)
                            && declaration->vhdl->declared_type
                        ? specialization_.find_type(
                              *declaration->vhdl->declared_type)
                        : std::nullopt;
                    const auto* range = type && type->vhdl != nullptr
                            && !type->vhdl->base.constraints.empty()
                        ? &type->vhdl->base.constraints.front()
                        : type && type->vhdl != nullptr
                            && type->vhdl->scalar_range
                        ? &*type->vhdl->scalar_range
                        : nullptr;
                    if (range != nullptr) {
                        std::unordered_set<std::uint32_t> active;
                        const auto bound = [&](const std::optional<std::int64_t>& literal,
                                               const std::optional<semantic::ExpressionId>& expression)
                            -> std::optional<std::int64_t> {
                            if (literal) {
                                return literal;
                            }
                            return expression ? static_integer(*expression, active)
                                              : std::nullopt;
                        };
                        const auto left = bound(range->left, range->left_expression);
                        const auto right = bound(range->right, range->right_expression);
                        if (left && right) {
                            const auto low = std::min(*left, *right);
                            const auto high = std::max(*left, *right);
                            if (low < minimum || high > maximum
                                || static_cast<std::uint64_t>(high)
                                        - static_cast<std::uint64_t>(low)
                                    >= element_count) {
                                report(
                                    "FSIM-ELAB-VHARRAYAGG-003",
                                    "VHDL array aggregate index is outside the "
                                        "contextual range",
                                    value.source);
                                return;
                            }
                            for (auto index = low;; ++index) {
                                assign(index, association.value,
                                    association.source);
                                if (index == high) {
                                    break;
                                }
                            }
                            return;
                        }
                    }
                }
                const auto index = array_aggregate_index_value(
                    array_definition, array_dimension_index, choice_id);
                if (!index) {
                    report(
                        "FSIM-ELAB-DYNINDEX-002",
                        "VHDL aggregate choice requires a locally "
                            "static value of the declared index type",
                        value.source);
                    return;
                }
                assign(*index, association.value, association.source);
            };
            for (const auto choice_id : association.choices) {
                assign_choice(choice_id);
            }
        }
        if (!has_others && !dynamic_sole_choice
            && !dynamic_positional_segment
            && static_cast<std::uint64_t>(assigned.size())
                    + assigned_segment_count
                < element_count) {
            report(
                "FSIM-ELAB-VHARRAYAGG-005",
                "VHDL array aggregate is missing an index",
                aggregate.source);
        }
    }

    void validate_aggregate(
        const semantic::vhdl::Expression& aggregate,
        const SubtypeIndication& target)
    {
        const auto context = profile(target);
        // A named subtype of STRING is an array context too.
        if (context.kind == ProfileKind::array
            || context.kind == ProfileKind::string) {
            auto element = array_element_subtype(target);
            if (!element) {
                element = predefined_array_element_subtype(
                    target, aggregate.scope);
            }
            if (element) {
                const auto* definition = root_definition(target);
                const auto array_identity = definition != nullptr
                        && definition->form == TypeForm::array
                    ? std::optional { definition->id }
                    : std::nullopt;
                validate_array_aggregate(
                    aggregate, context, target, *element, array_identity);
            }
            return;
        }
        const auto* definition = root_definition(target);
        if (definition != nullptr
            && definition->form == TypeForm::record) {
            validate_record_aggregate(aggregate, *definition);
            return;
        }
        // STD.ENV.TIME_RECORD is compiler-owned and has no type definition
        // (IEEE 1076-2019 16.5); the lowerer lays out and checks its
        // aggregate.
        if (definition == nullptr
            && vhdl_environment_time_record_subtype(
                specialization_, target, aggregate.scope)) {
            return;
        }
        report(
            "FSIM-ELAB-VHAGG-001",
            "a VHDL aggregate requires an array or record context",
            aggregate.source);
    }

    void validate_array_attribute(
        const semantic::vhdl::Expression& expression,
        const bool discrete_range_context)
    {
        const auto attribute
            = semantic::vhdl::is_scalar_bound_attribute(expression.text)
            || expression.text == "'length" || expression.text == "'ascending"
            || expression.text == "'range"
            || expression.text == "'reverse_range";
        if (!attribute || expression.operands.empty()) {
            return;
        }
        auto prefix = expression_subtype(
            expression.operands.front());
        if (!prefix) {
            const auto prefix_expression
                = specialization_.find_expression(
                    expression.operands.front());
            const auto prefix_type = [&]() -> std::optional<semantic::TypeId> {
                if (!prefix_expression || prefix_expression->vhdl == nullptr
                    || prefix_expression->vhdl->kind
                        != semantic::vhdl::ExpressionKind::name) {
                    return std::nullopt;
                }
                // The prefix denotes a type when analysis selected a type
                // or subtype declaration for it (12.3; T'LENGTH, 16.2).
                const auto& prefix_value = *prefix_expression->vhdl;
                if (const auto stored = prefix_value.referenced_name
                        ? stored_mark_type(*prefix_value.referenced_name,
                              prefix_value.scope)
                        : std::nullopt) {
                    return *stored;
                }
                // Nothing stored: no type (gate BD2 K3).
                return std::optional<semantic::TypeId> { };
            }();
            const auto* prefix_definition = prefix_type
                ? type_definition(*prefix_type)
                : nullptr;
            if (prefix_definition != nullptr) {
                auto subtype = prefix_definition->base;
                subtype.type_mark.target = prefix_definition->id;
                if (subtype.type_mark.spelling.empty()) {
                    subtype.type_mark.spelling
                        = prefix_definition->name;
                }
                // The base's written mark denotes the base, not this type.
                subtype.written_type_mark.reset();
                if (prefix_definition->declaration.valid()) {
                    semantic::vhdl::set_declared_mark(
                        subtype, prefix_definition->declaration);
                }
                prefix = specialized_subtype(std::move(subtype));
            }
        }
        if (!prefix) {
            return;
        }
        const auto prefix_profile = profile(*prefix);
        // An object of a range record type is the operand of a range
        // expression; its elements give the bounds and direction (IEEE
        // 1076-2019 5.3.3.2), which a discrete range or loop reads as
        // `R'LEFT`, `R'RIGHT`, `R'ASCENDING` or `R'RANGE`.
        if (prefix_profile.kind == ProfileKind::record
            && expression.operands.size() == 1U
            && (expression.text == "'left" || expression.text == "'right"
                || expression.text == "'ascending"
                || expression.text == "'range"
                || expression.text == "'reverse_range")) {
            auto current = *prefix;
            const TypeDefinition* definition = nullptr;
            for (;;) {
                definition = current.type_mark.target.valid()
                    ? type_definition(current.type_mark.target)
                    : nullptr;
                if (definition == nullptr
                    || (definition->form != TypeForm::subtype
                        && definition->form != TypeForm::alias)) {
                    break;
                }
                current = definition->base;
            }
            // The elements by lexical identity (15.4.3), interned once.
            static const std::array<support::SymbolId, 3U> range_record {
                support::vhdl_symbol("left"), support::vhdl_symbol("right"),
                support::vhdl_symbol("direction")
            };
            if (definition != nullptr && definition->form == TypeForm::record
                && definition->record_elements.size() == range_record.size()
                && std::ranges::equal(definition->record_elements, range_record,
                    [](const semantic::vhdl::RecordElement& element,
                        const support::SymbolId name) {
                        return element.symbol == name;
                    })
                && equal_ignoring_ascii_case(
                    simple_name_of(definition->record_elements.back()
                                       .subtype.type_mark.spelling),
                    "range_direction")) {
                return;
            }
        }
        // Only an array attribute takes a dimension argument; 'LEFT, 'RIGHT,
        // 'LOW and 'HIGH of a scalar have none (IEEE 1076-1993 14.1).
        if (expression.operands.size() == 2U
            && (prefix_profile.kind == ProfileKind::scalar
                || prefix_profile.kind == ProfileKind::integer
                || prefix_profile.kind == ProfileKind::enumeration)
            && (semantic::vhdl::is_scalar_bound_attribute(expression.text))) {
            report("FSIM-ELAB-VHATTR-015",
                "the scalar attribute " + expression.text
                    + " does not take an argument",
                expression.source);
            return;
        }
        if (prefix_profile.kind == ProfileKind::unknown
            || (prefix_profile.kind != ProfileKind::array
                && prefix_profile.kind != ProfileKind::record)) {
            return;
        }
        if (prefix_profile.kind == ProfileKind::array
            && prefix_profile.dimensions.empty()) {
            return;
        }
        // An unconstrained interface object (a port or subprogram formal)
        // takes its index ranges from its actual (IEEE 1076-2008 6.5.6.3).
        const auto interface_prefix = [&] {
            auto prefix_expression = specialization_.find_expression(
                expression.operands.front());
            // An element of an interface object also takes its bounds from
            // the actual (IEEE 1076-2008 5.3.2.2).
            while (prefix_expression
                 && prefix_expression->vhdl != nullptr
                 && (prefix_expression->vhdl->kind
                         == semantic::vhdl::ExpressionKind::index
                     || prefix_expression->vhdl->kind
                         == semantic::vhdl::ExpressionKind::slice
                     || (prefix_expression->vhdl->kind
                             == semantic::vhdl::ExpressionKind::call
                         && prefix_expression->vhdl->marker
                             == support::ExpressionMarker::vhdl_member))
                 && !prefix_expression->vhdl->operands.empty()) {
                prefix_expression = specialization_.find_expression(
                    prefix_expression->vhdl->operands.front());
            }
            if (!prefix_expression || prefix_expression->vhdl == nullptr) {
                return false;
            }
            auto selected = prefix_expression->vhdl->referenced_name
                    ? prefix_expression->vhdl->referenced_name->selected
                    : std::nullopt;
            // A selected record-field name may have no retained object
            // identity. Recover its object prefix only through ordinary
            // scoped declaration resolution.
            if (prefix_expression->vhdl->kind
                    == semantic::vhdl::ExpressionKind::name
                && !selected
                && !(prefix_expression->vhdl->referenced_name
                    && prefix_expression->vhdl->referenced_name->analyzed)) {
                const auto& text = prefix_expression->vhdl->text;
                auto separator = text.find('.');
                if (!text.empty() && text.front() == '\\') {
                    const auto closing = text.find('\\', 1U);
                    separator = closing != std::string::npos
                            && closing + 1U < text.size()
                            && text[closing + 1U] == '.'
                        ? closing + 1U
                        : std::string::npos;
                }
                using Form = semantic::vhdl::DeclarationForm;
                const semantic::CompiledDeclarationPredicate object
                    = [](const semantic::CompiledDeclarationView& candidate) {
                          if (candidate.vhdl == nullptr) {
                              return false;
                          }
                          const auto form = candidate.vhdl->form;
                          return semantic::vhdl::is_value_object_form(form)
                              || form == Form::alias;
                      };
                if (separator != std::string::npos) {
                    semantic::vhdl::Name object_name;
                    object_name.spelling = text.substr(0U, separator);
                    object_name.canonical = object_name.spelling;
                    // A selected name stores no resolution of its prefix.
                    semantic::note_vhdl_unstored_reference(
                        "Validator::selected_prefix_object",
                        object_name.spelling,
                        prefix_expression->vhdl->scope);
                    selected = semantic::CompiledDesignResolver {
                                   specialization_ }
                                   .resolve_vhdl(object_name,
                                       prefix_expression->vhdl->scope,
                                       object)
                                   .unique();
                }
            }
            if (!selected) {
                return false;
            }
            // An alias of a whole object whose subtype indication is absent
            // or unconstrained is viewed with the object's index ranges
            // (IEEE 1076-2008 6.6.2 c) 1), 2), d)); an element or slice
            // target (the alias's initializer) has its own.
            for (std::size_t depth { }; depth < 64U; ++depth) {
                const auto alias = specialization_.find_declaration(*selected);
                if (!alias || alias->vhdl == nullptr
                    || alias->vhdl->form != semantic::vhdl::DeclarationForm::alias
                    || alias->vhdl->alias_signature || alias->vhdl->initializer
                    || alias->vhdl->declared_type || !alias->vhdl->alias_target
                    || !alias->vhdl->alias_target->selected
                    || alias->vhdl->alias_target->selected_parts != 0U) {
                    break;
                }
                if (alias->vhdl->subtype) {
                    const auto viewed = profile(
                        *alias->vhdl->subtype, alias->vhdl->scope);
                    if (viewed.kind != ProfileKind::array
                        || std::ranges::any_of(viewed.dimensions,
                            [](const ArrayDimensionProfile& dimension) {
                                return dimension.constrained;
                            })) {
                        break;
                    }
                }
                selected = alias->vhdl->alias_target->selected;
            }
            const auto selected_id = *selected;
            // A formal's unconstrained bounds come from each actual; this
            // applies to both the formal itself and a selected element.
            if (subprogram_formal(selected_id)) {
                return true;
            }
            const auto declaration = specialization_.find_declaration(
                selected_id);
            // Block generic actuals are bound when the generated occurrence
            // is elaborated, after this unit-level validation. Like a port,
            // this interface object obtains its bounds from that actual.
            if (declaration && declaration->vhdl != nullptr
                && declaration->vhdl->form
                    == semantic::vhdl::DeclarationForm::generic_constant) {
                const auto block_formal = [&](const auto& self,
                                              const auto& regions) -> bool {
                    return std::ranges::any_of(regions, [&](const auto& region) {
                        return (region.kind == semantic::vhdl::GenerateKind::block
                                   && std::ranges::find(region.declarations, selected_id)
                                       != region.declarations.end())
                            || self(self, region.nested);
                    });
                };
                if (block_formal(block_formal, architecture_.generates)) {
                    return true;
                }
            }
            // A constant with a value takes its index ranges from it
            // (IEEE 1076-2008 5.3.2.2).
            if (!declaration || declaration->vhdl == nullptr) {
                return false;
            }
            const auto& vhdl_declaration = *declaration->vhdl;
            if (vhdl_declaration.form
                == semantic::vhdl::DeclarationForm::port) {
                return true;
            }
            // A generic takes them from its actual or default value
            // (6.5.6.2); at analysis the actual is not known, so a generic
            // is an interface object whose bounds are unknown.
            if (vhdl_declaration.form
                == semantic::vhdl::DeclarationForm::generic_constant) {
                return analysis_ || vhdl_declaration.initializer.has_value()
                    || std::ranges::any_of(
                        specialization_.specialization().actual_identities,
                        [&](const semantic::SpecializedHirActualIdentity&
                                actual) {
                            return actual.declaration == selected_id
                                && actual.actual_expression.has_value();
                        });
            }
            // So does a VHDL-2019 signal or variable (IEEE 1076-2019
            // 6.4.2.3, 6.4.2.4).
            if (vhdl_declaration.initializer
                && architecture_.standard == "2019"
                && (vhdl_declaration.form
                        == semantic::vhdl::DeclarationForm::signal
                    || vhdl_declaration.form
                        == semantic::vhdl::DeclarationForm::variable)) {
                return true;
            }
            if (vhdl_declaration.form
                    != semantic::vhdl::DeclarationForm::constant) {
                return false;
            }
            if (vhdl_declaration.initializer) {
                return true;
            }
            // A deferred package constant gets its value from its validated
            // package-body completion, so it has the same value-bounded
            // array attributes as an initialized constant declaration.
            if (!vhdl_declaration.deferred
                || !vhdl_declaration.completion) {
                return false;
            }
            const auto completion = specialization_.find_declaration(
                *vhdl_declaration.completion);
            return completion && completion->vhdl != nullptr
                && completion->vhdl->form
                    == semantic::vhdl::DeclarationForm::constant
                && completion->vhdl->initializer.has_value();
        };
        // An entity generic of an unconstrained array type obtains its
        // bounds from the generic actual.  In particular, a later generic
        // default may use an earlier generic's 'RANGE in its subtype
        // indication (IEEE 1076-2008 5.3.2.3).  Accept that context only
        // when this exact generic has an actual whose constrained subtype
        // can be resolved in this specialization.
        const auto entity_generic_actual_prefix = [&] {
            const auto prefix_expression = specialization_.find_expression(
                expression.operands.front());
            if (!prefix_expression || prefix_expression->vhdl == nullptr
                || prefix_expression->vhdl->kind
                    != semantic::vhdl::ExpressionKind::name
                || !prefix_expression->vhdl->referenced_name
                || !prefix_expression->vhdl->referenced_name->selected) {
                return false;
            }
            const auto formal_id
                = *prefix_expression->vhdl->referenced_name->selected;
            const auto formal
                = specialization_.find_declaration(formal_id);
            if (!formal || formal->vhdl == nullptr
                || formal->vhdl->form
                    != semantic::vhdl::DeclarationForm::generic_constant) {
                return false;
            }
            const auto& actuals
                = specialization_.specialization().actual_identities;
            const auto actual = std::ranges::find(
                actuals, formal_id,
                &semantic::SpecializedHirActualIdentity::declaration);
            if (actual == actuals.end()) {
                return false;
            }
            std::optional<SubtypeIndication> actual_subtype;
            if (actual->actual_expression) {
                actual_subtype = expression_subtype(
                    *actual->actual_expression);
            }
            if (!actual_subtype && actual->vhdl_type) {
                actual_subtype = specialized_subtype(*actual->vhdl_type);
            }
            if (!actual_subtype && actual->actual_declaration) {
                const auto actual_declaration
                    = specialization_.find_declaration(
                        *actual->actual_declaration);
                if (actual_declaration && actual_declaration->vhdl != nullptr
                    && actual_declaration->vhdl->subtype) {
                    actual_subtype = specialized_subtype(
                        *actual_declaration->vhdl->subtype);
                }
            }
            if (!actual_subtype) {
                return false;
            }
            const auto formal_type = subtype_type(
                specialized_subtype(*prefix));
            const auto actual_type = subtype_type(
                specialized_subtype(*actual_subtype));
            const auto formal_root = formal_type
                ? array_root(*formal_type) : std::nullopt;
            const auto actual_root = actual_type
                ? array_root(*actual_type) : std::nullopt;
            if (!formal_root || !actual_root
                || !same_type_root(*formal_root, *actual_root)) {
                return false;
            }
            const auto actual_profile = profile(
                *actual_subtype);
            return actual_profile.kind == ProfileKind::array
                && actual_profile.dimensions.size() == 1U
                && std::ranges::all_of(
                    actual_profile.dimensions,
                    [](const ArrayDimensionProfile& dimension) {
                        return dimension.constrained
                            && dimension.minimum.has_value()
                            && dimension.maximum.has_value();
                    });
        };
        // An object declared with index constraints is constrained even
        // when its bounds are known only when it is elaborated (IEEE
        // 1076-2008 5.3.2.2, 6.4.2.1).
        const auto constrained_object_prefix = [&] {
            const auto prefix_expression = specialization_.find_expression(
                expression.operands.front());
            if (!prefix_expression || prefix_expression->vhdl == nullptr
                || prefix_expression->vhdl->kind
                    != semantic::vhdl::ExpressionKind::name
                || !prefix_expression->vhdl->referenced_name
                || !prefix_expression->vhdl->referenced_name->selected) {
                return false;
            }
            const auto object = specialization_.find_declaration(
                *prefix_expression->vhdl->referenced_name->selected);
            if (!object || object->vhdl == nullptr || !object->vhdl->subtype
                || (object->vhdl->form != semantic::vhdl::DeclarationForm::variable
                    && object->vhdl->form
                        != semantic::vhdl::DeclarationForm::constant
                    && object->vhdl->form
                        != semantic::vhdl::DeclarationForm::signal)) {
                return false;
            }
            // A VHDL-2019 signal or variable with an initial value has that
            // value's bounds (IEEE 1076-2019 6.4.2.3, 6.4.2.4).
            if (object->vhdl->initializer
                && object->vhdl->form
                    != semantic::vhdl::DeclarationForm::constant
                && architecture_.standard == "2019") {
                return true;
            }
            auto current = *object->vhdl->subtype;
            for (;;) {
                const auto constraints = std::ranges::count_if(
                    current.constraints, [](const RangeConstraint& range) {
                        return range.kind == RangeKind::array_index;
                    });
                if (constraints != 0) {
                    return static_cast<std::size_t>(constraints)
                        == prefix_profile.dimensions.size();
                }
                const auto* definition = current.type_mark.target.valid()
                    ? type_definition(current.type_mark.target)
                    : nullptr;
                if (definition == nullptr
                    || (definition->form != TypeForm::subtype
                        && definition->form != TypeForm::alias)) {
                    return false;
                }
                current = definition->base;
            }
        };
        const auto contextual_result
            = prefix_profile.kind == ProfileKind::array
            && (contextual_result_prefix(
                    expression.operands.front(), *prefix)
                || interface_prefix()
                || entity_generic_actual_prefix()
                || constrained_object_prefix());
        if (prefix_profile.kind == ProfileKind::record
            || std::ranges::any_of(
                prefix_profile.dimensions,
                [](const auto& dimension) {
                    return !dimension.constrained;
                })) {
            if (!contextual_result) {
                // At analysis only a prefix that names an unconstrained type
                // or subtype is illegal (16.2); an object of an
                // unconstrained subtype is legal whatever its bounds.
                const auto prefix_names_subtype = [&] {
                    const auto named = specialization_.find_expression(
                        expression.operands.front());
                    if (!named || named->vhdl == nullptr
                        || named->vhdl->kind
                            != semantic::vhdl::ExpressionKind::name
                        || !named->vhdl->referenced_name
                        || !named->vhdl->referenced_name->selected) {
                        return false;
                    }
                    const auto declaration = specialization_.find_declaration(
                        *named->vhdl->referenced_name->selected);
                    return declaration && declaration->vhdl != nullptr
                        && (declaration->vhdl->form
                                == semantic::vhdl::DeclarationForm::type
                            || declaration->vhdl->form
                                == semantic::vhdl::DeclarationForm::subtype);
                };
                if (analysis_ && !prefix_names_subtype()) {
                    return;
                }
                if (elaboration_detail::trace_lowering_failures()) {
                    const auto traced = specialization_.find_expression(
                        expression.operands.front());
                    std::cerr << "[fsim-vhdl-validate] array-attribute prefix kind="
                              << (traced && traced->vhdl
                                         ? static_cast<int>(traced->vhdl->kind)
                                         : -1)
                              << " text='"
                              << (traced && traced->vhdl ? traced->vhdl->text
                                                         : std::string {})
                              << "' selected="
                              << (traced && traced->vhdl
                                          && traced->vhdl->referenced_name
                                          && traced->vhdl->referenced_name
                                                 ->selected
                                         ? std::to_string(
                                               traced->vhdl->referenced_name
                                                   ->selected->value())
                                         : std::string { "-" })
                              << " profile=" << static_cast<int>(
                                     prefix_profile.kind)
                              << '\n';
                }
                report(
                    "FSIM-ELAB-VHARRAYATTR-001",
                    "VHDL array attribute prefix does not have a concrete "
                        "bounded array range",
                    expression.source);
                return;
            }
        }
        if (expression.operands.size() == 2U) {
            const auto dimension
                = evaluate_integral(
                    expression.operands[1]);
            // The dimension is a locally static expression (16.2): one that
            // is not (a generic, a unit name, a signal) is an analysis
            // error; a locally static one this fold cannot evaluate is
            // unknown here.
            const bool unknown_dimension = analysis_ && !dimension
                && locally_static(expression.operands[1]);
            if (!unknown_dimension
                && (!dimension || *dimension <= 0
                    || static_cast<std::uint64_t>(*dimension)
                        > prefix_profile.dimensions.size())) {
                report(
                    "FSIM-ELAB-VHARRAYATTR-002",
                    "VHDL array attribute dimension is nonstatic or "
                        "outside the array rank",
                    expression.source);
            }
        }
        if (!discrete_range_context
            && (expression.text == "'range"
                || expression.text == "'reverse_range")) {
            report(
                "FSIM-ELAB-VHARRAYATTR-003",
                "VHDL range attribute cannot be used as a scalar "
                    "expression",
                expression.source);
        }
    }

    struct Selection {
        SubtypeIndication subtype;
        std::vector<semantic::ExpressionId> selectors;
        semantic::SourceSpanId source;
        bool slice_result { };
        bool invalid_index_group { };
    };

    std::optional<RangeConstraint> slice_selection_range(
        const semantic::ExpressionId selector_id,
        const SubtypeIndication& array_subtype) const
    {
        const auto selector = specialization_.find_expression(selector_id);
        if (!selector || selector->vhdl == nullptr) {
            return std::nullopt;
        }
        const auto array_profile = profile(array_subtype);
        if (array_profile.kind != ProfileKind::array
            || array_profile.dimensions.size() != 1U) {
            return std::nullopt;
        }
        const auto& expression = *selector->vhdl;
        if (expression.kind == semantic::vhdl::ExpressionKind::slice) {
            if (expression.operands.size() != 3U
                || (expression.range_direction == semantic::vhdl::WrittenRangeDirection::none)) {
                return std::nullopt;
            }
            RangeConstraint result;
            result.kind = RangeKind::array_index;
            result.left_expression = expression.operands[1];
            result.right_expression = expression.operands[2];
            result.left = bound(std::nullopt, expression.operands[1]);
            result.right = bound(std::nullopt, expression.operands[2]);
            result.descending = expression.range_direction == semantic::vhdl::WrittenRangeDirection::downto;
            result.source = expression.source;
            result.null = result.left && result.right
                && (result.descending
                    ? *result.left < *result.right
                    : *result.left > *result.right);
            return result;
        }
        if (expression.kind == semantic::vhdl::ExpressionKind::binary
            && expression.operands.size() == 2U
            && (expression.range_direction != semantic::vhdl::WrittenRangeDirection::none)) {
            RangeConstraint result;
            result.kind = RangeKind::array_index;
            result.left_expression = expression.operands[0];
            result.right_expression = expression.operands[1];
            result.left = bound(std::nullopt, expression.operands[0]);
            result.right = bound(std::nullopt, expression.operands[1]);
            result.descending = expression.range_direction == semantic::vhdl::WrittenRangeDirection::downto;
            result.source = expression.source;
            result.null = result.left && result.right
                && (result.descending
                    ? *result.left < *result.right
                    : *result.left > *result.right);
            return result;
        }
        if (expression.kind != semantic::vhdl::ExpressionKind::call
            || (expression.text != "'range"
                && expression.text != "'reverse_range")
            || expression.operands.empty()
            || expression.operands.size() > 2U) {
            return std::nullopt;
        }
        if (expression.operands.size() == 2U) {
            const auto dimension = bound(
                std::nullopt, expression.operands[1]);
            if (!dimension || *dimension != 1) {
                return std::nullopt;
            }
        }
        const auto prefix_id = expression.operands.front();
        std::optional<RangeConstraint> selected_prefix_range;
        if (const auto prefix_selection = array_selection(prefix_id);
            prefix_selection && prefix_selection->slice_result
            && prefix_selection->selectors.size() == 1U) {
            selected_prefix_range = slice_selection_range(
                prefix_selection->selectors.front(),
                prefix_selection->subtype);
        } else {
            const auto prefix_subtype = expression_subtype(prefix_id);
            if (!prefix_subtype) {
                return std::nullopt;
            }
            const auto prefix_profile = profile(
                *prefix_subtype);
            if (prefix_profile.kind != ProfileKind::array
                || prefix_profile.dimensions.size() != 1U
                || !prefix_profile.dimensions.front().constrained) {
                return std::nullopt;
            }
            const RangeConstraint* prefix_range { };
            if (!prefix_subtype->constraints.empty()
                && prefix_subtype->constraints.front().kind
                    == RangeKind::array_index) {
                prefix_range = &prefix_subtype->constraints.front();
            } else {
                const auto* prefix_array = root_definition(*prefix_subtype);
                if (prefix_array != nullptr
                    && prefix_array->form == TypeForm::array
                    && prefix_array->array_dimensions.size() == 1U
                    && prefix_array->array_dimensions.front().constraint) {
                    prefix_range
                        = &*prefix_array->array_dimensions.front().constraint;
                }
            }
            if (prefix_range == nullptr) {
                return std::nullopt;
            }
            selected_prefix_range = *prefix_range;
        }
        if (!selected_prefix_range) {
            return std::nullopt;
        }
        // Apply range-attribute direction handling to both a direct retained
        // prefix range and a recursively recovered slice range. In
        // particular, an outer 'reverse_range must still reverse the range
        // when its prefix is itself a slice.
        RangeConstraint result = *selected_prefix_range;
        result.left = bound(result.left, result.left_expression);
        result.right = bound(result.right, result.right_expression);
        if (!result.left || !result.right
            || result.direction_from_bounds) {
            return std::nullopt;
        }
        auto descending = result.descending;
        if (expression.text == "'reverse_range") {
            std::swap(result.left, result.right);
            std::swap(result.left_expression, result.right_expression);
            descending = !descending;
        }
        result.descending = descending;
        result.direction_from_bounds = false;
        result.source = expression.source;
        if (result.left && result.right) {
            result.null = result.descending
                ? *result.left < *result.right
                : *result.left > *result.right;
        }
        return result;
    }

    std::optional<Selection> array_selection(
        const semantic::ExpressionId id) const
    {
        const auto expression = specialization_.find_expression(id);
        if (!expression || expression->vhdl == nullptr) {
            return std::nullopt;
        }
        const auto& value = *expression->vhdl;
        if (value.kind == semantic::vhdl::ExpressionKind::call) {
            if (value.text.empty() || value.text.front() == '\''
                || value.marker != support::ExpressionMarker::none
                || !value.referenced_name
                || !value.referenced_name->selected) {
                return std::nullopt;
            }
            const semantic::CompiledDesignResolver resolver {
                specialization_ };
            const auto callable_resolution = resolver.resolve_vhdl_callables(
                *value.referenced_name, value.scope);
            if (callable_resolution.status
                != semantic::CompiledResolutionStatus::not_found) {
                return std::nullopt;
            }
            const auto declaration = specialization_.find_declaration(
                *value.referenced_name->selected);
            if (!declaration || declaration->vhdl == nullptr
                || !declaration->vhdl->subtype) {
                return std::nullopt;
            }
            using Form = semantic::vhdl::DeclarationForm;
            const auto form = declaration->vhdl->form;
            const auto indexed_object
                = semantic::vhdl::is_value_object_form(form)
                || form == Form::alias;
            if (!indexed_object) {
                return std::nullopt;
            }
            const auto& subtype = specialized_subtype(
                *declaration->vhdl->subtype);
            const auto selected_profile = profile(subtype);
            if (selected_profile.kind != ProfileKind::array) {
                return std::nullopt;
            }
            Selection selection {
                subtype, value.operands, value.source, false };
            selection.invalid_index_group
                = selection.selectors.size()
                    != selected_profile.dimensions.size();
            if (selection.selectors.size() == 1U
                && selected_profile.dimensions.size() == 1U) {
                const auto selector = specialization_.find_expression(
                    selection.selectors.front());
                selection.slice_result = selector
                    && selector->vhdl != nullptr
                    && selector->vhdl->kind
                        == semantic::vhdl::ExpressionKind::call
                    && (selector->vhdl->text == "'range"
                        || selector->vhdl->text == "'reverse_range");
            }
            return selection;
        }
        if ((value.kind != semantic::vhdl::ExpressionKind::index
                && value.kind
                    != semantic::vhdl::ExpressionKind::slice)
            || value.operands.size() < 2U) {
            return std::nullopt;
        }
        auto base = array_selection(value.operands.front());
        if (!base) {
            const auto subtype = expression_subtype(
                value.operands.front());
            if (!subtype) {
                return std::nullopt;
            }
            const auto base_profile = profile(*subtype);
            if (base_profile.kind != ProfileKind::array) {
                return std::nullopt;
            }
            base = Selection { *subtype, { }, value.source, false };
        }
        const auto base_profile = profile(base->subtype);
        if (base->slice_result) {
            if (base->selectors.size() == 1U) {
                if (const auto selected_range = slice_selection_range(
                        base->selectors.front(), base->subtype)) {
                    if (!base->subtype.constraints.empty()
                        && base->subtype.constraints.front().kind
                            == RangeKind::array_index) {
                        base->subtype.constraints.front() = *selected_range;
                    } else {
                        base->subtype.constraints.insert(
                            base->subtype.constraints.begin(),
                            *selected_range);
                    }
                }
            }
            base->selectors.clear();
        } else if (!base_profile.dimensions.empty()
            && base->selectors.size()
                == base_profile.dimensions.size()) {
            if (const auto element
                = array_element_subtype(base->subtype)) {
                base->subtype = *element;
                base->selectors.clear();
            }
        }
        // STRING has no retained array definition (its profile has no
        // dimensions): an index into or a slice of a STRING element is
        // outside this selection model, as for an indexed STRING element
        // below; its bounds are checked when the selection executes (8.5).
        if (profile(base->subtype).kind == ProfileKind::string) {
            return std::nullopt;
        }
        if (value.kind == semantic::vhdl::ExpressionKind::slice) {
            base->selectors.push_back(id);
            base->slice_result = true;
        } else {
            const auto group_size = value.operands.size() - 1U;
            const auto group_profile = profile(base->subtype);
            // STRING has no retained array definition; an index into a
            // STRING element is outside this selection model.
            if (group_profile.kind == ProfileKind::string) {
                return std::nullopt;
            }
            const auto rank = group_profile.dimensions.size();
            if (!base->selectors.empty() || group_size != rank) {
                base->invalid_index_group = true;
            }
            for (std::size_t index = 1U;
                index < value.operands.size(); ++index) {
                base->selectors.push_back(value.operands[index]);
            }
            base->slice_result = false;
            if (base->selectors.size() == 1U && rank == 1U) {
                const auto selector = specialization_.find_expression(
                    base->selectors.front());
                base->slice_result = selector
                    && selector->vhdl != nullptr
                    && ((selector->vhdl->kind
                            == semantic::vhdl::ExpressionKind::binary
                        && (selector->vhdl->range_direction != semantic::vhdl::WrittenRangeDirection::none))
                        || (selector->vhdl->kind
                                == semantic::vhdl::ExpressionKind::call
                            && (selector->vhdl->text == "'range"
                                || selector->vhdl->text
                                    == "'reverse_range")));
            }
        }
        base->source = value.source;
        return base;
    }

    std::optional<SubtypeIndication> selection_result_subtype(
        const Selection& selection) const
    {
        if (selection.invalid_index_group) {
            return std::nullopt;
        }
        const auto* array = root_definition(selection.subtype);
        if (array == nullptr || array->form != TypeForm::array
            || array->array_dimensions.empty()
            || selection.selectors.size()
                != array->array_dimensions.size()) {
            return std::nullopt;
        }
        return array_element_subtype(selection.subtype);
    }

    // A static index of an object of a constrained STRING subtype must lie
    // in its index range (IEEE 1076-2008 8.4).
    void validate_string_index(const semantic::ExpressionId id, const bool evaluated)
    {
        if (!evaluated) {
            return;
        }
        const auto expression = specialization_.find_expression(id);
        if (!expression || expression->vhdl == nullptr) {
            return;
        }
        const auto& value = *expression->vhdl;
        std::optional<semantic::DeclarationId> prefix;
        std::optional<semantic::ExpressionId> index;
        if (value.kind == semantic::vhdl::ExpressionKind::call
            && value.operands.size() == 1U && value.referenced_name) {
            prefix = value.referenced_name->selected;
            index = value.operands.front();
        } else if (value.kind == semantic::vhdl::ExpressionKind::index
            && value.operands.size() == 2U) {
            const auto base = specialization_.find_expression(
                value.operands.front());
            if (base && base->vhdl != nullptr
                && base->vhdl->kind == semantic::vhdl::ExpressionKind::name
                && base->vhdl->referenced_name) {
                prefix = base->vhdl->referenced_name->selected;
            }
            index = value.operands.back();
        }
        if (!prefix || !index) {
            return;
        }
        const auto declaration = specialization_.find_declaration(*prefix);
        if (!declaration || declaration->vhdl == nullptr
            || !declaration->vhdl->subtype) {
            return;
        }
        using Form = semantic::vhdl::DeclarationForm;
        const auto form = declaration->vhdl->form;
        if (form != Form::signal && form != Form::constant
            && form != Form::variable) {
            return;
        }
        const auto& subtype = *declaration->vhdl->subtype;
        // STD.STANDARD's STRING (16.3), by the row analysis stored for the
        // type mark (12.3) or the builtin identity the resolution pass
        // stamped on the indication, never by the mark's spelling.
        const bool standard_string
            = (subtype.written_type_mark && subtype.written_type_mark->analyzed
                  && subtype.written_type_mark->standard
                      == support::StandardDeclaration::string)
            || subtype.builtin_type
                == semantic::vhdl::BuiltinTypeIdentity::std_standard_string;
        if (!standard_string
            || subtype.constraints.size() != 1U
            || subtype.constraints.front().kind
                != semantic::vhdl::RangeKind::array_index) {
            return;
        }
        const auto selector = specialization_.find_expression(*index);
        if (!selector || selector->vhdl == nullptr
            || selector->vhdl->kind
                != semantic::vhdl::ExpressionKind::integer_literal) {
            return;
        }
        const auto& constraint = subtype.constraints.front();
        const auto left = bound(constraint.left, constraint.left_expression);
        const auto right = bound(constraint.right, constraint.right_expression);
        const auto position = bound(std::nullopt, *index);
        // A null index range contains no index (5.2.1: L to R is null when
        // L > R, L downto R when L < R), whatever the bounds' values. A
        // range whose direction its bounds give (an attribute's) is null
        // by no stored direction: only its span is known.
        const auto outside = [&] {
            if (constraint.direction_from_bounds) {
                return *position < std::min(*left, *right)
                    || *position > std::max(*left, *right);
            }
            const bool null_range = constraint.descending
                ? *left < *right
                : *left > *right;
            return null_range
                || (constraint.descending
                        ? *position > *left || *position < *right
                        : *position < *left || *position > *right);
        };
        if (left && right && position && outside()) {
            report(
                "FSIM-ELAB-VHARRAYSEL-003",
                "VHDL array index is outside its selected source "
                    "dimension",
                selector->vhdl->source);
        }
    }

    // `evaluated`: whether the selection is evaluated before the run
    // (evaluated_before_run); an index or slice bound outside the index
    // range, or a slice of the other direction, is reported only then
    // (8.4, 8.5). The rules of the selection's form (the number of indices,
    // the index types) hold wherever it is written.
    void validate_selection(const semantic::ExpressionId id, const bool evaluated)
    {
        const auto selected = array_selection(id);
        if (!selected) {
            validate_string_index(id, evaluated);
            return;
        }
        const auto selected_profile = profile(
            selected->subtype);
        if (selected->invalid_index_group
            || selected->selectors.size()
                > selected_profile.dimensions.size()
            || (!selected->slice_result
                && selected->selectors.size()
                    != selected_profile.dimensions.size())) {
            report(
                "FSIM-ELAB-VHARRAYSEL-004",
                "VHDL array selection has incompatible contextual shape",
                selected->source);
            return;
        }
        // IEEE 1076-2008 8.4: an indexed name has one index per dimension,
        // each of the dimension's index type. Resolve the declared index mark
        // in the array type's declaration scope so a consumer's same-named
        // local type cannot shadow the array's retained index type.
        const auto* array_definition = root_definition(selected->subtype);
        const auto declared_index_scope = array_definition != nullptr
            ? type_declaration_scope(*array_definition)
            : semantic::ScopeId { };
        const auto index_type_scope = declared_index_scope.valid()
            ? declared_index_scope
            : specialization_.scope();
        const bool any_slice = std::ranges::any_of(selected->selectors,
            [&](const semantic::ExpressionId selector_id) {
                const auto selector = specialization_.find_expression(selector_id);
                return selector && selector->vhdl != nullptr
                    && (selector->vhdl->kind == semantic::vhdl::ExpressionKind::slice
                        || (selector->vhdl->kind == semantic::vhdl::ExpressionKind::binary
                            && (selector->vhdl->range_direction != semantic::vhdl::WrittenRangeDirection::none))
                        || (selector->vhdl->kind
                                == semantic::vhdl::ExpressionKind::call
                            && (selector->vhdl->text == "'range"
                                || selector->vhdl->text
                                    == "'reverse_range")));
            });
        if (array_definition != nullptr && array_definition->form == TypeForm::array
            && !any_slice) {
            for (std::size_t index { };
                index < selected->selectors.size()
                && index < array_definition->array_dimensions.size();
                ++index) {
                const auto expected = dimension_index_type(
                    array_definition->array_dimensions[index], index_type_scope);
                const auto actual = operand_type(selected->selectors[index]);
                if (expected.kind == OperandClass::unknown
                    || actual.kind == OperandClass::unknown) {
                    continue;
                }
                if (types_conflict(actual, expected)) {
                    report("FSIM-ELAB-VHARRAYSEL-006",
                        "a VHDL array index is not of the dimension's index type",
                        selected->source);
                    return;
                }
            }
        }
        for (std::size_t index { };
            index < selected->selectors.size(); ++index) {
            const auto selector = specialization_.find_expression(
                selected->selectors[index]);
            if (!selector || selector->vhdl == nullptr) {
                continue;
            }
            const auto& dimension = selected_profile.dimensions[index];
            const auto& expression = *selector->vhdl;
            const bool range_attribute
                = expression.kind
                    == semantic::vhdl::ExpressionKind::call
                && (expression.text == "'range"
                    || expression.text == "'reverse_range");
            const auto slice
                = expression.kind
                    == semantic::vhdl::ExpressionKind::slice
                || (expression.kind
                        == semantic::vhdl::ExpressionKind::binary
                    && (expression.range_direction != semantic::vhdl::WrittenRangeDirection::none))
                || range_attribute;
            if (slice) {
                if (range_attribute) {
                    const auto range_prefix
                        = expression.operands.empty()
                        ? std::nullopt
                        : expression_subtype(
                              expression.operands.front());
                    const auto range_profile = range_prefix
                        ? profile(*range_prefix)
                        : TypeProfile { };
                    // A STRING is a one-dimensional array too (5.3.2.3); its
                    // profile holds no dimension, so its range is placed in
                    // the selected array when the slice is evaluated.
                    const bool string_range = range_profile.kind == ProfileKind::string;
                    if (!string_range
                        && (range_profile.kind != ProfileKind::array
                            || range_profile.dimensions.size() != 1U)) {
                        report(
                            "FSIM-ELAB-VHARRAYSEL-004",
                            "a VHDL array range selector requires a "
                                "one-dimensional array",
                            expression.source);
                        return;
                    }
                    const auto index_type = [&](const SubtypeIndication& array,
                                                const semantic::ScopeId scope) {
                        const auto* definition = root_definition(array);
                        if (definition != nullptr
                            && definition->form == TypeForm::array
                            && definition->array_dimensions.size() == 1U) {
                            const auto declaration_scope
                                = type_declaration_scope(*definition);
                            return dimension_index_type(
                                definition->array_dimensions.front(),
                                declaration_scope.valid()
                                    ? declaration_scope : scope);
                        }
                        // The compiler-owned predefined one-dimensional
                        // arrays use INTEGER-family index subtypes (NATURAL
                        // or POSITIVE). Their nominal array identity is not
                        // the type required by a slice range.
                        if (predefined_array_identity(array, scope)) {
                            return OperandType {
                                OperandClass::integer, { } };
                        }
                        return OperandType { };
                    };
                    const auto expected_index_type = index_type(
                        selected->subtype, expression.scope);
                    const auto range_index_type = index_type(
                        *range_prefix, expression.scope);
                    if (expected_index_type.kind == OperandClass::unknown
                        || range_index_type.kind == OperandClass::unknown
                        || types_conflict(
                            range_index_type, expected_index_type)) {
                        report(
                            "FSIM-ELAB-VHARRAYSEL-006",
                            "a VHDL array range selector must use the "
                                "selected array's index type",
                            expression.source);
                        return;
                    }
                    if (string_range) {
                        continue;
                    }
                    const auto& range_dimension
                        = range_profile.dimensions.front();
                    if (dimension.constrained
                        && range_dimension.constrained
                        && dimension.bounds_known
                        && dimension.direction_known
                        && dimension.null_known
                        && range_dimension.bounds_known
                        && range_dimension.direction_known
                        && range_dimension.null_known
                        && dimension.minimum && dimension.maximum
                        && range_dimension.left && range_dimension.right) {
                        auto left = range_dimension.left;
                        auto right = range_dimension.right;
                        auto descending = range_dimension.descending;
                        if (expression.text == "'reverse_range") {
                            std::swap(left, right);
                            descending = !descending;
                        }
                        const bool null_range = range_dimension.null
                            || (descending
                                ? *left < *right
                                : *left > *right);
                        const auto outside
                            = !null_range
                            && (std::min(*left, *right)
                                    < *dimension.minimum
                                || std::max(*left, *right)
                                    > *dimension.maximum);
                        if (evaluated
                            && (outside
                                || descending != dimension.descending)) {
                            report(
                                "FSIM-ELAB-VHARRAYSEL-004",
                                "VHDL array range has incompatible "
                                    "direction, bounds, placement, or "
                                    "contextual shape",
                                expression.source);
                        }
                    }
                    continue;
                }
                const auto operands = expression.operands;
                const auto first = expression.kind
                        == semantic::vhdl::ExpressionKind::slice
                    ? 1U
                    : 0U;
                if (array_definition != nullptr
                    && array_definition->form == TypeForm::array
                    && index < array_definition->array_dimensions.size()) {
                    const auto expected = dimension_index_type(
                        array_definition->array_dimensions[index],
                        index_type_scope);
                    const auto bound_has_wrong_type
                        = [&](const std::size_t operand) {
                              if (operand >= operands.size()
                                  || expected.kind == OperandClass::unknown) {
                                  return false;
                              }
                              const auto actual = operand_type(operands[operand]);
                              const auto conflict
                                  = actual.kind != OperandClass::unknown
                                  && types_conflict(actual, expected);
                              return conflict;
                          };
                    if (bound_has_wrong_type(first)
                        || bound_has_wrong_type(first + 1U)) {
                        report("FSIM-ELAB-VHARRAYSEL-006",
                            "a VHDL array slice bound is not of the "
                            "dimension's index type",
                            expression.source);
                        return;
                    }
                }
                const auto left = operands.size() > first
                    ? bound(std::nullopt, operands[first])
                    : std::nullopt;
                const auto right = operands.size() > first + 1U
                    ? bound(std::nullopt, operands[first + 1U])
                    : std::nullopt;
                const auto descending = expression.range_direction == semantic::vhdl::WrittenRangeDirection::downto;
                // A null slice need not lie within the index range
                // (IEEE 1076-2008 8.5).
                const bool null_slice = left && right
                    && (descending ? *left < *right : *left > *right);
                const auto outside = dimension.bounds_known && left && right
                    && !null_slice
                    && ((dimension.minimum
                            && (std::min(*left, *right)
                                < *dimension.minimum))
                        || (dimension.maximum
                            && (std::max(*left, *right)
                                > *dimension.maximum)));
                if (evaluated
                    && (outside
                        || (dimension.constrained
                            && dimension.direction_known
                            && dimension.descending != descending))) {
                    report(
                        "FSIM-ELAB-VHARRAYSEL-004",
                        "VHDL array slice has incompatible direction, "
                            "bounds, placement, or contextual shape",
                        expression.source);
                }
                continue;
            }
            const auto index_profile = expression_profile(
                selected->selectors[index]);
            // An index is a value of the dimension's discrete index type;
            // enumeration values select by position (IEEE 1076-2008 8.4).
            // A dimension of known index type was checked against the
            // selector's type above, as a record element of a call result
            // (`v(f(x).e)`) whose profile is not retained.
            const bool typed_dimension = array_definition != nullptr
                && array_definition->form == TypeForm::array
                && index < array_definition->array_dimensions.size()
                && dimension_index_type(
                       array_definition->array_dimensions[index],
                       index_type_scope)
                        .kind
                    != OperandClass::unknown;
            if (index_profile
                && index_profile->kind != ProfileKind::integer
                && index_profile->kind != ProfileKind::enumeration
                && operand_type(selected->selectors[index]).kind
                    != OperandClass::enumeration
                && !typed_dimension) {
                report(
                    "FSIM-ELAB-VHARRAYSEL-002",
                    "VHDL array index requires an integer-family signed "
                        "32-bit value with representable bounds",
                    expression.source);
                continue;
            }
            auto value = bound(
                std::nullopt, selected->selectors[index]);
            // A character literal indexes a CHARACTER dimension by its
            // CHARACTER position ('0' is 48), not its BIT position.
            if (const auto literal = specialization_.find_expression(selected->selectors[index]);
                value && literal && literal->vhdl != nullptr
                && literal->vhdl->kind == semantic::vhdl::ExpressionKind::logic_literal
                && literal->vhdl->text.size() == 3U && literal->vhdl->text.front() == '\''
                && ((dimension.minimum && *value < *dimension.minimum)
                    || (dimension.maximum && *value > *dimension.maximum))) {
                value = static_cast<std::int64_t>(
                    static_cast<unsigned char>(literal->vhdl->text[1]));
            }
            if (evaluated && value
                && ((dimension.null_known && dimension.null)
                    || (dimension.minimum
                        && *value < *dimension.minimum)
                    || (dimension.maximum
                        && *value > *dimension.maximum))) {
                report(
                    "FSIM-ELAB-VHARRAYSEL-003",
                    "VHDL array index is outside its selected source "
                        "dimension",
                    expression.source);
            }
        }
    }

    void validate_instance_boundaries()
    {
        const semantic::VhdlInterfacePackageMap interface_packages { specialization_.design() };
        for (const auto instance_id : architecture_.instances) {
            const auto instance = specialization_.find_instance(
                instance_id);
            if (!instance || instance->vhdl == nullptr) {
                continue;
            }
            // The interface of the instantiated unit, as analysis and the
            // linker stored it (gate BD2 K3; 11.7.1): the entity a direct
            // entity instantiation names (Instance::linked_entity), or the
            // component declaration a component instantiation selects
            // (6.8). A configuration instantiation stores no entity: it is
            // not checked here.
            std::vector<semantic::DeclarationId> target_generics;
            std::vector<semantic::DeclarationId> target_ports;
            if (instance->vhdl->linked_entity) {
                const auto entity = specialization_.design().find_unit(
                    *instance->vhdl->linked_entity);
                if (!entity || entity->vhdl == nullptr
                    || entity->vhdl->kind != semantic::vhdl::UnitKind::entity) {
                    continue;
                }
                for (const auto declaration_id : entity->vhdl->declarations) {
                    const auto declaration
                        = specialization_.find_declaration(declaration_id);
                    if (!declaration || declaration->vhdl == nullptr) {
                        continue;
                    }
                    if (semantic::vhdl::is_generic_formal(declaration->vhdl->form)) {
                        target_generics.push_back(declaration_id);
                    } else if (declaration->vhdl->form
                        == semantic::vhdl::DeclarationForm::port) {
                        target_ports.push_back(declaration_id);
                    }
                }
            } else if (instance->vhdl->component
                && instance->vhdl->target.selected) {
                const auto component = specialization_.find_declaration(
                    *instance->vhdl->target.selected);
                if (!component || component->vhdl == nullptr
                    || !component->vhdl->component) {
                    continue;
                }
                target_generics = component->vhdl->component->generics;
                target_ports = component->vhdl->component->ports;
            } else {
                continue;
            }
            // The actual package instance this instance's generic map
            // associates with an interface package of the target entity
            // (6.5.7.2), by the stored resolution of the formal (or, for a
            // positional association, its position among the entity's
            // generics) and of the actual's name; an interface package of
            // this region forwarded as the actual is the one this
            // specialization associated.
            const semantic::VhdlInterfaceActualOf parent_actual
                = [&](const semantic::DeclarationId id)
                -> std::optional<semantic::VhdlPackageInstanceActual> {
                const auto* const identity
                    = specialization_.specialization().actual_identities.find(id);
                if (identity == nullptr || !identity->actual_declaration) {
                    return std::nullopt;
                }
                const auto actual = specialization_.find_declaration(
                    *identity->actual_declaration);
                if (actual && actual->vhdl != nullptr
                    && actual->vhdl->form
                        == semantic::vhdl::DeclarationForm::package_instance) {
                    return semantic::VhdlPackageInstanceActual {
                        *identity->actual_declaration, std::nullopt };
                }
                return std::nullopt;
            };
            // The shared environment builder (D2): named associations by
            // the formal's stored resolution, positional ones by position
            // among the target's generic formals.
            const auto child_actuals = interface_packages.instance_actuals(
                instance->vhdl->generic_map, target_generics, parent_actual);
            const auto child_interface_actual
                = semantic::VhdlInterfacePackageMap::actual_of(child_actuals);
            std::size_t positional { };
            for (const auto& association :
                instance->vhdl->port_map) {
                const semantic::vhdl::Declaration* formal = nullptr;
                if (association.formal
                    && association.formal->selected) {
                    const auto declaration
                        = specialization_.find_declaration(
                            *association.formal->selected);
                    formal = declaration
                            && declaration->vhdl != nullptr
                        ? declaration->vhdl
                        : nullptr;
                }
                // A positional association: the port at its position
                // (6.5.7.1). A named formal is the one analysis stored.
                if (formal == nullptr && !association.formal
                    && positional < target_ports.size()) {
                    const auto declaration = specialization_.find_declaration(
                        target_ports[positional]);
                    formal = declaration && declaration->vhdl != nullptr
                        ? declaration->vhdl
                        : nullptr;
                }
                ++positional;
                if (formal == nullptr || !formal->subtype
                    || !association.expression) {
                    continue;
                }
                const auto actual = expression_subtype(
                    *association.expression);
                auto formal_type = subtype_type(
                    specialized_subtype(*formal->subtype));
                // A type of an interface package's formal copy (6.5.5) is,
                // in this instance, the type of the actual package instance
                // the instance's generic map associates with the interface
                // package (6.5.7.2): both sides are compared after mapping.
                // An interface package without an association here has no
                // actual type to compare.
                if (formal_type) {
                    const auto* const formal_definition
                        = specialization_.design().vhdl_hir.find_type(*formal_type);
                    if (formal_definition != nullptr
                        && formal_definition->declaration.valid()
                        && interface_packages.interface_of(formal_definition->declaration)) {
                        formal_type = interface_packages.counterpart_type(
                            *formal_type, child_interface_actual);
                        if (!formal_type) {
                            continue;
                        }
                    }
                }
                const auto actual_type = actual
                    ? subtype_type(*actual)
                    : std::nullopt;
                const auto formal_root = formal_type
                    ? array_root(*formal_type)
                    : std::nullopt;
                const auto actual_root = actual_type
                    ? array_root(*actual_type)
                    : std::nullopt;
                if (!formal_root || !actual_root
                    || same_type_root(*formal_root, *actual_root)) {
                    continue;
                }
                report(
                    "FSIM-ELAB-BIND-056",
                    "VHDL hierarchy boundary connects different nominal "
                        "array types",
                    association.source);
            }
        }
    }

    // IEEE 1076-2008 8.4, 8.5, 9.2.7: an index value outside the index
    // range, a slice outside its prefix's index range or of the other
    // direction, and a division by zero are errors of the EVALUATION of the
    // name or operation. They are reported before the run (owner decision
    // 11-26, option B) only for an expression of this set:
    // (a) what elaboration evaluates: the initial values and the subtype
    //     indications of the objects of an elaborated declarative part
    //     (14.4.1, 14.4.2.5 b; a process declarative part, 14.5.5 a), the
    //     constraints of its type and subtype declarations (14.4.2.3), the
    //     values of its attribute specifications (14.4.2.x), the actuals of
    //     generic and port maps (14.3, 14.4.2.7) and the parameters, ranges
    //     and conditions of generate statements (14.5.3); not a subprogram
    //     body (14.4.2.2: its declarative part is elaborated at each call,
    //     14.6) or a protected type body (elaborated with each object);
    // (b) an access certain to execute: a process statement part (a
    //     concurrent statement's equivalent process included, 11.4-11.6)
    //     runs until it suspends when the simulation is initialized
    //     (14.7.5.2), so a statement before its first wait, if, case or
    //     loop statement (or procedure call, which can wait), and the
    //     condition or selector of the first such statement, are
    //     evaluated then.
    // Within both, an expression is followed through its operands and
    // associations, except the right operand of a short-circuit operator
    // (9.2.2) and the alternatives of a conditional expression, which are
    // evaluated only on some values. Anything else is left to the run-time
    // checks of the operation when (and if) it is evaluated. One walk per
    // validator (unit, package or package copy), keyed by ExpressionId.
    [[nodiscard]] bool evaluated_before_run(const semantic::ExpressionId id) const
    {
        if (!evaluated_expressions_) {
            collect_evaluated_expressions();
        }
        return evaluated_expressions_->contains(id.value());
    }

    void collect_evaluated_expressions() const
    {
        auto& evaluated = evaluated_expressions_.emplace();
        const auto& design = specialization_.design();
        const auto& scopes = design.semantics.scopes();
        // The regions elaborated only when an object of a protected type is
        // (5.6.3) or a sequential block statement executes (2019 10.15);
        // subprogram regions are found by callable_of_scope.
        std::unordered_set<std::uint32_t> deferred_regions;
        for (const auto& type : unit_types()) {
            if (type.form != TypeForm::protected_body) {
                continue;
            }
            const auto body = specialization_.find_declaration(type.declaration);
            if (body && body->vhdl != nullptr && body->vhdl->nested_scope) {
                deferred_regions.insert(body->vhdl->nested_scope->value());
            }
        }
        for (const auto& statement : unit_statements()) {
            if (statement.kind == semantic::vhdl::StatementKind::block
                && statement.nested_scope) {
                deferred_regions.insert(statement.nested_scope->value());
            }
        }
        // Whether a scope lies in such a region or a subprogram, memoized
        // for each scope of the walked chain.
        std::unordered_map<std::uint32_t, bool> deferred_scopes;
        std::vector<std::uint32_t> chain;
        const auto deferred = [&](semantic::ScopeId scope) {
            chain.clear();
            bool result = false;
            while (scope.valid() && scope.value() < scopes.size()) {
                if (const auto known = deferred_scopes.find(scope.value());
                    known != deferred_scopes.end()) {
                    result = known->second;
                    break;
                }
                chain.push_back(scope.value());
                if (deferred_regions.contains(scope.value())
                    || design.callable_of_scope(scope)) {
                    result = true;
                    break;
                }
                const auto& parent = scopes[scope.value()].parent;
                if (!parent) {
                    break;
                }
                scope = *parent;
            }
            for (const auto at : chain) {
                deferred_scopes.emplace(at, result);
            }
            return result;
        };
        std::vector<semantic::ExpressionId> pending;
        const auto add = [&](const std::optional<semantic::ExpressionId> id) {
            if (id && id->valid()) {
                pending.push_back(*id);
            }
        };
        const auto drain = [&] {
            using Kind = semantic::vhdl::ExpressionKind;
            using Operator = support::VhdlOperator;
            while (!pending.empty()) {
                const auto id = pending.back();
                pending.pop_back();
                if (!evaluated.insert(id.value()).second) {
                    continue;
                }
                const auto expression = specialization_.find_expression(id);
                if (!expression || expression->vhdl == nullptr) {
                    continue;
                }
                const auto& value = *expression->vhdl;
                // A conditional expression (2019 9.3.x) or conditional
                // variable assignment value (10.6.3: condition, then the
                // alternatives): only the first condition is certainly
                // evaluated.
                if (value.kind == Kind::conditional) {
                    if (!value.operands.empty()) {
                        add(value.operands.front());
                    }
                    continue;
                }
                // 9.2.2: the predefined AND, OR, NAND and NOR of BIT and
                // BOOLEAN evaluate the right operand only when the left one
                // does not decide the result (a node of unknown type is
                // treated so too).
                const bool short_circuit = value.kind == Kind::binary
                    && value.operands.size() == 2U
                    && (value.operator_symbol == Operator::and_
                        || value.operator_symbol == Operator::or_
                        || value.operator_symbol == Operator::nand
                        || value.operator_symbol == Operator::nor)
                    && !value.resolved_declaration
                    && (value.type.kind == semantic::vhdl::TypeIdentity::Kind::none
                        || (value.type.kind
                                == semantic::vhdl::TypeIdentity::Kind::standard
                            && (value.type.standard == support::StandardDeclaration::boolean
                                || value.type.standard == support::StandardDeclaration::bit)));
                const auto operands = short_circuit ? std::size_t { 1U }
                                                    : value.operands.size();
                for (std::size_t operand { }; operand < operands; ++operand) {
                    add(value.operands[operand]);
                }
                for (const auto& association : value.associations) {
                    for (const auto choice : association.choices) {
                        add(choice);
                    }
                    add(association.value);
                }
            }
        };
        const auto add_range = [&](const RangeConstraint& range) {
            add(range.left_expression);
            add(range.right_expression);
        };
        const auto add_subtype = [&](const SubtypeIndication& subtype) {
            for (const auto& range : subtype.constraints) {
                add_range(range);
            }
            for (const auto& element : subtype.element_constraints) {
                for (const auto& range : element.constraints) {
                    add_range(range);
                }
            }
            add(subtype.predefined_attribute_dimension);
        };
        const auto add_associations
            = [&](const std::vector<semantic::vhdl::Association>& associations) {
                  for (const auto& association : associations) {
                      add(association.expression);
                      if (association.type) {
                          add_subtype(*association.type);
                      }
                  }
              };
        // (a) The declarations of the elaborated declarative parts.
        using Form = semantic::vhdl::DeclarationForm;
        for (const auto& declaration : unit_declarations()) {
            if (!selected_scope(declaration.scope) || deferred(declaration.scope)) {
                continue;
            }
            switch (declaration.form) {
            case Form::constant:
            case Form::variable:
            case Form::signal:
            case Form::file:
            case Form::generic_constant:
            case Form::port:
            case Form::alias:
            case Form::type:
            case Form::subtype:
            case Form::attribute_specification:
            case Form::package_instance:
                break;
            default:
                continue;
            }
            add(declaration.initializer);
            add(declaration.file_open_kind);
            if (declaration.subtype) {
                add_subtype(*declaration.subtype);
            }
            if (declaration.attribute) {
                add(declaration.attribute->value);
            }
            if (declaration.package) {
                add_associations(declaration.package->generic_map);
            }
            if (declaration.declared_type) {
                if (const auto* const type = type_definition(*declaration.declared_type)) {
                    add_subtype(type->base);
                    if (type->scalar_range) {
                        add_range(*type->scalar_range);
                    }
                    for (const auto& dimension : type->array_dimensions) {
                        if (dimension.constraint) {
                            add_range(*dimension.constraint);
                        }
                    }
                    if (type->element_subtype) {
                        add_subtype(*type->element_subtype);
                    }
                    if (type->designated_subtype) {
                        add_subtype(*type->designated_subtype);
                    }
                    for (const auto& element : type->record_elements) {
                        add_subtype(element.subtype);
                    }
                }
            }
            drain();
        }
        for (const auto& instance : unit_instances()) {
            if (selected_scope(instance.scope) && !deferred(instance.scope)) {
                add_associations(instance.generic_map);
                add_associations(instance.port_map);
                drain();
            }
        }
        // (b) What a process statement part certainly evaluates before it
        // first suspends.
        const auto certain = [&](const std::span<const semantic::StatementId> statements) {
            using Kind = semantic::vhdl::StatementKind;
            for (const auto id : statements) {
                const auto found = specialization_.find_statement(id);
                if (!found || found->vhdl == nullptr) {
                    break;
                }
                const auto& statement = *found->vhdl;
                bool next = true;
                switch (statement.kind) {
                case Kind::signal_assignment:
                case Kind::variable_assignment:
                case Kind::force:
                case Kind::release:
                    // A guarded assignment's equivalent process tests GUARD
                    // first (11.6).
                    if (statement.guarded_assignment) {
                        next = false;
                        break;
                    }
                    add(statement.target);
                    add(statement.value);
                    for (const auto& element : statement.waveform) {
                        if (!element.disconnect) {
                            add(element.value);
                        }
                        if (element.delay) {
                            add(element.delay->primary.expression);
                        }
                    }
                    break;
                case Kind::assertion:
                    // The report and severity expressions are evaluated
                    // only when the condition is FALSE (10.3).
                    add(statement.condition);
                    break;
                case Kind::report:
                    add(statement.report);
                    add(statement.severity);
                    break;
                case Kind::null_statement:
                    break;
                case Kind::conditional:
                case Kind::selection:
                    add(statement.condition);
                    next = false;
                    break;
                case Kind::loop:
                    add(statement.loop_initial);
                    add(statement.loop_limit);
                    next = false;
                    break;
                case Kind::procedure_call:
                    for (const auto& argument : statement.procedure_arguments) {
                        add(argument.actual);
                    }
                    next = false;
                    break;
                default:
                    next = false;
                    break;
                }
                drain();
                if (!next) {
                    break;
                }
            }
        };
        for (const auto& process : unit_processes()) {
            if (!selected_scope(process.scope) || deferred(process.scope)) {
                continue;
            }
            for (const auto& sensitivity : process.sensitivities) {
                add(sensitivity.expression);
            }
            drain();
            certain(process.statements);
        }
        // The concurrent statements (each its own equivalent process) and
        // the generate and block statements of the units.
        const auto concurrent = [&](const std::vector<semantic::StatementId>& statements) {
            for (const auto id : statements) {
                certain(std::span { &id, 1U });
            }
        };
        const auto generates = [&](const auto& self,
                                   const std::vector<semantic::vhdl::GenerateRegion>& regions)
            -> void {
            for (const auto& region : regions) {
                if (selected_scope(region.scope) && !deferred(region.scope)) {
                    add(region.initial);
                    add(region.condition);
                    add(region.iteration);
                    for (const auto& alternative : region.alternatives) {
                        for (const auto& choice : alternative.choices) {
                            add(choice.left);
                            add(choice.right);
                        }
                    }
                    add_associations(region.generic_map);
                    add_associations(region.port_map);
                    drain();
                    concurrent(region.concurrent_statements);
                }
                self(self, region.nested);
            }
        };
        for (const auto* const unit : { &entity_, &architecture_ }) {
            concurrent(unit->concurrent_statements);
            generates(generates, unit->generates);
            if (entity_.id == architecture_.id) {
                break;
            }
        }
    }

    void validate_operations()
    {
        const auto selected_scope = [&](const semantic::ScopeId scope) {
            return this->selected_scope(scope);
        };
        // run_package_copies: the completion of a copy's subprograms is
        // decided on the template (4.10, 4.9).
        if (!copies_) {
            validate_subprogram_bodies(selected_scope);
        }
        for (const auto& stored : unit_declarations()) {
            using Form = semantic::vhdl::DeclarationForm;
            // IEEE 1076-2008 6.6.2: an object alias's subtype has the type of
            // the aliased object, and is one-dimensional before VHDL-2008.
            if (stored.form == Form::alias && stored.subtype && stored.alias_target
                && selected_scope(stored.scope)) {
                validate_object_alias(stored);
            }
            if (stored.form == Form::alias && stored.initializer
                && !stored.alias_signature && selected_scope(stored.scope)) {
                validate_alias_static_name(stored);
            }
            if (stored.subtype && stored.initializer && selected_scope(stored.scope)
                && (stored.form == Form::constant || stored.form == Form::variable
                    || stored.form == Form::signal || stored.form == Form::generic_constant
                    || (stored.form == Form::port
                        && stored.object_class == semantic::vhdl::ObjectClass::signal))) {
                // 6.4.2: the initial value's type is typing's decision
                // (FSIM-VHDL-TYPE-001); its aggregate associations are
                // checked here.
                initial_value_ = *stored.initializer;
                validate_aggregate(*stored.initializer, *stored.subtype);
                initial_value_.reset();
            }
            // 6.7: an attribute is not of an access or file type.
            if (stored.form == Form::attribute_declaration && stored.attribute
                && stored.attribute->subtype && selected_scope(stored.scope)) {
                const auto* attribute_type = root_definition(*stored.attribute->subtype);
                if (attribute_type != nullptr
                    && (attribute_type->form == TypeForm::access
                        || attribute_type->form == TypeForm::file)) {
                    report("FSIM-ELAB-VHATTR-014",
                        "the type of VHDL attribute '" + stored.name
                            + "' cannot be an access or file type",
                        stored.source);
                }
            }
            if (!stored.subtype || !selected_scope(stored.scope)) {
                continue;
            }
            if (stored.form == Form::constant || stored.form == Form::variable
                || stored.form == Form::signal) {
                validate_index_constraint_types(stored);
            }
            // IEEE 1076-2008 6.4.2.3, 6.4.2.4: a signal or variable has a
            // constrained (fully bounded) array subtype. VHDL-2019 takes the
            // constraints of one with an initial value from that value.
            if ((stored.form == Form::signal || stored.form == Form::variable)
                && unconstrained_array_subtype(*stored.subtype)
                && !return_identifier_subtype(*stored.subtype)
                // O'SUBTYPE is the fully constrained subtype of O (16.2.2):
                // in a 4.4 / 4.9 copy the actual's open index ranges are
                // O's, which elaboration takes (gate BE R5, NGF 129).
                && !stored.subtype->object_subtype_prefix
                && !(stored.initializer && unit_standard(stored.scope) == "2019")) {
                report("FSIM-ELAB-VHARRAY-010",
                    "VHDL " + std::string { stored.form == Form::signal ? "signal" : "variable" }
                        + " '" + stored.name + "' requires a constrained array subtype",
                    stored.source);
            }
            const auto* root = root_definition(*stored.subtype);
            validate_declaration_ranges(stored);
            // 6.5.2: an interface constant or signal is not of a file type.
            // VHDL-1987 has no interface file declaration: a subprogram
            // parameter of a file type is a variable parameter (IEEE
            // 1076-1987 4.3.3, 2.1.1).
            const bool file_parameter_1987
                = stored.object_class == semantic::vhdl::ObjectClass::variable
                && unit_standard(stored.scope) == "1987";
            if ((stored.form == Form::generic_constant
                    || (stored.form == Form::port
                        && stored.object_class != semantic::vhdl::ObjectClass::file
                        && !file_parameter_1987))
                && ((root != nullptr && root->form == TypeForm::file)
                    // STD.TEXTIO's TEXT has no HIR type definition.
                    || (root == nullptr && !stored.subtype->type_mark.target.valid()
                        && textio_text_mark(*stored.subtype)))) {
                report("FSIM-ELAB-VHFILE-016",
                    "VHDL interface object '" + stored.name
                        + "' cannot be of a file type",
                    stored.source);
            }
        }
        // IEEE 1076-2008 6.4.2.1, 6.5.2: only variables are of access types.
        for (const auto& stored : unit_declarations()) {
            using Form = semantic::vhdl::DeclarationForm;
            // Subprogram formals are kept as ports of their object class;
            // a variable-class formal may be of an access type, an interface
            // constant (a formal of mode in with no class, 4.2.2.1) may not
            // (6.5.2, every edition: 1987 4.3.3, 1993 4.3.2). An interface
            // constant has mode in (6.5.2): a formal of mode inout or out
            // with no class is a variable (4.2.2.1). The formals of the
            // predefined "=" and "/=" of an access type are declared by no
            // declaration.
            const bool interface_constant = stored.form == Form::port
                && stored.object_class == semantic::vhdl::ObjectClass::constant
                && stored.direction != semantic::vhdl::Direction::output
                && stored.direction != semantic::vhdl::Direction::inout
                && stored.direction != semantic::vhdl::Direction::buffer;
            if (!stored.subtype || !selected_scope(stored.scope)
                || (stored.form != Form::signal && stored.form != Form::constant
                    && !(stored.form == Form::port
                        && stored.object_class == semantic::vhdl::ObjectClass::signal)
                    && !interface_constant
                    && stored.form != Form::generic_constant)) {
                continue;
            }
            const auto* definition = root_definition(*stored.subtype);
            if (definition != nullptr && definition->form == TypeForm::access) {
                report("FSIM-ELAB-VHACCESS-030",
                    "only a VHDL variable can be of an access type",
                    stored.source);
            }
        }
        // Types declared in processes and subprograms are not object types of
        // the unit, but their range bounds are still checked.
        for (const auto& stored : unit_declarations()) {
            if (!stored.declared_type || !selected_scope(stored.scope)
                || relevant_types_.contains(stored.declared_type->value())) {
                continue;
            }
            const auto type = specialization_.find_type(*stored.declared_type);
            if (type && type->vhdl != nullptr) {
                validate_type_bounds(*type->vhdl);
            }
        }
        // The generate branches that are not elaborated (14.5.3), indexed
        // by scope: a scope is inactive when the count of inactive branch
        // bodies on its ancestor chain (itself included) exceeds the count
        // of the retained else arms of those branches on it. Each scope's
        // count is the sum of its own entries and its parent's, memoized
        // once the branches are all collected: O(1) per scope after one
        // walk of its chain, never a scan of the branches.
        std::unordered_map<std::uint32_t, std::int64_t> inactive_branch_bodies;
        std::unordered_map<std::uint32_t, std::int64_t> inactive_branch_else_arms;
        std::unordered_map<std::uint32_t, std::int64_t> inactive_branch_counts;
        std::vector<std::uint32_t> inactive_branch_chain;
        bool inactive_branches_collected = false;
        std::unordered_set<std::uint32_t> generate_condition_expressions;
        // A generate condition can share its branch scope, but remains active
        // because it decides whether that branch exists.
        const auto collect_expression_tree = [&](const auto& self,
                                                 const semantic::ExpressionId id)
            -> void {
            if (!generate_condition_expressions.insert(id.value()).second) {
                return;
            }
            const auto expression = specialization_.find_expression(id);
            if (!expression || expression->vhdl == nullptr) {
                return;
            }
            for (const auto operand : expression->vhdl->operands) {
                self(self, operand);
            }
            for (const auto& association : expression->vhdl->associations) {
                for (const auto choice : association.choices) {
                    self(self, choice);
                }
                self(self, association.value);
            }
        };
        const auto is_within_scope = [&](semantic::ScopeId scope,
                                         const semantic::ScopeId ancestor) {
            const auto& scopes
                = specialization_.design().semantics.scopes();
            std::size_t remaining = scopes.size();
            while (scope.valid() && scope.value() < scopes.size()
                && remaining > 0U) {
                --remaining;
                if (scope == ancestor) {
                    return true;
                }
                const auto& parent = scopes[scope.value()].parent;
                if (!parent) {
                    return false;
                }
                scope = *parent;
            }
            return false;
        };
        const auto inactive_branch_count = [&](const semantic::ScopeId scope) {
            const auto& scopes
                = specialization_.design().semantics.scopes();
            const auto own = [&](const std::uint32_t at) {
                std::int64_t count { };
                if (const auto body = inactive_branch_bodies.find(at);
                    body != inactive_branch_bodies.end()) {
                    count += body->second;
                }
                if (const auto arm = inactive_branch_else_arms.find(at);
                    arm != inactive_branch_else_arms.end()) {
                    count -= arm->second;
                }
                return count;
            };
            // The chain from `scope` up to the first scope whose count is
            // known (memoized), or to the root.
            std::int64_t count { };
            inactive_branch_chain.clear();
            auto current = scope;
            std::size_t remaining = scopes.size();
            while (current.valid() && current.value() < scopes.size()
                && remaining > 0U) {
                --remaining;
                if (inactive_branches_collected) {
                    if (const auto known
                        = inactive_branch_counts.find(current.value());
                        known != inactive_branch_counts.end()) {
                        count = known->second;
                        break;
                    }
                }
                inactive_branch_chain.push_back(current.value());
                const auto& parent = scopes[current.value()].parent;
                if (!parent) {
                    break;
                }
                current = *parent;
            }
            for (auto at = inactive_branch_chain.rbegin();
                at != inactive_branch_chain.rend(); ++at) {
                count += own(*at);
                if (inactive_branches_collected) {
                    inactive_branch_counts.emplace(*at, count);
                }
            }
            return count;
        };
        const auto inactive_generate_scope = [&](const semantic::ScopeId scope) {
            return inactive_branch_count(scope) > 0;
        };
        const auto collect_inactive_generate_branches =
            [&](const auto& self,
                const std::span<const semantic::vhdl::GenerateRegion> regions)
                -> void {
            for (const auto& region : regions) {
                if (region.kind == semantic::vhdl::GenerateKind::conditional
                    && region.condition) {
                    const auto condition
                        = evaluate_integral(
                            *region.condition);
                    if (condition && *condition == 0) {
                        if (!inactive_generate_scope(region.scope)) {
                            collect_expression_tree(
                                collect_expression_tree, *region.condition);
                        }
                        auto else_scope = semantic::ScopeId { };
                        const auto alternative = std::ranges::find(
                            region.nested, true,
                            &semantic::vhdl::GenerateRegion::else_branch);
                        if (alternative != region.nested.end()) {
                            else_scope = alternative->scope;
                        }
                        if (region.scope.valid()) {
                            // The retained else arm is represented as a nested
                            // scope under the then arm in VHDL HIR: a scope
                            // within it is not within this inactive branch.
                            // An else arm enclosing the body leaves no scope
                            // of the branch inactive; one outside it changes
                            // nothing.
                            const bool else_encloses_body = else_scope.valid()
                                && is_within_scope(region.scope, else_scope);
                            if (!else_encloses_body) {
                                ++inactive_branch_bodies[region.scope.value()];
                                if (else_scope.valid()
                                    && is_within_scope(else_scope, region.scope)) {
                                    ++inactive_branch_else_arms[else_scope.value()];
                                }
                            }
                        }
                    }
                }
                self(self, region.nested);
            }
        };
        collect_inactive_generate_branches(
            collect_inactive_generate_branches, architecture_.generates);
        inactive_branches_collected = true;
        // The objects of the blocks, generate statements, processes and
        // subprograms of the unit (validate_unit_objects checks those the
        // entity and architecture declare themselves); a generate branch
        // that is not elaborated elaborates none of its declarations
        // (14.5.3).
        {
            std::unordered_set<std::uint32_t> unit_objects;
            for (const auto id : entity_.declarations) {
                unit_objects.insert(id.value());
            }
            for (const auto id : architecture_.declarations) {
                unit_objects.insert(id.value());
            }
            validate_object_constraints(
                [&](const semantic::vhdl::Declaration& declaration) {
                    return selected_scope(declaration.scope)
                        && !unit_objects.contains(declaration.id.value())
                        && !inactive_generate_scope(declaration.scope);
                });
        }
        // Both sequential loops and iterative generate regions have discrete
        // parameter ranges. Share the existing bound/type checks so their
        // rules cannot drift apart.
        const auto nondiscrete_range_bound = [&](const auto& self,
                                                 const semantic::ExpressionId bound,
                                                 const std::size_t depth) -> bool {
            const auto kind = operand_type(bound).kind;
            if (kind == OperandClass::floating
                || (depth == 0U && kind == OperandClass::physical)) {
                return true;
            }
            const auto found = specialization_.find_expression(bound);
            if (!found || found->vhdl == nullptr) {
                return false;
            }
            const auto& value = *found->vhdl;
            using Kind = semantic::vhdl::ExpressionKind;
            // A conversion to a floating or physical type (`real(i)`).
            if (value.kind == Kind::call && value.operands.size() == 1U
                && value.marker == support::ExpressionMarker::none
                && value.text.find('\'') == std::string::npos) {
                // STD.STANDARD's REAL and TIME have no declaration: the
                // row analysis stored for the type mark (16.3, 12.3).
                const auto row = value.referenced_name && value.referenced_name->analyzed
                    ? value.referenced_name->standard
                    : support::StandardDeclaration::none;
                if (row == support::StandardDeclaration::real) {
                    return true;
                }
                if (row == support::StandardDeclaration::time) {
                    return depth == 0U;
                }
                // The conversion's type mark as analysis stored it (9.3.6,
                // 12.3; typing recorded the call as a type conversion).
                const auto stored = value.referenced_name
                        && value.interpretation
                            == semantic::vhdl::Interpretation::conversion
                    ? stored_mark_type(*value.referenced_name, value.scope)
                    : std::nullopt;
                if (const auto type = stored
                        ? *stored
                        : std::optional<semantic::TypeId> { }) {
                    SubtypeIndication subtype;
                    subtype.type_mark.spelling = value.text;
                    subtype.type_mark.target = *type;
                    const auto converted = subtype_operand_type(subtype, 1U).kind;
                    return converted == OperandClass::floating
                        || (depth == 0U && converted == OperandClass::physical);
                }
            }
            // A bare unit name of a physical type (`ps`): the physical type
            // typing stored for the literal (5.2.4.1, 12.5), STANDARD's TIME
            // (16.3) or a declared physical type.
            if (depth == 0U && value.kind == Kind::name
                && (!value.referenced_name || !value.referenced_name->selected)) {
                using TypeKind = semantic::vhdl::TypeIdentity::Kind;
                if (value.type.kind == TypeKind::standard
                    && value.type.standard == support::StandardDeclaration::time) {
                    return true;
                }
                if (value.type.kind == TypeKind::declared) {
                    const auto type = specialization_.find_type(value.type.declared);
                    if (type && type->vhdl != nullptr
                        && type->vhdl->form == semantic::vhdl::TypeForm::physical) {
                        return true;
                    }
                }
            }
            return value.kind == Kind::binary
                && (support::is_sign(value.operator_symbol)
                    || value.operator_symbol == support::VhdlOperator::times
                    || value.operator_symbol == support::VhdlOperator::divide
                    || value.operator_symbol == support::VhdlOperator::power)
                && std::ranges::any_of(value.operands,
                    [&](const semantic::ExpressionId operand) {
                        return support::with_stack([&] { return self(self, operand, depth + 1U); });
                    });
        };
        const auto validate_range_bounds = [&](const auto& initial,
                                               const auto& limit,
                                               const auto& source) {
            if ((initial
                    && nondiscrete_range_bound(
                        nondiscrete_range_bound, *initial, 0U))
                || (limit
                    && nondiscrete_range_bound(
                        nondiscrete_range_bound, *limit, 0U))) {
                report("FSIM-ELAB-VHLOOP-001",
                    "a VHDL loop parameter range must be discrete",
                    source);
            }
            if (!initial || !limit) {
                return;
            }
            const auto left = operand_type(*initial);
            const auto right = operand_type(*limit);
            if (left.kind != OperandClass::unknown
                && right.kind != OperandClass::unknown
                && types_conflict(left, right)) {
                report("FSIM-ELAB-VHRANGE-001",
                    "the bounds of a VHDL range must have the same type",
                    source);
            }
        };
        std::unordered_set<std::uint32_t> discrete_range_attributes;
        std::unordered_set<std::uint32_t> portable_range_exempt_literals;
        for (const auto& stored : unit_statements()) {
            const auto effective = specialization_.find_statement(
                stored.id);
            if (!effective || effective->vhdl == nullptr
                || !selected_scope(effective->vhdl->scope)) {
                continue;
            }
            const auto& statement = *effective->vhdl;
            validate_procedure_call(statement);
            validate_case(statement);
            if (statement.kind == semantic::vhdl::StatementKind::return_statement
                && statement.value) {
                validate_return_value(statement);
            }
            // IEEE 1076-2008 10.2, 10.5.2.1: a timeout and a waveform delay
            // are of type TIME, which typing decides (FSIM-VHDL-TYPE-001).
            // 10.5.2.1: the static delays of a waveform's elements increase.
            {
                std::optional<long double> previous;
                for (const auto& element : statement.waveform) {
                    if (!element.delay || element.delay->primary.expression
                        || element.delay->primary.unit.empty()) {
                        previous.reset();
                        continue;
                    }
                    const auto& value = element.delay->primary;
                    long double scale { };
                    for (const auto& [unit, factor] :
                        elaboration_detail::vhdl_time_units) {
                        if (equal_ignoring_ascii_case(value.unit, unit)) {
                            scale = static_cast<long double>(factor);
                        }
                    }
                    if (scale == 0.0L || value.divisor == 0U) {
                        previous.reset();
                        continue;
                    }
                    const auto time = static_cast<long double>(value.magnitude) * scale
                        / static_cast<long double>(value.divisor);
                    if (previous && time <= *previous) {
                        report("FSIM-ELAB-VHWAVE-001",
                            "the delays of the elements of a VHDL waveform must increase",
                            element.source.valid() ? element.source : statement.source);
                        break;
                    }
                    previous = time;
                }
            }
            // IEEE 1076-1993 1.1.1.2: a port of mode out is not read before
            // VHDL-2008 (attributes are checked separately).
            if (before_2008()) {
                const auto read_ids = [&] {
                    std::vector<semantic::ExpressionId> ids;
                    if (statement.value) {
                        ids.push_back(*statement.value);
                    }
                    if (statement.condition) {
                        ids.push_back(*statement.condition);
                    }
                    for (const auto& element : statement.waveform) {
                        if (!element.disconnect && element.value.valid()) {
                            ids.push_back(element.value);
                        }
                    }
                    return ids;
                }();
                for (const auto id : read_ids) {
                    if (reads_out_port(id, 0U)) {
                        report("FSIM-ELAB-VHPORT-003",
                            "a port of mode out cannot be read before VHDL-2008",
                            statement.source);
                        break;
                    }
                }
            }
            if (statement.kind
                    == semantic::vhdl::StatementKind::variable_assignment
                && statement.target && statement.value) {
                validate_assignment_type(
                    *statement.target, *statement.value, statement.source);
                validate_variable_target(*statement.target, statement.source);
                validate_slice_assignment(*statement.target, *statement.value,
                    statement.source);
                if (const auto target = specialization_.find_expression(*statement.target);
                    target && target->vhdl != nullptr
                    && target->vhdl->kind == semantic::vhdl::ExpressionKind::name
                    && target->vhdl->referenced_name
                    && target->vhdl->referenced_name->selected) {
                    const auto declaration = specialization_.find_declaration(
                        *target->vhdl->referenced_name->selected);
                    // A name that selects elements of the object (`r.f`,
                    // 8.3: Name::selected_parts) has the selected element's
                    // subtype, the aggregate's context (9.3.3.1), not the
                    // object's.
                    if (target->vhdl->referenced_name->selected_parts != 0U) {
                        if (const auto element = expression_subtype(*statement.target)) {
                            validate_aggregate(*statement.value, *element);
                        }
                    } else if (declaration && declaration->vhdl != nullptr
                        && declaration->vhdl->subtype) {
                        validate_aggregate(*statement.value, *declaration->vhdl->subtype);
                    }
                }
            }
            // A null waveform element disconnects a driver, so its target
            // must be a guarded signal (IEEE 1076-2008 10.5.2.2).
            if (statement.kind
                    == semantic::vhdl::StatementKind::signal_assignment
                && statement.target && !statement.guarded_assignment
                && std::ranges::any_of(statement.waveform,
                    [](const semantic::vhdl::WaveformElement& element) {
                        return element.disconnect;
                    })) {
                const auto target = specialization_.find_expression(
                    *statement.target);
                const auto declaration = target && target->vhdl != nullptr
                        && target->vhdl->kind
                            == semantic::vhdl::ExpressionKind::name
                        && target->vhdl->referenced_name
                        && target->vhdl->referenced_name->selected
                    ? specialization_.find_declaration(
                          *target->vhdl->referenced_name->selected)
                    : std::nullopt;
                if (declaration && declaration->vhdl != nullptr
                    && declaration->vhdl->form
                        == semantic::vhdl::DeclarationForm::signal
                    && declaration->vhdl->guarded_kind == 0U) {
                    report("FSIM-VHDL-SEM-129",
                        "a null waveform element targets the unguarded "
                        "signal '" + declaration->vhdl->name + "'",
                        statement.source);
                }
            }
            if (statement.kind
                    == semantic::vhdl::StatementKind::signal_assignment
                && statement.target) {
                // An aggregate signal value is context-determined by its
                // target subtype just like an aggregate variable value.
                const auto direct_range_selection = [&] {
                    const auto target_expression
                        = specialization_.find_expression(*statement.target);
                    if (!target_expression
                        || target_expression->vhdl == nullptr
                        || target_expression->vhdl->operands.empty()) {
                        return false;
                    }
                    if (!slice_bounds(*target_expression->vhdl)) {
                        return false;
                    }
                    const std::optional prefix_id
                        = target_expression->vhdl->operands.front();
                    const auto prefix
                        = specialization_.find_expression(*prefix_id);
                    if (!prefix || prefix->vhdl == nullptr) {
                        return false;
                    }
                    // array_selection(index) can recover a subtype from its
                    // prefix even when recursion did not prove an object.
                    // Require the prefix chain to end at a selected object;
                    // call syntax must also be resolved away from callables.
                    const auto has_object_root = [&] {
                        auto current_id = *prefix_id;
                        std::unordered_set<std::uint32_t> seen;
                        for (;;) {
                            if (!seen.insert(current_id.value()).second) {
                                return false;
                            }
                            const auto current
                                = specialization_.find_expression(current_id);
                            if (!current || current->vhdl == nullptr) {
                                return false;
                            }
                            const auto& current_value = *current->vhdl;
                            if (current_value.kind
                                == semantic::vhdl::ExpressionKind::index) {
                                if (current_value.operands.empty()) {
                                    return false;
                                }
                                current_id = current_value.operands.front();
                                continue;
                            }
                            if (current_value.kind
                                    != semantic::vhdl::ExpressionKind::name
                                && current_value.kind
                                    != semantic::vhdl::ExpressionKind::call) {
                                return false;
                            }
                            if (!current_value.referenced_name
                                || !current_value.referenced_name->selected) {
                                return false;
                            }
                            if (current_value.kind
                                == semantic::vhdl::ExpressionKind::call) {
                                if (current_value.text.empty()
                                    || current_value.text.front() == '\''
                                    || current_value.marker
                                        != support::ExpressionMarker::none) {
                                    return false;
                                }
                                const semantic::CompiledDesignResolver resolver {
                                    specialization_ };
                                const auto callable_resolution
                                    = resolver.resolve_vhdl_callables(
                                        *current_value.referenced_name,
                                        current_value.scope);
                                if (callable_resolution.status
                                    != semantic::CompiledResolutionStatus::not_found) {
                                    return false;
                                }
                            }
                            const auto declaration
                                = specialization_.find_declaration(
                                    *current_value.referenced_name->selected);
                            if (!declaration || declaration->vhdl == nullptr
                                || !declaration->vhdl->subtype) {
                                return false;
                            }
                            return semantic::vhdl::is_value_object_form(
                                       declaration->vhdl->form)
                                || declaration->vhdl->form
                                    == semantic::vhdl::DeclarationForm::alias;
                        }
                    }();
                    if (!has_object_root) {
                        return false;
                    }
                    std::optional<SubtypeIndication> prefix_subtype;
                    if (prefix->vhdl->kind
                        == semantic::vhdl::ExpressionKind::name) {
                        if (!prefix->vhdl->referenced_name
                            || !prefix->vhdl->referenced_name->selected) {
                            return false;
                        }
                        const auto declaration
                            = specialization_.find_declaration(
                                *prefix->vhdl->referenced_name->selected);
                        if (!declaration || declaration->vhdl == nullptr) {
                            return false;
                        }
                        using Form = semantic::vhdl::DeclarationForm;
                        const auto form = declaration->vhdl->form;
                        if (form != Form::generic_constant
                            && form != Form::port
                            && form != Form::signal
                            && form != Form::constant
                            && form != Form::variable
                            && form != Form::alias) {
                            return false;
                        }
                        prefix_subtype = expression_subtype(*prefix_id);
                    } else if (prefix->vhdl->kind
                            == semantic::vhdl::ExpressionKind::call
                        || prefix->vhdl->kind
                            == semantic::vhdl::ExpressionKind::index) {
                        // A selected array object such as rows(i) may be the
                        // parent of a final slice. Require a complete object
                        // selection whose result remains an array; do not
                        // treat a function result or an incomplete index
                        // group as an assignable parent.
                        const auto selection = array_selection(*prefix_id);
                        if (!selection || selection->slice_result
                            || selection->invalid_index_group) {
                            return false;
                        }
                        const auto selected_subtype
                            = selection_result_subtype(*selection);
                        if (!selected_subtype) {
                            return false;
                        }
                        prefix_subtype = *selected_subtype;
                    } else {
                        return false;
                    }
                    if (!prefix_subtype) {
                        return false;
                    }
                    return profile(*prefix_subtype).kind
                        == ProfileKind::array;
                }();
                auto target_subtype = expression_subtype(
                    *statement.target);
                if (direct_range_selection) {
                    if (auto slice_context = slice_assignment_context(
                            *statement.target)) {
                        target_subtype = std::move(slice_context);
                    }
                }
                if (target_subtype) {
                    for (const auto& element : statement.waveform) {
                        if (element.disconnect || !element.value.valid()) {
                            continue;
                        }
                        const auto value = specialization_.find_expression(
                            element.value);
                        if (value && value->vhdl != nullptr
                            && value->vhdl->kind
                                == semantic::vhdl::ExpressionKind::aggregate) {
                            validate_aggregate(
                                element.value, *target_subtype);
                        }
                    }
                }
                // IEEE 1076-2008 3.2.4: entity statements are passive.
                // A subprogram declared in the entity is not an entity
                // statement.
                if (const auto& all_scopes = specialization_.design().semantics.scopes();
                    statement.scope.valid() && statement.scope.value() < all_scopes.size()
                    && all_scopes[statement.scope.value()].unit == entity_.id
                    && entity_.id != architecture_.id
                    && !within_subprogram(statement.scope)) {
                    report("FSIM-ELAB-VHPASSIVE-001",
                        "a VHDL entity statement must be passive (it assigns a signal)",
                        statement.source);
                }
                validate_signal_target(*statement.target, statement.source);
                for (const auto& element : statement.waveform) {
                    if (!element.disconnect && element.value.valid()) {
                        validate_slice_assignment(*statement.target, element.value,
                            statement.source);
                    }
                }
                for (const auto& element : statement.waveform) {
                    if (!element.disconnect && element.value.valid()) {
                        validate_assignment_type(
                            *statement.target, element.value, statement.source);
                    }
                }
            }
            if (statement.kind == semantic::vhdl::StatementKind::loop) {
                validate_range_bounds(
                    statement.loop_initial,
                    statement.loop_limit,
                    statement.source);
            }
            if (statement.kind == semantic::vhdl::StatementKind::loop
                && statement.loop_initial && !statement.loop_limit) {
                discrete_range_attributes.insert(
                    statement.loop_initial->value());
            }
        }
        const auto validate_generate_ranges = [&](const auto& self,
                const std::span<const semantic::vhdl::GenerateRegion> regions)
            -> void {
            for (const auto& region : regions) {
                if (region.kind == semantic::vhdl::GenerateKind::iterative
                    && region.initial && region.condition) {
                    const auto condition = specialization_.find_expression(
                        *region.condition);
                    if (condition && condition->vhdl != nullptr
                        && condition->vhdl->kind
                            == semantic::vhdl::ExpressionKind::binary
                        && condition->vhdl->operands.size() == 2U
                        && (condition->vhdl->operator_symbol
                                == support::VhdlOperator::le
                            || condition->vhdl->operator_symbol
                                == support::VhdlOperator::ge)) {
                        // The parser stores the range's upper bound as the
                        // right operand of the iterator comparison.
                        const auto limit = std::optional {
                            condition->vhdl->operands[1U] };
                        validate_range_bounds(
                            region.initial, limit, region.source);
                    }
                }
                self(self, region.nested);
            }
        };
        validate_generate_ranges(
            validate_generate_ranges, entity_.generates);
        validate_generate_ranges(
            validate_generate_ranges, architecture_.generates);
        const auto mark_aggregate_range_choice = [&](const semantic::ExpressionId id)
            -> void {
            const auto choice = specialization_.find_expression(id);
            if (!choice || choice->vhdl == nullptr) {
                return;
            }
            const auto& source = *choice->vhdl;
            if (source.kind == semantic::vhdl::ExpressionKind::call
                && (source.text == "'range"
                    || source.text == "'reverse_range")) {
                discrete_range_attributes.insert(id.value());
            }
        };
        for (const auto& stored : unit_expressions()) {
            const auto effective = specialization_.find_expression(
                stored.id);
            if (!effective || effective->vhdl == nullptr
                || effective->vhdl->kind
                    != semantic::vhdl::ExpressionKind::aggregate
                || !selected_scope(effective->vhdl->scope)) {
                continue;
            }
            for (const auto& association :
                effective->vhdl->associations) {
                for (const auto choice : association.choices) {
                    mark_aggregate_range_choice(choice);
                }
            }
        }
        // A range attribute has a discrete-range context when it is used as
        // an array selector or as the prefix of scalar 'LEFT/'RIGHT. Keep
        // naked range values in scalar contexts outside this set so
        // VHARRAYATTR-003 still applies; the selector validator checks the
        // index subtype and array rank.
        for (const auto& stored : unit_expressions()) {
            const auto effective = specialization_.find_expression(
                stored.id);
            if (!effective || effective->vhdl == nullptr) {
                continue;
            }
            const auto& expression = *effective->vhdl;
            if (!selected_scope(expression.scope)) {
                continue;
            }
            if (expression.kind
                    != semantic::vhdl::ExpressionKind::call
                && expression.kind
                    != semantic::vhdl::ExpressionKind::index
                && expression.kind
                    != semantic::vhdl::ExpressionKind::slice) {
                continue;
            }
            if ((expression.text == "'left"
                    || expression.text == "'right")
                && !expression.operands.empty()) {
                const auto range = specialization_.find_expression(
                    expression.operands.front());
                if (range && range->vhdl != nullptr
                    && range->vhdl->kind
                        == semantic::vhdl::ExpressionKind::call
                    && (range->vhdl->text == "'range"
                        || range->vhdl->text == "'reverse_range")
                    && !range->vhdl->operands.empty()) {
                    const auto range_prefix = expression_subtype(
                        range->vhdl->operands.front());
                    if (range_prefix) {
                        if (profile(*range_prefix).kind
                            == ProfileKind::array) {
                            discrete_range_attributes.insert(
                                range->vhdl->id.value());
                        }
                    }
                }
            }
            // The selector of a name typing decided is a slice
            // (`a(r'RANGE)`) is its discrete range (8.5).
            if (expression.kind == semantic::vhdl::ExpressionKind::index
                && expression.interpretation
                    == semantic::vhdl::Interpretation::slice
                && expression.operands.size() == 2U) {
                discrete_range_attributes.insert(
                    expression.operands[1].value());
            }
            const auto selection = array_selection(expression.id);
            if (!selection || selection->invalid_index_group
                || selection->selectors.size() != 1U) {
                continue;
            }
            const auto selector = specialization_.find_expression(
                selection->selectors.front());
            if (!selector || selector->vhdl == nullptr
                || selector->vhdl->kind
                    != semantic::vhdl::ExpressionKind::call
                || (selector->vhdl->text != "'range"
                    && selector->vhdl->text != "'reverse_range")
                || selector->vhdl->operands.empty()) {
                continue;
            }
            const auto selector_subtype = expression_subtype(
                selector->vhdl->operands.front());
            if (selector_subtype) {
                const auto selector_profile = profile(
                    *selector_subtype);
                if (selector_profile.kind != ProfileKind::array) {
                    continue;
                }
                discrete_range_attributes.insert(
                    selector->vhdl->id.value());
            }
        }
        if (architecture_.standard != "2019") {
            for (const auto& stored : unit_expressions()) {
                // The abstract literal of a physical literal (`N fs`) is a
                // value of the physical type's range, not of INTEGER
                // (IEEE 1076-2008 5.2.4.1). Specialization folds the literal
                // itself, so the stored call identifies it.
                if (stored.kind == semantic::vhdl::ExpressionKind::call
                    && stored.marker == support::ExpressionMarker::vhdl_physical
                    && stored.operands.size() == 1U) {
                    portable_range_exempt_literals.insert(
                        stored.operands.front().value());
                    portable_range_exempt_literals.insert(stored.id.value());
                    continue;
                }
                const auto effective = specialization_.find_expression(
                    stored.id);
                if (!effective || effective->vhdl == nullptr
                    || !selected_scope(effective->vhdl->scope)) {
                    continue;
                }
                const auto& expression = *effective->vhdl;
                if (expression.kind
                        != semantic::vhdl::ExpressionKind::unary
                    || expression.operator_symbol != support::VhdlOperator::minus
                    || expression.operands.size() != 1U) {
                    continue;
                }
                const auto operand = specialization_.find_expression(
                    expression.operands.front());
                if (!operand || operand->vhdl == nullptr
                    || operand->vhdl->kind
                        != semantic::vhdl::ExpressionKind::integer_literal) {
                    continue;
                }
                const auto magnitude = bound(
                    std::nullopt, expression.operands.front());
                if (magnitude
                    && *magnitude
                        == -static_cast<std::int64_t>(
                            std::numeric_limits<std::int32_t>::min())) {
                    portable_range_exempt_literals.insert(
                        expression.operands.front().value());
                }
            }
        }
        // A linkage port is read or updated only as an actual of a port
        // association; its signal attributes are checked separately (IEEE
        // 1076-1993 4.3.2).
        // The selections in the prefix of an array attribute name only its
        // subtype; their indices are not evaluated (IEEE 1076-2008 16.2.3),
        // so an index outside the range there is no error.
        std::unordered_set<std::uint32_t> attribute_prefix_selections;
        // BD2 E1 R1: the validated unit's expressions (an attribute name and
        // its prefix selections are expressions of one unit).
        for (const auto& stored : unit_expressions()) {
            if (stored.kind != semantic::vhdl::ExpressionKind::call
                || stored.operands.empty()
                || !(semantic::vhdl::is_scalar_bound_attribute(stored.text)
                    || stored.text == "'length" || stored.text == "'range"
                    || stored.text == "'reverse_range"
                    || stored.text == "'ascending"
                    || stored.text == "'element"
                    || stored.text == "'subtype")) {
                continue;
            }
            auto prefix_id = stored.operands.front();
            for (auto prefix = specialization_.find_expression(prefix_id);
                prefix && prefix->vhdl != nullptr
                && (prefix->vhdl->kind == semantic::vhdl::ExpressionKind::index
                    || (prefix->vhdl->kind
                            == semantic::vhdl::ExpressionKind::call
                        && prefix->vhdl->marker
                            == support::ExpressionMarker::vhdl_member))
                && !prefix->vhdl->operands.empty()
                && attribute_prefix_selections.insert(prefix_id.value())
                       .second;
                prefix = specialization_.find_expression(prefix_id)) {
                prefix_id = prefix->vhdl->operands.front();
            }
        }
        const auto& linkage_uses = validation_facts().linkage_uses;
        for (const auto& stored : unit_expressions()) {
            const auto effective = specialization_.find_expression(stored.id);
            if (!effective || effective->vhdl == nullptr
                || effective->vhdl->kind != semantic::vhdl::ExpressionKind::name
                || !selected_scope(effective->vhdl->scope)
                || linkage_uses.contains(stored.id.value())) {
                continue;
            }
            if (linkage_port_name(stored.id)) {
                report("FSIM-ELAB-VHPORT-004",
                    "a port of mode linkage cannot be read or updated",
                    effective->vhdl->source);
            }
        }
        // Index expressions that are the prefix of another index: a name
        // with several indices (`k(5,5)`) is retained as nested indices.
        const auto& inner_indices = validation_facts().inner_indices;
        for (const auto& stored : unit_expressions()) {
            const auto effective = specialization_.find_expression(
                stored.id);
            if (!effective || effective->vhdl == nullptr
                || !selected_scope(effective->vhdl->scope)) {
                continue;
            }
            const auto& expression = *effective->vhdl;
            if (expression.kind == semantic::vhdl::ExpressionKind::index
                && !inner_indices.contains(expression.id.value())) {
                validate_index_chain(expression.id);
            }
            if (expression.kind == semantic::vhdl::ExpressionKind::slice
                && expression.operands.size() == 3U) {
                validate_slice_bounds(expression.operands[0],
                    expression.operands[1], expression.operands[2],
                    expression.source);
            }
            if (architecture_.standard != "2019"
                && expression.kind
                    == semantic::vhdl::ExpressionKind::integer_literal
                && !portable_range_exempt_literals.contains(
                    expression.id.value())
                && !portable_range_exempt_literals.contains(
                    stored.id.value())
                && !equal_ignoring_ascii_case(
                    simple_name_of(expression.nominal_type), "time")) {
                const auto value = bound(
                    std::nullopt, expression.id);
                if (value
                    && (*value
                            < std::numeric_limits<std::int32_t>::min()
                        || *value
                            > std::numeric_limits<std::int32_t>::max())) {
                    report(
                        "FSIM-ELAB-INTEGER-002",
                        "VHDL integer literal lies outside the portable "
                            "signed 32-bit range before VHDL-2019",
                        expression.source);
                }
            }
            if (expression.kind
                == semantic::vhdl::ExpressionKind::call) {
                validate_array_attribute(expression,
                    discrete_range_attributes.contains(
                        expression.id.value()));
            }
            if (expression.kind
                    == semantic::vhdl::ExpressionKind::call
                || expression.kind
                    == semantic::vhdl::ExpressionKind::index
                || expression.kind
                    == semantic::vhdl::ExpressionKind::slice) {
                if (!generate_condition_expressions.contains(
                        expression.id.value())
                    && !attribute_prefix_selections.contains(
                        expression.id.value())
                    && !inactive_generate_scope(expression.scope)) {
                    validate_selection(expression.id,
                        evaluated_before_run(expression.id));
                }
            }
            // An operator typing interpreted has operands of the types its
            // chosen operation takes (9.2, 12.5; gate BD2 K5): only a node
            // typing left unmodeled is checked here.
            if (expression.interpretation == semantic::vhdl::Interpretation::none) {
                validate_predefined_operator(expression);
            }
            validate_formal_signal_attribute(expression);
            validate_out_port_attribute(expression);
            // 8.3: the prefix of `.all` is of an access type: typing's
            // decision (FSIM-VHDL-TYPE-001).
            // 9.3.3.3: an aggregate takes its type from the context, which two
            // aggregate operands of a relational operator do not give.
            const auto is_aggregate_operand
                = [&](const semantic::ExpressionId id) {
                const auto operand = specialization_.find_expression(id);
                return operand && operand->vhdl != nullptr
                    && operand->vhdl->kind
                        == semantic::vhdl::ExpressionKind::aggregate;
            };
            if (expression.kind == semantic::vhdl::ExpressionKind::binary
                && expression.operands.size() == 2U
                && support::is_relational(expression.operator_symbol)
                && is_aggregate_operand(expression.operands[0])
                    != is_aggregate_operand(expression.operands[1])) {
                const auto aggregate_index = is_aggregate_operand(
                    expression.operands[0])
                    ? 0U
                    : 1U;
                const auto sibling_index = 1U - aggregate_index;
                const auto aggregate = specialization_.find_expression(
                    expression.operands[aggregate_index]);
                auto context = expression_subtype(
                    expression.operands[sibling_index]);
                if (aggregate && aggregate->vhdl != nullptr && context) {
                    // The sibling gives the aggregate its type but not its
                    // bounds: relational operands may differ in length
                    // (IEEE 1076-2008 9.2.3), and a named aggregate takes
                    // its bounds from its choices (9.3.3.3).
                    {
                        const auto predefined
                            = !context->type_mark.target.valid()
                            ? predefined_array_identity(
                                  *context, expression.scope)
                            : std::nullopt;
                        auto scoped_context = *context;
                        // The sibling's mark as analysis stored it (12.3;
                        // an object prefix, 16.2.2, the object's type): a
                        // STANDARD row (16.3) has no model type.
                        const auto stored_context
                            = !scoped_context.type_mark.target.valid()
                                && scoped_context.written_type_mark
                                && expression.scope.valid()
                            ? semantic::CompiledDesignResolver {
                                  specialization_ }
                                  .stored_vhdl_type_identity(
                                      *scoped_context.written_type_mark,
                                      expression.scope)
                            : std::nullopt;
                        if (stored_context) {
                            if (stored_context->type) {
                                scoped_context.type_mark.target
                                    = *stored_context->type;
                            }
                        }
                        const auto* root
                            = scoped_context.type_mark.target.valid()
                            ? root_definition(scoped_context)
                            : nullptr;
                        if (predefined) {
                            // A STANDARD array takes its row's mark below;
                            // an IEEE array without a retained declaration
                            // keeps its provided identity (BD2 V4).
                            context->type_mark.spelling = std::string {
                                semantic::vhdl_provided_type_name(
                                    *predefined) };
                            context->type_mark.target
                                = semantic::TypeId { };
                            context->provided_type = *predefined;
                            context->written_type_mark.reset();
                            if (const auto row
                                = semantic::standard_declaration_of(
                                    context->provided_type)) {
                                semantic::vhdl::set_standard_mark(*context, *row);
                            }
                            context->constraints.clear();
                            context->executable_width.reset();
                        } else if (root != nullptr
                            && root->form
                                == semantic::vhdl::TypeForm::array) {
                            context->type_mark.spelling = root->name;
                            context->type_mark.target = root->id;
                            context->written_type_mark.reset();
                            if (root->declaration.valid()) {
                                semantic::vhdl::set_declared_mark(
                                    *context, root->declaration);
                            }
                            context->constraints.clear();
                            context->executable_width.reset();
                        }
                    }
                    validate_aggregate(
                        expression.operands[aggregate_index], *context);
                }
            }
            // 9.3.3.3: two aggregate operands of a relational operator
            // give no context for their type: typing finds the operator
            // ambiguous (FSIM-VHDL-TYPE-002).
            // IEEE 1076-2008 9.2.7, 5.2.3.1: a division, MOD or REM by zero
            // is an error of the evaluation of the operation: reported
            // before the run for a division evaluated then
            // (evaluated_before_run) whose operands are static (a static
            // divisor of value zero: a literal, a constant, or a generic
            // under its actual); otherwise the error occurs if and when the
            // operation is evaluated.
            if (expression.kind == semantic::vhdl::ExpressionKind::binary
                && expression.operands.size() == 2U
                && (expression.operator_symbol == support::VhdlOperator::divide
                    || expression.operator_symbol == support::VhdlOperator::mod
                    || expression.operator_symbol == support::VhdlOperator::rem)
                && predefined_operator(expression)
                && evaluated_before_run(expression.id)) {
                const auto divisor = specialization_.find_expression(expression.operands.back());
                const bool zero = divisor && divisor->vhdl != nullptr
                    && ((divisor->vhdl->kind == semantic::vhdl::ExpressionKind::real_literal
                            && std::strtod(divisor->vhdl->text.c_str(), nullptr) == 0.0)
                        || (divisor->vhdl->kind != semantic::vhdl::ExpressionKind::real_literal
                            && operand_type(expression.operands.back()).kind
                                != OperandClass::floating
                            && evaluate_integral(expression.operands.back())
                                == std::optional<std::int64_t> { 0 }));
                const auto dividend = specialization_.find_expression(expression.operands.front());
                const bool static_dividend = dividend && dividend->vhdl != nullptr
                    && (dividend->vhdl->kind == semantic::vhdl::ExpressionKind::real_literal
                        || evaluate_integral(
                            expression.operands.front()).has_value());
                if (zero && static_dividend) {
                    report("FSIM-ELAB-VHOPER-002",
                        "a VHDL division by the static value zero",
                        expression.source);
                }
            }
            // 9.2.3, 12.5: `'0' = '1'` compares two literals that are both
            // BIT and CHARACTER values: typing finds the operator ambiguous
            // (FSIM-VHDL-TYPE-002).
            validate_out_access_dereference(expression);
            validate_conversion_and_qualification(expression);
            validate_allocator(expression);
            validate_call_arity(expression);
            if (expression.kind
                    != semantic::vhdl::ExpressionKind::binary
                || expression.operands.size() != 2U) {
                continue;
            }
            const auto left = expression_array_root(
                expression.operands[0]);
            const auto right = expression_array_root(
                expression.operands[1]);
            // An ordering operator on arrays (9.2.3) is typing's: the
            // predefined one exists only for one-dimensional arrays of
            // discrete (VHDL-2019: scalar) elements (FSIM-VHDL-TYPE-001
            // otherwise), and a user-declared one is a function call (12.5).
            const auto equality
                = expression.operator_symbol == support::VhdlOperator::eq
                || expression.operator_symbol == support::VhdlOperator::ne;
            // An operator that selected a declared "=" or
            // "/=" (12.5: STD_LOGIC_ARITH "="(UNSIGNED, SIGNED), a user
            // operator) is a function call, not the predefined equality of
            // one array type (9.2.3).
            const bool declared_operator
                = expression.resolved_declaration.has_value();
            if (equality && !declared_operator && left && right
                && !same_type_root(*left, *right)) {
                report(
                    "FSIM-ELAB-VHARRAY-006",
                    "VHDL array comparison requires compatible nominal "
                    "array types",
                    expression.source);
            }
        }
        for (const auto& process : unit_processes()) {
            if (selected_scope(process.scope)) {
                validate_out_port_sensitivity(process.sensitivities, process.scope);
            }
        }
        // IEEE 1076-2008 11.7.1: a component instantiation names a declared
        // component; an actual is an expression, not a type or design unit.
        for (const auto& instance : unit_instances()) {
            if (!selected_scope(instance.scope)) {
                continue;
            }
            if (instance.component && !instance.configuration
                && instance.target.spelling.find('.') == std::string::npos
                // BD2 E1 R1: the components of this name, by the design's
                // name index.
                && semantic::checked_find(
                    "vhdl_hir_type_validation.cpp:validate_operations: "
                    "component declared",
                    [&] {
                        return std::ranges::none_of(
                            specialization_.design()
                                .vhdl_declarations_named_ignoring_case(
                                    simple_name_of(instance.target.spelling)),
                            [&](const semantic::DeclarationId candidate_id) {
                                const auto* candidate
                                    = specialization_.design()
                                          .vhdl_hir.find_declaration(candidate_id);
                                return candidate != nullptr
                                    && candidate->form
                                        == semantic::vhdl::DeclarationForm::component
                                    && equal_ignoring_ascii_case(candidate->name,
                                        simple_name_of(instance.target.spelling));
                            });
                    },
                    [&] {
                        return std::ranges::none_of(
                            specialization_.design().vhdl_hir.declarations(),
                            [&](const semantic::vhdl::Declaration& candidate) {
                                return candidate.form
                                        == semantic::vhdl::DeclarationForm::component
                                    && equal_ignoring_ascii_case(candidate.name,
                                        simple_name_of(instance.target.spelling));
                            });
                    })) {
                report("FSIM-ELAB-VHCOMP-016",
                    "VHDL component '" + instance.target.spelling + "' is not declared",
                    instance.source);
            }
            // IEEE 1076-2008 6.5.7.1: a positional port actual has the type
            // of its component formal.
            if (instance.component && !instance.configuration) {
                // BD2 E1 R1: the first component of this name by the name
                // index, its ports by the declarations of its scope.
                const auto& hir = specialization_.design().vhdl_hir;
                const semantic::vhdl::Declaration* const component
                    = semantic::checked_find(
                        "vhdl_hir_type_validation.cpp:validate_operations: "
                        "component by name",
                        [&] {
                            const semantic::vhdl::Declaration* found = nullptr;
                            for (const auto candidate_id :
                                specialization_.design()
                                    .vhdl_declarations_named_ignoring_case(
                                        simple_name_of(instance.target.spelling))) {
                                const auto* candidate
                                    = hir.find_declaration(candidate_id);
                                if (candidate != nullptr
                                    && candidate->form
                                        == semantic::vhdl::DeclarationForm::component
                                    && candidate->nested_scope
                                    && equal_ignoring_ascii_case(candidate->name,
                                        simple_name_of(instance.target.spelling))) {
                                    found = candidate;
                                    break;
                                }
                            }
                            return found;
                        },
                        [&] {
                            const semantic::vhdl::Declaration* old_component
                                = nullptr;
                            for (const auto& candidate : hir.declarations()) {
                                if (candidate.form
                                        == semantic::vhdl::DeclarationForm::component
                                    && candidate.nested_scope
                                    && equal_ignoring_ascii_case(candidate.name,
                                        simple_name_of(instance.target.spelling))) {
                                    old_component = &candidate;
                                    break;
                                }
                            }
                            return old_component;
                        });
                if (component != nullptr) {
                    const auto formals = semantic::checked_find(
                        "vhdl_hir_type_validation.cpp:validate_operations: "
                        "component ports by scope",
                        [&] {
                            std::vector<const semantic::vhdl::Declaration*> indexed;
                            const auto members = specialization_.design()
                                .vhdl_declarations_in_scope(
                                    *component->nested_scope);
                            for (const auto candidate_id : members
                                    ? *members
                                    : std::span<const semantic::DeclarationId> { }) {
                                const auto* candidate
                                    = hir.find_declaration(candidate_id);
                                if (candidate != nullptr
                                    && candidate->form
                                        == semantic::vhdl::DeclarationForm::port
                                    && candidate->subtype) {
                                    indexed.push_back(candidate);
                                }
                            }
                            return indexed;
                        },
                        [&] {
                            std::vector<const semantic::vhdl::Declaration*> old_formals;
                            for (const auto& candidate : hir.declarations()) {
                                if (candidate.form
                                        == semantic::vhdl::DeclarationForm::port
                                    && candidate.scope == *component->nested_scope
                                    && candidate.subtype) {
                                    old_formals.push_back(&candidate);
                                }
                            }
                            return old_formals;
                        });
                    for (std::size_t index { };
                         index < instance.port_map.size() && index < formals.size(); ++index) {
                        const auto& association = instance.port_map[index];
                        if (association.formal
                            || association.kind != semantic::vhdl::AssociationKind::expression
                            || !association.expression) {
                            continue;
                        }
                        // Only an object name is compared: an aggregate or
                        // literal takes its type from the formal.
                        const auto actual_expression
                            = specialization_.find_expression(*association.expression);
                        if (!actual_expression || actual_expression->vhdl == nullptr
                            || (actual_expression->vhdl->kind != semantic::vhdl::ExpressionKind::name
                                && actual_expression->vhdl->kind
                                    != semantic::vhdl::ExpressionKind::index
                                && actual_expression->vhdl->kind
                                    != semantic::vhdl::ExpressionKind::slice)) {
                            continue;
                        }
                        const auto actual = operand_type(*association.expression);
                        const auto formal = subtype_operand_type(*formals[index]->subtype, 0U);
                        if (actual.kind != OperandClass::unknown
                            && formal.kind != OperandClass::unknown
                            && actual.kind != formal.kind
                            && (actual.kind == OperandClass::array
                                || formal.kind == OperandClass::array)) {
                            report("FSIM-ELAB-VHPORT-006",
                                "the actual of VHDL port '" + formals[index]->name
                                    + "' does not have the formal's type",
                                association.source.valid() ? association.source : instance.source);
                        }
                    }
                }
            }
            // IEEE 1076-1993 1.1.1.2: a port actual that is a name is a static
            // name; its index expressions do not read signals or variables.
            // (VHDL-2008 admits an expression as the actual of an input.)
            for (const auto& association : instance.port_map) {
                if (architecture_.standard >= std::string_view { "2008" }
                    || association.kind != semantic::vhdl::AssociationKind::expression
                    || !association.expression) {
                    continue;
                }
                auto current = specialization_.find_expression(*association.expression);
                while (current && current->vhdl != nullptr
                     && (current->vhdl->kind == semantic::vhdl::ExpressionKind::index
                         || current->vhdl->kind == semantic::vhdl::ExpressionKind::slice)
                     && !current->vhdl->operands.empty()) {
                    const auto& operands = current->vhdl->operands;
                    if (std::any_of(operands.begin() + 1, operands.end(),
                            [&](const semantic::ExpressionId index) {
                                return reads_signal_or_variable(index);
                            })) {
                        report("FSIM-ELAB-VHPORT-005",
                            "the actual of a VHDL port association must be a static name",
                            current->vhdl->source);
                        break;
                    }
                    current = specialization_.find_expression(operands.front());
                }
            }
        }
        for (const auto& stored : unit_statements()) {
            const auto effective = specialization_.find_statement(
                stored.id);
            if (!effective || effective->vhdl == nullptr
                || !selected_scope(effective->vhdl->scope)) {
                continue;
            }
            const auto& statement = *effective->vhdl;
            validate_out_port_sensitivity(statement.sensitivities, statement.scope);
            if (!statement.target || !statement.value) {
                continue;
            }
            const auto target = expression_array_root(
                *statement.target);
            const auto value = expression_array_root(
                *statement.value);
            if (target && value && !same_type_root(*target, *value)) {
                report(
                    "FSIM-ELAB-VHARRAY-006",
                    "VHDL array assignment requires compatible nominal "
                    "type and bounds",
                    statement.source);
            }
            const auto value_expression
                = specialization_.find_expression(*statement.value);
            auto target_subtype = expression_subtype(*statement.target);
            if (auto slice_context = slice_assignment_context(
                    *statement.target)) {
                target_subtype = std::move(slice_context);
            }
            if (value_expression
                && value_expression->vhdl != nullptr
                && value_expression->vhdl->kind
                    == semantic::vhdl::ExpressionKind::aggregate
                && target_subtype) {
                validate_aggregate(
                    *value_expression->vhdl, *target_subtype);
            }
        }
    }

    static const semantic::vhdl::Unit& detached_unit() noexcept
    {
        static const semantic::vhdl::Unit unit { };
        return unit;
    }

    const semantic::SpecializedHirUnit& specialization_;
    // Set while globally_static decides: locally_static_expression then
    // answers 9.4.3 rather than 9.4.2.
    mutable bool globally_ { };
    // With globally_: a primary that denotes a dynamically elaborated
    // object (a formal, a subprogram's own constant, 9.4.3, 14.6) is not
    // globally static (validate_alias_static_name).
    mutable bool exclude_dynamic_ { };
    // validate_alias_static_name's second judgment (owner Q-R45-A5).
    mutable bool lenient_constants_ { };
    // Set while a callee's formal subtype is read (mark_scope).
    mutable std::optional<semantic::ScopeId> mark_scope_;
    const semantic::vhdl::Unit& entity_;
    const semantic::vhdl::Unit& architecture_;
    std::unordered_set<std::uint32_t> relevant_types_;
    mutable std::optional<SelectedItems> selected_items_;
    // The expressions evaluated before the run (evaluated_before_run).
    mutable std::optional<std::unordered_set<std::uint32_t>> evaluated_expressions_;
    mutable std::unordered_map<std::uint32_t, std::optional<SubtypeIndication>>
        operator_result_subtypes_;
    bool analysis_ { };
    // run_package_copies: only the copy regions of package instantiations.
    bool copies_ { };
    // The initial value expression of the object declaration whose
    // aggregates are being validated: an aggregate that is the initial
    // value itself and has another length than the object's subtype is
    // FSIM-ELAB-VHINIT-002 (14.4.2.5), elsewhere FSIM-ELAB-VHARRAY-006.
    std::optional<semantic::ExpressionId> initial_value_;
    // Members of interface packages' formal copies (6.5.5).
    // Whether `scope` lies in an interface package's formal copy (6.5.5).
    [[nodiscard]] bool formal_copy(const semantic::ScopeId scope) const
    {
        const auto region = specialization_.design().vhdl_copy_region(scope);
        return region && region->formal;
    }
    VhdlLoweringIndex* lowering_index_ { };
    mutable std::optional<VhdlLoweringIndex::ValidationFacts>
        local_validation_facts_;
    std::unordered_set<std::string> reported_;
    struct SpecializedSubtype {
        SubtypeIndication subtype;
        semantic::ScopeId scope;
        SubtypeIndication result;
    };
    mutable std::unordered_map<std::size_t, std::deque<SpecializedSubtype>>
        specialized_subtypes_;
    // The array part of profile() by definition, bound scope, globally_ and
    // mark_scope_ (profile).
    using ArrayProfileKey = std::tuple<std::uint32_t, std::uint32_t, bool,
        std::uint32_t>;
    struct ArrayProfile {
        std::vector<ArrayDimensionProfile> dimensions;
        bool indefinite_element { };
    };
    mutable std::map<ArrayProfileKey, ArrayProfile> array_profiles_;
    // The elements of record types by lexical identity (IEEE 1076-2019
    // 15.4.3), one table per record type.
    semantic::vhdl::RecordElementIndex record_elements_;
    std::vector<VhdlHirTypeValidationIssue> issues_;
};

} // namespace


bool vhdl_locally_static_expression(
    const semantic::SpecializedHirUnit& specialization,
    const semantic::ExpressionId expression)
{
    return Validator { specialization }.locally_static(expression);
}

bool vhdl_globally_static_expression(
    const semantic::SpecializedHirUnit& specialization,
    const semantic::ExpressionId expression)
{
    return Validator { specialization }.globally_static(expression);
}

std::unordered_set<std::uint32_t> vhdl_expressions_evaluated_before_run(
    const semantic::SpecializedHirUnit& specialization,
    const semantic::vhdl::Unit& entity,
    const semantic::vhdl::Unit& architecture)
{
    return Validator { specialization, entity, architecture }
        .take_evaluated_before_run();
}

std::vector<VhdlHirTypeValidationIssue> validate_vhdl_hir_types(
    const semantic::SpecializedHirUnit& specialization,
    const semantic::vhdl::Unit& entity,
    const semantic::vhdl::Unit& architecture,
    VhdlLoweringIndex* const index)
{
    Validator validator { specialization, entity, architecture };
    validator.set_lowering_index(index);
    return validator.run();
}

struct VhdlAnalysisFacts::Validation {
    const semantic::CompiledDesign* design { };
    std::optional<semantic::ValidatedCompiledDesign> validated;
};

VhdlAnalysisFacts::VhdlAnalysisFacts()
    : index_ { std::make_unique<VhdlLoweringIndex>() }
{
}

VhdlAnalysisFacts::~VhdlAnalysisFacts() = default;

const VhdlAnalysisFacts::Validation* VhdlAnalysisFacts::validation(
    const semantic::CompiledDesign& compiled)
{
    // (The design is immutable while one compile checks its units.)
    if (!validation_ || validation_->design != &compiled) {
        validation_ = std::make_unique<Validation>(Validation {
            &compiled, semantic::validate_compiled_design(compiled) });
    }
    return validation_->validated ? validation_.get() : nullptr;
}

VhdlLoweringIndex* VhdlAnalysisFacts::index() const noexcept
{
    return index_.get();
}

std::vector<Diagnostic> validate_vhdl_architecture_analysis(
    const semantic::CompiledDesign& compiled,
    const semantic::UnitId architecture_id, VhdlAnalysisFacts* const facts)
{
    std::vector<Diagnostic> result;
    const auto architecture_view = compiled.find_unit(architecture_id);
    if (!architecture_view || architecture_view->vhdl == nullptr) {
        return result;
    }
    // The unit as analyzed: from the design validated once for all units
    // when facts are kept, else validated for this unit.
    const auto specialized_unit = [&] {
        const std::span<const semantic::SpecializedHirActualIdentity> none { };
        if (const auto* const validation
            = facts != nullptr ? facts->validation(compiled) : nullptr) {
            return semantic::make_specialized_hir_unit(*validation->validated,
                architecture_id, none);
        }
        // (No token: lookup indexes not current, or invalid, as before.)
        return semantic::make_specialized_hir_unit(compiled, architecture_id, none);
    };
    const auto report = [&](std::vector<VhdlHirTypeValidationIssue> issues) {
        for (auto& issue : issues) {
            Diagnostic diagnostic;
            diagnostic.code = std::move(issue.code);
            diagnostic.message = std::move(issue.message);
            diagnostic.origin = issue.origin;
            diagnostic.span = elaboration_detail::compiled_source_span(
                compiled, issue.source);
            if (issue.warning) {
                diagnostic.severity = DiagnosticSeverity::warning;
            }
            result.push_back(std::move(diagnostic));
        }
    };
    // A package declaration or body (4.7, 4.8), the template of a generic
    // package included, on the unit as analyzed: the Validator's rules and
    // the analysis rule groups, as for an architecture (the unit is both
    // the "entity" and the "architecture" of the run). A package
    // instantiation (4.9) is a copy of its uninstantiated package, checked
    // there.
    if (architecture_view->vhdl->kind == semantic::vhdl::UnitKind::package) {
        const auto& package = *architecture_view->vhdl;
        if (package.package_instance
            || package.standard_package_form
                != support::VhdlStandardPackageForm { }) {
            return result;
        }
        const auto specialization = specialized_unit();
        if (!specialization) {
            return result;
        }
        Validator validator { *specialization, package, package };
        validator.set_lowering_index(facts != nullptr ? facts->index() : nullptr);
        validator.set_analysis_mode(true);
        auto issues = validator.run_package();
        for (auto* const group : { &check_vhdl_choice_rules,
                 &check_vhdl_physical_name_rules, &check_vhdl_subprogram_rules }) {
            auto more = (*group)(*specialization, package, package);
            issues.insert(issues.end(), std::make_move_iterator(more.begin()),
                std::make_move_iterator(more.end()));
        }
        report(std::move(issues));
        return result;
    }
    if (architecture_view->vhdl->kind
        != semantic::vhdl::UnitKind::architecture) {
        return result;
    }
    const auto* const architecture = architecture_view->vhdl;
    // The entity of the architecture (12.1 c): of its library, named by its
    // entity name; unit names compared as symbols (15.4). BD2 E1 R1b: the
    // units whose name equals the entity name ignoring case are a superset
    // of the symbol-equal ones; the old predicate picks the first in table
    // order.
    const auto unit_symbol = [](const std::string_view name, const bool extended) {
        return support::vhdl_symbol(support::encode_vhdl_identifier(name, extended));
    };
    const auto library_symbol = [&](const semantic::vhdl::Unit& unit) {
        return unit_symbol(unit.library.empty() ? std::string_view { "work" }
                                                : std::string_view { unit.library },
            false);
    };
    const auto wanted = unit_symbol(
        architecture->primary_name, architecture->extended_primary_name);
    const auto entity = semantic::checked_find(
        "vhdl_hir_type_validation.cpp:validate_vhdl_architecture_analysis: "
        "entity by name",
        [&] {
            const semantic::vhdl::Unit* found = nullptr;
            for (const auto position : compiled.vhdl_units_named_ignoring_case(
                     architecture->primary_name)) {
                const auto& candidate = compiled.vhdl_hir.units()[position];
                if (candidate.kind == semantic::vhdl::UnitKind::entity
                    && library_symbol(candidate) == library_symbol(*architecture)
                    && unit_symbol(candidate.name, candidate.extended_name)
                        == wanted) {
                    found = &candidate;
                    break;
                }
            }
            return found;
        },
        [&] {
            const auto& units = compiled.vhdl_units();
            const auto old_entity = std::ranges::find_if(units,
                [&](const semantic::vhdl::Unit& candidate) {
                    return candidate.kind == semantic::vhdl::UnitKind::entity
                        && library_symbol(candidate) == library_symbol(*architecture)
                        && unit_symbol(candidate.name, candidate.extended_name)
                            == wanted;
                });
            return old_entity == units.end()
                ? static_cast<const semantic::vhdl::Unit*>(nullptr)
                : &*old_entity;
        });
    if (entity == nullptr) {
        return result;
    }
    const auto specialization = specialized_unit();
    if (!specialization) {
        return result;
    }
    Validator validator { *specialization, *entity, *architecture };
    validator.set_lowering_index(facts != nullptr ? facts->index() : nullptr);
    validator.set_analysis_mode(true);
    auto issues = validator.run();
    for (auto* const group : { &check_vhdl_choice_rules,
             &check_vhdl_physical_name_rules, &check_vhdl_subprogram_rules }) {
        auto more = (*group)(*specialization, *entity, *architecture);
        issues.insert(issues.end(), std::make_move_iterator(more.begin()),
            std::make_move_iterator(more.end()));
    }
    report(std::move(issues));
    return result;
}

std::vector<Diagnostic> validate_vhdl_package_instances(
    const semantic::CompiledDesign& compiled)
{
    std::vector<Diagnostic> result;
    const auto generic_clause = [&](const semantic::vhdl::Unit& declaration) {
        return std::ranges::any_of(declaration.declarations,
            [&](const semantic::DeclarationId id) {
                const auto* const record = compiled.vhdl_hir.find_declaration(id);
                return record != nullptr
                    && semantic::vhdl::is_generic_formal(record->form);
            });
    };
    // An uninstantiated package (4.7: a package declaration with a generic
    // clause) or its body: its copies are elaborated in each instance's copy
    // of it, under that instance's actuals.
    const auto uninstantiated = [&](const semantic::vhdl::Unit& unit) {
        if (unit.primary_name.empty()) {
            return generic_clause(unit);
        }
        // A package body: its package declaration (13.1, the design's
        // primary unit index).
        const auto declaration = compiled.vhdl_primary_unit(unit);
        return declaration && *declaration != nullptr
            && generic_clause(**declaration);
    };
    VhdlAnalysisFacts facts;
    // The design is validated once, at the first package copy, not by each
    // copy's specialization (a whole-design walk per copy).
    std::optional<std::optional<semantic::ValidatedCompiledDesign>> validated;
    for (const auto& unit : compiled.vhdl_hir.units()) {
        if (!unit.id.valid() || unit.kind != semantic::vhdl::UnitKind::package
            || unit.standard_package_form != support::VhdlStandardPackageForm { }) {
            continue;
        }
        // A design-unit instance is a copy (4.9); another package unit has
        // copies where it declares package instantiations.
        if (!unit.package_instance) {
            const auto* const items = compiled.vhdl_unit_items(unit.id);
            if (items == nullptr
                || std::ranges::none_of(items->declarations,
                    [&](const std::uint32_t position) {
                        return compiled.vhdl_hir.declarations()[position].form
                            == semantic::vhdl::DeclarationForm::package_instance;
                    })
                || uninstantiated(unit)) {
                continue;
            }
        }
        if (!validated) {
            validated.emplace(semantic::validate_compiled_design(compiled));
        }
        if (!*validated) {
            break;
        }
        const auto specialization = semantic::make_specialized_hir_unit(
            **validated, unit.id,
            std::span<const semantic::SpecializedHirActualIdentity> { });
        if (!specialization) {
            continue;
        }
        Validator validator { *specialization, unit, unit };
        validator.set_lowering_index(facts.index());
        for (auto& issue : validator.run_package_copies()) {
            Diagnostic diagnostic;
            diagnostic.code = std::move(issue.code);
            diagnostic.message = std::move(issue.message);
            diagnostic.origin = issue.origin;
            diagnostic.span = elaboration_detail::compiled_source_span(
                compiled, issue.source);
            if (issue.warning) {
                diagnostic.severity = DiagnosticSeverity::warning;
            }
            result.push_back(std::move(diagnostic));
        }
    }
    return result;
}

} // namespace fsim::elaboration
