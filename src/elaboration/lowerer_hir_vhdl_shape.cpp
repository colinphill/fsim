// SPDX-License-Identifier: Apache-2.0
//
// The shapes of VHDL composite values (IEEE 1076-2008 5.3.2.2, 5.3.3): the
// index range of each dimension of an array and the constraints of the
// elements and record elements below it. A shape is composed from the object
// an expression names (its declared subtype, the actual a formal or port takes
// its bounds from, an alias's object) and the selections applied to it.
#include "fsim/semantic/vhdl_standard_declaration.hpp"
#include "fsim/semantic/lookup_verify.hpp"
#include "fsim/semantic/vhdl_subtype_marks.hpp"
#include "fsim/support/vhdl_identifier.hpp"
#include "fsim/support/trace.hpp"
#include "../semantic/vhdl_index_subtype.hpp"
#include "lowerer_internal.hpp"

#include <limits>
#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <iostream>
#include <new>
#include <string_view>
#include <unordered_set>

namespace fsim::elaboration {

bool hir_vhdl_call_text_unmarked(const std::string_view text)
{
    if (semantic::lookup_verify_enabled() && text.starts_with('@')) {
        semantic::lookup_mismatch("hir_vhdl_call_text_unmarked");
    }
    return true;
}

namespace {

    using semantic::vhdl::ElementConstraint;
    using semantic::vhdl::RangeConstraint;
    using semantic::vhdl::RangeKind;

    // The hir-vhdl-shape channel records composed shapes.
    bool vhdl_shape_trace()
    {
        return support::trace_enabled(support::TraceChannel::hir_vhdl_shape);
    }

    template <typename Range>
    [[nodiscard]] RangeConstraint index_constraint(const Range& range)
    {
        RangeConstraint constraint;
        constraint.kind = RangeKind::array_index;
        constraint.left = range.left;
        constraint.right = range.right;
        constraint.descending = range.descending;
        constraint.null = range.descending ? range.left < range.right
                                           : range.left > range.right;
        return constraint;
    }

    // An alias whose subtype writes its index ranges has those, whatever the
    // aliased object's are (IEEE 1076-2008 6.6.2): a bound that only run time
    // gives leaves the range open, never the object's.
    template <typename Shape>
    void keep_written_bounds(Shape& aliased,
        const std::optional<semantic::vhdl::SubtypeIndication>& subtype)
    {
        if (subtype && std::ranges::any_of(subtype->constraints,
                [](const RangeConstraint& range) {
                    return range.kind == RangeKind::array_index;
                })) {
            std::ranges::fill(aliased.ranges, std::nullopt);
        }
    }

    // The constraints of `owner` addressed to `step` and below, with that
    // step removed.
    [[nodiscard]] std::vector<ElementConstraint> constraints_below(
        const std::vector<ElementConstraint>& owner, const std::string_view step)
    {
        std::vector<ElementConstraint> result;
        for (const auto& constraint : owner) {
            // Steps by lexical identity (IEEE 1076-2019 15.4.3, 5.3.3).
            if (constraint.path.empty()
                || !semantic::vhdl::same_element_step(
                    constraint.path.front(), step)) {
                continue;
            }
            ElementConstraint below = constraint;
            below.path.erase(below.path.begin());
            result.push_back(std::move(below));
        }
        return result;
    }

    // `shape`'s levels addressed by `path` (prefix first).
    template <typename Shape>
    void append_constraints(std::vector<ElementConstraint>& result,
        const std::vector<std::string>& path, const Shape& shape)
    {
        if (!shape.ranges.empty()
            && std::ranges::all_of(shape.ranges,
                [](const auto& range) { return range.has_value(); })) {
            ElementConstraint level;
            level.path = path;
            for (const auto& range : shape.ranges) {
                level.constraints.push_back(index_constraint(*range));
            }
            result.push_back(std::move(level));
        }
        for (const auto& constraint : shape.element_constraints) {
            ElementConstraint nested = constraint;
            nested.path.insert(nested.path.begin(), path.begin(), path.end());
            result.push_back(std::move(nested));
        }
    }

    // The shape a signal's elaborated layout records.
    template <typename Shape>
    [[nodiscard]] Shape metadata_shape(const PackedTypeMetadata& type)
    {
        using Range = typename decltype(Shape::ranges)::value_type::value_type;
        Shape result;
        if (type.vhdl_array) {
            for (const auto& dimension : type.vhdl_array->dimensions) {
                result.ranges.push_back(dimension.range
                        ? std::optional { Range { dimension.range->left,
                              dimension.range->right,
                              dimension.range->descending } }
                        : std::nullopt);
            }
            if (type.vhdl_array->element_types.size() == 1U) {
                append_constraints(result.element_constraints, { "" },
                    metadata_shape<Shape>(
                        type.vhdl_array->element_types.front()));
            }
            return result;
        }
        for (const auto& member : type.packed_members) {
            if (member.nested_types.size() == 1U) {
                append_constraints(result.element_constraints, { member.name },
                    metadata_shape<Shape>(member.nested_types.front()));
            }
        }
        return result;
    }

