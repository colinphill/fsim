// SPDX-License-Identifier: Apache-2.0
// VHDL function results whose index ranges are known only at run time: the
// result has the bounds of the value the function returns (IEEE 1076-2008
// 4.2.1), so such a call yields a shaped value (see
// lowerer_hir_vhdl_shaped.cpp) whose attributes and range are read when the
// call is evaluated.
#include "lowerer_internal.hpp"

#include <optional>
#include <utility>

namespace fsim::elaboration {
namespace {

using semantic::vhdl::ExpressionKind;
using Attribute = semantic::vhdl::PredefinedAttribute;

// The array attribute (16.2.3) typing stored for an attribute name (12.5).
std::optional<VhdlShapedAttribute> shaped_attribute(
    const semantic::vhdl::Expression& node)
{
    if (!node.predefined_attribute) {
        return std::nullopt;
    }
    switch (*node.predefined_attribute) {
    case Attribute::left:
        return VhdlShapedAttribute::left;
    case Attribute::right:
        return VhdlShapedAttribute::right;
    case Attribute::low:
        return VhdlShapedAttribute::low;
    case Attribute::high:
        return VhdlShapedAttribute::high;
    case Attribute::length:
        return VhdlShapedAttribute::length;
    case Attribute::ascending:
        return VhdlShapedAttribute::ascending;
    default:
        return std::nullopt;
    }
}

} // namespace

std::optional<Lowerer::HirVhdlShapedProfile>
Lowerer::hir_vhdl_shaped_call_profile(
    const semantic::ExpressionId expression_id, const bool open_rows) const
{
    if (specialized_hir_unit_ == nullptr) {
        return std::nullopt;
    }
    const auto expression = specialized_hir_unit_->find_expression(
        expression_id);
    // An operator a user function overloads is a call of it too, and so is
    // the name of a function without actuals (IEEE 1076-2008 9.3.4).
    if (!expression || expression->vhdl == nullptr
        || !expression->vhdl->referenced_name
        || (expression->vhdl->kind != ExpressionKind::call
            && expression->vhdl->kind != ExpressionKind::unary
            && expression->vhdl->kind != ExpressionKind::binary
            && !(expression->vhdl->kind == ExpressionKind::name
                && hir_vhdl_function_name(expression_id)))
        || expression->vhdl->predefined_attribute
        || expression->vhdl->marker != support::ExpressionMarker::none
        || !hir_vhdl_call_text_unmarked(expression->vhdl->text)) {
        return std::nullopt;
    }
    // A NUMERIC_STD or NUMERIC_BIT function of run-time length is computed
    // as the body computes it (VhdlShapedOperation::numeric), not called.
    if (hir_vhdl_shaped_numeric(expression_id)) {
        return std::nullopt;
    }
    const auto resolution = resolve_hir_vhdl_function_call(
        expression_id, hir_process_scope_, 0U);
    const auto declaration = resolution
        ? specialized_hir_unit_->find_declaration(resolution->body)
        : std::nullopt;
    if (!declaration || declaration->vhdl == nullptr
        || !declaration->vhdl->callable
        || !declaration->vhdl->callable->function
        || !declaration->vhdl->callable->return_type
        || declaration->vhdl->callable->return_identifier) {
        return std::nullopt;
    }
    const auto declared = hir_effective_vhdl_subtype(
        *declaration->vhdl->callable->return_type);
    if (!declared || !declared->unconstrained) {
        return std::nullopt;
    }
    // A STRING result too has the bounds of the value returned (4.2.1).
    auto profile = hir_vhdl_shaped_open_profile(*declared, true);
    // (With `open_rows`, an array of open one-dimensional arrays.)
    if (!profile || profile->constraints.size() != (open_rows ? 2U : 1U)
        || profile->outer_rank != (open_rows ? 1U : 0U)
        || !profile->members.empty()
        || hir_vhdl_function_result_shape(
            expression_id, hir_process_scope_, resolution->body)) {
        return std::nullopt;
    }
    return profile;
}

std::optional<ContainerRegisterId> Lowerer::lower_hir_vhdl_shaped_call(
    const semantic::ExpressionId expression_id,
    const HirVhdlShapedProfile& profile)
{
    // A call among another shaped call's actuals keeps that call's request.
    auto outer = std::exchange(hir_vhdl_shaped_call_request_,
        std::pair { expression_id.value(), profile });
    const auto value = lower_hir_function_call_value(expression_id, 0U);
    hir_vhdl_shaped_call_request_ = std::move(outer);
    if (!value || !value->container || value->container->type != profile.type) {
        return std::nullopt;
    }
    return value->container->value;
}

bool Lowerer::lower_hir_vhdl_shaped_return(
    const std::size_t frame, const semantic::ExpressionId value)
{
    const auto profile = *hir_callable_frames_[frame].vhdl_shaped_result;
    const auto result = hir_callable_frames_[frame].container_result;
    const auto expression = specialized_hir_unit_->find_expression(value);
    if (!result || !expression || expression->vhdl == nullptr) {
        return false;
    }
    const auto returned = lower_hir_vhdl_shaped_materialize(
        profile, value, hir_source_span(expression->vhdl->source));
    if (!returned) {
        return false;
    }
    process_.operations.emplace_back(CopyContainerRegister {
        *result, *returned });
    hir_callable_frames_[frame].return_jumps.push_back(
        static_cast<InstructionIndex>(process_.operations.size()));
    process_.operations.emplace_back(Jump { });
    return true;
}

std::optional<std::optional<RegisterId>>
Lowerer::lower_hir_vhdl_shaped_range_use(
    const semantic::ExpressionId expression_id,
    const std::size_t expected_width)
{
    if (specialized_hir_unit_ == nullptr) {
        return std::nullopt;
    }
    const auto expression = specialized_hir_unit_->find_expression(
        expression_id);
    if (!expression || expression->vhdl == nullptr) {
        return std::nullopt;
    }
    const auto& source = *expression->vhdl;
    const auto span = hir_source_span(source.source);
    // A call prefix is lowered syntactically first: most expressions are
    // neither form.
    // A function name without actuals is a call too (9.3.4).
    const auto call_prefix = [&](const semantic::ExpressionId prefix) {
        const auto node = specialized_hir_unit_->find_expression(prefix);
        return node && node->vhdl != nullptr && node->vhdl->referenced_name
            && (node->vhdl->kind == ExpressionKind::call
                || node->vhdl->kind == ExpressionKind::unary
                || node->vhdl->kind == ExpressionKind::binary
                || (node->vhdl->kind == ExpressionKind::name
                    && hir_vhdl_function_name(prefix)));
    };
    // The dimension an attribute's optional argument selects.
    const auto dimension = [&](const semantic::vhdl::Expression& attribute)
        -> std::optional<std::uint32_t> {
        if (attribute.operands.size() < 2U) {
            return 0U;
        }
        const auto selected = hir_constant_integer(attribute.operands[1]);
        return selected && *selected == 1 ? std::optional { 0U } : std::nullopt;
    };
    const auto query = [&](const ContainerRegisterId container,
                           const VhdlShapedAttribute attribute,
                           const std::uint32_t selected,
                           const std::size_t width) {
        const bool boolean = attribute == VhdlShapedAttribute::ascending;
        const auto destination = allocate_register(boolean ? 1U : width,
            boolean ? frontend::ValueDomain::Boolean
                    : frontend::ValueDomain::Integer);
        process_.operations.emplace_back(VhdlShaped {
            VhdlShapedOperation::query,
            { },
            container,
            destination,
            { },
            { },
            { },
            selected,
            attribute,
            static_cast<std::uint32_t>(boolean ? 1U : width),
            { },
        });
        return destination;
    };
    // `f(x)'left`: the call is evaluated and its result's range read.
    if (source.kind == ExpressionKind::call && !source.operands.empty()
        && source.operands.size() <= 2U) {
        const auto attribute = shaped_attribute(source);
        if (!attribute || !call_prefix(source.operands.front())) {
            return std::nullopt;
        }
        const auto profile = hir_vhdl_shaped_call_profile(
            source.operands.front());
        // A NUMERIC_STD or NUMERIC_BIT result of run-time length is
        // computed, not called (`resize(a, n)'length`, 16.8.5; F-K-V179),
        // and so is a STD_LOGIC_1164 vector conversion of such a value
        // (`to_bitvector(v)'length`, 16.7).
        const auto numeric = profile
            ? std::nullopt
            : hir_vhdl_shaped_numeric(source.operands.front());
        const bool computed = !profile
            && ((numeric && !numeric->relation)
                || hir_vhdl_shaped_logic_conversion(source.operands.front()));
        const auto selected = dimension(source);
        if ((!profile && !computed) || !selected) {
            return std::nullopt;
        }
        std::optional<ContainerRegisterId> container;
        if (profile) {
            container = lower_hir_vhdl_shaped_call(
                source.operands.front(), *profile);
        } else if (const auto value = lower_hir_vhdl_shaped_container(
                       source.operands.front(), span)) {
            container = value->first;
        }
        if (!container) {
            return std::optional<RegisterId> { };
        }
        // A bound of an enumeration index is a value of the index type, of
        // its width (16.2.3; audit r50 S1: `bit'image(f(x)'left)` printed 32
        // digits): its position queried, then narrowed.
        if (const auto enumeration = profile
                    && *attribute != VhdlShapedAttribute::ascending
                    && *attribute != VhdlShapedAttribute::length
                ? hir_vhdl_call_result_enumeration_bound(source.operands.front(), *selected)
                : std::nullopt) {
            const auto position = query(*container, *attribute, *selected, 64U);
            const auto value = allocate_register(enumeration->second, enumeration->first);
            process_.operations.emplace_back(CopyRegister { value,
                resize_register(position, enumeration->second, false) });
            return std::optional { expected_width != 0U && expected_width != enumeration->second
                    ? resize_register(value, expected_width, false)
                    : value };
        }
        const auto width = expected_width != 0U ? expected_width
            : static_cast<std::size_t>(
                  frontend::vhdl_predefined_integer_storage_width(
                      vhdl_integer_standard()));
        return std::optional { query(*container, *attribute, *selected, width) };
    }
    // `a(r'range)` where r's range is known only at run time: the slice of
    // the packed array a between r's bounds (8.5).
    if (source.kind != ExpressionKind::index || source.operands.size() != 2U) {
        return std::nullopt;
    }
    const auto selector = specialized_hir_unit_->find_expression(
        source.operands[1]);
    // `f(x)(i)`: an element of a call's result whose bounds are those of
    // the value its function returns (4.2.1, 8.4): the call is evaluated
    // and the element its index names read, the index checked against the
    // result's range.
    if (call_prefix(source.operands.front())
        && !(selector && selector->vhdl != nullptr
            && selector->vhdl->kind == ExpressionKind::call
            && (selector->vhdl->predefined_attribute == Attribute::range
                || selector->vhdl->predefined_attribute
                    == Attribute::reverse_range))) {
        const auto profile = hir_vhdl_shaped_call_profile(
            source.operands.front());
        if (!profile) {
            return std::nullopt;
        }
        const auto container = lower_hir_vhdl_shaped_call(
            source.operands.front(), *profile);
        const auto index = container
            ? lower_hir_expression(source.operands[1],
                  hir_expression_width(source.operands[1], hir_process_scope_)
                      .value_or(32U))
            : std::nullopt;
        if (!index) {
            return std::optional<RegisterId> { };
        }
        const auto width = profile->element_width;
        // A STRING's element is read as the CHARACTER scalar it is.
        const auto destination = allocate_register(width,
            profile->element_domain == frontend::ValueDomain::String
                ? frontend::ValueDomain::Bit2
                : profile->element_domain);
        VhdlShaped operation;
        operation.operation = VhdlShapedOperation::element_read;
        operation.target = *container;
        operation.source = *container;
        operation.value = destination;
        operation.operands.push_back(
            hir_vhdl_shaped_position(source.operands[1], *index));
        operation.width = static_cast<std::uint32_t>(width);
        process_.operations.emplace_back(std::move(operation));
        return std::optional { expected_width != 0U && expected_width != width
                ? resize_register(destination, expected_width,
                      profile->element_signed)
                : destination };
    }
    if (!selector || selector->vhdl == nullptr
        || selector->vhdl->kind != ExpressionKind::call
        || selector->vhdl->operands.empty()
        || (selector->vhdl->predefined_attribute != Attribute::range
            && selector->vhdl->predefined_attribute
                != Attribute::reverse_range)) {
        return std::nullopt;
    }
    const auto range_prefix = selector->vhdl->operands.front();
    const auto selected = dimension(*selector->vhdl);
    if (!selected) {
        return std::nullopt;
    }
    std::optional<ContainerRegisterId> container;
    if (call_prefix(range_prefix)) {
        const auto profile = hir_vhdl_shaped_call_profile(range_prefix);
        if (!profile) {
            return std::nullopt;
        }
        if (hir_vhdl_shaped_active()
            && hir_vhdl_shaped_prefix(source.operands.front()) != nullptr) {
            return std::nullopt;
        }
        container = lower_hir_vhdl_shaped_call(range_prefix, *profile);
    } else if (hir_vhdl_shaped_active()) {
        const auto* local = hir_vhdl_shaped_slice_prefix(range_prefix);
        if (local == nullptr
            || hir_vhdl_shaped_slice_prefix(source.operands.front())
                != nullptr) {
            return std::nullopt;
        }
        const auto bound = bind_hir_vhdl_shaped(*local, span);
        if (!bound) {
            return std::optional<RegisterId> { };
        }
        container = bound->local.container;
    } else {
        return std::nullopt;
    }
    const auto range = hir_expression_range(
        source.operands.front(), hir_process_scope_);
    const auto source_width = hir_expression_width(
        source.operands.front(), hir_process_scope_);
    if (!container || !range || !source_width || *source_width == 0U
        || expected_width == 0U) {
        report("FSIM-ELAB-VHSLICE-001",
            "a slice by a range known only at run time requires a packed "
            "prefix of concrete range and a context of known length",
            span);
        return std::optional<RegisterId> { };
    }
    // The slice's direction is the prefix's (8.5).
    const bool reverse
        = selector->vhdl->predefined_attribute == Attribute::reverse_range;
    const auto ascending = resize_register(
        query(*container, VhdlShapedAttribute::ascending, *selected, 1U), 32U,
        false);
    const std::int64_t required = range->descending == reverse ? 1 : 0;
    process_.operations.emplace_back(IntegerCheck {
        ascending, required, required });
    const auto left = query(*container,
        reverse ? VhdlShapedAttribute::right : VhdlShapedAttribute::left,
        *selected, 64U);
    const auto right = query(*container,
        reverse ? VhdlShapedAttribute::left : VhdlShapedAttribute::right,
        *selected, 64U);
    const auto part = lower_hir_vhdl_dynamic_part(
        *range, left, right, *source_width, expected_width);
    const auto input = part
        ? lower_hir_expression(source.operands.front(), *source_width)
        : std::nullopt;
    if (!input) {
        return std::optional<RegisterId> { };
    }
    const auto destination = allocate_register(
        expected_width, register_domain(*input));
    process_.operations.emplace_back(DynamicPartSelect {
        destination,
        *input,
        part->base,
        part->left,
        part->right,
        part->width,
        part->increasing,
        part->source_descending,
        is_two_state_domain(register_domain(*input)),
        part->base_offset,
    });
    return std::optional { destination };
}

} // namespace fsim::elaboration
