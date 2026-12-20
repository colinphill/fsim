// SPDX-License-Identifier: Apache-2.0
//
// Structured value paths over SystemVerilog unpacked values (IEEE 1800-2017
// 7.2, 7.4): a root container object, then index and member steps through
// arrays and unpacked aggregates. Reads and writes walk the path with the
// element and member container operations, so any nesting of arrays and
// structures uses one mechanism.
#include "lowerer_internal.hpp"

#include "fsim/semantic/systemverilog_type_descriptor.hpp"
#include "fsim/support/trace.hpp"

#include <cstdlib>
#include <iostream>

namespace fsim::elaboration {
namespace {

    // The hir-sv-value-path trace channel (FSIM_TRACE=hir-sv-value-path).
    [[nodiscard]] bool sv_value_path_trace_enabled()
    {
        return support::trace_enabled(
            support::TraceChannel::hir_sv_value_path);
    }

    void sv_value_path_trace(const std::string_view message)
    {
        support::trace(support::TraceChannel::hir_sv_value_path, message);
    }

    [[nodiscard]] bool aggregate_value_type(const ContainerType& type)
    {
        return type.element_kind == ContainerElementKind::Aggregate
            && type.aggregate_value;
    }

    // An aggregate member profile with packed or scalar elements is that
    // packed or scalar member value (the aggregate member read and write
    // operations select its single element).
    [[nodiscard]] bool packed_leaf_type(const ContainerType& type)
    {
        return (type.element_kind == ContainerElementKind::Packed
                   || type.element_kind == ContainerElementKind::Scalar)
            && type.element_width != 0U;
    }

    // An aggregate member holding one value: its profile has no
    // dimensions, or the single-element fixed dimension members use.
    [[nodiscard]] bool singleton_member_type(const ContainerType& type)
    {
        return !type.queue && !type.associative
            && (type.dimensions.empty()
                || (type.dimensions.size() == 1U
                    && type.dimensions.front().first
                        == type.dimensions.front().second));
    }

