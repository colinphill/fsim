// SPDX-License-Identifier: Apache-2.0
// VHDL records with an element whose index ranges each object supplies
// (IEEE 1076-2008 5.3.3), designated by access values. An object is an
// aggregate container with one member per element in declaration order: a
// packed value for an element of static layout, and a shaped container (see
// lowerer_hir_vhdl_shaped.cpp) for an open array or another such record.
#include "lowerer_internal.hpp"

#include "../semantic/vhdl_index_subtype.hpp"

#include "fsim/support/vhdl_identifier.hpp"

#include <cstdlib>
#include <iostream>
#include <limits>
#include <memory>
#include <unordered_set>
#include <utility>

namespace fsim::elaboration {
namespace {

// Names why a shaped record operation was not lowered, under
// FSIM_HIR_LOWER_TRACE_FAILURES.
template <typename Result>
Result record_rejected(const std::string_view reason, Result result)
{
    if (elaboration_detail::trace_lowering_failures()) {
        std::cerr << "[fsim-hir-lower] vhdl-shaped-record-rejected " << reason
                  << '\n';
    }
    return result;
}

// An access handle or a static element of unknown value domain is held in
// two-state bits.
frontend::ValueDomain packed_member_domain(const frontend::ValueDomain domain)
{
    return domain == frontend::ValueDomain::Unknown
        ? frontend::ValueDomain::Bit2
        : domain;
}

} // namespace

// Selects the element at `position` of the record `path` denotes (IEEE
// 1076-2008 8.3); the members are the record's elements in order.
bool Lowerer::select_hir_vhdl_shaped_record_element(
    HirVhdlShapedRecordPath& path, const std::optional<std::size_t> position)
{
    if (!path.shaped || path.shaped->members.empty() || !position
        || *position >= path.shaped->members.size()) {
        return false;
    }
    const auto& members = path.shaped->members;
    path.members.push_back(static_cast<std::uint32_t>(*position));
    path.owner = path.shaped;
    path.member = &members[*position];
    path.shaped = members[*position].shaped;
    return true;
}

std::optional<Lowerer::HirVhdlShapedProfile>
Lowerer::hir_vhdl_shaped_record_profile(
    const semantic::vhdl::SubtypeIndication& subtype) const
{
    if (specialized_hir_unit_ == nullptr || !subtype.type_mark.target.valid()) {
        return std::nullopt;
    }
    const auto* definition = semantic::vhdl_base_type_definition(
        *specialized_hir_unit_, subtype.type_mark.target);
    if (definition == nullptr
        || definition->form != semantic::vhdl::TypeForm::record
        || definition->record_elements.empty()) {
        return std::nullopt;
    }
    HirVhdlShapedProfile profile;
    profile.subtype = subtype;
    ContainerType heap;
    heap.element_kind = ContainerElementKind::Aggregate;
    heap.element_width = 0U;
    heap.associative = true;
    heap.index_width = 32U;
    heap.two_state_indices = true;
    heap.element_nominal_type = subtype.type_mark.spelling;
    heap.element_builtin_nominal = subtype.type_mark.builtin_declaration;
    bool shaped { };
    for (const auto& element : definition->record_elements) {
        HirVhdlShapedMember member;
        member.name = element.name;
        member.step = semantic::vhdl::record_element_identifier(element);
        member.subtype = semantic::vhdl_constrained_member_subtype(
            *specialized_hir_unit_, subtype, element.subtype, member.step);
        const auto effective = hir_effective_vhdl_subtype(member.subtype);
        const auto width = effective ? vhdl_subtype_width(*effective)
                                     : std::nullopt;
        ContainerType member_type;
        // An open element has no layout of its own, whatever width its
        // element subtype reports (5.3.2.2).
        if (width && !effective->unconstrained
            && *width <= std::numeric_limits<std::uint32_t>::max()) {
            member.width = *width;
            member.domain = packed_member_domain(
                vhdl_value_domain(effective->domain));
            member.signed_value = effective->signed_value;
            // Each element starts at its subtype's default (6.4.2.3).
            const auto initial = hir_vhdl_default_value(
                *effective, *width, 0U, true);
            member.initial = initial && initial->width() == *width
                ? *initial
                : member.domain == frontend::ValueDomain::Logic9
                ? PackedLogic4::from_logic9_msb_string(std::string(*width, 'U'))
                : PackedLogic4(*width, Logic4::zero);
            member_type.element_kind = ContainerElementKind::Packed;
            member_type.element_width = static_cast<std::uint32_t>(*width);
            member_type.two_state = member.domain != frontend::ValueDomain::Logic4
                && member.domain != frontend::ValueDomain::Logic9;
            // A nine-valued element keeps its 'U' (6.4.2.3, 16.7).
            member_type.logic9_elements
                = member.domain == frontend::ValueDomain::Logic9;
            member_type.signed_elements = member.signed_value;
            member_type.fixed = true;
            member_type.dimensions = { { 0, 0 } };
        } else {
            auto nested = hir_vhdl_shaped_record_profile(member.subtype);
            if (!nested) {
                nested = hir_vhdl_shaped_profile(member.subtype, true, true);
            }
            if (!nested) {
                return std::nullopt;
            }
            member_type = nested->type;
            member.shaped = std::make_shared<const HirVhdlShapedProfile>(
                std::move(*nested));
            shaped = true;
        }
        heap.element_types.push_back(std::move(member_type));
        heap.member_names.push_back(element.name);
        profile.members.push_back(std::move(member));
    }
    const auto value_type = shaped
        ? runtime::simir::nested_element_container_type(heap)
        : std::nullopt;
    if (!value_type) {
        return std::nullopt;
    }
    profile.type = *value_type;
    profile.heap_type = std::move(heap);
    return profile;
}

std::optional<Lowerer::HirVhdlShapedRecordPath>
Lowerer::hir_vhdl_shaped_record_name_path(
    const semantic::ExpressionId expression_id,
    const std::string_view text) const
{
    const auto declaration_id = hir_referenced_declaration(expression_id);
    const auto declaration = declaration_id
        ? specialized_hir_unit_->find_declaration(*declaration_id)
        : std::nullopt;
    if (!declaration || declaration->vhdl == nullptr
        || !declaration->vhdl->subtype) {
        return std::nullopt;
    }
    // A shaped record object itself, or the record its access value
    // designates.
    const auto object = hir_vhdl_shaped_locals_.find(declaration_id->value());
    const bool record_object = object != hir_vhdl_shaped_locals_.end()
        && !object->second.profile.members.empty()
        && !object->second.heap_handle
        && !object->second.heap_handle_declaration
        && !object->second.record_container;
    const auto* access = record_object
        ? nullptr
        : hir_vhdl_access_type_definition(*declaration->vhdl->subtype);
    auto root = record_object ? std::optional { object->second.profile }
        : access != nullptr   ? hir_vhdl_shaped_heap_profile(*access)
                              : std::nullopt;
    if (!root || root->members.empty()) {
        return std::nullopt;
    }
    const auto expression = specialized_hir_unit_->find_expression(
        expression_id);
    if (!expression || expression->vhdl == nullptr) {
        return std::nullopt;
    }
    // The suffixes after the object's own name (8.3, 8.1), as analysis
    // stored them (VHDL HIR schema 38; gate BE H6): `p.all.e` and `p.e` of
    // an access object both select e of the designated record.
    verify_hir_vhdl_stored_suffixes(*expression->vhdl,
        "hir_vhdl_shaped_record_name_path");
    auto suffixes = hir_vhdl_stored_suffixes(*expression->vhdl);
    std::size_t first { };
    if (!record_object && !suffixes.empty() && suffixes.front().all) {
        first = 1U;
    }
    if (first >= suffixes.size()) {
        return std::nullopt;
    }
    // Verify mode: the spelled element names the stored positions check.
    const auto parts = semantic::lookup_verify_enabled()
        ? support::split_vhdl_selected_name(text)
        : std::vector<std::string_view> { };
    const auto object_parts = static_cast<std::size_t>(
        expression->vhdl->referenced_name->object_parts);
    HirVhdlShapedRecordPath path;
    if (record_object) {
        path.record = object->second.container;
    } else {
        path.handle_declaration = *declaration_id;
    }
    path.access_type = access;
    path.shaped = std::make_shared<const HirVhdlShapedProfile>(
        std::move(*root));
    for (auto suffix = first; suffix < suffixes.size(); ++suffix) {
        // The element the suffix selects: the position typing stored
        // (F-K-V111e, 8.3); a later `all` leaves the shaped record.
        if (suffixes[suffix].all) {
            return std::nullopt;
        }
        const auto stored = suffixes[suffix].position;
        const auto position = path.shaped
                && stored < path.shaped->members.size()
            ? std::optional<std::size_t> { stored }
            : std::nullopt;
        if (path.shaped && semantic::lookup_verify_enabled()
            && object_parts + suffix < parts.size()) {
            verify_hir_vhdl_element_position(path.shaped->members,
                [](const HirVhdlShapedMember& member) -> std::string_view {
                    return member.name;
                },
                parts[object_parts + suffix], position,
                "lowerer_hir_vhdl_shaped_record.cpp: "
                "hir_vhdl_shaped_record_name_path");
        }
        if (!select_hir_vhdl_shaped_record_element(path, position)) {
            return std::nullopt;
        }
    }
    return path;
}

std::optional<Lowerer::HirVhdlShapedRecordPath>
Lowerer::hir_vhdl_shaped_record_path(
    const semantic::ExpressionId expression_id) const
{
    if (specialized_hir_unit_ == nullptr || !hir_vhdl_shaped_active()) {
        return std::nullopt;
    }
    const auto expression = specialized_hir_unit_->find_expression(
        expression_id);
    if (!expression || expression->vhdl == nullptr) {
        return std::nullopt;
    }
    const auto& source = *expression->vhdl;
    // A selected name typing read as an object (8.3; Name::part_count).
    if (source.kind == semantic::vhdl::ExpressionKind::name
        && source.referenced_name
        && source.referenced_name->part_count > 1U) {
        return hir_vhdl_shaped_record_name_path(expression_id, source.text);
    }
    if (source.kind != semantic::vhdl::ExpressionKind::call
        || source.operands.size() != 1U) {
        return std::nullopt;
    }
    // The object an access value designates (`p.all`, or `p` as the prefix
    // of a selected name, 8.1).
    const auto designated = [&](const semantic::ExpressionId handle)
        -> std::optional<HirVhdlShapedRecordPath> {
        const auto subtype = hir_vhdl_expression_subtype(handle);
        const auto* access = subtype
            ? hir_vhdl_access_type_definition(*subtype)
            : nullptr;
        auto root = access != nullptr ? hir_vhdl_shaped_heap_profile(*access)
                                      : std::nullopt;
        if (!root || root->members.empty()) {
            return std::nullopt;
        }
        HirVhdlShapedRecordPath path;
        path.handle = handle;
        path.access_type = access;
        path.shaped = std::make_shared<const HirVhdlShapedProfile>(
            std::move(*root));
        return path;
    };
    if (source.marker == support::ExpressionMarker::vhdl_dereference) {
        return designated(source.operands.front());
    }
    if (source.marker != support::ExpressionMarker::vhdl_member) {
        return std::nullopt;
    }
    auto path = hir_vhdl_shaped_record_path(source.operands.front());
    // `r.e` of a shaped record object `r` (8.3).
    if (!path || !path->shaped) {
        if (const auto* object = hir_vhdl_shaped_name(source.operands.front());
            object != nullptr && !object->profile.members.empty()
            && !object->heap_handle && !object->heap_handle_declaration
            && !object->record_container) {
            path.emplace();
            path->record = object->container;
            path->shaped = std::make_shared<const HirVhdlShapedProfile>(
                object->profile);
        }
    }
    if (!path || !path->shaped) {
        path = designated(source.operands.front());
    }
    // The element the node's stored element simple name names, by lexical
    // identity (15.4.3); the members are the record type's elements in
    // order (5.3.3).
    std::optional<std::size_t> position;
    if (path && path->shaped
        && path->shaped->subtype.type_mark.target.valid()) {
        const auto* const definition = semantic::vhdl_base_type_definition(
            *specialized_hir_unit_, path->shaped->subtype.type_mark.target);
        if (definition != nullptr
            && definition->record_elements.size()
                == path->shaped->members.size()) {
            position = hir_vhdl_member_element(
                *definition, source.marker_argument);
        }
    }
    if (!path || !select_hir_vhdl_shaped_record_element(*path, position)) {
        return std::nullopt;
    }
    return path;
}

const Lowerer::HirVhdlShapedLocal* Lowerer::hir_vhdl_shaped_member_view(
    const semantic::ExpressionId expression_id,
    const HirVhdlShapedRecordPath& path) const
{
    if (!path.shaped || !path.shaped->members.empty()) {
        return nullptr;
    }
    auto& view = hir_vhdl_shaped_member_views_[expression_id.value()];
    view.profile = *path.shaped;
    view.heap_handle = path.handle;
    view.heap_handle_declaration = path.handle_declaration;
    view.access_type = path.access_type;
    view.heap_members = path.members;
    view.record_container = path.record;
    return &view;
}

std::optional<RegisterId> Lowerer::lower_hir_vhdl_shaped_handle(
    const HirVhdlShapedRecordPath& path,
    const HirVhdlAccessHeap& heap,
    const frontend::SourceSpan& span)
{
    std::optional<RegisterId> handle;
    if (path.handle) {
        handle = lower_hir_expression(*path.handle, 32U);
    } else if (path.handle_declaration) {
        const auto binding = hir_runtime_binding(
            *path.handle_declaration, hir_process_scope_, true);
        if (binding && binding->kind == HirRuntimeBindingKind::local
            && binding->local) {
            handle = binding->local;
        }
    }
    if (!handle) {
        return record_rejected("handle", std::optional<RegisterId> { });
    }
    emit_hir_vhdl_access_live_check(heap, *handle, span);
    return handle;
}

std::optional<std::pair<ContainerRegisterId, RegisterId>>
Lowerer::lower_hir_vhdl_shaped_record_root(
    const HirVhdlShapedRecordPath& path, const frontend::SourceSpan& span)
{
    // A record object's container is the aggregate itself: the index
    // register is ignored for an aggregate value.
    if (path.record) {
        return std::pair { *path.record,
            load_integer(0, 32U, frontend::ValueDomain::Bit2) };
    }
    if (path.access_type == nullptr) {
        return std::nullopt;
    }
    auto* heap = hir_vhdl_access_heap(*path.access_type, span);
    if (heap == nullptr || !heap->shaped) {
        return std::nullopt;
    }
    const auto handle = lower_hir_vhdl_shaped_handle(path, *heap, span);
    if (!handle) {
        return std::nullopt;
    }
    return std::pair { heap->objects, *handle };
}

std::optional<RegisterId> Lowerer::lower_hir_vhdl_shaped_record_read(
    const semantic::ExpressionId expression_id,
    const HirVhdlShapedRecordPath& path,
    const std::size_t expected_width,
    const frontend::SourceSpan& span)
{
    if (!path.shaped && path.member == nullptr) {
        return std::nullopt;
    }
    // A whole record needs its context's length (14.7.3.4).
    if (path.shaped && expected_width == 0U) {
        return record_rejected("record read width",
            std::optional<RegisterId> { });
    }
    const auto root = lower_hir_vhdl_shaped_record_root(path, span);
    if (!root) {
        return std::nullopt;
    }
    const auto [objects, handle] = *root;
    if (!path.shaped) {
        const auto& member = *path.member;
        const auto value = allocate_register(member.width, member.domain);
        process_.operations.emplace_back(ContainerAggregateRead {
            value, objects, handle, path.members, false });
        return expected_width != 0U && expected_width != member.width
            ? resize_register(value, expected_width, member.signed_value)
            : value;
    }
    const auto record = allocate_container_register(path.shaped->type);
    process_.operations.emplace_back(ContainerElementRead {
        record, objects, handle, false, path.members });
    const auto value = allocate_register(expected_width,
        packed_member_domain(hir_expression_domain(
            expression_id, hir_process_scope_)
                .value_or(frontend::ValueDomain::Unknown)));
    process_.operations.emplace_back(VhdlShaped {
        VhdlShapedOperation::to_packed,
        { },
        record,
        value,
        { },
        { },
        { },
        0U,
        VhdlShapedAttribute::length,
        static_cast<std::uint32_t>(expected_width),
        { },
    });
    return value;
}

bool Lowerer::lower_hir_vhdl_shaped_record_write(
    const HirVhdlShapedRecordPath& path,
    const semantic::ExpressionId value_id,
    const frontend::SourceSpan& span)
{
    if (!path.shaped && path.member == nullptr) {
        return false;
    }
    const auto root = lower_hir_vhdl_shaped_record_root(path, span);
    if (!root) {
        return false;
    }
    const auto [objects, handle] = *root;
    if (!path.shaped) {
        const auto& member = *path.member;
        auto value = lower_hir_expression(value_id, member.width);
        if (!value) {
            return false;
        }
        if (register_width(*value) != member.width) {
            value = resize_register(*value, member.width, member.signed_value);
        }
        process_.operations.emplace_back(ContainerAggregateWrite {
            objects, handle, *value, path.members, false });
        return true;
    }
    // A whole record keeps its elements' bounds; the value must match them
    // (10.6.2.1).
    const auto width = hir_expression_width(value_id, hir_process_scope_);
    if (!width || *width == 0U) {
        return record_rejected("record write width", false);
    }
    const auto value = lower_hir_expression(value_id, *width);
    if (!value) {
        return false;
    }
    const auto record = allocate_container_register(path.shaped->type);
    process_.operations.emplace_back(ContainerElementRead {
        record, objects, handle, false, path.members });
    process_.operations.emplace_back(VhdlShaped {
        VhdlShapedOperation::from_packed,
        record,
        { },
        *value,
        { },
        { },
        { },
        0U,
        VhdlShapedAttribute::length,
        0U,
        { },
    });
    process_.operations.emplace_back(ContainerElementWrite {
        objects, handle, record, false, path.members });
    return true;
}

std::optional<ContainerRegisterId> Lowerer::lower_hir_vhdl_shaped_create(
    const HirVhdlShapedProfile& profile,
    const semantic::vhdl::SubtypeIndication& shape)
{
    const auto container = allocate_container_register(profile.type);
    if (!profile.members.empty()) {
        // The index register is ignored for an aggregate value.
        const auto at = load_integer(0, 32U, frontend::ValueDomain::Bit2);
        for (std::size_t index { }; index < profile.members.size(); ++index) {
            const auto& member = profile.members[index];
            const std::vector<std::uint32_t> path {
                static_cast<std::uint32_t>(index)
            };
            if (!member.shaped) {
                const auto captured = hir_vhdl_captured_composite_default(
                    member.subtype, member.width, member.domain, member.initial, 1U);
                process_.operations.emplace_back(ContainerAggregateWrite {
                    container, at,
                    captured ? *captured : load_constant(member.initial, member.domain),
                    path, false });
                continue;
            }
            const auto nested = lower_hir_vhdl_shaped_create(*member.shaped,
                semantic::vhdl_constrained_member_subtype(
                    *specialized_hir_unit_, shape, member.subtype, member.step));
            if (!nested) {
                return std::nullopt;
            }
            process_.operations.emplace_back(ContainerElementWrite {
                container, at, *nested, false, path });
        }
        return container;
    }
    // An array takes the index ranges met first along its subtype chain,
    // then, for an array of open arrays, its element's (5.3.2.2).
    const auto index_ranges = [&](const semantic::vhdl::SubtypeIndication& subtype) {
        std::vector<semantic::vhdl::RangeConstraint> ranges;
        auto current = subtype;
        std::unordered_set<std::uint32_t> visited;
        for (;;) {
            for (const auto& constraint : current.constraints) {
                if (constraint.kind == semantic::vhdl::RangeKind::array_index) {
                    ranges.push_back(constraint);
                }
            }
            if (!ranges.empty() || !current.type_mark.target.valid()
                || !visited.insert(current.type_mark.target.value()).second) {
                break;
            }
            const auto type = specialized_hir_unit_->find_type(
                current.type_mark.target);
            if (!type || type->vhdl == nullptr
                || (type->vhdl->form != semantic::vhdl::TypeForm::subtype
                    && type->vhdl->form != semantic::vhdl::TypeForm::alias)) {
                break;
            }
            current = type->vhdl->base;
        }
        return ranges;
    };
    auto ranges = index_ranges(shape);
    if (profile.outer_rank != 0U) {
        const auto* array = shape.type_mark.target.valid()
            ? semantic::vhdl_base_type_definition(
                  *specialized_hir_unit_, shape.type_mark.target)
            : nullptr;
        if (array == nullptr || !array->element_subtype) {
            return record_rejected("create element",
                std::optional<ContainerRegisterId> { });
        }
        const auto inner = index_ranges(
            semantic::vhdl_constrained_member_subtype(
                *specialized_hir_unit_, shape, *array->element_subtype));
        ranges.insert(ranges.end(), inner.begin(), inner.end());
    }
    if (ranges.size() != profile.constraints.size()) {
        return record_rejected("create ranges",
            std::optional<ContainerRegisterId> { });
    }
    std::vector<RegisterId> bounds;
    std::vector<std::uint8_t> directions;
    const auto bound = [&](const std::optional<std::int64_t> constant,
                           const std::optional<semantic::ExpressionId> source)
        -> std::optional<RegisterId> {
        if (constant) {
            return load_integer(*constant, 64U, frontend::ValueDomain::Integer);
        }
        if (source) {
            const auto width = hir_expression_width(
                *source, hir_process_scope_).value_or(32U);
            // An enumeration bound is its position, unsigned (audit r50 S2:
            // `r2(a(lo to hi))` with BIT bounds '0' and '1' had length 0).
            const auto value = lower_hir_expression(*source, width);
            // STD_ULOGIC bounds stay refused when used (audit r51 F1).
            return value && (register_domain(*value) == frontend::ValueDomain::Bit2
                       || register_domain(*value) == frontend::ValueDomain::Boolean)
                ? discrete_position_register(*value)
                : value;
        }
        return std::nullopt;
    };
    for (const auto& range : ranges) {
        const auto left = bound(range.left, range.left_expression);
        const auto right = bound(range.right, range.right_expression);
        if (!left || !right) {
            return record_rejected("create bounds",
                std::optional<ContainerRegisterId> { });
        }
        bounds.push_back(*left);
        bounds.push_back(*right);
        const bool descending = range.direction_from_bounds
            ? hir_vhdl_range_direction(range)
                  .value_or(range.descending)
            : range.descending;
        directions.push_back(descending ? 1U : 0U);
    }
    process_.operations.emplace_back(VhdlShaped {
        VhdlShapedOperation::create,
        container,
        { },
        load_hir_vhdl_shaped_element_default(profile),
        std::move(bounds),
        std::move(directions),
        profile.type,
        0U,
        VhdlShapedAttribute::length,
        0U,
        { },
    });
    return container;
}

std::optional<std::vector<std::optional<semantic::ExpressionId>>>
Lowerer::hir_vhdl_shaped_record_aggregate_values(
    const HirVhdlShapedProfile& profile,
    const semantic::vhdl::Expression& aggregate) const
{
    using Values = std::vector<std::optional<semantic::ExpressionId>>;
    // Each element's value, by position, name or `others` (9.3.3.2).
    const auto& members = profile.members;
    Values values(members.size());
    std::size_t position { };
    for (const auto& association : aggregate.associations) {
        if (association.positional()) {
            if (position >= values.size()) {
                return std::nullopt;
            }
            values[position++] = association.value;
            continue;
        }
        if (association.choice_marker
            == support::ExpressionMarker::vhdl_others_choice) {
            for (auto& entry : values) {
                if (!entry) {
                    entry = association.value;
                }
            }
            continue;
        }
        // Each element-name choice: the position typing stored (F-K-V111e,
        // 9.3.3.2); a synthesized choice: the element it stores.
        std::vector<std::pair<std::string, std::optional<std::size_t>>> chosen;
        for (const auto choice_id : association.choices) {
            const auto choice
                = specialized_hir_unit_->find_expression(choice_id);
            if (!choice || choice->vhdl == nullptr
                || choice->vhdl->kind
                    != semantic::vhdl::ExpressionKind::name) {
                return std::nullopt;
            }
            const auto& stored = choice->vhdl->referenced_name;
            chosen.emplace_back(choice->vhdl->text,
                stored && stored->element_positions.size() == 1U
                    ? std::optional<std::size_t> {
                          stored->element_positions.front() }
                    : std::nullopt);
        }
        if (chosen.empty()) {
            chosen.emplace_back(association.choice_spelling,
                association.record_element
                    ? std::optional<std::size_t> { *association.record_element }
                    : std::nullopt);
        }
        for (auto& [name, index] : chosen) {
            if (index && *index >= members.size()) {
                index.reset();
            }
            verify_hir_vhdl_element_position(members,
                [](const HirVhdlShapedMember& member) -> std::string_view {
                    return member.name;
                },
                name, index,
                "lowerer_hir_vhdl_shaped_record.cpp: "
                "hir_vhdl_shaped_record_aggregate_values");
            if (!index) {
                return record_rejected("aggregate choice " + name,
                    std::optional<Values> { });
            }
            values[*index] = association.value;
        }
    }
    return values;
}

std::optional<ContainerRegisterId> Lowerer::lower_hir_vhdl_shaped_materialize(
    const HirVhdlShapedProfile& profile,
    const semantic::ExpressionId value_id,
    const frontend::SourceSpan& span)
{
    // A slice that runs the other way from its prefix is an error when it
    // is evaluated, a null one too (8.5; owner Q-R31-1).
    if (hir_vhdl_static_slice_direction_mismatch(value_id)) {
        lower_hir_vhdl_slice_direction_failure(value_id);
    }
    // A qualified expression or conversion whose type mark is the operand's
    // unconstrained array type is its operand, with its index range (9.3.5,
    // 9.3.6).
    if (const auto marked = specialized_hir_unit_->find_expression(value_id);
        profile.constraints.size() == 1U && profile.outer_rank == 0U
        && profile.element_domain != frontend::ValueDomain::String
        && marked && marked->vhdl != nullptr
        && marked->vhdl->kind == semantic::vhdl::ExpressionKind::call
        && (marked->vhdl->interpretation == semantic::vhdl::Interpretation::conversion
            || marked->vhdl->marker == support::ExpressionMarker::vhdl_qualified)
        && marked->vhdl->operands.size() == 1U) {
        if (const auto same = hir_vhdl_qualified_operand_value(value_id)) {
            return lower_hir_vhdl_shaped_materialize(profile, *same, span);
        }
        const auto operand = marked->vhdl->operands.front();
        const auto target = hir_vhdl_expression_subtype(value_id);
        const auto source_subtype = hir_vhdl_expression_subtype(operand);
        const auto effective = target ? hir_effective_vhdl_subtype(*target) : std::nullopt;
        const auto node = specialized_hir_unit_->find_expression(operand);
        // (A literal or aggregate takes its type from the mark.)
        const bool written = node && node->vhdl != nullptr
            && (node->vhdl->kind == semantic::vhdl::ExpressionKind::string_literal
                || node->vhdl->kind == semantic::vhdl::ExpressionKind::aggregate);
        if (effective && source_subtype && !written
            && hir_vhdl_indicated_index_constraint(*effective) == nullptr
            && hir_vhdl_same_nominal_array_type(
                *target, *source_subtype, marked->vhdl->scope)) {
            return lower_hir_vhdl_shaped_materialize(profile, operand, span);
        }
        // So is one to another array type that holds its elements alike.
        if (const auto converted = hir_vhdl_shaped_conversion(value_id, true);
            converted && hir_expression_width(operand, hir_process_scope_)
            && converted->second.type == profile.type) {
            const auto value = lower_hir_vhdl_shaped_materialize(
                converted->second, operand, span);
            if (value) {
                emit_hir_vhdl_shaped_conversion_check(
                    value_id, *value, converted->second, span);
            }
            return value;
        }
    }
    // A qualified expression whose type mark is a constrained array subtype
    // converts its operand to that subtype (IEEE 1076-2008 9.3.5): of equal
    // length, else the length error (assign), with the mark's index range
    // (audit r38 N9: `T24'(id(v8)(cn'RANGE))` kept its operand's null
    // range, no error).
    if (const auto qualified = specialized_hir_unit_->find_expression(value_id);
        vhdl_standard_ >= frontend::VhdlStandard::Vhdl2008
        && profile.constraints.size() == 1U && profile.outer_rank == 0U
        && profile.members.empty()
        && qualified && qualified->vhdl != nullptr
        && qualified->vhdl->kind == semantic::vhdl::ExpressionKind::call
        && qualified->vhdl->marker == support::ExpressionMarker::vhdl_qualified
        && qualified->vhdl->operands.size() == 1U) {
        const auto operand_id = qualified->vhdl->operands.front();
        const auto operand = specialized_hir_unit_->find_expression(operand_id);
        const auto declared = semantic::vhdl_marked_value_subtype(
            *specialized_hir_unit_, hir_resolver(), value_id);
        const auto effective = declared ? hir_effective_vhdl_subtype(*declared)
                                        : std::nullopt;
        const auto mark = effective && !effective->unconstrained
                && std::ranges::any_of(effective->constraints,
                    [](const semantic::vhdl::RangeConstraint& constraint) {
                        return constraint.kind == semantic::vhdl::RangeKind::array_index;
                    })
            ? hir_vhdl_subtype_shape(*effective, qualified->vhdl->scope)
            : std::nullopt;
        if (operand && operand->vhdl != nullptr
            && operand->vhdl->kind != semantic::vhdl::ExpressionKind::aggregate
            && operand->vhdl->kind != semantic::vhdl::ExpressionKind::string_literal
            && mark && mark->complete() && mark->ranges.size() == 1U
            && mark->ranges.front()) {
            const auto inner = lower_hir_vhdl_shaped_materialize(
                profile, operand_id, span);
            if (!inner) {
                return std::nullopt;
            }
            const auto& range = *mark->ranges.front();
            const auto converted = allocate_container_register(profile.type);
            process_.operations.emplace_back(VhdlShaped {
                VhdlShapedOperation::create,
                converted,
                { },
                load_hir_vhdl_shaped_element_default(profile),
                { load_integer(range.left, 64U, frontend::ValueDomain::Integer),
                    load_integer(range.right, 64U, frontend::ValueDomain::Integer) },
                { static_cast<std::uint8_t>(range.descending ? 1U : 0U) },
                profile.type,
                0U,
                VhdlShapedAttribute::length,
                0U,
                { },
            });
            process_.operations.emplace_back(VhdlShaped {
                VhdlShapedOperation::assign,
                converted,
                *inner,
                { },
                { },
                { },
                { },
                0U,
                VhdlShapedAttribute::length,
                0U,
                { },
            });
            return converted;
        }
    }
    // A qualified expression denotes its operand's value (9.3.5).
    auto value = value_id;
    for (;;) {
        const auto qualified = specialized_hir_unit_->find_expression(value);
        if (!qualified || qualified->vhdl == nullptr
            || qualified->vhdl->kind != semantic::vhdl::ExpressionKind::call
            || qualified->vhdl->marker
                != support::ExpressionMarker::vhdl_qualified
            || qualified->vhdl->operands.size() != 1U) {
            break;
        }
        value = qualified->vhdl->operands.front();
    }
    const auto source = specialized_hir_unit_->find_expression(value);
    if (!source || source->vhdl == nullptr) {
        return std::nullopt;
    }
    const auto from_packed = [&](const ContainerRegisterId container,
                                 const RegisterId packed) {
        process_.operations.emplace_back(VhdlShaped {
            VhdlShapedOperation::from_packed,
            container,
            { },
            packed,
            { },
            { },
            { },
            0U,
            VhdlShapedAttribute::length,
            0U,
            { },
        });
    };
    if (!profile.members.empty()) {
        // A record aggregate: each element's value supplies its ranges
        // (9.3.3.2).
        if (source->vhdl->kind == semantic::vhdl::ExpressionKind::aggregate) {
            const auto& members = profile.members;
            const auto associated = hir_vhdl_shaped_record_aggregate_values(
                profile, *source->vhdl);
            if (!associated) {
                return std::nullopt;
            }
            const auto& values = *associated;
            const auto container = allocate_container_register(profile.type);
            const auto at = load_integer(0, 32U, frontend::ValueDomain::Bit2);
            for (std::size_t index { }; index < members.size(); ++index) {
                const auto& member = members[index];
                if (!values[index]) {
                    return record_rejected("aggregate element " + member.name,
                        std::optional<ContainerRegisterId> { });
                }
                const std::vector<std::uint32_t> path {
                    static_cast<std::uint32_t>(index)
                };
                if (member.shaped) {
                    const auto nested = lower_hir_vhdl_shaped_materialize(
                        *member.shaped, *values[index], span);
                    if (!nested) {
                        return std::nullopt;
                    }
                    process_.operations.emplace_back(ContainerElementWrite {
                        container, at, *nested, false, path });
                    continue;
                }
                const auto element = specialized_hir_unit_->find_expression(
                    *values[index]);
                const auto context = hir_effective_vhdl_subtype(member.subtype)
                    .value_or(member.subtype);
                auto lowered = element && element->vhdl != nullptr
                        && element->vhdl->kind
                            == semantic::vhdl::ExpressionKind::aggregate
                    ? lower_hir_vhdl_aggregate(
                          *values[index], member.width, &context)
                    : lower_hir_expression(*values[index], member.width);
                if (!lowered) {
                    return std::nullopt;
                }
                if (register_width(*lowered) != member.width) {
                    lowered = resize_register(
                        *lowered, member.width, member.signed_value);
                }
                process_.operations.emplace_back(ContainerAggregateWrite {
                    container, at, *lowered, path, false });
            }
            return container;
        }
        // A designated record: its value, ranges included.
        if (const auto path = hir_vhdl_shaped_record_path(value);
            path && path->shaped && path->shaped->type == profile.type) {
            const auto root = lower_hir_vhdl_shaped_record_root(*path, span);
            if (!root) {
                return std::nullopt;
            }
            const auto container = allocate_container_register(profile.type);
            process_.operations.emplace_back(ContainerElementRead {
                container, root->first, root->second, false, path->members });
            return container;
        }
        // A shaped record object: its value, ranges included.
        if (const auto* object = hir_vhdl_shaped_name(value);
            object != nullptr && object->profile.type == profile.type
            && !object->profile.members.empty()) {
            const auto bound = bind_hir_vhdl_shaped(*object, span);
            if (!bound) {
                return std::nullopt;
            }
            const auto container = allocate_container_register(profile.type);
            process_.operations.emplace_back(CopyContainerRegister {
                container, bound->local.container });
            return container;
        }
        // A packed record value: its own shape gives the open elements'
        // ranges (1076-2019 6.4.2.2).
        const auto shape = hir_vhdl_record_value_shape(
            value, profile.subtype, source->vhdl->scope);
        const auto width = hir_expression_width(value, hir_process_scope_);
        if (!shape || !width || *width == 0U) {
            return record_rejected("record value shape",
                std::optional<ContainerRegisterId> { });
        }
        auto shaped_subtype = profile.subtype;
        apply_hir_vhdl_shape(shaped_subtype, *shape, source->vhdl->scope);
        const auto container = lower_hir_vhdl_shaped_create(
            profile, shaped_subtype);
        const auto packed = container
            ? lower_hir_expression(value, *width)
            : std::nullopt;
        if (!packed) {
            return std::nullopt;
        }
        from_packed(*container, *packed);
        return container;
    }
    // A slice whose bounds are known only at run time has the slice's own
    // index range (8.5): the prefix's value is sliced when it is evaluated.
    // So does a slice by a range attribute (`f(x'RANGE)`), and a slice of
    // such a slice, whose own bounds are static (`f(x'RANGE)(3 to 3)`):
    // its bounds are positions in the inner slice's index range, which run
    // time gives (audit r36 F2).
    const auto written_slice = [&](const semantic::vhdl::Expression& node) {
        return node.kind == semantic::vhdl::ExpressionKind::slice
            && node.operands.size() == 3U
            && node.range_direction != semantic::vhdl::WrittenRangeDirection::none;
    };
    const auto range_slice = [&](const semantic::vhdl::Expression& node) {
        return node.kind == semantic::vhdl::ExpressionKind::index
            && node.interpretation == semantic::vhdl::Interpretation::slice
            && node.operands.size() == 2U;
    };
    const auto runtime_shape = [&](const semantic::ExpressionId id) {
        const auto shape = hir_vhdl_shape(id);
        return !shape || !shape->complete();
    };
    const auto runtime_slice_prefix = [&] {
        const auto prefix = specialized_hir_unit_->find_expression(
            source->vhdl->operands[0]);
        return prefix && prefix->vhdl != nullptr
            && (written_slice(*prefix->vhdl) || range_slice(*prefix->vhdl))
            && runtime_shape(source->vhdl->operands[0]);
    };
    if ((written_slice(*source->vhdl) || range_slice(*source->vhdl))
        // One index range, or the outer range of an array of unconstrained
        // arrays (UVVM axistream_vvc's `v_cmd.data_array(0 to n-1)`): the
        // slice keeps the element's ranges.
        && ((profile.constraints.size() == 1U && profile.outer_rank == 0U)
            || (profile.constraints.size() == 2U && profile.outer_rank == 1U))
        && (runtime_shape(value) || runtime_slice_prefix()
            // A slice of a function's result whose range only its value
            // gives (audit r36 O3).
            || hir_vhdl_shaped_call_result_slice(value).has_value())) {
        return lower_hir_vhdl_shaped_dynamic_slice(value, profile, span);
    }
    // A STRING value whose bounds no static subtype gives.
    if (const auto string_value = lower_hir_vhdl_shaped_string_value(
            profile, value, span)) {
        return *string_value;
    }
    // A call whose result has the bounds of the value its function
    // returns (4.2.1): that value, as the call gives it.
    if (const auto call = hir_vhdl_shaped_call_profile(value);
        call && call->type == profile.type) {
        return lower_hir_vhdl_shaped_call(value, *call);
    }
    if (profile.outer_rank == 1U && profile.constraints.size() == 2U) {
        if (const auto call = hir_vhdl_shaped_call_profile(value, true);
            call && call->type == profile.type) {
            return lower_hir_vhdl_shaped_call(value, *call);
        }
    }
    // `(l to r => e)` with bounds known only at run time, an element of a
    // record aggregate (9.3.3.3): the element's type is the profile's.
    if (source->vhdl->kind == semantic::vhdl::ExpressionKind::aggregate
        && profile.members.empty() && profile.constraints.size() == 1U
        && profile.outer_rank == 0U
        && hir_vhdl_single_dynamic_range_aggregate(*source->vhdl)) {
        auto saved = std::exchange(hir_vhdl_shaped_context_profile_, profile);
        ++hir_vhdl_shaped_generation_;
        const auto shaped = lower_hir_vhdl_shaped_container(value, span);
        hir_vhdl_shaped_context_profile_ = std::move(saved);
        ++hir_vhdl_shaped_generation_;
        if (shaped && shaped->second.type == profile.type) {
            return shaped->first;
        }
    }
    // An array: another shaped value, or a packed one with its own ranges.
    if (hir_vhdl_shaped_value_profile(value)) {
        const auto shaped = lower_hir_vhdl_shaped_container(value, span);
        if (shaped && hir_vhdl_shaped_packed_rows(profile, shaped->second)) {
            return lower_hir_vhdl_shaped_open_packed_rows(
                profile, shaped->first, shaped->second, span);
        }
        if (!shaped || shaped->second.type != profile.type) {
            return std::nullopt;
        }
        const auto container = allocate_container_register(profile.type);
        process_.operations.emplace_back(CopyContainerRegister {
            container, shaped->first });
        return container;
    }
    // A literal or aggregate takes its open ranges from itself (9.3.2,
    // 9.3.3.3).
    const bool contextual
        = source->vhdl->kind == semantic::vhdl::ExpressionKind::aggregate
        || source->vhdl->kind == semantic::vhdl::ExpressionKind::string_literal;
    if (const auto shape = contextual
            // (Of a qualified one, the mark's context: 9.3.5.)
            ? hir_vhdl_contextual_shape(
                  value_id, profile.subtype, source->vhdl->scope)
            : hir_vhdl_shape(value);
        shape && shape->complete()
        && (profile.outer_rank != 0U
            || shape->ranges.size() == profile.constraints.size())) {
        auto shaped_subtype = profile.subtype;
        apply_hir_vhdl_shape(shaped_subtype, *shape, source->vhdl->scope);
        const auto effective = hir_effective_vhdl_subtype(shaped_subtype)
            .value_or(shaped_subtype);
        const auto width = vhdl_subtype_width(effective);
        // A null array has no elements to write (5.3.2.2).
        const bool null_value = shape->null() || (width && *width == 0U);
        const auto container = width || null_value
            ? lower_hir_vhdl_shaped_create(profile, shaped_subtype)
            : std::nullopt;
        // Its value is still evaluated, so the functions it calls run
        // (IEEE 1076-2008 9.3.4, 10.5.2.1; F-K-V125).
        if (container && null_value) {
            if (!lower_hir_vhdl_discarded_value(value)) {
                return std::nullopt;
            }
            return container;
        }
        auto packed = !container ? std::nullopt
            : source->vhdl->kind == semantic::vhdl::ExpressionKind::aggregate
            ? lower_hir_vhdl_aggregate(value, *width, &effective)
            : lower_hir_expression(value, *width);
        if (!packed || register_width(*packed) != *width) {
            return record_rejected("array value",
                std::optional<ContainerRegisterId> { });
        }
        from_packed(*container,
            conform_hir_vhdl_shaped_domain(*packed, profile.element_domain));
        return container;
    }
    // An operation whose length is static and whose range only run time gives
    // (`v(n + 2 downto n) xor m`, 9.2.2).
    if (const auto applied = semantic::vhdl::applied_operator(*source->vhdl);
        applied.application == semantic::vhdl::OperatorApplication::predefined
        && profile.constraints.size() == 1U && profile.outer_rank == 0U) {
        const auto symbol = semantic::vhdl::operator_of_predefined(
            applied.operation, source->vhdl->operands.size());
        if (support::is_logical(symbol) || symbol == support::VhdlOperator::not_) {
            return lower_hir_vhdl_shaped_logical(value, profile, span);
        }
        // A shift's elements in its left operand's index range (9.2.4).
        if (const auto operand = support::is_shift(symbol)
                ? hir_vhdl_qualified_operand_value(value, true) : std::nullopt) {
            const auto container = lower_hir_vhdl_shaped_materialize(profile, *operand, span);
            const auto shifted = container
                ? lower_hir_vhdl_shaped_value(value, profile, std::nullopt) : std::nullopt;
            if (!shifted) {
                return std::nullopt;
            }
            const auto result = allocate_container_register(profile.type);
            process_.operations.emplace_back(CopyContainerRegister { result, *container });
            from_packed(result, *shifted);
            return result;
        }
    }
    // A one-dimensional literal or aggregate: its own index range (9.3.2,
    // 9.3.3.3).
    if (profile.constraints.size() != 1U) {
        return record_rejected("array value shape",
            std::optional<ContainerRegisterId> { });
    }
    const auto packed = lower_hir_vhdl_shaped_value(value, profile, std::nullopt);
    if (!packed) {
        return std::nullopt;
    }
    const auto range = hir_vhdl_shaped_packed_range(
        profile, value, register_width(*packed));
    const auto container = allocate_container_register(profile.type);
    process_.operations.emplace_back(VhdlShaped {
        VhdlShapedOperation::create,
        container,
        { },
        load_hir_vhdl_shaped_element_default(profile),
        {
            load_integer(range.left, 64U, frontend::ValueDomain::Integer),
            load_integer(range.right, 64U, frontend::ValueDomain::Integer),
        },
        { static_cast<std::uint8_t>(range.descending ? 1U : 0U) },
        profile.type,
        0U,
        VhdlShapedAttribute::length,
        0U,
        { },
    });
    from_packed(container, *packed);
    return container;
}

std::optional<Lowerer::HirVhdlShapedProfile>
Lowerer::hir_vhdl_shaped_record_base_profile(
    const semantic::vhdl::SubtypeIndication& subtype) const
{
    if (specialized_hir_unit_ == nullptr) {
        return std::nullopt;
    }
    // The record type itself, past the subtypes that constrain it: every
    // object of the type has the same elements, each open element's ranges
    // its own (5.3.3), whatever subtype it is declared with.
    auto current = subtype;
    std::unordered_set<std::uint32_t> visited;
    for (;;) {
        if (!current.type_mark.target.valid()
            || !visited.insert(current.type_mark.target.value()).second) {
            return std::nullopt;
        }
        const auto type = specialized_hir_unit_->find_type(
            current.type_mark.target);
        if (!type || type->vhdl == nullptr) {
            return std::nullopt;
        }
        if (type->vhdl->form == semantic::vhdl::TypeForm::record) {
            break;
        }
        if (type->vhdl->form != semantic::vhdl::TypeForm::subtype
            && type->vhdl->form != semantic::vhdl::TypeForm::alias) {
            return std::nullopt;
        }
        current = type->vhdl->base;
    }
    semantic::vhdl::SubtypeIndication open;
    open.type_mark = current.type_mark;
    open.domain = current.domain;
    open.unconstrained = true;
    return hir_vhdl_shaped_record_profile(open);
}

std::optional<Lowerer::HirVhdlShapedProfile>
Lowerer::hir_vhdl_shaped_record_formal_profile(
    const semantic::DeclarationId formal,
    const semantic::ExpressionId actual,
    const bool runtime_shape) const
{
    const auto declaration = specialized_hir_unit_ != nullptr
        ? specialized_hir_unit_->find_declaration(formal)
        : std::nullopt;
    if (!declaration || declaration->vhdl == nullptr
        || !declaration->vhdl->subtype
        || declaration->vhdl->object_class
            == semantic::vhdl::ObjectClass::signal
        || declaration->vhdl->object_class
            == semantic::vhdl::ObjectClass::file) {
        return std::nullopt;
    }
    // A formal whose record subtype leaves an element's index ranges open
    // takes them from its actual (5.3.2.2 e) 3), 4.2.2.2).
    const auto subtype = hir_effective_vhdl_subtype(
        *declaration->vhdl->subtype);
    if (!subtype || !hir_vhdl_partially_constrained_record(*subtype)) {
        return std::nullopt;
    }
    auto profile = hir_vhdl_shaped_record_base_profile(
        *declaration->vhdl->subtype);
    if (!profile || runtime_shape) {
        return profile;
    }
    // Ranges known only at run time: those of a shaped record object.
    if (const auto* object = hir_vhdl_shaped_name(actual);
        object != nullptr && !object->profile.members.empty()) {
        return object->profile.type == profile->type ? profile
                                                      : std::nullopt;
    }
    // An aggregate takes its elements' ranges from their values (9.3.3.2),
    // which the formal's open subtype cannot give a packed layout; a
    // qualified one whose type mark leaves them open, when they do not
    // fold.
    auto value = actual;
    bool qualified { };
    for (;;) {
        const auto expression = specialized_hir_unit_->find_expression(value);
        if (!expression || expression->vhdl == nullptr
            || expression->vhdl->kind != semantic::vhdl::ExpressionKind::call
            || expression->vhdl->marker
                != support::ExpressionMarker::vhdl_qualified
            || expression->vhdl->operands.size() != 1U) {
            break;
        }
        value = expression->vhdl->operands.front();
        qualified = true;
    }
    const auto expression = specialized_hir_unit_->find_expression(value);
    if (!expression || expression->vhdl == nullptr
        || expression->vhdl->kind != semantic::vhdl::ExpressionKind::aggregate
        || (qualified
            && hir_vhdl_record_value_shape(
                actual, *subtype, expression->vhdl->scope))) {
        return std::nullopt;
    }
    return profile;
}

std::optional<Lowerer::HirVhdlShapedProfile>
Lowerer::hir_vhdl_shaped_record_object_profile(
    const semantic::vhdl::Declaration& declaration) const
{
    if ((declaration.form != semantic::vhdl::DeclarationForm::variable
            && declaration.form != semantic::vhdl::DeclarationForm::constant)
        || declaration.object_class == semantic::vhdl::ObjectClass::signal
        || !declaration.subtype) {
        return std::nullopt;
    }
    auto profile = hir_vhdl_shaped_record_base_profile(*declaration.subtype);
    if (!profile) {
        return std::nullopt;
    }
    // Each open array element takes the index ranges met first along the
    // declared subtype's chain (5.3.2.2, 6.4.2.3); one whose bounds do not
    // fold makes the object's shape a value of its elaboration (14.4.2.5).
    bool runtime { };
    const auto folds = [&](const std::optional<std::int64_t> constant,
                           const std::optional<semantic::ExpressionId> source) {
        return constant.has_value()
            || (source && hir_constant_integer(*source).has_value());
    };
    const auto visit = [&](const auto& self,
                           const HirVhdlShapedProfile& record,
                           const semantic::vhdl::SubtypeIndication& shape)
        -> bool {
        for (const auto& member : record.members) {
            if (!member.shaped) {
                continue;
            }
            const auto element = semantic::vhdl_constrained_member_subtype(
                *specialized_hir_unit_, shape, member.subtype, member.step);
            if (!member.shaped->members.empty()) {
                if (!self(self, *member.shaped, element)) {
                    return false;
                }
                continue;
            }
            if (member.shaped->outer_rank != 0U) {
                return false;
            }
            std::size_t ranges { };
            auto current = element;
            std::unordered_set<std::uint32_t> visited;
            for (;;) {
                for (const auto& constraint : current.constraints) {
                    if (constraint.kind
                        != semantic::vhdl::RangeKind::array_index) {
                        continue;
                    }
                    ++ranges;
                    if (!folds(constraint.left, constraint.left_expression)
                        || !folds(
                            constraint.right, constraint.right_expression)) {
                        runtime = true;
                    }
                }
                if (ranges != 0U || !current.type_mark.target.valid()
                    || !visited.insert(current.type_mark.target.value())
                            .second) {
                    break;
                }
                const auto type = specialized_hir_unit_->find_type(
                    current.type_mark.target);
                if (!type || type->vhdl == nullptr
                    || (type->vhdl->form != semantic::vhdl::TypeForm::subtype
                        && type->vhdl->form
                            != semantic::vhdl::TypeForm::alias)) {
                    break;
                }
                current = type->vhdl->base;
            }
            if (ranges != member.shaped->constraints.size()) {
                return false;
            }
        }
        return true;
    };
    if (!visit(visit, *profile, *declaration.subtype) || !runtime) {
        return std::nullopt;
    }
    return profile;
}

bool Lowerer::lower_hir_vhdl_shaped_record_assign(
    const ContainerRegisterId target,
    const HirVhdlShapedProfile& profile,
    const semantic::ExpressionId value_id,
    const frontend::SourceSpan& span)
{
    // An aggregate: each element assigned its value in the target's own
    // shape, so that `(others => e)` takes the target element's ranges
    // (9.3.3.2, 9.3.3.3, 10.6.2.1).
    auto value = value_id;
    for (;;) {
        const auto qualified = specialized_hir_unit_->find_expression(value);
        if (!qualified || qualified->vhdl == nullptr
            || qualified->vhdl->kind != semantic::vhdl::ExpressionKind::call
            || qualified->vhdl->marker
                != support::ExpressionMarker::vhdl_qualified
            || qualified->vhdl->operands.size() != 1U) {
            break;
        }
        value = qualified->vhdl->operands.front();
    }
    if (const auto aggregate = specialized_hir_unit_->find_expression(value);
        aggregate && aggregate->vhdl != nullptr
        && aggregate->vhdl->kind == semantic::vhdl::ExpressionKind::aggregate) {
        const auto values = hir_vhdl_shaped_record_aggregate_values(
            profile, *aggregate->vhdl);
        if (!values) {
            return false;
        }
        const auto at = load_integer(0, 32U, frontend::ValueDomain::Bit2);
        for (std::size_t index { }; index < profile.members.size(); ++index) {
            const auto& member = profile.members[index];
            const auto element_value = (*values)[index];
            if (!element_value) {
                return record_rejected(
                    "record assignment element " + member.name, false);
            }
            const std::vector<std::uint32_t> path {
                static_cast<std::uint32_t>(index)
            };
            if (!member.shaped) {
                const auto element = specialized_hir_unit_->find_expression(
                    *element_value);
                const auto context = hir_effective_vhdl_subtype(member.subtype)
                    .value_or(member.subtype);
                auto lowered = element && element->vhdl != nullptr
                        && element->vhdl->kind
                            == semantic::vhdl::ExpressionKind::aggregate
                    ? lower_hir_vhdl_aggregate(
                          *element_value, member.width, &context)
                    : lower_hir_expression(*element_value, member.width);
                if (!lowered) {
                    return false;
                }
                if (register_width(*lowered) != member.width) {
                    lowered = resize_register(
                        *lowered, member.width, member.signed_value);
                }
                process_.operations.emplace_back(ContainerAggregateWrite {
                    target, at, *lowered, path, false });
                continue;
            }
            const auto element = allocate_container_register(
                member.shaped->type);
            process_.operations.emplace_back(ContainerElementRead {
                element, target, at, false, path });
            const bool assigned = member.shaped->members.empty()
                ? lower_hir_vhdl_shaped_whole_assignment(
                      element, *member.shaped, *element_value)
                : lower_hir_vhdl_shaped_record_assign(
                      element, *member.shaped, *element_value, span);
            if (!assigned) {
                return false;
            }
            process_.operations.emplace_back(ContainerElementWrite {
                target, at, element, false, path });
        }
        return true;
    }
    const auto source = lower_hir_vhdl_shaped_materialize(
        profile, value_id, span);
    if (!source) {
        return record_rejected("record assignment value", false);
    }
    const auto at = load_integer(0, 32U, frontend::ValueDomain::Bit2);
    // Element by element: a static element is copied, an array keeps the
    // target's index ranges and takes the value's elements (10.6.2.1).
    const auto assign = [&](const auto& self,
                            const HirVhdlShapedProfile& record,
                            std::vector<std::uint32_t>& path) -> void {
        for (std::size_t index { }; index < record.members.size(); ++index) {
            const auto& member = record.members[index];
            path.push_back(static_cast<std::uint32_t>(index));
            if (!member.shaped) {
                const auto element = allocate_register(
                    member.width, member.domain);
                process_.operations.emplace_back(ContainerAggregateRead {
                    element, *source, at, path, false });
                process_.operations.emplace_back(ContainerAggregateWrite {
                    target, at, element, path, false });
            } else if (!member.shaped->members.empty()) {
                self(self, *member.shaped, path);
            } else {
                const auto to = allocate_container_register(
                    member.shaped->type);
                const auto from = allocate_container_register(
                    member.shaped->type);
                process_.operations.emplace_back(ContainerElementRead {
                    to, target, at, false, path });
                process_.operations.emplace_back(ContainerElementRead {
                    from, *source, at, false, path });
                process_.operations.emplace_back(VhdlShaped {
                    VhdlShapedOperation::assign,
                    to,
                    from,
                    { },
                    { },
                    { },
                    { },
                    0U,
                    VhdlShapedAttribute::length,
                    0U,
                    { },
                });
                process_.operations.emplace_back(ContainerElementWrite {
                    target, at, to, false, path });
            }
            path.pop_back();
        }
    };
    std::vector<std::uint32_t> path;
    assign(assign, profile, path);
    return true;
}

std::optional<bool> Lowerer::lower_hir_vhdl_shaped_record_declaration(
    const semantic::DeclarationId declaration_id)
{
    const auto declaration = specialized_hir_unit_ != nullptr
        ? specialized_hir_unit_->find_declaration(declaration_id)
        : std::nullopt;
    if (!declaration || declaration->vhdl == nullptr) {
        return std::nullopt;
    }
    auto profile = hir_vhdl_shaped_record_object_profile(*declaration->vhdl);
    if (!profile) {
        return std::nullopt;
    }
    // Each element starts at its default, its open arrays with the ranges
    // the declared subtype gives, evaluated now (6.4.2.3, 14.4.2.5).
    const auto container = lower_hir_vhdl_shaped_create(
        *profile, *declaration->vhdl->subtype);
    if (!container) {
        return record_rejected("record declaration " + declaration->vhdl->name,
            false);
    }
    HirVhdlShapedLocal local;
    local.container = *container;
    local.profile = std::move(*profile);
    hir_vhdl_shaped_locals_.insert_or_assign(
        declaration_id.value(), std::move(local));
    ++hir_vhdl_shaped_generation_;
    if (declaration->vhdl->initializer
        && !lower_hir_vhdl_shaped_record_assign(*container,
            hir_vhdl_shaped_locals_.at(declaration_id.value()).profile,
            *declaration->vhdl->initializer,
            hir_source_span(declaration->vhdl->source))) {
        hir_vhdl_shaped_locals_.erase(declaration_id.value());
        ++hir_vhdl_shaped_generation_;
        return false;
    }
    return true;
}

bool Lowerer::lower_hir_vhdl_shaped_record_copy_out(
    const semantic::ExpressionId actual,
    const ContainerRegisterId value,
    const HirVhdlShapedProfile& profile,
    const frontend::SourceSpan& span)
{
    // A shaped record object: its value, whose ranges are the formal's
    // (5.3.2.2 e) 3)).
    if (const auto* object = hir_vhdl_shaped_name(actual);
        object != nullptr && object->profile.type == profile.type) {
        const auto bound = bind_hir_vhdl_shaped(*object, span);
        if (!bound) {
            return false;
        }
        process_.operations.emplace_back(CopyContainerRegister {
            bound->local.container, value });
        store_hir_vhdl_shaped(*bound);
        return true;
    }
    // A record of static layout: the formal's value in that layout.
    const auto width = hir_expression_width(actual, hir_process_scope_);
    if (!width || *width == 0U) {
        return record_rejected("record copy-out width", false);
    }
    const auto packed = allocate_register(*width,
        packed_member_domain(hir_expression_domain(actual, hir_process_scope_)
                .value_or(frontend::ValueDomain::Unknown)));
    process_.operations.emplace_back(VhdlShaped {
        VhdlShapedOperation::to_packed,
        { },
        value,
        packed,
        { },
        { },
        { },
        0U,
        VhdlShapedAttribute::length,
        static_cast<std::uint32_t>(*width),
        { },
    });
    return lower_hir_packed_copy_out(actual, packed);
}

} // namespace fsim::elaboration