    // Fills what `shape` leaves open from `facts`.
    template <typename Shape>
    void complete_shape(Shape& shape, const Shape& facts)
    {
        if (shape.ranges.empty()) {
            shape.ranges = facts.ranges;
        } else if (facts.ranges.size() == shape.ranges.size()) {
            for (std::size_t dimension { }; dimension < shape.ranges.size();
                ++dimension) {
                if (!shape.ranges[dimension]) {
                    shape.ranges[dimension] = facts.ranges[dimension];
                }
            }
        }
        for (const auto& constraint : facts.element_constraints) {
            if (std::ranges::none_of(shape.element_constraints,
                    [&](const ElementConstraint& existing) {
                        return existing.path == constraint.path;
                    })) {
                shape.element_constraints.push_back(constraint);
            }
        }
    }

} // namespace

bool Lowerer::HirVhdlShape::complete() const noexcept
{
    return std::ranges::all_of(
        ranges, [](const auto& range) { return range.has_value(); });
}

bool Lowerer::HirVhdlShape::null() const noexcept
{
    return std::ranges::any_of(ranges, [](const auto& range) {
        return range
            && range->left != range->right
            && range->descending != (range->left > range->right);
    });
}

std::optional<Lowerer::HirVhdlShape> Lowerer::hir_vhdl_subtype_shape(
    const semantic::vhdl::SubtypeIndication& declared,
    const semantic::ScopeId scope) const
{
    if (specialized_hir_unit_ == nullptr) {
        return std::nullopt;
    }
    const auto subtype = hir_effective_vhdl_subtype(declared).value_or(declared);
    // The number of index ranges: the array type's dimensions, one for a
    // predefined vector (IEEE 1076-2008 16.3), none for a scalar or record.
    const auto chain = hir_vhdl_subtype_chain(subtype, scope);
    const semantic::vhdl::TypeDefinition* array { };
    if (chain.definition != nullptr
        && chain.definition->form == semantic::vhdl::TypeForm::array) {
        array = chain.definition;
    } else if (subtype.type_mark.target.valid()) {
        const auto* base = semantic::vhdl_base_type_definition(
            *specialized_hir_unit_, subtype.type_mark.target);
        if (base != nullptr && base->form == semantic::vhdl::TypeForm::array) {
            array = base;
        }
    }
    const auto constrained = std::ranges::count_if(subtype.constraints,
        [](const RangeConstraint& range) {
            return range.kind == RangeKind::array_index;
        });
    // Every predefined array type is one-dimensional, including NUMERIC_STD's
    // SIGNED and UNSIGNED, which are known by their names rather than by a
    // retained type record (IEEE 1076-2008 16.8.5.1).
    const bool predefined_vector = array == nullptr
        && (chain.builtin != semantic::vhdl::BuiltinTypeIdentity::none
            || subtype.builtin_type
                != semantic::vhdl::BuiltinTypeIdentity::none
            || hir_vhdl_array_type_family(subtype).has_value());
    std::size_t dimensions = array != nullptr ? array->array_dimensions.size()
        : predefined_vector
            && constrained <= 1
        ? 1U
        : static_cast<std::size_t>(constrained);
    dimensions = std::max(dimensions, static_cast<std::size_t>(constrained));
    HirVhdlShape result;
    result.ranges.resize(dimensions);
    std::size_t dimension { };
    for (const auto& constraint : subtype.constraints) {
        if (constraint.kind != RangeKind::array_index) {
            continue;
        }
        if (dimension >= dimensions) {
            break;
        }
        if (const auto range = hir_vhdl_concrete_range(constraint)) {
            result.ranges[dimension]
                = HirPackedRange { *range->left, *range->right,
                      range->descending };
        }
        ++dimension;
    }
    if (array != nullptr) {
        for (std::size_t index { };
            index < dimensions && index < array->array_dimensions.size();
            ++index) {
            const auto& declared_dimension = array->array_dimensions[index];
            if (result.ranges[index] || !declared_dimension.constraint) {
                continue;
            }
            if (const auto range = hir_vhdl_concrete_range(
                    *declared_dimension.constraint)) {
                result.ranges[index] = HirPackedRange { *range->left,
                    *range->right, range->descending };
            }
        }
    }
    for (const auto& constraint : subtype.element_constraints) {
        ElementConstraint folded;
        folded.path = constraint.path;
        bool static_bounds = !constraint.constraints.empty();
        for (const auto& range : constraint.constraints) {
            if (range.kind != RangeKind::array_index) {
                folded.constraints.push_back(range);
                continue;
            }
            const auto concrete = hir_vhdl_concrete_range(range);
            if (!concrete) {
                static_bounds = false;
                break;
            }
            folded.constraints.push_back(*concrete);
        }
        if (static_bounds) {
            result.element_constraints.push_back(std::move(folded));
        }
    }
    // The constraints the element subtypes of the type declare apply
    // below the object's own (IEEE 1076-2008 5.3.2.2, 5.3.3).
    // A type whose element subtypes lead back to it stops here.
    const auto type_key = declared.type_mark.target.valid()
        ? declared.type_mark.target.value()
        : std::numeric_limits<std::uint32_t>::max();
    if (type_key != std::numeric_limits<std::uint32_t>::max()
        && !hir_vhdl_subtype_shape_active_.enter(type_key)) {
        return result;
    }
    struct TypeLeave {
        support::ActiveSet<std::uint32_t>& set;
        bool entered;
        ~TypeLeave()
        {
            if (entered) {
                set.leave();
            }
        }
    } type_leave { hir_vhdl_subtype_shape_active_,
        type_key != std::numeric_limits<std::uint32_t>::max() };
    std::vector<ElementConstraint> declared_below;
    const auto append_element = [&](const std::string& step,
                                    const semantic::vhdl::SubtypeIndication&
                                        element) {
        if (const auto shape = hir_vhdl_subtype_shape(element, scope)) {
            append_constraints(declared_below, { step }, *shape);
        }
    };
    if (array != nullptr && array->element_subtype) {
        append_element(std::string { }, *array->element_subtype);
    } else if (chain.definition != nullptr
        && chain.definition->form == semantic::vhdl::TypeForm::record) {
        for (const auto& element : chain.definition->record_elements) {
            append_element(std::string {
                               semantic::vhdl::record_element_identifier(element) },
                element.subtype);
        }
    }
    for (auto& constraint : declared_below) {
        // An object's constraint of a level overrides the declared one.
        if (std::ranges::none_of(result.element_constraints,
                [&](const ElementConstraint& existing) {
                    return existing.path == constraint.path;
                })) {
            result.element_constraints.push_back(std::move(constraint));
        }
    }
    return result;
}

void Lowerer::apply_hir_vhdl_shape(semantic::vhdl::SubtypeIndication& subtype,
    const HirVhdlShape& shape, const semantic::ScopeId scope) const
{
    // Levels the subtype already constrains keep their constraints.
    const auto declared = hir_vhdl_subtype_shape(subtype, scope);
    const auto declared_level = [&](const std::vector<std::string>& path) {
        return declared
            && std::ranges::any_of(declared->element_constraints,
                [&](const ElementConstraint& candidate) {
                    return candidate.path == path;
                });
    };
    std::size_t dimension { };
    bool changed { };
    for (auto& constraint : subtype.constraints) {
        if (constraint.kind != RangeKind::array_index) {
            continue;
        }
        if (dimension < shape.ranges.size() && shape.ranges[dimension]
            && (!constraint.left || !constraint.right)) {
            const auto range = index_constraint(*shape.ranges[dimension]);
            constraint.left = range.left;
            constraint.right = range.right;
            constraint.descending = range.descending;
            constraint.null = range.null;
            constraint.direction_from_bounds = false;
            changed = true;
        }
        ++dimension;
    }
    if (dimension == 0U && !shape.ranges.empty() && shape.complete()) {
        for (const auto& range : shape.ranges) {
            subtype.constraints.push_back(index_constraint(*range));
        }
        subtype.unconstrained = false;
        changed = true;
    }
    for (const auto& constraint : shape.element_constraints) {
        auto existing = std::ranges::find_if(subtype.element_constraints,
            [&](const ElementConstraint& candidate) {
                return candidate.path == constraint.path;
            });
        if (existing == subtype.element_constraints.end()) {
            if (declared_level(constraint.path)) {
                continue;
            }
            subtype.element_constraints.push_back(constraint);
            changed = true;
        } else if (std::ranges::any_of(existing->constraints,
                       [](const RangeConstraint& range) {
                           return range.kind == RangeKind::array_index
                               && (!range.left || !range.right);
                       })) {
            *existing = constraint;
            changed = true;
        }
    }
    if (changed) {
        subtype.executable_width.reset();
        if (auto effective = hir_effective_vhdl_subtype(subtype)) {
            subtype = std::move(*effective);
        }
    }
}

std::optional<semantic::vhdl::SubtypeIndication>
Lowerer::hir_vhdl_external_subtype(
    const semantic::ExpressionId expression_id) const
{
    const auto expression = specialized_hir_unit_ != nullptr
        ? specialized_hir_unit_->find_expression(expression_id)
        : std::nullopt;
    if (!expression || expression->vhdl == nullptr
        || expression->vhdl->kind != semantic::vhdl::ExpressionKind::call
        || expression->vhdl->marker != support::ExpressionMarker::vhdl_external
        || expression->vhdl->operands.size() != 2U) {
        return std::nullopt;
    }
    const auto subtype_expression = specialized_hir_unit_->find_expression(
        expression->vhdl->operands.back());
    if (!subtype_expression || subtype_expression->vhdl == nullptr
        || subtype_expression->vhdl->marker
            != support::ExpressionMarker::vhdl_subtype) {
        return std::nullopt;
    }
    // The type mark analysis resolved for the subtype indication (8.7).
    if (!subtype_expression->vhdl->qualified_type_mark) {
        return std::nullopt;
    }
    const auto& mark = *subtype_expression->vhdl->qualified_type_mark;
    semantic::vhdl::SubtypeIndication declared;
    declared.type_mark.spelling = mark.spelling;
    declared.written_type_mark = mark;
    if (mark.selected) {
        if (const auto declaration
            = specialized_hir_unit_->find_declaration(*mark.selected);
            declaration && declaration->vhdl != nullptr
            && declaration->vhdl->declared_type) {
            declared.type_mark.target = *declaration->vhdl->declared_type;
        }
    }
    auto subtype = hir_effective_vhdl_subtype(declared);
    const auto signal = hir_vhdl_external_signal_lookup(expression_id);
    if (!subtype || !signal) {
        return subtype;
    }
    // The constraint written in the external name has the bounds of the
    // object denoted, which its elaborated layout records.
    const auto& info = design_.signal_info_[*signal];
    PackedTypeMetadata layout;
    layout.vhdl_array = info.vhdl_array;
    layout.packed_members = info.packed_members;
    auto shape = metadata_shape<HirVhdlShape>(layout);
    if (!info.vhdl_array && info.packed_members.empty() && info.packed_range
        && hir_vhdl_array_type_family(*subtype)) {
        shape.ranges.push_back(HirPackedRange { info.packed_range->left,
            info.packed_range->right, info.packed_range->descending });
    }
    apply_hir_vhdl_shape(*subtype, shape, expression->vhdl->scope);
    return subtype;
}

std::optional<semantic::vhdl::SubtypeIndication>
Lowerer::hir_vhdl_return_identifier_context(
    const semantic::ExpressionId value,
    const semantic::vhdl::SubtypeIndication& target) const
{
    if (specialized_hir_unit_ == nullptr) {
        return std::nullopt;
    }
    const auto callee = hir_referenced_declaration(value);
    const auto function = callee
        ? specialized_hir_unit_->find_declaration(*callee)
        : std::nullopt;
    if (!function || function->vhdl == nullptr
        || function->vhdl->form != semantic::vhdl::DeclarationForm::function
        || !function->vhdl->callable
        || !function->vhdl->callable->return_identifier) {
        return std::nullopt;
    }
    auto effective = hir_effective_vhdl_subtype(target);
    if (!effective || effective->unconstrained
        || !effective->executable_width) {
        return std::nullopt;
    }
    return effective;
}

bool Lowerer::hir_vhdl_contextual_result_local(
    const semantic::DeclarationId declaration_id) const
{
    if (!active_hir_callable_
        || *active_hir_callable_ >= hir_callable_frames_.size()
        || specialized_hir_unit_ == nullptr) {
        return false;
    }
    const auto declaration
        = specialized_hir_unit_->find_declaration(declaration_id);
    const auto callable = specialized_hir_unit_->find_declaration(
        hir_callable_frames_[*active_hir_callable_].declaration);
    if (!declaration || declaration->vhdl == nullptr
        || !declaration->vhdl->subtype || !callable
        || callable->vhdl == nullptr || !callable->vhdl->callable
        || !callable->vhdl->callable->return_identifier) {
        return false;
    }
    const auto return_identifier = *callable->vhdl->callable->return_identifier;
    const auto result_declaration
        = specialized_hir_unit_->find_declaration(return_identifier);
    if (result_declaration && result_declaration->vhdl != nullptr
        && simple_name_of(declaration->vhdl->subtype->type_mark.spelling)
            == result_declaration->vhdl->name) {
        return true;
    }
    auto type_id = declaration->vhdl->subtype->type_mark.target;
    std::unordered_set<std::uint32_t> visited;
    while (type_id.valid() && visited.insert(type_id.value()).second) {
        const auto type = specialized_hir_unit_->find_type(type_id);
        if (!type || type->vhdl == nullptr) {
            return false;
        }
        if (type->vhdl->declaration == return_identifier) {
            return true;
        }
        type_id = type->vhdl->base.type_mark.target;
    }
    return false;
}

std::optional<Lowerer::HirVhdlShape> Lowerer::hir_vhdl_object_facts(
    const semantic::DeclarationId declaration,
    const std::size_t dimensions) const
{
    HirVhdlShape object;
    // An object of the return identifier's subtype has the call's result
    // subtype, record element constraints included (IEEE 1076-2019 4.2.1).
    if (hir_vhdl_contextual_result_local(declaration)) {
        const auto& result_subtype
            = hir_callable_frames_[*active_hir_callable_].vhdl_result_subtype;
        if (result_subtype && !result_subtype->element_constraints.empty()) {
            object.element_constraints = result_subtype->element_constraints;
            return object;
        }
    }
    // A formal of the running subprogram takes its bounds from its actual
    // (IEEE 1076-2008 4.2.2.2).
    bool formal { };
    for (std::size_t dimension { }; dimension < dimensions; ++dimension) {
        const auto range
            = hir_vhdl_callable_formal_range(declaration, dimension);
        if (!range) {
            break;
        }
        formal = true;
        object.ranges.resize(dimensions);
        object.ranges[dimension] = *range;
    }
    if (const auto* constraints
        = hir_vhdl_callable_formal_element_constraints(declaration)) {
        formal = true;
        object.element_constraints = *constraints;
    }
    // A formal of a call a shape proof reads, or of a body lowered in its
    // call's derived parameter unit, has its actual's subtype in its own
    // declaration there (IEEE 1076-2008 4.2.2.2; K4 B3), which
    // hir_vhdl_object_shape reads before these facts.

    // An object alias whose subtype indication leaves index ranges or
    // element bounds open takes them from the aliased object
    // (IEEE 1076-2008 6.6.2).
    if (!formal) {
        if (const auto aliased = hir_vhdl_alias_object(declaration)) {
            // An aliased formal's shape is its declaration's in the derived
            // parameter unit (K4 B3); an aliased generic constant's is its
            // actual's (below, through hir_vhdl_object_shape).
            if (auto shape
                = hir_vhdl_object_shape(*aliased, hir_process_scope_)) {
                const auto alias = specialized_hir_unit_->find_declaration(declaration);
                if (alias && alias->vhdl != nullptr && alias->vhdl->subtype) {
                    keep_written_bounds(*shape, hir_effective_vhdl_subtype(
                        *alias->vhdl->subtype));
                }
                return shape;
            }
        }
    }
    if (!formal) {
        // A signal or port: the layout elaboration gave its occurrence
        // (IEEE 1076-2008 6.5.6.3, 14.4.2.5).
        const auto binding
            = hir_runtime_binding(declaration, hir_process_scope_, false);
        if (binding && binding->signal && !binding->signal_selection
            && hir_signal_info_id(*binding->signal) < design_.signal_info_.size()) {
            const auto& info = design_.signal_info_[hir_signal_info_id(*binding->signal)];
            PackedTypeMetadata layout;
            layout.vhdl_array = info.vhdl_array;
            layout.packed_members = info.packed_members;
            object = metadata_shape<HirVhdlShape>(layout);
            // An UNSIGNED or SIGNED signal is a native one-bit vector: its
            // index range is stored as the packed one, with no array metadata.
            const auto declared = specialized_hir_unit_->find_declaration(declaration);
            if (dimensions == 1U && object.ranges.empty() && !info.vhdl_array
                && info.packed_members.empty() && info.packed_range
                && info.packed_range->width() == info.width && declared
                && declared->vhdl != nullptr && declared->vhdl->subtype
                && hir_effective_vhdl_subtype(*declared->vhdl->subtype)
                       .value_or(*declared->vhdl->subtype).unconstrained) {
                object.ranges.push_back(HirPackedRange { info.packed_range->left,
                    info.packed_range->right, info.packed_range->descending });
            }
        }
    }
    // An object of O'SUBTYPE where O is of a formal generic type: in the
    // 4.4 / 4.9 copy the actual's subtype leaves index ranges open, which
    // are O's (IEEE 1076-2019 16.2.2: O'SUBTYPE is fully constrained). O is
    // the copy's object analysis recorded (object_subtype_prefix).
    if (!formal && (!object.complete() || object.ranges.empty())) {
        const auto declared = specialized_hir_unit_ != nullptr
            ? specialized_hir_unit_->find_declaration(declaration)
            : std::nullopt;
        const auto* prefix = declared && declared->vhdl != nullptr
                && declared->vhdl->subtype
                && declared->vhdl->subtype->object_subtype_prefix
            ? &*declared->vhdl->subtype->object_subtype_prefix
            : nullptr;
        if (prefix != nullptr && prefix->selected
            && *prefix->selected != declaration) {
            if (auto shape
                = hir_vhdl_object_shape(*prefix->selected, hir_process_scope_);
                shape && shape->complete()
                && shape->ranges.size() == dimensions) {
                if (object.ranges.empty()) {
                    object = std::move(*shape);
                } else {
                    complete_shape(object, *shape);
                }
                return object;
            }
        }
    }
    // A constant whose subtype leaves index ranges open takes them from its
    // initial value (IEEE 1076-2008 6.4.2.2), as do signals and variables
    // in VHDL-2019 (6.4.2.3, 6.4.2.4).
    if (!formal
        && (!object.complete() || object.ranges.empty()
            || object.element_constraints.empty())) {
        const auto declared = specialized_hir_unit_ != nullptr
            ? specialized_hir_unit_->find_declaration(declaration)
            : std::nullopt;
        using Form = semantic::vhdl::DeclarationForm;
        // A generic constant without an actual has its default (6.5.6.2).
        const bool defaulted_generic = declared && declared->vhdl != nullptr
            && declared->vhdl->form == Form::generic_constant
            && declared->vhdl->initializer
            && hir_constant_initializer(declaration) == declared->vhdl->initializer;
        // (A deferred constant's value is in the package body, 4.8.)
        const auto initializer = !declared || declared->vhdl == nullptr
            ? std::nullopt
            : declared->vhdl->initializer || declared->vhdl->form != Form::constant
            ? declared->vhdl->initializer
            : hir_constant_initializer(declaration);
        if (declared && declared->vhdl != nullptr
            && (declared->vhdl->form == Form::constant || defaulted_generic
                || (vhdl_standard_ >= frontend::VhdlStandard::Vhdl2019
                    && (declared->vhdl->form == Form::signal
                        || declared->vhdl->form == Form::variable)))
            && initializer && declared->vhdl->subtype) {
            const auto subtype_shape = hir_vhdl_subtype_shape(
                *declared->vhdl->subtype, declared->vhdl->scope);
            // Bounded index ranges over an element of open bounds
            // (`t_slv_array(0 to 3)` of std_logic_vector) leave the width
            // to the initial value too.
            const bool open_element = subtype_shape
                && subtype_shape->complete() && !subtype_shape->ranges.empty()
                && subtype_shape->element_constraints.empty()
                && object.element_constraints.empty()
                && !vhdl_subtype_width(*declared->vhdl->subtype);
            // A record subtype that leaves element bounds open takes them
            // from the initial value too (IEEE 1076-2019 6.4.2.2).
            const auto effective = hir_effective_vhdl_subtype(
                *declared->vhdl->subtype);
            const bool open_record = effective
                && hir_vhdl_partially_constrained_record(*effective);
            if (!subtype_shape || !subtype_shape->complete() || open_element
                || open_record) {
                auto initial = hir_vhdl_shape(*initializer);
                // A constant's value that elaboration computes has its index
                // range, also where the function that returns it leaves its
                // result's bounds to run time.
                if ((declared->vhdl->form == Form::constant || defaulted_generic)
                    && initial && initial->ranges.size() == 1U
                    && !initial->ranges.front()) {
                    const auto value = specialized_hir_unit_
                        ->evaluate_vhdl_constant_expression(*initializer);
                    const auto* const packed = value ? std::get_if<
                        semantic::SpecializedHirVhdlPackedValue>(&*value) : nullptr;
                    if (packed != nullptr && !packed->bits.empty()
                        && semantic::vhdl_range::bounds_hold(packed->left_bound,
                            packed->right_bound, packed->bits.size())) {
                        initial->ranges.front() = HirPackedRange { packed->left_bound,
                            packed->right_bound, packed->descending };
                    }
                }
                // A literal or aggregate has the declared subtype as its
                // context (9.3.2, 9.3.3.3).
                if (!initial || !initial->complete()) {
                    initial = hir_vhdl_contextual_shape(*initializer,
                        *declared->vhdl->subtype, declared->vhdl->scope);
                }
                // A record value's shape is its element constraints,
                // whatever the rank of the member being shaped.
                if (initial && initial->complete()
                    && (initial->ranges.size() == dimensions
                        || (open_record && initial->ranges.empty()
                            && !initial->element_constraints.empty()))) {
                    if (object.ranges.empty()) {
                        object = std::move(*initial);
                    } else {
                        complete_shape(object, *initial);
                    }
                }
            }
        }
    }
    return object;
}

std::optional<Lowerer::HirVhdlShape> Lowerer::hir_vhdl_object_shape(
    const semantic::DeclarationId declaration_id,
    const semantic::ScopeId scope) const
{
    const auto declaration = specialized_hir_unit_ != nullptr
        ? specialized_hir_unit_->find_declaration(declaration_id)
        : std::nullopt;
    if (!declaration || declaration->vhdl == nullptr
        || !declaration->vhdl->subtype) {
        return std::nullopt;
    }
    auto result = hir_vhdl_subtype_shape(*declaration->vhdl->subtype, scope);
    const auto facts = hir_vhdl_object_facts(
        declaration_id, result ? result->ranges.size() : 1U);
    if (!result) {
        return facts;
    }
    if (facts) {
        complete_shape(*result, *facts);
    }
    return result;
}

// `T'(x)` whose type mark T denotes an array type or subtype with no index
// or element constraint: every value of T's type belongs to it, so the value
// is x's, with x's index ranges (IEEE 1076-2008 9.3.5). An aggregate or a
// literal operand takes T as its context instead (9.3.2, 9.3.3).
// With `range_only`, also the operand that gives an array value only its index
// range: of a conversion that keeps the elements as they are held (9.3.6), of
// a predefined logical or shift operator (9.2.2, 9.2.4); one step at a time.
std::optional<semantic::ExpressionId>
Lowerer::hir_vhdl_qualified_operand_value(
    const semantic::ExpressionId expression_id, const bool range_only) const
{
    if (specialized_hir_unit_ == nullptr) {
        return std::nullopt;
    }
    const auto expression = specialized_hir_unit_->find_expression(
        expression_id);
    if (range_only && expression && expression->vhdl != nullptr) {
        const auto& operands = expression->vhdl->operands;
        if (const auto conversion = hir_vhdl_shaped_conversion(expression_id, true)) {
            return conversion->first;
        }
        if (const auto applied = semantic::vhdl::applied_operator(*expression->vhdl);
            applied.application == semantic::vhdl::OperatorApplication::predefined) {
            const auto symbol = semantic::vhdl::operator_of_predefined(
                applied.operation, operands.size());
            // (A shift's is evaluated once more for its range.)
            if (support::is_shift(symbol) && !hir_vhdl_calls_user_function(operands.front())) {
                return operands.front();
            }
            // The left operand, or the only one that is an array.
            if (support::is_logical(symbol) || symbol == support::VhdlOperator::not_) {
                return hir_vhdl_static_array_operand(operands.front())
                    ? operands.front() : operands.back();
            }
        }
    }
    if (!expression || expression->vhdl == nullptr
        || expression->vhdl->kind != semantic::vhdl::ExpressionKind::call
        || expression->vhdl->marker
            != support::ExpressionMarker::vhdl_qualified
        || expression->vhdl->operands.size() != 1U) {
        return std::nullopt;
    }
    const auto operand_id = expression->vhdl->operands.front();
    const auto operand = specialized_hir_unit_->find_expression(operand_id);
    if (!operand || operand->vhdl == nullptr
        || operand->vhdl->kind == semantic::vhdl::ExpressionKind::aggregate
        || operand->vhdl->kind
            == semantic::vhdl::ExpressionKind::string_literal) {
        return std::nullopt;
    }
    const auto root = hir_vhdl_composite_root_type(expression_id);
    const auto subtype = hir_vhdl_expression_subtype(expression_id);
    const auto effective = subtype ? hir_effective_vhdl_subtype(*subtype)
                                   : std::nullopt;
    // STD.STANDARD's array types (BIT_VECTOR, STRING, ...) have no root
    // type here (audit r38 N3 / O2: `subtype T is bit_vector`,
    // `T'(v8(k to 4))` then had a guessed width of one element).
    const bool standard_array = !root && effective
        && hir_vhdl_standard_array_builtin_type(*effective, expression->vhdl->scope,
               hir_resolver())
            != semantic::vhdl::BuiltinTypeIdentity::none;
    if (!standard_array
        && (!root || root->first != semantic::vhdl::TypeForm::array)) {
        return std::nullopt;
    }
    if (!effective || !effective->unconstrained
        || !effective->constraints.empty()
        || !effective->element_constraints.empty()) {
        return std::nullopt;
    }
    // (Its operand may be another one.)
    return hir_vhdl_qualified_operand_value(operand_id).value_or(operand_id);
}

bool Lowerer::hir_vhdl_null_value(
    const semantic::ExpressionId expression_id) const
{
    const auto value = specialized_hir_unit_ != nullptr
        ? specialized_hir_unit_->find_expression(expression_id)
        : std::nullopt;
    if (!value || value->vhdl == nullptr) {
        return false;
    }
    // A null string literal by its value, however it is written ("", %%,
    // X"", 15.7, 15.8), never by its spelling (NGF 64).
    if (value->vhdl->kind == semantic::vhdl::ExpressionKind::string_literal) {
        return value->vhdl->decoded_string && value->vhdl->decoded_string->empty();
    }
    // A qualified expression's value is its operand's (IEEE 1076-2008
    // 9.3.5): `std_logic_vector'("")` is null when its operand is.
    if (value->vhdl->kind == semantic::vhdl::ExpressionKind::call
        && value->vhdl->marker == support::ExpressionMarker::vhdl_qualified
        && value->vhdl->operands.size() == 1U
        && hir_vhdl_null_value(value->vhdl->operands.front())) {
        return true;
    }
    // So has an array type conversion the elements of its operand (9.3.6):
    // `std_logic_vector(v)` of a null v.
    if (value->vhdl->kind == semantic::vhdl::ExpressionKind::call
        && value->vhdl->interpretation == semantic::vhdl::Interpretation::conversion
        && value->vhdl->operands.size() == 1U
        && hir_vhdl_null_value(value->vhdl->operands.front())) {
        return true;
    }
    // An aggregate whose named choices are all static null ranges has no
    // elements (IEEE 1076-2008 9.3.3.3).
    if (value->vhdl->kind == semantic::vhdl::ExpressionKind::aggregate
        && !value->vhdl->associations.empty()
        && std::ranges::all_of(value->vhdl->associations,
            [&](const semantic::vhdl::AggregateAssociation& association) {
                return !association.positional()
                    && !association.choices.empty()
                    && std::ranges::all_of(association.choices,
                        [&](const semantic::ExpressionId choice_id) {
                            const auto choice
                                = specialized_hir_unit_->find_expression(
                                    choice_id);
                            if (!choice || choice->vhdl == nullptr
                                || choice->vhdl->kind
                                    != semantic::vhdl::ExpressionKind::binary
                                || choice->vhdl->operands.size() != 2U
                                || (choice->vhdl->range_direction == semantic::vhdl::WrittenRangeDirection::none)) {
                                return false;
                            }
                            const auto left = hir_constant_integer(
                                choice->vhdl->operands[0]);
                            const auto right = hir_constant_integer(
                                choice->vhdl->operands[1]);
                            return left && right
                                && (choice->vhdl->range_direction
                                            == semantic::vhdl::WrittenRangeDirection::to
                                        ? *left > *right
                                        : *left < *right);
                        });
            })) {
        return true;
    }
    // A predefined concatenation is a null array only when both operands
    // are null arrays (IEEE 1076-2008 9.2.5); an element operand makes it
    // non-null. Asking the operands, not the whole shape, keeps a long `&`
    // chain from recomputing each operand's subtree at every level.
    if (const auto applied = semantic::vhdl::applied_operator(*value->vhdl);
        value->vhdl->kind == semantic::vhdl::ExpressionKind::binary
        && value->vhdl->operands.size() == 2U
        && applied.application
            == semantic::vhdl::OperatorApplication::predefined
        && applied.operation
            == semantic::vhdl::PredefinedOperation::concatenate) {
        return hir_vhdl_null_value(value->vhdl->operands.front())
            && hir_vhdl_null_value(value->vhdl->operands.back());
    }
    const auto shape = hir_vhdl_shape(expression_id);
    return shape && shape->null();
}

std::optional<semantic::vhdl::SubtypeIndication>
Lowerer::hir_vhdl_concatenation_operand_subtype(
    const semantic::ExpressionId operand) const
{
    if (auto subtype = hir_vhdl_expression_subtype(operand)) {
        return subtype;
    }
    // `a & b & c` of a declared array type: the inner concatenation has the
    // type its own operands give it (9.2.5).
    const auto inner = specialized_hir_unit_->find_expression(operand);
    const bool concatenation = inner && inner->vhdl != nullptr
        && ((inner->vhdl->kind == semantic::vhdl::ExpressionKind::concatenation
                && inner->vhdl->operands.size() >= 2U)
            || (inner->vhdl->kind == semantic::vhdl::ExpressionKind::binary
                && inner->vhdl->operator_symbol == support::VhdlOperator::concat
                && inner->vhdl->operands.size() == 2U));
    return concatenation ? hir_vhdl_concatenation_subtype(operand) : std::nullopt;
}

std::optional<semantic::vhdl::SubtypeIndication>
Lowerer::hir_vhdl_concatenation_subtype(
    const semantic::ExpressionId expression_id) const
{
    const auto expression = specialized_hir_unit_ != nullptr
        ? specialized_hir_unit_->find_expression(expression_id)
        : std::nullopt;
    if (!expression || expression->vhdl == nullptr) {
        return std::nullopt;
    }
    const auto& source = *expression->vhdl;
    // A user-declared "&" has its own result subtype.
    if (source.referenced_name && source.referenced_name->selected) {
        return std::nullopt;
    }
    // The array operands share the result's base type; an element operand
    // has the element type (IEEE 1076-2008 9.2.5).
    struct ArrayOperand {
        semantic::vhdl::SubtypeIndication subtype;
        semantic::TypeId root;
        semantic::TypeId element_root;
    };
    std::vector<ArrayOperand> operands;
    // A string literal or aggregate takes its type from this context
    // (IEEE 1076-2008 9.3.2, 9.3.3.1); only the other operands fix it.
    const auto context_typed = [&](const semantic::ExpressionId operand) {
        const auto value = specialized_hir_unit_->find_expression(operand);
        return value && value->vhdl != nullptr
            && (value->vhdl->kind
                    == semantic::vhdl::ExpressionKind::string_literal
                || value->vhdl->kind
                    == semantic::vhdl::ExpressionKind::aggregate);
    };
    const bool typed_operand = std::ranges::any_of(source.operands,
        [&](const semantic::ExpressionId operand) {
            return !context_typed(operand);
        });
    for (const auto operand : source.operands) {
        if (typed_operand && context_typed(operand)) {
            continue;
        }
        const auto subtype = hir_vhdl_concatenation_operand_subtype(operand);
        if (!subtype || !subtype->type_mark.target.valid()) {
            continue;
        }
        const auto operand_root = semantic::vhdl_root_type(
            *specialized_hir_unit_, subtype->type_mark.target);
        const auto definition = operand_root.valid()
            ? specialized_hir_unit_->find_type(operand_root)
            : std::nullopt;
        // (A scalar or record operand is an element.)
        if (!definition || definition->vhdl == nullptr
            || definition->vhdl->form != semantic::vhdl::TypeForm::array) {
            continue;
        }
        const auto element_root = definition->vhdl->element_subtype
                && definition->vhdl->element_subtype->type_mark.target.valid()
            ? semantic::vhdl_root_type(*specialized_hir_unit_,
                  definition->vhdl->element_subtype->type_mark.target)
            : semantic::TypeId { };
        operands.push_back({ *subtype, operand_root, element_root });
    }
    // The result's type is the one every array-typed operand either has or
    // is an element of; an array of arrays takes element operands that are
    // arrays themselves (`rows & x"00"`).
    std::optional<semantic::vhdl::SubtypeIndication> array;
    semantic::TypeId root;
    for (const auto& candidate : operands) {
        const bool fits = std::ranges::all_of(operands,
            [&](const ArrayOperand& operand) {
                return operand.root == candidate.root
                    || (candidate.element_root.valid()
                        && operand.root == candidate.element_root);
            });
        if (!fits) {
            continue;
        }
        if (array && root != candidate.root) {
            return std::nullopt;
        }
        if (!array) {
            array = candidate.subtype;
            root = candidate.root;
        }
    }
    if (!array) {
        // Only element operands (`5 & 6`): the array type typing gave the
        // concatenation (9.2.5), whose element type each operand has.
        if (!operands.empty() || source.operands.size() < 2U) {
            return std::nullopt;
        }
        using IdentityKind = semantic::vhdl::TypeIdentity::Kind;
        if (source.type.kind == IdentityKind::standard
            && semantic::vhdl::standard_array_element(source.type.standard)
                != support::StandardDeclaration::none) {
            auto standard
                = semantic::vhdl::standard_subtype(source.type.standard);
            standard.unconstrained = true;
            return standard;
        }
        const auto own_root = source.type.kind == IdentityKind::declared
            ? semantic::vhdl_root_type(
                  *specialized_hir_unit_, source.type.declared)
            : semantic::TypeId { };
        const auto own = own_root.valid()
            ? specialized_hir_unit_->find_type(own_root)
            : std::nullopt;
        if (!own || own->vhdl == nullptr
            || own->vhdl->form != semantic::vhdl::TypeForm::array
            || own->vhdl->array_dimensions.size() != 1U) {
            return std::nullopt;
        }
        array.emplace();
        root = own_root;
    }
    array->type_mark.target = root;
    array->type_mark.spelling.clear();
    // The copied operand's written mark denotes the operand's own subtype,
    // not the root type this indication now names.
    array->written_type_mark.reset();
    if (const auto type = specialized_hir_unit_->find_type(root);
        type && type->vhdl != nullptr) {
        if (const auto declaration = specialized_hir_unit_->find_declaration(
                type->vhdl->declaration);
            declaration && declaration->vhdl != nullptr) {
            array->type_mark.spelling = declaration->vhdl->name;
            semantic::vhdl::set_declared_mark(*array, type->vhdl->declaration);
        }
    }
    std::erase_if(array->constraints, [](const RangeConstraint& range) {
        return range.kind == RangeKind::array_index;
    });
    array->unconstrained = true;
    array->executable_width.reset();
    return array;
}

// A shape depends on what the expression's subtype does and on the unrolled
// loops around it; it is kept like the subtype (see
// hir_vhdl_expression_subtype).
std::optional<Lowerer::HirVhdlShape> Lowerer::hir_vhdl_shape(
    const semantic::ExpressionId expression_id) const
{
    if (specialized_hir_unit_ == nullptr) {
        return std::nullopt;
    }
    // An expression whose shape depends on itself has none.
    if (!hir_vhdl_shape_active_.enter(expression_id.value())) {
        return std::nullopt;
    }
    const support::ActiveSet<std::uint32_t>::Entry shape_entry {
        hir_vhdl_shape_active_ };
    auto key = hir_vhdl_query_key(expression_id, hir_process_scope_);
    if (key) {
        if (const auto found = hir_vhdl_shape_cache_.find(*key);
            found != hir_vhdl_shape_cache_.end()) {
            return found->second;
        }
    }
    const auto fallback_calls = hir_boundary_fallback_calls_;
    auto result = compute_hir_vhdl_shape(expression_id);
    constexpr std::size_t maximum_entries { 1U << 17U };
    if (key && result && hir_boundary_fallback_calls_ == fallback_calls
        && hir_vhdl_shape_cache_.size() < maximum_entries
        && hir_vhdl_expression_subtype_cacheable()) {
        try {
            hir_vhdl_shape_cache_.emplace(std::move(*key), *result);
        } catch (const std::bad_alloc&) {
        }
    }
    return result;
}

std::optional<Lowerer::HirVhdlShape> Lowerer::compute_hir_vhdl_shape(
    const semantic::ExpressionId expression_id) const
{
    const auto expression = specialized_hir_unit_->find_expression(
        expression_id);
    if (!expression || expression->vhdl == nullptr) {
        return std::nullopt;
    }
    const auto& source = *expression->vhdl;
    const auto scope = source.scope;
    using Kind = semantic::vhdl::ExpressionKind;

    // The text a mirror's method returns has its length from run time; the
    // mirror its name begins with gives it no index range (16.12).
    if (is_hir_vhdl_reflection_string_expression(expression_id)) {
        HirVhdlShape text;
        text.ranges.resize(1U);
        return text;
    }

    // What the expression's subtype declares.
    std::optional<HirVhdlShape> result;
    const auto declared_subtype = hir_vhdl_expression_subtype(expression_id);
    if (declared_subtype) {
        result = hir_vhdl_subtype_shape(*declared_subtype, scope);
    }
    // What the object and the selections from it supply.
    std::optional<HirVhdlShape> facts;
    const bool concatenation
        = (source.kind == Kind::concatenation && source.operands.size() >= 2U)
        || (source.kind == Kind::binary
            && source.operator_symbol == support::VhdlOperator::concat
            && source.operands.size() == 2U);
    // A function call, with or without actuals, has its result's shape
    // (IEEE 1076-2008 10.13).
    // An attribute name (16.2) is no function call: typing's record
    // (predefined attribute, attribute interpretation), never a `'` in the
    // call's text (NGF 64).
    const bool attribute_call = source.predefined_attribute
        || source.interpretation == semantic::vhdl::Interpretation::attribute;
    if (semantic::lookup_verify_enabled() && source.kind == Kind::call
        && source.text.find('\'') != std::string::npos && !attribute_call
        && source.marker != support::ExpressionMarker::vhdl_qualified) {
        semantic::lookup_mismatch("hir_vhdl_shape function_call attribute text");
    }
    const bool function_call
        = (source.kind == Kind::call
              && source.marker == support::ExpressionMarker::none
              && hir_vhdl_call_text_unmarked(source.text)
              && !attribute_call
              && source.marker != support::ExpressionMarker::vhdl_qualified)
        || (source.kind == Kind::name && hir_vhdl_function_name(expression_id));
    const auto function_result = function_call
        ? hir_vhdl_function_result_shape(expression_id, hir_process_scope_)
        : std::nullopt;
    // A partially constrained record result has the element bounds of the
    // values its return statements give (IEEE 1076-2008 10.13), an
    // operator a user function overloads included (4.5.2).
    const bool operator_call
        = source.kind == Kind::binary || source.kind == Kind::unary;
    const auto record_result
        = ((function_call && !function_result) || operator_call)
            && declared_subtype
            && hir_vhdl_partially_constrained_record(
                hir_effective_vhdl_subtype(*declared_subtype)
                    .value_or(*declared_subtype))
        ? hir_vhdl_returned_result_shape(
              expression_id, hir_process_scope_, std::nullopt, true)
        : std::nullopt;
    // The predefined logical operators (IEEE 1076-2008 9.2.2) and shift
    // operators (9.2.4) of one-dimensional arrays: the result has the
    // index range of the operand (the left one, when both are arrays), so
    // a formal that takes the result for its actual has its bounds.
    // Whether the predefined operation applies is typing's decision
    // (12.5; applied_operator): an explicitly declared overload chooses
    // its own result subtype, and an undecided node takes no predefined
    // rule by its symbol (gate BD2 E7.1).
    const auto applied = semantic::vhdl::applied_operator(source);
    const auto applied_symbol = applied.application
            == semantic::vhdl::OperatorApplication::predefined
        ? semantic::vhdl::operator_of_predefined(
              applied.operation, source.operands.size())
        : support::VhdlOperator::none;
    const auto shifting = source.kind == Kind::binary
        && source.operands.size() == 2U && support::is_shift(applied_symbol);
    const auto predefined_array_operator
        = (source.kind == Kind::unary && source.operands.size() == 1U
              && applied_symbol == support::VhdlOperator::not_)
        || (source.kind == Kind::binary && source.operands.size() == 2U
            && support::is_logical(applied_symbol))
        || shifting;
    // A concatenation of predefined vectors (BIT_VECTOR) names no declared
    // array type; the result has its array operands' type, whose bounds the
    // concatenation sets itself (9.2.5).
    const auto concatenation_array
        = [&]() -> std::optional<semantic::vhdl::SubtypeIndication> {
        if (auto array = hir_vhdl_concatenation_subtype(expression_id)) {
            return array;
        }
        if (!concatenation
            || (source.referenced_name && source.referenced_name->selected)) {
            return std::nullopt;
        }
        for (const auto operand : source.operands) {
            auto array = hir_vhdl_expression_subtype(operand);
            if (!array || array->type_mark.target.valid()
                || !hir_vhdl_array_type_family(*array)) {
                continue;
            }
            return semantic::vhdl::without_index_range(*array);
        }
        return std::nullopt;
    };
    if (function_result
        && (function_result->width != 0U || function_result->null_range)) {
        HirVhdlShape called;
        if (function_result->ranges.empty()) {
            called.ranges.push_back(function_result->range);
        } else {
            called.ranges.assign(function_result->ranges.begin(),
                function_result->ranges.end());
        }
        called.element_constraints = function_result->element_constraints;
        result = std::move(called);
    } else if (record_result && record_result->record) {
        HirVhdlShape called;
        called.element_constraints = record_result->element_constraints;
        result = std::move(called);
    } else if (source.kind == Kind::call && !source.operands.empty()
        && (source.predefined_attribute
                == semantic::vhdl::PredefinedAttribute::last_value
            || source.predefined_attribute
                == semantic::vhdl::PredefinedAttribute::driving_value
            || source.predefined_attribute
                == semantic::vhdl::PredefinedAttribute::delayed)) {
        // A value of the signal (16.2.4): a formal's has the bounds of its
        // actual too.
        facts = hir_vhdl_shape(source.operands.front());
    } else if (source.kind == Kind::call && source.operands.size() == 1U
        && source.interpretation == semantic::vhdl::Interpretation::conversion
        && source.marker != support::ExpressionMarker::vhdl_qualified
        && (!result || result->ranges.empty() || !result->ranges.front())) {
        // A conversion to an unconstrained array type has the operand's
        // index bounds (9.3.6): those of a call's result, or of a formal's
        // actual, as well.
        facts = hir_vhdl_shape(source.operands.front());
    } else if (source.kind == Kind::name) {
        if (const auto target = hir_vhdl_alias_target_expression(
                expression_id)) {
            // An object alias denotes the object (IEEE 1076-2008 6.6.2).
            facts = hir_vhdl_shape(*target);
            if (facts && declared_subtype) {
                keep_written_bounds(*facts,
                    hir_effective_vhdl_subtype(*declared_subtype));
            }
        } else if (const auto declaration
            = hir_referenced_declaration(expression_id)) {
            const auto dimensions = result ? result->ranges.size() : 1U;
            facts = hir_vhdl_object_facts(*declaration, dimensions);
            const auto declared = specialized_hir_unit_->find_declaration(
                *declaration);
            // A composite generic constant of a package instance, or one
            // left to its default, has the shape of that actual (IEEE
            // 1076-2008 6.5.6.2, 4.9); so does an unconstrained subprogram
            // formal of a call whose binding is in scope (4.2.2.2).
            // (The generic the name denotes: the declaration above is the
            // one its actual names, a type when that is a conversion.)
            using Form = semantic::vhdl::DeclarationForm;
            const auto named = source.referenced_name
                    && source.referenced_name->selected
                ? specialized_hir_unit_->find_declaration(
                      *source.referenced_name->selected)
                : std::nullopt;
            const auto& formal = named && named->vhdl != nullptr
                    && named->vhdl->form == Form::generic_constant
                ? named : declared;
            if ((!facts || !facts->complete() || facts->ranges.empty())
                && formal
                && formal->vhdl != nullptr
                && (formal->vhdl->form == Form::generic_constant
                    || formal->vhdl->form == Form::port)
                && formal->vhdl->subtype) {
                if (const auto actual = hir_generic_actual(expression_id)) {
                    if (auto shape = hir_vhdl_contextual_shape(*actual,
                            *formal->vhdl->subtype, formal->vhdl->scope);
                        shape && shape->complete()) {
                        facts = std::move(shape);
                    }
                }
            }
            // `obj.m1.m2`: the members of a record object a selected name
            // selects (IEEE 1076-2008 8.3), walked by the suffixes typing
            // stored (Name::element_positions, all_suffixes), never by the
            // name's text (gate BE H6). An expanded name of the whole object
            // (`pkg.obj`) stores none and keeps the object's facts. The
            // value: the new facts, or none to keep them.
            if (declared && declared->vhdl != nullptr
                && declared->vhdl->subtype) {
                const auto keyed = [&]()
                    -> std::optional<std::optional<HirVhdlShape>> {
                    const auto steps = hir_vhdl_stored_suffixes(source);
                    // A method of the object (`obj.m`, a mirror's `v.image`,
                    // 5.6.2, 16.12) selects no element: its value has none
                    // of the object's facts.
                    const bool method = source.interpretation
                            == semantic::vhdl::Interpretation::function_call
                        && [&] {
                               // The prefix is an object (6.4.2.1), not
                               // the function itself (`pkg.f`).
                               switch (declared->vhdl->form) {
                               case Form::generic_constant:
                               case Form::port:
                               case Form::signal:
                               case Form::constant:
                               case Form::variable:
                               case Form::file:
                               case Form::alias:
                                   return true;
                               default:
                                   return false;
                               }
                           }();
                    if (steps.empty() && !method) {
                        return std::nullopt;
                    }
                    auto member = hir_vhdl_subtype_shape(
                        *declared->vhdl->subtype, scope);
                    if (member && facts) {
                        complete_shape(*member, *facts);
                    } else if (!member) {
                        // An open subtype (a contextual result's) leaves
                        // the shape to the object's facts.
                        member = facts;
                    }
                    if (method) {
                        return member ? std::optional { std::optional {
                                            HirVhdlShape { } } }
                                      : std::optional {
                                            std::optional<HirVhdlShape> { } };
                    }
                    const semantic::vhdl::SubtypeIndication* level
                        = &*declared->vhdl->subtype;
                    for (const auto& step : steps) {
                        if (!member) {
                            break;
                        }
                        const semantic::vhdl::RecordElement* selected { };
                        if (!step.all && level != nullptr) {
                            const auto* const record
                                = level->type_mark.target.valid()
                                ? semantic::vhdl_base_type_definition(
                                      *specialized_hir_unit_,
                                      level->type_mark.target)
                                : nullptr;
                            if (record != nullptr
                                && step.position
                                    < record->record_elements.size()) {
                                selected
                                    = &record->record_elements[step.position];
                            }
                        }
                        level = selected != nullptr ? &selected->subtype
                                                    : nullptr;
                        HirVhdlShape element;
                        for (const auto& constraint : selected == nullptr
                                 ? std::vector<ElementConstraint> { }
                                 : constraints_below(
                                       member->element_constraints,
                                       semantic::vhdl::
                                           record_element_identifier(
                                               *selected))) {
                            if (constraint.path.empty()) {
                                for (const auto& range :
                                    constraint.constraints) {
                                    if (range.kind == RangeKind::array_index
                                        && range.left && range.right) {
                                        element.ranges.push_back(
                                            HirPackedRange { *range.left,
                                                *range.right,
                                                range.descending });
                                    }
                                }
                            } else {
                                element.element_constraints.push_back(
                                    constraint);
                            }
                        }
                        member = std::move(element);
                    }
                    return std::optional { std::move(member) };
                };
                // The written spelling split outside extended identifiers
                // (`s.\A.b\` has two parts, `\s.t\` one; 15.4.3).
                const auto written_segments = [&] {
                    return support::split_vhdl_selected_name(
                        source.referenced_name
                                && !source.referenced_name->spelling.empty()
                            ? std::string_view {
                                  source.referenced_name->spelling }
                            : std::string_view { source.text });
                };
                const auto by_text = [&]()
                    -> std::optional<std::optional<HirVhdlShape>> {
                    const auto segments = written_segments();
                    const auto root = std::ranges::find_if(segments,
                        [&](const std::string_view segment) {
                            // An extended identifier by its decoded
                            // identity, exactly (15.4.3).
                            return support::is_extended_vhdl_identifier(
                                       segment)
                                ? support::decode_vhdl_identifier(segment)
                                    == declared->vhdl->name
                                : same_hir_identifier(
                                    segment, declared->vhdl->name, true);
                        });
                    std::optional<HirVhdlShape> member;
                    if (root != segments.end() && std::next(root) != segments.end()) {
                        member = hir_vhdl_subtype_shape(
                            *declared->vhdl->subtype, scope);
                        if (member && facts) {
                            complete_shape(*member, *facts);
                        } else if (!member) {
                            // An open subtype (a contextual result's) leaves
                            // the shape to the object's facts.
                            member = facts;
                        }
                        // The element each suffix selects: the position typing
                        // stored (Name::element_positions, F-K-V111e; the
                        // reserved word `all` has none), found among the
                        // element constraints by the element's lexical
                        // identifier (15.4.3), never by the suffix's spelling.
                        const auto is_all = [](const std::string_view step) {
                            return support::equal_ignoring_ascii_case(step, "all");
                        };
                        std::size_t suffixes { };
                        for (auto step = std::next(root); step != segments.end();
                             ++step) {
                            suffixes += is_all(*step) ? 0U : 1U;
                        }
                        // Only an object of a record type has element suffixes
                        // (8.3); the suffix of another object (a method of a
                        // mirror object, 16.2.3, `v.image`) selects no element.
                        const auto* const root_type
                            = declared->vhdl->subtype->type_mark.target.valid()
                            ? semantic::vhdl_base_type_definition(
                                  *specialized_hir_unit_,
                                  declared->vhdl->subtype->type_mark.target)
                            : nullptr;
                        const bool record_root = root_type != nullptr
                            && root_type->form == semantic::vhdl::TypeForm::record;
                        static const std::vector<std::uint32_t> no_positions;
                        const auto& positions = source.referenced_name
                                && record_root
                            ? semantic::vhdl::stored_element_positions(
                                  *source.referenced_name, suffixes,
                                  "lowerer_hir_vhdl_shape.cpp: hir_vhdl_shape "
                                  "record member walk")
                            : no_positions;
                        auto next_position = positions.size() >= suffixes
                            ? positions.size() - suffixes
                            : positions.size();
                        const semantic::vhdl::SubtypeIndication* level
                            = &*declared->vhdl->subtype;
                        for (auto step = std::next(root);
                            member && step != segments.end(); ++step) {
                            const semantic::vhdl::RecordElement* selected { };
                            if (!is_all(*step) && level != nullptr
                                && next_position < positions.size()) {
                                const auto* const record
                                    = level->type_mark.target.valid()
                                    ? semantic::vhdl_base_type_definition(
                                          *specialized_hir_unit_,
                                          level->type_mark.target)
                                    : nullptr;
                                const auto position = positions[next_position++];
                                if (record != nullptr
                                    && position < record->record_elements.size()) {
                                    selected = &record->record_elements[position];
                                }
                            }
                            level = selected != nullptr ? &selected->subtype
                                                        : nullptr;
                            HirVhdlShape element;
                            for (const auto& constraint : selected == nullptr
                                     ? std::vector<ElementConstraint> { }
                                     : constraints_below(
                                           member->element_constraints,
                                           semantic::vhdl::
                                               record_element_identifier(
                                                   *selected))) {
                                if (constraint.path.empty()) {
                                    for (const auto& range :
                                        constraint.constraints) {
                                        if (range.kind == RangeKind::array_index
                                            && range.left && range.right) {
                                            element.ranges.push_back(
                                                HirPackedRange { *range.left,
                                                    *range.right,
                                                    range.descending });
                                        }
                                    }
                                } else {
                                    element.element_constraints.push_back(
                                        constraint);
                                }
                            }
                            member = std::move(element);
                        }
                    }
                    // The old route (verify only).
                    if (root == segments.end()
                        || std::next(root) != segments.end()) {
                        return std::optional { std::move(member) };
                    }
                    return std::nullopt;
                };
                auto result_facts = keyed();
                if (semantic::lookup_verify_enabled()) {
                    const auto old = written_segments().size() > 1U
                        ? by_text()
                        : std::nullopt;
                    const auto summary = [](const auto& value) {
                        return !value ? -2
                            : !*value ? -1
                                      : static_cast<int>((*value)->ranges.size()
                                            * 1000U
                                            + (*value)->element_constraints.size());
                    };
                    if (summary(old) != summary(result_facts)) {
                        std::fprintf(stderr,
                            "hir_vhdl_shape member walk: '%s' keyed %d text %d\n",
                            source.text.c_str(), summary(result_facts),
                            summary(old));
                        semantic::lookup_mismatch("hir_vhdl_shape member walk");
                    }
                }
                if (result_facts) {
                    facts = std::move(*result_facts);
                }
            }
        }
    } else if (const auto range_index = source.kind == Kind::index
                   && source.operands.size() == 2U
                ? specialized_hir_unit_->find_expression(source.operands[1])
                : std::nullopt;
        range_index && range_index->vhdl != nullptr
        && range_index->vhdl->kind == Kind::call
        && range_index->vhdl->operands.size() == 1U
        && (range_index->vhdl->text == "'range"
            || range_index->vhdl->text == "'reverse_range")) {
        // `a(b'range)` is the slice of `a` by that range (8.5).
        if (const auto bounds = hir_vhdl_shape(
                range_index->vhdl->operands.front());
            bounds && bounds->ranges.size() == 1U && bounds->ranges.front()) {
            auto range = *bounds->ranges.front();
            if (range_index->vhdl->text == "'reverse_range") {
                range = HirPackedRange { range.right, range.left,
                    !range.descending };
            }
            HirVhdlShape slice;
            if (const auto prefix = hir_vhdl_shape(source.operands.front())) {
                slice = *prefix;
            }
            slice.ranges.assign(1U, range);
            // The expression's declared subtype is not the element's.
            result = slice;
            facts = std::move(slice);
        }
    } else if (source.kind == Kind::index && source.operands.size() >= 2U) {
        if (const auto prefix = hir_vhdl_shape(source.operands.front())) {
            HirVhdlShape element;
            for (const auto& constraint :
                constraints_below(prefix->element_constraints, "")) {
                if (constraint.path.empty()) {
                    for (const auto& range : constraint.constraints) {
                        if (range.kind == RangeKind::array_index
                            && range.left && range.right) {
                            element.ranges.push_back(HirPackedRange {
                                *range.left, *range.right,
                                range.descending });
                        }
                    }
                } else {
                    element.element_constraints.push_back(constraint);
                }
            }
            facts = std::move(element);
        }
    } else if (source.kind == Kind::call && source.operands.size() == 1U
        && (source.marker == support::ExpressionMarker::vhdl_member
            || source.text == "'element")) {
        const auto step = source.text == "'element"
            ? std::string_view { }
            : std::string_view { source.marker_argument };
        if (const auto prefix = hir_vhdl_shape(source.operands.front())) {
            HirVhdlShape element;
            for (const auto& constraint :
                constraints_below(prefix->element_constraints, step)) {
                if (constraint.path.empty()) {
                    for (const auto& range : constraint.constraints) {
                        if (range.kind == RangeKind::array_index
                            && range.left && range.right) {
                            element.ranges.push_back(HirPackedRange {
                                *range.left, *range.right,
                                range.descending });
                        }
                    }
                } else {
                    element.element_constraints.push_back(constraint);
                }
            }
            facts = std::move(element);
        }
    } else if (source.kind == Kind::slice && !source.operands.empty()) {
        if (const auto prefix = hir_vhdl_shape(source.operands.front())) {
            HirVhdlShape slice = *prefix;
            if (!slice.ranges.empty()) {
                const auto whole = slice.ranges.front();
                const bool downto = source.range_direction
                    == semantic::vhdl::WrittenRangeDirection::downto;
                slice.ranges.front().reset();
                // A slice with static bounds has their range (8.5).
                const auto left = source.operands.size() == 3U
                    ? hir_constant_integer(source.operands[1])
                    : std::nullopt;
                const auto right = source.operands.size() == 3U
                    ? hir_constant_integer(source.operands[2])
                    : std::nullopt;
                if (source.range_direction == semantic::vhdl::WrittenRangeDirection::none) {
                    // No written range: its bounds are not here.
                } else if (left && right) {
                    slice.ranges.front() = HirPackedRange { *left, *right, downto };
                } else if (whole && !whole->null_range()
                    && whole->descending == downto) {
                    // As many elements as the array has are all of them,
                    // whatever the bounds' values (`a(i downto i)` of an `a`
                    // of one element).
                    const auto length = hir_vhdl_symbolic_slice_length(expression_id);
                    if (length && *length != 0U
                        && index_distance(whole->left, whole->right) == *length - 1U) {
                        slice.ranges.front() = whole;
                    }
                }
            }
            facts = std::move(slice);
            // The declared subtype is the prefix's; the slice has its own
            // index range, unknown until its bounds are (8.5).
            if (result && result->ranges.size() == 1U
                && facts->ranges.size() == 1U) {
                result->ranges.front() = facts->ranges.front();
            }
        }
    } else if (source.kind == Kind::call && source.operands.size() == 1U
        && source.marker == support::ExpressionMarker::vhdl_qualified) {
        // Evaluation converts the operand to the subtype the type mark
        // denotes (IEEE 1076-2008 9.3.5): a fully constrained array mark
        // gives its own index ranges (`b31'(vb(5 downto 3))` is 3 downto
        // 1; audit r37 O5: the operand's 5 downto 3).
        const auto mark_shape = [&]() -> std::optional<HirVhdlShape> {
            if (vhdl_standard_ < frontend::VhdlStandard::Vhdl2008) {
                return std::nullopt;
            }
            const auto declared = hir_vhdl_expression_subtype(expression_id);
            const auto effective = declared ? hir_effective_vhdl_subtype(*declared)
                                            : std::nullopt;
            if (!effective || effective->unconstrained
                || std::ranges::none_of(effective->constraints,
                    [](const semantic::vhdl::RangeConstraint& constraint) {
                        return constraint.kind == semantic::vhdl::RangeKind::array_index;
                    })) {
                return std::nullopt;
            }
            auto own = hir_vhdl_subtype_shape(*effective, scope);
            if (!own || !own->complete() || own->ranges.empty()) {
                return std::nullopt;
            }
            return own;
        }();
        facts = mark_shape ? mark_shape : hir_vhdl_shape(source.operands.front());
        // An aggregate or literal operand has the type mark as its context
        // (IEEE 1076-2008 9.3.5).
        const auto operand = specialized_hir_unit_->find_expression(
            source.operands.front());
        if ((!facts || !facts->complete()) && operand
            && operand->vhdl != nullptr
            && (operand->vhdl->kind == Kind::aggregate
                || operand->vhdl->kind == Kind::string_literal)) {
            if (const auto declared
                = hir_vhdl_expression_subtype(expression_id)) {
                // A record whose element bounds are open takes them from
                // the values its elements associate (9.3.3.2).
                const auto record = hir_effective_vhdl_subtype(*declared)
                                        .value_or(*declared);
                facts = operand->vhdl->kind == Kind::aggregate
                        && hir_vhdl_partially_constrained_record(record)
                    ? hir_vhdl_record_value_shape(
                          source.operands.front(), record, scope)
                    : hir_vhdl_contextual_shape(
                          source.operands.front(), *declared, scope);
            }
        }
    } else if (predefined_array_operator) {
        // `not` and a shift have their (left) operand's index range (9.2.2,
        // 9.2.4); a binary logical operation the left one's, or the array
        // operand's when the left is a scalar (STD_LOGIC_1164's scalar-array
        // forms). Only `not` takes its operand's value range when its shape
        // is unknown (KF-1216-22).
        if (source.kind == Kind::unary) {
            if (auto operand = hir_vhdl_shape(source.operands.front());
                operand && operand->complete() && operand->ranges.size() == 1U) {
                facts = std::move(operand);
            } else if (const auto operand_subtype = hir_vhdl_expression_subtype(
                           source.operands.front());
                operand_subtype && operand_subtype->type_mark.target.valid()
                && [&] {
                       const auto* base = semantic::vhdl_base_type_definition(
                           *specialized_hir_unit_, operand_subtype->type_mark.target);
                       return base != nullptr
                           && base->form == semantic::vhdl::TypeForm::array;
                   }()) {
                // (An array operand only: a scalar `not` has no index
                // range; audit r20c L1.)
                facts = hir_vhdl_shape(source.operands.front());
            }
        } else {
            for (std::size_t index { };
                index < (shifting ? 1U : source.operands.size());
                ++index) {
                if (auto operand = hir_vhdl_shape(source.operands[index]);
                    operand && operand->complete()
                    && operand->ranges.size() == 1U) {
                    facts = std::move(operand);
                    break;
                }
                // An array operand decides: a literal or aggregate has the
                // range it has in a context of the other operand's type
                // (9.3.2, 9.3.3.3), any other its own, known or not.
                if (index == 0U && !shifting
                    && hir_vhdl_static_array_operand(source.operands[0])) {
                    const auto context = hir_vhdl_expression_subtype(source.operands[1]);
                    if (const auto type = context ? hir_effective_vhdl_subtype(*context)
                                                  : std::nullopt) {
                        facts = hir_vhdl_contextual_shape(
                            source.operands[0], semantic::vhdl::without_index_range(*type), scope);
                    }
                    break;
                }
            }
        }
    } else if (const auto* const native
        = (source.kind == Kind::binary
              && (support::is_shift(source.operator_symbol)
                  || support::is_logical(source.operator_symbol)))
                || (source.kind == Kind::unary
                    && source.operator_symbol == support::VhdlOperator::not_)
            ? hir_vhdl_native_callee(expression_id) : nullptr;
        native != nullptr) {
        // A logical or shift function of a standard package: the range its
        // body declares for the array operand's length.
        const auto scalar = [&](const semantic::ExpressionId operand) {
            return hir_expression_width(operand, hir_process_scope_) == std::size_t { 1U }
                && !hir_vhdl_array_valued(operand);
        };
        const bool logical = support::is_logical(source.operator_symbol)
            && source.operands.size() == 2U;
        const bool left_scalar = scalar(source.operands.front());
        const bool one_scalar = logical
            && left_scalar != scalar(source.operands.back());
        const auto array = one_scalar && left_scalar
            ? source.operands.back() : source.operands.front();
        const auto form = semantic::vhdl_operator_result_form(native, one_scalar);
        if (form == semantic::vhdl_range::OperatorResultForm::operand) {
            facts = hir_vhdl_shape(array);
        } else if (const auto length = one_scalar || !left_scalar
                ? hir_expression_width(array, hir_process_scope_) : std::nullopt) {
            const auto range = semantic::vhdl_range::operator_result(
                form, { }, static_cast<std::int64_t>(*length));
            facts.emplace().ranges.push_back(
                HirPackedRange { range.left, range.right, range.descending });
        }
    } else if (concatenation && !result) {
        // The predefined "&" yields its array operands' type (9.2.5); the
        // range is fixed below from the index subtype.
        if (const auto array = concatenation_array()) {
            result = hir_vhdl_subtype_shape(*array, scope);
            if (result && result->ranges.size() == 1U) {
                result->ranges.front().reset();
                // (Only elements that are arrays or records have bounds of
                // their own: asking every operand of a chain of strings at
                // each level repeats the work of the levels below.)
                const auto composite_elements = [&] {
                    const auto* const definition
                        = semantic::vhdl_base_type_definition(
                            *specialized_hir_unit_, array->type_mark.target);
                    if (definition == nullptr || !definition->element_subtype) {
                        return definition != nullptr;
                    }
                    const auto& element = *definition->element_subtype;
                    // (An array type of STD.STANDARD has no declaration.)
                    const auto standard = element.written_type_mark
                            && element.written_type_mark->standard
                                != support::StandardDeclaration::none
                        ? element.written_type_mark->standard
                        : semantic::standard_declaration_of(element.provided_type)
                              .value_or(support::StandardDeclaration::none);
                    if (semantic::vhdl::standard_array_element(standard)
                        != support::StandardDeclaration::none) {
                        return true;
                    }
                    const auto* const base = element.type_mark.target.valid()
                        ? semantic::vhdl_base_type_definition(
                              *specialized_hir_unit_, element.type_mark.target)
                        : nullptr;
                    return base != nullptr
                        && (base->form == semantic::vhdl::TypeForm::array
                            || base->form == semantic::vhdl::TypeForm::record);
                };
                for (const auto operand : composite_elements()
                         ? std::span<const semantic::ExpressionId> { source.operands }
                         : std::span<const semantic::ExpressionId> { }) {
                    const auto operand_subtype
                        = hir_vhdl_concatenation_operand_subtype(operand);
                    const auto operand_shape = operand_subtype
                            && operand_subtype->type_mark.target
                                == array->type_mark.target
                        ? hir_vhdl_shape(operand)
                        : std::nullopt;
                    if (operand_shape
                        && !operand_shape->element_constraints.empty()) {
                        result->element_constraints
                            = operand_shape->element_constraints;
                        break;
                    }
                }
            } else {
                result.reset();
            }
        }
    }
    if (!result) {
        result = std::move(facts);
    } else if (facts) {
        complete_shape(*result, *facts);
    }
    // An IEEE fixed-point operation or conversion has the index range its
    // package defines for the result (IEEE 1076-2019 G.4).
    if ((!result || (result->ranges.size() == 1U && !result->ranges.front()))
        && (source.kind == Kind::binary || source.kind == Kind::unary
            || (source.kind == Kind::call
                && ((declared_subtype
                        && hir_vhdl_fixed_subtype(
                            hir_effective_vhdl_subtype(*declared_subtype)
                                .value_or(*declared_subtype)))
                    || is_hir_vhdl_fixed_function(expression_id))))) {
        if (const auto fixed = hir_vhdl_fixed_range(expression_id)) {
            HirVhdlShape operation;
            operation.ranges.push_back(
                HirPackedRange { fixed->left, fixed->right, true });
            result = std::move(operation);
        }
    }
    // A package function computed natively has the range its body gives the
    // value it returns: a VITAL decoder (IEEE 1076.4-2000 13.4), and TO_SLV of
    // a fixed-point value (fixed_generic_pkg: ARG'LENGTH - 1 downto 0).
    if (source.kind == Kind::call && result && result->ranges.size() == 1U
        && !result->ranges.front() && hir_vhdl_native_callee(expression_id)) {
        const auto width = hir_expression_width(expression_id, hir_process_scope_);
        if (width && *width != 0U) {
            result->ranges.front() = hir_vhdl_fixed_misc_kind(expression_id)
                    == HirVhdlFixedMisc::to_vector
                ? std::optional { HirPackedRange {
                      static_cast<std::int64_t>(*width) - 1, 0, true } }
                : hir_vhdl_vital_result_range(source, *width);
        }
    }
    // MINIMUM and MAXIMUM of two arrays return one of them (5.3.2.4): of two
    // with one range, that range.
    if (source.operands.size() == 2U && result && result->ranges.size() == 1U
        && !result->ranges.front() && semantic::vhdl_predefined_extremum(source)) {
        const auto left = hir_vhdl_shape(source.operands[0]);
        const auto right = hir_vhdl_shape(source.operands[1]);
        if (left && right && left->ranges.size() == 1U
            && right->ranges.size() == 1U && left->ranges.front()
            && right->ranges.front()
            && left->ranges.front()->left == right->ranges.front()->left
            && left->ranges.front()->right == right->ranges.front()->right
            && left->ranges.front()->descending
                == right->ranges.front()->descending) {
            result->ranges.front() = left->ranges.front();
        }
    }
    // A concatenation of null arrays is its right operand (IEEE 1076-2008
    // 9.2.5): of a chain, the last.
    if (concatenation && result && result->ranges.size() == 1U
        && !result->ranges.front()) {
        // The operands of the predefined "&"s below are asked themselves: an
        // inner "&" would ask its own again at every level of the chain.
        std::vector<semantic::ExpressionId> pending(
            source.operands.rbegin(), source.operands.rend());
        std::optional<HirPackedRange> right;
        bool all_null = true;
        while (all_null && !pending.empty()) {
            const auto operand = pending.back();
            pending.pop_back();
            if (const auto inner = specialized_hir_unit_->find_expression(operand);
                inner && inner->vhdl != nullptr
                && inner->vhdl->kind == Kind::binary
                && inner->vhdl->operands.size() == 2U) {
                const auto operation = semantic::vhdl::applied_operator(*inner->vhdl);
                if (operation.application
                        == semantic::vhdl::OperatorApplication::predefined
                    && operation.operation
                        == semantic::vhdl::PredefinedOperation::concatenate) {
                    pending.insert(pending.end(), inner->vhdl->operands.rbegin(),
                        inner->vhdl->operands.rend());
                    continue;
                }
            }
            all_null = [&] {
                const auto shape = hir_vhdl_shape(operand);
                if (!shape || shape->ranges.size() != 1U
                    || !shape->ranges.front() || !shape->null()) {
                    return false;
                }
                right = shape->ranges.front();
                return true;
            }();
        }
        if (all_null && right) {
            result->ranges.front() = right;
        }
    }
    // A literal or aggregate whose context leaves the range open starts at
    // the index subtype's 'LEFT (IEEE 1076-2008 9.3.2, 9.3.3.3), as does a
    // concatenation (9.2.5).
    if (result && result->ranges.size() == 1U && !result->ranges.front()
        && (source.kind == Kind::string_literal
            || source.kind == Kind::aggregate
            || (concatenation && !source.resolved_declaration
                && !(source.referenced_name
                    && (source.referenced_name->selected
                        || !source.referenced_name->overloads.empty()))))) {
        if (auto declared = concatenation
                ? concatenation_array()
                : hir_vhdl_expression_subtype(expression_id)) {
            // The operands' element constraints give the element length
            // the range is counted in (9.2.5).
            if (declared->element_constraints.empty()) {
                declared->element_constraints = result->element_constraints;
            }
            const auto width = hir_expression_width(
                expression_id, hir_process_scope_, &*declared);
            if (width && *width != 0U) {
                result->ranges.front() = hir_vhdl_open_value_range(expression_id,
                    semantic::vhdl::without_index_range(*declared), scope, *width);
            }
        }
    }
    // FSIM_VHDL_SHAPE_TRACE prints each composed shape.
    if (vhdl_shape_trace()) {
        std::string record = "expression="
            + std::to_string(expression_id.value()) + " kind="
            + std::to_string(static_cast<int>(source.kind)) + " text="
            + source.text + " facts=" + (facts.has_value() ? "1" : "0");
        if (result) {
            record += " ranges=";
            for (const auto& range : result->ranges) {
                if (range) {
                    record += std::to_string(range->left)
                        + (range->descending ? "d" : "a")
                        + std::to_string(range->right) + ',';
                } else {
                    record += "?,";
                }
            }
            record += " elements="
                + std::to_string(result->element_constraints.size());
        } else {
            record += " none";
        }
        support::trace(support::TraceChannel::hir_vhdl_shape, record);
    }
    return result;
}

std::optional<std::size_t> Lowerer::hir_vhdl_positional_aggregate_bits(
    const semantic::ExpressionId aggregate_id,
    const semantic::vhdl::SubtypeIndication& context,
    const semantic::ScopeId scope) const
{
    // A positional aggregate has one element per association, or the
    // elements of an association of the aggregate's own type (IEEE
    // 1076-2008 9.3.3.1, 9.3.3.3).
    const auto aggregate = specialized_hir_unit_ != nullptr
        ? specialized_hir_unit_->find_expression(aggregate_id)
        : std::nullopt;
    if (!aggregate || aggregate->vhdl == nullptr
        || aggregate->vhdl->kind != semantic::vhdl::ExpressionKind::aggregate
        || aggregate->vhdl->associations.empty()
        || !semantic::vhdl::positional_aggregate(*aggregate->vhdl)
        || !context.type_mark.target.valid()) {
        return std::nullopt;
    }
    const auto* array = semantic::vhdl_base_type_definition(
        *specialized_hir_unit_, context.type_mark.target);
    if (array == nullptr || array->form != semantic::vhdl::TypeForm::array
        || array->array_dimensions.size() != 1U || !array->element_subtype) {
        return std::nullopt;
    }
    const auto element = hir_effective_vhdl_subtype(
        semantic::vhdl::constrained_element_subtype(
            context, "", *array->element_subtype));
    const auto element_width = element ? vhdl_subtype_width(*element)
                                       : std::nullopt;
    if (!element_width || *element_width == 0U) {
        return std::nullopt;
    }
    const auto root = semantic::vhdl_root_type(
        *specialized_hir_unit_, context.type_mark.target);
    std::size_t count { };
    for (const auto& association : aggregate->vhdl->associations) {
        const auto value_subtype = vhdl_standard_ >= frontend::VhdlStandard::Vhdl2008
            ? hir_vhdl_expression_subtype(association.value)
            : std::nullopt;
        const bool segment = value_subtype
            && value_subtype->type_mark.target.valid()
            && semantic::vhdl_root_type(*specialized_hir_unit_,
                   value_subtype->type_mark.target) == root;
        if (!segment) {
            ++count;
            continue;
        }
        const auto value_shape = hir_vhdl_shape(association.value);
        if (!value_shape || value_shape->ranges.size() != 1U
            || !value_shape->ranges.front()) {
            return std::nullopt;
        }
        const auto& range = *value_shape->ranges.front();
        if (!value_shape->null()) {
            count += static_cast<std::size_t>(
                support::index_distance(range.left, range.right) + 1U);
        }
    }
    (void)scope;
    return count * *element_width;
}

std::optional<semantic::vhdl::SubtypeIndication>
Lowerer::hir_vhdl_initialized_object_subtype(
    const semantic::ExpressionId initializer,
    const semantic::vhdl::SubtypeIndication& declared,
    const semantic::ScopeId scope) const
{
    [[maybe_unused]] const HirEffectiveVhdlSubtypeCacheScope cache_scope {
        *this
    };
    // A record subtype that leaves element bounds open takes them from the
    // value (IEEE 1076-2019 6.4.2.2).
    if (const auto record = hir_effective_vhdl_subtype(declared).value_or(
            declared);
        hir_vhdl_partially_constrained_record(record)) {
        const auto shape = hir_vhdl_record_value_shape(
            initializer, record, scope);
        if (!shape || !shape->ranges.empty()
            || shape->element_constraints.empty()) {
            return std::nullopt;
        }
        auto subtype = declared;
        apply_hir_vhdl_shape(subtype, *shape, scope);
        const auto width = vhdl_subtype_width(subtype);
        return width && *width != 0U ? std::optional { std::move(subtype) }
                                     : std::nullopt;
    }
    auto shape = hir_vhdl_shape(initializer);
    // A literal or aggregate has the declared subtype as its context; with
    // its range open it starts at the index subtype's 'LEFT (IEEE 1076-2008
    // 9.3.2, 9.3.3.3).
    const auto value = specialized_hir_unit_ != nullptr
        ? specialized_hir_unit_->find_expression(initializer)
        : std::nullopt;
    // The element subtype of an array whose element bounds are open too.
    const auto open_rows = [&]()
        -> std::optional<semantic::vhdl::SubtypeIndication> {
        const auto* base = specialized_hir_unit_ != nullptr
                && declared.type_mark.target.valid()
            ? semantic::vhdl_base_type_definition(
                  *specialized_hir_unit_, declared.type_mark.target)
            : nullptr;
        if (base == nullptr || base->form != semantic::vhdl::TypeForm::array
            || !base->element_subtype) {
            return std::nullopt;
        }
        auto element = hir_vhdl_chain_element_subtype(
            declared, *base->element_subtype);
        const auto element_shape = hir_vhdl_subtype_shape(element, scope);
        return element_shape && !element_shape->ranges.empty()
                && !element_shape->complete()
            ? std::optional { std::move(element) }
            : std::nullopt;
    };
    // Its bounds as the aggregate's first row gives them (9.3.3.3).
    const auto row_shape = [&]() -> std::optional<HirVhdlShape> {
        const auto element = value->vhdl->associations.empty()
            ? std::nullopt : open_rows();
        const auto row = element
            ? hir_vhdl_initialized_object_subtype(
                  value->vhdl->associations.front().value, *element, scope)
            : std::nullopt;
        auto inferred = row ? hir_vhdl_subtype_shape(*row, scope)
                            : std::nullopt;
        return inferred && inferred->complete() ? inferred : std::nullopt;
    };
    if ((!shape || !shape->complete()) && value && value->vhdl != nullptr
        && (value->vhdl->kind == semantic::vhdl::ExpressionKind::aggregate
            || value->vhdl->kind
                == semantic::vhdl::ExpressionKind::string_literal)) {
        const auto open = hir_vhdl_subtype_shape(declared, scope);
        const bool aggregate = value->vhdl->kind
            == semantic::vhdl::ExpressionKind::aggregate;
        // A positional aggregate of an array of several dimensions counts the
        // elements of each, whose range starts at the index subtype's 'LEFT.
        if (aggregate && open && open->ranges.size() > 1U
            && std::ranges::none_of(open->ranges,
                [](const auto& range) { return range.has_value(); })) {
            std::vector level { initializer };
            HirVhdlShape rows;
            while (!level.empty() && rows.ranges.size() < open->ranges.size()) {
                std::vector<semantic::ExpressionId> next;
                std::optional<std::size_t> count;
                for (const auto id : level) {
                    const auto row = specialized_hir_unit_->find_expression(id);
                    if (!row || row->vhdl == nullptr
                        || row->vhdl->kind != semantic::vhdl::ExpressionKind::aggregate
                        || !semantic::vhdl::positional_aggregate(*row->vhdl)
                        || count.value_or(row->vhdl->associations.size())
                            != row->vhdl->associations.size()) {
                        return std::nullopt;
                    }
                    count = row->vhdl->associations.size();
                    for (const auto& association : row->vhdl->associations) {
                        next.push_back(association.value);
                    }
                }
                const auto index = hir_vhdl_array_index_subtype(
                    declared, rows.ranges.size());
                const auto range = index
                    ? semantic::vhdl_range::leading(*index, *count) : std::nullopt;
                if (!range) {
                    return std::nullopt;
                }
                rows.ranges.push_back(HirPackedRange {
                    range->left, range->right, range->descending });
                level = std::move(next);
            }
            shape = std::move(rows);
        }
        // A named aggregate without OTHERS spans its choices.
        const auto named = aggregate && open && open->ranges.size() == 1U
                && !open->ranges.front()
            ? hir_vhdl_named_aggregate_bounds(*value->vhdl)
            : std::nullopt;
        auto width = named ? std::nullopt
                           : hir_expression_width(
                                 initializer, hir_process_scope_, &declared);
        if (aggregate && !named && (!width || *width == 0U)) {
            width = hir_vhdl_positional_aggregate_width(initializer, declared);
        }
        if (aggregate && !named && (!width || *width == 0U)) {
            width = hir_vhdl_positional_aggregate_bits(
                initializer, declared, scope);
        }
        if (vhdl_shape_trace()) {
            support::trace(support::TraceChannel::hir_vhdl_shape,
                "initialized expression="
                    + std::to_string(initializer.value()) + " open="
                    + std::to_string(open
                            ? static_cast<int>(open->ranges.size())
                            : -1)
                    + " mark=" + declared.type_mark.spelling + "/"
                    + (declared.type_mark.target.valid() ? "1" : "0") + "/"
                    + std::to_string(static_cast<int>(
                        hir_vhdl_subtype_chain(declared, scope).builtin))
                    + " named=" + (named.has_value() ? "1" : "0")
                    + " width="
                    + std::to_string(
                        width ? static_cast<long long>(*width) : -1LL));
        }
        if (named) {
            if (const auto range = hir_vhdl_open_value_range(initializer,
                    semantic::vhdl::without_index_range(declared), scope, 0U)) {
                HirVhdlShape contextual;
                contextual.ranges.push_back(*range);
                shape = std::move(contextual);
            }
        } else if (!aggregate && open && open->ranges.size() == 1U
            && !open->ranges.front() && hir_vhdl_null_value(initializer)) {
            // A null literal starts at the index subtype's 'LEFT too, and
            // ends before it (9.3.2).
            if (const auto null
                = hir_vhdl_open_array_range(declared, scope, 0U, 1U)) {
                HirVhdlShape contextual;
                contextual.ranges.push_back(null->range);
                shape = std::move(contextual);
            }
        } else if (open && open->ranges.size() == 1U && !open->ranges.front()
            && width && *width != 0U) {
            auto inferred = declared;
            // With the element subtype open too, the rows' own bounds give
            // the element length the range is counted in.
            if (aggregate) {
                if (const auto rows = row_shape()) {
                    append_constraints(inferred.element_constraints,
                        { "" }, *rows);
                    width = hir_vhdl_positional_aggregate_bits(
                        initializer, inferred, scope).value_or(*width);
                }
            }
            if (const auto range = hir_vhdl_open_value_range(
                    initializer, inferred, scope, *width)) {
                HirVhdlShape contextual;
                contextual.ranges.push_back(*range);
                shape = std::move(contextual);
            }
        }
    }
    if (!shape || shape->ranges.empty() || !shape->complete()) {
        return std::nullopt;
    }
    // An aggregate whose element subtype is open takes the element bounds
    // from its element values (IEEE 1076-2008 9.3.3.3).
    if (value && value->vhdl != nullptr
        && value->vhdl->kind == semantic::vhdl::ExpressionKind::aggregate
        && !value->vhdl->associations.empty()
        && std::ranges::none_of(shape->element_constraints,
            [](const ElementConstraint& constraint) {
                return constraint.path == std::vector<std::string> { "" };
            })
        && open_rows()) {
        const auto rows = row_shape();
        if (!rows) {
            return std::nullopt;
        }
        append_constraints(shape->element_constraints, { "" }, *rows);
    }
    auto subtype = declared;
    apply_hir_vhdl_shape(subtype, *shape, scope);
    const auto completed = hir_vhdl_subtype_shape(subtype, scope);
    if (!completed || !completed->complete()
        || (!vhdl_subtype_width(subtype) && !completed->null())) {
        return std::nullopt;
    }
    return subtype;
}

std::optional<Lowerer::HirVhdlShape> Lowerer::hir_vhdl_contextual_shape(
    const semantic::ExpressionId expression_id,
    const semantic::vhdl::SubtypeIndication& context,
    const semantic::ScopeId scope) const
{
    auto shape = hir_vhdl_shape(expression_id);
    if (shape && shape->complete()) {
        return shape;
    }
    // A literal or aggregate takes its type from the context; an open
    // index range comes from its own choices or element count (IEEE
    // 1076-2008 9.3.2, 9.3.3.3).
    const auto value = specialized_hir_unit_ != nullptr
        ? specialized_hir_unit_->find_expression(expression_id)
        : std::nullopt;
    // A qualified expression whose type mark leaves the bounds open has its
    // operand's (IEEE 1076-2008 9.3.5).
    if (value && value->vhdl != nullptr
        && value->vhdl->kind == semantic::vhdl::ExpressionKind::call
        && value->vhdl->marker == support::ExpressionMarker::vhdl_qualified
        && value->vhdl->operands.size() == 1U) {
        auto operand = hir_vhdl_contextual_shape(
            value->vhdl->operands.front(), context, scope);
        return operand && operand->complete() ? operand : shape;
    }
    // A predefined `not`, logical or shift operation has its (left) operand's
    // type and index range (9.2.2, 9.2.4): `not "0101"` is that of a literal
    // of the context's type.
    if (value && value->vhdl != nullptr && !value->vhdl->operands.empty()
        && (value->vhdl->kind == semantic::vhdl::ExpressionKind::unary
            || value->vhdl->kind == semantic::vhdl::ExpressionKind::binary)) {
        const auto applied = semantic::vhdl::applied_operator(*value->vhdl);
        const auto symbol = applied.application
                == semantic::vhdl::OperatorApplication::predefined
            ? semantic::vhdl::operator_of_predefined(
                  applied.operation, value->vhdl->operands.size())
            : support::VhdlOperator::none;
        if (symbol == support::VhdlOperator::not_ || support::is_logical(symbol)
            || support::is_shift(symbol)) {
            auto operand = hir_vhdl_contextual_shape(
                value->vhdl->operands.front(), context, scope);
            return operand && operand->complete() ? operand : shape;
        }
    }
    // (A record takes its open element bounds from any value, 6.4.2.2.)
    if (!value || value->vhdl == nullptr
        || (value->vhdl->kind != semantic::vhdl::ExpressionKind::aggregate
            && value->vhdl->kind
                != semantic::vhdl::ExpressionKind::string_literal
            && !hir_vhdl_partially_constrained_record(
                hir_effective_vhdl_subtype(context).value_or(context)))) {
        return shape;
    }
    const auto subtype = hir_vhdl_initialized_object_subtype(
        expression_id, context, scope);
    auto contextual = subtype ? hir_vhdl_subtype_shape(*subtype, scope)
                              : std::nullopt;
    if (vhdl_shape_trace()) {
        support::trace(support::TraceChannel::hir_vhdl_shape,
            "contextual expression=" + std::to_string(expression_id.value())
                + " context=" + context.type_mark.spelling + " subtype="
                + (subtype.has_value() ? "1" : "0") + " complete="
                + (contextual && contextual->complete() ? "1" : "0"));
    }
    return contextual && contextual->complete() ? contextual : shape;
}

std::optional<Lowerer::HirConstantSelection> Lowerer::hir_vhdl_value_slice(
    const semantic::ExpressionId expression_id) const
{
    // The bits of a static slice within its prefix value: the prefix's range
    // from its shape, each element its share of the prefix width (8.5).
    const auto expression = specialized_hir_unit_ != nullptr
        ? specialized_hir_unit_->find_expression(expression_id)
        : std::nullopt;
    if (!expression || expression->vhdl == nullptr
        || expression->vhdl->kind != semantic::vhdl::ExpressionKind::slice
        || expression->vhdl->operands.size() != 3U
        || (expression->vhdl->range_direction == semantic::vhdl::WrittenRangeDirection::none)) {
        return std::nullopt;
    }
    const auto& source = *expression->vhdl;
    const auto left = hir_constant_integer(source.operands[1]);
    const auto right = hir_constant_integer(source.operands[2]);
    const auto prefix = hir_vhdl_shape(source.operands[0]);
    const auto prefix_width
        = hir_expression_width(source.operands[0], hir_process_scope_);
    if (!left || !right || !prefix || prefix->ranges.size() != 1U
        || !prefix->ranges.front() || !prefix_width || *prefix_width == 0U) {
        return std::nullopt;
    }
    const auto& range = *prefix->ranges.front();
    const auto descending = source.range_direction == semantic::vhdl::WrittenRangeDirection::downto;
    const auto count = range.descending
        ? range.left - range.right + 1
        : range.right - range.left + 1;
    const auto length = descending ? *left - *right + 1 : *right - *left + 1;
    const auto low = std::min(range.left, range.right);
    const auto high = std::max(range.left, range.right);
    if (count <= 0 || length <= 0 || descending != range.descending
        || *left < low || *left > high || *right < low || *right > high
        || *prefix_width % static_cast<std::size_t>(count) != 0U) {
        return std::nullopt;
    }
    const auto element = *prefix_width / static_cast<std::size_t>(count);
    // Bit 0 holds the element at the prefix's right bound.
    const auto right_position = range.descending ? *right - range.right
                                                 : range.right - *right;
    return HirConstantSelection {
        static_cast<std::size_t>(right_position) * element,
        static_cast<std::size_t>(length) * element,
    };
}

namespace {