    [[nodiscard]] std::vector<std::string_view> dotted_names(
        std::string_view text)
    {
        std::vector<std::string_view> names;
        while (!text.empty()) {
            const auto separator = text.find('.');
            names.push_back(text.substr(0U, separator));
            if (separator == std::string_view::npos) {
                break;
            }
            text.remove_prefix(separator + 1U);
        }
        return names;
    }

} // namespace

std::optional<Lowerer::HirSvValuePath> Lowerer::hir_class_subarray_element(
    const semantic::ExpressionId expression_id) const
{
    if (specialized_hir_unit_ == nullptr) {
        return std::nullopt;
    }
    auto current = expression_id;
    for (std::size_t depth { };; ++depth) {
        const auto expression = specialized_hir_unit_->find_expression(
            current);
        if (!expression || expression->systemverilog == nullptr) {
            return std::nullopt;
        }
        const auto& source = *expression->systemverilog;
        if (source.kind == semantic::sv::ExpressionKind::index
            && source.text == "index" && source.operands.size() == 2U) {
            current = source.operands.front();
            continue;
        }
        if (depth == 0U || source.kind != semantic::sv::ExpressionKind::call
            || source.marker != support::ExpressionMarker::sv_container_index) {
            return std::nullopt;
        }
        auto path = hir_sv_value_path(expression_id);
        if (!path || !path->leaf || path->string_leaf) {
            return std::nullopt;
        }
        return path;
    }
}

std::optional<Lowerer::HirSvValuePath> Lowerer::hir_sv_value_path(
    const semantic::ExpressionId expression_id,
    const bool allow_string_element) const
{
    // FSIM_SV_VALUE_PATH_TRACE names the line that rejected a path.
    const auto rejected = [&](const int line)
        -> std::optional<HirSvValuePath> {
        if (sv_value_path_trace_enabled()) {
            sv_value_path_trace("expression="
                + std::to_string(expression_id.value())
                + " rejected line=" + std::to_string(line));
        }
        return std::nullopt;
    };
    if (specialized_hir_unit_ == nullptr) {
        return rejected(__LINE__);
    }
    // Collect the syntactic steps from the expression, innermost last.
    struct PendingStep {
        std::optional<std::string_view> member;
        std::vector<semantic::ExpressionId> indices;
        // A part-select of a packed leaf (`m[i][3:0]`).
        std::optional<semantic::ExpressionId> select { };
    };
    std::vector<PendingStep> pending;
    std::optional<HirContainerObjectBinding> root;
    std::optional<HirSvValuePath::ClassRoot> class_root;
    std::shared_ptr<const ContainerType> class_root_type;
    auto current = expression_id;
    for (;;) {
        const auto expression = specialized_hir_unit_->find_expression(
            current);
        if (!expression || expression->systemverilog == nullptr) {
            return rejected(__LINE__);
        }
        // A value already lowered (a function's result a selection starts
        // at, lower_hir_call_result_selection) roots the path, read only.
        if (current != expression_id) {
            if (const auto captured
                = hir_captured_containers_.find(current.value());
                captured != hir_captured_containers_.end()) {
                root = HirContainerObjectBinding { { }, { }, { },
                    captured->second.value, &captured->second.type, true };
                break;
            }
        }
        const auto& source = *expression->systemverilog;
        // A dependent selection is a member step only of a function result
        // the lowering captured (a function the upward search names, 23.8).
        const auto captured_dependent = [&] {
            const auto* step = &source;
            for (;;) {
                if (step->kind != semantic::sv::ExpressionKind::call
                    || step->marker
                        != support::ExpressionMarker::sv_dependent_select
                    || step->operands.size() != 1U) {
                    return false;
                }
                if (hir_captured_containers_.contains(
                        step->operands.front().value())) {
                    return true;
                }
                const auto receiver = specialized_hir_unit_->find_expression(
                    step->operands.front());
                if (!receiver || receiver->systemverilog == nullptr) {
                    return false;
                }
                step = receiver->systemverilog;
            }
        }();
        if (source.kind == semantic::sv::ExpressionKind::call
            && (source.marker == support::ExpressionMarker::sv_select
                || captured_dependent)
            && source.operands.size() == 1U) {
            pending.push_back(PendingStep {
                std::string_view { source.marker_argument },
                { } });
            current = source.operands.front();
            continue;
        }
        if (source.kind == semantic::sv::ExpressionKind::slice
            && source.operands.size() == 3U) {
            pending.push_back(PendingStep { std::nullopt, { }, current });
            current = source.operands.front();
            continue;
        }
        if (source.kind == semantic::sv::ExpressionKind::index
            && (source.text == "index" || semantic::sv::index_selects_members(source))
            && source.operands.size() >= 2U) {
            // `a[i].x.y`: the members analysis kept on the index (gate BE
            // H6); the text only verifies them.
            if (semantic::lookup_verify_enabled()) {
                const auto members = source.text.size() > 6U
                    ? dotted_names(std::string_view { source.text }.substr(6U))
                    : std::vector<std::string_view> { };
                if (!std::ranges::equal(members, source.index_members,
                        std::ranges::equal_to { }, { },
                        [](const semantic::sv::HierarchicalComponent& part) {
                            return std::string_view { part.name.spelling };
                        })) {
                    std::fprintf(stderr,
                        "hir_sv_value_path: index '%s' members differ\n",
                        source.text.c_str());
                    semantic::lookup_mismatch("hir_sv_value_path index members");
                }
            }
            if (!source.index_members.empty()
                && !(hir_value_path_event_element_
                    && current == expression_id
                    && semantic::sv::is_triggered_event_element(source))) {
                for (auto member = source.index_members.rbegin();
                    member != source.index_members.rend(); ++member) {
                    pending.push_back(PendingStep {
                        std::string_view { member->name.spelling }, { } });
                }
            }
            pending.push_back(PendingStep {
                std::nullopt,
                { source.operands.begin() + 1, source.operands.end() } });
            current = source.operands.front();
            continue;
        }
        // A value-container property of an object (`obj.v`, `obj.v[i]`)
        // or of a class (`C::v`) roots the path (IEEE 1800-2017 8.4, 8.9).
        const auto place = hir_class_container_place(current);
        if (place
            || (source.kind == semantic::sv::ExpressionKind::call
                && source.marker
                    == support::ExpressionMarker::sv_container_index
                && source.operands.size() >= 2U)) {
            const bool element = !place;
            auto identity = place ? place->identity
                                  : source.marker_argument;
            auto type = hir_class_value_container_type(
                identity, current, source.operands.front());
            if (!type) {
                return rejected(__LINE__);
            }
            if (element) {
                pending.push_back(PendingStep { std::nullopt,
                    { source.operands.begin() + 1, source.operands.end() } });
            }
            const auto* property = hir_resolver()
                .resolve_systemverilog_class_property(identity, false)
                .unique();
            if (property == nullptr) {
                return rejected(__LINE__);
            }
            class_root = HirSvValuePath::ClassRoot {
                source.operands.front(), std::move(identity), current };
            class_root_type = std::make_shared<const ContainerType>(
                std::move(*type));
            root = HirContainerObjectBinding { property->declaration,
                class_root->identity, { }, std::nullopt,
                class_root_type.get(), false };
            break;
        }
        if (((source.kind == semantic::sv::ExpressionKind::call
                 && source.marker
                     == support::ExpressionMarker::sv_static_container_property)
                || source.kind
                    == semantic::sv::ExpressionKind::class_static_property)
            && source.operands.empty()) {
            root = hir_class_static_container_binding(current);
            break;
        }
        if (source.kind == semantic::sv::ExpressionKind::name) {
            root = hir_container_object_binding(current);
            // A container property of `this` named by its simple name in a
            // method (IEEE 1800-2017 8.11).
            if (!root && hir_class_receiver_register_) {
                if (auto property = hir_class_this_value_property(current)) {
                    class_root = HirSvValuePath::ClassRoot {
                        std::nullopt, property->identity, current };
                    class_root_type = std::make_shared<const ContainerType>(
                        std::move(property->type));
                    root = HirContainerObjectBinding { property->declaration,
                        property->identity, { }, std::nullopt,
                        class_root_type.get(), false };
                }
            }
            if (!root) {
                // `s.a.b` names an unpacked structure and its members, of
                // a variable or of a net (IEEE 1800-2023 6.7.1, 6.7.2): the
                // object analysis found the first component to be and the
                // members after it (gate BE H6); the text only verifies.
                // `pkg::s.a` (26.3): the scoped item analysis selected.
                const auto path = (source.hierarchical
                                      && source.hierarchical->components.size()
                                          >= 2U)
                        || (source.member_select && source.item_member)
                    ? hir_data_object_path(source)
                    : std::nullopt;
                const auto declaration = path
                    ? std::optional { path->declaration }
                    : std::nullopt;
                const auto members = path ? path->members
                                          : std::vector<std::string_view> { };
                if (!declaration) {
                    return rejected(__LINE__);
                }
                root = hir_container_object_binding_for_declaration(
                    *declaration);
                for (auto member = members.rbegin();
                    member != members.rend(); ++member) {
                    pending.push_back(PendingStep { *member, { } });
                }
            }
            break;
        }
        if (sv_value_path_trace_enabled()) {
            sv_value_path_trace("unknown step kind="
                + std::to_string(static_cast<int>(source.kind)) + " text="
                + std::string { source.text } + " operands="
                + std::to_string(source.operands.size()));
        }
        return rejected(__LINE__);
    }
    if (!root || root->type == nullptr || pending.empty()) {
        return rejected(__LINE__);
    }
    std::ranges::reverse(pending);
    // An index of an unpacked slice (`m[1][2:4][2]`) selects the array's
    // own element: a slice keeps the indices of the array it selects from
    // (IEEE 1800-2017 7.4.5, 7.4.6).
    for (std::size_t ordinal { }; ordinal + 1U < pending.size();) {
        auto& slice_step = pending[ordinal];
        const auto& index_step = pending[ordinal + 1U];
        if (!slice_step.select || index_step.member || index_step.select
            || index_step.indices.size() != 1U) {
            ++ordinal;
            continue;
        }
        const auto selection
            = specialized_hir_unit_->find_expression(*slice_step.select);
        const auto& slice = *selection->systemverilog;
        const auto first = hir_constant_integer(slice.operands[1]);
        const auto second = hir_constant_integer(slice.operands[2]);
        const auto index = hir_constant_integer(index_step.indices.front());
        if (first && second && index) {
            const auto low = slice.text == "+:" ? *first
                : slice.text == "-:"            ? *first - (*second - 1)
                                                : std::min(*first, *second);
            const auto high = slice.text == "+:" ? *first + (*second - 1)
                : slice.text == "-:"             ? *first
                                                 : std::max(*first, *second);
            if (*index < low || *index > high) {
                return rejected(__LINE__);
            }
        }
        slice_step = PendingStep { std::nullopt, index_step.indices };
        pending.erase(pending.begin()
            + static_cast<std::ptrdiff_t>(ordinal + 1U));
    }
    // `obj.v[i][j]` of a multidimensional array arrives as nested selects:
    // one step takes an index per fixed dimension.
    while (pending.size() >= 2U && root->type->fixed
        && !pending[0].member && !pending[1].member
        && !pending[0].select && !pending[1].select
        && pending[0].indices.size()
            < std::max<std::size_t>(root->type->dimensions.size(), 1U)) {
        auto& indices = pending[0].indices;
        indices.insert(indices.end(), pending[1].indices.begin(),
            pending[1].indices.end());
        pending.erase(pending.begin() + 1);
    }

    HirSvValuePath path;
    path.expression = expression_id;
    path.root = *root;
    path.class_root = std::move(class_root);
    path.class_root_type = std::move(class_root_type);
    path.type = *root->type;
    const auto root_scope = [&]() {
        const auto root_expression
            = specialized_hir_unit_->find_expression(expression_id);
        return root_expression->systemverilog->scope;
    };
    // The packed dimensions a select of the leaf has not yet consumed.
    std::optional<std::vector<HirPackedRange>> leaf_dimensions;
    bool part_selected { };
    for (std::size_t ordinal { }; ordinal < pending.size(); ++ordinal) {
        const auto& step = pending[ordinal];
        if (step.select && !path.leaf) {
            // A constant slice of a one-dimensional fixed array ends the
            // path (IEEE 1800-2017 7.4.6). A slice of a declared array of
            // packed elements is that array's packed slice instead.
            if (ordinal + 1U != pending.size() || !path.type.fixed
                || path.type.dimensions.size() != 1U
                || aggregate_value_type(path.type)
                || (path.steps.empty()
                    && (path.type.element_kind == ContainerElementKind::Packed
                        || path.type.element_kind
                            == ContainerElementKind::Scalar))) {
                return rejected(__LINE__);
            }
            const auto selection
                = specialized_hir_unit_->find_expression(*step.select);
            const auto& slice = *selection->systemverilog;
            const auto first = hir_constant_integer(slice.operands[1]);
            const auto second = hir_constant_integer(slice.operands[2]);
            if (!first || !second) {
                return rejected(__LINE__);
            }
            const auto declared_left = static_cast<std::int64_t>(
                path.type.dimensions.front().first);
            const auto declared_right = static_cast<std::int64_t>(
                path.type.dimensions.front().second);
            const bool descending = declared_left >= declared_right;
            std::int64_t left { *first };
            std::int64_t right { *second };
            if (slice.text == "+:" || slice.text == "-:") {
                if (*second <= 0) {
                    return rejected(__LINE__);
                }
                const auto low = slice.text == "+:"
                    ? *first : *first - (*second - 1);
                const auto high = low + (*second - 1);
                left = descending ? high : low;
                right = descending ? low : high;
            } else if (left != right && (left > right) != descending) {
                return rejected(__LINE__);
            }
            if (std::min(left, right) < std::min(declared_left, declared_right)
                || std::max(left, right)
                    > std::max(declared_left, declared_right)) {
                return rejected(__LINE__);
            }
            HirSvValuePath::Slice selected { left, right, path.type };
            path.type.dimensions.front() = {
                static_cast<std::int32_t>(left),
                static_cast<std::int32_t>(right) };
            path.type.index_left = static_cast<std::int32_t>(left);
            path.type.index_right = static_cast<std::int32_t>(right);
            path.slice = std::move(selected);
            continue;
        }
        if (path.leaf && !step.member) {
            // A bit-, element- or part-select of the packed leaf (IEEE
            // 1800-2017 7.4.5, 11.5.1).
            if (path.string_leaf || part_selected
                || (path.packed_tail && !leaf_dimensions)
                || (!step.select && step.indices.size() != 1U)) {
                return rejected(__LINE__);
            }
            if (!leaf_dimensions) {
                leaf_dimensions
                    = hir_sv_value_path_leaf_shape(path, root_scope());
                if (leaf_dimensions->empty()) {
                    return rejected(__LINE__);
                }
                path.packed_tail = HirSvValuePath::PackedTail {
                    0U, path.type.element_width, false, { } };
            }
            if (!append_hir_sv_packed_select(*path.packed_tail,
                    *leaf_dimensions,
                    step.select ? *step.select : step.indices.front(),
                    step.select.has_value())) {
                return rejected(__LINE__);
            }
            part_selected = step.select.has_value();
            continue;
        }
        if (path.leaf) {
            // Members of a packed structure leaf select its bits (7.2.1).
            if (path.string_leaf || path.packed_tail || !step.member
                || !path.type.element_nominal_type_id) {
                return rejected(__LINE__);
            }
            std::string members;
            auto last_member = ordinal;
            for (auto rest = ordinal; rest < pending.size() && pending[rest].member; ++rest) {
                if (!members.empty()) {
                    members += '.';
                }
                members += *pending[rest].member;
                last_member = rest;
            }
            const auto nominal = semantic::sv::nominal_index_type(
                path.type.element_nominal_type_id);
            if (!nominal) {
                return rejected(__LINE__);
            }
            semantic::sv::TypeReference reference;
            reference.target.target = *nominal;
            const auto root_expression
                = specialized_hir_unit_->find_expression(expression_id);
            const auto selected = hir_systemverilog_type_member_path(
                reference, root_expression->systemverilog->scope,
                path.root.declaration, members);
            if (!selected || selected->width == 0U
                || selected->offset + selected->width
                    > path.type.element_width) {
                return rejected(__LINE__);
            }
            path.packed_tail = HirSvValuePath::PackedTail {
                selected->offset, selected->width, selected->signed_value,
                { } };
            // Selects of the member (`q[0].b[i]`) continue from its packed
            // dimensions (7.4.5, 11.5.1).
            leaf_dimensions.emplace();
            if (!selected->shape.empty()) {
                *leaf_dimensions = selected->shape;
            } else if (selected->range) {
                leaf_dimensions->push_back(*selected->range);
            }
            ordinal = last_member;
            continue;
        }
        if (step.member) {
            if (!aggregate_value_type(path.type)
                || path.type.member_names.size()
                    != path.type.element_types.size()) {
                return rejected(__LINE__);
            }
            const auto found = std::ranges::find(
                path.type.member_names, *step.member);
            if (found == path.type.member_names.end()) {
                if (sv_value_path_trace_enabled()) {
                    std::string names;
                    for (const auto& name : path.type.member_names) {
                        names += names.empty() ? name : "," + name;
                    }
                    sv_value_path_trace("expression="
                        + std::to_string(expression_id.value()) + " member "
                        + std::string { *step.member } + " not in {" + names
                        + "} of root '"
                        + path.root.name + "' declaration "
                        + std::to_string(path.root.declaration.value()));
                }
                return rejected(__LINE__);
            }
            const auto member = static_cast<std::uint32_t>(
                std::distance(path.type.member_names.begin(), found));
            HirSvValuePath::Step selected;
            selected.member = member;
            selected.member_name = std::string { *step.member };
            path.steps.push_back(std::move(selected));
            auto member_type = path.type.element_types[member];
            // A string member is a string value, not a container.
            path.string_leaf = member_type.element_kind
                    == ContainerElementKind::String
                && singleton_member_type(member_type);
            // An array, queue or associative-array member is a container
            // (7.4, 7.10); a packed or scalar member holds one value.
            path.leaf = (packed_leaf_type(member_type) && member_type.fixed
                            && singleton_member_type(member_type))
                || path.string_leaf;
            path.type = std::move(member_type);
            continue;
        }
        // An index selects one element of an unpacked array, queue or
        // associative array: one index per fixed dimension.
        // A structure value is not indexed.
        if (aggregate_value_type(path.type)) {
            return rejected(__LINE__);
        }
        const auto expected = path.type.fixed
            ? std::max<std::size_t>(path.type.dimensions.size(), 1U)
            : std::size_t { 1U };
        // `s.m[i][j]` of a multidimensional member arrives as nested
        // selects: the step takes an index per fixed dimension.
        auto indices = step.indices;
        while (indices.size() < expected && ordinal + 1U < pending.size()
            && !pending[ordinal + 1U].member
            && !pending[ordinal + 1U].select) {
            ++ordinal;
            indices.insert(indices.end(), pending[ordinal].indices.begin(),
                pending[ordinal].indices.end());
        }
        if (indices.size() != expected) {
            return rejected(__LINE__);
        }
        HirSvValuePath::Step selected;
        selected.indices = std::move(indices);
        selected.container = path.type;
        path.steps.push_back(std::move(selected));
        if (path.type.element_kind == ContainerElementKind::Packed
            || path.type.element_kind == ContainerElementKind::Scalar) {
            path.leaf = true;
            auto leaf = path.type;
            leaf.fixed = false;
            leaf.queue = false;
            leaf.associative = false;
            leaf.dimensions.clear();
            leaf.maximum_elements.reset();
            path.type = std::move(leaf);
            continue;
        }
        if (allow_string_element
            && path.type.element_kind == ContainerElementKind::String
            && ordinal + 1U == pending.size()) {
            // The last step selects one string element of the container.
            path.string_element = true;
            continue;
        }
        const auto element = nested_element_container_type(path.type);
        if (!element) {
            return rejected(__LINE__);
        }
        path.type = *element;
    }
    return path;
}

std::optional<Lowerer::HirCallResultSelection>
Lowerer::hir_call_result_selection(
    const semantic::ExpressionId expression_id) const
{
    if (specialized_hir_unit_ == nullptr
        || language_ == frontend::Language::Vhdl2008) {
        return std::nullopt;
    }
    // The steps from the call outward; only member steps select from a
    // packed result here (its other selects are bit selects of the member).
    std::string members;
    bool only_members { true };
    // A step a dependent selection makes: only a call the upward search
    // names (23.8) gives it a result type here.
    bool dependent { };
    std::optional<semantic::DeclarationId> upward;
    auto current = expression_id;
    for (;;) {
        const auto expression = specialized_hir_unit_->find_expression(
            current);
        if (!expression || expression->systemverilog == nullptr) {
            return std::nullopt;
        }
        const auto& source = *expression->systemverilog;
        using Kind = semantic::sv::ExpressionKind;
        if (source.kind == Kind::call
            && (source.marker == support::ExpressionMarker::sv_select
                || source.marker
                    == support::ExpressionMarker::sv_dependent_select)
            && source.operands.size() == 1U) {
            dependent = dependent
                || source.marker
                    == support::ExpressionMarker::sv_dependent_select;
            members = members.empty()
                ? source.marker_argument
                : source.marker_argument + "." + members;
            current = source.operands.front();
            continue;
        }
        if (current == expression_id) {
            return std::nullopt;
        }
        if ((source.kind == Kind::index && source.text == "index"
                && source.operands.size() >= 2U)
            || (source.kind == Kind::slice && source.operands.size() == 3U)) {
            only_members = false;
            current = source.operands.front();
            continue;
        }
        // The call: a function, or a method of a class (13.4.1, 8.6); not
        // an object's property or a container method, which the value
        // path roots itself.
        const bool plain = source.kind == Kind::call
            && source.marker == support::ExpressionMarker::none
            && source.system_tf == support::SystemTf::none;
        const bool selected = plain && source.referenced_name
            && source.referenced_name->selected;
        // A function of an enclosing instance (23.8): its declaration.
        if (plain && !selected) {
            if (const auto profile
                = hir_interface_function_profile(current, hir_process_scope_)) {
                upward = profile->declaration;
            }
        }
        const bool call = source.kind == Kind::class_method_call
            || source.kind == Kind::class_static_method_call || selected
            || upward;
        if (!call || members.empty() || (dependent && !upward)) {
            return std::nullopt;
        }
        break;
    }
    HirCallResultSelection selection;
    selection.call = current;
    if (auto container = hir_static_container_expression_type(current);
        container && container->aggregate_value) {
        selection.container = std::move(*container);
        if (only_members) {
            auto selected = *selection.container;
            bool found { true };
            for (std::string_view rest { members }; found && !rest.empty();) {
                const auto dot = rest.find('.');
                const auto name = rest.substr(0U, dot);
                rest = dot == std::string_view::npos ? std::string_view { }
                                                     : rest.substr(dot + 1U);
                const auto member
                    = std::ranges::find(selected.member_names, name);
                found = aggregate_value_type(selected)
                    && selected.member_names.size()
                        == selected.element_types.size()
                    && member != selected.member_names.end();
                if (found) {
                    auto next = selected.element_types[static_cast<
                        std::size_t>(std::distance(
                        selected.member_names.begin(), member))];
                    selected = std::move(next);
                }
            }
            // A packed, scalar or string member is a value, not a
            // container (the value path's leaf).
            const bool leaf = (packed_leaf_type(selected) && selected.fixed
                                  && singleton_member_type(selected))
                || (selected.element_kind == ContainerElementKind::String
                    && singleton_member_type(selected));
            if (found && !leaf) {
                selection.selected = std::move(selected);
            } else if (found) {
                selection.leaf = std::move(selected);
            } else if (dependent) {
                // Analysis did not check the members of an upward call's
                // result (23.8); a member it lacks selects nothing.
                return std::nullopt;
            }
        }
        return selection;
    }
    if (!only_members) {
        return std::nullopt;
    }
    // The result type: the typer's, or the declared return type of the
    // function the upward search names.
    auto type = semantic::systemverilog_expression_type_reference(
        *specialized_hir_unit_, current);
    const auto call = specialized_hir_unit_->find_expression(current);
    auto type_scope = call->systemverilog->scope;
    if (!type && upward) {
        // Declared in the module of the instance the search found.
        if (const auto declaration
            = specialized_hir_unit_->find_declaration(*upward);
            declaration && declaration->systemverilog != nullptr
            && declaration->systemverilog->type) {
            type = declaration->systemverilog->type;
            type_scope = declaration->systemverilog->scope;
        }
    }
    const auto width = hir_expression_width(current, hir_process_scope_);
    if (!type || !width || *width == 0U) {
        return std::nullopt;
    }
    auto member = hir_systemverilog_type_member_path(*type, type_scope,
        semantic::DeclarationId { }, members);
    if (!member || member->tagged || member->width == 0U
        || member->offset + member->width > *width) {
        return std::nullopt;
    }
    selection.packed = std::move(*member);
    selection.packed_width = *width;
    return selection;
}

std::optional<RegisterId> Lowerer::lower_hir_call_result_selection(
    const semantic::ExpressionId expression_id,
    const HirCallResultSelection& selection, const std::size_t expected_width)
{
    std::optional<RegisterId> result;
    bool signed_value { };
    if (selection.packed) {
        const auto whole = lower_hir_expression(
            selection.call, selection.packed_width);
        if (!whole || register_width(*whole) != selection.packed_width) {
            return std::nullopt;
        }
        result = allocate_register(
            selection.packed->width, selection.packed->domain);
        process_.operations.emplace_back(Extract { *result, *whole,
            static_cast<std::uint32_t>(selection.packed->offset),
            static_cast<std::uint32_t>(selection.packed->width) });
        signed_value = selection.packed->signed_value;
    } else {
        const auto value = lower_hir_static_container_value(selection.call);
        if (!value || value->type != *selection.container) {
            return std::nullopt;
        }
        hir_captured_containers_.insert_or_assign(
            selection.call.value(), *value);
        // The result is captured for this selection only (13.4.1).
        struct CapturedCallResult {
            std::unordered_map<std::uint32_t, HirStaticContainerValue>&
                captured;
            std::uint32_t call;
            ~CapturedCallResult() { captured.erase(call); }
        } const captured { hir_captured_containers_,
            selection.call.value() };
        const auto path = hir_sv_value_path(expression_id);
        if (!path || !path->leaf) {
            return std::nullopt;
        }
        result = lower_hir_sv_value_path_value(*path);
        signed_value = path->packed_tail ? path->packed_tail->signed_value
                                         : path->type.signed_elements;
    }
    if (result && expected_width != 0U
        && register_width(*result) != expected_width) {
        result = resize_register(*result, expected_width, signed_value);
    }
    return result;
}

std::optional<Lowerer::HirStaticContainerValue>
Lowerer::lower_hir_call_result_container_selection(
    const semantic::ExpressionId expression_id,
    const HirCallResultSelection& selection)
{
    if (!selection.container) {
        return std::nullopt;
    }
    const auto value = lower_hir_static_container_value(selection.call);
    if (!value || value->type != *selection.container) {
        return std::nullopt;
    }
    hir_captured_containers_.insert_or_assign(selection.call.value(), *value);
    struct CapturedCallResult {
        std::unordered_map<std::uint32_t, HirStaticContainerValue>& captured;
        std::uint32_t call;
        ~CapturedCallResult() { captured.erase(call); }
    } const captured { hir_captured_containers_, selection.call.value() };
    const auto path = hir_sv_value_path(expression_id);
    if (!path || path->leaf) {
        return std::nullopt;
    }
    return lower_hir_sv_value_path_container_read(*path);
}

std::optional<Lowerer::HirPlaceSignalImage> Lowerer::hir_place_signal_image(
    const semantic::ExpressionId expression) const
{
    const auto path = hir_sv_value_path(expression);
    if (!path || path->class_root || path->string_leaf || path->slice
        || path->root.type == nullptr || path->root.local
        || path->steps.empty()
        || (path->packed_tail && !path->packed_tail->selects.empty())) {
        return std::nullopt;
    }
    const runtime::simir::ContainerSignalAlias* alias { };
    for (const auto position :
        design_.container_alias_positions(path->root.object)) {
        const auto& candidate = design_.container_signal_aliases_[position];
        if (alias != nullptr) {
            return std::nullopt;
        }
        alias = &candidate;
    }
    const auto total = container_signal_bridge_width(*path->root.type);
    if (alias == nullptr || !total
        || static_cast<std::size_t>(alias->signal)
            >= design_.signal_info_.size()
        || design_.signal_info_[static_cast<std::size_t>(alias->signal)].width
            != *total) {
        return std::nullopt;
    }
    // Walk the steps, counting bits from the most significant end.
    std::size_t above { };
    std::size_t width = *total;
    ContainerType current = *path->root.type;
    for (const auto& step : path->steps) {
        if (step.member) {
            if (*step.member >= current.element_types.size()) {
                return std::nullopt;
            }
            for (std::uint32_t member { }; member < *step.member; ++member) {
                const auto preceding = container_signal_bridge_width(
                    current.element_types[member]);
                if (!preceding) {
                    return std::nullopt;
                }
                above += *preceding;
            }
            auto selected = current.element_types[*step.member];
            current = std::move(selected);
            const auto member_width = container_signal_bridge_width(current);
            if (!member_width) {
                return std::nullopt;
            }
            width = *member_width;
            continue;
        }
        const auto& container = step.container;
        const auto element_width = container_packed_element_width(container);
        if (!container.fixed || !element_width
            || step.indices.size() != container.dimensions.size()) {
            return std::nullopt;
        }
        std::size_t position { };
        for (std::size_t dimension { }; dimension < step.indices.size();
            ++dimension) {
            const auto left = static_cast<std::int64_t>(
                container.dimensions[dimension].first);
            const auto right = static_cast<std::int64_t>(
                container.dimensions[dimension].second);
            const auto chosen = hir_constant_integer(step.indices[dimension]);
            if (!chosen || *chosen < std::min(left, right)
                || *chosen > std::max(left, right)) {
                return std::nullopt;
            }
            const auto extent = static_cast<std::size_t>(
                std::max(left, right) - std::min(left, right)) + 1U;
            position = position * extent
                + static_cast<std::size_t>(
                    left <= right ? *chosen - left : left - *chosen);
        }
        above += position * *element_width;
        width = *element_width;
        if (container.element_kind == ContainerElementKind::Packed
            || container.element_kind == ContainerElementKind::Scalar) {
            current = ContainerType { };
            continue;
        }
        const auto element = nested_element_container_type(container);
        if (!element) {
            return std::nullopt;
        }
        current = *element;
    }
    if (above + width > *total) {
        return std::nullopt;
    }
    HirConstantSelection selection {
        *total - above - width,
        width,
    };
    if (path->packed_tail) {
        if (path->packed_tail->offset + path->packed_tail->width > width) {
            return std::nullopt;
        }
        selection.offset += path->packed_tail->offset;
        selection.width = path->packed_tail->width;
    }
    return HirPlaceSignalImage {
        alias->signal, selection, path->root.declaration };
}

std::optional<RegisterId> Lowerer::lower_hir_sv_value_path_index(
    const HirSvValuePath& path,
    const HirSvValuePath::Step& step,
    const std::optional<ContainerRegisterId> container)
{
    HirContainerElementBinding level;
    level.declaration = path.root.declaration;
    level.name = path.root.name;
    level.object = path.root.object;
    level.local = container ? container : path.root.local;
    level.type = &step.container;
    level.selected_type = &step.container;
    level.indices = step.indices;
    level.width = step.container.element_width;
    level.read_only = path.root.read_only;
    return lower_hir_container_element_index(level);
}

std::optional<Lowerer::HirSvValuePathCursor>
Lowerer::lower_hir_sv_value_path_descend(const HirSvValuePath& path)
{
    HirSvValuePathCursor cursor;
    if (path.class_root && !path.class_root->receiver) {
        if (!hir_class_receiver_register_) {
            return std::nullopt;
        }
        cursor.root = allocate_container_register(*path.root.type);
        process_.operations.emplace_back(ClassPropertyContainerRead {
            cursor.root, *hir_class_receiver_register_,
            path.class_root->identity });
        cursor.class_receiver = *hir_class_receiver_register_;
    } else if (path.class_root) {
        const auto held = lower_hir_class_value_container(
            *path.class_root->receiver, path.class_root->identity,
            path.class_root->access);
        if (!held || held->container.type != *path.root.type) {
            return std::nullopt;
        }
        cursor.root = held->container.value;
        cursor.class_receiver = held->receiver;
    } else if (path.root.local) {
        cursor.root = *path.root.local;
    } else {
        cursor.root = allocate_container_register(*path.root.type);
        process_.operations.emplace_back(ReadContainerObject {
            cursor.root, ContainerRef::direct(path.root.object) });
        record_container_object_dependency(path.root.object);
    }
    cursor.container = cursor.root;
    // A member of an unpacked tagged union is read or written only while
    // the tag selects it; otherwise it is a run-time error (IEEE 1800-2023
    // 7.3.2, 11.9).
    const auto check_tag = [&](const ContainerType& owner,
                               const ContainerRegisterId container,
                               const std::uint32_t member) {
        if (!hir_tagged_union_aggregate(owner) || member == 0U) {
            return;
        }
        const auto tag_width = owner.element_types.front().element_width;
        const auto tag = allocate_register(
            tag_width, frontend::ValueDomain::Logic4);
        process_.operations.emplace_back(ContainerAggregateRead {
            tag,
            container,
            load_constant(unsigned_value(0U, 32U), frontend::ValueDomain::Bit2),
            { 0U },
        });
        const auto active = allocate_register(1U, frontend::ValueDomain::Bit2);
        process_.operations.emplace_back(Binary {
            BinaryOperator::case_equal,
            active,
            tag,
            load_constant(unsigned_value(member - 1U, tag_width),
                frontend::ValueDomain::Logic4),
        });
        const auto expression = path.expression.valid()
            ? specialized_hir_unit_->find_expression(path.expression)
            : std::nullopt;
        process_.operations.emplace_back(Assert {
            active,
            "tagged union member access does not match the current tag",
            AssertionSeverity::error,
            expression && expression->systemverilog != nullptr
                ? runtime_source_location(
                      hir_source_span(expression->systemverilog->source))
                : runtime::simir::SourceLocation { },
        });
    };
    // Every step but the last produces an intermediate container value.
    for (std::size_t index { }; index + 1U < path.steps.size(); ++index) {
        const auto& step = path.steps[index];
        HirSvValuePathCursor::Level level;
        level.container = cursor.container;
        if (step.member) {
            check_tag(index == 0U ? *path.root.type
                                  : cursor.levels.back().type,
                cursor.container, *step.member);
            level.index = load_constant(
                unsigned_value(0U, 32U), frontend::ValueDomain::Bit2);
            level.members = { *step.member };
        } else {
            // An element of a multidimensional fixed array is selected by
            // its linear position.
            if (step.indices.size() != 1U && !step.container.fixed) {
                return std::nullopt;
            }
            const auto lowered = lower_hir_sv_value_path_index(
                path, step, cursor.container);
            if (!lowered) {
                return std::nullopt;
            }
            level.index = *lowered;
            level.linear_index = step.indices.size() > 1U;
            level.signed_index = level.linear_index
                || step.container.signed_indices;
            level.string_index = !level.linear_index
                && step.container.string_indices;
        }
        // The value type after this step.
        const auto type = [&]() -> std::optional<ContainerType> {
            if (step.member) {
                const auto& owner = index == 0U
                    ? *path.root.type
                    : cursor.levels.back().type;
                return *step.member < owner.element_types.size()
                    ? std::optional { owner.element_types[*step.member] }
                    : std::nullopt;
            }
            return nested_element_container_type(step.container);
        }();
        if (!type) {
            return std::nullopt;
        }
        level.type = *type;
        const auto child = allocate_container_register(*type);
        ContainerElementRead read {
            child, level.container, level.index, level.signed_index,
            level.members };
        read.linear_index = level.linear_index;
        read.string_index = level.string_index;
        process_.operations.emplace_back(std::move(read));
        cursor.container = child;
        cursor.levels.push_back(std::move(level));
    }
    if (!path.steps.empty() && path.steps.back().member) {
        check_tag(path.steps.size() == 1U ? *path.root.type
                                          : cursor.levels.back().type,
            cursor.container, *path.steps.back().member);
    }
    return cursor;
}

void Lowerer::publish_hir_sv_value_path(
    const HirSvValuePath& path,
    const HirSvValuePathCursor& cursor)
{
    auto child = cursor.container;
    for (auto level = cursor.levels.rbegin(); level != cursor.levels.rend();
        ++level) {
        ContainerElementWrite write {
            level->container, level->index, child, level->signed_index,
            level->members };
        write.linear_index = level->linear_index;
        write.string_index = level->string_index;
        process_.operations.emplace_back(std::move(write));
        child = level->container;
    }
    if (path.class_root) {
        if (cursor.class_receiver) {
            process_.operations.emplace_back(ClassPropertyContainerWrite {
                *cursor.class_receiver, cursor.root,
                path.class_root->identity });
        }
    } else if (!path.root.local) {
        process_.operations.emplace_back(WriteContainerObject {
            ContainerRef::direct(path.root.object), cursor.root, std::nullopt });
    }
}

std::optional<RegisterId> Lowerer::lower_hir_sv_value_path_read(
    const HirSvValuePath& path)
{
    if (!path.leaf || path.string_leaf || path.steps.empty()) {
        return std::nullopt;
    }
    const auto cursor = lower_hir_sv_value_path_descend(path);
    if (!cursor) {
        return std::nullopt;
    }
    const auto& step = path.steps.back();
    const auto destination = allocate_register(path.type.element_width,
        path.type.two_state ? frontend::ValueDomain::Bit2
                            : frontend::ValueDomain::Logic4);
    if (step.member) {
        const auto zero = load_constant(
            unsigned_value(0U, 32U), frontend::ValueDomain::Bit2);
        process_.operations.emplace_back(ContainerAggregateRead {
            destination, cursor->container, zero, { *step.member }, true,
            false });
        return destination;
    }
    const auto index = lower_hir_sv_value_path_index(
        path, step, cursor->container);
    if (!index) {
        return std::nullopt;
    }
    process_.operations.emplace_back(ContainerRead {
        destination, cursor->container, *index,
        step.indices.size() > 1U || step.container.signed_indices,
        step.indices.size() > 1U, step.container.string_indices });
    return destination;
}

std::optional<StringRegisterId> Lowerer::lower_hir_sv_value_path_string_read(
    const HirSvValuePath& path)
{
    if (!path.string_leaf || path.steps.empty()
        || !path.steps.back().member) {
        return std::nullopt;
    }
    const auto cursor = lower_hir_sv_value_path_descend(path);
    if (!cursor) {
        return std::nullopt;
    }
    const auto zero = load_constant(
        unsigned_value(0U, 32U), frontend::ValueDomain::Bit2);
    const auto destination = allocate_string_register();
    process_.operations.emplace_back(ContainerStringRead {
        destination, cursor->container, zero, true, false, false,
        { *path.steps.back().member } });
    return destination;
}

std::vector<Lowerer::HirPackedRange> Lowerer::hir_sv_value_path_leaf_shape(
    const HirSvValuePath& path, const semantic::ScopeId scope) const
{
    std::vector<HirPackedRange> shape;
    std::string members;
    for (const auto& step : path.steps) {
        if (step.member) {
            if (!members.empty()) {
                members += '.';
            }
            members += step.member_name;
        }
    }
    // The recorded shape of an elaborated object's elements: its bounds
    // can name parameters of the object's own scope (IEEE 1800-2017 23.6).
    const auto recorded = members.empty() && !path.root.local
            && !path.class_root
        ? design_.container_element_packed_shape_.find(path.root.object)
        : design_.container_element_packed_shape_.end();
    const auto declaration = path.root.declaration.valid()
        ? specialized_hir_unit_->find_declaration(path.root.declaration)
        : std::nullopt;
    if (recorded != design_.container_element_packed_shape_.end()) {
        for (const auto& [left, right] : recorded->second) {
            shape.push_back(HirPackedRange { left, right, left >= right });
        }
    } else if (declaration && declaration->systemverilog != nullptr
        && declaration->systemverilog->type) {
        // The leaf's type is the declared element type, or a member of it.
        auto element = *declaration->systemverilog->type;
        element.unpacked_dimensions.clear();
        element.container_form.reset();
        if (!members.empty()) {
            const auto member = hir_systemverilog_type_member_path(
                element, scope, path.root.declaration, members, true);
            if (member && !member->shape.empty()) {
                shape = member->shape;
            } else if (member && member->range) {
                shape.push_back(*member->range);
            }
        } else if (const auto resolved
                   = hir_resolver().underlying_systemverilog_type(
                       element, scope)) {
            const auto append = [&](const semantic::sv::PackedRange& range) {
                // (A class property's bounds are kept as expressions.)
                const auto left = hir_range_left(range);
                const auto right = hir_range_right(range);
                if (left && right) {
                    shape.push_back(
                        HirPackedRange { *left, *right, *left >= *right });
                } else {
                    shape.clear();
                }
            };
            if (!resolved->packed_dimensions.empty()) {
                for (const auto& range : resolved->packed_dimensions) {
                    append(range);
                    if (shape.empty()) {
                        break;
                    }
                }
            } else if (resolved->packed_range) {
                append(*resolved->packed_range);
            }
        }
    }
    std::uint64_t width = 1U;
    for (const auto& dimension : shape) {
        width *= index_distance(dimension.left, dimension.right) + 1U;
    }
    if (sv_value_path_trace_enabled()) {
        sv_value_path_trace("leaf-shape members=" + members
            + " object=" + std::to_string(path.root.object) + " recorded="
            + std::to_string(
                recorded != design_.container_element_packed_shape_.end())
            + " declaration=" + std::to_string(declaration.has_value())
            + " dimensions=" + std::to_string(shape.size())
            + " width=" + std::to_string(width) + " element_width="
            + std::to_string(path.type.element_width));
    }
    // The innermost elements can be wider than one bit (`packet_t [1:0]`
    // of a packed structure type, IEEE 1800-2017 7.4.1).
    if (shape.empty() || path.type.element_width % width != 0U) {
        return { };
    }
    return shape;
}

RegisterId Lowerer::select_dynamic_part(const RegisterId source,
    const DynamicPartIndex& part, const bool two_state)
{
    const auto selected = allocate_register(part.width, register_domain(source));
    process_.operations.emplace_back(DynamicPartSelect { selected, source,
        part.base, part.left, part.right, part.width, part.increasing,
        part.source_descending, two_state, part.base_offset });
    return selected;
}

bool Lowerer::append_hir_sv_packed_select(HirSvValuePath::PackedTail& tail,
    std::vector<HirPackedRange>& dimensions,
    const semantic::ExpressionId selector, const bool part_select) const
{
    if (dimensions.empty()) {
        return false;
    }
    const auto dimension = dimensions.front();
    dimensions.erase(dimensions.begin());
    const auto elements
        = index_distance(dimension.left, dimension.right) + 1U;
    if (elements == 0U || tail.width % elements != 0U) {
        return false;
    }
    const auto stride = tail.width / elements;
    // A select is unsigned, whatever its member is (11.8.1).
    tail.signed_value = false;
    // The element's distance from the dimension's right bound.
    const auto ordinal_of = [&](const std::int64_t index)
        -> std::optional<std::size_t> {
        if (index < std::min(dimension.left, dimension.right)
            || index > std::max(dimension.left, dimension.right)) {
            return std::nullopt;
        }
        return static_cast<std::size_t>(dimension.descending
                ? index - dimension.right
                : dimension.right - index);
    };
    if (!part_select) {
        // (A constant index outside the dimension is placed at run
        // time like any other one: it reads X and writes nothing,
        // 11.5.1.)
        const auto constant = hir_constant_integer(selector);
        if (const auto position = constant ? ordinal_of(*constant)
                                           : std::nullopt) {
            tail.offset += *position * stride;
        } else {
            tail.selects.push_back(HirSvValuePath::PackedSelect {
                HirSvValuePath::PackedSelect::Kind::index,
                selector, dimension, stride, 1U });
        }
        tail.width = stride;
        return true;
    }
    const auto selection
        = specialized_hir_unit_->find_expression(selector);
    const auto& slice = *selection->systemverilog;
    dimensions.clear();
    const auto first = hir_constant_integer(slice.operands[1]);
    const auto second = hir_constant_integer(slice.operands[2]);
    if (slice.text != "+:" && slice.text != "-:") {
        // `[a:b]` has constant bounds (IEEE 1800-2017 11.5.1).
        const auto left = first ? ordinal_of(*first) : std::nullopt;
        const auto right = second ? ordinal_of(*second)
                                  : std::nullopt;
        if (!first || !second
            || (dimension.left != dimension.right && *first != *second
                && (*first > *second) != dimension.descending)) {
            return false;
        }
        if (!left || !right) {
            // Only the elements inside the dimension are read or
            // written (11.5.1), as for a run-time base.
            const auto count = index_distance(*first, *second) + 1U;
            if (count > elements) {
                return false;
            }
            tail.selects.push_back(HirSvValuePath::PackedSelect {
                dimension.descending ? HirSvValuePath::PackedSelect::Kind::down
                                     : HirSvValuePath::PackedSelect::Kind::up,
                slice.operands[1], dimension, stride, count });
            tail.width = count * stride;
            return true;
        }
        tail.offset += std::min(*left, *right) * stride;
        tail.width = (std::max(*left, *right)
                         - std::min(*left, *right) + 1U)
            * stride;
        return true;
    }
    if (!second || *second <= 0
        || static_cast<std::uint64_t>(*second) > elements) {
        return false;
    }
    const auto count = static_cast<std::size_t>(*second);
    // `b +: n` spans b upward and `b -: n` downward; the lowest
    // bit is at the element nearest the right bound.
    const bool up = slice.text == "+:";
    const auto low_position = [&]() -> std::optional<std::size_t> {
        if (!first) {
            return std::nullopt;
        }
        const auto far = up ? *first + (*second - 1)
                            : *first - (*second - 1);
        const auto near_position = ordinal_of(*first);
        const auto far_position = ordinal_of(far);
        return near_position && far_position
            ? std::optional { std::min(*near_position, *far_position) }
            : std::nullopt;
    }();
    if (low_position) {
        tail.offset += *low_position * stride;
    } else {
        tail.selects.push_back(HirSvValuePath::PackedSelect {
            up ? HirSvValuePath::PackedSelect::Kind::up
               : HirSvValuePath::PackedSelect::Kind::down,
            slice.operands[1], dimension, stride, count });
    }
    tail.width = count * stride;
    return true;
}

std::optional<Lowerer::HirSvValuePath::PackedTail>
Lowerer::hir_sv_packed_target_tail(const semantic::ExpressionId target,
    const std::size_t root_width) const
{
    struct Select {
        semantic::ExpressionId selector;
        bool part { };
    };
    std::vector<Select> selects;
    auto current = target;
    for (;;) {
        const auto expression = specialized_hir_unit_->find_expression(current);
        if (!expression || expression->systemverilog == nullptr) {
            return std::nullopt;
        }
        const auto& source = *expression->systemverilog;
        if (source.kind == semantic::sv::ExpressionKind::slice
            && source.operands.size() == 3U) {
            selects.push_back(Select { current, true });
        } else if (source.kind == semantic::sv::ExpressionKind::index
            && source.operands.size() == 2U
            && !semantic::sv::index_selects_members(source)) {
            selects.push_back(Select { source.operands[1], false });
        } else {
            break;
        }
        current = source.operands.front();
    }
    const auto width = hir_expression_width(current, hir_process_scope_);
    if (selects.empty() || !width || *width != root_width) {
        return std::nullopt;
    }
    auto dimensions = hir_systemverilog_packed_shape(current);
    if (dimensions.empty()) {
        const auto range = hir_expression_range(current, hir_process_scope_);
        if (!range
            || index_distance(range->left, range->right) + 1U != root_width) {
            return std::nullopt;
        }
        dimensions.push_back(*range);
    }
    HirSvValuePath::PackedTail tail { 0U, root_width, false, { } };
    for (auto select = selects.rbegin(); select != selects.rend(); ++select) {
        if (!append_hir_sv_packed_select(
                tail, dimensions, select->selector, select->part)) {
            return std::nullopt;
        }
    }
    return tail;
}

// Elements of a dimension placed at run time, each with its own place; one
// outside the dimension has an unknown place, where nothing is written
// (IEEE 1800-2017 11.5.1).
std::vector<std::pair<RegisterId, runtime::simir::DynamicPartIndex>>
Lowerer::lower_hir_sv_nested_part_elements(
    const HirSvTailPart& nested_part, const RegisterId source)
{
    std::vector<std::pair<RegisterId, DynamicPartIndex>> elements;
    const auto offset_domain = frontend::ValueDomain::Logic4;
    const auto add = [&](const RegisterId lhs, const RegisterId rhs) {
        const auto sum = allocate_register(32U, offset_domain);
        process_.operations.emplace_back(
            Binary { BinaryOperator::add_signed, sum, lhs, rhs });
        return sum;
    };
    const auto& outer = *nested_part.outer;
    const auto stride = static_cast<std::uint32_t>(nested_part.stride);
    const auto unknown = load_constant(PackedLogic4(32U, Logic4::x), offset_domain);
    const auto span = load_integer(
        static_cast<std::int64_t>(outer.width), 32U, offset_domain);
    for (std::size_t element { }; element < nested_part.count; ++element) {
        const auto position = add(nested_part.part.base,
            load_integer(static_cast<std::int64_t>(element * stride), 32U,
                offset_domain));
        const auto within = allocate_register(1U, offset_domain);
        process_.operations.emplace_back(Binary {
            BinaryOperator::less_unsigned, within, position, span });
        const auto offset = allocate_register(32U, offset_domain);
        process_.operations.emplace_back(ConditionalSelect {
            offset, within, add(outer.base, position), unknown });
        const auto bits = allocate_register(stride, register_domain(source));
        process_.operations.emplace_back(Extract { bits, source,
            static_cast<std::uint32_t>(element * stride), stride });
        elements.emplace_back(bits, DynamicPartIndex { offset, outer.left, 0,
            outer.base_offset, stride, true, true });
    }
    return elements;
}

std::optional<Lowerer::HirSvTailPart> Lowerer::lower_hir_sv_value_path_tail_part(
    const HirSvValuePath& path)
{
    return path.packed_tail
        ? lower_hir_sv_packed_tail_part(
              *path.packed_tail, path.type.element_width)
        : std::nullopt;
}

std::optional<Lowerer::HirSvTailPart> Lowerer::lower_hir_sv_packed_tail_part(
    const HirSvValuePath::PackedTail& tail, const std::size_t leaf_width)
{
    if (tail.selects.empty()) {
        return std::nullopt;
    }
    const auto domain = frontend::ValueDomain::Logic4;
    const auto span_of = [](const HirSvValuePath::PackedSelect& select) {
        return (index_distance(select.dimension.left, select.dimension.right) + 1U)
            * select.stride;
    };
    const auto& last = tail.selects.back();
    const bool nested = tail.selects.size() > 1U;
    const bool ranged = last.kind != HirSvValuePath::PackedSelect::Kind::index;
    // The selects before the last, each within its own dimension.
    std::optional<RegisterId> prefix;
    std::optional<RegisterId> offset;
    for (const auto& select : tail.selects) {
        const bool inner = &select == &last;
        auto position = lower_hir_systemverilog_element_offset(select.index,
            select.dimension, select.stride,
            inner ? nested && !ranged : span_of(select) != leaf_width);
        if (!position) {
            return std::nullopt;
        }
        // An indexed part-select's lowest bit is at its element nearest
        // the right bound (IEEE 1800-2017 11.5.1).
        using Kind = HirSvValuePath::PackedSelect::Kind;
        if (select.kind != Kind::index
            && (select.kind == Kind::up) != select.dimension.descending) {
            const auto adjusted = allocate_register(32U, domain);
            process_.operations.emplace_back(Binary {
                BinaryOperator::subtract_signed, adjusted, *position,
                load_integer(static_cast<std::int64_t>(
                                 (select.count - 1U) * select.stride),
                    32U, domain) });
            position = adjusted;
        }
        if (inner) {
            offset = position;
        } else if (prefix) {
            const auto sum = allocate_register(32U, domain);
            process_.operations.emplace_back(Binary {
                BinaryOperator::add_signed, sum, *prefix, *position });
            prefix = sum;
        } else {
            prefix = position;
        }
    }
    const auto width = static_cast<std::uint32_t>(tail.width);
    const auto base_offset = static_cast<std::uint32_t>(tail.offset);
    const auto last_bit = [](const std::size_t bits) {
        return static_cast<std::int64_t>(bits) - 1;
    };
    HirSvTailPart result;
    result.count = last.count;
    result.stride = ranged ? last.stride : tail.width;
    if (!nested) {
        // Positions are relative to the selected dimension, whose own bits
        // bound them (11.5.1).
        result.part = DynamicPartIndex { *offset, last_bit(span_of(last)), 0,
            base_offset, width, true, true };
        return result;
    }
    if (ranged) {
        result.part = DynamicPartIndex {
            *offset, last_bit(span_of(last)), 0, 0U, width, true, true };
        result.outer = DynamicPartIndex { *prefix, last_bit(leaf_width), 0,
            base_offset, static_cast<std::uint32_t>(span_of(last)), true, true };
        return result;
    }
    const auto sum = allocate_register(32U, domain);
    process_.operations.emplace_back(Binary {
        BinaryOperator::add_signed, sum, *prefix, *offset });
    result.part = DynamicPartIndex { sum, last_bit(leaf_width), 0, base_offset,
        width, true, true };
    return result;
}

std::optional<RegisterId> Lowerer::lower_hir_sv_value_path_value(
    const HirSvValuePath& path)
{
    const auto leaf = lower_hir_sv_value_path_read(path);
    if (!leaf || !path.packed_tail) {
        return leaf;
    }
    if (!path.packed_tail->selects.empty()) {
        // Out-of-range bits read as X, or 0 for a two-state leaf (IEEE
        // 1800-2017 11.5.1).
        const auto part = lower_hir_sv_value_path_tail_part(path);
        if (!part) {
            return std::nullopt;
        }
        const auto dimension = part->outer
            ? select_dynamic_part(*leaf, *part->outer, path.type.two_state)
            : *leaf;
        return select_dynamic_part(dimension, part->part, path.type.two_state);
    }
    const auto selected = allocate_register(
        path.packed_tail->width, register_domain(*leaf));
    process_.operations.emplace_back(Extract {
        selected, *leaf, static_cast<std::uint32_t>(path.packed_tail->offset),
        static_cast<std::uint32_t>(path.packed_tail->width) });
    return selected;
}

std::optional<Lowerer::HirStaticContainerValue>
Lowerer::lower_hir_sv_value_path_container_read(const HirSvValuePath& path)
{
    if (path.slice) {
        // The whole array, then the slice's elements (7.4.6).
        auto base = path;
        base.slice.reset();
        base.type = path.slice->base;
        std::optional<ContainerRegisterId> whole;
        if (base.steps.empty()) {
            if (const auto cursor = lower_hir_sv_value_path_descend(base)) {
                whole = cursor->container;
            }
        } else if (const auto read
            = lower_hir_sv_value_path_container_read(base)) {
            whole = read->value;
        }
        const auto destination = allocate_container_register(path.type);
        if (!whole
            || !lower_hir_container_element_copy(*whole, destination,
                path.type, path.slice->left, path.slice->right)) {
            return std::nullopt;
        }
        return HirStaticContainerValue { destination, path.type };
    }
    if (path.leaf || path.steps.empty()) {
        return std::nullopt;
    }
    const auto cursor = lower_hir_sv_value_path_descend(path);
    if (!cursor) {
        return std::nullopt;
    }
    const auto& step = path.steps.back();
    std::optional<RegisterId> index;
    if (step.member) {
        index = load_constant(
            unsigned_value(0U, 32U), frontend::ValueDomain::Bit2);
    } else {
        if (step.indices.size() != 1U && !step.container.fixed) {
            return std::nullopt;
        }
        index = lower_hir_sv_value_path_index(
            path, step, cursor->container);
    }
    if (!index) {
        return std::nullopt;
    }
    const bool linear = !step.member && step.indices.size() > 1U;
    const auto destination = allocate_container_register(path.type);
    ContainerElementRead read {
        destination, cursor->container, *index,
        step.member || linear ? true : step.container.signed_indices,
        step.member ? std::vector<std::uint32_t> { *step.member }
                    : std::vector<std::uint32_t> { } };
    read.linear_index = linear;
    read.string_index = !step.member && !linear
        && step.container.string_indices;
    process_.operations.emplace_back(std::move(read));
    return HirStaticContainerValue { destination, path.type };
}

bool Lowerer::lower_hir_container_element_copy(
    const ContainerRegisterId source,
    const ContainerRegisterId target,
    const ContainerType& type,
    const std::int64_t left,
    const std::int64_t right,
    const bool source_positional)
{
    constexpr std::int64_t maximum_elements { 4096 };
    if (!type.fixed || type.dimensions.size() != 1U
        || std::max(left, right) - std::min(left, right) >= maximum_elements) {
        return false;
    }
    const auto element = nested_element_container_type(type);
    const auto count = std::max(left, right) - std::min(left, right) + 1;
    for (std::int64_t position { }; position < count; ++position) {
        // Elements in order from the left bound (IEEE 1800-2017 7.6).
        const auto at = left >= right ? left - position : left + position;
        const auto index = load_integer(at, 32U, frontend::ValueDomain::Integer);
        const auto from = source_positional
            ? load_integer(position, 32U, frontend::ValueDomain::Integer)
            : index;
        switch (type.element_kind) {
        case ContainerElementKind::Packed:
        case ContainerElementKind::Scalar: {
            const auto value = allocate_register(type.element_width,
                type.two_state ? frontend::ValueDomain::Bit2
                               : frontend::ValueDomain::Logic4);
            process_.operations.emplace_back(ContainerRead {
                value, source, from, true, source_positional, false });
            process_.operations.emplace_back(ContainerWrite {
                target, index, value, true, false, false });
            break;
        }
        case ContainerElementKind::String: {
            const auto value = allocate_string_register();
            process_.operations.emplace_back(ContainerStringRead {
                value, source, from, true, source_positional, false, { } });
            process_.operations.emplace_back(ContainerStringWrite {
                target, index, value, true, false, false, { } });
            break;
        }
        case ContainerElementKind::Aggregate:
        case ContainerElementKind::Container: {
            if (!element) {
                return false;
            }
            const auto value = allocate_container_register(*element);
            ContainerElementRead read { value, source, from, true, { } };
            read.linear_index = source_positional;
            process_.operations.emplace_back(std::move(read));
            process_.operations.emplace_back(ContainerElementWrite {
                target, index, value, true, { } });
            break;
        }
        }
    }
    return true;
}

bool Lowerer::lower_hir_sv_value_path_write(
    const HirSvValuePath& path,
    const std::optional<RegisterId> packed_value,
    const std::optional<ContainerRegisterId> container_value)
{
    const auto write_rejected = [](const int line) {
        if (sv_value_path_trace_enabled()) {
            sv_value_path_trace(
                "write rejected line=" + std::to_string(line));
        }
        return false;
    };
    if (path.slice) {
        // Replace the slice's elements of the whole array (7.4.6, 7.6).
        if (path.leaf || !container_value || path.root.read_only) {
            return write_rejected(__LINE__);
        }
        auto base = path;
        base.slice.reset();
        base.type = path.slice->base;
        if (base.steps.empty()) {
            const auto cursor = lower_hir_sv_value_path_descend(base);
            if (!cursor
                || !lower_hir_container_element_copy(*container_value,
                    cursor->container, path.type, path.slice->left,
                    path.slice->right, true)) {
                return write_rejected(__LINE__);
            }
            publish_hir_sv_value_path(base, *cursor);
            return true;
        }
        const auto whole = lower_hir_sv_value_path_container_read(base);
        if (!whole
            || !lower_hir_container_element_copy(*container_value,
                whole->value, path.type, path.slice->left,
                path.slice->right, true)) {
            return write_rejected(__LINE__);
        }
        return lower_hir_sv_value_path_write(base, std::nullopt, whole->value);
    }
    if (path.steps.empty() || path.root.read_only || path.string_leaf
        || (path.leaf != packed_value.has_value())
        || (!path.leaf && !container_value)) {
        return write_rejected(__LINE__);
    }
    const auto cursor = lower_hir_sv_value_path_descend(path);
    if (!cursor) {
        return write_rejected(__LINE__);
    }
    const auto& step = path.steps.back();
    std::optional<RegisterId> index;
    if (step.member) {
        index = load_constant(
            unsigned_value(0U, 32U), frontend::ValueDomain::Bit2);
    } else {
        index = lower_hir_sv_value_path_index(
            path, step, cursor->container);
    }
    if (!index) {
        return write_rejected(__LINE__);
    }
    if (path.leaf) {
        auto value = *packed_value;
        if (path.packed_tail) {
            // Replace the selected bits of the current leaf value.
            const auto current = lower_hir_sv_value_path_read(path);
            if (!current) {
                return write_rejected(__LINE__);
            }
            if (register_width(value) != path.packed_tail->width) {
                value = resize_register(
                    value, path.packed_tail->width, false);
            }
            value = convert_register_domain(value, register_domain(*current));
            const auto updated = allocate_register(
                register_width(*current), register_domain(*current));
            if (!path.packed_tail->selects.empty()) {
                // A wholly out-of-range select writes nothing (IEEE
                // 1800-2017 11.5.1).
                const auto part = lower_hir_sv_value_path_tail_part(path);
                if (!part) {
                    return write_rejected(__LINE__);
                }
                if (part->outer) {
                    // The bits inside the dimension the part selects from,
                    // then that dimension in the leaf.
                    const auto dimension = select_dynamic_part(
                        *current, *part->outer, path.type.two_state);
                    const auto replaced = allocate_register(
                        register_width(dimension), register_domain(dimension));
                    process_.operations.emplace_back(DynamicPartInsert {
                        replaced, dimension, value, part->part });
                    process_.operations.emplace_back(DynamicPartInsert {
                        updated, *current, replaced, *part->outer });
                } else {
                    process_.operations.emplace_back(DynamicPartInsert {
                        updated, *current, value, part->part });
                }
            } else {
                process_.operations.emplace_back(CopyRegister {
                    updated, *current });
                process_.operations.emplace_back(Insert {
                    updated, updated, value,
                    static_cast<std::uint32_t>(path.packed_tail->offset) });
            }
            value = updated;
        }
        if (register_width(value) != path.type.element_width) {
            value = resize_register(value, path.type.element_width, false);
        }
        value = container_element_value(value, step.container,
            step.member ? std::span<const std::uint32_t> { &*step.member, 1U }
                        : std::span<const std::uint32_t> { });
        if (step.member) {
            process_.operations.emplace_back(ContainerAggregateWrite {
                cursor->container, *index, value, { *step.member }, true,
                false });
        } else {
            process_.operations.emplace_back(ContainerWrite {
                cursor->container, *index, value,
                step.indices.size() > 1U || step.container.signed_indices,
                step.indices.size() > 1U, step.container.string_indices });
        }
    } else {
        if (!step.member && step.indices.size() != 1U
            && !step.container.fixed) {
            return write_rejected(__LINE__);
        }
        const bool linear = !step.member && step.indices.size() > 1U;
        ContainerElementWrite write {
            cursor->container, *index, *container_value,
            step.member || linear ? true : step.container.signed_indices,
            step.member ? std::vector<std::uint32_t> { *step.member }
                        : std::vector<std::uint32_t> { } };
        write.linear_index = linear;
        write.string_index = !step.member && !linear
            && step.container.string_indices;
        process_.operations.emplace_back(std::move(write));
    }
    publish_hir_sv_value_path(path, *cursor);
    return true;
}

} // namespace fsim::elaboration

