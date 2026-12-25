// SPDX-License-Identifier: Apache-2.0
// The direction of a VHDL range (IEEE 1076-2008 5.2.1): the written one, or,
// for a range written as a name (`x'range`, a subtype), the direction of the
// range it denotes (16.2.3). The bounds' order never gives it: a range of one
// element or none has either direction.
#include "compiled_design_views.hpp"
#include "fsim/semantic/vhdl_subtype_marks.hpp"
#include "fsim/support/vhdl_identifier.hpp"

#include <algorithm>
#include <cstdint>
#include <functional>
#include <set>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace fsim::semantic {
namespace {

// Whether a STANDARD row (16.3) is a discrete type or subtype: one of its
// enumeration types, INTEGER, NATURAL or POSITIVE (5.2.2, 5.2.3).
bool standard_discrete_row(const support::StandardDeclaration row) noexcept
{
    using SD = support::StandardDeclaration;
    switch (row) {
    case SD::boolean:
    case SD::bit:
    case SD::character:
    case SD::severity_level:
    case SD::integer:
    case SD::natural:
    case SD::positive:
    case SD::file_open_kind:
    case SD::file_open_status:
    case SD::file_open_state:
    case SD::file_origin_kind:
    case SD::range_direction:
        return true;
    default:
        return false;
    }
}

bool scalar_range_kind(const vhdl::RangeKind kind) noexcept
{
    return kind == vhdl::RangeKind::integer || kind == vhdl::RangeKind::enumeration
        || kind == vhdl::RangeKind::discrete;
}

class RangeDirection {
public:
    RangeDirection(const CompiledDesign& design,
        const SpecializedHirUnit* const effective,
        const CompiledDesignResolver& resolver,
        const CompiledDesignResolver::VhdlRangeDirection& elaborated)
        : design_(&design)
        , effective_(effective)
        , resolver_(resolver)
        , elaborated_(elaborated)
    {
    }