    // A level of two static shapes, or of their elements, of different
    // lengths. Every element of an array has the same shape; the levels both
    // sides constrain are compared.
    template <typename Shape>
    [[nodiscard]] bool static_shapes_differ(const Shape& left, const Shape& right)
    {
        if (left.ranges.size() != right.ranges.size() || !left.complete()
            || !right.complete()) {
            return false;
        }
        const auto length = [](const std::int64_t from, const std::int64_t to,
                                const bool descending) {
            return std::max<std::int64_t>(
                descending ? from - to + 1 : to - from + 1, 0);
        };
        for (std::size_t dimension { }; dimension < left.ranges.size();
             ++dimension) {
            const auto& a = *left.ranges[dimension];
            const auto& b = *right.ranges[dimension];
            if (length(a.left, a.right, a.descending)
                != length(b.left, b.right, b.descending)) {
                return true;
            }
        }
        for (const auto& constraint : left.element_constraints) {
            const auto other = std::ranges::find(right.element_constraints,
                constraint.path, &ElementConstraint::path);
            if (other == right.element_constraints.end()
                || other->constraints.size() != constraint.constraints.size()) {
                continue;
            }
            for (std::size_t index { }; index < constraint.constraints.size();
                 ++index) {
                const auto& a = constraint.constraints[index];
                const auto& b = other->constraints[index];
                if (a.kind == RangeKind::array_index
                    && b.kind == RangeKind::array_index && a.left && a.right
                    && b.left && b.right
                    && length(*a.left, *a.right, a.descending)
                        != length(*b.left, *b.right, b.descending)) {
                    return true;
                }
            }
        }
        return false;
    }

} // namespace

bool Lowerer::hir_vhdl_shapes_differ(const semantic::ExpressionId left_id,
    const semantic::ExpressionId right_id) const
{
    const auto left = hir_vhdl_shape(left_id);
    const auto right = hir_vhdl_shape(right_id);
    return left && right && !left->ranges.empty()
        && static_shapes_differ(*left, *right);
}

bool Lowerer::hir_vhdl_value_misshaped(const semantic::ExpressionId value,
    const HirVhdlShape& expected) const
{
    const auto source = specialized_hir_unit_ != nullptr && value.valid()
        ? specialized_hir_unit_->find_expression(value)
        : std::nullopt;
    if (!source || source->vhdl == nullptr
        || source->vhdl->kind == semantic::vhdl::ExpressionKind::aggregate
        || source->vhdl->kind == semantic::vhdl::ExpressionKind::string_literal
        || !hir_vhdl_array_valued(value)) {
        return false;
    }
    const auto shape = hir_vhdl_shape(value);
    return shape && !shape->ranges.empty()
        && static_shapes_differ(*shape, expected);
}

bool Lowerer::hir_vhdl_value_misshaped(const semantic::ExpressionId value,
    const semantic::vhdl::SubtypeIndication& expected,
    const semantic::ScopeId scope) const
{
    const auto shape = hir_vhdl_subtype_shape(expected, scope);
    return shape && hir_vhdl_value_misshaped(value, *shape);
}

bool Lowerer::hir_vhdl_context_sized(
    const semantic::vhdl::SubtypeIndication& result) const
{
    // An unconstrained array result, or a record result an element of which
    // leaves its bounds open, takes its subtype from the call's context
    // (IEEE 1076-2019 4.2.1, 14.4.2.5).
    return result.unconstrained
        || hir_vhdl_partially_constrained_record(result);
}

bool Lowerer::hir_vhdl_partially_constrained_record(
    const semantic::vhdl::SubtypeIndication& subtype) const
{
    if (specialized_hir_unit_ == nullptr || subtype.executable_width
        || !subtype.type_mark.target.valid()) {
        return false;
    }
    const auto* definition = semantic::vhdl_base_type_definition(
        *specialized_hir_unit_, subtype.type_mark.target);
    return definition != nullptr
        && definition->form == semantic::vhdl::TypeForm::record;
}

std::optional<Lowerer::HirVhdlShape> Lowerer::hir_vhdl_record_value_shape(
    const semantic::ExpressionId value,
    const semantic::vhdl::SubtypeIndication& record,
    const semantic::ScopeId scope,
    const bool targets) const
{
    const auto expression = specialized_hir_unit_ != nullptr
        ? specialized_hir_unit_->find_expression(value)
        : std::nullopt;
    if (!expression || expression->vhdl == nullptr) {
        return std::nullopt;
    }
    // `T'(aggregate)` with T leaving element bounds open is shaped as its
    // aggregate (IEEE 1076-2008 9.3.5).
    if (expression->vhdl->kind == semantic::vhdl::ExpressionKind::call
        && expression->vhdl->operands.size() == 1U
        && expression->vhdl->marker
            == support::ExpressionMarker::vhdl_qualified) {
        const auto operand = specialized_hir_unit_->find_expression(
            expression->vhdl->operands.front());
        // The type mark alone says whether bounds stay open; the
        // expression's own subtype may carry a placeholder width.
        auto qualifier = hir_vhdl_expression_subtype(value);
        if (qualifier) {
            semantic::vhdl::SubtypeIndication mark;
            mark.type_mark = qualifier->type_mark;
            qualifier = hir_effective_vhdl_subtype(mark).value_or(mark);
        }
        if (operand && operand->vhdl != nullptr
            && operand->vhdl->kind == semantic::vhdl::ExpressionKind::aggregate
            && qualifier
            && hir_vhdl_partially_constrained_record(*qualifier)) {
            return hir_vhdl_record_value_shape(
                expression->vhdl->operands.front(), record, scope, targets);
        }
    }
    const auto& aggregate = *expression->vhdl;
    if (aggregate.kind != semantic::vhdl::ExpressionKind::aggregate) {
        return hir_vhdl_shape(value);
    }
    const auto effective = hir_effective_vhdl_subtype(record).value_or(
        record);
    const auto* definition = effective.type_mark.target.valid()
        ? semantic::vhdl_base_type_definition(
              *specialized_hir_unit_, effective.type_mark.target)
        : nullptr;
    if (definition == nullptr
        || definition->form != semantic::vhdl::TypeForm::record) {
        return std::nullopt;
    }
    HirVhdlShape result;
    std::size_t position { };
    for (const auto& association : aggregate.associations) {
        std::size_t index { position++ };
        if (!association.positional()) {
            const auto choice = association.choices.size() == 1U
                ? specialized_hir_unit_->find_expression(
                      association.choices.front())
                : std::nullopt;
            if (!choice || choice->vhdl == nullptr
                || choice->vhdl->kind
                    != semantic::vhdl::ExpressionKind::name) {
                return std::nullopt;
            }
            // The element the choice names: in a group of individual
            // associations of a record formal (6.5.7.1) the one analysis
            // stored for the association, else the choice's stored
            // position (9.3.3.2).
            const auto found = hir_vhdl_association_element(
                *specialized_hir_unit_, association,
                definition->record_elements,
                "lowerer_hir_vhdl_shape.cpp: hir_vhdl_record_value_shape");
            if (!found) {
                return std::nullopt;
            }
            index = *found;
        }
        if (index >= definition->record_elements.size()) {
            return std::nullopt;
        }
        const auto& element = definition->record_elements[index];
        const auto element_subtype
            = semantic::vhdl::constrained_element_subtype(
                effective, element);
        const auto element_effective = hir_effective_vhdl_subtype(
            element_subtype).value_or(element_subtype);
        // A level the type declares keeps its constraint.
        if (!hir_vhdl_context_sized(element_effective)) {
            continue;
        }
        // A target element is an object with its own shape; a value
        // element takes its open bounds from itself (9.3.3.2).
        const auto child = hir_vhdl_partially_constrained_record(
                               element_effective)
            ? hir_vhdl_record_value_shape(
                  association.value, element_subtype, scope, targets)
            : targets ? hir_vhdl_shape(association.value)
                      : hir_vhdl_contextual_shape(
                            association.value, element_subtype, scope);
        if (!child) {
            return std::nullopt;
        }
        append_constraints(result.element_constraints,
            { std::string { semantic::vhdl::record_element_identifier(element) } },
            *child);
    }
    return result;
}

std::optional<semantic::vhdl::SubtypeIndication>
Lowerer::hir_vhdl_aggregate_target_subtype(const semantic::ExpressionId target,
    const semantic::vhdl::SubtypeIndication& type,
    const semantic::ScopeId scope) const
{
    // The shape of a target: an object's own, or for a record aggregate the
    // shapes of the targets its elements associate (9.3.3.1, 9.3.3.2).
    const auto shape = hir_vhdl_record_value_shape(target, type, scope, true);
    if (!shape) {
        return std::nullopt;
    }
    auto subtype = type;
    apply_hir_vhdl_shape(subtype, *shape, scope);
    const auto width = vhdl_subtype_width(subtype);
    return width && *width != 0U ? std::optional { std::move(subtype) }
                                 : std::nullopt;
}

semantic::CompiledDesignResolver Lowerer::hir_resolver() const
{
    semantic::CompiledDesignResolver resolver { *specialized_hir_unit_ };
    // In a callable body a bound may depend on its formals' actuals
    // (IEEE 1076-2008 5.3.2.2), which the lowerer's frame knows.
    if (active_hir_callable_ && !hir_boundary_fallback_active_) {
        if (!hir_boundary_fallback_.bound) {
            hir_boundary_fallback_.descending
                = [this](const semantic::vhdl::RangeConstraint& range) {
                      struct ActiveGuard {
                          bool& active;
                          ~ActiveGuard() { active = false; }
                      } guard { hir_boundary_fallback_active_ };
                      hir_boundary_fallback_active_ = true;
                      ++hir_boundary_fallback_calls_;
                      const auto descending
                          = hir_vhdl_range_direction(range);
                      if (descending) {
                          ++hir_boundary_fallback_folds_;
                      }
                      return descending;
                  };
            hir_boundary_fallback_.bound
                = [this](const semantic::ExpressionId expression) {
                      struct ActiveGuard {
                          bool& active;
                          ~ActiveGuard() { active = false; }
                      } guard { hir_boundary_fallback_active_ };
                      hir_boundary_fallback_active_ = true;
                      ++hir_boundary_fallback_calls_;
                      // A STD_ULOGIC bound is its position, not the BIT
                      // encoding of '0' and '1' (R62-1: a function's
                      // local of `std_ulogic range g to '-'`).
                      auto value = hir_vhdl_logic9_position(expression);
                      if (!value) {
                          value = hir_constant_integer(expression);
                      }
                      if (value) {
                          ++hir_boundary_fallback_folds_;
                      }
                      return value;
                  };
        }
        resolver.set_boundary_fallback(&hir_boundary_fallback_);
    }
    return resolver;
}

} // namespace fsim::elaboration