namespace fsim::elaboration {

// The packed and scalar leaves of an unpacked structure value in declaration
// order, or nothing when a member is an array, string or other container.
std::optional<std::vector<Lowerer::HirAggregateLeaf>>
Lowerer::hir_aggregate_packed_leaves(const ContainerType& type) const
{
    if (type.element_kind != ContainerElementKind::Aggregate
        || !type.aggregate_value || type.element_types.empty()) {
        return std::nullopt;
    }
    std::vector<HirAggregateLeaf> leaves;
    const auto visit = [&](const auto& self, const ContainerType& value,
                           std::vector<std::uint32_t> members) -> bool {
        for (std::size_t index { }; index < value.element_types.size();
            ++index) {
            const auto& member = value.element_types[index];
            auto path = members;
            path.push_back(static_cast<std::uint32_t>(index));
            if (member.element_kind == ContainerElementKind::Aggregate
                && member.aggregate_value && !value.union_aggregate) {
                if (!self(self, member, std::move(path))) {
                    return false;
                }
                continue;
            }
            if ((member.element_kind != ContainerElementKind::Packed
                    && member.element_kind != ContainerElementKind::Scalar)
                || member.element_width == 0U || member.queue
                || member.associative
                || (member.fixed && member.dimensions.size() == 1U
                    && member.dimensions.front().first
                        != member.dimensions.front().second)
                || member.dimensions.size() > 1U || value.union_aggregate) {
                return false;
            }
            leaves.push_back(HirAggregateLeaf {
                std::move(path), member.element_width, member.two_state });
        }
        return true;
    };
    if (!visit(visit, type, { })) {
        return std::nullopt;
    }
    return leaves;
}

// Concatenate the leaves of an unpacked structure, first member most
// significant, as a class property stores it.
std::optional<RegisterId> Lowerer::pack_hir_aggregate_value(
    const ContainerRegisterId value, const ContainerType& type)
{
    const auto leaves = hir_aggregate_packed_leaves(type);
    if (!leaves) {
        return std::nullopt;
    }
    std::vector<RegisterId> parts;
    std::size_t width { };
    bool two_state = true;
    const auto zero = load_constant(
        unsigned_value(0U, 32U), frontend::ValueDomain::Bit2);
    for (const auto& leaf : *leaves) {
        const auto part = allocate_register(leaf.width,
            leaf.two_state ? frontend::ValueDomain::Bit2
                           : frontend::ValueDomain::Logic4);
        process_.operations.emplace_back(ContainerAggregateRead {
            part, value, zero, leaf.members, true, false });
        parts.push_back(part);
        width += leaf.width;
        two_state = two_state && leaf.two_state;
    }
    if (width == 0U || width > std::numeric_limits<std::uint32_t>::max()) {
        return std::nullopt;
    }
    const auto destination = allocate_register(width,
        two_state ? frontend::ValueDomain::Bit2
                  : frontend::ValueDomain::Logic4);
    process_.operations.emplace_back(Concatenate {
        destination, std::move(parts), static_cast<std::uint32_t>(width) });
    return destination;
}

// Split a packed image into the leaves of an unpacked structure value.
std::optional<ContainerRegisterId> Lowerer::unpack_hir_aggregate_value(
    const RegisterId packed, const ContainerType& type)
{
    const auto leaves = hir_aggregate_packed_leaves(type);
    if (!leaves) {
        return std::nullopt;
    }
    std::size_t width { };
    for (const auto& leaf : *leaves) {
        width += leaf.width;
    }
    if (register_width(packed) != width) {
        return std::nullopt;
    }
    const auto destination = allocate_container_register(type);
    const auto zero = load_constant(
        unsigned_value(0U, 32U), frontend::ValueDomain::Bit2);
    auto remaining = width;
    for (const auto& leaf : *leaves) {
        remaining -= leaf.width;
        const auto part = extract_member_value(packed,
            static_cast<std::uint32_t>(remaining),
            static_cast<std::uint32_t>(leaf.width),
            leaf.two_state ? frontend::ValueDomain::Bit2
                           : frontend::ValueDomain::Logic4);
        process_.operations.emplace_back(ContainerAggregateWrite {
            destination, zero, part, leaf.members, true, false });
    }
    return destination;
}

} // namespace fsim::elaboration