    /// Whether the range descends; none when only run time knows.
    [[nodiscard]] std::optional<bool> of(const vhdl::RangeConstraint& constraint)
    {
        const auto known = declared(constraint);
        return known || !elaborated_ ? known : elaborated_(constraint);
    }

private:
    /// What the declarations and the values of constants say.
    [[nodiscard]] std::optional<bool> declared(
        const vhdl::RangeConstraint& constraint)
    {
        if (!constraint.direction_from_bounds) {
            return constraint.descending;
        }
        if (!constraint.left_expression || !constraint.right_expression) {
            return std::nullopt;
        }
        const auto path_key = std::pair {
            constraint.left_expression->value(),
            constraint.right_expression->value()
        };
        if (!path_.insert(path_key).second) {
            return std::nullopt;
        }
        const auto finish = [&](const std::optional<bool> result) {
            path_.erase(path_key);
            return result;
        };
        const auto left_expression = find_expression(
            *design_, effective_, *constraint.left_expression);
        const auto right_expression = find_expression(
            *design_, effective_, *constraint.right_expression);
        if (!left_expression || left_expression->vhdl == nullptr
            || !right_expression || right_expression->vhdl == nullptr
            || left_expression->vhdl->kind != vhdl::ExpressionKind::call
            || right_expression->vhdl->kind != vhdl::ExpressionKind::call) {
            return finish(std::nullopt);
        }
        const auto& left_call = *left_expression->vhdl;
        const auto& right_call = *right_expression->vhdl;
        using Attribute = vhdl::PredefinedAttribute;
        const bool reverse_range
            = left_call.predefined_attribute == Attribute::right
            && right_call.predefined_attribute == Attribute::left;
        if ((!reverse_range
                && (left_call.predefined_attribute != Attribute::left
                    || right_call.predefined_attribute != Attribute::right))
            || left_call.operands.empty() || left_call.operands.size() > 2U
            || right_call.operands.size() != left_call.operands.size()) {
            return finish(std::nullopt);
        }
        // `x'range(n)`: the range of the n-th index, the first one when n is
        // not written (16.2.3).
        std::size_t dimension { };
        if (left_call.operands.size() == 2U) {
            const auto written = [&](const ExpressionId id) {
                return effective_ != nullptr
                    ? effective_->evaluate_integral_expression(id)
                    : std::nullopt;
            };
            const auto left_dimension = written(left_call.operands.back());
            const auto right_dimension = written(right_call.operands.back());
            if (!left_dimension || left_dimension != right_dimension
                || *left_dimension < 1) {
                return finish(std::nullopt);
            }
            dimension = static_cast<std::size_t>(*left_dimension - 1);
        }
        // `obj'element.e'left`: the selected element's range (IEEE
        // 1076-2008 16.2.3, 8.3) under the object's element constraints.
        // An indexed name `obj(i)'left` denotes an element of the array
        // object in the same way (IEEE 1076-2008 8.4).
        // An indexed object name that kept the call form (`obj(i)`, the
        // object's name with one actual per index) names the object and
        // selects one of its elements (IEEE 1076-2008 8.4, 16.2.3).
        // Analysis records the callee of such a call only when it is an
        // overload set, so an object's name is resolved here, in the scope
        // of the call (IEEE 1076-2019 12.5).
        const auto indexed_object_call = [&](const vhdl::Expression& candidate) {
            if (candidate.kind != vhdl::ExpressionKind::call
                || candidate.operands.empty() || candidate.predefined_attribute
                || candidate.marker != support::ExpressionMarker::none
                || !candidate.referenced_name) {
                return false;
            }
            auto callee = candidate.referenced_name->selected;
            if (!callee) {
                callee = resolver_.resolve_vhdl(*candidate.referenced_name, candidate.scope)
                             .unique();
            }
            if (!callee) {
                return false;
            }
            const auto object = find_declaration(*design_, effective_, *callee);
            if (!object || object->vhdl == nullptr || object->vhdl->callable) {
                return false;
            }
            switch (object->vhdl->form) {
            case vhdl::DeclarationForm::variable:
            case vhdl::DeclarationForm::constant:
            case vhdl::DeclarationForm::signal:
            case vhdl::DeclarationForm::port:
            case vhdl::DeclarationForm::generic_constant:
                return true;
            default:
                return false;
            }
        };
        // One step of a selection path: an element of an array or the
        // named element of a record.
        struct SelectionStep {
            bool element { };
            std::string member;
            bool operator==(const SelectionStep&) const = default;
        };
        const auto selection_steps = [&](ExpressionId id) {
            std::vector<SelectionStep> steps;
            for (;;) {
                const auto selected = find_expression(*design_, effective_, id);
                if (selected && selected->vhdl != nullptr
                    && indexed_object_call(*selected->vhdl)) {
                    steps.insert(steps.begin(), SelectionStep { true, { } });
                    break;
                }
                if (selected && selected->vhdl != nullptr
                    && selected->vhdl->kind == vhdl::ExpressionKind::index
                    && selected->vhdl->operands.size() >= 2U) {
                    steps.insert(steps.begin(), SelectionStep { true, { } });
                    id = selected->vhdl->operands.front();
                    continue;
                }
                if (selected && selected->vhdl != nullptr
                    && selected->vhdl->predefined_attribute
                        == vhdl::PredefinedAttribute::subtype
                    && selected->vhdl->operands.size() == 1U) {
                    // `x'subtype` has the ranges of the object (16.2.3).
                    id = selected->vhdl->operands.front();
                    continue;
                }
                if (!selected || selected->vhdl == nullptr
                    || selected->vhdl->kind != vhdl::ExpressionKind::call
                    || selected->vhdl->operands.size() != 1U
                    || (selected->vhdl->predefined_attribute
                            != vhdl::PredefinedAttribute::element
                        && selected->vhdl->marker
                            != support::ExpressionMarker::vhdl_member)) {
                    break;
                }
                steps.insert(steps.begin(),
                    selected->vhdl->predefined_attribute
                            == vhdl::PredefinedAttribute::element
                        ? SelectionStep { true, { } }
                        : SelectionStep { false,
                              selected->vhdl->marker_argument });
                id = selected->vhdl->operands.front();
            }
            return std::pair { id, std::move(steps) };
        };
        const auto [prefix_id, prefix_steps]
            = selection_steps(left_call.operands.front());
        const auto [paired_prefix_id, paired_steps]
            = selection_steps(right_call.operands.front());
        if (prefix_steps != paired_steps) {
            return finish(std::nullopt);
        }
        const auto prefix = find_expression(*design_, effective_, prefix_id);
        const auto paired_prefix
            = find_expression(*design_, effective_, paired_prefix_id);
        // A slice has the direction its range is written with (8.5).
        const auto written_slice = [&](const auto& name) {
            return name && name->vhdl != nullptr
                    && name->vhdl->kind == vhdl::ExpressionKind::slice
                ? vhdl::written_range_direction(*name->vhdl)
                : vhdl::WrittenRangeDirection::none;
        };
        if (const auto written = written_slice(prefix);
            written != vhdl::WrittenRangeDirection::none
            && written == written_slice(paired_prefix)
            && prefix_steps.empty() && dimension == 0U) {
            return finish((written == vhdl::WrittenRangeDirection::downto) != reverse_range);
        }
        if (!prefix || prefix->vhdl == nullptr
            || (prefix->vhdl->kind != vhdl::ExpressionKind::name
                && !indexed_object_call(*prefix->vhdl))
            || !paired_prefix || paired_prefix->vhdl == nullptr
            || (paired_prefix->vhdl->kind != vhdl::ExpressionKind::name
                && !indexed_object_call(*paired_prefix->vhdl))) {
            return finish(std::nullopt);
        }
        // `obj.e'left`: an element of a record object written as a selected
        // name (IEEE 1076-2008 8.3) is the object's member.
        auto steps = prefix_steps;
        const auto object_member = [&](const vhdl::Expression& name)
            -> std::optional<std::pair<DeclarationId,
                std::vector<SelectionStep>>> {
            // The parts as written (Name::spelling keeps an extended
            // identifier's backslashes, 15.4.3; the text decodes it): each
            // element step names its element by lexical identity.
            std::vector<std::string_view> parts;
            if (!support::visit_vhdl_selected_name(
                    name.referenced_name && !name.referenced_name->spelling.empty()
                        ? std::string_view { name.referenced_name->spelling }
                        : std::string_view { name.text },
                    [&](const std::string_view part) { parts.push_back(part); })
                || parts.size() < 2U) {
                return std::nullopt;
            }
            // The head as name analysis resolved it (8.3): an object prefix
            // of one part, the rest selected by its type (K3 declaration_of).
            // No head is looked up by its spelling (gate BD2 K3).
            if (!name.referenced_name || !name.referenced_name->analyzed
                || name.referenced_name->selected_parts != 1U) {
                return std::nullopt;
            }
            const std::optional<DeclarationId> object
                = name.referenced_name->selected;
            const auto declaration = object
                ? find_declaration(*design_, effective_, *object)
                : std::nullopt;
            if (!declaration || declaration->vhdl == nullptr) {
                return std::nullopt;
            }
            switch (declaration->vhdl->form) {
            case vhdl::DeclarationForm::variable:
            case vhdl::DeclarationForm::constant:
            case vhdl::DeclarationForm::signal:
            case vhdl::DeclarationForm::port:
            case vhdl::DeclarationForm::generic_constant:
                break;
            default:
                return std::nullopt;
            }
            std::vector<SelectionStep> members;
            for (std::size_t index = 1U; index < parts.size(); ++index) {
                members.push_back(
                    SelectionStep { false, std::string { parts[index] } });
            }
            return std::pair { *object, std::move(members) };
        };
        std::optional<DeclarationId> member_object;
        if (prefix->vhdl->text == paired_prefix->vhdl->text) {
            if (auto selected = object_member(*prefix->vhdl)) {
                member_object = selected->first;
                steps.insert(steps.begin(), selected->second.begin(),
                    selected->second.end());
            }
        }
        const auto prefix_resolution = member_object
            ? CompiledDeclarationResolution {
                  CompiledResolutionStatus::unique, { *member_object } }
            : resolver_.resolve_expression_name(prefix_id);
        const auto paired_prefix_resolution = member_object
            ? prefix_resolution
            : resolver_.resolve_expression_name(paired_prefix_id);
        const auto declaration_id = prefix_resolution.unique();
        const auto paired_declaration_id
            = paired_prefix_resolution.unique();
        if (!declaration_id || !paired_declaration_id
            || *declaration_id != *paired_declaration_id) {
            // Both prefixes denote one STANDARD discrete type (16.3), as
            // name analysis stored it (Name::standard; gate BD2 K3).
            const auto& left_name = prefix->vhdl->referenced_name;
            const auto& right_name = paired_prefix->vhdl->referenced_name;
            const bool no_retained_identity = left_name && right_name
                && !left_name->selected && left_name->overloads.empty()
                && !right_name->selected && right_name->overloads.empty();
            const bool same_standard_discrete_type = left_name && right_name
                && left_name->analyzed && right_name->analyzed
                && left_name->standard == right_name->standard
                && standard_discrete_row(left_name->standard);
            const auto prefix_scope = prefix->vhdl->scope;
            const bool recorded_prefix_scope = prefix_scope.valid()
                && find_scope(*design_, prefix_scope) != nullptr;
            const bool implicit_standard_type = recorded_prefix_scope
                && same_standard_discrete_type;
            if (!scalar_range_kind(constraint.kind)
                && recorded_prefix_scope
                && prefix_scope == paired_prefix->vhdl->scope
                && prefix_resolution.status
                    == CompiledResolutionStatus::not_found
                && prefix_resolution.candidates.empty()
                && paired_prefix_resolution.status
                    == CompiledResolutionStatus::not_found
                && paired_prefix_resolution.candidates.empty()
                && no_retained_identity
                && implicit_standard_type) {
                // STD.STANDARD is implicitly visible. Its predefined
                // discrete ranges use ascending declaration/range order.
                // Preserve attribute order directly so reverse,
                // singleton, and null ranges do not depend on endpoint
                // comparisons.
                return finish(reverse_range);
            }
            return finish(std::nullopt);
        }
        const auto declaration = find_declaration(
            *design_, effective_, *declaration_id);
        if (!declaration || declaration->vhdl == nullptr) {
            return finish(std::nullopt);
        }
        const auto form = declaration->vhdl->form;
        const bool type_prefix = form == vhdl::DeclarationForm::type
            || form == vhdl::DeclarationForm::subtype
            || form == vhdl::DeclarationForm::generic_type;
        auto source_subtype = declaration->vhdl->subtype;
        // Every element of a record object has the actual's shape: an index
        // range that a record formal's subtype leaves open comes from its
        // actual (IEEE 1076-2008 5.3.2.2 e), and a constrained record leaves
        // nothing to choose.
        const auto record_subtype = [&] {
            std::set<TypeId> visited;
            for (auto type_id = source_subtype
                     ? source_subtype->type_mark.target
                     : TypeId { };
                 type_id.valid() && visited.insert(type_id).second;) {
                const auto type = find_type(*design_, effective_, type_id);
                if (!type || type->vhdl == nullptr) {
                    return false;
                }
                if (type->vhdl->form == vhdl::TypeForm::record) {
                    return true;
                }
                type_id = type->vhdl->base.type_mark.target;
            }
            return false;
        };
        const bool actual_shape_is_authoritative
            = declaration->vhdl->form
                    == vhdl::DeclarationForm::generic_constant
            || (source_subtype && source_subtype->unconstrained)
            || (!steps.empty() && record_subtype());
        if (actual_shape_is_authoritative) {
            // The formal may have its actual's ranges already, which the
            // subtype of an actual declared without any does not repeat.
            if (auto actual_subtype = vhdl_bound_type(*design_, resolver_, effective_, *declaration_id, true);
                actual_subtype
                && !(actual_subtype->constraints.empty()
                    && actual_subtype->element_constraints.empty()
                    && source_subtype && !source_subtype->constraints.empty())) {
                // A generic constant's actual has the formal's type (IEEE
                // 1076-2008 6.5.6.2), so an actual subtype that names its
                // mark without an identity denotes the formal's type.
                if (!actual_subtype->type_mark.target.valid()
                    && source_subtype
                    && source_subtype->type_mark.target.valid()) {
                    actual_subtype->type_mark.target
                        = source_subtype->type_mark.target;
                }
                source_subtype = std::move(actual_subtype);
            }
        }
        if (form == vhdl::DeclarationForm::generic_type) {
            if (auto actual_type = vhdl_bound_type(*design_, resolver_, effective_, *declaration_id, true)) {
                source_subtype = std::move(actual_type);
            }
        } else if (type_prefix && declaration->vhdl->declared_type) {
            if (!source_subtype) {
                source_subtype.emplace();
            }
            // A type mark denotes the declared type. Retain its nominal
            // identity while following the type record for source bounds.
            source_subtype->type_mark.target
                = *declaration->vhdl->declared_type;
            if (source_subtype->type_mark.spelling.empty()) {
                source_subtype->type_mark.spelling = declaration->vhdl->name;
            }
        } else if (!source_subtype && declaration->vhdl->declared_type) {
            source_subtype.emplace();
            source_subtype->type_mark.target
                = *declaration->vhdl->declared_type;
            source_subtype->type_mark.spelling = declaration->vhdl->name;
        }
        if (!source_subtype) {
            return finish(std::nullopt);
        }
        // The mark of a type that another unit declares, such as a package
        // type of a port, is bound by name in the declaration's scope.
        if (!source_subtype->type_mark.spelling.empty()) {
            const auto marked = source_subtype->type_mark.target.valid()
                ? find_type(*design_, effective_,
                      source_subtype->type_mark.target)
                : std::nullopt;
            if (!marked
                || (marked->vhdl != nullptr
                    && marked->vhdl->form == vhdl::TypeForm::unresolved)) {
                // The mark as analysis stored it where the declaration is
                // written (K3 type_of_mark). A STANDARD row (16.3) has no
                // model type: STANDARD is compiler-served and the design
                // holds no declaration of it (stored_vhdl_type_identity).
                if (const auto stored = resolver_.stored_vhdl_type_identity(
                        *source_subtype, declaration->vhdl->scope);
                    stored && stored->type) {
                    source_subtype->type_mark.target = *stored->type;
                }
            }
        }
        vhdl::RecordElementIndex record_elements;
        for (const auto& step : steps) {
            const vhdl::TypeDefinition* composite { };
            std::set<TypeId> visited;
            for (auto type_id = source_subtype->type_mark.target;
                 type_id.valid() && visited.insert(type_id).second;) {
                const auto type = find_type(*design_, effective_, type_id);
                if (!type || type->vhdl == nullptr) {
                    break;
                }
                if (type->vhdl->form == vhdl::TypeForm::array
                    || type->vhdl->form == vhdl::TypeForm::record) {
                    composite = type->vhdl;
                    break;
                }
                type_id = type->vhdl->base.type_mark.target;
            }
            if (composite == nullptr) {
                return finish(std::nullopt);
            }
            if (step.element) {
                if (composite->form != vhdl::TypeForm::array
                    || !composite->element_subtype) {
                    return finish(std::nullopt);
                }
                source_subtype = vhdl::constrained_element_subtype(
                    *source_subtype, "", *composite->element_subtype);
                continue;
            }
            // 8.3: the element whose identifier has the step's lexical
            // identity (15.4.3).
            const auto* const member = composite->form == vhdl::TypeForm::record
                ? record_elements.find(*composite, std::string_view { step.member })
                : nullptr;
            if (member == nullptr) {
                return finish(std::nullopt);
            }
            source_subtype = vhdl::constrained_element_subtype(*source_subtype, *member);
        }

        const auto source_type_id = source_subtype->type_mark.target;
        enum class SourceTypeShape : std::uint8_t {
            unknown,
            scalar,
            array,
        };
        const auto source_type_shape = [&] {
            auto type_id = source_type_id;
            std::set<TypeId> visited;
            while (type_id.valid() && visited.insert(type_id).second) {
                const auto fallback = find_type(*design_, effective_, type_id);
                if (!fallback || fallback->vhdl == nullptr) {
                    return SourceTypeShape::unknown;
                }
                const auto& definition = *fallback->vhdl;
                if (definition.form == vhdl::TypeForm::array) {
                    return SourceTypeShape::array;
                }
                if (definition.form == vhdl::TypeForm::scalar
                    || definition.form == vhdl::TypeForm::enumeration
                    || definition.form == vhdl::TypeForm::physical) {
                    return SourceTypeShape::scalar;
                }
                if (definition.form != vhdl::TypeForm::subtype
                    && definition.form != vhdl::TypeForm::alias) {
                    return SourceTypeShape::unknown;
                }
                const auto has_scalar_constraint =
                    [&](const vhdl::RangeConstraint& candidate) {
                        return scalar_range_kind(candidate.kind);
                    };
                if ((definition.scalar_range
                        && has_scalar_constraint(
                            *definition.scalar_range))
                    || std::ranges::any_of(
                        definition.base.constraints,
                        has_scalar_constraint)) {
                    // Explicit scalar range metadata also identifies a
                    // scalar subtype when its predefined base has no TypeId.
                    return SourceTypeShape::scalar;
                }
                type_id = definition.base.type_mark.target;
            }
            return SourceTypeShape::unknown;
        }();
        const bool declared_scalar_constraint = std::ranges::any_of(
            source_subtype->constraints,
            [&](const vhdl::RangeConstraint& candidate) {
                return scalar_range_kind(candidate.kind);
            });
        // The prefix decides which range the attribute names: an array's
        // index range or a scalar type's range (16.2.2, 16.2.3). The range
        // being given (`natural range x'range`, `(t'range)`) does not.
        using Builtin = vhdl::BuiltinTypeIdentity;
        const bool array_source = source_type_shape == SourceTypeShape::array
            || !vhdl::index_ranges(source_subtype->constraints).empty()
            || source_subtype->builtin_type == Builtin::std_standard_string
            || source_subtype->builtin_type == Builtin::std_standard_bit_vector;
        const bool scalar_source = !array_source
            && (scalar_range_kind(constraint.kind)
                || source_type_shape == SourceTypeShape::scalar
                || declared_scalar_constraint);
        // The number of indexes of the array type; one for an array type of
        // STANDARD, which has no model type (16.3).
        const auto source_dimensions = [&]() -> std::size_t {
            auto type_id = source_type_id;
            std::set<TypeId> visited;
            while (type_id.valid() && visited.insert(type_id).second) {
                const auto type = find_type(*design_, effective_, type_id);
                if (!type || type->vhdl == nullptr) {
                    break;
                }
                if (type->vhdl->form == vhdl::TypeForm::array) {
                    return type->vhdl->array_dimensions.size();
                }
                type_id = type->vhdl->base.type_mark.target;
            }
            return 1U;
        }();
        const auto find_source_constraint = [&](
            const std::vector<vhdl::RangeConstraint>& constraints)
            -> std::pair<std::optional<vhdl::RangeConstraint>, bool> {
            std::optional<vhdl::RangeConstraint> found;
            if (!scalar_source) {
                const auto indexes = vhdl::index_ranges(constraints);
                if (dimension < indexes.size()) {
                    found = *indexes[dimension];
                }
                // A dimension left `open` has no constraint here, so the
                // position of the others is not known (5.3.2.1).
                if (!indexes.empty() && indexes.size() != source_dimensions) {
                    return { std::nullopt, true };
                }
                return { found, false };
            }
            for (const auto& candidate : constraints) {
                if (!scalar_range_kind(candidate.kind)) {
                    continue;
                }
                if (found) {
                    return { std::nullopt, true };
                }
                found = candidate;
            }
            return { found, false };
        };
        auto source_match
            = find_source_constraint(source_subtype->constraints);
        if (source_match.second) {
            return finish(std::nullopt);
        }
        auto source_range = std::move(source_match.first);
        auto type_id = source_type_id;
        std::set<TypeId> visited;
        while (!source_range && type_id.valid()
            && visited.insert(type_id).second) {
            const auto fallback = find_type(*design_, effective_, type_id);
            if (!fallback || fallback->vhdl == nullptr) {
                break;
            }
            const auto& definition = *fallback->vhdl;
            if (definition.form == vhdl::TypeForm::array) {
                if (dimension < definition.array_dimensions.size()) {
                    source_range = definition.array_dimensions[dimension].constraint;
                }
                break;
            }
            if (scalar_source && definition.scalar_range
                && scalar_range_kind(definition.scalar_range->kind)) {
                source_range = *definition.scalar_range;
                break;
            }
            if (definition.form == vhdl::TypeForm::enumeration
                && scalar_source) {
                // An enumeration type's implicit base range follows literal
                // declaration order. Do not infer this from endpoint values.
                const auto direction = reverse_range;
                return finish(direction);
            }
            if (definition.form != vhdl::TypeForm::subtype
                && definition.form != vhdl::TypeForm::alias) {
                break;
            }
            source_match
                = find_source_constraint(definition.base.constraints);
            if (source_match.second) {
                return finish(std::nullopt);
            }
            source_range = std::move(source_match.first);
            type_id = definition.base.type_mark.target;
        }
        if (!source_range) {
            // A constant or generic of an unconstrained subtype has the
            // range of its value (5.3.2.2, 6.5.6.2).
            const auto value = effective_ != nullptr && dimension == 0U
                    && (form == vhdl::DeclarationForm::constant
                        || form == vhdl::DeclarationForm::generic_constant)
                    && std::ranges::all_of(steps, &SelectionStep::element)
                ? effective_->vhdl_constant_descending(*declaration_id, steps.size())
                : std::nullopt;
            if (value) {
                return finish(*value != reverse_range);
            }
            return finish(std::nullopt);
        }
        const auto direction = of(*source_range);
        if (!direction) {
            return finish(std::nullopt);
        }
        return finish(reverse_range
            ? std::optional<bool> { !*direction }
            : direction);
    }

