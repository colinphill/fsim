// SPDX-License-Identifier: Apache-2.0
#include "hierarchy_sv_type_layout_internal.hpp"
#include "fsim/support/stack_growth.hpp"
#include "fsim/support/systemverilog_literal.hpp"

#include "elaborator_internal.hpp"
#include "fsim/semantic/compiled_design_resolver.hpp"
#include "fsim/support/active_set.hpp"
#include "hierarchy_sv_constant_evaluator.hpp"
#include "fsim/frontend/systemverilog_scalars.hpp"
#include "fsim/runtime/packed_value.hpp"
#include "fsim/runtime/simir_container_value.hpp"
#include "fsim/runtime/vpi_types.hpp"
#include "fsim/semantic/compiled_design_specialization.hpp"
#include "fsim/semantic/model.hpp"
#include "fsim/semantic/systemverilog_hir.hpp"

#include <algorithm>
#include <bit>
#include <cstdint>
#include <exception>
#include <iterator>
#include <limits>
#include <string>
#include <string_view>
#include <unordered_set>
#include <utility>
#include <cstddef>
#include <optional>
#include <stdexcept>
#include <vector>
#include "hierarchy_sv_parameters_internal.hpp"
#include "virtual_interface_definition.hpp"

namespace fsim::elaboration::hierarchy_sv_type_layout_detail {
using namespace runtime::simir;
using namespace elaboration_detail;
using namespace hierarchy_sv_parameters_detail;

namespace {

// The type-parameter formal a type reference names: the one formal whose
// declared type is the reference's target among the specialization's
// actuals, else the type parameter its spelling resolves to in `scope`.
// Empty when none is found or the target matches several formals.
// `name_only_without_target` limits the name lookup to an unresolved target.
std::optional<semantic::DeclarationId> specialized_type_parameter_formal(
    const semantic::SpecializedHirUnit& working_specialization,
    const semantic::CompiledDesignResolver& resolver,
    const semantic::sv::TypeReference& reference,
    const semantic::ScopeId scope, const bool name_only_without_target)
{
    std::optional<semantic::DeclarationId> formal_id;
    if (reference.target.target.valid()) {
        for (const auto& actual :
            working_specialization.specialization().actual_identities) {
            const auto formal = working_specialization.find_declaration(
                actual.declaration);
            if (!formal || formal->systemverilog == nullptr
                || formal->systemverilog->form
                    != semantic::sv::DeclarationForm::type_parameter
                || !formal->systemverilog->declared_type
                || *formal->systemverilog->declared_type
                    != reference.target.target) {
                continue;
            }
            if (formal_id && *formal_id != actual.declaration) {
                return std::nullopt;
            }
            formal_id = actual.declaration;
        }
    }
    if (formal_id || !reference.names_type()
        || semantic::sv::names_builtin_type(reference)
        || (name_only_without_target && reference.target.target.valid())) {
        return formal_id;
    }
    const auto named = resolver
        .resolve_systemverilog_named_type(
            semantic::sv::type_target_path(reference), scope)
        .unique();
    const auto formal = named
        ? working_specialization.find_declaration(*named)
        : std::nullopt;
    return formal && formal->systemverilog != nullptr
            && formal->systemverilog->form
                == semantic::sv::DeclarationForm::type_parameter
        ? named
        : std::nullopt;
}

} // namespace

std::optional<std::int64_t> sized_range_bound(
    const semantic::SpecializedHirUnit& specialization,
    const semantic::ExpressionId expression)
{
    // A range bound is a self-determined constant expression: sized operands
    // keep their widths (IEEE 1800-2017 11.6.1, 11.8.1). Only a bound with a
    // sized literal operand can wrap, so the width-aware evaluator decides
    // just those.
    const auto sized_literal = [&](const auto& self,
                                   const semantic::ExpressionId id,
                                   const std::size_t depth) -> bool {
        const auto view = specialization.find_expression(id);
        if (!view || view->systemverilog == nullptr) {
            return false;
        }
        const auto& source = *view->systemverilog;
        if (source.kind == semantic::sv::ExpressionKind::integer_literal
            || source.kind == semantic::sv::ExpressionKind::logic_literal) {
            const auto literal = support::systemverilog_literal(source.text);
            return literal && literal->size;
        }
        return std::ranges::any_of(source.operands,
            [&](const semantic::ExpressionId operand) {
                return support::with_stack([&] { return self(self, operand, depth + 1U); });
            });
    };
    const auto width_aware = [&]() -> std::optional<std::int64_t> {
        std::string error;
        if (const auto value = evaluate_hir_systemverilog_constant(
                specialization, expression, error);
            value && !value->unbounded) {
            return value->integer_value();
        }
        return std::nullopt;
    };
    if (sized_literal(sized_literal, expression, 0U)) {
        if (const auto integer = width_aware()) {
            return integer;
        }
    }
    if (const auto integer
        = specialization.evaluate_integral_expression(expression)) {
        return integer;
    }
    // An operand wider than 64 bits (a wide parameter) still folds to a
    // bound when evaluated at its own width.
    return width_aware();
}

std::optional<PackedElementViolation> systemverilog_packed_element_violation(
    const semantic::SpecializedHirUnit& specialization,
    const semantic::sv::TypeReference& type, const semantic::ScopeId scope)
{
    const auto builtin = [](const semantic::sv::TypeReference& reference) {
        return !reference.packed_over_named_type
            && reference.container_element_types.empty()
            && (!reference.names_type()
                || (reference.builtin != support::SystemVerilogBuiltinType::none
                    && reference.builtin
                        != support::SystemVerilogBuiltinType::void_type)
                || reference.net_kind != support::SystemVerilogNetKind::none);
    };
    const auto& design = specialization.design();
    std::unordered_set<std::uint32_t> visiting;
    const auto check = [&](const auto& self,
                           const semantic::SpecializedHirUnit& unit,
                           const semantic::sv::TypeReference& reference,
                           const semantic::ScopeId use_scope,
                           const bool class_members)
        -> std::optional<PackedElementViolation> {
        if (builtin(reference)) {
            return std::nullopt;
        }
        const auto effective = semantic::CompiledDesignResolver { unit }
                                   .effective_systemverilog_type(
                                       reference, use_scope);
        // The dimensions stay uncomposed over the name when its actual is
        // not a packed type; also on a typedef the type selects.
        if ((reference.packed_over_named_type && !effective)
            || (effective && effective->packed_over_named_type)) {
            const auto& over = effective && effective->packed_over_named_type
                    && !effective->target.spelling.empty()
                ? effective->target.spelling
                : reference.target.spelling;
            return PackedElementViolation { over, { } };
        }
        const auto& resolved = effective ? *effective : reference;
        for (const auto& element : resolved.container_element_types) {
            if (auto found = support::with_stack([&] {
                    return self(self, unit, element, use_scope, class_members);
                })) {
                return found;
            }
        }
        if (resolved.target.target.valid()
            && visiting.insert(resolved.target.target.value()).second) {
            const auto definition = unit.find_type(resolved.target.target);
            if (definition && definition->systemverilog != nullptr) {
                const auto declared = unit.find_declaration(
                    definition->systemverilog->declaration);
                const auto member_scope = declared
                        && declared->systemverilog != nullptr
                    ? declared->systemverilog->scope
                    : use_scope;
                for (const auto& member : definition->systemverilog->members) {
                    const semantic::SystemVerilogMemberType member_type {
                        resolved, member.type };
                    if (auto found = support::with_stack([&] {
                            return self(self, unit, *member_type, member_scope,
                                class_members);
                        })) {
                        if (found->member.empty()) {
                            found->member = member.name;
                        }
                        return found;
                    }
                }
            }
            visiting.erase(resolved.target.target.value());
        }
        // A parameterized class's properties are typed by its parameters,
        // which the class type's actuals bind (8.25); the handles among them
        // are not followed further.
        if (!class_members || resolved.class_identity.empty()) {
            return std::nullopt;
        }
        const auto* declaration
            = design.systemverilog_class(resolved.class_identity);
        if (declaration == nullptr
            || std::ranges::none_of(declaration->parameters,
                &semantic::sv::ClassParameter::type_parameter)) {
            return std::nullopt;
        }
        // Only a property typed by dimensions over a name, or by a named
        // type other than a class, can declare such dimensions.
        if (std::ranges::none_of(declaration->properties,
                [&](const semantic::sv::ClassProperty& property) {
                    return !builtin(property.type)
                        && property.type.class_identity.empty();
                })) {
            return std::nullopt;
        }
        const auto derived = unit.with_class_scope_actuals(
            semantic::CompiledDesignResolver { unit }
                .systemverilog_class_scope_actuals(*declaration, resolved));
        if (derived == nullptr) {
            return std::nullopt;
        }
        for (const auto& property : declaration->properties) {
            if (auto found = self(self, *derived, property.type,
                    declaration->scope, false)) {
                if (found->member.empty()) {
                    found->member = property.name;
                }
                return found;
            }
        }
        return std::nullopt;
    };
    return check(check, specialization, type, scope, true);
}

std::optional<std::size_t> systemverilog_declaration_width(
    const semantic::SpecializedHirUnit& working_specialization,
    const semantic::sv::Declaration& declaration)
{
    if (!declaration.interface_type.empty()
        || (declaration.type
            && declaration.type->target.spelling == "interface")) {
        return 64U;
    }
    if (!declaration.type) {
        return std::nullopt;
    }
    const auto boundary = [&](const std::optional<std::int64_t> value,
                              const std::optional<semantic::ExpressionId>
                                  expression) {
        return expression
            ? sized_range_bound(working_specialization, *expression)
            : value;
    };
    std::unordered_set<std::uint32_t> visiting;
    const semantic::CompiledDesignResolver type_resolver {
        working_specialization
    };
    // Use a width stamped on the actual for its exact type-parameter formal
    // before resolver expansion replaces that formal with its base type.
    const auto specialized_type_parameter_actual_width =
        [&working_specialization, &type_resolver, &declaration, &boundary](
            const semantic::sv::TypeReference& reference)
        -> std::optional<std::size_t> {
        if (reference.container_form
            || !reference.unpacked_dimensions.empty()) {
            return std::nullopt;
        }

        const auto formal_id = specialized_type_parameter_formal(
            working_specialization, type_resolver, reference,
            declaration.scope, false);
        if (!formal_id) {
            return std::nullopt;
        }

        const auto& actuals
            = working_specialization.specialization().actual_identities;
        const auto actual = std::ranges::find(actuals, *formal_id,
            &semantic::SpecializedHirActualIdentity::declaration);
        if (actual == actuals.end() || !actual->systemverilog_type
            || actual->systemverilog_type->container_form
            || !actual->systemverilog_type->unpacked_dimensions.empty()
            || !actual->systemverilog_type->executable_width
            || *actual->systemverilog_type->executable_width == 0U
            || *actual->systemverilog_type->executable_width
                > std::numeric_limits<std::size_t>::max()) {
            return std::nullopt;
        }
        auto width = static_cast<std::size_t>(
            *actual->systemverilog_type->executable_width);
        std::size_t extent { 1U };
        const auto include_range =
            [&](const semantic::sv::PackedRange& range) {
                const auto left = boundary(
                    range.left, range.left_expression);
                const auto right = boundary(
                    range.right, range.right_expression);
                if (!left || !right) {
                    return false;
                }
                const auto distance = elaboration_detail::index_distance(
                    *left, *right);
                if (distance >= std::numeric_limits<std::size_t>::max()) {
                    return false;
                }
                const auto dimension_extent
                    = static_cast<std::size_t>(distance + 1U);
                if (dimension_extent == 0U
                    || dimension_extent
                        > std::numeric_limits<std::size_t>::max() / extent) {
                    return false;
                }
                extent *= dimension_extent;
                return true;
            };
        for (const auto& dimension : reference.packed_dimensions) {
            if (!include_range(dimension)) {
                return std::nullopt;
            }
        }
        // The actual's own flat range, projected onto the formal reference,
        // is already its width (7.2.1, 6.20.3).
        const auto& actual_type = *actual->systemverilog_type;
        const bool range_is_actual_width = reference.packed_range
            && actual_type.packed_range
            && actual_type.packed_dimensions.empty()
            && reference.packed_range->left == actual_type.packed_range->left
            && reference.packed_range->right
                == actual_type.packed_range->right
            && !reference.packed_range->left_expression
            && !reference.packed_range->right_expression
            && actual_type.packed_range->left
            && actual_type.packed_range->right
            && elaboration_detail::index_distance(
                   *actual_type.packed_range->left,
                   *actual_type.packed_range->right)
                    + 1U
                == width;
        if (reference.packed_dimensions.empty()
            && reference.packed_range && !range_is_actual_width
            && !include_range(*reference.packed_range)) {
            return std::nullopt;
        }
        if (extent > std::numeric_limits<std::size_t>::max() / width) {
            return std::nullopt;
        }
        width *= extent;
        return width;
    };
    std::size_t tagged_member_depth { };
    const auto resolve = [&](const auto& self,
                             const semantic::sv::TypeReference& reference)
        -> std::optional<std::size_t> {
        if (reference.virtual_interface) {
            return 64U;
        }
        // Dimensions over a type parameter compose with its actual here.
        if (reference.packed_over_named_type) {
            const auto effective
                = type_resolver.effective_systemverilog_type(
                    reference, declaration.scope);
            if (!effective || effective->packed_over_named_type) {
                return std::nullopt;
            }
            return self(self, *effective);
        }
        std::optional<std::size_t> width
            = specialized_type_parameter_actual_width(reference);
        if (!width && reference.packed_range) {
            const auto& range = *reference.packed_range;
            const auto left = boundary(
                range.left, range.left_expression);
            const auto right = boundary(
                range.right, range.right_expression);
            if (!left || !right) {
                return std::nullopt;
            }
            const auto distance = elaboration_detail::index_distance(
                *left, *right);
            if (distance < std::numeric_limits<std::size_t>::max()) {
                width = static_cast<std::size_t>(distance + 1U);
            }
        }
        if (!width) {
            const auto effective
                = type_resolver.effective_systemverilog_type(
                    reference, declaration.scope);
            if (effective && *effective != reference) {
                return self(self, *effective);
            }
        }
        if (!width && reference.target.target.valid()) {
            if (visiting.insert(reference.target.target.value()).second) {
                const auto definition = working_specialization.find_type(
                    reference.target.target);
                if (definition && definition->systemverilog != nullptr) {
                    const auto& record = *definition->systemverilog;
                    // A tagged union is laid out as tag and payload; an
                    // unpacked structure member of one shares that bit
                    // layout (the representation is not observable,
                    // IEEE 1800-2017 7.3.2).
                    const bool packed_aggregate
                        = record.form
                            == semantic::sv::TypeForm::packed_structure
                        || record.form
                            == semantic::sv::TypeForm::packed_union
                        || (record.form
                                == semantic::sv::TypeForm::tagged_union
                            && !systemverilog_tagged_union_aggregate(
                                working_specialization, record))
                        || (tagged_member_depth != 0U
                            && record.form
                                == semantic::sv::TypeForm::unpacked_structure);
                    if (packed_aggregate && !record.members.empty()) {
                        std::size_t aggregate_width { };
                        bool valid = true;
                        const bool union_layout
                            = record.form
                                == semantic::sv::TypeForm::packed_union
                            || record.form
                                == semantic::sv::TypeForm::tagged_union;
                        const bool tagged
                            = record.form
                            == semantic::sv::TypeForm::tagged_union;
                        tagged_member_depth += tagged ? 1U : 0U;
                        for (const auto& member : record.members) {
                            const semantic::SystemVerilogMemberType
                                member_type { reference, member.type };
                            const auto member_width
                                = self(self, *member_type);
                            if (!member_width || *member_width == 0U
                                || (!union_layout
                                    && *member_width
                                        > std::numeric_limits<
                                              std::size_t>::max()
                                            - aggregate_width)) {
                                valid = false;
                                break;
                            }
                            if (union_layout) {
                                aggregate_width = std::max(
                                    aggregate_width, *member_width);
                            } else {
                                aggregate_width += *member_width;
                            }
                        }
                        tagged_member_depth -= tagged ? 1U : 0U;
                        if (valid
                            && record.form
                                == semantic::sv::TypeForm::tagged_union) {
                            const auto tag_width
                                = std::max<std::size_t>(
                                    1U,
                                    static_cast<std::size_t>(
                                        std::bit_width(
                                            record.members.size() - 1U)));
                            if (tag_width
                                > std::numeric_limits<std::size_t>::max()
                                    - aggregate_width) {
                                valid = false;
                            } else {
                                aggregate_width += tag_width;
                            }
                        }
                        if (valid && aggregate_width != 0U) {
                            width = aggregate_width;
                        }
                    }
                    if (!width && !packed_aggregate) {
                        width = self(self, record.base);
                    }
                    visiting.erase(reference.target.target.value());
                } else {
                    visiting.erase(reference.target.target.value());
                }
            }
        }
        if (!width && reference.executable_width) {
            const auto executable = *reference.executable_width;
            if (executable == 0U
                || executable > std::numeric_limits<std::size_t>::max()) {
                return std::nullopt;
            }
            width = static_cast<std::size_t>(executable);
        }
        if (!width) {
            width = 1U;
        }
        if (!width
            || reference.container_form
                != semantic::sv::TypeForm::static_array) {
            return width;
        }
        for (const auto& dimension : reference.unpacked_dimensions) {
            const auto left = boundary(
                dimension.left, dimension.left_expression);
            const auto right = boundary(
                dimension.right, dimension.right_expression);
            if (!left || !right) {
                return std::nullopt;
            }
            const auto count
                = elaboration_detail::index_distance(*left, *right) + 1U;
            if (count == 0U
                || count
                    > std::numeric_limits<std::size_t>::max() / *width) {
                return std::nullopt;
            }
            *width *= static_cast<std::size_t>(count);
        }
        return width;
    };
    return resolve(resolve, *declaration.type);
}

bool systemverilog_tagged_union_aggregate(
    const semantic::SpecializedHirUnit& specialization,
    const semantic::sv::TypeDefinition& type)
{
    if (type.form != semantic::sv::TypeForm::tagged_union) {
        return false;
    }
    const semantic::CompiledDesignResolver resolver { specialization };
    std::unordered_set<std::uint32_t> visiting;
    const auto unpacked = [&](const auto& self,
                              const semantic::sv::TypeDefinition& record)
        -> bool {
        const auto declaration = record.declaration.valid()
            ? specialization.find_declaration(record.declaration)
            : std::nullopt;
        const auto scope = declaration && declaration->systemverilog != nullptr
            ? declaration->systemverilog->scope
            : specialization.scope();
        return std::ranges::any_of(record.members,
            [&](const semantic::sv::PackedMember& member) {
                const auto effective
                    = resolver.effective_systemverilog_type(member.type, scope)
                          .value_or(member.type);
                using Builtin = support::SystemVerilogBuiltinType;
                if (effective.container_form
                    || !effective.unpacked_dimensions.empty()
                    || effective.value_form == semantic::sv::TypeForm::string
                    || effective.builtin == Builtin::string
                    || support::systemverilog_real_family(effective.builtin)) {
                    return true;
                }
                if (!effective.target.target.valid()
                    || !visiting.insert(effective.target.target.value())
                            .second) {
                    return false;
                }
                const auto definition
                    = specialization.find_type(effective.target.target);
                if (!definition || definition->systemverilog == nullptr) {
                    return false;
                }
                // A nested structure or union is laid out with the tagged
                // union unless one of its own members has no packed form.
                const auto form = definition->systemverilog->form;
                return (form == semantic::sv::TypeForm::unpacked_structure
                           || form == semantic::sv::TypeForm::unpacked_union
                           || form == semantic::sv::TypeForm::tagged_union)
                    && self(self, *definition->systemverilog);
            });
    };
    return unpacked(unpacked, type);
}

std::optional<runtime::SystemVerilogVpiTypeDescriptor>
systemverilog_vpi_declared_type(
    const semantic::SpecializedHirUnit& specialization,
    const semantic::sv::TypeReference& reference,
    const semantic::ScopeId scope)
{
    using Descriptor = runtime::SystemVerilogVpiTypeDescriptor;
    using Kind = runtime::SystemVerilogVpiDescriptorKind;
    using Category = runtime::SystemVerilogVpiValueCategory;
    using Form = semantic::sv::TypeForm;
    const semantic::CompiledDesignResolver resolver { specialization };
    const auto bound = [&](const std::optional<std::int64_t> value,
                           const std::optional<semantic::ExpressionId> expression)
        -> std::optional<std::int64_t> {
        return expression ? sized_range_bound(specialization, *expression)
                          : value;
    };
    // A type's declaration scope resolves its names; an anonymous record
    // written in place resolves them where it is used (IEEE 1800-2023 26.3).
    const auto scope_of = [&](const semantic::sv::TypeDefinition& record,
                              const semantic::ScopeId use_scope) {
        const auto declaration = record.declaration.valid()
            ? specialization.find_declaration(record.declaration)
            : std::nullopt;
        return declaration && declaration->systemverilog != nullptr
            ? declaration->systemverilog->scope
            : use_scope;
    };
    support::ActiveSet<semantic::sv::TypeReference> shape_active;
    const auto shape = [&](const auto& self,
                           const semantic::sv::TypeReference& input,
                           const semantic::ScopeId use_scope,
                           const unsigned depth) -> std::optional<Descriptor> {
        if (input.virtual_interface
            || !input.class_identity.empty() || input.type_of) {
            return std::nullopt;
        }
        // A type that names itself again has no shape.
        if (!shape_active.enter(input)) {
            return std::nullopt;
        }
        const support::ActiveSet<semantic::sv::TypeReference>::Entry
            shape_entry { shape_active };
        // A fixed unpacked array of its element type, its dimensions
        // outermost first (IEEE 1800-2023 7.4.2).
        if (!input.unpacked_dimensions.empty()
            && (!input.container_form
                || *input.container_form == Form::static_array)) {
            auto element_type = input;
            element_type.unpacked_dimensions.clear();
            element_type.container_form.reset();
            element_type.container_element_types.clear();
            if (element_type.value_form == Form::static_array) {
                element_type.value_form.reset();
            }
            auto element = support::with_stack([&] { return self(self, element_type, use_scope, depth + 1U); });
            if (!element) {
                return std::nullopt;
            }
            Descriptor array;
            array.kind = Kind::UnpackedArray;
            array.category = Category::None;
            array.width = 0U;
            for (const auto& range : input.unpacked_dimensions) {
                const auto left = bound(range.left, range.left_expression);
                const auto right = bound(range.right, range.right_expression);
                if (!left || !right) {
                    return std::nullopt;
                }
                array.ranges.push_back({ *left, *right });
            }
            array.children.push_back(std::move(*element));
            return array;
        }
        if (input.container_form || !input.unpacked_dimensions.empty()) {
            return std::nullopt;
        }
        if (const auto effective
            = resolver.effective_systemverilog_type(input, use_scope);
            effective && *effective != input) {
            return support::with_stack([&] { return self(self, *effective, use_scope, depth + 1U); });
        }
        if (input.packed_over_named_type) {
            return std::nullopt;
        }
        const auto definition = input.target.target.valid()
            ? specialization.find_type(input.target.target)
            : std::nullopt;
        const auto* const record = definition
            ? definition->systemverilog
            : nullptr;
        // A resolved named type's reference carries its flattened width as
        // its packed range and as the last packed dimension; the dimensions
        // declared over it come first.
        std::vector<std::pair<std::int64_t, std::int64_t>> dimensions;
        auto declared = input.packed_dimensions;
        if (record != nullptr) {
            if (!declared.empty()) {
                declared.pop_back();
            }
        } else if (declared.empty() && input.packed_range) {
            declared.push_back(*input.packed_range);
        }
        std::uint64_t repeat = 1U;
        for (const auto& range : declared) {
            const auto left = bound(range.left, range.left_expression);
            const auto right = bound(range.right, range.right_expression);
            if (!left || !right) {
                return std::nullopt;
            }
            dimensions.emplace_back(*left, *right);
            repeat *= elaboration_detail::index_distance(*left, *right) + 1U;
        }
        std::optional<Descriptor> element;
        if (record != nullptr) {
            const auto record_scope = scope_of(*record, use_scope);
            switch (record->form) {
            case Form::alias:
            case Form::type_parameter:
            case Form::packed_integral:
                element = support::with_stack([&] { return self(self, record->base, record_scope, depth + 1U); });
                if (!element) {
                    return std::nullopt;
                }
                break;
            case Form::packed_structure:
            case Form::packed_union:
            case Form::unpacked_structure:
            case Form::unpacked_union: {
                Descriptor aggregate;
                aggregate.kind = record->form == Form::packed_union
                        || record->form == Form::unpacked_union
                    ? Kind::Union
                    : Kind::Struct;
                aggregate.category = Category::None;
                aggregate.width = 0U;
                aggregate.packed = record->form == Form::packed_structure
                    || record->form == Form::packed_union;
                aggregate.is_signed = aggregate.packed && record->base.signed_value;
                for (const auto& member : record->members) {
                    const semantic::SystemVerilogMemberType member_type {
                        input, member.type };
                    auto child = support::with_stack([&] { return self(self, *member_type, record_scope, depth + 1U); });
                    if (!child) {
                        return std::nullopt;
                    }
                    aggregate.children.push_back(std::move(*child));
                    aggregate.member_names.push_back(member.name);
                }
                if (aggregate.children.empty()) {
                    return std::nullopt;
                }
                element = std::move(aggregate);
                break;
            }
            case Form::enumeration: {
                // An enumeration without a base type is an int (6.19).
                auto base = record->base.target.resolved()
                        || record->base.names_type()
                    ? support::with_stack([&] { return self(self, record->base, record_scope, depth + 1U); })
                    : std::optional<Descriptor> { };
                if (!base) {
                    base.emplace();
                    base->category = Category::Integer2;
                    base->width = 32U;
                    base->is_signed = true;
                }
                if (base->kind != Kind::Scalar || base->width > 64U) {
                    return std::nullopt;
                }
                base->kind = Kind::Enum;
                // A literal without a value is the previous one plus one,
                // the first one 0 (6.19).
                std::int64_t next = 0;
                for (const auto& literal : record->enumeration_literals) {
                    if (literal.value) {
                        const auto value = specialization
                            .evaluate_integral_expression(*literal.value);
                        if (!value) {
                            return std::nullopt;
                        }
                        next = *value;
                    }
                    base->enum_literals.push_back({ literal.name,
                        runtime::PackedLogic4::from_aval_bval(base->width,
                            static_cast<std::uint64_t>(next), 0U) });
                    ++next;
                }
                element = std::move(base);
                break;
            }
            case Form::string:
                element.emplace();
                element->kind = Kind::String;
                element->category = Category::String;
                element->width = 0U;
                break;
            default:
                return std::nullopt;
            }
        }
        if (!element) {
            using Builtin = support::SystemVerilogBuiltinType;
            if (input.value_form == Form::string
                || input.builtin == Builtin::string) {
                if (!dimensions.empty()) {
                    return std::nullopt;
                }
                Descriptor text;
                text.kind = Kind::String;
                text.category = Category::String;
                text.width = 0U;
                return text;
            }
            // An integer atom has its own width; its packed range is the
            // implicit one (6.11).
            const std::uint32_t atom
                = support::systemverilog_integer_atom(input.builtin)
                ? support::systemverilog_builtin_width(input.builtin)
                : 0U;
            // An enumeration's base type keeps the enumeration form.
            if (atom == 0U && input.value_form
                && *input.value_form != Form::packed_integral
                && *input.value_form != Form::enumeration) {
                return std::nullopt;
            }
            if (atom == 0U && input.names_type()
                && !support::systemverilog_integer_vector(input.builtin)
                && input.net_kind == support::SystemVerilogNetKind::none) {
                return std::nullopt;
            }
            Descriptor scalar;
            scalar.category = input.builtin == Builtin::time ? Category::Time
                : atom != 0U
                ? (input.builtin == Builtin::integer || input.four_state
                          ? Category::Integer4
                          : Category::Integer2)
                : input.four_state || input.builtin != Builtin::bit
                ? Category::Logic4
                : Category::Bit2;
            const auto width = atom != 0U ? std::uint64_t { atom } : repeat;
            if (width > std::numeric_limits<std::uint32_t>::max()) {
                return std::nullopt;
            }
            scalar.width = static_cast<std::uint32_t>(width);
            scalar.is_signed = input.signed_value;
            return scalar;
        }
        if (dimensions.empty()) {
            return element;
        }
        if (element->kind == Kind::Scalar) {
            const auto width = std::uint64_t { element->width } * repeat;
            if (width > std::numeric_limits<std::uint32_t>::max()) {
                return std::nullopt;
            }
            element->width = static_cast<std::uint32_t>(width);
            return element;
        }
        if (element->kind != Kind::Enum && !element->packed) {
            return std::nullopt;
        }
        // A packed array of structures, unions or enumerations (37.18).
        Descriptor array;
        array.kind = Kind::PackedArray;
        array.category = Category::None;
        array.width = 0U;
        for (const auto& [left, right] : dimensions) {
            array.ranges.push_back({ left, right });
        }
        array.children.push_back(std::move(*element));
        return array;
    };
    return shape(shape, reference, scope, 0U);
}

std::optional<runtime::SystemVerilogVpiTypespec> systemverilog_vpi_typespec(
    const semantic::SpecializedHirUnit& specialization,
    const semantic::sv::TypeReference& reference, const semantic::ScopeId scope)
{
    using Typespec = runtime::SystemVerilogVpiTypespec;
    using Kind = runtime::SystemVerilogVpiTypespecKind;
    using ArrayKind = runtime::SystemVerilogVpiArrayKind;
    using Form = semantic::sv::TypeForm;
    const semantic::CompiledDesignResolver resolver { specialization };
    const auto range_of = [&](const semantic::sv::PackedRange& range)
        -> std::optional<runtime::SystemVerilogVpiRange> {
        const auto left = range.left_expression
            ? sized_range_bound(specialization, *range.left_expression)
            : range.left;
        const auto right = range.right_expression
            ? sized_range_bound(specialization, *range.right_expression)
            : range.right;
        if (!left || !right) {
            return std::nullopt;
        }
        return runtime::SystemVerilogVpiRange { *left, *right };
    };
    // The scope that resolves the names in a type's definition: its
    // declaration's, else (an anonymous structure, union or enumeration
    // written in place) the scope it is used in, where a wildcard import
    // makes a member's type visible (IEEE 1800-2023 26.3).
    const auto scope_of = [&](const semantic::sv::TypeDefinition& record,
                              const semantic::ScopeId use_scope) {
        const auto declaration = record.declaration.valid()
            ? specialization.find_declaration(record.declaration)
            : std::nullopt;
        return declaration && declaration->systemverilog != nullptr
            ? declaration->systemverilog->scope
            : use_scope;
    };
    // The bits of an integral or packed typespec.
    const auto bits = [](const auto& self, const Typespec& type) -> std::uint64_t {
        switch (type.kind) {
        case Kind::Struct:
        case Kind::Union: {
            std::uint64_t result = 0U;
            for (const auto& member : type.members) {
                const auto member_bits = self(self, member);
                result = type.kind == Kind::Struct
                    ? result + member_bits
                    : std::max(result, member_bits);
            }
            return result;
        }
        case Kind::Enum:
            return type.element.empty() ? 32U : self(self, type.element.front());
        case Kind::PackedArray: {
            auto result = type.element.empty() ? 0U
                                               : self(self, type.element.front());
            for (const auto& range : type.ranges) {
                result *= elaboration_detail::index_distance(
                              range.left, range.right)
                    + 1U;
            }
            return result;
        }
        case Kind::Byte:
            return 8U;
        case Kind::ShortInt:
            return 16U;
        case Kind::Int:
        case Kind::Integer:
            return 32U;
        case Kind::LongInt:
        case Kind::Time:
            return 64U;
        case Kind::Logic:
        case Kind::Bit: {
            std::uint64_t result = 1U;
            for (const auto& range : type.ranges) {
                result *= elaboration_detail::index_distance(
                              range.left, range.right)
                    + 1U;
            }
            return result;
        }
        default:
            return 0U;
        }
    };
    // The element count of a list of ranges.
    const auto product = [](const std::vector<runtime::SystemVerilogVpiRange>& ranges) {
        std::uint64_t result = 1U;
        for (const auto& range : ranges) {
            result *= elaboration_detail::index_distance(range.left, range.right)
                + 1U;
        }
        return result;
    };
    // Binding composes a typedef's own dimensions into the reference that
    // names it; they belong to the named level. A packed array typedef over
    // another named packed array holds only its own dimensions, the rest
    // being its element's (37.25 detail 8), so all of them are matched
    // first.
    const auto drop_named = [](std::vector<runtime::SystemVerilogVpiRange>& ranges,
                                const Typespec& named) {
        if (named.name.empty() || named.ranges.empty()) {
            return;
        }
        const auto drop = [&](const std::vector<runtime::SystemVerilogVpiRange>& own) {
            if (own.size() > ranges.size()
                || !std::equal(own.begin(), own.end(),
                    ranges.end() - static_cast<std::ptrdiff_t>(own.size()))) {
                return false;
            }
            ranges.resize(ranges.size() - own.size());
            return true;
        };
        auto all = named.ranges;
        for (const auto* level = &named; level->kind == Kind::PackedArray
             && !level->element.empty();) {
            level = &level->element.front();
            all.insert(all.end(), level->ranges.begin(), level->ranges.end());
        }
        if (all.size() == named.ranges.size() || !drop(all)) {
            (void)drop(named.ranges);
        }
    };
    // The interface typespec of `virtual interface_name#(actuals).modport`,
    // with the value of every parameter of the interface in declaration
    // order (IEEE 1800-2023 37.30 vpiParamAssign, by the rule of 37.32
    // detail 3): the actual the type gives it, taken by its formal's name or
    // by position as the association states (23.10) and evaluated where the
    // type is written, else the default the parameter was declared with,
    // evaluated in the interface with the actuals applied. The interface is
    // the definition the link step resolved the type to (3.13, 33), not a
    // unit of the same name.
    const auto interface_typespec
        = [&](const semantic::sv::TypeReference& input) {
              std::vector<runtime::SystemVerilogVpiParamAssign> assigns;
              const auto& design = specialization.design();
              const auto* const unit = virtual_interface_definition(
                  design, specialization.unit(), input);
              if (unit != nullptr) {
                  const auto& hir = design.systemverilog_hir;
                  struct Formal {
                      const semantic::sv::Declaration* declaration { };
                      semantic::DeclarationId id;
                      std::optional<std::int64_t> actual;
                      bool by_name { };
                  };
                  std::vector<Formal> formals;
                  std::size_t ordinal { };
                  for (const auto declaration_id : unit->declarations) {
                      const auto* const declaration
                          = hir.find_declaration(declaration_id);
                      if (declaration == nullptr
                          || declaration->form
                              != semantic::sv::DeclarationForm::parameter) {
                          continue;
                      }
                      const auto* const actual = semantic::sv::parameter_actual(
                          input.interface_parameter_actuals, ordinal++,
                          declaration->name);
                      const auto value = actual != nullptr
                              && actual->kind
                                  == semantic::sv::ActualKind::expression
                              && actual->expression
                          ? specialization.evaluate_integral_expression(
                                *actual->expression)
                          : std::nullopt;
                      formals.push_back({ declaration, declaration_id, value,
                          actual != nullptr && actual->formal
                              && !actual->formal->empty() });
                  }
                  std::vector<semantic::SpecializedHirActualIdentity> applied;
                  for (const auto& formal : formals) {
                      if (formal.actual) {
                          applied.push_back({ formal.id,
                              std::to_string(*formal.actual) });
                      }
                  }
                  const auto interface = semantic::make_specialized_hir_unit(
                      design, unit->id, applied);
                  for (const auto& formal : formals) {
                      auto value = formal.actual;
                      if (!value && interface
                          && formal.declaration->initializer) {
                          value = interface->evaluate_integral_expression(
                              *formal.declaration->initializer);
                      }
                      if (value) {
                          runtime::SystemVerilogVpiParamAssign assign;
                          assign.name = formal.declaration->name;
                          assign.value = *value;
                          assign.constant = true;
                          assign.connection_by_name = formal.by_name;
                          assigns.push_back(std::move(assign));
                      }
                  }
              }
              return runtime::make_systemverilog_vpi_interface_typespec(
                  input.interface_type, input.interface_modport,
                  std::string_view { }, std::move(assigns));
          };
    support::ActiveSet<semantic::sv::TypeReference> build_active;
    const auto build = [&](const auto& self,
                           const semantic::sv::TypeReference& input,
                           const semantic::ScopeId use_scope,
                           const unsigned depth) -> std::optional<Typespec> {
        // `type(expression)` (6.23), a foreach loop variable's type among
        // them (12.7.3): the typespec of the type it denotes here.
        if (input.type_of) {
            const auto denoted
                = resolver.named_systemverilog_type(input, use_scope);
            if (!denoted || denoted->type_of) {
                return std::nullopt;
            }
            return self(self, *denoted, use_scope, depth + 1U);
        }
        // A virtual interface's typespec is an interface typespec, named by
        // the typedef it was declared through (IEEE 1800-2023 37.29, 37.30);
        // the typedef is the type identity's record, never a spelling.
        if (input.virtual_interface && input.unpacked_dimensions.empty()
            && !input.container_form) {
            auto interface = interface_typespec(input);
            if (const auto definition = input.target.target.valid()
                    ? specialization.find_type(input.target.target)
                    : std::nullopt;
                definition && definition->systemverilog != nullptr
                && definition->systemverilog->form == Form::alias) {
                interface.name = definition->systemverilog->name;
            }
            return interface;
        }
        // A type that names itself again has no typespec.
        if (!build_active.enter(input)) {
            return std::nullopt;
        }
        const support::ActiveSet<semantic::sv::TypeReference>::Entry
            build_entry { build_active };
        // An unpacked dimension, leftmost first, or a dynamic array, queue
        // or associative array (IEEE 1800-2023 7.4, 7.5, 7.8, 7.10).
        if (input.container_form || !input.unpacked_dimensions.empty()) {
            Typespec array;
            array.kind = Kind::Array;
            auto element = input;
            bool nested_container = false;
            if (input.container_form) {
                array.array_kind
                    = *input.container_form == Form::dynamic_array
                    ? ArrayKind::Dynamic
                    : *input.container_form == Form::queue ? ArrayKind::Queue
                    : *input.container_form == Form::associative_array
                    ? ArrayKind::Associative
                    : ArrayKind::Static;
                if (array.array_kind != ArrayKind::Static) {
                    if (!input.container_element_types.empty()) {
                        element = input.container_element_types.front();
                    } else {
                        element.container_form.reset();
                    }
                    auto inner = support::with_stack([&] { return self(self, element, use_scope, depth + 1U); });
                    if (!inner) {
                        return std::nullopt;
                    }
                    array.element.push_back(std::move(*inner));
                    // The key type, unless the index is the wildcard (7.8.1).
                    if (array.array_kind == ArrayKind::Associative
                        && input.associative_index) {
                        semantic::sv::TypeReference index_reference
                            = input.associative_index_metadata
                            ? semantic::sv::
                                type_reference_from_associative_index_metadata(
                                    *input.associative_index_metadata)
                            : semantic::sv::TypeReference { };
                        index_reference.target = *input.associative_index;
                        if (auto key = support::with_stack([&] { return self(
                                self, index_reference, use_scope, depth + 1U); })) {
                            array.index.push_back(std::move(*key));
                        }
                    }
                    return array;
                }
                // A fixed array of dynamic arrays, queues or associative
                // arrays has that container as its element (`int a[2][$]`,
                // IEEE 1800-2023 7.4, 7.10).
                if (!input.container_element_types.empty()
                    && input.container_element_types.front().container_form
                    && *input.container_element_types.front().container_form
                        != Form::static_array) {
                    element = input.container_element_types.front();
                    nested_container = true;
                } else {
                    element.container_form.reset();
                }
            }
            for (const auto& range : input.unpacked_dimensions) {
                const auto bounds = range_of(range);
                if (!bounds) {
                    return std::nullopt;
                }
                array.ranges.push_back(*bounds);
            }
            if (!nested_container) {
                element.unpacked_dimensions.clear();
            }
            // The use's own form is the container's (static_array and the
            // like), not the element's; an element that is itself a dynamic
            // array, queue or associative array keeps its form (`int
            // a[2][$]`, IEEE 1800-2023 7.4, 7.10).
            if (element.value_form && *element.value_form != Form::string
                && *element.value_form != Form::packed_integral
                && *element.value_form != Form::enumeration
                && *element.value_form != Form::packed_structure
                && *element.value_form != Form::packed_union
                && *element.value_form != Form::unpacked_structure
                && *element.value_form != Form::unpacked_union
                && *element.value_form != Form::class_handle
                && *element.value_form != Form::dynamic_array
                && *element.value_form != Form::queue
                && *element.value_form != Form::associative_array) {
                element.value_form.reset();
            }
            // The element of an array of virtual interfaces is an interface
            // typespec (IEEE 1800-2023 37.29 example 1, 37.30).
            auto inner = support::with_stack([&] { return self(self, element, use_scope, depth + 1U); });
            if (!inner) {
                return std::nullopt;
            }
            if (inner->kind == Kind::Array) {
                drop_named(array.ranges, *inner);
                if (array.ranges.empty()) {
                    return inner;
                }
            }
            array.element.push_back(std::move(*inner));
            return array;
        }
        const auto definition = input.target.target.valid()
            ? specialization.find_type(input.target.target)
            : std::nullopt;
        const auto* const record = definition
            ? definition->systemverilog
            : nullptr;
        // A bound typedef is followed through its own record, which keeps
        // its name; the effective type, which expands it, is only for an
        // unbound name or a type parameter.
        if (record == nullptr || record->form == Form::type_parameter) {
            if (auto effective
                = resolver.named_systemverilog_type(input, use_scope);
                effective && *effective != input) {
                // The named type packed dimensions were composed over is
                // part of the use, not of what the lookup returns.
                if (!effective->composed_over.target.valid()) {
                    effective->composed_over = input.composed_over;
                }
                auto expanded = support::with_stack([&] { return self(self, *effective, use_scope, depth + 1U); });
                return expanded;
            }
        }
        // A resolved named type's reference carries its flattened width as
        // its last packed dimension; the dimensions declared over it come
        // first. Dimensions declared over a named type whose shape is
        // selected later are all its own (7.4.1).
        auto declared = input.packed_dimensions;
        if (input.packed_over_named_type) {
            if (declared.empty() && input.packed_range) {
                declared.push_back(*input.packed_range);
            }
        } else if (record != nullptr) {
            if (!declared.empty()) {
                declared.pop_back();
            }
        } else if (declared.empty() && input.packed_range) {
            declared.push_back(*input.packed_range);
        }
        std::vector<runtime::SystemVerilogVpiRange> dimensions;
        for (const auto& range : declared) {
            const auto bounds = range_of(range);
            if (!bounds) {
                return std::nullopt;
            }
            dimensions.push_back(*bounds);
        }
        // Packed dimensions composed over a named non-aggregate type left a
        // bare vector; the array is of that named type (7.4.1, 37.25). The
        // dimensions of the element are the trailing ones whose bit count
        // is the element's.
        if (record == nullptr && input.composed_over.target.valid()
            && !dimensions.empty()) {
            semantic::sv::TypeReference element_reference;
            element_reference.target = input.composed_over;
            element_reference.target_components = input.composed_over_components;
            if (auto element
                = support::with_stack([&] { return self(self, element_reference, use_scope, depth + 1U); });
                element && !element->name.empty()) {
                const auto element_bits = bits(bits, *element);
                const auto total = product(dimensions);
                auto outer = dimensions;
                if (element_bits != 0U && total % element_bits == 0U) {
                    while (!outer.empty()
                        && product(outer) > total / element_bits) {
                        outer.pop_back();
                    }
                    if (!outer.empty() && product(outer) == total / element_bits) {
                        Typespec array;
                        array.kind = Kind::PackedArray;
                        array.ranges = std::move(outer);
                        array.element.push_back(std::move(*element));
                        return array;
                    }
                    // No dimensions over the typedef: the type is that
                    // typedef itself, whose shape a typedef of it copied
                    // (7.4.1, 37.25 details 1, 8).
                    if (total == element_bits) {
                        return element;
                    }
                }
            }
        }
        if (record == nullptr) {
            const auto& spelling = input.target.spelling;
            // A class type names the specialization its actuals select
            // (8.25); a built-in class is named by its spelling (37.32).
            if (!input.class_identity.empty()
                || input.value_form == Form::class_handle) {
                Typespec handle;
                handle.kind = Kind::Class;
                handle.name = input.class_specialization.empty()
                    ? spelling
                    : input.class_specialization;
                handle.class_identity = input.class_specialization.empty()
                    ? input.class_identity
                    : input.class_specialization;
                return handle;
            }
            // The built-in classes of package std (15.4, 15.3, 9.7).
            if (const auto standard = input.standard_class;
                standard == support::SystemVerilogStandardClass::mailbox
                || standard == support::SystemVerilogStandardClass::semaphore
                || standard == support::SystemVerilogStandardClass::process) {
                Typespec handle;
                handle.kind = Kind::Class;
                handle.name = std::string {
                    support::systemverilog_standard_class_name(standard) };
                handle.standard_class = standard;
                return handle;
            }
            Typespec builtin;
            builtin.is_signed = input.signed_value;
            if (input.value_form == Form::string
                || input.builtin == support::SystemVerilogBuiltinType::string) {
                builtin.kind = Kind::String;
                builtin.is_signed = false;
                return builtin;
            }
            if (input.value_form && *input.value_form != Form::packed_integral
                && *input.value_form != Form::enumeration) {
                return std::nullopt;
            }
            using Builtin = support::SystemVerilogBuiltinType;
            std::optional<Kind> atom;
            switch (input.builtin) {
            case Builtin::byte: atom = Kind::Byte; break;
            case Builtin::shortint: atom = Kind::ShortInt; break;
            case Builtin::int_type: atom = Kind::Int; break;
            case Builtin::longint: atom = Kind::LongInt; break;
            case Builtin::integer: atom = Kind::Integer; break;
            case Builtin::time: atom = Kind::Time; break;
            case Builtin::real:
            case Builtin::realtime: atom = Kind::Real; break;
            case Builtin::shortreal: atom = Kind::ShortReal; break;
            case Builtin::event: atom = Kind::Event; break;
            case Builtin::chandle: atom = Kind::Chandle; break;
            default: break;
            }
            if (atom) {
                // An integer atom's packed range is its implicit one (6.11).
                builtin.kind = *atom;
                return builtin;
            }
            if (!spelling.empty()
                && !support::systemverilog_integer_vector(input.builtin)
                && input.net_kind == support::SystemVerilogNetKind::none) {
                return std::nullopt;
            }
            builtin.kind = input.builtin == Builtin::bit ? Kind::Bit
                                                          : Kind::Logic;
            builtin.ranges = std::move(dimensions);
            return builtin;
        }
        const auto record_scope = scope_of(*record, use_scope);
        std::optional<Typespec> named;
        // A typedef of an unpacked array (7.4.2), or of packed dimensions
        // over a named structure or union (7.4.1): an array named by it.
        // A typedef of a structure or union that its own declaration
        // defines names an anonymous record (37.25 detail 5).
        const auto base_definition = record->base.target.target.valid()
                && record->base.target.target != record->id
            ? specialization.find_type(record->base.target.target)
            : std::nullopt;
        // Binding points a typedef of dimensions over a named structure at
        // that structure's own record; its declared range then spans more
        // than the structure's width.
        const bool dimensions_over_named
            = (record->form == Form::packed_structure
                  || record->form == Form::packed_union)
            && base_definition && base_definition->systemverilog != nullptr
            && (record->base.packed_range
                || !record->base.packed_dimensions.empty());
        if (record->container || dimensions_over_named) {
            Typespec array;
            auto element = record->base;
            if (record->container) {
                array.kind = Kind::Array;
                const auto form = record->container->form;
                array.array_kind = form == Form::dynamic_array
                    ? ArrayKind::Dynamic
                    : form == Form::queue           ? ArrayKind::Queue
                    : form == Form::associative_array ? ArrayKind::Associative
                                                      : ArrayKind::Static;
                for (const auto& range : record->container->static_dimensions) {
                    const auto bounds = range_of(range);
                    if (!bounds) {
                        return std::nullopt;
                    }
                    array.ranges.push_back(*bounds);
                }
                if (form == Form::associative_array
                    && record->container->associative_index) {
                    if (auto key = support::with_stack([&] { return self(self,
                            *record->container->associative_index,
                            record_scope, depth + 1U); })) {
                        array.index.push_back(std::move(*key));
                    }
                }
                element.container_form.reset();
                element.unpacked_dimensions.clear();
                // The typedef's own form is the container's; the element
                // type it names is not (7.4, 7.8: `typedef int aa_t
                // [string]`).
                if (element.value_form && *element.value_form != Form::string
                    && *element.value_form != Form::packed_integral
                    && *element.value_form != Form::enumeration) {
                    element.value_form.reset();
                }
            } else {
                array.kind = Kind::PackedArray;
                auto own = record->base.packed_dimensions;
                if (own.empty() && record->base.packed_range) {
                    own.push_back(*record->base.packed_range);
                }
                for (const auto& range : own) {
                    const auto bounds = range_of(range);
                    if (!bounds) {
                        return std::nullopt;
                    }
                    array.ranges.push_back(*bounds);
                }
                element.packed_dimensions.clear();
                element.packed_range.reset();
                element.packed_over_named_type = false;
            }
            // Packed dimensions composed over a named typedef (`elem_t
            // [1:3]`, `parrtype [2:1]`, 7.4.1): the element is that typedef,
            // which keeps its name, and the leading dimensions whose element
            // count is the composed width over the typedef's are this
            // typedef's own (37.25 details 1, 8).
            std::optional<Typespec> inner;
            if (array.kind == Kind::PackedArray
                && record->base.composed_over.target.valid()) {
                semantic::sv::TypeReference over;
                over.target = record->base.composed_over;
                over.target_components = record->base.composed_over_components;
                auto composed = support::with_stack([&] { return self(self, over, record_scope, depth + 1U); });
                const auto element_bits = composed && !composed->name.empty()
                    ? bits(bits, *composed)
                    : 0U;
                const auto total = product(array.ranges);
                if (element_bits != 0U && total % element_bits == 0U) {
                    auto outer = array.ranges;
                    while (!outer.empty()
                        && product(outer) > total / element_bits) {
                        outer.pop_back();
                    }
                    if (product(outer) == total / element_bits) {
                        array.ranges = std::move(outer);
                        inner = std::move(composed);
                    }
                }
            }
            const bool composed_element = inner.has_value();
            if (!composed_element) {
                inner = support::with_stack([&] { return self(self, element, record_scope, depth + 1U); });
            }
            if (!inner) {
                return std::nullopt;
            }
            // The last range may be the flattened width of all of them.
            if (!composed_element && array.kind == Kind::PackedArray
                && !array.ranges.empty()) {
                std::uint64_t outer = 1U;
                for (std::size_t index = 0U; index + 1U < array.ranges.size();
                     ++index) {
                    outer *= elaboration_detail::index_distance(
                                 array.ranges[index].left,
                                 array.ranges[index].right)
                        + 1U;
                }
                const auto last = elaboration_detail::index_distance(
                                      array.ranges.back().left,
                                      array.ranges.back().right)
                    + 1U;
                if (last == bits(bits, *inner)
                    || last == outer * bits(bits, *inner)) {
                    array.ranges.pop_back();
                }
            }
            if (array.ranges.empty() && array.kind == Kind::PackedArray) {
                // A typedef of another named type is an alias of it; one of
                // the structure its own declaration defines is that type.
                // A typedef of a named packed array is that array (37.25
                // detail 1).
                auto aliased = std::move(*inner);
                named = aliased;
                named->alias.clear();
                if (composed_element
                        ? !aliased.name.empty()
                        : !base_definition->systemverilog->name.empty()) {
                    named->alias.push_back(std::move(aliased));
                }
                named->name = record->name;
                if (!composed_element) {
                    named->ranges.clear();
                }
                drop_named(dimensions, *named);
                if (dimensions.empty()) {
                    return named;
                }
                Typespec over;
                over.kind = Kind::PackedArray;
                over.ranges = std::move(dimensions);
                over.element.push_back(std::move(*named));
                return over;
            }
            array.element.push_back(std::move(*inner));
            array.name = record->name;
            named = std::move(array);
        } else {
    switch (record->form) {
            case Form::alias:
            case Form::type_parameter:
            case Form::packed_integral:
            case Form::static_array:
            case Form::dynamic_array:
            case Form::queue:
            case Form::associative_array:
            case Form::string: {
                named = support::with_stack([&] { return self(self, record->base, record_scope, depth + 1U); });
                if (!named) {
                    return std::nullopt;
                }
                // A type parameter's typespec is its actual (37.25 detail 11).
                if (record->form == Form::type_parameter) {
                    break;
                }
                // A typedef of a named type, or of a built-in type without
                // dimensions, is an alias of it (37.25 details 1, 6).
                if (!named->name.empty()
                    || (named->ranges.empty() && named->kind != Kind::Array
                        && named->kind != Kind::Interface
                        && named->kind != Kind::PackedArray
                        && named->kind != Kind::Struct
                        && named->kind != Kind::Union
                        && named->kind != Kind::Enum)) {
                    auto aliased = *named;
                    named->alias.clear();
                    named->alias.push_back(std::move(aliased));
                }
                named->name = record->name;
                break;
            }
            case Form::packed_structure:
            case Form::packed_union:
            case Form::unpacked_structure:
            case Form::unpacked_union:
            case Form::tagged_union: {
                Typespec aggregate;
                aggregate.kind = record->form == Form::packed_structure
                        || record->form == Form::unpacked_structure
                    ? Kind::Struct
                    : Kind::Union;
                aggregate.packed = record->form == Form::packed_structure
                    || record->form == Form::packed_union;
                aggregate.tagged = record->form == Form::tagged_union;
                aggregate.is_signed = aggregate.packed && record->base.signed_value;
                for (const auto& member : record->members) {
                    const semantic::SystemVerilogMemberType member_type {
                        input, member.type };
                    auto child = support::with_stack([&] { return self(self, *member_type, record_scope, depth + 1U); });
                    if (!child) {
                        return std::nullopt;
                    }
                    aggregate.members.push_back(std::move(*child));
                    aggregate.member_names.push_back(member.name);
                }
                aggregate.name = record->name;
                named = std::move(aggregate);
                break;
            }
            case Form::enumeration: {
                Typespec enumeration;
                enumeration.kind = Kind::Enum;
                // An enumeration without a base type is an int (6.19).
                auto base = record->base.target.resolved()
                        || record->base.names_type()
                    ? support::with_stack([&] { return self(self, record->base, record_scope, depth + 1U); })
                    : std::optional<Typespec> { };
                if (!base) {
                    base.emplace();
                    base->kind = Kind::Int;
                    base->is_signed = true;
                }
                const auto width = bits(bits, *base);
                if (width == 0U || width > 64U) {
                    return std::nullopt;
                }
                // A literal without a value is the previous one plus one, the
                // first one 0 (6.19).
                std::int64_t next = 0;
                for (const auto& literal : record->enumeration_literals) {
                    if (literal.value) {
                        const auto value = specialization
                            .evaluate_integral_expression(*literal.value);
                        if (!value) {
                            return std::nullopt;
                        }
                        next = *value;
                    }
                    enumeration.enum_constants.push_back({ literal.name,
                        runtime::PackedLogic4::from_aval_bval(
                            static_cast<std::uint32_t>(width),
                            static_cast<std::uint64_t>(next), 0U) });
                    ++next;
                }
                enumeration.element.push_back(std::move(*base));
                enumeration.name = record->name;
                named = std::move(enumeration);
                break;
            }
            case Form::class_handle: {
                Typespec handle;
                handle.kind = Kind::Class;
                handle.name = record->name;
                handle.class_identity = record->base.class_specialization.empty()
                    ? record->base.class_identity
                    : record->base.class_specialization;
                named = std::move(handle);
                break;
            }
            default:
                return std::nullopt;
            }
        }
        drop_named(dimensions, *named);
        // An unpacked array is not a packed element: the packed dimensions
        // a use inherits from the typedef's element type belong to the
        // typedef's own levels, not to a wrapper over it (7.4.1, 37.25).
        if (dimensions.empty() || named->kind == Kind::Array) {
            return named;
        }
        // Packed dimensions over a named type (7.4.1).
        Typespec array;
        array.kind = Kind::PackedArray;
        array.ranges = std::move(dimensions);
        array.element.push_back(std::move(*named));
        return array;
    };
    return build(build, reference, scope, 0U);
}

std::optional<ContainerType> systemverilog_container_type(
    const semantic::SpecializedHirUnit& working_specialization,
    const semantic::sv::TypeReference& reference)
{
    const auto nominal_identity = [&working_specialization](
                                      const semantic::sv::TypeReference& type) {
        if (!type.target.target.valid()) {
            return std::optional<std::uint32_t> { };
        }
        const auto definition = working_specialization.find_type(
            type.target.target);
        return definition && definition->systemverilog != nullptr
                && semantic::sv::has_nominal_type_identity(
                    definition->systemverilog->form)
            ? std::optional { semantic::sv::nominal_type_index(
                  type.target.target) }
            : std::optional<std::uint32_t> { };
    };
    const auto boundary = [&](const std::optional<std::int64_t> value,
                              const std::optional<semantic::ExpressionId> expression) {
        return expression
            ? working_specialization.evaluate_integral_expression(
                  *expression)
            : value;
    };
    // A reference to a named packed type with its own packed dimensions
    // (`packet_t [1:0]`, IEEE 1800-2017 7.4.1) is resolved to its whole
    // width; the named type gives the width of one element.
    const auto named_packed_width
        = [&](const semantic::sv::TypeReference& candidate,
              const std::uint64_t element_width)
        -> std::optional<std::uint64_t> {
        // A resolved named type's reference carries the dimensions declared
        // over it, then its own flattened width as the last packed
        // dimension; its executable width is only the type's when the type
        // is in another compilation unit.
        if (element_width != 0U && candidate.packed_dimensions.size() > 1U) {
            std::uint64_t count { element_width };
            for (std::size_t at = 0U; at < candidate.packed_dimensions.size(); ++at) {
                const auto& dimension = candidate.packed_dimensions[at];
                const auto left
                    = boundary(dimension.left, dimension.left_expression);
                const auto right
                    = boundary(dimension.right, dimension.right_expression);
                if (!left || !right) {
                    return std::nullopt;
                }
                const auto length = static_cast<std::uint64_t>(
                    *left >= *right ? *left - *right : *right - *left) + 1U;
                if (at + 1U == candidate.packed_dimensions.size()) {
                    if (length != element_width) {
                        count = 0U;
                    }
                    break;
                }
                if (count > std::numeric_limits<std::uint32_t>::max() / length) {
                    return std::nullopt;
                }
                count *= length;
            }
            if (count != 0U) {
                return count;
            }
        }
        if (element_width == 0U) {
            return element_width;
        }
        if (candidate.executable_width
            && *candidate.executable_width % element_width != 0U) {
            return std::nullopt;
        }
        auto whole = std::max(
            candidate.executable_width.value_or(0U), element_width);
        // Its packed range is the flattened whole width of a named type
        // from another compilation unit.
        if (candidate.packed_range) {
            const auto left = boundary(candidate.packed_range->left,
                candidate.packed_range->left_expression);
            const auto right = boundary(candidate.packed_range->right,
                candidate.packed_range->right_expression);
            if (left && right) {
                const auto length = static_cast<std::uint64_t>(
                    *left >= *right ? *left - *right : *right - *left) + 1U;
                if (length % element_width == 0U) {
                    whole = std::max(whole, length);
                }
            }
        }
        return whole;
    };
    std::unordered_set<std::uint32_t> visiting;
    // A typedef's own declaration scope resolves the names in it; a
    // reference into another unit (`$unit`, an imported package) has no
    // bound target until it is resolved there (IEEE 1800-2017 3.12.1).
    const auto definition_scope = [&](const semantic::sv::TypeDefinition& type,
                                      const semantic::ScopeId fallback) {
        const auto declaration = type.declaration.valid()
            ? working_specialization.find_declaration(type.declaration)
            : std::nullopt;
        return declaration && declaration->systemverilog != nullptr
            ? declaration->systemverilog->scope
            : fallback;
    };
    const auto profile = [&](const auto& self,
                             const semantic::sv::TypeReference& unresolved,
                             const bool box_leaf,
                             const semantic::ScopeId scope)
        -> std::optional<ContainerType> {
        auto candidate = unresolved;
        // A type typed in a class unit (`T` of `V::s_t`, IEEE 1800-2023
        // 8.25.1) denotes its actual there, though it names a target.
        if (!candidate.container_form
            && ((!candidate.target.target.valid() && candidate.names_type())
                || candidate.class_scope_unit)) {
            candidate = semantic::CompiledDesignResolver {
                working_specialization
            }.effective_systemverilog_type(candidate, scope)
                            .value_or(candidate);
        }
        if (candidate.container_form) {
            if (candidate.container_element_types.size() > 1U) {
                return std::nullopt;
            }
            auto leaf = candidate.container_element_types.empty()
                ? candidate
                : candidate.container_element_types.front();
            const auto form = *candidate.container_form;
            if (candidate.container_element_types.empty()) {
                leaf.container_form.reset();
                leaf.queue_maximum.reset();
                leaf.associative_index.reset();
                leaf.unpacked_dimensions.clear();
                leaf.container_element_types.clear();
            }
            const auto specialized_type_parameter_width = [&]()
                -> std::optional<std::size_t> {
                if (leaf.container_form
                    || !leaf.unpacked_dimensions.empty()) {
                    return std::nullopt;
                }
                const semantic::CompiledDesignResolver resolver {
                    working_specialization
                };
                const auto formal_id = specialized_type_parameter_formal(
                    working_specialization, resolver, leaf,
                    working_specialization.scope(), true);
                if (!formal_id) {
                    return std::nullopt;
                }
                const auto& actuals
                    = working_specialization.specialization()
                          .actual_identities;
                const auto actual = std::ranges::find(
                    actuals, *formal_id,
                    &semantic::SpecializedHirActualIdentity::declaration);
                if (actual == actuals.end() || !actual->systemverilog_type) {
                    return std::nullopt;
                }
                const auto formal
                    = working_specialization.find_declaration(*formal_id);
                if (!formal || formal->systemverilog == nullptr) {
                    return std::nullopt;
                }
                semantic::sv::Declaration width_declaration;
                width_declaration.scope = formal->systemverilog->scope;
                width_declaration.type = leaf;
                return systemverilog_declaration_width(
                    working_specialization, width_declaration);
            }();
            const semantic::CompiledDesignResolver type_resolver {
                working_specialization
            };
            leaf = type_resolver.effective_systemverilog_type(leaf, scope)
                       .value_or(leaf);
            auto element = self(self, leaf, false, scope);
            if (!element) {
                return std::nullopt;
            }
            if (specialized_type_parameter_width
                && !element->fixed && !element->queue
                && !element->associative
                && (element->element_kind == ContainerElementKind::Packed
                    || element->element_kind
                        == ContainerElementKind::Scalar)) {
                if (*specialized_type_parameter_width == 0U
                    || *specialized_type_parameter_width
                        > std::numeric_limits<std::uint32_t>::max()) {
                    return std::nullopt;
                }
                // The resolved type parameter may expand a typedef using its
                // unspecialized declaration body. Keep the exact packed width
                // retained for this owner specialization on the container
                // element that runtime indexing exposes.
                element->element_width = static_cast<std::uint32_t>(
                    *specialized_type_parameter_width);
            }
            ContainerType result;
            // A dynamic array has no dedicated ContainerType flag: it is
            // represented by fixed/queue/associative all being false.
            // Use the retained element type instead of those runtime
            // flags so an outer container does not flatten a nested
            // dynamic array into its leaf element profile.
            const auto nested_container
                = leaf.container_form.has_value();
            // A fixed array of a fixed array type (`row_t m[2]` with
            // `typedef logic [6:0] row_t[3:1]`) is one multi-dimensional
            // array, equivalent to `logic [6:0] m[2][3:1]` (IEEE 1800-2017
            // 6.22.2, 7.4.5).
            std::vector<ContainerDimension> inner_dimensions;
            if (nested_container
                && form == semantic::sv::TypeForm::static_array
                && element->fixed && !element->queue
                && !element->associative && !element->aggregate_value
                && !element->dimensions.empty()
                && element->element_kind != ContainerElementKind::Container) {
                inner_dimensions = element->dimensions;
            }
            if (nested_container && inner_dimensions.empty()) {
                result.element_kind = ContainerElementKind::Container;
                result.element_width = 0U;
                result.element_types.push_back(std::move(*element));
            } else {
                result.element_kind = element->element_kind;
                result.scalar_kind = element->scalar_kind;
                result.element_width = element->element_width;
                result.two_state = element->two_state;
                result.signed_elements = element->signed_elements;
                result.union_aggregate = element->union_aggregate;
                result.tagged_union = element->tagged_union;
                result.element_nominal_type
                    = element->element_nominal_type;
                result.element_builtin_nominal
                    = element->element_builtin_nominal;
                result.element_nominal_type_id
                    = element->element_nominal_type_id;
                result.element_types
                    = std::move(element->element_types);
                result.member_names
                    = std::move(element->member_names);
            }
            result.fixed
                = form == semantic::sv::TypeForm::static_array;
            result.queue = form == semantic::sv::TypeForm::queue;
            result.associative
                = form == semantic::sv::TypeForm::associative_array;
            if (result.associative
                && candidate.associative_index) {
                const auto& index = *candidate.associative_index;
                // The metadata keeps the index's packed range
                // (`[bit [63:0]]`, `[*]`).
                semantic::sv::TypeReference index_reference
                    = candidate.associative_index_metadata
                    ? semantic::sv::type_reference_from_associative_index_metadata(
                          *candidate.associative_index_metadata)
                    : semantic::sv::TypeReference { };
                index_reference.target = index;
                const bool packed_index = index_reference.packed_range
                    || !index_reference.packed_dimensions.empty();
                const auto effective_index
                    = type_resolver.underlying_systemverilog_type(
                                       index_reference,
                                       working_specialization.scope())
                          .value_or(index_reference);
                // The built-in index kind as written and after the typedef
                // chain (IEEE 1800-2023 6.11, 7.8.4).
                const auto direct_builtin = index_reference.builtin;
                const auto resolved_builtin
                    = effective_index.builtin
                        != support::SystemVerilogBuiltinType::none
                    ? effective_index.builtin
                    : direct_builtin;
                if (resolved_builtin
                    == support::SystemVerilogBuiltinType::string) {
                    result.index_width = 0U;
                    result.two_state_indices = true;
                    result.signed_indices = false;
                    result.string_indices = true;
                } else {
                    semantic::sv::Declaration index_declaration;
                    index_declaration.type = index_reference;
                    const auto width = systemverilog_declaration_width(
                        working_specialization,
                        index_declaration);
                    const auto builtin_index_width
                        = [](const support::SystemVerilogBuiltinType kind)
                        -> std::optional<std::uint32_t> {
                        const auto bits
                            = support::systemverilog_builtin_width(kind);
                        return bits == 0U ? std::nullopt
                                          : std::optional { bits };
                    };
                    const auto direct_builtin_width
                        = builtin_index_width(direct_builtin);
                    const auto resolved_builtin_width
                        = builtin_index_width(resolved_builtin);
                    if (width && *width > std::numeric_limits<std::uint32_t>::max()) {
                        return std::nullopt;
                    }
                    // A direct builtin index uses its language-defined
                    // width. A typedef can name a builtin base while
                    // adding a packed range, so use the fully resolved
                    // declaration width for a named index type.
                    result.index_width = direct_builtin_width
                            && !(packed_index && width)
                        ? *direct_builtin_width
                        : width
                        ? static_cast<std::uint32_t>(*width)
                        : resolved_builtin_width
                        ? *resolved_builtin_width
                        : 32U;
                    result.two_state_indices
                        = index.target.valid()
                        ? !effective_index.four_state
                        : !support::systemverilog_four_state(resolved_builtin);
                    result.signed_indices
                        = index.target.valid()
                        ? effective_index.signed_value
                        : effective_index.signed_value
                            || support::systemverilog_builtin_default_signed(
                                resolved_builtin);
                }
            }
            if (result.queue && candidate.queue_maximum) {
                const auto maximum = working_specialization
                                         .evaluate_integral_expression(
                                             *candidate.queue_maximum);
                if (!maximum || *maximum < 0
                    || static_cast<std::uint64_t>(*maximum)
                        == std::numeric_limits<std::uint64_t>::max()) {
                    return std::nullopt;
                }
                result.maximum_elements
                    = static_cast<std::uint64_t>(*maximum) + 1U;
            }
            if (!result.fixed) {
                return result;
            }
            for (const auto& dimension :
                candidate.unpacked_dimensions) {
                const auto left = boundary(
                    dimension.left, dimension.left_expression);
                const auto right = boundary(
                    dimension.right, dimension.right_expression);
                if (!left || !right
                    || *left
                        < std::numeric_limits<std::int32_t>::min()
                    || *left
                        > std::numeric_limits<std::int32_t>::max()
                    || *right
                        < std::numeric_limits<std::int32_t>::min()
                    || *right
                        > std::numeric_limits<std::int32_t>::max()) {
                    return std::nullopt;
                }
                result.dimensions.emplace_back(
                    static_cast<std::int32_t>(*left),
                    static_cast<std::int32_t>(*right));
            }
            if (result.dimensions.empty()) {
                return std::nullopt;
            }
            result.dimensions.insert(result.dimensions.end(),
                inner_dimensions.begin(), inner_dimensions.end());
            result.index_left = result.dimensions.front().first;
            result.index_right = result.dimensions.front().second;
            return result;
        }

        ContainerType result;
        result.element_nominal_type_id = nominal_identity(candidate);
        if (candidate.value_form == semantic::sv::TypeForm::string
            || candidate.builtin == support::SystemVerilogBuiltinType::string) {
            result.element_kind = ContainerElementKind::String;
            result.element_width = 0U;
        } else if (candidate.target.target.valid()) {
            if (!visiting.insert(
                             candidate.target.target.value())
                    .second) {
                return std::nullopt;
            }
            const auto definition
                = working_specialization.find_type(
                    candidate.target.target);
            if (!definition
                || definition->systemverilog == nullptr) {
                visiting.erase(candidate.target.target.value());
                return std::nullopt;
            }
            const auto& type = *definition->systemverilog;
            const bool tagged_aggregate
                = systemverilog_tagged_union_aggregate(
                    working_specialization, type);
            if (type.form
                    == semantic::sv::TypeForm::unpacked_structure
                || type.form
                    == semantic::sv::TypeForm::unpacked_union
                || tagged_aggregate) {
                result.element_kind
                    = ContainerElementKind::Aggregate;
                result.element_width = 0U;
                result.union_aggregate = type.form
                    == semantic::sv::TypeForm::unpacked_union;
                result.aggregate_value = box_leaf;
                result.element_nominal_type_id
                    = nominal_identity(candidate);
                // A boxed packed leaf of `width` four-state bits.
                const auto packed_leaf = [](const std::uint32_t width) {
                    ContainerType leaf;
                    leaf.element_kind = ContainerElementKind::Packed;
                    leaf.element_width = width;
                    leaf.fixed = true;
                    leaf.index_left = 0;
                    leaf.index_right = 0;
                    leaf.dimensions.emplace_back(0, 0);
                    return leaf;
                };
                // The tag leads the members and has no name; a void member
                // holds no value.
                if (tagged_aggregate) {
                    result.tagged_union = true;
                    result.member_names.emplace_back();
                    result.element_types.push_back(packed_leaf(
                        std::max<std::uint32_t>(1U,
                            static_cast<std::uint32_t>(std::bit_width(
                                type.members.size() - 1U)))));
                }
                for (const auto& member : type.members) {
                    if (tagged_aggregate
                        && member.type.builtin
                            == support::SystemVerilogBuiltinType::void_type) {
                        result.member_names.push_back(member.name);
                        result.element_types.push_back(packed_leaf(1U));
                        continue;
                    }
                    auto member_type = self(self,
                        *semantic::SystemVerilogMemberType {
                            candidate, member.type },
                        true, definition_scope(type, scope));
                    if (!member_type) {
                        visiting.erase(
                            candidate.target.target.value());
                        return std::nullopt;
                    }
                    result.member_names.push_back(member.name);
                    result.element_types.push_back(
                        std::move(*member_type));
                }
                visiting.erase(candidate.target.target.value());
                return result;
            }
            if (type.form
                    == semantic::sv::TypeForm::packed_structure
                || type.form
                    == semantic::sv::TypeForm::packed_union) {
                std::uint64_t width { };
                bool two_state = !candidate.four_state;
                for (const auto& member : type.members) {
                    const auto member_type = self(self,
                        *semantic::SystemVerilogMemberType {
                            candidate, member.type },
                        false, definition_scope(type, scope));
                    if (!member_type
                        || member_type->fixed
                        || member_type->queue
                        || member_type->associative
                        || member_type->element_width == 0U) {
                        visiting.erase(
                            candidate.target.target.value());
                        return std::nullopt;
                    }
                    if (type.form
                        == semantic::sv::TypeForm::packed_union) {
                        width = std::max<std::uint64_t>(
                            width, member_type->element_width);
                    } else if (width
                        > std::numeric_limits<std::uint64_t>::max()
                            - member_type->element_width) {
                        visiting.erase(
                            candidate.target.target.value());
                        return std::nullopt;
                    } else {
                        width += member_type->element_width;
                    }
                    two_state = two_state
                        && member_type->two_state;
                }
                visiting.erase(candidate.target.target.value());
                // A bare name of an array of the aggregate has the array's
                // shape, which its declaration writes.
                const bool array = semantic::sv::declares_named_packed_array(type)
                    && candidate.packed_dimensions.empty()
                    && !candidate.packed_range;
                const auto whole
                    = named_packed_width(array ? type.base : candidate, width);
                if (!whole || *whole == 0U
                    || *whole
                        > std::numeric_limits<std::uint32_t>::max()) {
                    return std::nullopt;
                }
                width = *whole;
                result.element_kind = ContainerElementKind::Packed;
                result.element_width
                    = static_cast<std::uint32_t>(width);
                result.two_state = two_state;
                result.signed_elements = candidate.signed_value;
                if (box_leaf) {
                    result.fixed = true;
                    result.index_left = 0;
                    result.index_right = 0;
                    result.dimensions.emplace_back(0, 0);
                }
                return result;
            }
            // A typedef's base, typed in the class unit the reference
            // carries (semantic::SystemVerilogMemberType).
            auto base = self(self,
                *semantic::SystemVerilogMemberType { candidate, type.base },
                box_leaf, definition_scope(type, scope));
            visiting.erase(candidate.target.target.value());
            if (!base) {
                return std::nullopt;
            }
            // Packed dimensions on a typedef of a packed type widen it.
            const bool boxed = base->fixed && box_leaf
                && base->dimensions.size() == 1U
                && base->dimensions.front()
                    == std::pair<std::int32_t, std::int32_t> { 0, 0 };
            if ((!base->fixed || boxed) && !base->queue && !base->associative
                && (base->element_kind == ContainerElementKind::Packed
                    || base->element_kind == ContainerElementKind::Scalar)) {
                const auto whole
                    = named_packed_width(candidate, base->element_width);
                if (!whole
                    || *whole > std::numeric_limits<std::uint32_t>::max()) {
                    return std::nullopt;
                }
                if (*whole != base->element_width) {
                    base->element_width = static_cast<std::uint32_t>(*whole);
                    base->element_kind = ContainerElementKind::Packed;
                    base->scalar_kind
                        = frontend::SystemVerilogScalarKind::None;
                }
            }
            if (!result.element_nominal_type.empty()) {
                base->element_nominal_type
                    = result.element_nominal_type;
                base->element_builtin_nominal
                    = result.element_builtin_nominal;
            }
            if (result.element_nominal_type_id) {
                base->element_nominal_type_id
                    = result.element_nominal_type_id;
            }
            return base;
        } else if (candidate.builtin
            == support::SystemVerilogBuiltinType::event) {
            // An event element holds a handle to its synchronization object
            // (6.17), as an event variable does.
            result.element_kind = ContainerElementKind::Packed;
            result.element_width = 64U;
            result.two_state = true;
        } else {
            std::optional<std::uint64_t> width
                = candidate.executable_width;
            if (!width && candidate.packed_range) {
                const auto left = boundary(
                    candidate.packed_range->left,
                    candidate.packed_range->left_expression);
                const auto right = boundary(
                    candidate.packed_range->right,
                    candidate.packed_range->right_expression);
                if (left && right) {
                    width = index_distance(*left, *right) + 1U;
                }
            }
            if (!width || *width == 0U
                || *width
                    > std::numeric_limits<std::uint32_t>::max()) {
                return std::nullopt;
            }
            result.scalar_kind = frontend::systemverilog_scalar_kind(
                candidate.builtin);
            result.element_kind
                = result.scalar_kind
                    == frontend::SystemVerilogScalarKind::None
                ? ContainerElementKind::Packed
                : ContainerElementKind::Scalar;
            result.element_width
                = static_cast<std::uint32_t>(*width);
            result.two_state
                = result.scalar_kind
                    != frontend::SystemVerilogScalarKind::None
                || !candidate.four_state;
            result.signed_elements = candidate.signed_value;
        }
        if (box_leaf) {
            result.fixed = true;
            result.index_left = 0;
            result.index_right = 0;
            result.dimensions.emplace_back(0, 0);
        }
        return result;
    };
    const semantic::CompiledDesignResolver resolver {
        working_specialization
    };
    const auto materialized = reference.container_form
        ? reference
        : resolver.effective_systemverilog_type(
                      reference, working_specialization.scope())
              .value_or(reference);
    const auto aggregate_value = !materialized.container_form;
    auto result = profile(profile, materialized, aggregate_value,
        working_specialization.scope());
    if (aggregate_value
        && (!result
            || result->element_kind
                != ContainerElementKind::Aggregate
            || !result->aggregate_value)) {
        return std::nullopt;
    }
    if (!result || !materialize_container_storage(*result)) {
        return std::nullopt;
    }
    return result;
}

bool materialize_container_storage(runtime::simir::ContainerType& type)
{
    try {
        static_cast<void>(default_container_value(type));
    } catch (const std::length_error&) {
        // A one-dimensional packed array beyond the dense budget stores only
        // its written elements.
        if (!runtime::simir::sparse_container_eligible(type)) {
            return false;
        }
        type.sparse = true;
        try {
            static_cast<void>(default_container_value(type));
        } catch (const std::exception&) {
            type.sparse = false;
            return false;
        }
    } catch (const std::exception&) {
        return false;
    }
    return true;
}

std::optional<semantic::sv::TypeReference> systemverilog_event_array_type(
    const semantic::SpecializedHirUnit& specialization,
    const semantic::sv::TypeReference& reference,
    const semantic::ScopeId scope)
{
    const semantic::CompiledDesignResolver resolver { specialization };
    auto array = reference;
    if (!array.container_form) {
        // Only a type written as a name can denote an array typedef.
        if (!array.named) {
            return std::nullopt;
        }
        auto underlying = resolver.underlying_systemverilog_type(
            reference, scope);
        if (!underlying || !underlying->container_form) {
            return std::nullopt;
        }
        array = std::move(*underlying);
    }
    if (array.container_form != semantic::sv::TypeForm::static_array
        || array.container_element_types.size() != 1U) {
        return std::nullopt;
    }
    // `event` is a keyword (IEEE 1800-2023 6.17); any other element names a
    // typedef that may denote it.
    const auto& element = array.container_element_types.front();
    if (element.builtin == support::SystemVerilogBuiltinType::event) {
        return array;
    }
    if (!element.named || element.container_form) {
        return std::nullopt;
    }
    const auto underlying = resolver.underlying_systemverilog_type(
        element, scope);
    if (!underlying || underlying->builtin != support::SystemVerilogBuiltinType::event
        || underlying->container_form) {
        return std::nullopt;
    }
    array.container_element_types.front() = *underlying;
    return array;
}

} // namespace fsim::elaboration::hierarchy_sv_type_layout_detail