namespace fsim::elaboration {

// A nonblocking write of a packed member of an unpacked structure object,
// or of an array of them (IEEE 1800-2017 10.4.2): the member is published
// in the NBA region.
std::optional<StringRegisterId>
Lowerer::lower_hir_sv_value_path_string_element_read(const HirSvValuePath& path)
{
    if (!path.string_element || path.steps.empty()
        || path.steps.back().member || path.steps.back().indices.empty()) {
        return std::nullopt;
    }
    const auto cursor = lower_hir_sv_value_path_descend(path);
    if (!cursor) {
        return std::nullopt;
    }
    const auto& leaf = path.steps.back();
    const auto index = lower_hir_sv_value_path_index(
        path, leaf, cursor->container);
    if (!index) {
        return std::nullopt;
    }
    const auto linear = leaf.indices.size() > 1U;
    const auto destination = allocate_string_register();
    process_.operations.emplace_back(ContainerStringRead {
        destination, cursor->container, *index,
        linear || leaf.container.signed_indices, linear,
        !linear && leaf.container.string_indices, { } });
    return destination;
}

bool Lowerer::lower_hir_sv_value_path_string_nonblocking_write(
    const HirSvValuePath& path, const StringRegisterId value,
    const std::function<bool()>& before_write)
{
    if (!path.string_element || path.root.local || path.class_root
        || path.root.read_only || path.steps.empty()
        || path.steps.back().member || path.steps.back().indices.empty()) {
        return false;
    }
    const auto cursor = lower_hir_sv_value_path_descend(path);
    if (!cursor) {
        return false;
    }
    const auto& leaf = path.steps.back();
    const auto leaf_index = lower_hir_sv_value_path_index(
        path, leaf, cursor->container);
    if (!leaf_index) {
        return false;
    }
    // The value and every index are those of this execution, not of the
    // variables a later statement may change.
    const auto capture_index = [&](const RegisterId index, const bool text) {
        if (text) {
            const auto copy = allocate_string_register();
            process_.operations.emplace_back(
                CopyStringRegister { copy, index });
            return static_cast<RegisterId>(copy);
        }
        const auto copy = allocate_register(
            register_width(index), register_domain(index));
        process_.operations.emplace_back(CopyRegister { copy, index });
        return copy;
    };
    const auto captured = allocate_string_register();
    process_.operations.emplace_back(CopyStringRegister { captured, value });
    WriteContainerObjectString write;
    write.object = path.root.object;
    write.source = captured;
    write.nonblocking = true;
    for (const auto& level : cursor->levels) {
        ContainerStringPathLevel step;
        step.index = capture_index(level.index, level.string_index);
        step.signed_index = level.signed_index;
        step.string_index = level.string_index;
        step.linear_index = level.linear_index;
        step.members = level.members;
        write.levels.push_back(std::move(step));
    }
    write.linear_index = leaf.indices.size() > 1U;
    write.signed_index = write.linear_index || leaf.container.signed_indices;
    write.string_index = !write.linear_index && leaf.container.string_indices;
    write.index = capture_index(*leaf_index, write.string_index);
    if (before_write && !before_write()) {
        return false;
    }
    process_.operations.emplace_back(std::move(write));
    return true;
}

bool Lowerer::lower_hir_sv_value_path_nonblocking_write(
    const HirSvValuePath& path, const RegisterId value,
    const std::function<bool()>& before_write)
{
    const auto write_rejected = [](const int line) {
        if (sv_value_path_trace_enabled()) {
            sv_value_path_trace("nonblocking-write rejected line="
                + std::to_string(line));
        }
        return false;
    };
    if (!path.leaf || path.string_leaf || path.root.local || path.class_root
        || path.root.read_only || path.steps.empty()) {
        return write_rejected(__LINE__);
    }
    std::optional<RegisterId> index;
    bool signed_index = true;
    bool linear_index { };
    std::vector<std::uint32_t> members;
    std::vector<ContainerPathLevel> levels;
    const auto lower_leaf_index = [&](const HirSvValuePath::Step& step,
                                      const std::optional<ContainerRegisterId>
                                          container) {
        if (step.indices.empty() || step.container.string_indices) {
            return write_rejected(__LINE__);
        }
        index = lower_hir_sv_value_path_index(path, step, container);
        linear_index = step.indices.size() > 1U;
        signed_index = linear_index || step.container.signed_indices;
        return index.has_value();
    };
    if (std::any_of(path.steps.begin() + 1, path.steps.end(),
            [](const auto& step) { return !step.member; })) {
        // An element of a nested container (`m[i][j]` of a queue of
        // queues, `a[i].q[j]`): the indices of every level are evaluated
        // now and the object is rebuilt when the write is published.
        const auto cursor = lower_hir_sv_value_path_descend(path);
        if (!cursor) {
            return write_rejected(__LINE__);
        }
        for (const auto& level : cursor->levels) {
            // A deferred path level holds an integral index.
            if (level.string_index) {
                return write_rejected(__LINE__);
            }
            levels.push_back(ContainerPathLevel {
                level.index, level.signed_index, false, level.members });
        }
        const auto& leaf = path.steps.back();
        if (leaf.member) {
            index = load_constant(
                unsigned_value(0U, 32U), frontend::ValueDomain::Bit2);
            members.push_back(*leaf.member);
        } else if (!lower_leaf_index(leaf, cursor->container)) {
            return write_rejected(__LINE__);
        }
    } else {
        std::size_t first_member { };
        if (!path.steps.front().member) {
            if (!lower_leaf_index(path.steps.front(), std::nullopt)) {
                return write_rejected(__LINE__);
            }
            first_member = 1U;
        } else {
            index = load_constant(
                unsigned_value(0U, 32U), frontend::ValueDomain::Bit2);
        }
        if (first_member >= path.steps.size() && !path.packed_tail) {
            return write_rejected(__LINE__);
        }
        for (auto step = path.steps.begin()
                + static_cast<std::ptrdiff_t>(first_member);
            step != path.steps.end(); ++step) {
            members.push_back(*step->member);
        }
    }
    auto source = value;
    std::optional<DynamicPartIndex> part;
    std::optional<HirSvTailPart> nested_part;
    if (path.packed_tail) {
        if (register_width(source) != path.packed_tail->width) {
            source = resize_register(source, path.packed_tail->width, false);
        }
        if (path.packed_tail->selects.empty()) {
            part = DynamicPartIndex {
                load_integer(static_cast<std::int64_t>(path.packed_tail->offset),
                    32U, frontend::ValueDomain::Logic4),
                static_cast<std::int64_t>(path.type.element_width) - 1, 0, 0U,
                static_cast<std::uint32_t>(path.packed_tail->width), true, true };
        } else if (const auto tail = lower_hir_sv_value_path_tail_part(path)) {
            part = tail->part;
            if (tail->outer) {
                nested_part = tail;
            }
        } else {
            return write_rejected(__LINE__);
        }
        // The selected bits of the element or packed member leaf are
        // replaced when the update is published, so other updates of the
        // leaf before then keep theirs (IEEE 1800-2023 7.2.1, 10.4.2; gate
        // BE F-BE-H6-UPKMEM).
    }
    const auto element_width = part ? path.packed_tail->width
                                    : path.type.element_width;
    if (register_width(source) != element_width) {
        source = resize_register(source, element_width, false);
    }
    const auto domain = path.type.two_state ? frontend::ValueDomain::Bit2
                                            : frontend::ValueDomain::Logic4;
    source = convert_register_domain(source, domain);
    if (before_write && !before_write()) {
        return write_rejected(__LINE__);
    }
    WriteContainerObjectElement write;
    write.object = path.root.object;
    write.index = *index;
    write.source = source;
    write.signed_index = signed_index;
    write.linear_index = linear_index;
    write.nonblocking = true;
    write.dynamic_part = part;
    write.members = std::move(members);
    write.levels = std::move(levels);
    if (!nested_part) {
        process_.operations.emplace_back(std::move(write));
        return true;
    }
    for (const auto& [bits, place] :
        lower_hir_sv_nested_part_elements(*nested_part, source)) {
        auto update = write;
        update.source = bits;
        update.dynamic_part = place;
        process_.operations.emplace_back(std::move(update));
    }
    return true;
}

} // namespace fsim::elaboration