    const CompiledDesign* design_;
    const SpecializedHirUnit* effective_;
    const CompiledDesignResolver& resolver_;
    const CompiledDesignResolver::VhdlRangeDirection& elaborated_;
    // The ranges being followed, by their bounds: a cycle has no direction.
    std::set<std::pair<std::uint32_t, std::uint32_t>> path_;
};

} // namespace

std::optional<vhdl::SubtypeIndication> vhdl_bound_type(
    const CompiledDesign& design, const CompiledDesignResolver& resolver,
    const SpecializedHirUnit* const effective, const DeclarationId formal,
    const bool prefer_actual_subtype)
{
    const auto declaration_type = [&](const DeclarationId id)
        -> std::optional<vhdl::SubtypeIndication> {
        const auto declaration = find_declaration(
            design, effective, id);
        if (!declaration || declaration->vhdl == nullptr) {
            return std::nullopt;
        }
        if (declaration->vhdl->subtype) {
            return declaration->vhdl->subtype;
        }
        if (declaration->vhdl->declared_type) {
            vhdl::SubtypeIndication result;
            result.type_mark.target = *declaration->vhdl->declared_type;
            result.type_mark.spelling = declaration->vhdl->name;
            return result;
        }
        return declaration->vhdl->default_type;
    };
    if (effective == nullptr) {
        return std::nullopt;
    }
    const auto* const actual
        = effective->specialization().actual_identities.find(formal);
    if (actual == nullptr) {
        return std::nullopt;
    }
    if (!prefer_actual_subtype && actual->vhdl_type) {
        return actual->vhdl_type;
    }
    if (actual->actual_declaration) {
        return declaration_type(*actual->actual_declaration);
    }
    if (actual->actual_expression) {
        const auto resolution = resolver.resolve_expression_name(*actual->actual_expression);
        if (const auto selected = resolution.unique()) {
            return declaration_type(*selected);
        }
    }
    if (prefer_actual_subtype) {
        return actual->vhdl_type;
    }
    return std::nullopt;
}

std::optional<bool> CompiledDesignResolver::vhdl_range_descending(
    const vhdl::RangeConstraint& range,
    const VhdlRangeDirection& elaborated) const
{
    return design_ == nullptr ? std::nullopt
                              : RangeDirection { *design_, effective_, *this,
                                    elaborated || boundary_fallback_ == nullptr
                                        ? elaborated
                                        : boundary_fallback_->descending }
                                    .of(range);
}

std::optional<bool> vhdl_range_descending(
    const SpecializedHirUnit& unit, const vhdl::RangeConstraint& range,
    const CompiledDesignResolver::VhdlRangeDirection& elaborated)
{
    return CompiledDesignResolver { unit }.vhdl_range_descending(range, elaborated);
}

std::optional<bool> vhdl_range_descending(
    const CompiledDesign& design, const vhdl::RangeConstraint& range)
{
    return CompiledDesignResolver { design, UnitId { } }.vhdl_range_descending(range);
}

} // namespace fsim::semantic