namespace fsim::elaboration {

// Whether a streaming concatenation has an unpacked array, queue or
// structure operand (IEEE 1800-2017 11.4.14).
bool Lowerer::hir_sv_container_stream(
    const semantic::ExpressionId expression_id) const
{
    const auto expression = specialized_hir_unit_ != nullptr
        ? specialized_hir_unit_->find_expression(expression_id)
        : std::nullopt;
    if (!expression || expression->systemverilog == nullptr) {
        return false;
    }
    const auto& source = *expression->systemverilog;
    if (source.kind != semantic::sv::ExpressionKind::call
        || (source.marker != support::ExpressionMarker::stream_left
            && source.marker != support::ExpressionMarker::stream_right)
        || source.operands.size() < 2U) {
        return false;
    }
    return std::any_of(source.operands.begin() + 1, source.operands.end(),
        [&](const semantic::ExpressionId operand) {
            return hir_static_container_expression_type(operand)
                .has_value();
        });
}

// The bit stream of a streaming concatenation as a queue of single bits:
// operands left to right, each most significant bit first, then the
// slice reordering of `<<` (IEEE 1800-2017 11.4.14.1, 11.4.14.2).
std::optional<ContainerRegisterId> Lowerer::lower_hir_sv_bitstream(
    const semantic::ExpressionId expression_id)
{
    const auto expression = specialized_hir_unit_ != nullptr
        ? specialized_hir_unit_->find_expression(expression_id)
        : std::nullopt;
    if (!expression || expression->systemverilog == nullptr) {
        return std::nullopt;
    }
    const auto& source = *expression->systemverilog;
    if (source.kind != semantic::sv::ExpressionKind::call
        || (source.marker != support::ExpressionMarker::stream_left
            && source.marker != support::ExpressionMarker::stream_right)
        || source.operands.size() < 2U) {
        return std::nullopt;
    }
    const auto slice = hir_constant_integer(source.operands.front());
    if (!slice || *slice <= 0
        || *slice > std::numeric_limits<std::uint32_t>::max()) {
        return std::nullopt;
    }
    ContainerType bit_queue;
    bit_queue.element_kind = ContainerElementKind::Packed;
    bit_queue.element_width = 1U;
    bit_queue.queue = true;
    const auto bits = allocate_container_register(bit_queue);
    ContainerBitstream clear;
    clear.operation = ContainerBitstreamOperation::clear;
    clear.bits = bits;
    process_.operations.emplace_back(clear);
    for (auto operand = source.operands.begin() + 1;
        operand != source.operands.end(); ++operand) {
        ContainerBitstream append;
        append.bits = bits;
        if (hir_static_container_expression_type(*operand)) {
            const auto value = lower_hir_static_container_value(*operand);
            if (!value) {
                return std::nullopt;
            }
            append.operation = ContainerBitstreamOperation::append_container;
            append.container = value->value;
        } else {
            const auto width = hir_expression_width(
                *operand, hir_process_scope_);
            if (!width || *width == 0U) {
                return std::nullopt;
            }
            const auto value = lower_hir_expression(*operand, *width);
            if (!value) {
                return std::nullopt;
            }
            append.operation = ContainerBitstreamOperation::append_value;
            append.value = *value;
        }
        process_.operations.emplace_back(append);
    }
    if (source.marker == support::ExpressionMarker::stream_left) {
        ContainerBitstream reverse;
        reverse.operation = ContainerBitstreamOperation::reverse;
        reverse.bits = bits;
        reverse.slice = static_cast<std::uint32_t>(*slice);
        process_.operations.emplace_back(reverse);
    }
    return bits;
}

// A container stream in a packed context of `width` bits: left-justified
// and zero-filled (IEEE 1800-2017 11.4.14).
std::optional<RegisterId> Lowerer::lower_hir_sv_bitstream_value(
    const semantic::ExpressionId expression_id,
    const std::size_t width,
    const frontend::ValueDomain domain)
{
    if (width == 0U || width > std::numeric_limits<std::uint32_t>::max()) {
        return std::nullopt;
    }
    const auto bits = lower_hir_sv_bitstream(expression_id);
    if (!bits) {
        return std::nullopt;
    }
    const auto destination = allocate_register(width, domain);
    ContainerBitstream extract;
    extract.operation = ContainerBitstreamOperation::to_value;
    extract.bits = *bits;
    extract.value = destination;
    extract.slice = static_cast<std::uint32_t>(width);
    process_.operations.emplace_back(extract);
    return destination;
}

// A stream as the value of a container of `type` (6.24.3, 11.4.14.4);
// `widen` when the stream is assigned, not cast (11.4.14.3).
std::optional<ContainerRegisterId> Lowerer::lower_hir_sv_bitstream_container(
    const semantic::ExpressionId expression_id,
    const ContainerType& type, const bool widen)
{
    std::optional<ContainerRegisterId> bits;
    const auto expression = specialized_hir_unit_ != nullptr
        ? specialized_hir_unit_->find_expression(expression_id)
        : std::nullopt;
    if (!expression || expression->systemverilog == nullptr) {
        return std::nullopt;
    }
    const auto& source = *expression->systemverilog;
    const bool stream = source.kind == semantic::sv::ExpressionKind::call
        && (source.marker == support::ExpressionMarker::stream_left
            || source.marker == support::ExpressionMarker::stream_right);
    if (stream) {
        bits = lower_hir_sv_bitstream(expression_id);
    } else {
        // A packed value cast to an array type (6.24.3).
        const auto width = hir_expression_width(
            expression_id, hir_process_scope_);
        const auto value = width && *width != 0U
            ? lower_hir_expression(expression_id, *width)
            : std::nullopt;
        if (!value) {
            return std::nullopt;
        }
        ContainerType bit_queue;
        bit_queue.element_kind = ContainerElementKind::Packed;
        bit_queue.element_width = 1U;
        bit_queue.queue = true;
        bits = allocate_container_register(bit_queue);
        ContainerBitstream clear;
        clear.operation = ContainerBitstreamOperation::clear;
        clear.bits = *bits;
        process_.operations.emplace_back(clear);
        ContainerBitstream append;
        append.operation = ContainerBitstreamOperation::append_value;
        append.bits = *bits;
        append.value = *value;
        process_.operations.emplace_back(append);
    }
    if (!bits) {
        return std::nullopt;
    }
    const auto destination = allocate_container_register(type);
    ContainerBitstream unpack;
    unpack.operation = ContainerBitstreamOperation::to_container;
    unpack.bits = *bits;
    unpack.container = destination;
    unpack.slice = widen ? 1U : 0U;
    process_.operations.emplace_back(unpack);
    return destination;
}

} // namespace fsim::elaboration
