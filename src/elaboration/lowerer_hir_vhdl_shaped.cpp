// SPDX-License-Identifier: Apache-2.0
// VHDL array objects whose index ranges are known only when they are
// elaborated at run time (IEEE 1076-2008 5.3.2.2, 14.4.2.5), such as a
// subprogram's `variable r : int3d(1 to x, 1 to y, 1 to z)`. Such an object
// lives in a container register holding its shape and one packed payload;
// see runtime::simir::VhdlShaped.
#include "lowerer_internal.hpp"
#include "fsim/support/stack_growth.hpp"
#include "fsim/semantic/vhdl_subtype_marks.hpp"
#include "fsim/support/trace.hpp"

#include <algorithm>
#include <array>
#include <bit>
#include <cctype>
#include <cstdlib>
#include <iostream>
#include <limits>
#include <span>
#include <unordered_set>
#include <string_view>
#include <utility>

namespace fsim::elaboration {
namespace {

// Names why a declaration could not take a run-time shape, under
// FSIM_HIR_LOWER_TRACE_FAILURES.
bool shaped_rejected(const std::string_view reason)
{
    if (elaboration_detail::trace_lowering_failures()) {
        std::cerr << "[fsim-hir-lower] vhdl-shaped-rejected " << reason
                  << '\n';
    }
    return false;
}

} // namespace

// The predefined ordering or concatenation of a one-dimensional array type
// (IEEE 1076-2019 9.2.3, 9.2.5) an operator expression applies, as typing
// stored it (12.5): the implicit operation of a declared type, or the
// STD.STANDARD row of a STANDARD array type (16.3), which has no
// declaration either. None for any other operation, and for a user's or a
// package's overload (its declaration is stored instead).
semantic::vhdl::PredefinedOperation predefined_array_operation(
    const semantic::vhdl::Expression& expression)
{
    using Operation = semantic::vhdl::PredefinedOperation;
    if (expression.resolved_declaration) {
        return Operation::none;
    }
    if (expression.predefined_operation != Operation::none) {
        return expression.predefined_operation;
    }
    using SD = support::StandardDeclaration;
    switch (expression.resolved_standard) {
    case SD::op_lt_string_string:
    case SD::op_lt_boolean_vector_boolean_vector:
    case SD::op_lt_bit_vector_bit_vector:
    case SD::op_lt_integer_vector_integer_vector: return Operation::lt;
    case SD::op_le_string_string:
    case SD::op_le_boolean_vector_boolean_vector:
    case SD::op_le_bit_vector_bit_vector:
    case SD::op_le_integer_vector_integer_vector: return Operation::le;
    case SD::op_gt_string_string:
    case SD::op_gt_boolean_vector_boolean_vector:
    case SD::op_gt_bit_vector_bit_vector:
    case SD::op_gt_integer_vector_integer_vector: return Operation::gt;
    case SD::op_ge_string_string:
    case SD::op_ge_boolean_vector_boolean_vector:
    case SD::op_ge_bit_vector_bit_vector:
    case SD::op_ge_integer_vector_integer_vector: return Operation::ge;
    case SD::op_cat_string_string:
    case SD::op_cat_string_character:
    case SD::op_cat_character_string:
    case SD::op_cat_character_character:
    case SD::op_cat_boolean_vector_boolean_vector:
    case SD::op_cat_boolean_vector_boolean:
    case SD::op_cat_boolean_boolean_vector:
    case SD::op_cat_boolean_boolean:
    case SD::op_cat_bit_vector_bit_vector:
    case SD::op_cat_bit_vector_bit:
    case SD::op_cat_bit_bit_vector:
    case SD::op_cat_bit_bit:
    case SD::op_cat_integer_vector_integer_vector:
    case SD::op_cat_integer_vector_integer:
    case SD::op_cat_integer_integer_vector:
    case SD::op_cat_integer_integer:
    case SD::op_cat_real_vector_real_vector:
    case SD::op_cat_real_vector_real:
    case SD::op_cat_real_real_vector:
    case SD::op_cat_real_real:
    case SD::op_cat_time_vector_time_vector:
    case SD::op_cat_time_vector_time:
    case SD::op_cat_time_time_vector:
    case SD::op_cat_time_time: return Operation::concatenate;
    default: return Operation::none;
    }
}

namespace {

// Whether typing applied the predefined "=" or "/=" (IEEE 1076-2019 9.2.3,
// 12.5; applied_operator): never an overload, and never an undecided node
// by its operator symbol (gate BD2 E7.1).
bool hir_vhdl_predefined_equality(const semantic::vhdl::Expression& expression)
{
    const auto applied = semantic::vhdl::applied_operator(expression);
    return applied.application
            == semantic::vhdl::OperatorApplication::predefined
        && (applied.operation == semantic::vhdl::PredefinedOperation::eq
            || applied.operation == semantic::vhdl::PredefinedOperation::ne);
}

// The code of a character literal (`'X'`, IEEE 1076-2008 15.6), which a
// CHARACTER element takes even where the literal could be a logic value.
std::optional<std::uint8_t> character_literal_code(
    const semantic::vhdl::Expression& expression)
{
    const auto& text = expression.text;
    if ((expression.kind != semantic::vhdl::ExpressionKind::logic_literal
            && expression.kind != semantic::vhdl::ExpressionKind::name)
        || text.size() != 3U || text.front() != '\'' || text.back() != '\'') {
        return std::nullopt;
    }
    return static_cast<std::uint8_t>(text[1]);
}

// The array attribute (16.2.3) typing stored for an attribute name (12.5).
std::optional<VhdlShapedAttribute> shaped_array_attribute(
    const semantic::vhdl::Expression& node)
{
    using Attribute = semantic::vhdl::PredefinedAttribute;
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

// `f(x)'attr`: an array attribute whose prefix is a function call (IEEE
// 1076-2019 16.2.3), read from the expression's form; the caller checks
// that the call's result is shaped and that the dimension is the first.
struct CallResultAttribute {
    VhdlShapedAttribute attribute { VhdlShapedAttribute::length };
    semantic::ExpressionId call { };
    std::optional<semantic::ExpressionId> dimension { };
};

std::optional<CallResultAttribute> call_result_attribute(
    const semantic::SpecializedHirUnit& unit,
    const semantic::ExpressionId expression_id)
{
    const auto expression = unit.find_expression(expression_id);
    if (!expression || expression->vhdl == nullptr
        || expression->vhdl->kind != semantic::vhdl::ExpressionKind::call
        || expression->vhdl->operands.empty()
        || expression->vhdl->operands.size() > 2U) {
        return std::nullopt;
    }
    const auto attribute = shaped_array_attribute(*expression->vhdl);
    if (!attribute) {
        return std::nullopt;
    }
    CallResultAttribute result;
    result.attribute = *attribute;
    result.call = expression->vhdl->operands.front();
    const auto call = unit.find_expression(result.call);
    // A function name without actuals is a call too (9.3.4); the caller's
    // shaped call profile accepts only a function's name.
    if (!call || call->vhdl == nullptr || !call->vhdl->referenced_name
        || (call->vhdl->kind != semantic::vhdl::ExpressionKind::call
            && call->vhdl->kind != semantic::vhdl::ExpressionKind::unary
            && call->vhdl->kind != semantic::vhdl::ExpressionKind::binary
            && call->vhdl->kind != semantic::vhdl::ExpressionKind::name)) {
        return std::nullopt;
    }
    if (expression->vhdl->operands.size() == 2U) {
        result.dimension = expression->vhdl->operands[1];
    }
    return result;
}

// `f(x)(i)`: the call whose result an index names (8.4), read from the
// expression's form; the caller checks that the call's result is shaped.
// An index by a range attribute is a slice.
std::optional<semantic::ExpressionId> call_result_index(
    const semantic::SpecializedHirUnit& unit,
    const semantic::ExpressionId expression_id)
{
    const auto expression = unit.find_expression(expression_id);
    if (!expression || expression->vhdl == nullptr
        || expression->vhdl->kind != semantic::vhdl::ExpressionKind::index
        || expression->vhdl->operands.size() != 2U) {
        return std::nullopt;
    }
    const auto call = unit.find_expression(expression->vhdl->operands[0]);
    // A function name without actuals is a call too (9.3.4); the caller's
    // shaped call profile accepts only a function's name.
    if (!call || call->vhdl == nullptr || !call->vhdl->referenced_name
        || (call->vhdl->kind != semantic::vhdl::ExpressionKind::call
            && call->vhdl->kind != semantic::vhdl::ExpressionKind::unary
            && call->vhdl->kind != semantic::vhdl::ExpressionKind::binary
            && call->vhdl->kind != semantic::vhdl::ExpressionKind::name)) {
        return std::nullopt;
    }
    const auto selector = unit.find_expression(expression->vhdl->operands[1]);
    if (selector && selector->vhdl != nullptr
        && selector->vhdl->kind == semantic::vhdl::ExpressionKind::call
        && (selector->vhdl->predefined_attribute
                == semantic::vhdl::PredefinedAttribute::range
            || selector->vhdl->predefined_attribute
                == semantic::vhdl::PredefinedAttribute::reverse_range)) {
        return std::nullopt;
    }
    return expression->vhdl->operands[0];
}

// The domain of one element of a shaped payload as a scalar value: a
// STRING's element is a CHARACTER (5.3.2.1, 16.3), an 8-bit enumeration
// code like any CHARACTER scalar, not a string.
frontend::ValueDomain shaped_scalar_domain(const frontend::ValueDomain domain)
{
    return domain == frontend::ValueDomain::String
        ? frontend::ValueDomain::Bit2
        : domain;
}

} // namespace

semantic::vhdl::SubtypeIndication Lowerer::hir_vhdl_chain_element_subtype(
    const semantic::vhdl::SubtypeIndication& owner,
    semantic::vhdl::SubtypeIndication element,
    const std::string_view step) const
{
    std::vector<const semantic::vhdl::SubtypeIndication*> owners;
    // A deque keeps the addresses `current` and `owners` hold.
    std::deque<semantic::vhdl::SubtypeIndication> bases;
    const semantic::vhdl::SubtypeIndication* current = &owner;
    std::unordered_set<std::uint32_t> visited;
    while (current != nullptr) {
        if (!current->element_constraints.empty()) {
            owners.push_back(current);
        }
        if (specialized_hir_unit_ == nullptr
            || !current->type_mark.target.valid()
            || !visited.insert(current->type_mark.target.value()).second) {
            break;
        }
        const auto type = specialized_hir_unit_->find_type(
            current->type_mark.target);
        if (!type || type->vhdl == nullptr
            || (type->vhdl->form != semantic::vhdl::TypeForm::subtype
                && type->vhdl->form != semantic::vhdl::TypeForm::alias)) {
            break;
        }
        bases.push_back(type->vhdl->base);
        current = &bases.back();
    }
    for (auto next = owners.rbegin(); next != owners.rend(); ++next) {
        element = semantic::vhdl::constrained_element_subtype(
            **next, step, std::move(element));
    }
    return element;
}

std::optional<std::size_t> Lowerer::hir_vhdl_symbolic_slice_length(
    const semantic::ExpressionId slice_id) const
{
    if (specialized_hir_unit_ == nullptr) {
        return std::nullopt;
    }
    const auto slice = specialized_hir_unit_->find_expression(slice_id);
    if (!slice || slice->vhdl == nullptr
        || slice->vhdl->kind != semantic::vhdl::ExpressionKind::slice
        || slice->vhdl->operands.size() != 3U) {
        return std::nullopt;
    }
    // Two expressions are the same when their trees match.
    const auto same = [&](const auto& self, const semantic::ExpressionId left,
                          const semantic::ExpressionId right,
                          const std::size_t depth) -> bool {
        if (left == right) {
            return true;
        }
        const auto a = specialized_hir_unit_->find_expression(left);
        const auto b = specialized_hir_unit_->find_expression(right);
        if (!a || !b || a->vhdl == nullptr || b->vhdl == nullptr
            || a->vhdl->kind != b->vhdl->kind || a->vhdl->text != b->vhdl->text
            || a->vhdl->marker != b->vhdl->marker
            || a->vhdl->marker_argument != b->vhdl->marker_argument
            || a->vhdl->operands.size() != b->vhdl->operands.size()
            || hir_referenced_declaration(left)
                != hir_referenced_declaration(right)) {
            return false;
        }
        for (std::size_t index { }; index < a->vhdl->operands.size(); ++index) {
            if (!support::with_stack([&] { return self(self, a->vhdl->operands[index],
                    b->vhdl->operands[index], depth + 1U); })) {
                return false;
            }
        }
        return true;
    };
    // `base + c`, `base - c`, `c + base` or a constant `c`, nested
    // (`(k * w) + w - 1`): the constants of every level add up.
    struct Linear {
        std::optional<semantic::ExpressionId> base;
        std::int64_t constant { };
    };
    const auto linear_step = [&](const semantic::ExpressionId id) -> Linear {
        if (const auto constant = hir_constant_integer(id)) {
            return { std::nullopt, *constant };
        }
        const auto node = specialized_hir_unit_->find_expression(id);
        // The predefined "+" and "-" typing applied (9.2.5, 12.5), never
        // an overload or an undecided node by its symbol.
        using Operation = semantic::vhdl::PredefinedOperation;
        const auto applied = node && node->vhdl != nullptr
            ? semantic::vhdl::applied_operator(*node->vhdl)
            : semantic::vhdl::AppliedOperator { };
        const bool predefined = applied.application
            == semantic::vhdl::OperatorApplication::predefined;
        const bool add = predefined && applied.operation == Operation::add;
        const bool subtract
            = predefined && applied.operation == Operation::subtract;
        if (node && node->vhdl != nullptr
            && node->vhdl->kind == semantic::vhdl::ExpressionKind::binary
            && node->vhdl->operands.size() == 2U && (add || subtract)) {
            const auto right = hir_constant_integer(node->vhdl->operands[1]);
            if (right) {
                return { node->vhdl->operands[0], add ? *right : -*right };
            }
            const auto left = hir_constant_integer(node->vhdl->operands[0]);
            if (left && add) {
                return { node->vhdl->operands[1], *left };
            }
        }
        return { id, 0 };
    };
    const auto linear = [&](const semantic::ExpressionId id) -> Linear {
        Linear result { id, 0 };
        // Bounded by the expression's depth; a step that peels nothing ends.
        while (result.base) {
            const auto step = linear_step(*result.base);
            if (step.base == result.base && step.constant == 0) {
                break;
            }
            if ((step.constant > 0
                    && result.constant
                        > std::numeric_limits<std::int64_t>::max()
                            - step.constant)
                || (step.constant < 0
                    && result.constant
                        < std::numeric_limits<std::int64_t>::min()
                            - step.constant)) {
                return { id, 0 };
            }
            result = { step.base, result.constant + step.constant };
        }
        return result;
    };
    const auto first = linear(slice->vhdl->operands[1]);
    const auto last = linear(slice->vhdl->operands[2]);
    if (first.base.has_value() != last.base.has_value()
        || (first.base && !same(same, *first.base, *last.base, 0U))) {
        return std::nullopt;
    }
    const auto distance = slice->vhdl->range_direction == semantic::vhdl::WrittenRangeDirection::downto
        ? first.constant - last.constant
        : last.constant - first.constant;
    return distance >= 0
        ? std::optional { static_cast<std::size_t>(distance) + 1U }
        : std::optional<std::size_t> { 0U };
}

std::optional<std::size_t> Lowerer::hir_vhdl_vector_element_width(
    const semantic::vhdl::SubtypeIndication& subtype) const
{
    using Builtin = semantic::vhdl::BuiltinTypeIdentity;
    auto current = subtype;
    std::unordered_set<std::uint32_t> visited;
    for (;;) {
        switch (current.builtin_type) {
        case Builtin::std_standard_bit_vector:
        case Builtin::std_standard_boolean_vector:
        case Builtin::ieee_std_logic_1164_std_logic_vector:
        case Builtin::ieee_std_logic_1164_std_ulogic_vector:
            return 1U;
        case Builtin::std_standard_integer_vector:
            return static_cast<std::size_t>(
                frontend::vhdl_predefined_integer_storage_width(
                    vhdl_integer_standard()));
        case Builtin::std_standard_string:
            return 8U;
        default:
            break;
        }
        if (specialized_hir_unit_ == nullptr
            || !current.type_mark.target.valid()
            || !visited.insert(current.type_mark.target.value()).second) {
            return std::nullopt;
        }
        const auto type = specialized_hir_unit_->find_type(
            current.type_mark.target);
        if (!type || type->vhdl == nullptr) {
            return std::nullopt;
        }
        if (type->vhdl->form == semantic::vhdl::TypeForm::array) {
            if (type->vhdl->array_dimensions.size() != 1U
                || !type->vhdl->element_subtype) {
                return std::nullopt;
            }
            const auto element = hir_effective_vhdl_subtype(
                hir_vhdl_chain_element_subtype(
                    subtype, *type->vhdl->element_subtype));
            return element && element->executable_width
                    && *element->executable_width != 0U
                ? std::optional { static_cast<std::size_t>(
                      *element->executable_width) }
                : std::nullopt;
        }
        if (type->vhdl->form != semantic::vhdl::TypeForm::subtype
            && type->vhdl->form != semantic::vhdl::TypeForm::alias) {
            return std::nullopt;
        }
        current = type->vhdl->base;
    }
}

std::optional<Lowerer::HirVhdlShapedProfile>
Lowerer::hir_vhdl_shaped_profile(
    const semantic::vhdl::SubtypeIndication& subtype,
    const bool open_array, const bool string_elements,
    const bool static_bounds) const
{
    if (specialized_hir_unit_ == nullptr) {
        return (shaped_rejected("profile check 1"), std::nullopt);
    }
    HirVhdlShapedProfile profile;
    profile.subtype = subtype;
    // The first index constraints met along the subtype chain bound the
    // object; the array type supplies the element subtype.
    const semantic::vhdl::TypeDefinition* array { };
    auto builtin = semantic::vhdl::BuiltinTypeIdentity::none;
    auto current = subtype;
    std::unordered_set<std::uint32_t> visited;
    for (;;) {
        if (profile.constraints.empty()) {
            for (const auto& constraint : current.constraints) {
                if (constraint.kind == semantic::vhdl::RangeKind::array_index) {
                    profile.constraints.push_back(constraint);
                }
            }
        }
        if (current.builtin_type != semantic::vhdl::BuiltinTypeIdentity::none) {
            builtin = current.builtin_type;
            break;
        }
        if (!current.type_mark.target.valid()
            || !visited.insert(current.type_mark.target.value()).second) {
            break;
        }
        const auto type = specialized_hir_unit_->find_type(
            current.type_mark.target);
        if (!type || type->vhdl == nullptr) {
            break;
        }
        if (type->vhdl->form == semantic::vhdl::TypeForm::array) {
            array = type->vhdl;
            // A constrained array type definition bounds its objects
            // itself (`type t is array (1 to q'length) of bit`, 5.3.2.1).
            if (profile.constraints.empty() && !open_array
                && !array->array_dimensions.empty()
                && std::ranges::all_of(array->array_dimensions,
                    [](const auto& dimension) {
                        return !dimension.unconstrained
                            && dimension.constraint.has_value();
                    })) {
                for (const auto& dimension : array->array_dimensions) {
                    auto constraint = *dimension.constraint;
                    constraint.kind = semantic::vhdl::RangeKind::array_index;
                    profile.constraints.push_back(std::move(constraint));
                }
            }
            break;
        }
        if (type->vhdl->form != semantic::vhdl::TypeForm::subtype
            && type->vhdl->form != semantic::vhdl::TypeForm::alias) {
            break;
        }
        current = type->vhdl->base;
    }
    using Builtin = semantic::vhdl::BuiltinTypeIdentity;
    const bool builtin_array = builtin == Builtin::std_standard_bit_vector
        || builtin == Builtin::std_standard_boolean_vector
        || builtin == Builtin::std_standard_integer_vector
        || builtin == Builtin::std_standard_real_vector
        || builtin == Builtin::std_standard_time_vector
        || builtin == Builtin::ieee_std_logic_1164_std_logic_vector
        || builtin == Builtin::ieee_std_logic_1164_std_ulogic_vector
        || (string_elements && builtin == Builtin::std_standard_string);
    // An unconstrained array type: each object supplies its own bounds,
    // one range per index (5.3.2.2).
    if (open_array) {
        if (!profile.constraints.empty()
            || (array != nullptr
                && std::ranges::any_of(array->array_dimensions,
                    [](const auto& dimension) {
                        return !dimension.unconstrained;
                    }))) {
            return (shaped_rejected("open profile constraints"), std::nullopt);
        }
        const auto rank = array != nullptr
            ? array->array_dimensions.size() : std::size_t { 1U };
        profile.constraints.resize(rank);
        for (auto& constraint : profile.constraints) {
            constraint.kind = semantic::vhdl::RangeKind::array_index;
        }
    }
    if ((array == nullptr && !builtin_array) || profile.constraints.empty()
        || (array != nullptr
            && (!array->element_subtype
                || profile.constraints.size()
                    != array->array_dimensions.size()))
        || (array == nullptr && profile.constraints.size() != 1U)) {
        return (shaped_rejected("profile check 2: " + subtype.type_mark.spelling
                    + " array=" + std::to_string(array != nullptr)
                    + " builtin=" + std::to_string(builtin_array)
                    + " constraints=" + std::to_string(profile.constraints.size())
                    + " raw=" + std::to_string(subtype.constraints.size())),
            std::nullopt);
    }
    // Only a range that does not fold needs a run-time shape (unless the
    // object is a view of a shaped one, `static_bounds`).
    const auto folds = [&](const semantic::vhdl::RangeConstraint& constraint) {
        return (constraint.left
                   || (constraint.left_expression
                       && hir_constant_integer(*constraint.left_expression)))
            && (constraint.right
                || (constraint.right_expression
                    && hir_constant_integer(*constraint.right_expression)));
    };
    // An element subtype whose index ranges do not fold (an array of
    // `bit_vector(n - 1 downto 0)` with n known only at run time, 5.3.2.1):
    // the object's shape is its own ranges then its element's.
    std::optional<semantic::vhdl::SubtypeIndication> runtime_element;
    if (!open_array && array != nullptr && array->element_subtype) {
        auto declared_element = hir_vhdl_chain_element_subtype(
            subtype, *array->element_subtype);
        const auto element = hir_effective_vhdl_subtype(declared_element);
        if (element
            && std::ranges::any_of(element->constraints,
                [&](const semantic::vhdl::RangeConstraint& constraint) {
                    // `s'range` of a signal formal folds in each call, but
                    // gives the declared subtype no width.
                    return constraint.kind
                            == semantic::vhdl::RangeKind::array_index
                        && (!folds(constraint) || !element->executable_width);
                })) {
            runtime_element = std::move(declared_element);
        }
    }
    if (!open_array && !static_bounds && !runtime_element
        && std::ranges::all_of(profile.constraints, folds)) {
        return (shaped_rejected("profile check 3"), std::nullopt);
    }
    if (array == nullptr) {
        // The predefined one-dimensional arrays (IEEE 1076-2008 5.3.2.4,
        // 5.3.2.3, 16.7): BIT, BOOLEAN, INTEGER, REAL, TIME, CHARACTER and
        // STD_ULOGIC elements.
        const bool integer = builtin == Builtin::std_standard_integer_vector;
        const bool real = builtin == Builtin::std_standard_real_vector;
        const bool time = builtin == Builtin::std_standard_time_vector;
        const bool logic = builtin == Builtin::ieee_std_logic_1164_std_logic_vector
            || builtin == Builtin::ieee_std_logic_1164_std_ulogic_vector;
        if (real || time) {
            // A REAL is held as its 64 IEEE 754 bits, a TIME as a 64-bit
            // count of the resolution unit; each element starts at its
            // type's 'LEFT (6.4.2.3, 16.3).
            profile.element_width = 64U;
            profile.element_domain = real ? frontend::ValueDomain::Bit2
                                          : frontend::ValueDomain::Integer;
            profile.element_signed = time;
            profile.element_default = real
                ? unsigned_value(std::bit_cast<std::uint64_t>(
                      -std::numeric_limits<double>::max()), 64U)
                : unsigned_value(std::bit_cast<std::uint64_t>(
                      std::numeric_limits<std::int64_t>::min()), 64U);
        } else if (builtin == Builtin::std_standard_string) {
            profile.element_width = 8U;
            profile.element_domain = frontend::ValueDomain::String;
            // CHARACTER'LEFT is NUL (16.3).
            profile.element_default = PackedLogic4(8U, Logic4::zero);
            profile.type.element_nominal_type = "std.standard.character";
            profile.type.element_builtin_nominal = true;
        } else {
            profile.element_width = integer
                ? static_cast<std::size_t>(
                      frontend::vhdl_predefined_integer_storage_width(
                          vhdl_integer_standard()))
                : 1U;
            profile.element_domain = integer ? frontend::ValueDomain::Integer
                : logic ? frontend::ValueDomain::Logic9
                : builtin == Builtin::std_standard_boolean_vector
                ? frontend::ValueDomain::Boolean
                : frontend::ValueDomain::Bit2;
            profile.element_signed = integer;
            // INTEGER'LEFT: the most negative value of its storage width.
            auto integer_left
                = PackedLogic4(profile.element_width, Logic4::zero);
            if (integer) {
                integer_left.set(profile.element_width - 1U, Logic4::one);
            }
            profile.element_default = integer
                ? integer_left
                : logic ? PackedLogic4::from_logic9_msb_string("U")
                : PackedLogic4(1U, Logic4::zero);
        }
        // The predefined element type (16.3, 16.7), by its provided-type
        // identity, never by a spelling of its name.
        using Provided = semantic::vhdl::ProvidedType;
        profile.element_subtype.provided_type
            = builtin == Builtin::std_standard_string ? Provided::character
            : integer ? Provided::integer
            : real ? Provided::real
            : time ? Provided::time
            : logic ? Provided::std_ulogic
            : builtin == Builtin::std_standard_boolean_vector
            ? Provided::boolean
            : Provided::bit;
        profile.element_subtype.executable_width = profile.element_width;
        profile.element_subtype.domain = integer || time
            ? semantic::vhdl::ValueDomain::integer
            : logic ? semantic::vhdl::ValueDomain::logic9
            : builtin == Builtin::std_standard_boolean_vector
            ? semantic::vhdl::ValueDomain::boolean
            : semantic::vhdl::ValueDomain::bit2;
        profile.element_subtype.signed_value = integer || time;
    } else {
        const auto declared_element = hir_vhdl_chain_element_subtype(
            subtype, *array->element_subtype);
        // An element of an unconstrained array type takes its index ranges
        // from each object as well (5.3.2.2): an object's shape is its own
        // ranges then its element's, and `v(i)(j)` names a leaf (8.4).
        if (runtime_element) {
            if (auto nested = hir_vhdl_shaped_profile(
                    *runtime_element, false, false, true)) {
                nested->subtype = subtype;
                nested->outer_rank = profile.constraints.size();
                nested->constraints.insert(nested->constraints.begin(),
                    profile.constraints.begin(), profile.constraints.end());
                nested->type.vhdl_rank = static_cast<std::uint32_t>(
                    nested->constraints.size());
                return nested;
            }
        }
        if (open_array) {
            if (auto nested = hir_vhdl_shaped_profile(declared_element, true)) {
                nested->subtype = subtype;
                nested->outer_rank = profile.constraints.size();
                nested->constraints.insert(nested->constraints.begin(),
                    profile.constraints.begin(), profile.constraints.end());
                nested->type.vhdl_rank = static_cast<std::uint32_t>(
                    nested->constraints.size());
                return nested;
            }
        }
        const auto element = hir_effective_vhdl_subtype(declared_element);
        if (!element || !element->executable_width
            || *element->executable_width == 0U
            || *element->executable_width
                > std::numeric_limits<std::uint32_t>::max()
            || element->domain == semantic::vhdl::ValueDomain::unknown) {
            return (shaped_rejected("profile check 4"), std::nullopt);
        }
        // A constrained STRING element is held as its packed characters, as
        // a record element is (5.3.2.1, 16.3).
        const bool text_element
            = element->domain == semantic::vhdl::ValueDomain::string;
        if (text_element && *element->executable_width % 8U != 0U) {
            return (shaped_rejected("profile check 6"), std::nullopt);
        }
        profile.element_subtype = *element;
        profile.element_width
            = static_cast<std::size_t>(*element->executable_width);
        profile.element_domain = text_element
            ? frontend::ValueDomain::Bit2
            : vhdl_value_domain(element->domain);
        profile.element_signed = element->signed_value;
        // A one-dimensional array of STANDARD's CHARACTER holds the same
        // elements as STRING (16.3): its values image as their characters
        // (5.7) and convert to and from STRING (9.3.6, F-K-V180).
        if (hir_vhdl_shaped_character_array(profile)) {
            profile.type.element_nominal_type = "std.standard.character";
            profile.type.element_builtin_nominal = true;
        }
        // Each element starts at its subtype's default (6.4.2.3).
        auto initial = hir_vhdl_default_value(
            *element, profile.element_width, 0U, true);
        // An array of STD_ULOGIC or BIT elements defaults every element to
        // its leftmost value, 'U' or '0' (6.4.2.3).
        if (!initial && profile.element_domain == frontend::ValueDomain::Logic9) {
            initial = PackedLogic4::from_logic9_msb_string(
                std::string(profile.element_width, 'U'));
        } else if (!initial
            && (profile.element_domain == frontend::ValueDomain::Bit2
                || profile.element_domain == frontend::ValueDomain::Boolean)
            && element->type_mark.target.valid() == false) {
            initial = PackedLogic4(profile.element_width, Logic4::zero);
        }
        if (!initial || initial->width() != profile.element_width) {
            return (shaped_rejected("profile check 5"), std::nullopt);
        }
        profile.element_default = std::move(*initial);
        // An array element with static index ranges can be indexed in turn
        // (`v(i)(j)`, 8.4).
        std::uint64_t leaves { 1U };
        for (const auto& constraint : element->constraints) {
            if (constraint.kind != semantic::vhdl::RangeKind::array_index) {
                continue;
            }
            const auto left = constraint.left ? constraint.left
                : constraint.left_expression
                ? hir_constant_integer(*constraint.left_expression)
                : std::nullopt;
            const auto right = constraint.right ? constraint.right
                : constraint.right_expression
                ? hir_constant_integer(*constraint.right_expression)
                : std::nullopt;
            const auto descending = hir_vhdl_constraint_descending(constraint);
            if (!left || !right || !descending) {
                profile.inner.clear();
                break;
            }
            VhdlShapeRange range { *left, *right, *descending };
            const auto length = range.descending
                ? (*left >= *right ? *left - *right + 1 : 0)
                : (*right >= *left ? *right - *left + 1 : 0);
            leaves *= static_cast<std::uint64_t>(length);
            profile.inner.push_back(range);
        }
        if (!profile.inner.empty() && leaves != 0U
            && profile.element_width % leaves == 0U) {
            profile.leaf_width = static_cast<std::size_t>(
                profile.element_width / leaves);
            profile.leaf_domain = profile.element_domain;
            profile.leaf_signed = false;
        } else {
            profile.inner.clear();
        }
    }
    profile.type.element_kind = ContainerElementKind::Packed;
    profile.type.element_width = static_cast<std::uint32_t>(profile.element_width);
    profile.type.two_state
        = profile.element_domain != frontend::ValueDomain::Logic4
        && profile.element_domain != frontend::ValueDomain::Logic9;
    profile.type.signed_elements = profile.element_signed;
    profile.type.vhdl_shaped = true;
    profile.type.vhdl_rank = static_cast<std::uint32_t>(
        profile.constraints.size());
    return profile;
}

bool Lowerer::lower_hir_vhdl_shaped_declaration(
    const semantic::DeclarationId declaration_id, const bool static_bounds)
{
    const auto declaration = specialized_hir_unit_ != nullptr
        ? specialized_hir_unit_->find_declaration(declaration_id)
        : std::nullopt;
    if (!declaration || declaration->vhdl == nullptr
        || !declaration->vhdl->subtype
        || (declaration->vhdl->form != semantic::vhdl::DeclarationForm::variable
            && declaration->vhdl->form
                != semantic::vhdl::DeclarationForm::constant
            && declaration->vhdl->form
                != semantic::vhdl::DeclarationForm::alias)) {
        return false;
    }
    // An object of an unconstrained array subtype takes its bounds from its
    // initial value (IEEE 1076-2008 6.4.2.2; 1076-2019 6.4.2.4): a value
    // whose bounds are known only when it is evaluated (a shaped call
    // result, a shaped object) is the object, created as it is evaluated.
    if (declaration->vhdl->initializer
        && declaration->vhdl->form != semantic::vhdl::DeclarationForm::alias
        && std::ranges::none_of(declaration->vhdl->subtype->constraints,
            [](const semantic::vhdl::RangeConstraint& range) {
                return range.kind == semantic::vhdl::RangeKind::array_index;
            })) {
        const auto effective = hir_effective_vhdl_subtype(
            *declaration->vhdl->subtype);
        auto open = effective && effective->unconstrained
            ? hir_vhdl_shaped_profile(*declaration->vhdl->subtype, true, true)
            : std::nullopt;
        if (open && open->members.empty()) {
            const auto container = lower_hir_vhdl_shaped_materialize(*open,
                *declaration->vhdl->initializer,
                hir_source_span(declaration->vhdl->source));
            if (!container) {
                return shaped_rejected("open initializer "
                    + declaration->vhdl->name);
            }
            HirVhdlShapedLocal local;
            local.container = *container;
            local.profile = std::move(*open);
            hir_vhdl_shaped_locals_.insert_or_assign(
                declaration_id.value(), std::move(local));
            ++hir_vhdl_shaped_generation_;
            return true;
        }
    }
    // A STRING object not held as text (one whose bounds come from a shaped
    // object, hir_string_binding) keeps its characters shaped too; its
    // effective subtype names STRING by identity.
    const bool string_object = [&] {
        const auto effective = hir_effective_vhdl_subtype(
            *declaration->vhdl->subtype);
        return effective && hir_vhdl_predefined_string_type(*effective);
    }();
    auto profile = string_object
        ? hir_vhdl_shaped_profile(
              hir_effective_vhdl_subtype(*declaration->vhdl->subtype)
                  .value_or(*declaration->vhdl->subtype),
              false, true, static_bounds)
        : hir_vhdl_shaped_profile(*declaration->vhdl->subtype, false, false,
              static_bounds);
    if (!profile) {
        return shaped_rejected("profile " + declaration->vhdl->name);
    }
    // The bounds are evaluated when the declaration is elaborated (IEEE
    // 1076-2008 14.4.2.5).
    std::vector<RegisterId> bounds;
    std::vector<std::uint8_t> directions;
    // The dimensions whose direction is read at run time, each with the
    // one-bit register that holds it (1 when ascending).
    std::vector<std::pair<std::size_t, RegisterId>> runtime_ascending;
    const auto bound = [&](const std::optional<std::int64_t> constant,
                           const std::optional<semantic::ExpressionId> source)
        -> std::optional<RegisterId> {
        if (source) {
            const auto width = hir_expression_width(
                *source, hir_process_scope_).value_or(32U);
            const auto value = lower_hir_expression(*source, width);
            // An enumeration bound is its position, unsigned (audit r46: a
            // view `starr(hi downto ...)` with HI = s4, 3'b100, was read as
            // -4 and failed its matching-element check).
            if (value
                && (register_domain(*value) == frontend::ValueDomain::Bit2
                    || register_domain(*value) == frontend::ValueDomain::Boolean)) {
                return discrete_position_register(*value);
            }
            return value;
        }
        if (constant) {
            return load_integer(*constant, 64U, frontend::ValueDomain::Integer);
        }
        return std::nullopt;
    };
    for (const auto& constraint : profile->constraints) {
        const auto left = bound(constraint.left, constraint.left_expression);
        const auto right = bound(constraint.right, constraint.right_expression);
        if (!left || !right) {
            return shaped_rejected("bounds " + declaration->vhdl->name);
        }
        bounds.push_back(*left);
        bounds.push_back(*right);
        // `X'range` takes X's direction (IEEE 1076-2008 5.3.2.2); that of
        // an X whose bounds are known only at run time is read then.
        const auto direction = constraint.direction_from_bounds
            ? hir_vhdl_range_direction(constraint, hir_process_scope_)
            : std::optional<bool> { constraint.descending };
        if (!direction) {
            const auto runtime = lower_hir_vhdl_shaped_range_ascending(
                constraint,
                hir_source_span(declaration->vhdl->source));
            if (runtime && !*runtime) {
                return false;
            }
            if (runtime) {
                runtime_ascending.emplace_back(
                    directions.size(), **runtime);
                directions.push_back(0U);
                continue;
            }
        }
        if (!direction) {
            return shaped_rejected("direction " + declaration->vhdl->name);
        }
        directions.push_back(*direction ? 1U : 0U);
    }
    const auto fill = load_hir_vhdl_shaped_element_default(*profile);
    HirVhdlShapedLocal local;
    local.container = allocate_container_register(profile->type);
    local.profile = std::move(*profile);
    const auto create = [&](std::vector<std::uint8_t> created) {
        process_.operations.emplace_back(VhdlShaped {
            VhdlShapedOperation::create,
            local.container,
            { },
            fill,
            bounds,
            std::move(created),
            local.profile.type,
            0U,
            VhdlShapedAttribute::length,
            0U,
            { },
        });
    };
    // Created ascending or descending in each such dimension, as the
    // directions read say.
    const auto create_directed = [&](const auto& self, const std::size_t next,
                                     std::vector<std::uint8_t> created) -> void {
        if (next == runtime_ascending.size()) {
            create(std::move(created));
            return;
        }
        const auto [dimension, ascending] = runtime_ascending[next];
        const auto branch = static_cast<InstructionIndex>(
            process_.operations.size());
        process_.operations.emplace_back(Jump { });
        const auto ascending_arm = static_cast<InstructionIndex>(
            process_.operations.size());
        created[dimension] = 0U;
        self(self, next + 1U, created);
        const auto join = static_cast<InstructionIndex>(
            process_.operations.size());
        process_.operations.emplace_back(Jump { });
        const auto descending_arm = static_cast<InstructionIndex>(
            process_.operations.size());
        created[dimension] = 1U;
        self(self, next + 1U, std::move(created));
        const auto end = static_cast<InstructionIndex>(
            process_.operations.size());
        process_.operations[branch] = Branch { ascending,
            ascending_arm, descending_arm, UnknownBranchPolicy::when_false };
        process_.operations[join] = Jump { end };
    };
    create_directed(create_directed, 0U, directions);
    const auto container = local.container;
    if (declaration->vhdl->form != semantic::vhdl::DeclarationForm::alias
        && local.profile.constraints.size() == 1U
        && (!hir_range_left(local.profile.constraints.front())
            || !hir_range_right(local.profile.constraints.front()))) {
        const auto effective
            = hir_effective_vhdl_subtype(*declaration->vhdl->subtype);
        const auto& subtype = effective ? *effective : *declaration->vhdl->subtype;
        // `n - 1 downto 0` of a NATURAL-indexed array, or `1 to n` of a
        // POSITIVE one, is null or within the index subtype for every n.
        const auto& range = local.profile.constraints.front();
        const auto low = range.direction_from_bounds ? std::nullopt
            : range.descending                       ? hir_range_right(range)
                                                     : hir_range_left(range);
        const auto index = low
            ? hir_vhdl_array_index_subtype_range(subtype, hir_process_scope_)
            : std::nullopt;
        const bool within = index
            && std::min(index->left, index->right) <= *low
            && std::max(index->left, index->right)
                >= std::int64_t { std::numeric_limits<std::int32_t>::max() }
            && !vhdl_wide_integer_;
        if (!within) {
            check_hir_vhdl_shaped_index_subtype(container, subtype,
                hir_process_scope_, hir_source_span(declaration->vhdl->source));
        }
    }
    hir_vhdl_shaped_locals_.insert_or_assign(
        declaration_id.value(), std::move(local));
    ++hir_vhdl_shaped_generation_;
    if (declaration->vhdl->initializer) {
        const auto assigned = lower_hir_vhdl_shaped_whole_assignment(
            container,
            hir_vhdl_shaped_locals_.at(declaration_id.value()).profile,
            *declaration->vhdl->initializer);
        if (!assigned) {
            hir_vhdl_shaped_locals_.erase(declaration_id.value());
            ++hir_vhdl_shaped_generation_;
            return shaped_rejected("initializer " + declaration->vhdl->name);
        }
    }
    return true;
}

std::optional<std::optional<RegisterId>>
Lowerer::lower_hir_vhdl_shaped_range_ascending(
    const semantic::vhdl::RangeConstraint& range,
    const frontend::SourceSpan& span)
{
    if (!range.direction_from_bounds || !range.left_expression
        || !range.right_expression) {
        return std::nullopt;
    }
    if (!hir_vhdl_shaped_active()) {
        return lower_hir_vhdl_string_range_ascending(range);
    }
    const auto left_call = specialized_hir_unit_->find_expression(
        *range.left_expression);
    const auto right_call = specialized_hir_unit_->find_expression(
        *range.right_expression);
    if (!left_call || left_call->vhdl == nullptr || !right_call
        || right_call->vhdl == nullptr
        || left_call->vhdl->kind != semantic::vhdl::ExpressionKind::call
        || right_call->vhdl->kind != semantic::vhdl::ExpressionKind::call
        || left_call->vhdl->operands.empty()
        || right_call->vhdl->operands.empty()) {
        return std::nullopt;
    }
    // `X'right to|downto X'left` (a 'REVERSE_RANGE) runs against X: the
    // attributes typing stored (16.2).
    using Attribute = semantic::vhdl::PredefinedAttribute;
    const auto is = [](const semantic::vhdl::Expression& call,
                        const Attribute which) {
        return call.predefined_attribute && *call.predefined_attribute == which;
    };
    const bool reverse = is(*left_call->vhdl, Attribute::right)
        && is(*right_call->vhdl, Attribute::left);
    const bool forward = is(*left_call->vhdl, Attribute::left)
        && is(*right_call->vhdl, Attribute::right);
    // X is a shaped object, or a row of one, whose range is a dimension of
    // the object's shape (8.4, 5.3.2.2).
    const auto left_use = forward || reverse
        ? hir_vhdl_shaped_attribute(*range.left_expression)
        : std::nullopt;
    const auto right_use = left_use
        ? hir_vhdl_shaped_attribute(*range.right_expression)
        : std::nullopt;
    if (!left_use || !right_use
        || left_use->local->container != right_use->local->container
        || left_use->dimension != right_use->dimension) {
        return lower_hir_vhdl_string_range_ascending(range);
    }
    const auto* const local = left_use->local;
    const auto bound = bind_hir_vhdl_shaped(*local, span);
    if (!bound) {
        return std::optional<RegisterId> { };
    }
    const auto ascending = allocate_register(1U, frontend::ValueDomain::Boolean);
    process_.operations.emplace_back(VhdlShaped {
        VhdlShapedOperation::query,
        { },
        bound->local.container,
        ascending,
        { },
        { },
        { },
        left_use->dimension,
        VhdlShapedAttribute::ascending,
        1U,
        { },
    });
    if (!reverse) {
        return std::optional { ascending };
    }
    const auto reversed = allocate_register(1U, frontend::ValueDomain::Boolean);
    process_.operations.emplace_back(Binary {
        BinaryOperator::bit_xor,
        reversed,
        ascending,
        load_integer(1, 1U, frontend::ValueDomain::Boolean),
    });
    return std::optional { reversed };
}

std::optional<bool> Lowerer::lower_hir_vhdl_shaped_alias(
    const semantic::DeclarationId declaration_id)
{
    const auto declaration = specialized_hir_unit_ != nullptr
        ? specialized_hir_unit_->find_declaration(declaration_id)
        : std::nullopt;
    if (hir_vhdl_shaped_locals_.empty() || !declaration
        || declaration->vhdl == nullptr
        || declaration->vhdl->form != semantic::vhdl::DeclarationForm::alias) {
        return std::nullopt;
    }
    // The aliased object: a name analysis bound (a simple name), or the
    // expression the alias declaration keeps for any other name.
    std::optional<semantic::DeclarationId> object;
    const HirVhdlShapedLocal* found { };
    if (declaration->vhdl->initializer) {
        found = hir_vhdl_shaped_name(*declaration->vhdl->initializer);
        object = hir_referenced_declaration(*declaration->vhdl->initializer);
    } else if ((object = hir_vhdl_alias_object(declaration_id))) {
        const auto local = hir_vhdl_shaped_locals_.find(object->value());
        found = local != hir_vhdl_shaped_locals_.end() ? &local->second
                                                       : nullptr;
    }
    if (found == nullptr) {
        return std::nullopt;
    }
    const auto target = *found;
    const auto subtype = declaration->vhdl->subtype
        ? hir_effective_vhdl_subtype(*declaration->vhdl->subtype)
        : std::nullopt;
    // Without a subtype indication, or with an unconstrained one, the alias
    // has the object's subtype and bounds (6.6.2): the same shaped object.
    if (!declaration->vhdl->subtype || (subtype && subtype->unconstrained)) {
        hir_vhdl_shaped_locals_.insert_or_assign(
            declaration_id.value(), target);
        ++hir_vhdl_shaped_generation_;
        return true;
    }
    // Through a subtype indication the alias has that subtype's bounds over
    // the object's elements, matched by position (6.6.2). The elements of
    // an object never written are its value when the alias is elaborated,
    // so the alias is that value converted to the subtype (a length check,
    // 14.4.2.5). A variable's alias stays a view of the variable: its
    // container is refreshed from the object whenever it is bound and
    // written back after each write (view_of).
    if (target.heap_handle || target.heap_handle_declaration
        || target.record_container) {
        return std::nullopt;
    }
    const auto object_declaration = object
        ? specialized_hir_unit_->find_declaration(*object)
        : std::nullopt;
    if (!object_declaration || object_declaration->vhdl == nullptr) {
        return std::nullopt;
    }
    const bool read_only = object_declaration->vhdl->object_class
            == semantic::vhdl::ObjectClass::constant
        || object_declaration->vhdl->direction
            == semantic::vhdl::Direction::input;
    if (!read_only
        && object_declaration->vhdl->object_class
            != semantic::vhdl::ObjectClass::variable) {
        return std::nullopt;
    }
    // The object's elements: a view's are those of the object it views.
    const auto object_container = target.view_of ? *target.view_of
                                                 : target.container;
    // A subtype whose bounds fold is shaped too: the alias views a shaped
    // object, whose length is known only when it is elaborated.
    if (!lower_hir_vhdl_shaped_declaration(declaration_id, true)) {
        return false;
    }
    const auto alias = hir_vhdl_shaped_locals_.find(declaration_id.value());
    // (A formal of an array of arrays keeps its rows' ranges as a dimension
    // of its own; an alias whose subtype fixes them holds each row as one
    // element. A constant's alias takes the rows by position.)
    const bool rows = read_only && alias != hir_vhdl_shaped_locals_.end()
        && !declaration->vhdl->initializer
        && alias->second.profile.outer_rank == 0U
        && alias->second.profile.constraints.size() == 1U
        && alias->second.profile.members.empty()
        && target.profile.outer_rank == 1U
        && target.profile.constraints.size() == 2U
        && target.profile.members.empty() && target.profile.inner.empty()
        && target.profile.element_width != 0U
        && target.profile.element_domain == alias->second.profile.element_domain
        && alias->second.profile.element_width % target.profile.element_width == 0U;
    if (alias == hir_vhdl_shaped_locals_.end()
        || (!rows && alias->second.profile.type != target.profile.type)) {
        hir_vhdl_shaped_locals_.erase(declaration_id.value());
        ++hir_vhdl_shaped_generation_;
        return false;
    }
    if (!read_only) {
        alias->second.view_of = object_container;
        ++hir_vhdl_shaped_generation_;
    }
    // With an initializer the declaration assigned the object already.
    if (!declaration->vhdl->initializer) {
        // The alias has a matching element for each element of the object
        // (6.6.2 c) 2), 14.4.2.6): each index range the object's length,
        // checked as the alias is elaborated.
        const auto length = [&](const ContainerRegisterId container,
                                const std::uint32_t dimension) {
            const auto destination
                = allocate_register(64U, frontend::ValueDomain::Integer);
            process_.operations.emplace_back(VhdlShaped {
                VhdlShapedOperation::query,
                { },
                container,
                destination,
                { },
                { },
                { },
                dimension,
                VhdlShapedAttribute::length,
                64U,
                { },
            });
            return destination;
        };
        std::optional<RegisterId> matching;
        for (std::uint32_t dimension { };
             dimension < alias->second.profile.constraints.size();
             ++dimension) {
            const auto equal
                = allocate_register(1U, frontend::ValueDomain::Boolean);
            process_.operations.emplace_back(Binary { BinaryOperator::equal,
                equal, length(alias->second.container, dimension),
                length(object_container, dimension) });
            if (matching) {
                const auto both
                    = allocate_register(1U, frontend::ValueDomain::Boolean);
                process_.operations.emplace_back(Binary {
                    BinaryOperator::bit_and, both, *matching, equal });
                matching = both;
            } else {
                matching = equal;
            }
        }
        if (matching) {
            process_.operations.emplace_back(Assert {
                *matching,
                "VHDL alias '" + declaration->vhdl->name
                    + "' does not have a matching element for each element "
                      "of the object it names (IEEE 1076-2008 6.6.2, "
                      "14.4.2.6)",
                AssertionSeverity::failure,
                runtime_source_location(
                    hir_source_span(declaration->vhdl->source)),
                runtime::simir::RunTimeCheck::length,
            });
        }
        if (rows) {
            const auto query = [&](const VhdlShapedAttribute attribute) {
                const auto destination
                    = allocate_register(64U, frontend::ValueDomain::Integer);
                process_.operations.emplace_back(VhdlShaped {
                    VhdlShapedOperation::query, { }, alias->second.container,
                    destination, { }, { }, { }, 0U, attribute, 64U, { } });
                return destination;
            };
            VhdlShaped whole;
            whole.target = alias->second.container;
            const auto descending
                = allocate_register(1U, frontend::ValueDomain::Boolean);
            process_.operations.emplace_back(Binary { BinaryOperator::case_equal,
                descending, query(VhdlShapedAttribute::ascending),
                load_integer(0, 64U, frontend::ValueDomain::Integer) });
            whole.operands = { query(VhdlShapedAttribute::left),
                query(VhdlShapedAttribute::right), descending };
            whole.directions = { 0U };
            const auto profile = alias->second.profile;
            lower_hir_vhdl_shaped_slice_copy(whole, profile, object_container,
                hir_source_span(declaration->vhdl->source));
            return true;
        }
        process_.operations.emplace_back(VhdlShaped {
            VhdlShapedOperation::assign,
            alias->second.container,
            object_container,
            { },
            { },
            { },
            { },
            0U,
            VhdlShapedAttribute::length,
            0U,
            { },
        });
    }
    return true;
}

const Lowerer::HirVhdlShapedLocal* Lowerer::hir_vhdl_shaped_name(
    const semantic::ExpressionId expression_id) const
{
    if (!hir_vhdl_shaped_active()) {
        return nullptr;
    }
    if (const auto* view = hir_vhdl_shaped_heap_view(expression_id, false)) {
        return view;
    }
    const auto expression = specialized_hir_unit_->find_expression(
        expression_id);
    if (!expression || expression->vhdl == nullptr
        || expression->vhdl->kind != semantic::vhdl::ExpressionKind::name) {
        return nullptr;
    }
    const auto declaration = hir_referenced_declaration(expression_id);
    if (!declaration) {
        return nullptr;
    }
    const auto found = hir_vhdl_shaped_locals_.find(declaration->value());
    return found == hir_vhdl_shaped_locals_.end() ? nullptr : &found->second;
}

const Lowerer::HirVhdlShapedLocal* Lowerer::hir_vhdl_shaped_whole_alias(
    const semantic::ExpressionId expression_id) const
{
    if (!hir_vhdl_shaped_active()) {
        return nullptr;
    }
    const auto expression = specialized_hir_unit_->find_expression(
        expression_id);
    if (!expression || expression->vhdl == nullptr
        || expression->vhdl->kind != semantic::vhdl::ExpressionKind::name) {
        return nullptr;
    }
    const auto declaration = hir_referenced_declaration(expression_id);
    const auto alias = declaration
        ? specialized_hir_unit_->find_declaration(*declaration)
        : std::nullopt;
    if (!alias || alias->vhdl == nullptr
        || alias->vhdl->form != semantic::vhdl::DeclarationForm::alias) {
        return nullptr;
    }
    // The aliased name is a whole shaped object: the alias denotes all of
    // its elements, in order (6.6.2), its length matched when the alias was
    // elaborated (lower_hir_vhdl_alias_element_check, 14.4.2.6). A simple
    // name is bound by analysis (hir_vhdl_alias_object); another name is
    // the expression the declaration keeps.
    if (alias->vhdl->initializer) {
        return *alias->vhdl->initializer == expression_id
            ? nullptr
            : hir_vhdl_shaped_name(*alias->vhdl->initializer);
    }
    const auto object = hir_vhdl_alias_object(*declaration);
    if (!object) {
        return nullptr;
    }
    const auto found = hir_vhdl_shaped_locals_.find(object->value());
    return found == hir_vhdl_shaped_locals_.end() ? nullptr : &found->second;
}

const Lowerer::HirVhdlShapedLocal* Lowerer::hir_vhdl_shaped_element(
    const semantic::ExpressionId expression_id) const
{
    return hir_vhdl_shaped_element_selectors(expression_id).first;
}

std::pair<const Lowerer::HirVhdlShapedLocal*,
    std::span<const semantic::ExpressionId>>
Lowerer::hir_vhdl_shaped_element_selectors(
    const semantic::ExpressionId expression_id) const
{
    if (!hir_vhdl_shaped_active()) {
        return { };
    }
    const auto expression = specialized_hir_unit_->find_expression(
        expression_id);
    if (!expression || expression->vhdl == nullptr) {
        return { };
    }
    const auto& source = *expression->vhdl;
    const HirVhdlShapedLocal* local { };
    std::span<const semantic::ExpressionId> selectors;
    // A name typing decided is a slice (`af(c24'RANGE)`, 8.5) selects no
    // element (audit r36 F2: taken for one element, width 1).
    if (source.kind == semantic::vhdl::ExpressionKind::index
        && source.interpretation == semantic::vhdl::Interpretation::slice) {
        return { };
    }
    if (source.kind == semantic::vhdl::ExpressionKind::index
        && source.operands.size() >= 2U) {
        local = hir_vhdl_shaped_prefix(source.operands.front());
        selectors = std::span { source.operands }.subspan(1U);
    } else if (source.kind == semantic::vhdl::ExpressionKind::call
        && !source.operands.empty()
        && std::ranges::all_of(source.argument_names,
            [](const std::string& name) { return name.empty(); })) {
        // `r(i, j)` parsed as a call: the name is the prefix and the
        // operands are its index expressions.
        if (const auto declaration = hir_referenced_declaration(expression_id)) {
            const auto found = hir_vhdl_shaped_locals_.find(
                declaration->value());
            if (found != hir_vhdl_shaped_locals_.end()) {
                local = &found->second;
                selectors = std::span { source.operands };
            }
        }
        // `p.e(i)`: an array element of a designated record.
        if (local == nullptr && !hir_vhdl_stored_suffixes(source).empty()) {
            if (const auto path = hir_vhdl_shaped_record_name_path(
                    expression_id, source.text)) {
                local = hir_vhdl_shaped_member_view(expression_id, *path);
                selectors = std::span { source.operands };
            }
        }
    }
    if (local == nullptr
        || selectors.size() != local->profile.constraints.size()) {
        return { };
    }
    return { local, selectors };
}

std::optional<std::pair<frontend::ValueDomain, std::size_t>>
Lowerer::hir_vhdl_shaped_enumeration_bound(
    const semantic::ExpressionId expression_id, const HirVhdlShapedAttributeUse& use) const
{
    if (use.attribute != VhdlShapedAttribute::left && use.attribute != VhdlShapedAttribute::right
        && use.attribute != VhdlShapedAttribute::low
        && use.attribute != VhdlShapedAttribute::high) {
        return std::nullopt;
    }
    static_cast<void>(expression_id);
    if (use.local == nullptr) {
        return std::nullopt;
    }
    // The type of a bound the index constraint writes (a value of the index
    // type; positions are widened without sign where they index,
    // hir_vhdl_shaped_position).
    if (use.dimension < use.local->profile.constraints.size()) {
        const auto& range = use.local->profile.constraints[use.dimension];
        for (const auto& written : { range.left_expression, range.right_expression }) {
            if (!written) {
                continue;
            }
            const auto domain = hir_expression_domain(*written, hir_process_scope_);
            const auto width = hir_expression_width(*written, hir_process_scope_);
            if (domain && width && *width != 0U && *width < 64U
                && (*domain == frontend::ValueDomain::Bit2
                    || *domain == frontend::ValueDomain::Boolean)) {
                return std::pair { *domain, *width };
            }
        }
    }
    // Else the index subtype of the array type the object is declared with
    // (5.3.2.1; an unconstrained formal, a `t'range` constraint): BIT,
    // BOOLEAN, CHARACTER or a subtype of one.
    const auto layout = [](const support::StandardDeclaration row)
        -> std::optional<std::pair<frontend::ValueDomain, std::size_t>> {
        switch (row) {
        case support::StandardDeclaration::bit:
            return std::pair { frontend::ValueDomain::Bit2, std::size_t { 1 } };
        case support::StandardDeclaration::boolean:
            return std::pair { frontend::ValueDomain::Boolean, std::size_t { 1 } };
        case support::StandardDeclaration::character:
            return std::pair { frontend::ValueDomain::Bit2, std::size_t { 8 } };
        default:
            return std::nullopt;
        }
    };
    auto array_type = use.local->profile.subtype.type_mark.target;
    std::unordered_set<std::uint32_t> visited;
    while (array_type.valid() && visited.insert(array_type.value()).second) {
        const auto type = specialized_hir_unit_->find_type(array_type);
        if (!type || type->vhdl == nullptr) {
            return std::nullopt;
        }
        if (type->vhdl->form == semantic::vhdl::TypeForm::array) {
            if (use.dimension >= type->vhdl->array_dimensions.size()
                || type->vhdl->array_dimensions[use.dimension].implied_index_subtype) {
                return std::nullopt;
            }
            const auto& index = type->vhdl->array_dimensions[use.dimension].index_subtype;
            if (index.standard != support::StandardDeclaration::none) {
                return layout(semantic::vhdl::standard_base_type(index.standard));
            }
            // A declared subtype of one (`subtype sb is bit`).
            const auto declaration = index.selected
                ? specialized_hir_unit_->find_declaration(*index.selected)
                : std::nullopt;
            if (declaration && declaration->vhdl != nullptr && declaration->vhdl->subtype) {
                return layout(hir_vhdl_standard_type(*declaration->vhdl->subtype));
            }
            return std::nullopt;
        }
        if (type->vhdl->form != semantic::vhdl::TypeForm::subtype
            && type->vhdl->form != semantic::vhdl::TypeForm::alias) {
            return std::nullopt;
        }
        array_type = type->vhdl->base.type_mark.target;
    }
    return std::nullopt;
}

std::optional<semantic::vhdl::SubtypeIndication>
Lowerer::hir_vhdl_array_type_index_subtype(
    const semantic::TypeId type, const std::size_t dimension) const
{
    const auto* const definition = specialized_hir_unit_ != nullptr
        ? semantic::vhdl_base_type_definition(*specialized_hir_unit_, type)
        : nullptr;
    if (definition == nullptr || definition->form != semantic::vhdl::TypeForm::array
        || dimension >= definition->array_dimensions.size()) {
        return std::nullopt;
    }
    const auto& index = definition->array_dimensions[dimension].index_subtype;
    std::optional<semantic::vhdl::SubtypeIndication> indicated;
    if (index.selected) {
        if (const auto mark = specialized_hir_unit_->find_declaration(*index.selected);
            mark && mark->vhdl != nullptr && mark->vhdl->subtype) {
            indicated = *mark->vhdl->subtype;
        }
    } else if (index.standard != support::StandardDeclaration::none) {
        indicated = semantic::vhdl::standard_subtype(index.standard);
    }
    return indicated ? hir_effective_vhdl_subtype(*indicated) : std::nullopt;
}

std::optional<semantic::vhdl::SubtypeIndication>
Lowerer::hir_vhdl_array_index_enumeration_subtype(
    const semantic::ExpressionId prefix, const std::size_t dimension) const
{
    if (specialized_hir_unit_ == nullptr) {
        return std::nullopt;
    }
    std::optional<semantic::TypeId> target;
    if (const auto subtype = hir_vhdl_expression_subtype(prefix)) {
        target = subtype->type_mark.target;
    } else if (const auto callee = hir_referenced_declaration(prefix)) {
        // A call's result: its function's return type (4.2.1).
        if (const auto declaration = specialized_hir_unit_->find_declaration(*callee);
            declaration && declaration->vhdl != nullptr && declaration->vhdl->callable
            && declaration->vhdl->callable->function
            && declaration->vhdl->callable->return_type) {
            target = declaration->vhdl->callable->return_type->type_mark.target;
        }
    }
    auto effective = target
        ? hir_vhdl_array_type_index_subtype(*target, dimension)
        : std::nullopt;
    if (!effective) {
        return std::nullopt;
    }
    const auto domain = vhdl_value_domain(effective->domain);
    if (domain != frontend::ValueDomain::Bit2 && domain != frontend::ValueDomain::Boolean) {
        return std::nullopt;
    }
    return effective;
}

std::optional<std::pair<frontend::ValueDomain, std::size_t>>
Lowerer::hir_vhdl_call_result_enumeration_bound(
    const semantic::ExpressionId call, const std::size_t dimension) const
{
    const auto index = hir_vhdl_array_index_enumeration_subtype(call, dimension);
    if (!index || !index->executable_width || *index->executable_width == 0U
        || *index->executable_width >= 64U) {
        return std::nullopt;
    }
    return std::pair { vhdl_value_domain(index->domain),
        static_cast<std::size_t>(*index->executable_width) };
}

std::optional<Lowerer::HirVhdlShapedAttributeUse>
Lowerer::hir_vhdl_shaped_attribute(
    const semantic::ExpressionId expression_id) const
{
    if (!hir_vhdl_shaped_active()) {
        return std::nullopt;
    }
    const auto expression = specialized_hir_unit_->find_expression(
        expression_id);
    if (!expression || expression->vhdl == nullptr
        || expression->vhdl->kind != semantic::vhdl::ExpressionKind::call
        || expression->vhdl->operands.empty()
        || expression->vhdl->operands.size() > 2U) {
        return std::nullopt;
    }
    const auto attribute = shaped_array_attribute(*expression->vhdl);
    if (!attribute) {
        return std::nullopt;
    }
    auto use = hir_vhdl_shaped_attribute_range(*expression->vhdl);
    if (use) {
        use->attribute = *attribute;
    }
    return use;
}

std::optional<Lowerer::HirVhdlShapedAttributeUse>
Lowerer::hir_vhdl_shaped_attribute_range(
    const semantic::vhdl::Expression& attribute) const
{
    const auto* local = hir_vhdl_shaped_prefix(attribute.operands.front());
    // A row of an array of open arrays has the ranges after the array's
    // own (5.3.2.2).
    std::size_t first { };
    if (local == nullptr) {
        if (const auto row
            = hir_vhdl_shaped_row(attribute.operands.front())) {
            local = row->local;
            first = local->profile.outer_rank;
        }
    }
    // `v'element'range`: the ranges every element of v has (16.2.3).
    if (local == nullptr) {
        const auto prefix = specialized_hir_unit_->find_expression(
            attribute.operands.front());
        if (prefix && prefix->vhdl != nullptr
            && prefix->vhdl->kind == semantic::vhdl::ExpressionKind::call
            && prefix->vhdl->predefined_attribute
                == semantic::vhdl::PredefinedAttribute::element
            && prefix->vhdl->operands.size() == 1U) {
            local = hir_vhdl_shaped_prefix(prefix->vhdl->operands.front());
            if (local != nullptr) {
                first = local->profile.outer_rank;
                if (first == 0U) {
                    local = nullptr;
                }
            }
        }
    }
    if (local == nullptr) {
        return std::nullopt;
    }
    std::uint32_t dimension { };
    if (attribute.operands.size() == 2U) {
        const auto selected = hir_constant_integer(attribute.operands[1]);
        if (!selected || *selected < 1
            || static_cast<std::size_t>(*selected)
                > local->profile.constraints.size() - first) {
            return std::nullopt;
        }
        dimension = static_cast<std::uint32_t>(*selected - 1);
    }
    return HirVhdlShapedAttributeUse { local, VhdlShapedAttribute::left,
        static_cast<std::uint32_t>(dimension + first) };
}

std::optional<Lowerer::HirVhdlShapedElementMember>
Lowerer::hir_vhdl_shaped_element_member(
    const semantic::ExpressionId expression_id) const
{
    if (!hir_vhdl_shaped_active()) {
        return std::nullopt;
    }
    // From the selected element down to the array element: each member's
    // bits within its record, the first record element most significant
    // (5.3.3), summed into the bits within the array element.
    std::size_t offset { };
    std::optional<std::size_t> width;
    bool signed_value { };
    auto node = expression_id;
    for (;;) {
        const auto expression = specialized_hir_unit_->find_expression(node);
        if (!expression || expression->vhdl == nullptr
            || expression->vhdl->kind != semantic::vhdl::ExpressionKind::call
            || expression->vhdl->marker != support::ExpressionMarker::vhdl_member
            || expression->vhdl->operands.size() != 1U) {
            return std::nullopt;
        }
        const auto prefix = expression->vhdl->operands.front();
        auto subtype = hir_vhdl_expression_subtype(prefix);
        if (subtype) {
            subtype = hir_effective_vhdl_subtype(*subtype).value_or(*subtype);
        }
        const auto* record = subtype && subtype->type_mark.target.valid()
            ? semantic::vhdl_base_type_definition(
                  *specialized_hir_unit_, subtype->type_mark.target)
            : nullptr;
        if (record == nullptr
            || record->form != semantic::vhdl::TypeForm::record) {
            return std::nullopt;
        }
        const auto position = hir_vhdl_member_element(
            *record, expression->vhdl->marker_argument);
        if (!position) {
            return std::nullopt;
        }
        std::size_t below { };
        for (std::size_t item = record->record_elements.size(); item-- > 0U;) {
            const auto effective = hir_effective_vhdl_subtype(
                semantic::vhdl::constrained_element_subtype(
                    *subtype, record->record_elements[item]));
            const auto item_width = effective
                ? vhdl_subtype_width(*effective) : std::nullopt;
            if (!item_width || *item_width == 0U) {
                return std::nullopt;
            }
            if (item == *position) {
                if (!width) {
                    width = *item_width;
                    signed_value = effective->domain
                        == semantic::vhdl::ValueDomain::integer;
                }
                break;
            }
            below += *item_width;
        }
        offset += below;
        if (auto access = hir_vhdl_shaped_access(prefix)) {
            if (access->leaf) {
                return std::nullopt;
            }
            return HirVhdlShapedElementMember {
                std::move(*access), offset, *width, signed_value };
        }
        node = prefix;
    }
}

bool Lowerer::hir_vhdl_shaped_element_part(
    const semantic::ExpressionId expression_id) const
{
    if (!hir_vhdl_shaped_active()) {
        return false;
    }
    // A name has at most as many prefixes as nodes; the bound only stops a
    // malformed cycle.
    auto node = expression_id;
    for (std::size_t depth { }; depth < 4096U; ++depth) {
        const auto expression = specialized_hir_unit_->find_expression(node);
        if (!expression || expression->vhdl == nullptr
            || expression->vhdl->operands.empty()) {
            return false;
        }
        const auto& source = *expression->vhdl;
        const bool step = (source.kind == semantic::vhdl::ExpressionKind::index
                              && source.operands.size() >= 2U)
            || source.kind == semantic::vhdl::ExpressionKind::slice
            || (source.kind == semantic::vhdl::ExpressionKind::call
                && source.marker == support::ExpressionMarker::vhdl_member
                && source.operands.size() == 1U);
        if (!step) {
            return false;
        }
        node = source.operands.front();
        if (const auto access = hir_vhdl_shaped_access(node);
            access && !access->leaf) {
            return true;
        }
    }
    return false;
}

std::optional<Lowerer::HirVhdlAccessWriteBase>
Lowerer::open_hir_vhdl_shaped_element_write_base(
    const semantic::ExpressionId prefix, const frontend::SourceSpan& span)
{
    auto access = hir_vhdl_shaped_access(prefix);
    if (!access || access->leaf) {
        return std::nullopt;
    }
    const auto subtype = hir_vhdl_expression_subtype(prefix);
    const auto bound = bind_hir_vhdl_shaped(*access->local, span);
    if (!subtype || !bound) {
        return std::nullopt;
    }
    access->local = &bound->local;
    const auto& profile = bound->local.profile;
    // The indices are evaluated once (10.6.2.1): the write back reuses the
    // read's index registers.
    auto read = lower_hir_vhdl_shaped_access(
        *access, VhdlShapedOperation::element_read);
    if (!read || profile.element_width == 0U) {
        return std::nullopt;
    }
    auto write = *read;
    write.operation = VhdlShapedOperation::element_write;
    const auto value = allocate_register(profile.element_width,
        shaped_scalar_domain(profile.element_domain));
    read->value = value;
    read->width = static_cast<std::uint32_t>(profile.element_width);
    process_.operations.emplace_back(std::move(*read));
    return HirVhdlAccessWriteBase {
        value,
        profile.element_width,
        *subtype,
        [this, write, stored = *bound](const RegisterId updated) mutable {
            write.value = updated;
            process_.operations.emplace_back(write);
            store_hir_vhdl_shaped(stored);
            return true;
        },
    };
}

std::optional<Lowerer::HirVhdlShapedAccess> Lowerer::hir_vhdl_shaped_access(
    const semantic::ExpressionId expression_id) const
{
    if (!hir_vhdl_shaped_active()) {
        return std::nullopt;
    }
    if (const auto [local, selectors]
        = hir_vhdl_shaped_element_selectors(expression_id);
        local != nullptr) {
        return HirVhdlShapedAccess { local,
            { selectors.begin(), selectors.end() }, false };
    }
    // `v(i)(j)`: an index of an array element (8.4).
    const auto expression = specialized_hir_unit_->find_expression(
        expression_id);
    if (!expression || expression->vhdl == nullptr
        || expression->vhdl->kind != semantic::vhdl::ExpressionKind::index
        || expression->vhdl->operands.size() < 2U
        // `v(i)(r'RANGE)` is a slice of the row, not an element (8.5).
        || expression->vhdl->interpretation
            == semantic::vhdl::Interpretation::slice) {
        return std::nullopt;
    }
    // `v(a to b)(i)`: an element of a slice of a one-dimensional object is
    // the object's element at that index (8.4, 8.5), read or written in
    // place; lower_hir_vhdl_shaped_access checks the index against the
    // slice's range and the slice's bounds against the object's.
    if (expression->vhdl->operands.size() == 2U
        && !hir_vhdl_position_index(
            expression->vhdl->operands[1], hir_process_scope_)) {
        if (const auto slice
            = hir_vhdl_shaped_slice(expression->vhdl->operands.front());
            slice && !slice->range && slice->local->profile.outer_rank == 0U) {
            HirVhdlShapedAccess access { slice->local,
                { expression->vhdl->operands[1] }, false };
            access.slice = expression->vhdl->operands.front();
            return access;
        }
    }
    // A leaf of an array of unconstrained arrays: both indexes select in
    // the one flattened shape.
    if (const auto row = specialized_hir_unit_->find_expression(
            expression->vhdl->operands.front());
        row && row->vhdl != nullptr
        && row->vhdl->kind == semantic::vhdl::ExpressionKind::index
        && row->vhdl->operands.size() >= 2U) {
        const auto* local = hir_vhdl_shaped_prefix(row->vhdl->operands.front());
        if (local != nullptr && local->profile.outer_rank != 0U
            && local->profile.outer_rank == row->vhdl->operands.size() - 1U
            && local->profile.constraints.size()
                == local->profile.outer_rank
                    + expression->vhdl->operands.size() - 1U) {
            HirVhdlShapedAccess access { local, { }, false };
            access.selectors.assign(row->vhdl->operands.begin() + 1,
                row->vhdl->operands.end());
            access.selectors.insert(access.selectors.end(),
                expression->vhdl->operands.begin() + 1,
                expression->vhdl->operands.end());
            return access;
        }
    }
    auto element = hir_vhdl_shaped_access(expression->vhdl->operands.front());
    if (!element || element->leaf
        || element->local->profile.inner.size()
            != expression->vhdl->operands.size() - 1U) {
        return std::nullopt;
    }
    element->selectors.insert(element->selectors.end(),
        expression->vhdl->operands.begin() + 1,
        expression->vhdl->operands.end());
    element->leaf = true;
    return element;
}

std::optional<VhdlShaped> Lowerer::lower_hir_vhdl_shaped_access(
    const HirVhdlShapedAccess& access, const VhdlShapedOperation operation)
{
    VhdlShaped result;
    result.operation = operation;
    result.target = access.local->container;
    result.source = access.local->container;
    for (const auto selector : access.selectors) {
        const auto lowered = lower_hir_expression(selector,
            hir_expression_width(selector, hir_process_scope_).value_or(32U));
        if (!lowered) {
            return std::nullopt;
        }
        result.operands.push_back(hir_vhdl_shaped_position(selector, *lowered));
    }
    // An element of a slice (8.4, 8.5): the index lies in the slice's
    // range, and the slice's bounds in the object's (its LOW and HIGH now).
    if (access.slice) {
        if (result.operands.size() != 1U) {
            return std::nullopt;
        }
        const auto index = result.operands.front();
        const auto width = register_width(index);
        if (width != 32U && width != 64U) {
            return std::nullopt;
        }
        const auto bound = [&](const VhdlShapedAttribute attribute) {
            const auto destination = allocate_register(
                width, frontend::ValueDomain::Integer);
            process_.operations.emplace_back(VhdlShaped {
                VhdlShapedOperation::query,
                { },
                access.local->container,
                destination,
                { },
                { },
                { },
                0U,
                attribute,
                static_cast<std::uint32_t>(width),
                { },
            });
            return destination;
        };
        const auto low = bound(VhdlShapedAttribute::low);
        const auto high = bound(VhdlShapedAttribute::high);
        if (!lower_hir_vhdl_slice_index_check(
                *access.slice, index, width, std::pair { low, high })) {
            return std::nullopt;
        }
    }
    if (access.leaf) {
        result.inner = access.local->profile.inner;
        result.width = static_cast<std::uint32_t>(
            access.local->profile.leaf_width);
    }
    return result;
}

std::optional<Lowerer::HirVhdlShapedAccess> Lowerer::hir_vhdl_shaped_row(
    const semantic::ExpressionId expression_id) const
{
    if (!hir_vhdl_shaped_active()) {
        return std::nullopt;
    }
    const auto expression = specialized_hir_unit_->find_expression(
        expression_id);
    if (!expression || expression->vhdl == nullptr
        || expression->vhdl->operands.empty()) {
        return std::nullopt;
    }
    const auto& source = *expression->vhdl;
    const HirVhdlShapedLocal* local { };
    std::span<const semantic::ExpressionId> selectors;
    if (source.kind == semantic::vhdl::ExpressionKind::index
        && source.operands.size() >= 2U) {
        local = hir_vhdl_shaped_prefix(source.operands.front());
        selectors = std::span { source.operands }.subspan(1U);
    } else if (source.kind == semantic::vhdl::ExpressionKind::call
        && !hir_vhdl_stored_suffixes(source).empty()
        && std::ranges::all_of(source.argument_names,
            [](const std::string& name) { return name.empty(); })) {
        // `p.e(i)` parsed as a call.
        if (const auto path = hir_vhdl_shaped_record_name_path(
                expression_id, source.text)) {
            local = hir_vhdl_shaped_member_view(expression_id, *path);
            selectors = std::span { source.operands };
        }
    }
    if (local == nullptr || local->profile.outer_rank == 0U
        || selectors.size() != local->profile.outer_rank
        || selectors.size() >= local->profile.constraints.size()) {
        return std::nullopt;
    }
    return HirVhdlShapedAccess { local,
        { selectors.begin(), selectors.end() }, false, true };
}

const Lowerer::HirVhdlShapedLocal* Lowerer::hir_vhdl_shaped_row_view(
    const semantic::ExpressionId expression_id) const
{
    const auto row = hir_vhdl_shaped_row(expression_id);
    if (!row) {
        return nullptr;
    }
    auto& view = hir_vhdl_shaped_row_views_[expression_id.value()];
    view.profile = hir_vhdl_shaped_row_profile(row->local->profile);
    view.row_of = expression_id;
    return &view;
}

const Lowerer::HirVhdlShapedLocal* Lowerer::hir_vhdl_shaped_slice_prefix(
    const semantic::ExpressionId expression_id) const
{
    const auto* local = hir_vhdl_shaped_prefix(expression_id);
    return local != nullptr ? local : hir_vhdl_shaped_row_view(expression_id);
}

Lowerer::HirVhdlShapedProfile Lowerer::hir_vhdl_shaped_row_profile(
    const HirVhdlShapedProfile& profile) const
{
    auto row = profile;
    row.constraints.erase(row.constraints.begin(),
        row.constraints.begin()
            + static_cast<std::ptrdiff_t>(profile.outer_rank));
    row.outer_rank = 0U;
    row.type.vhdl_rank = static_cast<std::uint32_t>(row.constraints.size());
    const auto* array = profile.subtype.type_mark.target.valid()
        ? semantic::vhdl_base_type_definition(
              *specialized_hir_unit_, profile.subtype.type_mark.target)
        : nullptr;
    if (array != nullptr && array->element_subtype) {
        row.subtype = hir_vhdl_chain_element_subtype(
            profile.subtype, *array->element_subtype);
    }
    return row;
}

std::optional<StringRegisterId> Lowerer::lower_hir_vhdl_shaped_elements_image(
    const HirVhdlShapedProfile& profile, const ContainerRegisterId value,
    const bool image_quotes, const frontend::SourceSpan& span)
{
    using frontend::ValueDomain;
    if (profile.constraints.size() != 1U || !profile.members.empty()
        || profile.element_width == 0U
        || profile.element_width > std::numeric_limits<std::uint32_t>::max()) {
        return std::nullopt;
    }
    const auto binary = [&](const BinaryOperator operation, const RegisterId lhs,
                            const RegisterId rhs, const std::size_t width,
                            const ValueDomain domain) {
        const auto destination = allocate_register(width, domain);
        process_.operations.emplace_back(Binary { operation, destination, lhs, rhs });
        return destination;
    };
    const auto query = [&](const VhdlShapedAttribute attribute) {
        const auto destination = allocate_register(64U, ValueDomain::Integer);
        process_.operations.emplace_back(VhdlShaped {
            VhdlShapedOperation::query, { }, value, destination, { }, { },
            { }, 0U, attribute, 64U, { } });
        return destination;
    };
    const auto append = [&](const StringRegisterId target, const std::string_view text) {
        const auto literal = allocate_string_register();
        process_.operations.emplace_back(LoadStringConstant { literal, std::string { text } });
        process_.operations.emplace_back(ConcatenateStrings { target, { target, literal } });
    };
    // An array of an enumeration type of character literals only is the
    // string of them; any other one lists its elements.
    const auto* const enumeration = profile.element_subtype.type_mark.target.valid()
        ? semantic::vhdl_base_type_definition(
              *specialized_hir_unit_, profile.element_subtype.type_mark.target)
        : nullptr;
    const bool literals = enumeration != nullptr
        && !enumeration->enumeration_literals.empty()
        && std::ranges::all_of(enumeration->enumeration_literals,
            [](const semantic::vhdl::EnumerationLiteral& literal) {
                return literal.spelling.size() == 3U && literal.spelling.front() == '\''
                    && literal.spelling.back() == '\'';
            });
    const auto left = query(VhdlShapedAttribute::left);
    const auto length = query(VhdlShapedAttribute::length);
    const auto zero = load_integer(0, 64U, ValueDomain::Integer);
    const auto one = load_integer(1, 64U, ValueDomain::Integer);
    const auto ascending = binary(BinaryOperator::not_equal,
        query(VhdlShapedAttribute::ascending), zero, 1U, ValueDomain::Boolean);
    const auto destination = allocate_string_register();
    process_.operations.emplace_back(
        LoadStringConstant { destination, literals ? "" : "(" });
    const auto position = allocate_register(64U, ValueDomain::Integer);
    process_.operations.emplace_back(CopyRegister { position, zero });
    const auto head = static_cast<InstructionIndex>(process_.operations.size());
    const auto more = binary(
        BinaryOperator::less_signed, position, length, 1U, ValueDomain::Boolean);
    const auto exit = static_cast<InstructionIndex>(process_.operations.size());
    process_.operations.emplace_back(
        Branch { more, 0U, 0U, UnknownBranchPolicy::when_false });
    const auto body = static_cast<InstructionIndex>(process_.operations.size());
    const auto later = binary(
        BinaryOperator::not_equal, position, zero, 1U, ValueDomain::Boolean);
    const auto separator = static_cast<InstructionIndex>(process_.operations.size());
    process_.operations.emplace_back(
        Branch { later, 0U, 0U, UnknownBranchPolicy::when_false });
    const auto comma = static_cast<InstructionIndex>(process_.operations.size());
    append(destination, literals ? "" : ",");
    process_.operations[separator] = Branch { later, comma,
        static_cast<InstructionIndex>(process_.operations.size()),
        UnknownBranchPolicy::when_false };
    const auto up = binary(
        BinaryOperator::add_signed, left, position, 64U, ValueDomain::Integer);
    const auto down = binary(
        BinaryOperator::subtract_signed, left, position, 64U, ValueDomain::Integer);
    const auto index = allocate_register(64U, ValueDomain::Integer);
    process_.operations.emplace_back(ConditionalSelect { index, ascending, up, down });
    const auto element = allocate_register(profile.element_width, profile.element_domain);
    process_.operations.emplace_back(VhdlShaped { VhdlShapedOperation::element_read, value,
        value, element, { index }, { }, { }, 0U, VhdlShapedAttribute::length,
        static_cast<std::uint32_t>(profile.element_width), { } });
    const auto image = lower_hir_vhdl_value_image(element, profile.element_subtype,
        runtime::simir::OutputFormat::binary, image_quotes && !literals, span);
    if (!image) {
        return std::nullopt;
    }
    process_.operations.emplace_back(
        ConcatenateStrings { destination, { destination, *image } });
    process_.operations.emplace_back(CopyRegister { position,
        binary(BinaryOperator::add_signed, position, one, 64U, ValueDomain::Integer) });
    process_.operations.emplace_back(Jump { head });
    process_.operations[exit] = Branch { more, body,
        static_cast<InstructionIndex>(process_.operations.size()),
        UnknownBranchPolicy::when_false };
    if (literals) {
        return lower_hir_vhdl_string_image(destination, image_quotes);
    }
    append(destination, ")");
    return destination;
}

std::optional<StringRegisterId> Lowerer::lower_hir_vhdl_shaped_image(
    const semantic::ExpressionId expression_id, const bool characters,
    const bool image_quotes)
{
    // A call whose result has the bounds of the value it returns (4.2.1)
    // is a shaped value wherever it is evaluated; a STRING call's text is
    // its own (lower_hir_string_function_call).
    auto call = characters ? std::nullopt
                           : hir_vhdl_shaped_call_profile(expression_id);
    if (call && call->element_domain == frontend::ValueDomain::String) {
        call.reset();
    }
    // A slice whose bounds are known only at run time of an object of
    // static length (8.5).
    const auto dynamic_slice = call
        ? std::nullopt
        : hir_vhdl_shaped_dynamic_slice(expression_id, true);
    // Any other value whose length only run time gives, such as a
    // concatenation with such a call (`f(n) & "Z"`, 9.2.5; KF-1219-4).
    const auto runtime_value = [&] {
        return !characters && hir_vhdl_shaped_runtime_value(expression_id)
            && !hir_expression_width(expression_id, hir_process_scope_);
    };
    if (!call && !dynamic_slice && !hir_vhdl_shaped_active() && !runtime_value()) {
        return std::nullopt;
    }
    const auto expression = specialized_hir_unit_->find_expression(
        expression_id);
    const auto span = expression && expression->vhdl != nullptr
        ? hir_source_span(expression->vhdl->source)
        : frontend::SourceSpan { };
    // A slice of a STRING has the slice's own index range (8.5); its
    // characters are its image.
    if (auto slice = call ? std::nullopt : hir_vhdl_shaped_slice(expression_id);
        slice
        && slice->local->profile.element_domain
            == frontend::ValueDomain::String) {
        const auto bound = bind_hir_vhdl_shaped(*slice->local, span);
        if (!bound) {
            return std::nullopt;
        }
        slice->local = &bound->local;
        auto operation = lower_hir_vhdl_shaped_slice(
            *slice, VhdlShapedOperation::slice);
        if (!operation) {
            return std::nullopt;
        }
        const auto part = allocate_container_register(
            bound->local.profile.type);
        operation->target = part;
        operation->type = bound->local.profile.type;
        emplace_hir_vhdl_shaped_slice(std::move(*operation));
        const auto destination = allocate_string_register();
        process_.operations.emplace_back(FormatContainerPattern {
            destination, part });
        return lower_hir_vhdl_string_image(destination, image_quotes);
    }
    const auto profile = call ? call
        : dynamic_slice       ? dynamic_slice
                              : hir_vhdl_shaped_value_profile(expression_id);
    if (!profile || profile->constraints.size() != 1U) {
        return std::nullopt;
    }
    const bool character_elements
        = hir_vhdl_shaped_character_array(*profile);
    const bool bit_elements = profile->element_width == 1U
        && (profile->element_domain == frontend::ValueDomain::Logic9
            || !profile->element_subtype.type_mark.target.valid()
            || hir_vhdl_standard_type(profile->element_subtype)
                == support::StandardDeclaration::bit)
        && (profile->element_domain == frontend::ValueDomain::Bit2
            || profile->element_domain == frontend::ValueDomain::Logic4
            || profile->element_domain == frontend::ValueDomain::Logic9);
    if (characters && !character_elements) {
        return std::nullopt;
    }
    const auto value = lower_hir_vhdl_shaped_container(expression_id, span);
    if (!value) {
        return std::nullopt;
    }
    if (!character_elements && !bit_elements) {
        return lower_hir_vhdl_shaped_elements_image(
            *profile, value->first, image_quotes, span);
    }
    if (character_elements
        && profile->element_domain != frontend::ValueDomain::String
        && support::trace_enabled(support::TraceChannel::hir_lower_failures)) {
        support::trace(support::TraceChannel::hir_lower_failures,
            "vhdl shaped image " + std::to_string(expression_id.value())
                + ": declared CHARACTER array, element nominal '"
                + profile->type.element_nominal_type + "' builtin="
                + (profile->type.element_builtin_nominal ? "1" : "0"));
    }
    const auto destination = allocate_string_register();
    process_.operations.emplace_back(FormatContainerPattern {
        destination, value->first });
    return lower_hir_vhdl_string_image(destination, image_quotes);
}

std::optional<Lowerer::HirVhdlShapedSlice> Lowerer::hir_vhdl_shaped_slice(
    const semantic::ExpressionId expression_id) const
{
    if (!hir_vhdl_shaped_active()) {
        return std::nullopt;
    }
    const auto expression = specialized_hir_unit_->find_expression(
        expression_id);
    // `x(r'RANGE)` and `x(r'REVERSE_RANGE)`, names typing decided are slices
    // (8.5), have the range the attribute denotes (16.2.3): a static one,
    // or that of a shaped r, read when the slice is evaluated.
    if (expression && expression->vhdl != nullptr
        && expression->vhdl->kind == semantic::vhdl::ExpressionKind::index
        && expression->vhdl->operands.size() == 2U
        && expression->vhdl->interpretation
            == semantic::vhdl::Interpretation::slice) {
        const auto* local = hir_vhdl_shaped_slice_prefix(
            expression->vhdl->operands[0]);
        if (local == nullptr || local->profile.constraints.size() != 1U) {
            return std::nullopt;
        }
        const auto selector_id = expression->vhdl->operands[1];
        const auto selector = specialized_hir_unit_->find_expression(selector_id);
        using Attribute = semantic::vhdl::PredefinedAttribute;
        if (!selector || selector->vhdl == nullptr
            || selector->vhdl->kind != semantic::vhdl::ExpressionKind::call
            || !selector->vhdl->predefined_attribute
            || (*selector->vhdl->predefined_attribute != Attribute::range
                && *selector->vhdl->predefined_attribute
                    != Attribute::reverse_range)
            || selector->vhdl->operands.empty()) {
            return std::nullopt;
        }
        HirVhdlShapedSlice result { local, selector_id, selector_id, false,
            selector_id, expression_id };
        if (const auto attribute
            = hir_vhdl_attribute_profile(selector_id, hir_process_scope_);
            attribute && attribute->discrete_range) {
            result.descending = attribute->discrete_range->descending;
            return result;
        }
        // The range of a shaped one-dimensional r (its first dimension), of
        // a dimension of a shaped array, or of its rows or elements.
        const auto* range_local
            = hir_vhdl_shaped_slice_prefix(selector->vhdl->operands.front());
        if ((selector->vhdl->operands.size() != 1U || range_local == nullptr
                || range_local->profile.constraints.size() != 1U)
            && (selector->vhdl->operands.size() > 2U
                || !hir_vhdl_shaped_attribute_range(*selector->vhdl))) {
            return std::nullopt;
        }
        return result;
    }
    if (!expression || expression->vhdl == nullptr
        || expression->vhdl->kind != semantic::vhdl::ExpressionKind::slice
        || expression->vhdl->operands.size() != 3U
        || (expression->vhdl->range_direction == semantic::vhdl::WrittenRangeDirection::none)) {
        return std::nullopt;
    }
    const auto* local
        = hir_vhdl_shaped_slice_prefix(expression->vhdl->operands[0]);
    if (local == nullptr || local->profile.constraints.size() != 1U) {
        return std::nullopt;
    }
    return HirVhdlShapedSlice { local, expression->vhdl->operands[1],
        expression->vhdl->operands[2], expression->vhdl->range_direction == semantic::vhdl::WrittenRangeDirection::downto,
        std::nullopt, expression_id };
}

void Lowerer::record_hir_vhdl_string_slice_bounds(
    const semantic::ExpressionId slice, const RegisterId left,
    const bool descending, const std::optional<RegisterId> descending_register)
{
    if (hir_vhdl_declarations_initializing_ == 0U) {
        return;
    }
    HirVhdlStringFormalBounds kept;
    kept.left = allocate_register(32U, frontend::ValueDomain::Integer);
    kept.descending = allocate_register(1U, frontend::ValueDomain::Bit2);
    process_.operations.emplace_back(CopyRegister { kept.left,
        register_width(left) == 32U ? left : resize_register(left, 32U, true) });
    process_.operations.emplace_back(CopyRegister { kept.descending,
        descending_register
            ? *descending_register
            : load_integer(descending ? 1 : 0, 1U, frontend::ValueDomain::Bit2) });
    hir_vhdl_string_slice_bounds_.insert_or_assign(slice.value(),
        HirVhdlStringSliceBounds { kept, ++hir_vhdl_string_slice_serial_ });
}

std::optional<VhdlShaped> Lowerer::lower_hir_vhdl_shaped_slice(
    const HirVhdlShapedSlice& slice, const VhdlShapedOperation operation)
{
    VhdlShaped result;
    result.operation = operation;
    result.target = slice.local->container;
    result.source = slice.local->container;
    if (slice.range) {
        const auto selector = specialized_hir_unit_->find_expression(*slice.range);
        if (!selector || selector->vhdl == nullptr
            || selector->vhdl->operands.empty()) {
            return std::nullopt;
        }
        const bool reverse = selector->vhdl->predefined_attribute
            == semantic::vhdl::PredefinedAttribute::reverse_range;
        if (const auto attribute
            = hir_vhdl_attribute_profile(*slice.range, hir_process_scope_);
            attribute && attribute->discrete_range) {
            // A static range: its bounds and direction (the attribute's
            // profile already gives 'REVERSE_RANGE's reversed).
            result.operands.push_back(load_integer(
                attribute->discrete_range->left, 32U,
                frontend::ValueDomain::Integer));
            result.operands.push_back(load_integer(
                attribute->discrete_range->right, 32U,
                frontend::ValueDomain::Integer));
            result.directions.push_back(
                attribute->discrete_range->descending ? 1U : 0U);
            if (slice.expression) {
                record_hir_vhdl_string_slice_bounds(*slice.expression,
                    result.operands[0], attribute->discrete_range->descending,
                    std::nullopt);
            }
            return result;
        }
        // r's range now (16.2.3): 'LEFT to|downto 'RIGHT, or for
        // 'REVERSE_RANGE 'RIGHT to|downto 'LEFT in the other direction.
        const auto* range_local
            = hir_vhdl_shaped_slice_prefix(selector->vhdl->operands.front());
        std::uint32_t dimension { };
        if (selector->vhdl->operands.size() != 1U || range_local == nullptr
            || range_local->profile.constraints.size() != 1U) {
            const auto use = hir_vhdl_shaped_attribute_range(*selector->vhdl);
            if (!use) {
                return std::nullopt;
            }
            range_local = use->local;
            dimension = use->dimension;
        }
        const auto bound = bind_hir_vhdl_shaped(
            *range_local, hir_source_span(selector->vhdl->source));
        if (!bound) {
            return std::nullopt;
        }
        const auto integer_width = static_cast<std::uint32_t>(
            frontend::vhdl_predefined_integer_storage_width(
                vhdl_integer_standard()));
        const auto query = [&](const VhdlShapedAttribute attribute,
                               const std::uint32_t width,
                               const frontend::ValueDomain domain) {
            const auto destination = allocate_register(width, domain);
            process_.operations.emplace_back(VhdlShaped {
                VhdlShapedOperation::query, { }, bound->local.container,
                destination, { }, { }, { }, dimension, attribute, width, { } });
            return destination;
        };
        const auto left = query(VhdlShapedAttribute::left, integer_width,
            frontend::ValueDomain::Integer);
        const auto right = query(VhdlShapedAttribute::right, integer_width,
            frontend::ValueDomain::Integer);
        const auto ascending = query(VhdlShapedAttribute::ascending, 1U,
            frontend::ValueDomain::Boolean);
        // Descending: not ascending; a reversed range is descending when r
        // ascends.
        auto descending = ascending;
        if (!reverse) {
            descending = allocate_register(1U, frontend::ValueDomain::Boolean);
            process_.operations.emplace_back(Binary { BinaryOperator::bit_xor,
                descending, ascending,
                load_integer(1, 1U, frontend::ValueDomain::Boolean) });
        }
        result.operands = { reverse ? right : left, reverse ? left : right,
            descending };
        result.directions.push_back(0U);
        if (slice.expression) {
            record_hir_vhdl_string_slice_bounds(
                *slice.expression, result.operands[0], false, descending);
        }
        return result;
    }
    for (const auto bound : { slice.first, slice.last }) {
        const auto lowered = lower_hir_expression(bound,
            hir_expression_width(bound, hir_process_scope_).value_or(32U));
        if (!lowered) {
            return std::nullopt;
        }
        result.operands.push_back(hir_vhdl_shaped_position(bound, *lowered));
    }
    result.directions.push_back(slice.descending ? 1U : 0U);
    // The bounds as evaluated here, once (an impure function in a bound runs
    // once), for a constant the slice initializes (6.4.2.2; audit r29 G1/G2).
    if (slice.expression) {
        record_hir_vhdl_string_slice_bounds(*slice.expression,
            result.operands[0], slice.descending, std::nullopt);
    }
    return result;
}

std::optional<ContainerRegisterId>
Lowerer::lower_hir_vhdl_shaped_slice_aggregate(const VhdlShaped& slice,
    const HirVhdlShapedProfile& profile, const semantic::ExpressionId value_id)
{
    const auto value = specialized_hir_unit_->find_expression(value_id);
    if (!value || value->vhdl == nullptr
        || value->vhdl->kind != semantic::vhdl::ExpressionKind::aggregate
        || hir_vhdl_shaped_sized_value(value_id)) {
        return std::nullopt;
    }
    const auto container = allocate_container_register(profile.type);
    emplace_hir_vhdl_shaped_slice(VhdlShaped {
        VhdlShapedOperation::create,
        container,
        { },
        load_hir_vhdl_shaped_element_default(profile),
        slice.operands,
        slice.directions,
        profile.type,
        0U,
        VhdlShapedAttribute::length,
        0U,
        { },
    });
    if (!lower_hir_vhdl_shaped_whole_assignment(container, profile, value_id)) {
        return std::nullopt;
    }
    return container;
}

void Lowerer::emplace_hir_vhdl_shaped_slice(VhdlShaped operation)
{
    if (operation.operands.size() != 3U) {
        process_.operations.emplace_back(std::move(operation));
        return;
    }
    // The direction is the activation's: the downto slice when the
    // descending register is set, else the to slice (8.5; the runtime
    // checks either against the prefix's index range).
    const auto descending = operation.operands[2];
    operation.operands.pop_back();
    auto down = operation;
    down.directions = { 1U };
    operation.directions = { 0U };
    const auto branch = static_cast<InstructionIndex>(process_.operations.size());
    process_.operations.emplace_back(Branch {
        descending, 0U, 0U, UnknownBranchPolicy::when_false });
    const auto down_at = static_cast<InstructionIndex>(process_.operations.size());
    process_.operations.emplace_back(std::move(down));
    const auto jump = static_cast<InstructionIndex>(process_.operations.size());
    process_.operations.emplace_back(Jump { 0U });
    const auto up_at = static_cast<InstructionIndex>(process_.operations.size());
    process_.operations.emplace_back(std::move(operation));
    const auto end = static_cast<InstructionIndex>(process_.operations.size());
    process_.operations[branch] = Branch {
        descending, down_at, up_at, UnknownBranchPolicy::when_false };
    process_.operations[jump] = Jump { end };
}

std::optional<std::size_t> Lowerer::hir_vhdl_shaped_width(
    const semantic::ExpressionId expression_id) const
{
    // An attribute of a call whose result has the bounds of the value its
    // function returns (4.2.1): an index value of STRING's or the array's
    // index subtype, or a BOOLEAN for 'ASCENDING (16.2.3). Such a call does
    // not by itself give the process a shaped object.
    if (const auto use = specialized_hir_unit_ != nullptr
            ? call_result_attribute(*specialized_hir_unit_, expression_id)
            : std::nullopt;
        use && (!use->dimension || hir_constant_integer(*use->dimension) == 1)
        && hir_vhdl_shaped_call_profile(use->call)) {
        if (const auto bound = use->attribute != VhdlShapedAttribute::ascending
                    && use->attribute != VhdlShapedAttribute::length
                ? hir_vhdl_call_result_enumeration_bound(use->call, 0U)
                : std::nullopt) {
            return bound->second;
        }
        return use->attribute == VhdlShapedAttribute::ascending
            ? 1U
            : static_cast<std::size_t>(
                  frontend::vhdl_predefined_integer_storage_width(
                      vhdl_integer_standard()));
    }
    // An element of such a call's result (8.4).
    if (const auto call = specialized_hir_unit_ != nullptr
            ? call_result_index(*specialized_hir_unit_, expression_id)
            : std::nullopt) {
        if (const auto profile = hir_vhdl_shaped_call_profile(*call)) {
            return profile->element_width;
        }
    }
    if (!hir_vhdl_shaped_active()) {
        return std::nullopt;
    }
    if (const auto access = hir_vhdl_shaped_access(expression_id)) {
        return access->leaf ? access->local->profile.leaf_width
                            : access->local->profile.element_width;
    }
    if (const auto path = hir_vhdl_shaped_record_path(expression_id);
        path && path->member != nullptr && !path->member->shaped) {
        return path->member->width;
    }
    if (const auto comparison = specialized_hir_unit_->find_expression(
            expression_id);
        comparison && comparison->vhdl != nullptr
        && comparison->vhdl->kind == semantic::vhdl::ExpressionKind::binary
        && comparison->vhdl->operands.size() == 2U
        && hir_vhdl_predefined_equality(*comparison->vhdl)
        && (hir_vhdl_shaped_value_profile(comparison->vhdl->operands[0])
            || hir_vhdl_shaped_value_profile(comparison->vhdl->operands[1]))) {
        return 1U;
    }
    if (const auto use = hir_vhdl_shaped_attribute(expression_id)) {
        if (const auto bound = hir_vhdl_shaped_enumeration_bound(expression_id, *use)) {
            return bound->second;
        }
        return use->attribute == VhdlShapedAttribute::ascending
            ? 1U
            : static_cast<std::size_t>(
                  frontend::vhdl_predefined_integer_storage_width(
                      vhdl_integer_standard()));
    }
    // A slice whose bounds fold, or differ by a constant (8.5).
    if (const auto slice = hir_vhdl_shaped_slice(expression_id);
        slice && !slice->range) {
        const auto first = hir_constant_integer(slice->first);
        const auto last = hir_constant_integer(slice->last);
        std::optional<std::size_t> length;
        if (first && last) {
            const auto low = slice->descending ? *last : *first;
            const auto high = slice->descending ? *first : *last;
            length = high < low ? 0U
                                : static_cast<std::size_t>(high - low) + 1U;
        } else {
            length = hir_vhdl_symbolic_slice_length(expression_id);
        }
        if (length && *length != 0U) {
            return *length * slice->local->profile.element_width;
        }
    }
    return std::nullopt;
}

std::optional<frontend::ValueDomain> Lowerer::hir_vhdl_shaped_domain(
    const semantic::ExpressionId expression_id) const
{
    // An attribute of a call whose result is shaped (4.2.1, 16.2.3).
    if (const auto use = specialized_hir_unit_ != nullptr
            ? call_result_attribute(*specialized_hir_unit_, expression_id)
            : std::nullopt;
        use && (!use->dimension || hir_constant_integer(*use->dimension) == 1)
        && hir_vhdl_shaped_call_profile(use->call)) {
        if (const auto bound = use->attribute != VhdlShapedAttribute::ascending
                    && use->attribute != VhdlShapedAttribute::length
                ? hir_vhdl_call_result_enumeration_bound(use->call, 0U)
                : std::nullopt) {
            return bound->first;
        }
        return use->attribute == VhdlShapedAttribute::ascending
            ? frontend::ValueDomain::Boolean
            : frontend::ValueDomain::Integer;
    }
    if (const auto call = specialized_hir_unit_ != nullptr
            ? call_result_index(*specialized_hir_unit_, expression_id)
            : std::nullopt) {
        if (const auto profile = hir_vhdl_shaped_call_profile(*call)) {
            return shaped_scalar_domain(profile->element_domain);
        }
    }
    if (!hir_vhdl_shaped_active()) {
        return std::nullopt;
    }
    if (const auto access = hir_vhdl_shaped_access(expression_id)) {
        return shaped_scalar_domain(access->leaf
                ? access->local->profile.leaf_domain
                : access->local->profile.element_domain);
    }
    if (const auto path = hir_vhdl_shaped_record_path(expression_id);
        path && path->member != nullptr && !path->member->shaped) {
        return path->member->domain;
    }
    if (const auto use = hir_vhdl_shaped_attribute(expression_id)) {
        if (const auto bound = hir_vhdl_shaped_enumeration_bound(expression_id, *use)) {
            return bound->first;
        }
        return use->attribute == VhdlShapedAttribute::ascending
            ? frontend::ValueDomain::Boolean
            : frontend::ValueDomain::Integer;
    }
    if (const auto slice = hir_vhdl_shaped_slice(expression_id)) {
        return slice->local->profile.element_domain;
    }
    if (const auto comparison = specialized_hir_unit_->find_expression(
            expression_id);
        comparison && comparison->vhdl != nullptr
        && comparison->vhdl->kind == semantic::vhdl::ExpressionKind::binary
        && comparison->vhdl->operands.size() == 2U
        && hir_vhdl_predefined_equality(*comparison->vhdl)
        && (hir_vhdl_shaped_value_profile(comparison->vhdl->operands[0])
            || hir_vhdl_shaped_value_profile(comparison->vhdl->operands[1]))) {
        return frontend::ValueDomain::Boolean;
    }
    return std::nullopt;
}

std::optional<std::optional<RegisterId>>
Lowerer::lower_hir_vhdl_shaped_expression(
    const semantic::ExpressionId expression_id,
    const std::size_t expected_width)
{
    if (!hir_vhdl_shaped_active()
        && !hir_vhdl_shaped_conversion(expression_id)
        && !hir_vhdl_shaped_runtime_value(expression_id)) {
        return std::nullopt;
    }
    const auto span = [&] {
        const auto expression = specialized_hir_unit_->find_expression(
            expression_id);
        return expression && expression->vhdl != nullptr
            ? hir_source_span(expression->vhdl->source)
            : frontend::SourceSpan { };
    };
    // A NUMERIC_STD or NUMERIC_BIT relation with an operand of run-time
    // length: its BOOLEAN value as the body computes it (16.8.5).
    if (const auto numeric = hir_vhdl_shaped_numeric(expression_id);
        numeric && numeric->relation) {
        RegisterId value { };
        if (!lower_hir_vhdl_shaped_numeric(
                expression_id, *numeric, span(), &value)) {
            return std::optional<RegisterId> { };
        }
        return std::optional { expected_width > 1U
                ? resize_register(value, expected_width, false)
                : value };
    }
    // Array equality with a value of run-time length: equal lengths and
    // elements (9.2.3).
    if (const auto comparison = specialized_hir_unit_->find_expression(
            expression_id);
        comparison && comparison->vhdl != nullptr
        && comparison->vhdl->kind == semantic::vhdl::ExpressionKind::binary
        && comparison->vhdl->operands.size() == 2U
        && hir_vhdl_predefined_equality(*comparison->vhdl)) {
        const auto& operands = comparison->vhdl->operands;
        // Two STRING values held as text, or a slice of one (`s(r'RANGE)`,
        // 8.5), compare as their texts (9.2.3; lower_hir_expression).
        // (Not a non-STRING slice whose range only run time gives against
        // a value of static length: BIT_VECTOR constants also count as
        // text there, whose lowering has no slice by a function result's
        // 'RANGE; audit r38 N6.)
        if (hir_vhdl_string_comparison_operands(operands[0], operands[1])
            && !hir_vhdl_shaped_dynamic_slice_relation_operand(operands[0], operands[1])
            && !hir_vhdl_shaped_dynamic_slice_relation_operand(operands[1], operands[0])) {
            return std::nullopt;
        }
        const bool lhs_shaped = hir_vhdl_shaped_relation_profile(operands[0]).has_value();
        const bool rhs_shaped = hir_vhdl_shaped_relation_profile(operands[1]).has_value();
        // Two slices whose ranges only run time gives, of objects of static
        // length (`v(x'RANGE) = w(y'RANGE)`, 8.5): each its own index range
        // and elements, equal when their lengths and elements are (9.2.3;
        // KF-1217-80: both were sized by a guessed width, a false length
        // error).
        if (!lhs_shaped && !rhs_shaped
            && hir_vhdl_shaped_dynamic_slice(operands[0], true)
            && hir_vhdl_shaped_dynamic_slice(operands[1], true)) {
            const auto lhs = lower_hir_vhdl_shaped_dynamic_slice(operands[0], span());
            const auto rhs = lhs
                ? lower_hir_vhdl_shaped_dynamic_slice(operands[1], span())
                : std::nullopt;
            if (!lhs || !rhs) {
                return std::optional<RegisterId> { };
            }
            const auto equal = allocate_register(1U, frontend::ValueDomain::Boolean);
            process_.operations.emplace_back(VhdlShaped {
                VhdlShapedOperation::equal,
                *rhs,
                *lhs,
                equal,
                { },
                { },
                { },
                0U,
                VhdlShapedAttribute::length,
                1U,
                { },
            });
            if (semantic::vhdl::applied_operator(*comparison->vhdl).operation
                == semantic::vhdl::PredefinedOperation::eq) {
                return std::optional { equal };
            }
            const auto different = allocate_register(
                1U, frontend::ValueDomain::Boolean);
            process_.operations.emplace_back(UnaryNot { different, equal });
            return std::optional { different };
        }
        // A slice whose range only run time gives and a value of static,
        // nonzero length (`w8(x'RANGE) = v8(2 to 4)`, 8.5): unequal when
        // their lengths are, with no error (9.2.3; audit r37 O3: lowered at
        // the other's length, a false length error).
        for (std::size_t index { }; !lhs_shaped && !rhs_shaped && index < 2U; ++index) {
            const auto slice = hir_vhdl_shaped_dynamic_slice_relation_operand(
                operands[index], operands[1U - index]);
            if (!slice) {
                continue;
            }
            // The operands in order (9.2.3 evaluates both).
            std::optional<ContainerRegisterId> sliced;
            std::optional<RegisterId> packed;
            if (index == 0U) {
                sliced = lower_hir_vhdl_shaped_dynamic_slice(operands[0], span());
                packed = sliced ? lower_hir_vhdl_shaped_value(operands[1], *slice, std::nullopt)
                                : std::nullopt;
            } else {
                packed = lower_hir_vhdl_shaped_value(operands[0], *slice, std::nullopt);
                sliced = packed ? lower_hir_vhdl_shaped_dynamic_slice(operands[1], span())
                                : std::nullopt;
            }
            if (!sliced || !packed) {
                return std::optional<RegisterId> { };
            }
            const auto equal = allocate_register(1U, frontend::ValueDomain::Boolean);
            VhdlShaped operation {
                VhdlShapedOperation::equal_packed,
                { },
                *sliced,
                equal,
                { },
                { },
                { },
                0U,
                VhdlShapedAttribute::length,
                1U,
                { },
            };
            operation.operands.push_back(*packed);
            process_.operations.emplace_back(std::move(operation));
            if (semantic::vhdl::applied_operator(*comparison->vhdl).operation
                == semantic::vhdl::PredefinedOperation::eq) {
                return std::optional { equal };
            }
            const auto different = allocate_register(
                1U, frontend::ValueDomain::Boolean);
            process_.operations.emplace_back(UnaryNot { different, equal });
            return std::optional { different };
        }
        // A slice of a function's result whose range only run time gives
        // and a value of static, nonzero length (`mk(3, 10)(k to m) = c2`):
        // unequal when their lengths are, with no error (9.2.3; audit r38
        // N8: lowered at the other's length, a false length error).
        for (std::size_t index { }; index < 2U; ++index) {
            const auto slice = operands[index];
            const auto other = operands[1U - index];
            const auto profile = hir_expression_width(slice, hir_process_scope_)
                ? std::nullopt
                : hir_vhdl_shaped_call_result_slice(slice);
            if (!profile || profile->constraints.size() != 1U
                || !profile->members.empty() || profile->element_width == 0U
                || profile->element_domain == frontend::ValueDomain::String
                || hir_vhdl_shaped_value_profile(other)
                || hir_vhdl_shaped_dynamic_slice(other, true)) {
                continue;
            }
            const auto other_width = hir_expression_width(other, hir_process_scope_);
            if (!other_width || *other_width % profile->element_width != 0U) {
                continue;
            }
            // A null array of static length (`c(3 to 2)`): equal when the
            // slice is null too (9.2.3; audit r39 N7: not lowered).
            if (*other_width == 0U) {
                const auto sliced = lower_hir_vhdl_shaped_materialize(*profile, slice, span());
                if (!sliced) {
                    return std::optional<RegisterId> { };
                }
                const auto length = allocate_register(64U, frontend::ValueDomain::Integer);
                process_.operations.emplace_back(VhdlShaped {
                    VhdlShapedOperation::query, { }, *sliced, length, { }, { }, { }, 0U,
                    VhdlShapedAttribute::length, 64U, { } });
                const auto equal = allocate_register(1U, frontend::ValueDomain::Boolean);
                process_.operations.emplace_back(Binary { BinaryOperator::equal, equal,
                    length, load_integer(0, 64U, frontend::ValueDomain::Integer) });
                if (semantic::vhdl::applied_operator(*comparison->vhdl).operation
                    == semantic::vhdl::PredefinedOperation::eq) {
                    return std::optional { equal };
                }
                const auto different = allocate_register(
                    1U, frontend::ValueDomain::Boolean);
                process_.operations.emplace_back(UnaryNot { different, equal });
                return std::optional { different };
            }
            // The operands in order (9.2.3 evaluates both).
            std::optional<ContainerRegisterId> sliced;
            std::optional<RegisterId> packed;
            if (index == 0U) {
                sliced = lower_hir_vhdl_shaped_materialize(*profile, slice, span());
                packed = sliced ? lower_hir_vhdl_shaped_value(other, *profile, std::nullopt)
                                : std::nullopt;
            } else {
                packed = lower_hir_vhdl_shaped_value(other, *profile, std::nullopt);
                sliced = packed ? lower_hir_vhdl_shaped_materialize(*profile, slice, span())
                                : std::nullopt;
            }
            if (!sliced || !packed) {
                return std::optional<RegisterId> { };
            }
            const auto equal = allocate_register(1U, frontend::ValueDomain::Boolean);
            VhdlShaped operation {
                VhdlShapedOperation::equal_packed,
                { },
                *sliced,
                equal,
                { },
                { },
                { },
                0U,
                VhdlShapedAttribute::length,
                1U,
                { },
            };
            operation.operands.push_back(*packed);
            process_.operations.emplace_back(std::move(operation));
            if (semantic::vhdl::applied_operator(*comparison->vhdl).operation
                == semantic::vhdl::PredefinedOperation::eq) {
                return std::optional { equal };
            }
            const auto different = allocate_register(
                1U, frontend::ValueDomain::Boolean);
            process_.operations.emplace_back(UnaryNot { different, equal });
            return std::optional { different };
        }
        if (lhs_shaped || rhs_shaped) {
            const auto shaped = lhs_shaped ? operands[0] : operands[1];
            const auto other = lhs_shaped ? operands[1] : operands[0];
            // A STRING whose length only its value gives, held as text: the
            // two STRING values are compared as their texts (9.2.3).
            if (!(lhs_shaped && rhs_shaped)
                && hir_vhdl_shaped_relation_profile(shaped)->element_domain
                    == frontend::ValueDomain::String
                && !hir_vhdl_shaped_sized_value(other)) {
                return std::nullopt;
            }
            const auto lhs = lower_hir_vhdl_shaped_container(shaped, span());
            if (!lhs) {
                return std::optional<RegisterId> { };
            }
            const auto equal = allocate_register(1U, frontend::ValueDomain::Boolean);
            VhdlShaped operation {
                VhdlShapedOperation::equal,
                { },
                lhs->first,
                equal,
                { },
                { },
                { },
                0U,
                VhdlShapedAttribute::length,
                1U,
                { },
            };
            if (lhs_shaped && rhs_shaped) {
                const auto rhs = lower_hir_vhdl_shaped_container(other, span());
                if (!rhs) {
                    return std::optional<RegisterId> { };
                }
                operation.target = rhs->first;
            } else if (hir_vhdl_shaped_range_aggregate(other)) {
                // `(a to b => e)` of the other operand's type (9.2.3,
                // 9.3.3.3): its own index range, known when it is evaluated.
                const auto rhs
                    = lower_hir_vhdl_shaped_range_aggregate(other, lhs->second);
                if (!rhs) {
                    return std::optional<RegisterId> { };
                }
                operation.target = *rhs;
            } else if (hir_vhdl_shaped_dynamic_slice(other, true)) {
                // A slice with run-time bounds of an object of static
                // length (8.5): its own index range and elements.
                const auto rhs = lower_hir_vhdl_shaped_dynamic_slice(other, span());
                if (!rhs) {
                    return std::optional<RegisterId> { };
                }
                operation.target = *rhs;
            } else {
                const auto packed = lower_hir_vhdl_shaped_value(
                    other, lhs->second, std::nullopt);
                if (!packed) {
                    return std::optional<RegisterId> { };
                }
                operation.operation = VhdlShapedOperation::equal_packed;
                operation.operands.push_back(*packed);
            }
            process_.operations.emplace_back(std::move(operation));
            if (semantic::vhdl::applied_operator(*comparison->vhdl).operation
                == semantic::vhdl::PredefinedOperation::eq) {
                return std::optional { equal };
            }
            const auto different = allocate_register(
                1U, frontend::ValueDomain::Boolean);
            process_.operations.emplace_back(UnaryNot { different, equal });
            return std::optional { different };
        }
    }
    // Array ordering with a value of run-time length: lexicographic from
    // the left element, a proper prefix less than the longer array (IEEE
    // 1076-2008 9.2.3), the elements compared in turn at run time.
    if (const auto comparison = specialized_hir_unit_->find_expression(
            expression_id);
        comparison && comparison->vhdl != nullptr
        && comparison->vhdl->kind == semantic::vhdl::ExpressionKind::binary
        && comparison->vhdl->operands.size() == 2U
        // The predefined ordering typing stored (9.2.3), never a user's or
        // a package's overload.
        && [&] {
               using Operation = semantic::vhdl::PredefinedOperation;
               const auto operation
                   = predefined_array_operation(*comparison->vhdl);
               return operation == Operation::lt || operation == Operation::le
                   || operation == Operation::gt || operation == Operation::ge;
           }()
        && !hir_vhdl_native_callee(expression_id)) {
        if (const auto ordered = lower_hir_vhdl_shaped_ordering(
                *comparison->vhdl, span())) {
            return *ordered;
        }
    }
    // A static element, or a whole record, of a designated record.
    if (const auto path = hir_vhdl_shaped_record_path(expression_id);
        path && (!path->shaped || !path->shaped->members.empty())) {
        return std::optional { lower_hir_vhdl_shaped_record_read(
            expression_id, *path, expected_width, span()) };
    }
    if (auto access = hir_vhdl_shaped_access(expression_id)) {
        const auto bound = bind_hir_vhdl_shaped(*access->local, span());
        if (!bound) {
            return std::optional<RegisterId> { };
        }
        access->local = &bound->local;
        const auto& profile = access->local->profile;
        const auto width = access->leaf ? profile.leaf_width
                                        : profile.element_width;
        const auto domain = access->leaf ? profile.leaf_domain
                                         : profile.element_domain;
        const auto signed_value = access->leaf ? profile.leaf_signed
                                               : profile.element_signed;
        auto operation = lower_hir_vhdl_shaped_access(
            *access, VhdlShapedOperation::element_read);
        if (!operation) {
            return std::optional<RegisterId> { };
        }
        // A STRING's element is read as the CHARACTER scalar it is.
        const auto destination = allocate_register(
            width, shaped_scalar_domain(domain));
        operation->value = destination;
        operation->width = static_cast<std::uint32_t>(width);
        process_.operations.emplace_back(std::move(*operation));
        return std::optional { expected_width != 0U && expected_width != width
                ? resize_register(destination, expected_width, signed_value)
                : destination };
    }
    if (const auto use = hir_vhdl_shaped_attribute(expression_id)) {
        const auto bound = bind_hir_vhdl_shaped(*use->local, span());
        if (!bound) {
            return std::optional<RegisterId> { };
        }
        const bool boolean = use->attribute == VhdlShapedAttribute::ascending;
        // A bound of an enumeration index is a value of the index type, of
        // its width (16.2.3; audit r47 A1: `bit'image(w'left)` printed 32
        // digits): its position queried, then narrowed.
        if (const auto enumeration = hir_vhdl_shaped_enumeration_bound(expression_id, *use)) {
            const auto position = allocate_register(64U, frontend::ValueDomain::Integer);
            process_.operations.emplace_back(VhdlShaped {
                VhdlShapedOperation::query,
                { },
                bound->local.container,
                position,
                { },
                { },
                { },
                use->dimension,
                use->attribute,
                64U,
                { },
            });
            const auto value = allocate_register(enumeration->second, enumeration->first);
            process_.operations.emplace_back(CopyRegister { value,
                resize_register(position, enumeration->second, false) });
            return std::optional { expected_width != 0U && expected_width != enumeration->second
                    ? resize_register(value, expected_width, false)
                    : value };
        }
        const auto width = boolean ? 1U
            : expected_width != 0U ? expected_width
            : static_cast<std::size_t>(
                  frontend::vhdl_predefined_integer_storage_width(
                      vhdl_integer_standard()));
        const auto destination = allocate_register(width,
            boolean ? frontend::ValueDomain::Boolean
                    : frontend::ValueDomain::Integer);
        process_.operations.emplace_back(VhdlShaped {
            VhdlShapedOperation::query,
            { },
            bound->local.container,
            destination,
            { },
            { },
            { },
            use->dimension,
            use->attribute,
            static_cast<std::uint32_t>(width),
            { },
        });
        return std::optional { destination };
    }
    // A slice of a one-dimensional object in a context of known length
    // (8.5).
    if (auto slice = hir_vhdl_shaped_slice(expression_id);
        slice && expected_width != 0U) {
        const auto bound = bind_hir_vhdl_shaped(*slice->local, span());
        if (!bound) {
            return std::optional<RegisterId> { };
        }
        slice->local = &bound->local;
        auto operation = lower_hir_vhdl_shaped_slice(
            *slice, VhdlShapedOperation::slice_read);
        if (!operation) {
            return std::optional<RegisterId> { };
        }
        const auto destination = allocate_register(
            expected_width, slice->local->profile.element_domain);
        operation->value = destination;
        operation->width = static_cast<std::uint32_t>(expected_width);
        emplace_hir_vhdl_shaped_slice(std::move(*operation));
        return std::optional { destination };
    }
    // A slice of a function's result whose index range only its value
    // gives (`mkb(7, 2)(5 downto 3)`, 4.2.1): the call evaluated, then the
    // slice read with its bounds checked against that range (8.5; audit r36
    // O3: checked against 0 to the result's length - 1, a false error).
    if (const auto profile = expected_width != 0U
                ? hir_vhdl_shaped_call_result_slice(expression_id)
                : std::nullopt) {
        const auto sliced = specialized_hir_unit_->find_expression(expression_id);
        HirVhdlShapedLocal element;
        element.profile = *profile;
        const auto container = lower_hir_vhdl_shaped_call(
            sliced->vhdl->operands[0], *profile);
        if (!container) {
            return std::optional<RegisterId> { };
        }
        element.container = *container;
        HirVhdlShapedSlice slice { &element, sliced->vhdl->operands[1],
            sliced->vhdl->operands[2],
            sliced->vhdl->range_direction
                == semantic::vhdl::WrittenRangeDirection::downto,
            std::nullopt, std::nullopt };
        auto operation = lower_hir_vhdl_shaped_slice(
            slice, VhdlShapedOperation::slice_read);
        if (!operation) {
            return std::optional<RegisterId> { };
        }
        const auto destination = allocate_register(
            expected_width, element.profile.element_domain);
        operation->value = destination;
        operation->width = static_cast<std::uint32_t>(expected_width);
        emplace_hir_vhdl_shaped_slice(std::move(*operation));
        return std::optional { destination };
    }
    // A slice of a row of an array of unconstrained arrays (`v(i)(7 downto
    // 0)`, UVVM's `data_array(i)(7 downto 0)`, 8.4, 8.5) in a context of
    // known length: the row read into a value of its own ranges, then
    // sliced.
    if (const auto sliced = expected_width != 0U
                ? specialized_hir_unit_->find_expression(expression_id)
                : std::nullopt;
        sliced && sliced->vhdl != nullptr
        && sliced->vhdl->kind == semantic::vhdl::ExpressionKind::slice
        && sliced->vhdl->operands.size() == 3U
        && sliced->vhdl->range_direction
            != semantic::vhdl::WrittenRangeDirection::none) {
        if (auto row = hir_vhdl_shaped_row(sliced->vhdl->operands[0])) {
            const auto bound = bind_hir_vhdl_shaped(*row->local, span());
            if (!bound) {
                return std::optional<RegisterId> { };
            }
            row->local = &bound->local;
            auto read = lower_hir_vhdl_shaped_access(
                *row, VhdlShapedOperation::element_read);
            if (!read) {
                return std::optional<RegisterId> { };
            }
            HirVhdlShapedLocal element;
            element.profile = hir_vhdl_shaped_row_profile(
                bound->local.profile);
            element.container = allocate_container_register(
                element.profile.type);
            read->target = element.container;
            process_.operations.emplace_back(std::move(*read));
            HirVhdlShapedSlice slice { &element, sliced->vhdl->operands[1],
                sliced->vhdl->operands[2],
                sliced->vhdl->range_direction
                    == semantic::vhdl::WrittenRangeDirection::downto,
                std::nullopt, std::nullopt };
            auto operation = lower_hir_vhdl_shaped_slice(
                slice, VhdlShapedOperation::slice_read);
            if (!operation) {
                return std::optional<RegisterId> { };
            }
            const auto destination = allocate_register(
                expected_width, element.profile.element_domain);
            operation->value = destination;
            operation->width = static_cast<std::uint32_t>(expected_width);
            emplace_hir_vhdl_shaped_slice(std::move(*operation));
            return std::optional { destination };
        }
    }
    // A concatenation with a shaped operand in a context of known length.
    if (expected_width != 0U && hir_vhdl_shaped_name(expression_id) == nullptr
        && hir_vhdl_shaped_value_profile(expression_id)) {
        const auto value = lower_hir_vhdl_shaped_container(expression_id, span());
        if (!value) {
            return std::optional<RegisterId> { };
        }
        const auto destination = allocate_register(
            expected_width, value->second.element_domain);
        process_.operations.emplace_back(VhdlShaped {
            VhdlShapedOperation::to_packed,
            { },
            value->first,
            destination,
            { },
            { },
            { },
            0U,
            VhdlShapedAttribute::length,
            static_cast<std::uint32_t>(expected_width),
            { },
        });
        return std::optional { destination };
    }
    // The whole object, or an alias of all of it, in a context of known
    // length (14.7.3.4; its elements by position, 6.6.2).
    if (const auto* local = hir_vhdl_shaped_name(expression_id)
            ? hir_vhdl_shaped_name(expression_id)
            : hir_vhdl_shaped_whole_alias(expression_id);
        local != nullptr && expected_width != 0U) {
        const auto bound = bind_hir_vhdl_shaped(*local, span());
        if (!bound) {
            return std::optional<RegisterId> { };
        }
        // A record's value is held as a packed object of its type is: in
        // its type's representation, Logic9 for an unresolved composite
        // (hir_runtime_binding); an array's in its elements'.
        auto domain = local->profile.element_domain;
        if (!local->profile.members.empty()) {
            const auto effective
                = hir_effective_vhdl_subtype(local->profile.subtype);
            domain = effective ? vhdl_value_domain(effective->domain)
                               : frontend::ValueDomain::Unknown;
            if (domain == frontend::ValueDomain::Unknown) {
                domain = frontend::ValueDomain::Logic9;
            }
        }
        const auto destination = allocate_register(expected_width, domain);
        process_.operations.emplace_back(VhdlShaped {
            VhdlShapedOperation::to_packed,
            { },
            bound->local.container,
            destination,
            { },
            { },
            { },
            0U,
            VhdlShapedAttribute::length,
            static_cast<std::uint32_t>(expected_width),
            { },
        });
        return std::optional { destination };
    }
    return std::nullopt;
}

bool Lowerer::lower_hir_vhdl_shaped_whole_assignment(
    const ContainerRegisterId target,
    const HirVhdlShapedProfile& profile,
    const semantic::ExpressionId value_id)
{
    const auto value = specialized_hir_unit_->find_expression(value_id);
    // A shaped record: element by element (10.6.2.1).
    if (!profile.members.empty()) {
        return lower_hir_vhdl_shaped_record_assign(target, profile, value_id,
            value && value->vhdl != nullptr
                ? hir_source_span(value->vhdl->source)
                : frontend::SourceSpan { });
    }
    // Another shaped object: the target keeps its bounds (10.6.2.1).
    if (const auto* source = hir_vhdl_shaped_name(value_id)) {
        const auto bound = bind_hir_vhdl_shaped(*source,
            value && value->vhdl != nullptr
                ? hir_source_span(value->vhdl->source)
                : frontend::SourceSpan { });
        if (!bound) {
            return false;
        }
        if (const auto& from = bound->local.profile;
            hir_vhdl_shaped_packed_rows(from, profile)) {
            lower_hir_vhdl_shaped_packed_rows_copy(target,
                bound->local.container, bound->local.container, profile,
                value && value->vhdl != nullptr
                    ? hir_source_span(value->vhdl->source)
                    : frontend::SourceSpan { });
            return true;
        } else if (hir_vhdl_shaped_packed_rows(profile, from)) {
            lower_hir_vhdl_shaped_packed_rows_copy(target,
                bound->local.container, target, from,
                value && value->vhdl != nullptr
                    ? hir_source_span(value->vhdl->source)
                    : frontend::SourceSpan { });
            return true;
        }
        process_.operations.emplace_back(VhdlShaped {
            VhdlShapedOperation::assign,
            target,
            bound->local.container,
            { },
            { },
            { },
            { },
            0U,
            VhdlShapedAttribute::length,
            0U,
            { },
        });
        return true;
    }
    // A call whose result has the bounds of the value it returns (4.2.1):
    // the target keeps its bounds and takes the elements (10.6.2.1).
    if (const auto call = hir_vhdl_shaped_call_profile(value_id);
        call && call->type == profile.type) {
        const auto source = lower_hir_vhdl_shaped_call(value_id, *call);
        if (!source) {
            return false;
        }
        process_.operations.emplace_back(VhdlShaped {
            VhdlShapedOperation::assign,
            target,
            *source,
            { },
            { },
            { },
            { },
            0U,
            VhdlShapedAttribute::length,
            0U,
            { },
        });
        return true;
    }
    // A call whose result is an array of open rows.
    if (const auto call = hir_vhdl_shaped_call_profile(value_id, true);
        call && (call->type == profile.type
            || hir_vhdl_shaped_packed_rows(*call, profile))) {
        const auto source = lower_hir_vhdl_shaped_call(value_id, *call);
        if (!source) {
            return false;
        }
        if (call->type == profile.type) {
            process_.operations.emplace_back(VhdlShaped {
                VhdlShapedOperation::assign, target, *source, { }, { }, { },
                { }, 0U, VhdlShapedAttribute::length, 0U, { } });
        } else {
            lower_hir_vhdl_shaped_packed_rows_copy(target, *source, *source,
                profile, value && value->vhdl != nullptr
                    ? hir_source_span(value->vhdl->source)
                    : frontend::SourceSpan { });
        }
        return true;
    }
    // An aggregate of rows (`(others => a)`, `(0 => a, 1 => b)`).
    if (value && value->vhdl != nullptr
        && value->vhdl->kind == semantic::vhdl::ExpressionKind::aggregate) {
        if (const auto assigned = lower_hir_vhdl_shaped_rows_aggregate(
                target, profile, *value->vhdl)) {
            return *assigned;
        }
    }
    // `(others => e)` takes the target's bounds (9.3.3.3): the target is
    // refilled in its own shape.
    if (value && value->vhdl != nullptr
        && value->vhdl->kind == semantic::vhdl::ExpressionKind::aggregate
        && value->vhdl->associations.size() == 1U
        && value->vhdl->associations.front().choice_marker
            == support::ExpressionMarker::vhdl_others_choice) {
        auto element = lower_hir_expression(
            value->vhdl->associations.front().value, profile.element_width);
        if (!element) {
            return false;
        }
        if (register_width(*element) != profile.element_width) {
            element = resize_register(
                *element, profile.element_width, profile.element_signed);
        }
        process_.operations.emplace_back(VhdlShaped {
            VhdlShapedOperation::create,
            target,
            { },
            *element,
            { },
            { },
            profile.type,
            0U,
            VhdlShapedAttribute::length,
            0U,
            { },
        });
        return true;
    }
    // `(a to b => e)`: the aggregate has the choice's index range
    // (9.3.3.3), known when it is evaluated; assigned by position, its length
    // must be the target's (10.6.2.1).
    if (hir_vhdl_shaped_range_aggregate(value_id)
        && profile.constraints.size() == 1U && profile.outer_rank == 0U) {
        const auto source
            = lower_hir_vhdl_shaped_range_aggregate(value_id, profile);
        if (!source) {
            return false;
        }
        process_.operations.emplace_back(VhdlShaped {
            VhdlShapedOperation::assign, target, *source, { }, { }, { }, { },
            0U, VhdlShapedAttribute::length, 0U, { } });
        return true;
    }
    // `(c => e, ..., others => f)` or `(e, ..., others => f)`: the aggregate
    // has the target's index range (9.3.3.3); the target is refilled with f,
    // then each element a choice names, or a position counts from the
    // target's left bound, is written, its index checked against the
    // target's range when it is written.
    if (value && value->vhdl != nullptr
        && value->vhdl->kind == semantic::vhdl::ExpressionKind::aggregate
        && value->vhdl->associations.size() > 1U
        && value->vhdl->associations.back().choice_marker
            == support::ExpressionMarker::vhdl_others_choice
        && profile.constraints.size() == 1U && profile.outer_rank == 0U
        && hir_vhdl_shaped_choices_aggregate(*value->vhdl)) {
        using runtime::simir::BinaryOperator;
        const auto& associations = value->vhdl->associations;
        const auto element_value = [&](const semantic::ExpressionId id)
            -> std::optional<RegisterId> {
            auto element = lower_hir_expression(id, profile.element_width);
            if (element && register_width(*element) != profile.element_width) {
                element = resize_register(
                    *element, profile.element_width, profile.element_signed);
            }
            return element;
        };
        const auto filler = element_value(associations.back().value);
        if (!filler) {
            return false;
        }
        process_.operations.emplace_back(VhdlShaped {
            VhdlShapedOperation::create, target, { }, *filler, { }, { },
            profile.type, 0U, VhdlShapedAttribute::length, 0U, { } });
        const auto width = static_cast<std::size_t>(
            frontend::vhdl_predefined_integer_storage_width(
                vhdl_integer_standard()));
        const auto query = [&](const VhdlShapedAttribute attribute) {
            const auto destination
                = allocate_register(width, frontend::ValueDomain::Integer);
            process_.operations.emplace_back(VhdlShaped {
                VhdlShapedOperation::query, { }, target, destination, { },
                { }, { }, 0U, attribute, static_cast<std::uint32_t>(width),
                { } });
            return destination;
        };
        const auto write = [&](const RegisterId index,
                               const RegisterId element) {
            process_.operations.emplace_back(VhdlShaped {
                VhdlShapedOperation::element_write, target, target, element,
                { index }, { }, { }, 0U, VhdlShapedAttribute::length,
                static_cast<std::uint32_t>(profile.element_width), { } });
        };
        const bool positional = associations.front().positional();
        std::optional<RegisterId> left;
        std::optional<RegisterId> ascending;
        if (positional) {
            left = query(VhdlShapedAttribute::left);
            ascending = resize_register(
                query(VhdlShapedAttribute::ascending), 1U, false);
        }
        for (std::size_t position { }; position + 1U < associations.size();
            ++position) {
            const auto& association = associations[position];
            const auto element = element_value(association.value);
            if (!element) {
                return false;
            }
            if (positional) {
                const auto offset = load_integer(
                    static_cast<std::int64_t>(position), width,
                    frontend::ValueDomain::Integer);
                const auto up
                    = allocate_register(width, frontend::ValueDomain::Integer);
                process_.operations.emplace_back(Binary {
                    BinaryOperator::add_signed, up, *left, offset });
                const auto down
                    = allocate_register(width, frontend::ValueDomain::Integer);
                process_.operations.emplace_back(Binary {
                    BinaryOperator::subtract_signed, down, *left, offset });
                const auto index
                    = allocate_register(width, frontend::ValueDomain::Integer);
                process_.operations.emplace_back(
                    ConditionalSelect { index, *ascending, up, down });
                write(index, *element);
                continue;
            }
            for (const auto choice : association.choices) {
                const auto choice_width
                    = hir_expression_width(choice, hir_process_scope_);
                const auto lowered = choice_width
                    ? lower_hir_expression(choice, *choice_width)
                    : std::nullopt;
                if (!lowered) {
                    return false;
                }
                const bool signed_index = register_domain(*lowered)
                    == frontend::ValueDomain::Integer;
                auto index = resize_register(*lowered, width, signed_index);
                if (!signed_index) {
                    const auto converted = allocate_register(
                        width, frontend::ValueDomain::Integer);
                    process_.operations.emplace_back(
                        CopyRegister { converted, index });
                    index = converted;
                }
                write(index, *element);
            }
        }
        return true;
    }
    // `(X'RANGE => e)` or `(X'REVERSE_RANGE => e)`: the aggregate has X's
    // index range (9.3.3.3), known here only when X is read; assigned by
    // position, its length must be the target's (10.6.2.1), and the target
    // is refilled in its own shape.
    if (value && value->vhdl != nullptr
        && value->vhdl->kind == semantic::vhdl::ExpressionKind::aggregate
        && value->vhdl->associations.size() == 1U
        && value->vhdl->associations.front().choices.size() == 1U
        && value->vhdl->associations.front().choice_marker
            != support::ExpressionMarker::vhdl_others_choice
        && profile.constraints.size() == 1U && profile.outer_rank == 0U) {
        const auto& association = value->vhdl->associations.front();
        const auto choice
            = specialized_hir_unit_->find_expression(association.choices.front());
        const bool range_attribute = choice && choice->vhdl != nullptr
            // A dimension argument (`X'RANGE(2)`) is a second operand.
            && choice->vhdl->operands.size() == 1U
            && (choice->vhdl->predefined_attribute
                    == semantic::vhdl::PredefinedAttribute::range
                || choice->vhdl->predefined_attribute
                    == semantic::vhdl::PredefinedAttribute::reverse_range);
        const auto span = hir_source_span(value->vhdl->source);
        const auto query = [&](const ContainerRegisterId container,
                               const VhdlShapedAttribute attribute) {
            const auto destination = allocate_register(
                64U, frontend::ValueDomain::Integer);
            process_.operations.emplace_back(VhdlShaped {
                VhdlShapedOperation::query, { }, container, destination, { },
                { }, { }, 0U, attribute, 64U, { } });
            return destination;
        };
        std::optional<RegisterId> length;
        if (range_attribute) {
            const auto prefix = choice->vhdl->operands.front();
            if (const auto* shaped = hir_vhdl_shaped_name(prefix);
                shaped != nullptr && shaped->profile.constraints.size() == 1U
                && shaped->profile.outer_rank == 0U) {
                const auto bound = bind_hir_vhdl_shaped(*shaped, span);
                if (!bound) {
                    return false;
                }
                length = query(bound->local.container,
                    VhdlShapedAttribute::length);
            } else if (const auto subtype = hir_vhdl_expression_subtype(prefix);
                subtype && subtype->constraints.size() == 1U) {
                const auto& range = subtype->constraints.front();
                const auto left = hir_range_left(range);
                const auto right = hir_range_right(range);
                if (left && right) {
                    const auto count = range.null ? std::int64_t { }
                        : (*left > *right ? *left - *right : *right - *left)
                            + 1;
                    length = load_integer(
                        count, 64U, frontend::ValueDomain::Integer);
                }
            }
        }
        if (length) {
            using runtime::simir::BinaryOperator;
            const auto same = allocate_register(1U, frontend::ValueDomain::Bit2);
            process_.operations.emplace_back(Binary {
                BinaryOperator::case_equal, same, *length,
                query(target, VhdlShapedAttribute::length) });
            const auto check
                = static_cast<InstructionIndex>(process_.operations.size());
            process_.operations.emplace_back(Branch {
                same, 0U, 0U, UnknownBranchPolicy::when_false });
            const auto mismatch
                = static_cast<InstructionIndex>(process_.operations.size());
            lower_hir_vhdl_statement_failure(
                "VHDL array length does not match its target's length",
                span, runtime::simir::RunTimeCheck::length);
            const auto matched
                = static_cast<InstructionIndex>(process_.operations.size());
            process_.operations[check] = Branch {
                same, matched, mismatch, UnknownBranchPolicy::when_false };
            auto element
                = lower_hir_expression(association.value, profile.element_width);
            if (!element) {
                return false;
            }
            if (register_width(*element) != profile.element_width) {
                element = resize_register(
                    *element, profile.element_width, profile.element_signed);
            }
            process_.operations.emplace_back(VhdlShaped {
                VhdlShapedOperation::create,
                target,
                { },
                *element,
                { },
                { },
                profile.type,
                0U,
                VhdlShapedAttribute::length,
                0U,
                { },
            });
            return true;
        }
    }
    // An aggregate of several dimensions has its own ranges; each must have
    // the target's length (10.6.2.1).
    if (value && value->vhdl != nullptr
        && value->vhdl->kind == semantic::vhdl::ExpressionKind::aggregate
        && profile.constraints.size() != 1U) {
        const auto source = lower_hir_vhdl_shaped_materialize(
            profile, value_id, hir_source_span(value->vhdl->source));
        if (!source) {
            return false;
        }
        process_.operations.emplace_back(VhdlShaped {
            VhdlShapedOperation::assign,
            target,
            *source,
            { },
            { },
            { },
            { },
            0U,
            VhdlShapedAttribute::length,
            0U,
            { },
        });
        return true;
    }
    // A STRING whose length only its value gives (a call, a concatenation,
    // a STRING held as text): the target keeps its bounds and takes the
    // value's characters, of the target's length (10.6.2.1).
    if (profile.element_domain == frontend::ValueDomain::String
        && profile.constraints.size() == 1U
        && !hir_vhdl_shaped_sized_value(value_id)) {
        const auto text = lower_hir_string_expression(value_id);
        if (!text) {
            return false;
        }
        const auto source = lower_hir_vhdl_shaped_text(profile, *text, 1);
        process_.operations.emplace_back(VhdlShaped {
            VhdlShapedOperation::assign,
            target,
            source,
            { },
            { },
            { },
            { },
            0U,
            VhdlShapedAttribute::length,
            0U,
            { },
        });
        return true;
    }
    // A value whose length is known only when it is evaluated (a slice or
    // concatenation of shaped values, a conversion of one, a slice with
    // run-time bounds of an object of static length): the target keeps its
    // bounds and takes the value's elements, of its length (10.6.2.1,
    // 9.2.5, 8.5, 9.3.6).
    if (profile.constraints.size() == 1U && profile.outer_rank == 0U
        && (hir_vhdl_shaped_value_profile(value_id)
            || hir_vhdl_shaped_dynamic_slice(value_id, true))) {
        const auto source = lower_hir_vhdl_shaped_container(value_id,
            value && value->vhdl != nullptr
                ? hir_source_span(value->vhdl->source)
                : frontend::SourceSpan { });
        if (!source || source->second.element_width != profile.element_width) {
            return false;
        }
        process_.operations.emplace_back(VhdlShaped {
            VhdlShapedOperation::assign,
            target,
            source->first,
            { },
            { },
            { },
            { },
            0U,
            VhdlShapedAttribute::length,
            0U,
            { },
        });
        return true;
    }
    // A value of statically known length (10.6.2.1).
    const auto lowered = lower_hir_vhdl_shaped_value(value_id, profile,
        std::nullopt);
    if (!lowered) {
        return false;
    }
    process_.operations.emplace_back(VhdlShaped {
        VhdlShapedOperation::from_packed,
        target,
        { },
        *lowered,
        { },
        { },
        { },
        0U,
        VhdlShapedAttribute::length,
        0U,
        { },
    });
    return true;
}

std::optional<bool> Lowerer::lower_hir_vhdl_shaped_assignment(
    const semantic::ExpressionId target_id,
    const semantic::ExpressionId value_id)
{
    if (!hir_vhdl_shaped_active()) {
        return std::nullopt;
    }
    const auto target_expression = specialized_hir_unit_->find_expression(
        target_id);
    const auto span = target_expression && target_expression->vhdl != nullptr
        ? hir_source_span(target_expression->vhdl->source)
        : frontend::SourceSpan { };
    if (const auto path = hir_vhdl_shaped_record_path(target_id);
        path && (!path->shaped || !path->shaped->members.empty())) {
        return lower_hir_vhdl_shaped_record_write(*path, value_id, span);
    }
    // A STRING value whose length only run time gives (`v(i).s := l.all &
    // f(n)`) is text: its characters fill the element, the lengths checked
    // (10.6.2.1).
    const auto element_value = [&](const std::size_t width)
        -> std::optional<RegisterId> {
        if (const auto subtype = hir_vhdl_expression_subtype(target_id)) {
            if (const auto text = lower_hir_vhdl_text_element(value_id, width, *subtype)) {
                return text;
            }
        }
        return lower_hir_expression(value_id, width);
    };
    // An element of a record element of a shaped array (`p(i).m`,
    // `p(i).a.b`, 8.3, 8.4): the record element is read, the member's
    // bits replaced, and the record element written back; its index is
    // evaluated once (10.6.2.1).
    if (auto member = hir_vhdl_shaped_element_member(target_id)) {
        const auto bound = bind_hir_vhdl_shaped(
            *member->element.local, span, false);
        if (!bound) {
            return false;
        }
        member->element.local = &bound->local;
        const auto& profile = bound->local.profile;
        if (member->offset + member->width > profile.element_width) {
            return false;
        }
        auto read = lower_hir_vhdl_shaped_access(
            member->element, VhdlShapedOperation::element_read);
        if (!read) {
            return false;
        }
        auto write = *read;
        auto value = element_value(member->width);
        if (!value) {
            return false;
        }
        if (register_width(*value) != member->width) {
            value = resize_register(*value, member->width, member->signed_value);
        }
        load_hir_vhdl_shaped(*bound);
        const auto element = allocate_register(
            profile.element_width, shaped_scalar_domain(profile.element_domain));
        read->value = element;
        read->width = static_cast<std::uint32_t>(profile.element_width);
        process_.operations.emplace_back(std::move(*read));
        const auto updated = allocate_register(
            profile.element_width, shaped_scalar_domain(profile.element_domain));
        process_.operations.emplace_back(Insert { updated, element, *value,
            static_cast<std::uint32_t>(member->offset) });
        write.operation = VhdlShapedOperation::element_write;
        write.value = updated;
        process_.operations.emplace_back(std::move(write));
        store_hir_vhdl_shaped(*bound);
        return true;
    }
    if (auto access = hir_vhdl_shaped_access(target_id)) {
        // An element of a slice reads the object's range for its check.
        const auto bound = bind_hir_vhdl_shaped(
            *access->local, span, access->slice.has_value());
        if (!bound) {
            return false;
        }
        access->local = &bound->local;
        const auto& profile = access->local->profile;
        const auto width = access->leaf ? profile.leaf_width
                                        : profile.element_width;
        const auto signed_value = access->leaf ? profile.leaf_signed
                                               : profile.element_signed;
        auto operation = lower_hir_vhdl_shaped_access(
            *access, VhdlShapedOperation::element_write);
        if (!operation) {
            return false;
        }
        const auto literal = specialized_hir_unit_->find_expression(value_id);
        const auto code = profile.element_domain == frontend::ValueDomain::String
                && !access->leaf && literal && literal->vhdl != nullptr
            ? character_literal_code(*literal->vhdl)
            : std::nullopt;
        auto value = code
            ? std::optional { load_constant(unsigned_value(*code, 8U),
                  frontend::ValueDomain::String) }
            : element_value(width);
        if (!value) {
            return false;
        }
        if (register_width(*value) != width) {
            value = resize_register(*value, width, signed_value);
        }
        operation->value = *value;
        load_hir_vhdl_shaped(*bound);
        process_.operations.emplace_back(std::move(*operation));
        store_hir_vhdl_shaped(*bound);
        return true;
    }
    // A row of an array of open arrays takes a value of its length.
    if (auto row = hir_vhdl_shaped_row(target_id)) {
        const auto bound = bind_hir_vhdl_shaped(*row->local, span, false);
        if (!bound) {
            return false;
        }
        row->local = &bound->local;
        auto operation = lower_hir_vhdl_shaped_access(
            *row, VhdlShapedOperation::element_write);
        // A one-dimensional row whose index range does not fold, from a
        // shaped value: by position (no register holds the row).
        const auto& row_profile = bound->local.profile;
        const bool runtime_row = row_profile.constraints.size()
                == row_profile.outer_rank + 1U
            && !std::ranges::all_of(
                std::span { row_profile.constraints }.subspan(
                    row_profile.outer_rank),
                [&](const semantic::vhdl::RangeConstraint& constraint) {
                    return (constraint.left
                               || (constraint.left_expression
                                   && hir_constant_integer(
                                       *constraint.left_expression)))
                        && (constraint.right
                            || (constraint.right_expression
                                && hir_constant_integer(
                                    *constraint.right_expression)));
                });
        if (operation && runtime_row
            && (hir_vhdl_shaped_value_profile(value_id)
                || hir_vhdl_shaped_dynamic_slice(value_id, true))) {
            const auto source = lower_hir_vhdl_shaped_container(value_id, span);
            if (!source
                || source->second.element_width != row_profile.element_width
                || source->second.constraints.size() != 1U
                || source->second.outer_rank != 0U) {
                return false;
            }
            load_hir_vhdl_shaped(*bound);
            lower_hir_vhdl_shaped_row_copy(*operation, row_profile,
                source->first, span);
            store_hir_vhdl_shaped(*bound);
            return true;
        }
        // Any other value (an aggregate with others, a call result) goes
        // into an array of the row's own range (10.6.2.1, 9.3.3.3), then by
        // position into the row.
        if (operation && runtime_row && !hir_vhdl_shaped_sized_value(value_id)) {
            const auto profile = hir_vhdl_shaped_row_profile(row_profile);
            const auto whole = allocate_container_register(profile.type);
            load_hir_vhdl_shaped(*bound);
            auto read = *operation;
            read.operation = VhdlShapedOperation::element_read;
            read.target = whole;
            process_.operations.emplace_back(std::move(read));
            if (!lower_hir_vhdl_shaped_whole_assignment(
                    whole, profile, value_id)) {
                return false;
            }
            load_hir_vhdl_shaped(*bound);
            lower_hir_vhdl_shaped_row_copy(
                *operation, row_profile, whole, span);
            store_hir_vhdl_shaped(*bound);
            return true;
        }
        const auto value = operation
            ? lower_hir_vhdl_shaped_value(value_id,
                  hir_vhdl_shaped_row_profile(bound->local.profile),
                  std::nullopt)
            : std::nullopt;
        if (!value) {
            return false;
        }
        operation->value = *value;
        load_hir_vhdl_shaped(*bound);
        process_.operations.emplace_back(std::move(*operation));
        store_hir_vhdl_shaped(*bound);
        return true;
    }
    if (auto slice = hir_vhdl_shaped_slice(target_id)) {
        const auto bound = bind_hir_vhdl_shaped(*slice->local, span, false);
        if (!bound) {
            return false;
        }
        slice->local = &bound->local;
        auto operation = lower_hir_vhdl_shaped_slice(
            *slice, VhdlShapedOperation::slice_write);
        if (!operation) {
            return false;
        }
        const auto target_width = hir_vhdl_shaped_width(target_id);
        // A value whose length is known only when it is evaluated, into a
        // slice whose bounds are too: the lengths are checked, then the
        // elements are assigned by position (10.6.2.1, 8.5).
        if (!target_width && slice->local->profile.constraints.size() == 1U
            && slice->local->profile.outer_rank == 0U
            && (hir_vhdl_shaped_value_profile(value_id)
                || hir_vhdl_shaped_dynamic_slice(value_id, true))) {
            const auto source = lower_hir_vhdl_shaped_container(value_id, span);
            if (!source
                || source->second.element_width
                    != slice->local->profile.element_width
                || source->second.constraints.size() != 1U
                || source->second.outer_rank != 0U) {
                return false;
            }
            load_hir_vhdl_shaped(*bound);
            lower_hir_vhdl_shaped_slice_copy(*operation,
                slice->local->profile, source->first, span);
            store_hir_vhdl_shaped(*bound);
            return true;
        }
        if (!target_width && slice->local->profile.outer_rank == 0U) {
            if (const auto source = lower_hir_vhdl_shaped_slice_aggregate(
                    *operation, slice->local->profile, value_id)) {
                load_hir_vhdl_shaped(*bound);
                lower_hir_vhdl_shaped_slice_copy(*operation,
                    slice->local->profile, *source, span);
                store_hir_vhdl_shaped(*bound);
                return true;
            }
        }
        const auto value = lower_hir_vhdl_shaped_value(value_id,
            slice->local->profile, target_width);
        if (!value) {
            return false;
        }
        operation->value = *value;
        load_hir_vhdl_shaped(*bound);
        emplace_hir_vhdl_shaped_slice(std::move(*operation));
        store_hir_vhdl_shaped(*bound);
        return true;
    }
    // The whole object, or an alias of all of it with its own subtype (a
    // whole assignment matches elements by position, 10.6.2.1).
    if (const auto* local = hir_vhdl_shaped_name(target_id)
            ? hir_vhdl_shaped_name(target_id)
            : hir_vhdl_shaped_whole_alias(target_id)) {
        const auto bound = bind_hir_vhdl_shaped(*local, span);
        if (!bound
            || !lower_hir_vhdl_shaped_whole_assignment(
                bound->local.container, bound->local.profile, value_id)) {
            return false;
        }
        store_hir_vhdl_shaped(*bound);
        return true;
    }
    // A part of an element at any depth (`p(i).m(j).f`, 8.3, 8.4): the
    // element is read, the part replaced in it, and the element written
    // back (10.6.2.1); never the object holding the elements.
    if (hir_vhdl_shaped_element_part(target_id)) {
        return lower_hir_vhdl_access_part_assignment(target_id, value_id)
            .value_or(false);
    }
    return std::nullopt;
}

bool Lowerer::hir_vhdl_shaped_part(const semantic::ExpressionId target_id) const
{
    return hir_vhdl_shaped_access(target_id) || hir_vhdl_shaped_row(target_id)
        || hir_vhdl_shaped_slice(target_id)
        || hir_vhdl_shaped_element_part(target_id);
}

std::optional<bool> Lowerer::write_hir_vhdl_shaped_part(
    const semantic::ExpressionId target_id, RegisterId value)
{
    const auto target = specialized_hir_unit_ != nullptr
        ? specialized_hir_unit_->find_expression(target_id)
        : std::nullopt;
    if (!target || target->vhdl == nullptr || !hir_vhdl_shaped_active()) {
        return std::nullopt;
    }
    const auto span = hir_source_span(target->vhdl->source);
    auto access = hir_vhdl_shaped_access(target_id);
    const bool element = access.has_value();
    if (!element) {
        access = hir_vhdl_shaped_row(target_id);
    }
    if (access) {
        const auto bound = bind_hir_vhdl_shaped(
            *access->local, span, access->slice.has_value());
        if (!bound) {
            return false;
        }
        access->local = &bound->local;
        const auto& profile = bound->local.profile;
        auto operation = lower_hir_vhdl_shaped_access(
            *access, VhdlShapedOperation::element_write);
        if (!operation) {
            return false;
        }
        const auto width = access->leaf ? profile.leaf_width : profile.element_width;
        if (element && register_width(value) != width) {
            value = resize_register(value, width,
                access->leaf ? profile.leaf_signed : profile.element_signed);
        }
        operation->value = conform_hir_vhdl_shaped_domain(value, profile.element_domain);
        load_hir_vhdl_shaped(*bound);
        process_.operations.emplace_back(std::move(*operation));
        store_hir_vhdl_shaped(*bound);
        return true;
    }
    if (auto slice = hir_vhdl_shaped_slice(target_id)) {
        const auto bound = bind_hir_vhdl_shaped(*slice->local, span, false);
        if (!bound) {
            return false;
        }
        slice->local = &bound->local;
        auto operation = lower_hir_vhdl_shaped_slice(
            *slice, VhdlShapedOperation::slice_write);
        if (!operation) {
            return false;
        }
        operation->value = conform_hir_vhdl_shaped_domain(
            value, bound->local.profile.element_domain);
        load_hir_vhdl_shaped(*bound);
        emplace_hir_vhdl_shaped_slice(std::move(*operation));
        store_hir_vhdl_shaped(*bound);
        return true;
    }
    if (!hir_vhdl_shaped_element_part(target_id)) {
        return std::nullopt;
    }
    const auto located = locate_hir_vhdl_access_write_part(target_id, span, 0U);
    return located && write_hir_vhdl_located_part(target_id, *located, value);
}

std::optional<RegisterId> Lowerer::lower_hir_vhdl_shaped_value(
    const semantic::ExpressionId value_id,
    const HirVhdlShapedProfile& profile,
    std::optional<std::size_t> width)
{
    const auto value = specialized_hir_unit_->find_expression(value_id);
    const bool positional_aggregate = value && value->vhdl != nullptr
        && value->vhdl->kind == semantic::vhdl::ExpressionKind::aggregate
        && !value->vhdl->associations.empty()
        && std::ranges::all_of(value->vhdl->associations,
            [](const auto& association) { return association.positional(); });
    // A positional aggregate has as many elements as associations
    // (9.3.3.3), a string literal as many as characters (9.3.2).
    if (!width && positional_aggregate) {
        width = value->vhdl->associations.size() * profile.element_width;
    }
    if (!width && value && value->vhdl != nullptr
        && value->vhdl->kind == semantic::vhdl::ExpressionKind::string_literal
        && value->vhdl->decoded_string) {
        width = value->vhdl->decoded_string->size() * profile.element_width;
    }
    if (!width || *width == 0U) {
        width = hir_expression_width(value_id, hir_process_scope_);
    }
    // A null value (a null literal, a null object, a formal whose actual is
    // null) has no elements: it is evaluated, and the operation it feeds
    // checks its length against the target's (IEEE 1076-2008 10.6.2.1,
    // 5.3.2.2), legal when the target is null too.
    if ((!width || *width == 0U) && hir_vhdl_null_value(value_id)) {
        if (!lower_hir_vhdl_discarded_value(value_id)) {
            return std::nullopt;
        }
        return profile.element_domain == frontend::ValueDomain::Logic9
            ? load_constant(PackedLogic4::from_logic9_msb_string(""),
                  frontend::ValueDomain::Logic9)
            : load_constant(PackedLogic4(0U, Logic4::zero),
                  shaped_scalar_domain(profile.element_domain));
    }
    if (!width || *width == 0U || *width % profile.element_width != 0U) {
        return std::nullopt;
    }
    // An aggregate or literal takes the target's type; its bounds convert
    // to the target's when assigned (10.6.2.1), so a 0-based range of the
    // right length serves as its context.
    const bool contextual = value && value->vhdl != nullptr
        && (value->vhdl->kind == semantic::vhdl::ExpressionKind::aggregate
            || value->vhdl->kind == semantic::vhdl::ExpressionKind::string_literal);
    if (contextual && profile.constraints.size() == 1U) {
        auto context = profile.subtype;
        semantic::vhdl::RangeConstraint range;
        range.kind = semantic::vhdl::RangeKind::array_index;
        range.left = 0;
        range.right = static_cast<std::int64_t>(
            *width / profile.element_width) - 1;
        std::erase_if(context.constraints, [](const auto& constraint) {
            return constraint.kind == semantic::vhdl::RangeKind::array_index;
        });
        context.constraints.insert(context.constraints.begin(), range);
        context.unconstrained = false;
        context.executable_width = *width;
        const auto lowered
            = value->vhdl->kind == semantic::vhdl::ExpressionKind::aggregate
            ? lower_hir_vhdl_aggregate(value_id, *width, &context)
            : lower_hir_expression(value_id, *width,
                  frontend::SystemVerilogScalarKind::None, &context);
        return lowered ? std::optional { conform_hir_vhdl_shaped_domain(
                             *lowered, profile.element_domain) }
                       : std::nullopt;
    }
    const auto lowered = lower_hir_expression(value_id, *width);
    return lowered ? std::optional { conform_hir_vhdl_shaped_domain(
                         *lowered, profile.element_domain) }
                   : std::nullopt;
}

bool Lowerer::hir_vhdl_shaped_sized_value(
    const semantic::ExpressionId value_id) const
{
    const auto value = specialized_hir_unit_->find_expression(value_id);
    if (value && value->vhdl != nullptr) {
        // A string literal has one element per character (9.3.2), a
        // positional aggregate one per association (9.3.3.3). A literal of
        // no characters is a null array, which has no packed value: it is
        // read as its (empty) text.
        if (value->vhdl->kind == semantic::vhdl::ExpressionKind::string_literal
            && value->vhdl->decoded_string) {
            return !value->vhdl->decoded_string->empty();
        }
        if (value->vhdl->kind == semantic::vhdl::ExpressionKind::aggregate
            && !value->vhdl->associations.empty()
            && std::ranges::all_of(value->vhdl->associations,
                [](const auto& association) {
                    return association.positional();
                })) {
            return true;
        }
    }
    // A STRING object held as text (a variable or constant of the process
    // or subprogram), or a slice of one (8.5): its length may be static,
    // but its characters are read as text.
    auto object = value_id;
    for (;;) {
        const auto node = specialized_hir_unit_->find_expression(object);
        if (!node || node->vhdl == nullptr) {
            break;
        }
        if (node->vhdl->kind == semantic::vhdl::ExpressionKind::slice
            && !node->vhdl->operands.empty()) {
            object = node->vhdl->operands.front();
            continue;
        }
        if (node->vhdl->kind == semantic::vhdl::ExpressionKind::name) {
            if (const auto declaration = hir_referenced_declaration(object);
                declaration
                && hir_string_binding(*declaration, hir_process_scope_, true)) {
                return false;
            }
        }
        break;
    }
    const auto width = hir_expression_width(value_id, hir_process_scope_);
    return width && *width != 0U;
}

void Lowerer::lower_hir_vhdl_shaped_slice_copy(const VhdlShaped& slice,
    const HirVhdlShapedProfile& profile, const ContainerRegisterId source,
    const frontend::SourceSpan& span)
{
    using frontend::ValueDomain;
    const auto binary = [&](const BinaryOperator operation,
                            const RegisterId lhs, const RegisterId rhs,
                            const std::size_t width, const ValueDomain domain) {
        const auto destination = allocate_register(width, domain);
        process_.operations.emplace_back(
            Binary { operation, destination, lhs, rhs });
        return destination;
    };
    const auto query_of = [&](const ContainerRegisterId container,
                              const VhdlShapedAttribute attribute) {
        const auto destination = allocate_register(64U, ValueDomain::Integer);
        process_.operations.emplace_back(VhdlShaped {
            VhdlShapedOperation::query,
            { },
            container,
            destination,
            { },
            { },
            { },
            0U,
            attribute,
            64U,
            { },
        });
        return destination;
    };
    const auto query = [&](const VhdlShapedAttribute attribute) {
        return query_of(source, attribute);
    };
    // The slice's length, from its bounds in its direction (8.5).
    const auto first = resize_register(slice.operands[0], 64U, true);
    const auto last = resize_register(slice.operands[1], 64U, true);
    // Its direction is written, or that of a range read when the slice is
    // evaluated, in operands[2] (lower_hir_vhdl_shaped_slice).
    const bool descending = slice.directions.front() != 0U;
    const auto directed = [&](const RegisterId down, const RegisterId up) {
        if (slice.operands.size() != 3U) {
            return descending ? down : up;
        }
        const auto selected = allocate_register(64U, ValueDomain::Integer);
        process_.operations.emplace_back(
            ConditionalSelect { selected, slice.operands[2], down, up });
        return selected;
    };
    const auto zero = load_integer(0, 64U, ValueDomain::Integer);
    const auto one = load_integer(1, 64U, ValueDomain::Integer);
    // The slice runs as its prefix does, a null one too (8.5). (The bounds
    // of a prefix of one element do not tell its direction.)
    const auto prefix_ascending
        = query_of(slice.target, VhdlShapedAttribute::ascending);
    const auto same_direction = allocate_register(1U, ValueDomain::Boolean);
    process_.operations.emplace_back(Binary { BinaryOperator::bit_or, same_direction,
        binary(BinaryOperator::case_equal, prefix_ascending, directed(zero, one),
            1U, ValueDomain::Boolean),
        binary(BinaryOperator::case_equal,
            query_of(slice.target, VhdlShapedAttribute::length), one, 1U,
            ValueDomain::Boolean) });
    process_.operations.emplace_back(Assert {
        same_direction,
        "VHDL slice direction differs from the direction of the index range "
        "of its prefix",
        runtime::simir::AssertionSeverity::failure,
        runtime_source_location(span),
        runtime::simir::RunTimeCheck::index_range,
    });
    const auto span_length = binary(BinaryOperator::add_signed,
        binary(BinaryOperator::subtract_signed, directed(first, last),
            directed(last, first), 64U, ValueDomain::Integer),
        one, 64U, ValueDomain::Integer);
    const auto negative = binary(BinaryOperator::less_signed, span_length,
        zero, 1U, ValueDomain::Boolean);
    const auto length = allocate_register(64U, ValueDomain::Integer);
    process_.operations.emplace_back(
        ConditionalSelect { length, negative, zero, span_length });
    // The value has the slice's length (10.6.2.1).
    const auto same = binary(BinaryOperator::case_equal,
        query(VhdlShapedAttribute::length), length, 1U, ValueDomain::Bit2);
    const auto check = static_cast<InstructionIndex>(process_.operations.size());
    process_.operations.emplace_back(Branch {
        same, 0U, 0U, UnknownBranchPolicy::when_false });
    const auto mismatch = static_cast<InstructionIndex>(
        process_.operations.size());
    lower_hir_vhdl_statement_failure(
        "VHDL slice length does not match its value's length", span,
        runtime::simir::RunTimeCheck::length);
    const auto matched = static_cast<InstructionIndex>(
        process_.operations.size());
    process_.operations[check] = Branch { same, matched, mismatch,
        UnknownBranchPolicy::when_false };
    // Each element by position, from the leftmost of each (10.6.2.1).
    const auto source_left = query(VhdlShapedAttribute::left);
    const auto source_ascending = binary(BinaryOperator::not_equal,
        query(VhdlShapedAttribute::ascending), zero, 1U, ValueDomain::Boolean);
    const auto position = allocate_register(64U, ValueDomain::Integer);
    process_.operations.emplace_back(CopyRegister { position, zero });
    const auto head = static_cast<InstructionIndex>(process_.operations.size());
    const auto more = binary(BinaryOperator::less_signed, position, length,
        1U, ValueDomain::Boolean);
    const auto branch = static_cast<InstructionIndex>(process_.operations.size());
    process_.operations.emplace_back(Branch {
        more, 0U, 0U, UnknownBranchPolicy::when_false });
    const auto body = static_cast<InstructionIndex>(process_.operations.size());
    const auto up = binary(BinaryOperator::add_signed, source_left, position,
        64U, ValueDomain::Integer);
    const auto down = binary(BinaryOperator::subtract_signed, source_left,
        position, 64U, ValueDomain::Integer);
    const auto source_index = allocate_register(64U, ValueDomain::Integer);
    process_.operations.emplace_back(
        ConditionalSelect { source_index, source_ascending, up, down });
    const auto element = allocate_register(
        profile.element_width, profile.element_domain);
    process_.operations.emplace_back(VhdlShaped {
        VhdlShapedOperation::element_read,
        source,
        source,
        element,
        { source_index },
        { },
        { },
        0U,
        VhdlShapedAttribute::length,
        static_cast<std::uint32_t>(profile.element_width),
        { },
    });
    const auto target_index = binary(BinaryOperator::add_signed, first,
        directed(binary(BinaryOperator::subtract_signed, zero, position, 64U,
                     ValueDomain::Integer),
            position),
        64U, ValueDomain::Integer);
    process_.operations.emplace_back(VhdlShaped {
        VhdlShapedOperation::element_write,
        slice.target,
        slice.target,
        element,
        { target_index },
        { },
        { },
        0U,
        VhdlShapedAttribute::length,
        0U,
        { },
    });
    process_.operations.emplace_back(CopyRegister { position,
        binary(BinaryOperator::add_signed, position, one, 64U,
            ValueDomain::Integer) });
    process_.operations.emplace_back(Jump { head });
    process_.operations[branch] = Branch {
        more,
        body,
        static_cast<InstructionIndex>(process_.operations.size()),
        UnknownBranchPolicy::when_false,
    };
}

void Lowerer::lower_hir_vhdl_shaped_row_copy(const VhdlShaped& row,
    const HirVhdlShapedProfile& profile, const ContainerRegisterId source,
    const frontend::SourceSpan& span)
{
    using frontend::ValueDomain;
    const auto binary = [&](const BinaryOperator operation,
                            const RegisterId lhs, const RegisterId rhs,
                            const std::size_t width, const ValueDomain domain) {
        const auto destination = allocate_register(width, domain);
        process_.operations.emplace_back(
            Binary { operation, destination, lhs, rhs });
        return destination;
    };
    const auto query = [&](const ContainerRegisterId container,
                           const std::uint32_t dimension,
                           const VhdlShapedAttribute attribute) {
        const auto destination = allocate_register(64U, ValueDomain::Integer);
        process_.operations.emplace_back(VhdlShaped {
            VhdlShapedOperation::query, { }, container, destination, { }, { },
            { }, dimension, attribute, 64U, { } });
        return destination;
    };
    const auto row_dimension = static_cast<std::uint32_t>(profile.outer_rank);
    const auto zero = load_integer(0, 64U, ValueDomain::Integer);
    const auto one = load_integer(1, 64U, ValueDomain::Integer);
    // The value has the row's length (10.6.2.1).
    const auto length
        = query(row.target, row_dimension, VhdlShapedAttribute::length);
    const auto same = binary(BinaryOperator::case_equal,
        query(source, 0U, VhdlShapedAttribute::length), length, 1U,
        ValueDomain::Bit2);
    const auto check = static_cast<InstructionIndex>(process_.operations.size());
    process_.operations.emplace_back(Branch {
        same, 0U, 0U, UnknownBranchPolicy::when_false });
    const auto mismatch = static_cast<InstructionIndex>(
        process_.operations.size());
    lower_hir_vhdl_statement_failure(
        "VHDL array length does not match its target's length", span,
        runtime::simir::RunTimeCheck::length);
    const auto matched = static_cast<InstructionIndex>(
        process_.operations.size());
    process_.operations[check] = Branch { same, matched, mismatch,
        UnknownBranchPolicy::when_false };
    // Each element by position, from the leftmost of each (10.6.2.1).
    const auto ascending = [&](const ContainerRegisterId container,
                               const std::uint32_t dimension) {
        return binary(BinaryOperator::not_equal,
            query(container, dimension, VhdlShapedAttribute::ascending), zero,
            1U, ValueDomain::Boolean);
    };
    const auto source_left = query(source, 0U, VhdlShapedAttribute::left);
    const auto source_ascending = ascending(source, 0U);
    const auto row_left
        = query(row.target, row_dimension, VhdlShapedAttribute::left);
    const auto row_ascending = ascending(row.target, row_dimension);
    const auto position = allocate_register(64U, ValueDomain::Integer);
    process_.operations.emplace_back(CopyRegister { position, zero });
    const auto head = static_cast<InstructionIndex>(process_.operations.size());
    const auto more = binary(BinaryOperator::less_signed, position, length,
        1U, ValueDomain::Boolean);
    const auto branch = static_cast<InstructionIndex>(process_.operations.size());
    process_.operations.emplace_back(Branch {
        more, 0U, 0U, UnknownBranchPolicy::when_false });
    const auto body = static_cast<InstructionIndex>(process_.operations.size());
    const auto index_at = [&](const RegisterId left, const RegisterId up) {
        const auto index = allocate_register(64U, ValueDomain::Integer);
        process_.operations.emplace_back(ConditionalSelect { index, up,
            binary(BinaryOperator::add_signed, left, position, 64U,
                ValueDomain::Integer),
            binary(BinaryOperator::subtract_signed, left, position, 64U,
                ValueDomain::Integer) });
        return index;
    };
    const auto source_index = index_at(source_left, source_ascending);
    const auto element = allocate_register(
        profile.element_width, profile.element_domain);
    process_.operations.emplace_back(VhdlShaped {
        VhdlShapedOperation::element_read, source, source, element,
        { source_index }, { }, { }, 0U, VhdlShapedAttribute::length,
        static_cast<std::uint32_t>(profile.element_width), { } });
    auto operands = row.operands;
    operands.push_back(index_at(row_left, row_ascending));
    process_.operations.emplace_back(VhdlShaped {
        VhdlShapedOperation::element_write, row.target, row.target, element,
        std::move(operands), { }, { }, 0U, VhdlShapedAttribute::length, 0U,
        { } });
    process_.operations.emplace_back(CopyRegister { position,
        binary(BinaryOperator::add_signed, position, one, 64U,
            ValueDomain::Integer) });
    process_.operations.emplace_back(Jump { head });
    process_.operations[branch] = Branch {
        more,
        body,
        static_cast<InstructionIndex>(process_.operations.size()),
        UnknownBranchPolicy::when_false,
    };
}

ContainerRegisterId Lowerer::lower_hir_vhdl_shaped_text(
    const HirVhdlShapedProfile& profile, const StringRegisterId text,
    const std::int64_t left)
{
    return lower_hir_vhdl_shaped_text(profile, text,
        load_integer(left, 64U, frontend::ValueDomain::Integer), false);
}

ContainerRegisterId Lowerer::lower_hir_vhdl_shaped_text(
    const HirVhdlShapedProfile& profile, const StringRegisterId text,
    const RegisterId left_bound, const bool descending)
{
    using frontend::ValueDomain;
    // The characters of `text` from the index `left` on: left to
    // left + length - 1, or left downto left - length + 1.
    const auto left = resize_register(left_bound, 64U, true);
    const auto length = allocate_register(32U, ValueDomain::Bit2);
    process_.operations.emplace_back(StringLength { length, text });
    const auto span_less_one = allocate_register(64U, ValueDomain::Integer);
    process_.operations.emplace_back(Binary { BinaryOperator::subtract_signed,
        span_less_one, resize_register(length, 64U, false),
        load_integer(1, 64U, ValueDomain::Integer) });
    const auto right = allocate_register(64U, ValueDomain::Integer);
    process_.operations.emplace_back(Binary {
        descending ? BinaryOperator::subtract_signed
                   : BinaryOperator::add_signed,
        right, left, span_less_one });
    const auto container = allocate_container_register(profile.type);
    process_.operations.emplace_back(VhdlShaped {
        VhdlShapedOperation::create,
        container,
        { },
        load_hir_vhdl_shaped_element_default(profile),
        { left, right },
        { descending ? std::uint8_t { 1U } : std::uint8_t { 0U } },
        profile.type,
        0U,
        VhdlShapedAttribute::length,
        0U,
        { },
    });
    // Each character in turn, from the leftmost: the length is known only
    // at run time.
    const auto position = allocate_register(32U, ValueDomain::Bit2);
    process_.operations.emplace_back(LoadConstant {
        position, unsigned_value(0U, 32U) });
    const auto one = load_constant(unsigned_value(1U, 32U), ValueDomain::Bit2);
    const auto head = static_cast<InstructionIndex>(process_.operations.size());
    const auto more = allocate_register(1U, ValueDomain::Boolean);
    process_.operations.emplace_back(Binary {
        BinaryOperator::less_unsigned, more, position, length });
    const auto branch = static_cast<InstructionIndex>(process_.operations.size());
    process_.operations.emplace_back(Branch {
        more, 0U, 0U, UnknownBranchPolicy::when_false });
    const auto body = static_cast<InstructionIndex>(process_.operations.size());
    const auto code = allocate_register(32U, ValueDomain::Bit2);
    process_.operations.emplace_back(StringIndex {
        code, text, position, false });
    const auto character = allocate_register(8U, ValueDomain::Bit2);
    process_.operations.emplace_back(Extract { character, code, 0U, 8U });
    const auto next = allocate_register(32U, ValueDomain::Bit2);
    process_.operations.emplace_back(Binary {
        BinaryOperator::add_unsigned, next, position, one });
    const auto index = allocate_register(64U, ValueDomain::Integer);
    process_.operations.emplace_back(Binary {
        descending ? BinaryOperator::subtract_signed
                   : BinaryOperator::add_signed,
        index, left, resize_register(position, 64U, false) });
    process_.operations.emplace_back(VhdlShaped {
        VhdlShapedOperation::element_write,
        container,
        container,
        conform_hir_vhdl_shaped_domain(character, profile.element_domain),
        { index },
        { },
        { },
        0U,
        VhdlShapedAttribute::length,
        0U,
        { },
    });
    process_.operations.emplace_back(CopyRegister { position, next });
    process_.operations.emplace_back(Jump { head });
    process_.operations[branch] = Branch {
        more,
        body,
        static_cast<InstructionIndex>(process_.operations.size()),
        UnknownBranchPolicy::when_false,
    };
    return container;
}

void Lowerer::check_hir_vhdl_shaped_string_bounds(
    const ContainerRegisterId value, const frontend::SourceSpan& span)
{
    using frontend::ValueDomain;
    // A non-null index range of a STRING lies in its index subtype
    // POSITIVE (5.3.2.2, 16.3); a null one may have any bounds.
    const auto query = [&](const VhdlShapedAttribute attribute) {
        const auto destination = allocate_register(64U, ValueDomain::Integer);
        process_.operations.emplace_back(VhdlShaped {
            VhdlShapedOperation::query,
            { },
            value,
            destination,
            { },
            { },
            { },
            0U,
            attribute,
            64U,
            { },
        });
        return destination;
    };
    const auto binary = [&](const BinaryOperator operation,
                            const RegisterId lhs, const RegisterId rhs) {
        const auto destination = allocate_register(1U, ValueDomain::Boolean);
        process_.operations.emplace_back(
            Binary { operation, destination, lhs, rhs });
        return destination;
    };
    const auto null_range = binary(BinaryOperator::equal,
        query(VhdlShapedAttribute::length),
        load_integer(0, 64U, ValueDomain::Integer));
    const auto positive = binary(BinaryOperator::greater_equal_signed,
        query(VhdlShapedAttribute::low),
        load_integer(1, 64U, ValueDomain::Integer));
    process_.operations.emplace_back(Assert {
        binary(BinaryOperator::bit_or, null_range, positive),
        "VHDL STRING index range is outside its POSITIVE index subtype",
        AssertionSeverity::failure,
        runtime_source_location(span),
        runtime::simir::RunTimeCheck::index_range,
    });
}

std::optional<Lowerer::HirPackedRange> Lowerer::hir_vhdl_array_index_subtype_range(
    const semantic::vhdl::SubtypeIndication& designated,
    const semantic::ScopeId scope) const
{
    using Builtin = semantic::vhdl::BuiltinTypeIdentity;
    if (hir_vhdl_predefined_string_type(designated)) {
        return HirPackedRange { 1,
            vhdl_wide_integer_
                ? std::numeric_limits<std::int64_t>::max()
                : std::int64_t { std::numeric_limits<std::int32_t>::max() },
            false };
    }
    std::optional<HirPackedRange> index;
    switch (hir_vhdl_standard_array_builtin_type(
        designated, scope, hir_resolver())) {
    case Builtin::std_standard_bit_vector:
    case Builtin::std_standard_boolean_vector:
    case Builtin::std_standard_integer_vector:
    case Builtin::std_standard_real_vector:
    case Builtin::std_standard_time_vector:
        index = HirPackedRange { 0,
            vhdl_wide_integer_
                ? std::numeric_limits<std::int64_t>::max()
                : std::int64_t { std::numeric_limits<std::int32_t>::max() },
            false };
        break;
    default: {
        const auto* array = designated.type_mark.target.valid()
            ? semantic::vhdl_base_type_definition(
                  *specialized_hir_unit_, designated.type_mark.target)
            : nullptr;
        if (array != nullptr
            && array->form == semantic::vhdl::TypeForm::array
            && array->array_dimensions.size() == 1U
            && !array->array_dimensions.front().implied_index_subtype) {
            index = hir_vhdl_index_subtype_range(
                array->array_dimensions.front().index_subtype);
        }
        break;
    }
    }
    return index;
}

void Lowerer::check_hir_vhdl_conversion_index_range(
    const semantic::vhdl::SubtypeIndication& target,
    const semantic::vhdl::SubtypeIndication& operand_subtype,
    const semantic::ExpressionId operand, const semantic::ScopeId scope,
    const frontend::SourceSpan& span)
{
    const auto effective = hir_effective_vhdl_subtype(target);
    if (std::ranges::any_of((effective ? *effective : target).constraints,
            [](const semantic::vhdl::RangeConstraint& constraint) {
                return constraint.kind == semantic::vhdl::RangeKind::array_index;
            })) {
        return;
    }
    // Index types that are not closely related (an enumeration and an
    // integer type) give the result the target's own nominal left bound.
    const auto enumeration_indexed
        = [&](const semantic::vhdl::SubtypeIndication& array) {
              const auto* const definition = array.type_mark.target.valid()
                  ? semantic::vhdl_base_type_definition(
                        *specialized_hir_unit_, array.type_mark.target)
                  : nullptr;
              if (definition == nullptr || definition->array_dimensions.empty()) {
                  return false;
              }
              const auto& name = definition->array_dimensions.front().index_subtype;
              if (name.standard != support::StandardDeclaration::none) {
                  return name.standard != support::StandardDeclaration::natural
                      && name.standard != support::StandardDeclaration::positive
                      && name.standard != support::StandardDeclaration::integer;
              }
              const auto declaration = name.selected
                  ? specialized_hir_unit_->find_declaration(*name.selected)
                  : std::nullopt;
              if (!declaration || declaration->vhdl == nullptr) {
                  return false;
              }
              const auto type = declaration->vhdl->declared_type
                  ? *declaration->vhdl->declared_type
                  : declaration->vhdl->subtype
                  ? declaration->vhdl->subtype->type_mark.target
                  : semantic::TypeId { };
              const auto* const base = type.valid()
                  ? semantic::vhdl_base_type_definition(*specialized_hir_unit_, type)
                  : nullptr;
              return base != nullptr
                  && base->form == semantic::vhdl::TypeForm::enumeration;
          };
    if (enumeration_indexed(target) != enumeration_indexed(operand_subtype)) {
        return;
    }
    // An IEEE fixed- or floating-point value with a negative bound is still
    // accepted as the operand of a vector conversion, though 9.3.6 makes it
    // an error: not checked yet (tracker Q-FIXED-CONVERSION-TESTS).
    // (Their subtypes too, by the native type of the mark.)
    const auto* const native = operand_subtype.type_mark.target.valid()
        ? semantic::vhdl_native_type_of(
              *specialized_hir_unit_, operand_subtype.type_mark.target)
        : nullptr;
    const auto provided = native != nullptr
        ? semantic::vhdl_native_provided_type(*native)
        : semantic::vhdl::ProvidedType::none;
    if (hir_vhdl_fixed_subtype(operand_subtype)
        || provided == semantic::vhdl::ProvidedType::ufixed
        || provided == semantic::vhdl::ProvidedType::sfixed
        || hir_vhdl_float_subtype(operand_subtype)) {
        return;
    }
    const auto range = hir_expression_range(operand, hir_process_scope_);
    const auto index = range ? hir_vhdl_array_index_subtype_range(target, scope)
                             : std::nullopt;
    if (!index
        || (range->descending ? range->left < range->right
                              : range->left > range->right)) {
        return;
    }
    if (std::min(range->left, range->right) >= std::min(index->left, index->right)
        && std::max(range->left, range->right)
            <= std::max(index->left, index->right)) {
        return;
    }
    process_.operations.emplace_back(Assert {
        load_integer(0, 1U, frontend::ValueDomain::Boolean),
        "VHDL array index range is outside its index subtype (IEEE "
        "1076-2008 5.3.2.2)",
        AssertionSeverity::failure,
        runtime_source_location(span),
        runtime::simir::RunTimeCheck::index_range,
    });
}

void Lowerer::check_hir_vhdl_declared_index_range(
    const semantic::vhdl::SubtypeIndication& written,
    const semantic::ScopeId scope, const frontend::SourceSpan& span,
    const std::size_t depth)
{
    const auto effective = hir_effective_vhdl_subtype(written);
    const auto& subtype = effective ? *effective : written;
    const auto* const constraint = [&]() -> const semantic::vhdl::RangeConstraint* {
        const semantic::vhdl::RangeConstraint* found { };
        for (const auto& range : subtype.constraints) {
            if (range.kind != semantic::vhdl::RangeKind::array_index) {
                continue;
            }
            if (found != nullptr) {
                return nullptr;
            }
            found = &range;
        }
        return found;
    }();
    if (constraint != nullptr) {
        const auto left = hir_range_left(*constraint);
        const auto right = hir_range_right(*constraint);
        const auto descending = hir_vhdl_constraint_descending(*constraint);
        const auto index = left && right && descending
            ? hir_vhdl_array_index_subtype_range(subtype, scope)
            : std::nullopt;
        if (index && !(*descending ? *left < *right : *left > *right)
            && (std::min(*left, *right) < std::min(index->left, index->right)
                || std::max(*left, *right) > std::max(index->left, index->right))) {
            process_.operations.emplace_back(Assert {
                load_integer(0, 1U, frontend::ValueDomain::Boolean),
                "VHDL array index range is outside its index subtype (IEEE "
                "1076-2008 5.3.2.2)",
                AssertionSeverity::failure,
                runtime_source_location(span),
                runtime::simir::RunTimeCheck::index_range,
            });
        }
    }
    if (subtype.element_constraints.empty() || depth > 64U
        || !subtype.type_mark.target.valid()) {
        return;
    }
    const auto* const definition = semantic::vhdl_base_type_definition(
        *specialized_hir_unit_, subtype.type_mark.target);
    if (definition == nullptr) {
        return;
    }
    if (definition->form == semantic::vhdl::TypeForm::record) {
        for (const auto& element : definition->record_elements) {
            check_hir_vhdl_declared_index_range(
                semantic::vhdl::constrained_element_subtype(subtype, element),
                scope, span, depth + 1U);
        }
    } else if (definition->form == semantic::vhdl::TypeForm::array
        && definition->element_subtype) {
        check_hir_vhdl_declared_index_range(
            semantic::vhdl::constrained_element_subtype(
                subtype, "", *definition->element_subtype),
            scope, span, depth + 1U);
    }
}

void Lowerer::check_hir_vhdl_shaped_index_subtype(
    const ContainerRegisterId value,
    const semantic::vhdl::SubtypeIndication& designated,
    const semantic::ScopeId scope, const frontend::SourceSpan& span)
{
    using frontend::ValueDomain;
    const auto index = hir_vhdl_array_index_subtype_range(designated, scope);
    if (!index) {
        return;
    }
    const auto low = std::min(index->left, index->right);
    const auto high = std::max(index->left, index->right);
    const auto query = [&](const VhdlShapedAttribute attribute) {
        const auto destination = allocate_register(64U, ValueDomain::Integer);
        process_.operations.emplace_back(VhdlShaped {
            VhdlShapedOperation::query,
            { },
            value,
            destination,
            { },
            { },
            { },
            0U,
            attribute,
            64U,
            { },
        });
        return destination;
    };
    const auto binary = [&](const BinaryOperator operation,
                            const RegisterId lhs, const RegisterId rhs) {
        const auto destination = allocate_register(1U, ValueDomain::Boolean);
        process_.operations.emplace_back(
            Binary { operation, destination, lhs, rhs });
        return destination;
    };
    const auto null_range = binary(BinaryOperator::equal,
        query(VhdlShapedAttribute::length),
        load_integer(0, 64U, ValueDomain::Integer));
    const auto inside = binary(BinaryOperator::bit_and,
        binary(BinaryOperator::greater_equal_signed,
            query(VhdlShapedAttribute::low),
            load_integer(low, 64U, ValueDomain::Integer)),
        binary(BinaryOperator::less_equal_signed,
            query(VhdlShapedAttribute::high),
            load_integer(high, 64U, ValueDomain::Integer)));
    process_.operations.emplace_back(Assert {
        binary(BinaryOperator::bit_or, null_range, inside),
        "VHDL array index range is outside its index subtype (IEEE "
        "1076-2008 5.3.2.2)",
        AssertionSeverity::failure,
        runtime_source_location(span),
        runtime::simir::RunTimeCheck::index_range,
    });
}

std::optional<std::optional<ContainerRegisterId>>
Lowerer::lower_hir_vhdl_shaped_string_value(
    const HirVhdlShapedProfile& profile, const semantic::ExpressionId value_id,
    const frontend::SourceSpan& span, const bool converted)
{
    using frontend::ValueDomain;
    using Result = std::optional<std::optional<ContainerRegisterId>>;
    if ((profile.element_domain != ValueDomain::String && !converted)
        || !hir_vhdl_shaped_character_array(profile)) {
        return std::nullopt;
    }
    const auto value = specialized_hir_unit_->find_expression(value_id);
    if (!value || value->vhdl == nullptr) {
        return std::nullopt;
    }
    const auto& source = *value->vhdl;
    // A null STRING of the given bounds: it has no characters.
    const auto null_string = [&](const HirPackedRange& range) {
        const auto container = allocate_container_register(profile.type);
        process_.operations.emplace_back(VhdlShaped {
            VhdlShapedOperation::create,
            container,
            { },
            load_hir_vhdl_shaped_element_default(profile),
            { load_integer(range.left, 64U, ValueDomain::Integer),
                load_integer(range.right, 64U, ValueDomain::Integer) },
            { range.descending ? std::uint8_t { 1U } : std::uint8_t { 0U } },
            profile.type,
            0U,
            VhdlShapedAttribute::length,
            0U,
            { },
        });
        return Result { container };
    };
    const bool named_aggregate
        = source.kind == semantic::vhdl::ExpressionKind::aggregate
        && !source.associations.empty()
        && std::ranges::none_of(source.associations,
            [](const auto& association) { return association.positional(); });
    // An aggregate of named associations outside a context that constrains
    // it: its index range takes the direction of STRING's index subtype
    // POSITIVE, ascending, and its bounds are its smallest and largest
    // choices (9.3.3.3).
    if (named_aggregate) {
        if (const auto bounds = hir_vhdl_named_aggregate_bounds(source);
            bounds
            && (bounds->descending ? bounds->left < bounds->right
                                   : bounds->left > bounds->right)) {
            // A null range choice: a null aggregate of that range.
            return null_string(*bounds);
        } else if (bounds) {
            // Its characters as the STRING path gives them, from its
            // smallest choice, in the context of the base subtype.
            const auto context = hir_effective_vhdl_subtype(profile.subtype)
                                     .value_or(profile.subtype);
            const auto text = lower_hir_string_expression(value_id, &context);
            if (!text) {
                return Result { std::optional<ContainerRegisterId> { } };
            }
            const auto container = lower_hir_vhdl_shaped_text(profile, *text,
                std::min(bounds->left, bounds->right));
            check_hir_vhdl_shaped_string_bounds(container, span);
            return Result { container };
        }
        // `(l to r => c)` with bounds known only at run time and a
        // CHARACTER expression: the ascending range from the smaller bound
        // to the larger, each element c (9.3.3.3).
        const auto choice = source.associations.size() == 1U
                && source.associations.front().choices.size() == 1U
                && hir_vhdl_character_expression(
                    source.associations.front().value)
            ? specialized_hir_unit_->find_expression(
                  source.associations.front().choices.front())
            : std::nullopt;
        if (choice && choice->vhdl != nullptr
            && choice->vhdl->kind == semantic::vhdl::ExpressionKind::binary
            && (choice->vhdl->range_direction != semantic::vhdl::WrittenRangeDirection::none)
            && choice->vhdl->operands.size() == 2U) {
            std::vector<RegisterId> bounds;
            for (const auto bound : choice->vhdl->operands) {
                const auto lowered = lower_hir_expression(bound,
                    hir_expression_width(bound, hir_process_scope_)
                        .value_or(32U));
                if (!lowered) {
                    return Result { std::optional<ContainerRegisterId> { } };
                }
                bounds.push_back(hir_vhdl_shaped_position(bound, *lowered));
            }
            if (choice->vhdl->range_direction == semantic::vhdl::WrittenRangeDirection::downto) {
                std::swap(bounds[0], bounds[1]);
            }
            // A character literal is a CHARACTER here even where it could
            // be a logic value (15.6).
            const auto literal = specialized_hir_unit_->find_expression(
                source.associations.front().value);
            const auto code = literal && literal->vhdl != nullptr
                ? character_literal_code(*literal->vhdl)
                : std::nullopt;
            auto element = code
                ? std::optional { load_constant(unsigned_value(*code, 8U),
                      ValueDomain::String) }
                : lower_hir_expression(
                      source.associations.front().value, profile.element_width);
            if (!element) {
                return Result { std::optional<ContainerRegisterId> { } };
            }
            if (register_width(*element) != profile.element_width) {
                element = resize_register(
                    *element, profile.element_width, false);
            }
            const auto container = allocate_container_register(profile.type);
            process_.operations.emplace_back(VhdlShaped {
                VhdlShapedOperation::create,
                container,
                { },
                conform_hir_vhdl_shaped_domain(*element, profile.element_domain),
                std::move(bounds),
                { 0U },
                profile.type,
                0U,
                VhdlShapedAttribute::length,
                0U,
                { },
            });
            check_hir_vhdl_shaped_string_bounds(container, span);
            return Result { container };
        }
    }
    // A concatenation has the index range of STRING's index subtype from
    // POSITIVE'LEFT (9.2.5): its characters, as text, give it.
    const bool concatenation_form
        = (source.kind == semantic::vhdl::ExpressionKind::binary
              && source.operator_symbol == support::VhdlOperator::concat
              && source.operands.size() == 2U)
        || (source.kind == semantic::vhdl::ExpressionKind::concatenation
            && !source.operands.empty());
    // A user-defined "&" is a function call whose result has its own bounds
    // (4.2.1): the typing stored its declaration.
    const bool concatenation
        = concatenation_form && !source.resolved_declaration;
    // A STRING of static index range that is not shaped (an object held as
    // text, a slice of static bounds, a call whose result shape is known):
    // its characters with that range (5.3.2.2, 8.5). A literal, an
    // aggregate and a concatenation have their own rules (9.3.2, 9.3.3.3,
    // 9.2.5).
    const bool literal_form
        = source.kind == semantic::vhdl::ExpressionKind::string_literal
        || source.kind == semantic::vhdl::ExpressionKind::aggregate;
    // A string literal of no characters is a null array (9.3.2): its
    // direction and nominal leftmost bound are those of a positional
    // aggregate, ascending from POSITIVE'LEFT = 1 (9.3.3.3, 16.3), and
    // INTEGER, the base type of POSITIVE, has the value 0 to the left of
    // 1, so its index range is 1 to 0.
    if (source.kind == semantic::vhdl::ExpressionKind::string_literal
        && source.decoded_string && source.decoded_string->empty()) {
        return null_string(HirPackedRange { 1, 0, false });
    }
    if (!concatenation && !literal_form
        && !hir_vhdl_shaped_value_profile(value_id)
        && !hir_vhdl_shaped_call_profile(value_id)) {
        std::optional<HirPackedRange> range;
        if (const auto shape = hir_vhdl_shape(value_id); shape
            && shape->ranges.size() == 1U && shape->ranges.front()) {
            range = *shape->ranges.front();
        } else if (source.kind == semantic::vhdl::ExpressionKind::name) {
            // A constant whose subtype leaves the index range open has the
            // bounds of its initial value (6.4.2.2, 5.3.2.2).
            semantic::vhdl::Declaration inferred;
            inferred.scope = source.scope;
            inferred.form = semantic::vhdl::DeclarationForm::constant;
            inferred.subtype = profile.subtype;
            std::erase_if(inferred.subtype->constraints,
                [](const semantic::vhdl::RangeConstraint& constraint) {
                    return constraint.kind
                        == semantic::vhdl::RangeKind::array_index;
                });
            inferred.subtype->unconstrained = true;
            inferred.initializer = value_id;
            range = hir_vhdl_unconstrained_constant_range(inferred,
                hir_expression_width(value_id, hir_process_scope_)
                    .value_or(0U),
                hir_process_scope_);
        }
        if (range) {
            // A null range keeps its own bounds.
            if (range->descending ? range->left < range->right
                                  : range->left > range->right) {
                return null_string(*range);
            }
            const auto text = lower_hir_string_expression(value_id);
            if (!text) {
                return Result { std::optional<ContainerRegisterId> { } };
            }
            return Result { lower_hir_vhdl_shaped_text(profile, *text,
                load_integer(range->left, 64U, ValueDomain::Integer),
                range->descending) };
        }
    }
    // A literal or positional aggregate is packed with its own length; a
    // shaped value is copied (the caller's paths).
    if (!(concatenation && hir_vhdl_shaped_value_profile(value_id))
        && ((literal_form && hir_vhdl_shaped_sized_value(value_id))
            || hir_vhdl_shaped_value_profile(value_id))) {
        return std::nullopt;
    }
    // A call whose result has the bounds of the value its function returns
    // (4.2.1).
    if (const auto call = hir_vhdl_shaped_call_profile(value_id);
        call && call->type == profile.type) {
        return Result { lower_hir_vhdl_shaped_call(value_id, *call) };
    }
    // A slice has the bounds and direction of its discrete range (8.5).
    if (source.kind == semantic::vhdl::ExpressionKind::slice
        && source.operands.size() == 3U
        && (source.range_direction != semantic::vhdl::WrittenRangeDirection::none)) {
        const auto text = lower_hir_string_expression(value_id);
        const auto first = source.operands[1];
        const auto left = text
            ? lower_hir_expression(first,
                  hir_expression_width(first, hir_process_scope_)
                      .value_or(32U))
            : std::nullopt;
        if (!left) {
            return Result { std::optional<ContainerRegisterId> { } };
        }
        const auto container = lower_hir_vhdl_shaped_text(
            profile, *text, *left, source.range_direction == semantic::vhdl::WrittenRangeDirection::downto);
        check_hir_vhdl_shaped_string_bounds(container, span);
        return Result { container };
    }
    // The characters of `text` from the run-time bound `left_bound`, in the
    // direction the one-bit `ascending` holds when it is evaluated.
    const auto text_in_direction = [&](const StringRegisterId text,
                                       const RegisterId left_bound,
                                       const RegisterId ascending) {
        const auto result = allocate_container_register(profile.type);
        const auto branch = static_cast<InstructionIndex>(
            process_.operations.size());
        process_.operations.emplace_back(Jump { });
        const auto ascending_arm = static_cast<InstructionIndex>(
            process_.operations.size());
        process_.operations.emplace_back(CopyContainerRegister { result,
            lower_hir_vhdl_shaped_text(profile, text, left_bound, false) });
        const auto join = static_cast<InstructionIndex>(
            process_.operations.size());
        process_.operations.emplace_back(Jump { });
        const auto descending_arm = static_cast<InstructionIndex>(
            process_.operations.size());
        process_.operations.emplace_back(CopyContainerRegister { result,
            lower_hir_vhdl_shaped_text(profile, text, left_bound, true) });
        const auto end = static_cast<InstructionIndex>(
            process_.operations.size());
        process_.operations[branch] = Branch { ascending, ascending_arm,
            descending_arm, UnknownBranchPolicy::when_false };
        process_.operations[join] = Jump { end };
        return result;
    };
    const auto query = [&](const ContainerRegisterId shaped,
                           const VhdlShapedAttribute attribute,
                           const std::size_t width, const ValueDomain domain) {
        const auto destination = allocate_register(width, domain);
        process_.operations.emplace_back(VhdlShaped {
            VhdlShapedOperation::query,
            { },
            shaped,
            destination,
            { },
            { },
            { },
            0U,
            attribute,
            static_cast<std::uint32_t>(width),
            { },
        });
        return destination;
    };
    if (source.kind == semantic::vhdl::ExpressionKind::name) {
        const auto declaration_id = hir_referenced_declaration(value_id);
        // An object held as text whose initial value's bounds were known
        // only when it was evaluated keeps that value's index range
        // (6.4.2.4): its characters now, with the bounds and direction of
        // that value.
        const auto bounds = declaration_id && !hir_vhdl_text_bounds_.empty()
            ? hir_vhdl_text_bounds_.find(declaration_id->value())
            : hir_vhdl_text_bounds_.end();
        if (bounds != hir_vhdl_text_bounds_.end()) {
            const auto initial = bounds->second;
            const auto text = lower_hir_string_expression(value_id);
            if (!text) {
                return Result { std::optional<ContainerRegisterId> { } };
            }
            return Result { text_in_direction(*text,
                query(initial, VhdlShapedAttribute::left, 64U,
                    ValueDomain::Integer),
                query(initial, VhdlShapedAttribute::ascending, 1U,
                    ValueDomain::Boolean)) };
        }
    }
    // The left bound of the remaining STRING values held as text:
    // - a concatenation's is POSITIVE'LEFT (9.2.5);
    // - an object whose declared range has a static left bound and is
    //   ascending keeps that bound (5.3.2.2);
    // - the object a STD.TEXTIO.LINE designates, held as text, has the
    //   range its allocation gave (9.3.7) when the LINE has bounds
    //   registers (read at run time), else 1 to its length;
    // - the STRING result of a predefined attribute or of a function with
    //   no body here (TO_STRING and the other implicitly declared
    //   operations, 'IMAGE) has an index range this standard leaves
    //   unspecified (5.7), here 1 to its length.
    // - an object of an unconstrained STRING subtype held as text has the
    //   index range of its initial value (6.4.2.4), so that value's left
    //   bound by these rules.
    // Any other value has lost its bounds and cannot be shaped.
    const auto left_of = [&](const auto& self, const semantic::ExpressionId id,
                             const std::size_t depth)
        -> std::optional<std::int64_t> {
        constexpr std::size_t max_initial_values = 64U;
        const auto found = specialized_hir_unit_->find_expression(id);
        if (!found || found->vhdl == nullptr || depth > max_initial_values) {
            return std::nullopt;
        }
        const auto& node = *found->vhdl;
        const bool joined
            = ((node.kind == semantic::vhdl::ExpressionKind::binary
                   && node.operator_symbol == support::VhdlOperator::concat
                   && node.operands.size() == 2U)
                  || (node.kind == semantic::vhdl::ExpressionKind::concatenation
                      && !node.operands.empty()))
            && !node.resolved_declaration;
        if (joined) {
            return 1;
        }
        // MINIMUM and MAXIMUM return one of their operands (5.3.2.4), with
        // its own index range: read at run time below.
        if (hir_vhdl_string_extremum(id)) {
            return std::nullopt;
        }
        if (const auto subtype = hir_vhdl_expression_subtype(id)) {
            const auto range = std::ranges::find_if(subtype->constraints,
                [](const semantic::vhdl::RangeConstraint& constraint) {
                    return constraint.kind
                        == semantic::vhdl::RangeKind::array_index;
                });
            if (range != subtype->constraints.end() && !range->descending) {
                if (const auto bound = hir_range_left(*range)) {
                    return bound;
                }
            }
        }
        if (node.kind == semantic::vhdl::ExpressionKind::call
            && node.marker == support::ExpressionMarker::vhdl_dereference
            && node.operands.size() == 1U) {
            // A LINE's designated object has its own index range (9.3.7),
            // held in the LINE's bounds registers when the LINE has them
            // (read at run time below, KF-1217-69); else 1 to its length.
            if (const auto access = hir_vhdl_expression_subtype(
                    node.operands.front());
                access && hir_vhdl_textio_line_subtype(*access, node.scope)) {
                return hir_vhdl_line_bounds(id) != nullptr
                    ? std::nullopt
                    : std::optional<std::int64_t> { 1 };
            }
        }
        if (node.kind == semantic::vhdl::ExpressionKind::call
            && node.marker == support::ExpressionMarker::none) {
            const bool attribute = node.predefined_attribute.has_value();
            const auto resolution = attribute
                ? std::nullopt
                : resolve_hir_vhdl_function_call(id, hir_process_scope_, 0U);
            const auto declaration = resolution
                ? specialized_hir_unit_->find_declaration(resolution->body)
                : std::nullopt;
            const bool body = declaration && declaration->vhdl != nullptr
                && declaration->vhdl->callable
                && declaration->vhdl->callable->defined;
            if (attribute || !body) {
                return 1;
            }
            return std::nullopt;
        }
        if (node.kind == semantic::vhdl::ExpressionKind::name) {
            const auto declaration_id = hir_referenced_declaration(id);
            const auto declaration = declaration_id
                ? specialized_hir_unit_->find_declaration(*declaration_id)
                : std::nullopt;
            if (declaration && declaration->vhdl != nullptr
                && (declaration->vhdl->form
                        == semantic::vhdl::DeclarationForm::variable
                    || declaration->vhdl->form
                        == semantic::vhdl::DeclarationForm::constant)
                && declaration->vhdl->initializer
                && *declaration->vhdl->initializer != id
                && declaration->vhdl->subtype
                && std::ranges::none_of(declaration->vhdl->subtype->constraints,
                    [](const semantic::vhdl::RangeConstraint& constraint) {
                        return constraint.kind
                            == semantic::vhdl::RangeKind::array_index;
                    })) {
                return self(self, *declaration->vhdl->initializer, depth + 1U);
            }
        }
        return std::nullopt;
    };
    const std::optional<std::int64_t> left = concatenation
        ? std::optional<std::int64_t> { 1 }
        : left_of(left_of, value_id, 0U);
    // An object held as text whose index range is known only at run time:
    // a declared range whose bounds its elaboration evaluated (5.3.2.2,
    // 14.4.2.1), or an unconstrained formal's actual's (4.2.2.2), as the
    // readers of its 'LEFT and elements take it
    // (hir_vhdl_runtime_string_bounds).
    if (!left && !concatenation
        && (source.kind == semantic::vhdl::ExpressionKind::name
            || hir_vhdl_line_bounds(value_id) != nullptr)
        && hir_vhdl_runtime_string_prefix(value_id)) {
        const auto bounds = hir_vhdl_runtime_string_bounds(value_id);
        const auto base = bounds.constrained
            ? lower_hir_vhdl_string_index_base(bounds)
            : std::nullopt;
        if (base) {
            const auto text = lower_hir_string_expression(value_id);
            if (!text) {
                return Result { std::optional<ContainerRegisterId> { } };
            }
            if (!base->descending_register) {
                return Result { lower_hir_vhdl_shaped_text(
                    profile, *text, base->left, base->descending) };
            }
            const auto ascending = allocate_register(1U, ValueDomain::Boolean);
            process_.operations.emplace_back(
                UnaryNot { ascending, *base->descending_register });
            return Result { text_in_direction(*text, base->left, ascending) };
        }
    }
    // The result of MINIMUM or MAXIMUM: its evaluation records the chosen
    // operand's bounds (5.3.2.4).
    if (!left && !concatenation && hir_vhdl_string_extremum(value_id)) {
        const auto text = lower_hir_string_expression(value_id);
        const auto base = text ? lower_hir_vhdl_string_actual_base(value_id)
                               : std::nullopt;
        if (!base) {
            return Result { std::optional<ContainerRegisterId> { } };
        }
        if (!base->descending_register) {
            return Result { lower_hir_vhdl_shaped_text(
                profile, *text, base->left, base->descending) };
        }
        const auto ascending = allocate_register(1U, ValueDomain::Boolean);
        process_.operations.emplace_back(
            UnaryNot { ascending, *base->descending_register });
        return Result { text_in_direction(*text, base->left, ascending) };
    }
    // A slice, written or by a range attribute (8.5), of a STRING whose
    // range only run time gives (a formal's, a shaped formal's, a slice's):
    // the bounds its evaluation gives (audit r33 L1: `string(s(x'range))`;
    // r34 L3/L4: with s a function result's formal, of a slice of a slice).
    if (!left && !concatenation
        && (source.kind == semantic::vhdl::ExpressionKind::slice
            || (source.kind == semantic::vhdl::ExpressionKind::index
                && source.operands.size() == 2U
                && source.interpretation
                    == semantic::vhdl::Interpretation::slice))) {
        if (const auto base = lower_hir_vhdl_string_actual_base(value_id)) {
            const auto text = lower_hir_string_expression(value_id);
            if (!text) {
                return Result { std::optional<ContainerRegisterId> { } };
            }
            if (!base->descending_register) {
                return Result { lower_hir_vhdl_shaped_text(
                    profile, *text, base->left, base->descending) };
            }
            const auto ascending = allocate_register(1U, ValueDomain::Boolean);
            process_.operations.emplace_back(
                UnaryNot { ascending, *base->descending_register });
            return Result { text_in_direction(*text, base->left, ascending) };
        }
    }
    if (!left) {
        return (shaped_rejected("STRING value without its bounds"),
            Result { std::optional<ContainerRegisterId> { } });
    }
    // An aggregate operand of a concatenation takes the STRING type from
    // its context (9.3.3.3, 9.2.5), as for a STRING formal held as text.
    const auto context = hir_effective_vhdl_subtype(profile.subtype)
                             .value_or(profile.subtype);
    const auto text = lower_hir_string_expression(value_id,
        concatenation ? &context : nullptr);
    if (!text) {
        return Result { std::optional<ContainerRegisterId> { } };
    }
    return Result { lower_hir_vhdl_shaped_text(profile, *text, *left) };
}

std::optional<ContainerRegisterId> Lowerer::lower_hir_vhdl_shaped_open_rows(
    const HirVhdlShapedProfile& profile,
    const semantic::vhdl::Expression& aggregate,
    const frontend::SourceSpan& span)
{
    using frontend::ValueDomain;
    if (profile.outer_rank != 1U || profile.constraints.size() != 2U
        || !profile.members.empty() || !profile.inner.empty()
        || profile.element_width == 0U
        || aggregate.kind != semantic::vhdl::ExpressionKind::aggregate
        || aggregate.associations.size() != 1U
        || aggregate.associations.front().choices.size() != 1U) {
        return std::nullopt;
    }
    const auto choice = specialized_hir_unit_->find_expression(
        aggregate.associations.front().choices.front());
    if (!choice || choice->vhdl == nullptr
        || choice->vhdl->kind != semantic::vhdl::ExpressionKind::binary
        || choice->vhdl->range_direction
            == semantic::vhdl::WrittenRangeDirection::none
        || choice->vhdl->operands.size() != 2U) {
        return (shaped_rejected("open rows: choice"), std::nullopt);
    }
    // The row: every element of the aggregate is it, and its index range is
    // the element subtype of the value (5.3.2.2, 9.3.3.3).
    const auto row_profile = hir_vhdl_shaped_row_profile(profile);
    const auto row = lower_hir_vhdl_shaped_materialize(
        row_profile, aggregate.associations.front().value, span);
    if (!row) {
        return (shaped_rejected("open rows: row"), std::nullopt);
    }
    std::vector<RegisterId> outer;
    for (const auto bound : choice->vhdl->operands) {
        const auto lowered = lower_hir_expression(bound,
            hir_expression_width(bound, hir_process_scope_).value_or(32U));
        if (!lowered) {
            return std::nullopt;
        }
        const auto position = hir_vhdl_shaped_position(bound, *lowered);
        outer.push_back(register_width(position) == 64U ? position
                : resize_register(position, 64U, true));
    }
    const auto query = [&](const ContainerRegisterId value,
                           const VhdlShapedAttribute attribute) {
        const bool boolean = attribute == VhdlShapedAttribute::ascending;
        const auto width = boolean ? 1U : 64U;
        const auto destination = allocate_register(
            width, boolean ? ValueDomain::Boolean : ValueDomain::Integer);
        process_.operations.emplace_back(VhdlShaped {
            VhdlShapedOperation::query, { }, value, destination, { }, { },
            { }, 0U, attribute, static_cast<std::uint32_t>(width), { } });
        return destination;
    };
    const auto binary = [&](const BinaryOperator operation,
                            const RegisterId a, const RegisterId b,
                            const std::size_t width, const ValueDomain domain) {
        const auto destination = allocate_register(width, domain);
        process_.operations.emplace_back(Binary { operation, destination, a, b });
        return destination;
    };
    const auto row_left = query(*row, VhdlShapedAttribute::left);
    const auto row_right = query(*row, VhdlShapedAttribute::right);
    const auto row_length = query(*row, VhdlShapedAttribute::length);
    const auto row_ascending = query(*row, VhdlShapedAttribute::ascending);
    const bool outer_descending = choice->vhdl->range_direction
        == semantic::vhdl::WrittenRangeDirection::downto;
    const auto fill = load_hir_vhdl_shaped_element_default(profile);
    const auto result = allocate_container_register(profile.type);
    // The row's direction is known only at run time: one creation for each.
    const auto create = [&](const bool descending) {
        process_.operations.emplace_back(VhdlShaped {
            VhdlShapedOperation::create, result, { }, fill,
            std::vector<RegisterId> { outer[0], outer[1], row_left, row_right },
            std::vector<std::uint8_t> {
                static_cast<std::uint8_t>(outer_descending ? 1U : 0U),
                static_cast<std::uint8_t>(descending ? 1U : 0U) },
            profile.type, 0U, VhdlShapedAttribute::length, 0U, { } });
    };
    const auto direction_branch
        = static_cast<InstructionIndex>(process_.operations.size());
    process_.operations.emplace_back(Branch {
        row_ascending, 0U, 0U, UnknownBranchPolicy::when_false });
    const auto ascending_create
        = static_cast<InstructionIndex>(process_.operations.size());
    create(false);
    const auto created_jump
        = static_cast<InstructionIndex>(process_.operations.size());
    process_.operations.emplace_back(Jump { });
    const auto descending_create
        = static_cast<InstructionIndex>(process_.operations.size());
    create(true);
    const auto created = static_cast<InstructionIndex>(process_.operations.size());
    process_.operations[direction_branch] = Branch { row_ascending,
        ascending_create, descending_create, UnknownBranchPolicy::when_false };
    process_.operations[created_jump] = Jump { created };
    // Each element (outer position k) takes the row's elements in order.
    const auto outer_length = query(result, VhdlShapedAttribute::length);
    const auto one = load_integer(1, 64U, ValueDomain::Integer);
    const auto outer_position = allocate_register(64U, ValueDomain::Integer);
    process_.operations.emplace_back(LoadConstant {
        outer_position, unsigned_value(0U, 64U) });
    const auto inner_position = allocate_register(64U, ValueDomain::Integer);
    const auto outer_head
        = static_cast<InstructionIndex>(process_.operations.size());
    const auto outer_more = binary(BinaryOperator::less_signed, outer_position,
        outer_length, 1U, ValueDomain::Boolean);
    const auto outer_branch
        = static_cast<InstructionIndex>(process_.operations.size());
    process_.operations.emplace_back(Branch {
        outer_more, 0U, 0U, UnknownBranchPolicy::when_false });
    const auto outer_body
        = static_cast<InstructionIndex>(process_.operations.size());
    const auto outer_index = binary(outer_descending
            ? BinaryOperator::subtract_signed : BinaryOperator::add_signed,
        outer[0], outer_position, 64U, ValueDomain::Integer);
    process_.operations.emplace_back(LoadConstant {
        inner_position, unsigned_value(0U, 64U) });
    const auto inner_head
        = static_cast<InstructionIndex>(process_.operations.size());
    const auto inner_more = binary(BinaryOperator::less_signed, inner_position,
        row_length, 1U, ValueDomain::Boolean);
    const auto inner_branch
        = static_cast<InstructionIndex>(process_.operations.size());
    process_.operations.emplace_back(Branch {
        inner_more, 0U, 0U, UnknownBranchPolicy::when_false });
    const auto inner_body
        = static_cast<InstructionIndex>(process_.operations.size());
    const auto up = binary(BinaryOperator::add_signed, row_left,
        inner_position, 64U, ValueDomain::Integer);
    const auto down = binary(BinaryOperator::subtract_signed, row_left,
        inner_position, 64U, ValueDomain::Integer);
    const auto inner_index = allocate_register(64U, ValueDomain::Integer);
    process_.operations.emplace_back(ConditionalSelect {
        inner_index, row_ascending, up, down });
    const auto element = allocate_register(profile.element_width,
        shaped_scalar_domain(profile.element_domain));
    {
        VhdlShaped read;
        read.operation = VhdlShapedOperation::element_read;
        read.target = *row;
        read.source = *row;
        read.value = element;
        read.operands.push_back(inner_index);
        read.width = static_cast<std::uint32_t>(profile.element_width);
        process_.operations.emplace_back(std::move(read));
        VhdlShaped write;
        write.operation = VhdlShapedOperation::element_write;
        write.target = result;
        write.source = result;
        write.value = element;
        write.operands = { outer_index, inner_index };
        write.width = static_cast<std::uint32_t>(profile.element_width);
        process_.operations.emplace_back(std::move(write));
    }
    process_.operations.emplace_back(Binary { BinaryOperator::add_signed,
        inner_position, inner_position, one });
    process_.operations.emplace_back(Jump { inner_head });
    const auto outer_next
        = static_cast<InstructionIndex>(process_.operations.size());
    process_.operations.emplace_back(Binary { BinaryOperator::add_signed,
        outer_position, outer_position, one });
    process_.operations.emplace_back(Jump { outer_head });
    const auto end = static_cast<InstructionIndex>(process_.operations.size());
    process_.operations[outer_branch] = Branch {
        outer_more, outer_body, end, UnknownBranchPolicy::when_false };
    process_.operations[inner_branch] = Branch {
        inner_more, inner_body, outer_next, UnknownBranchPolicy::when_false };
    return result;
}

bool Lowerer::hir_vhdl_shaped_packed_rows(
    const HirVhdlShapedProfile& rows, const HirVhdlShapedProfile& packed)
{
    return rows.outer_rank == 1U && rows.constraints.size() == 2U
        && rows.members.empty() && rows.inner.empty()
        && packed.outer_rank == 0U && packed.constraints.size() == 1U
        && packed.members.empty() && packed.inner.size() == 1U
        && packed.leaf_width == rows.element_width;
}

void Lowerer::lower_hir_vhdl_shaped_packed_rows_copy(
    const ContainerRegisterId target, const ContainerRegisterId source,
    const ContainerRegisterId rows, const HirVhdlShapedProfile& packed,
    const frontend::SourceSpan& span)
{
    using frontend::ValueDomain;
    const auto binary = [&](const BinaryOperator operation, const RegisterId lhs,
                            const RegisterId rhs, const std::size_t width,
                            const ValueDomain domain) {
        const auto destination = allocate_register(width, domain);
        process_.operations.emplace_back(Binary { operation, destination, lhs, rhs });
        return destination;
    };
    const auto query = [&](const ContainerRegisterId container,
                           const std::uint32_t dimension,
                           const VhdlShapedAttribute attribute) {
        const auto destination = allocate_register(64U, ValueDomain::Integer);
        process_.operations.emplace_back(VhdlShaped {
            VhdlShapedOperation::query, { }, container, destination, { }, { },
            { }, dimension, attribute, 64U, { } });
        return destination;
    };
    const auto require = [&](const RegisterId lhs, const RegisterId rhs) {
        const auto same = binary(
            BinaryOperator::case_equal, lhs, rhs, 1U, ValueDomain::Bit2);
        const auto check = static_cast<InstructionIndex>(process_.operations.size());
        process_.operations.emplace_back(Branch {
            same, 0U, 0U, UnknownBranchPolicy::when_false });
        const auto mismatch = static_cast<InstructionIndex>(process_.operations.size());
        lower_hir_vhdl_statement_failure(
            "VHDL array length does not match its target's length", span,
            runtime::simir::RunTimeCheck::length);
        process_.operations[check] = Branch { same,
            static_cast<InstructionIndex>(process_.operations.size()), mismatch,
            UnknownBranchPolicy::when_false };
    };
    const auto zero = load_integer(0, 64U, ValueDomain::Integer);
    const auto one = load_integer(1, 64U, ValueDomain::Integer);
    const auto length = query(target, 0U, VhdlShapedAttribute::length);
    require(query(source, 0U, VhdlShapedAttribute::length), length);
    const auto bounds = [&](const ContainerRegisterId container) {
        return std::pair { query(container, 0U, VhdlShapedAttribute::left),
            binary(BinaryOperator::not_equal,
                query(container, 0U, VhdlShapedAttribute::ascending), zero, 1U,
                ValueDomain::Boolean) };
    };
    const auto to = bounds(target);
    const auto from = bounds(source);
    const auto row_length = query(rows, 1U, VhdlShapedAttribute::length);
    const auto packed_length = load_integer(
        static_cast<std::int64_t>(packed.element_width / packed.leaf_width), 64U,
        ValueDomain::Integer);
    const auto position = allocate_register(64U, ValueDomain::Integer);
    process_.operations.emplace_back(CopyRegister { position, zero });
    const auto head = static_cast<InstructionIndex>(process_.operations.size());
    const auto more = binary(BinaryOperator::less_signed, position, length, 1U,
        ValueDomain::Boolean);
    const auto branch = static_cast<InstructionIndex>(process_.operations.size());
    process_.operations.emplace_back(Branch {
        more, 0U, 0U, UnknownBranchPolicy::when_false });
    const auto body = static_cast<InstructionIndex>(process_.operations.size());
    // (Rows are compared only when there are some.)
    require(row_length, packed_length);
    const auto index_at = [&](const std::pair<RegisterId, RegisterId>& range) {
        const auto index = allocate_register(64U, ValueDomain::Integer);
        const auto up = binary(BinaryOperator::add_signed, range.first, position,
            64U, ValueDomain::Integer);
        const auto down = binary(BinaryOperator::subtract_signed, range.first,
            position, 64U, ValueDomain::Integer);
        process_.operations.emplace_back(
            ConditionalSelect { index, range.second, up, down });
        return index;
    };
    const auto row = allocate_register(packed.element_width, packed.element_domain);
    process_.operations.emplace_back(VhdlShaped {
        VhdlShapedOperation::element_read, source, source, row,
        { index_at(from) }, { }, { }, 0U, VhdlShapedAttribute::length,
        static_cast<std::uint32_t>(packed.element_width), { } });
    process_.operations.emplace_back(VhdlShaped {
        VhdlShapedOperation::element_write, target, target, row,
        { index_at(to) }, { }, { }, 0U, VhdlShapedAttribute::length,
        static_cast<std::uint32_t>(packed.element_width), { } });
    process_.operations.emplace_back(CopyRegister { position,
        binary(BinaryOperator::add_signed, position, one, 64U,
            ValueDomain::Integer) });
    process_.operations.emplace_back(Jump { head });
    process_.operations[branch] = Branch { more, body,
        static_cast<InstructionIndex>(process_.operations.size()),
        UnknownBranchPolicy::when_false };
}

ContainerRegisterId Lowerer::lower_hir_vhdl_shaped_open_packed_rows(
    const HirVhdlShapedProfile& profile, const ContainerRegisterId source,
    const HirVhdlShapedProfile& packed, const frontend::SourceSpan& span)
{
    using frontend::ValueDomain;
    const auto query = [&](const VhdlShapedAttribute attribute) {
        const bool boolean = attribute == VhdlShapedAttribute::ascending;
        const auto destination = allocate_register(boolean ? 1U : 64U,
            boolean ? ValueDomain::Boolean : ValueDomain::Integer);
        process_.operations.emplace_back(VhdlShaped {
            VhdlShapedOperation::query, { }, source, destination, { }, { }, { },
            0U, attribute, boolean ? 1U : 64U, { } });
        return destination;
    };
    const auto& inner = packed.inner.front();
    const std::vector<RegisterId> bounds { query(VhdlShapedAttribute::left),
        query(VhdlShapedAttribute::right),
        load_integer(inner.left, 64U, ValueDomain::Integer),
        load_integer(inner.right, 64U, ValueDomain::Integer) };
    const auto ascending = query(VhdlShapedAttribute::ascending);
    const auto fill = load_hir_vhdl_shaped_element_default(profile);
    const auto result = allocate_container_register(profile.type);
    // The outer direction is known only at run time: one creation for each.
    const auto create = [&](const bool descending) {
        process_.operations.emplace_back(VhdlShaped {
            VhdlShapedOperation::create, result, { }, fill, bounds,
            { static_cast<std::uint8_t>(descending ? 1U : 0U),
                static_cast<std::uint8_t>(inner.descending ? 1U : 0U) },
            profile.type, 0U, VhdlShapedAttribute::length, 0U, { } });
    };
    const auto branch = static_cast<InstructionIndex>(process_.operations.size());
    process_.operations.emplace_back(Branch { });
    const auto upward = static_cast<InstructionIndex>(process_.operations.size());
    create(false);
    const auto jump = static_cast<InstructionIndex>(process_.operations.size());
    process_.operations.emplace_back(Jump { });
    const auto downward = static_cast<InstructionIndex>(process_.operations.size());
    create(true);
    process_.operations[branch] = Branch { ascending, upward, downward,
        UnknownBranchPolicy::when_false };
    process_.operations[jump] = Jump {
        static_cast<InstructionIndex>(process_.operations.size()) };
    lower_hir_vhdl_shaped_packed_rows_copy(result, source, result, packed, span);
    return result;
}

std::optional<bool> Lowerer::lower_hir_vhdl_shaped_rows_aggregate(
    const ContainerRegisterId target, const HirVhdlShapedProfile& profile,
    const semantic::vhdl::Expression& aggregate)
{
    using frontend::ValueDomain;
    if (profile.outer_rank != 1U || profile.constraints.size() != 2U
        || !profile.members.empty() || !profile.inner.empty()
        || aggregate.associations.empty()) {
        return std::nullopt;
    }
    const auto& associations = aggregate.associations;
    const auto others_choice = [](const semantic::vhdl::AggregateAssociation& association) {
        return association.choice_marker == support::ExpressionMarker::vhdl_others_choice;
    };
    const auto sole_others = [&](const semantic::ExpressionId id) {
        const auto row = specialized_hir_unit_->find_expression(id);
        return row && row->vhdl != nullptr
            && row->vhdl->kind == semantic::vhdl::ExpressionKind::aggregate
            && row->vhdl->associations.size() == 1U
            && others_choice(row->vhdl->associations.front());
    };
    // A row `(others => e)` has the target's index range, known only there.
    if (std::ranges::any_of(associations,
            [&](const auto& association) { return sole_others(association.value); })) {
        return std::nullopt;
    }
    const bool has_others = others_choice(associations.back());
    const auto named = associations.size() - (has_others ? 1U : 0U);
    // The target positions of each association but `others`: from its
    // leftmost index, or its index values when `others` gives the aggregate
    // the target's range (9.3.3.3).
    std::vector<std::vector<std::int64_t>> places(named);
    const bool positional = associations.front().positional();
    std::int64_t count { };
    for (std::size_t at { }; at < named; ++at) {
        if (positional) {
            places[at].push_back(count++);
            continue;
        }
        for (const auto choice : associations[at].choices) {
            const auto node = specialized_hir_unit_->find_expression(choice);
            auto first = choice;
            auto last = choice;
            if (node && node->vhdl != nullptr && node->vhdl->range_direction
                    != semantic::vhdl::WrittenRangeDirection::none
                && node->vhdl->operands.size() == 2U) {
                const bool descending = node->vhdl->range_direction
                    == semantic::vhdl::WrittenRangeDirection::downto;
                first = node->vhdl->operands[descending ? 1U : 0U];
                last = node->vhdl->operands[descending ? 0U : 1U];
            }
            const auto low = hir_constant_integer(first);
            const auto high = hir_constant_integer(last);
            if (!low || !high || *high - *low >= 64) {
                return std::nullopt;
            }
            for (auto index = *low; index <= *high; ++index, ++count) {
                places[at].push_back(index);
            }
        }
    }
    if (!positional && !has_others) {
        auto lowest = std::numeric_limits<std::int64_t>::max();
        for (const auto& indices : places) {
            for (const auto index : indices) {
                lowest = std::min(lowest, index);
            }
        }
        for (auto& indices : places) {
            for (auto& index : indices) {
                index -= lowest;
            }
        }
    }
    // Every row's value before any row is written: a row may read the target.
    const auto span = hir_source_span(aggregate.source);
    const auto row_profile = hir_vhdl_shaped_row_profile(profile);
    std::vector<ContainerRegisterId> rows;
    for (const auto& association : associations) {
        const auto row = lower_hir_vhdl_shaped_materialize(
            row_profile, association.value, span);
        if (!row) {
            return shaped_rejected("rows aggregate: row");
        }
        rows.push_back(*row);
    }
    const auto binary = [&](const BinaryOperator operation, const RegisterId lhs,
                            const RegisterId rhs, const std::size_t width,
                            const ValueDomain domain) {
        const auto destination = allocate_register(width, domain);
        process_.operations.emplace_back(Binary { operation, destination, lhs, rhs });
        return destination;
    };
    const auto query = [&](const VhdlShapedAttribute attribute) {
        const auto destination = allocate_register(64U, ValueDomain::Integer);
        process_.operations.emplace_back(VhdlShaped {
            VhdlShapedOperation::query, { }, target, destination, { }, { },
            { }, 0U, attribute, 64U, { } });
        return destination;
    };
    const auto left = query(VhdlShapedAttribute::left);
    const auto length = query(VhdlShapedAttribute::length);
    const auto zero = load_integer(0, 64U, ValueDomain::Integer);
    const auto ascending = binary(BinaryOperator::not_equal,
        query(VhdlShapedAttribute::ascending), zero, 1U, ValueDomain::Boolean);
    const auto write = [&](const RegisterId index, const ContainerRegisterId row) {
        lower_hir_vhdl_shaped_row_copy(VhdlShaped {
            VhdlShapedOperation::element_write, target, target, { }, { index },
            { }, { }, 0U, VhdlShapedAttribute::length, 0U, { } },
            profile, row, span);
    };
    const auto index_at = [&](const RegisterId position) {
        const auto index = allocate_register(64U, ValueDomain::Integer);
        const auto up = binary(BinaryOperator::add_signed, left, position, 64U,
            ValueDomain::Integer);
        const auto down = binary(BinaryOperator::subtract_signed, left, position,
            64U, ValueDomain::Integer);
        process_.operations.emplace_back(
            ConditionalSelect { index, ascending, up, down });
        return index;
    };
    if (has_others) {
        const auto one = load_integer(1, 64U, ValueDomain::Integer);
        const auto position = allocate_register(64U, ValueDomain::Integer);
        process_.operations.emplace_back(CopyRegister { position, zero });
        const auto head = static_cast<InstructionIndex>(process_.operations.size());
        const auto more = binary(BinaryOperator::less_signed, position, length,
            1U, ValueDomain::Boolean);
        const auto branch = static_cast<InstructionIndex>(process_.operations.size());
        process_.operations.emplace_back(Branch {
            more, 0U, 0U, UnknownBranchPolicy::when_false });
        const auto body = static_cast<InstructionIndex>(process_.operations.size());
        write(index_at(position), rows.back());
        process_.operations.emplace_back(CopyRegister { position,
            binary(BinaryOperator::add_signed, position, one, 64U,
                ValueDomain::Integer) });
        process_.operations.emplace_back(Jump { head });
        process_.operations[branch] = Branch { more, body,
            static_cast<InstructionIndex>(process_.operations.size()),
            UnknownBranchPolicy::when_false };
    } else {
        // The aggregate has the target's length (10.6.2.1).
        const auto same = binary(BinaryOperator::case_equal, length,
            load_integer(count, 64U, ValueDomain::Integer), 1U, ValueDomain::Bit2);
        const auto check = static_cast<InstructionIndex>(process_.operations.size());
        process_.operations.emplace_back(Branch {
            same, 0U, 0U, UnknownBranchPolicy::when_false });
        const auto mismatch = static_cast<InstructionIndex>(process_.operations.size());
        lower_hir_vhdl_statement_failure(
            "VHDL array length does not match its target's length", span,
            runtime::simir::RunTimeCheck::length);
        process_.operations[check] = Branch { same,
            static_cast<InstructionIndex>(process_.operations.size()), mismatch,
            UnknownBranchPolicy::when_false };
    }
    for (std::size_t at { }; at < named; ++at) {
        for (const auto place : places[at]) {
            const auto position = load_integer(place, 64U, ValueDomain::Integer);
            write(has_others && !positional ? position : index_at(position), rows[at]);
        }
    }
    return true;
}

std::optional<std::optional<RegisterId>> Lowerer::lower_hir_vhdl_shaped_ordering(
    const semantic::vhdl::Expression& comparison,
    const frontend::SourceSpan& span)
{
    using frontend::ValueDomain;
    const auto& operands = comparison.operands;
    const auto lhs_profile = hir_vhdl_shaped_relation_profile(operands[0]);
    const auto rhs_profile = hir_vhdl_shaped_relation_profile(operands[1]);
    // A slice whose range only run time gives, of an object of static
    // length (8.5), is ordered as its own elements (KF-1217-80).
    const auto lhs_slice = lhs_profile
        ? std::nullopt
        : hir_vhdl_shaped_dynamic_slice(operands[0], true);
    const auto rhs_slice = rhs_profile
        ? std::nullopt
        : hir_vhdl_shaped_dynamic_slice(operands[1], true);
    if (!lhs_profile && !rhs_profile && !(lhs_slice && rhs_slice)) {
        return std::nullopt;
    }
    const auto& profile = lhs_profile ? *lhs_profile
        : rhs_profile                 ? *rhs_profile
                                      : *lhs_slice;
    // Scalar elements whose encodings order as their values: INTEGER
    // (signed), and BIT, BOOLEAN, CHARACTER (a STRING's elements) and the
    // other two-valued encodings (unsigned positions); STD_ULOGIC elements
    // order by their positions, U X 0 1 Z W L H - (16.7; audit r38 N7:
    // orderings of STD_LOGIC_VECTOR slices). REAL elements keep their own
    // lowerings.
    const bool logic9 = profile.element_domain == ValueDomain::Logic9;
    if (profile.constraints.size() != 1U || profile.outer_rank != 0U
        || !profile.members.empty() || profile.element_width == 0U
        || (logic9 && profile.element_width != 1U)
        || (profile.element_domain != ValueDomain::Integer
            && profile.element_domain != ValueDomain::Bit2
            && profile.element_domain != ValueDomain::Boolean
            && profile.element_domain != ValueDomain::String && !logic9)
        || hir_vhdl_subtype_is_real(profile.element_subtype)) {
        return std::nullopt;
    }
    const auto container = [&](const std::size_t index,
                               const std::optional<HirVhdlShapedProfile>& own)
        -> std::optional<ContainerRegisterId> {
        // (A slice of a function's result whose range only run time gives:
        // the call evaluated and sliced, audit r38 N8.)
        if (own && hir_vhdl_shaped_call_result_slice(operands[index])
            && !hir_expression_width(operands[index], hir_process_scope_)) {
            return lower_hir_vhdl_shaped_materialize(*own, operands[index], span);
        }
        if (own) {
            const auto value = lower_hir_vhdl_shaped_container(
                operands[index], span);
            return value ? std::optional { value->first } : std::nullopt;
        }
        if (index == 0U ? lhs_slice.has_value() : rhs_slice.has_value()) {
            return lower_hir_vhdl_shaped_dynamic_slice(operands[index], span);
        }
        return lower_hir_vhdl_shaped_materialize(
            profile, operands[index], span);
    };
    const auto lhs = container(0U, lhs_profile);
    const auto rhs = lhs ? container(1U, rhs_profile) : std::nullopt;
    if (!lhs || !rhs) {
        return std::optional<std::optional<RegisterId>> {
            std::optional<RegisterId> { } };
    }
    using Operation = semantic::vhdl::PredefinedOperation;
    const auto operation = predefined_array_operation(comparison);
    const bool swap = operation == Operation::gt || operation == Operation::ge;
    const bool inclusive
        = operation == Operation::le || operation == Operation::ge;
    const auto left = swap ? *rhs : *lhs;
    const auto right = swap ? *lhs : *rhs;
    const auto query = [&](const ContainerRegisterId value,
                           const VhdlShapedAttribute attribute) {
        const bool boolean = attribute == VhdlShapedAttribute::ascending;
        const auto width = boolean ? 1U : 64U;
        const auto destination = allocate_register(
            width, boolean ? ValueDomain::Boolean : ValueDomain::Integer);
        process_.operations.emplace_back(VhdlShaped {
            VhdlShapedOperation::query,
            { },
            value,
            destination,
            { },
            { },
            { },
            0U,
            attribute,
            static_cast<std::uint32_t>(width),
            { },
        });
        return destination;
    };
    const auto binary = [&](const BinaryOperator operation,
                            const RegisterId a, const RegisterId b,
                            const std::size_t width, const ValueDomain domain) {
        const auto destination = allocate_register(width, domain);
        process_.operations.emplace_back(Binary { operation, destination, a, b });
        return destination;
    };
    const auto left_length = query(left, VhdlShapedAttribute::length);
    const auto right_length = query(right, VhdlShapedAttribute::length);
    const auto left_bound = query(left, VhdlShapedAttribute::left);
    const auto right_bound = query(right, VhdlShapedAttribute::left);
    const auto left_ascending = query(left, VhdlShapedAttribute::ascending);
    const auto right_ascending = query(right, VhdlShapedAttribute::ascending);
    // When every common element is equal, the lengths decide.
    const auto result = allocate_register(1U, ValueDomain::Bit2);
    if (inclusive) {
        const auto longer = binary(BinaryOperator::less_signed, right_length,
            left_length, 1U, ValueDomain::Bit2);
        process_.operations.emplace_back(UnaryNot { result, longer });
    } else {
        process_.operations.emplace_back(CopyRegister { result,
            binary(BinaryOperator::less_signed, left_length, right_length,
                1U, ValueDomain::Bit2) });
    }
    const auto shorter = binary(BinaryOperator::less_signed, left_length,
        right_length, 1U, ValueDomain::Bit2);
    const auto count = allocate_register(64U, ValueDomain::Integer);
    process_.operations.emplace_back(ConditionalSelect {
        count, shorter, left_length, right_length });
    const auto position = allocate_register(64U, ValueDomain::Integer);
    process_.operations.emplace_back(LoadConstant {
        position, unsigned_value(0U, 64U) });
    const auto one = load_integer(1, 64U, ValueDomain::Integer);
    const auto index_of = [&](const RegisterId bound,
                              const RegisterId ascending) {
        const auto up = binary(BinaryOperator::add_signed, bound, position,
            64U, ValueDomain::Integer);
        const auto down = binary(BinaryOperator::subtract_signed, bound,
            position, 64U, ValueDomain::Integer);
        const auto index = allocate_register(64U, ValueDomain::Integer);
        process_.operations.emplace_back(ConditionalSelect {
            index, ascending, up, down });
        return index;
    };
    const auto element = [&](const ContainerRegisterId value,
                             const RegisterId index) {
        const auto destination = allocate_register(profile.element_width,
            shaped_scalar_domain(profile.element_domain));
        VhdlShaped operation;
        operation.operation = VhdlShapedOperation::element_read;
        operation.target = value;
        operation.source = value;
        operation.value = destination;
        operation.operands.push_back(index);
        operation.width = static_cast<std::uint32_t>(profile.element_width);
        process_.operations.emplace_back(std::move(operation));
        return destination;
    };
    const auto head = static_cast<InstructionIndex>(process_.operations.size());
    const auto more = binary(BinaryOperator::less_signed, position, count,
        1U, ValueDomain::Boolean);
    const auto loop_branch
        = static_cast<InstructionIndex>(process_.operations.size());
    process_.operations.emplace_back(Branch {
        more, 0U, 0U, UnknownBranchPolicy::when_false });
    const auto body = static_cast<InstructionIndex>(process_.operations.size());
    // A STD_ULOGIC element's position (16.7): the literal it equals.
    const auto ordinal = [&](const RegisterId value) {
        return lower_hir_vhdl_logic9_positions(value);
    };
    auto left_element = element(left,
        index_of(left_bound, left_ascending));
    auto right_element = element(right,
        index_of(right_bound, right_ascending));
    if (logic9) {
        left_element = ordinal(left_element);
        right_element = ordinal(right_element);
    }
    const auto less = binary(
        profile.element_domain == ValueDomain::Integer
            ? BinaryOperator::less_signed
            : BinaryOperator::less_unsigned,
        left_element, right_element, 1U, ValueDomain::Bit2);
    const auto equal = binary(BinaryOperator::equal, left_element,
        right_element, 1U, ValueDomain::Boolean);
    const auto equal_branch
        = static_cast<InstructionIndex>(process_.operations.size());
    process_.operations.emplace_back(Branch {
        equal, 0U, 0U, UnknownBranchPolicy::when_false });
    // The first unequal element decides.
    const auto differ = static_cast<InstructionIndex>(process_.operations.size());
    process_.operations.emplace_back(CopyRegister { result, less });
    const auto leave = static_cast<InstructionIndex>(process_.operations.size());
    process_.operations.emplace_back(Jump { });
    const auto next = static_cast<InstructionIndex>(process_.operations.size());
    process_.operations.emplace_back(Binary { BinaryOperator::add_signed,
        position, position, one });
    process_.operations.emplace_back(Jump { head });
    const auto end = static_cast<InstructionIndex>(process_.operations.size());
    process_.operations[loop_branch] = Branch {
        more, body, end, UnknownBranchPolicy::when_false };
    process_.operations[equal_branch] = Branch {
        equal, next, differ, UnknownBranchPolicy::when_false };
    process_.operations[leave] = Jump { end };
    const auto boolean = allocate_register(1U, ValueDomain::Boolean);
    process_.operations.emplace_back(CopyRegister { boolean, result });
    return std::optional<std::optional<RegisterId>> { boolean };
}

bool Lowerer::hir_vhdl_runtime_shaped_argument(
    const semantic::ExpressionId argument) const
{
    // A call whose result has the bounds of the value its function returns
    // (IEEE 1076-2008 4.2.1), or a conversion of one (9.3.6), with no static
    // length: a native lowering of a package subprogram that needs the
    // argument's length leaves the call to the package's body, whose
    // formal takes the argument's bounds when the call runs (4.2.2.2).
    if (specialized_hir_unit_ == nullptr
        || hir_expression_width(argument, hir_process_scope_)
        || hir_vhdl_null_value(argument)) {
        return false;
    }
    return hir_vhdl_shaped_call_profile(argument).has_value()
        || hir_vhdl_shaped_conversion(argument).has_value();
}

std::optional<std::pair<semantic::ExpressionId, Lowerer::HirVhdlShapedProfile>>
Lowerer::hir_vhdl_shaped_conversion(
    const semantic::ExpressionId expression_id) const
{
    // A type conversion to an unconstrained array type has the bounds of
    // its operand (IEEE 1076-2008 9.3.6); of an operand whose bounds are
    // known only at run time (a shaped object, a shaped call result) whose
    // elements the target holds alike, it is that value.
    const auto expression = specialized_hir_unit_ != nullptr
        ? specialized_hir_unit_->find_expression(expression_id)
        : std::nullopt;
    if (!expression || expression->vhdl == nullptr
        || expression->vhdl->kind != semantic::vhdl::ExpressionKind::call
        || expression->vhdl->operands.size() != 1U
        || expression->vhdl->marker != support::ExpressionMarker::none
        // An attribute name is no conversion (typing stored which it is).
        || expression->vhdl->predefined_attribute
        || expression->vhdl->user_attribute_value) {
        return std::nullopt;
    }
    const auto target = hir_referenced_declaration(expression_id);
    const auto declaration = target
        ? specialized_hir_unit_->find_declaration(*target)
        : std::nullopt;
    std::optional<semantic::vhdl::SubtypeIndication> target_subtype;
    if (declaration && declaration->vhdl != nullptr
        && (declaration->vhdl->form == semantic::vhdl::DeclarationForm::type
            || declaration->vhdl->form
                == semantic::vhdl::DeclarationForm::subtype)
        && declaration->vhdl->subtype) {
        target_subtype = *declaration->vhdl->subtype;
    } else if (!declaration
        && expression->vhdl->type.kind
            == semantic::vhdl::TypeIdentity::Kind::standard
        && expression->vhdl->referenced_name
        && expression->vhdl->referenced_name->analyzed
        && expression->vhdl->referenced_name->standard
            == expression->vhdl->type.standard) {
        // A conversion to a STD.STANDARD type (16.3: BIT_VECTOR, STRING,
        // ...), whose type mark analysis stored as that STANDARD row
        // rather than as a declaration (12.3): the STANDARD subtype of the
        // type typing gave the conversion (F-K-V180).
        target_subtype = semantic::vhdl::standard_subtype(
            expression->vhdl->type.standard);
    }
    if (!target_subtype) {
        return std::nullopt;
    }
    const auto effective = hir_effective_vhdl_subtype(*target_subtype);
    if (!effective || !effective->unconstrained) {
        if (support::trace_enabled(support::TraceChannel::hir_lower_failures)
            && !declaration) {
            support::trace(support::TraceChannel::hir_lower_failures,
                "vhdl shaped conversion "
                    + std::to_string(expression_id.value())
                    + ": STANDARD target subtype "
                    + (effective ? "constrained" : "not effective"));
        }
        return std::nullopt;
    }
    const auto operand = expression->vhdl->operands.front();
    auto profile = hir_vhdl_shaped_call_profile(operand);
    if (!profile) {
        profile = hir_vhdl_shaped_value_profile(operand);
    }
    // A slice of an object of static bounds by run-time ones (`na(v(1 to
    // n))`, `to_integer(unsigned(s(n downto 1)))`, 8.5); one of static
    // length stays on the static path.
    if (!profile) {
        profile = hir_vhdl_shaped_dynamic_slice(operand, true);
    }
    // A STRING held as text whose bounds are known only at run time,
    // converted to another array of CHARACTER: the target's profile, with
    // the operand's characters and bounds (9.3.6, F-K-V180). The target is
    // tested first: whether the operand is a STRING is asked only of a
    // conversion to an array of CHARACTER (F-K-V174P2: asking it of every
    // conversion without a shaped operand, `std_logic_vector(f(x))`,
    // derived each call's result subtype), except when the failure
    // channel records why a STRING operand was not taken.
    std::optional<HirVhdlShapedProfile> text_target;
    const bool character_target = !profile
        && (text_target = hir_vhdl_shaped_open_profile(*effective, true))
        && hir_vhdl_shaped_character_array(*text_target);
    if (!profile
        && (character_target
            || support::trace_enabled(
                support::TraceChannel::hir_lower_failures))
        && hir_expression_is_string(operand, hir_process_scope_)
        && !hir_expression_width(operand, hir_process_scope_)) {
        if (character_target) {
            return std::pair { operand, std::move(*text_target) };
        }
        if (support::trace_enabled(support::TraceChannel::hir_lower_failures)) {
            support::trace(support::TraceChannel::hir_lower_failures,
                "vhdl shaped conversion "
                    + std::to_string(expression_id.value())
                    + ": STRING operand, target profile "
                    + (text_target ? "no one-dimensional array of CHARACTER"
                                   : "none"));
        }
        return std::nullopt;
    }
    const auto converted = profile
        ? hir_vhdl_shaped_open_profile(*effective, true)
        : std::nullopt;
    if (!converted || profile->constraints.size() != 1U
        || converted->constraints.size() != 1U
        || profile->outer_rank != 0U || converted->outer_rank != 0U
        || !profile->members.empty() || !converted->members.empty()
        || converted->type != profile->type) {
        return std::nullopt;
    }
    return std::pair { operand, std::move(*profile) };
}

void Lowerer::emit_hir_vhdl_shaped_conversion_check(
    const semantic::ExpressionId conversion, const ContainerRegisterId value,
    const HirVhdlShapedProfile& profile, const frontend::SourceSpan& span)
{
    using frontend::ValueDomain;
    const auto target = hir_referenced_declaration(conversion);
    const auto declaration = target
        ? specialized_hir_unit_->find_declaration(*target) : std::nullopt;
    const auto element_of = [&](const semantic::vhdl::SubtypeIndication& array)
        -> std::optional<semantic::vhdl::SubtypeIndication> {
        const auto* definition = array.type_mark.target.valid()
            ? semantic::vhdl_base_type_definition(
                  *specialized_hir_unit_, array.type_mark.target)
            : nullptr;
        return definition != nullptr && definition->element_subtype
            ? std::optional { *definition->element_subtype } : std::nullopt;
    };
    const auto declared = declaration && declaration->vhdl != nullptr
            && declaration->vhdl->subtype
        ? element_of(*declaration->vhdl->subtype) : std::nullopt;
    if (!declared || profile.element_width == 0U || profile.element_width > 64U) {
        return;
    }
    const auto given = element_of(profile.subtype).value_or(profile.element_subtype);
    const auto bounds
        = hir_vhdl_element_bounds(*declared, &given, profile.element_width);
    if (!bounds) {
        return;
    }
    const auto binary = [&](const BinaryOperator operation, const RegisterId lhs,
                            const RegisterId rhs, const std::size_t width,
                            const ValueDomain domain) {
        const auto destination = allocate_register(width, domain);
        process_.operations.emplace_back(Binary { operation, destination, lhs, rhs });
        return destination;
    };
    const auto query = [&](const VhdlShapedAttribute attribute) {
        const auto destination = allocate_register(64U, ValueDomain::Integer);
        process_.operations.emplace_back(VhdlShaped {
            VhdlShapedOperation::query, { }, value, destination, { }, { }, { },
            0U, attribute, 64U, { } });
        return destination;
    };
    const auto zero = load_integer(0, 64U, ValueDomain::Integer);
    const auto one = load_integer(1, 64U, ValueDomain::Integer);
    const auto left = query(VhdlShapedAttribute::left);
    const auto length = query(VhdlShapedAttribute::length);
    const auto ascending = binary(BinaryOperator::not_equal,
        query(VhdlShapedAttribute::ascending), zero, 1U, ValueDomain::Boolean);
    const auto position = allocate_register(64U, ValueDomain::Integer);
    process_.operations.emplace_back(CopyRegister { position, zero });
    const auto head = static_cast<InstructionIndex>(process_.operations.size());
    const auto more = binary(
        BinaryOperator::less_signed, position, length, 1U, ValueDomain::Boolean);
    const auto branch = static_cast<InstructionIndex>(process_.operations.size());
    process_.operations.emplace_back(Branch { });
    const auto body = static_cast<InstructionIndex>(process_.operations.size());
    const auto up = binary(
        BinaryOperator::add_signed, left, position, 64U, ValueDomain::Integer);
    const auto down = binary(BinaryOperator::subtract_signed, left, position, 64U,
        ValueDomain::Integer);
    const auto index = allocate_register(64U, ValueDomain::Integer);
    process_.operations.emplace_back(
        ConditionalSelect { index, ascending, up, down });
    const auto element = allocate_register(profile.element_width,
        shaped_scalar_domain(profile.element_domain));
    process_.operations.emplace_back(VhdlShaped {
        VhdlShapedOperation::element_read, value, value, element, { index }, { },
        { }, 0U, VhdlShapedAttribute::length,
        static_cast<std::uint32_t>(profile.element_width), { } });
    emit_hir_vhdl_element_bounds_check(
        element, *bounds, runtime_source_location(span));
    process_.operations.emplace_back(CopyRegister { position,
        binary(BinaryOperator::add_signed, position, one, 64U,
            ValueDomain::Integer) });
    process_.operations.emplace_back(Jump { head });
    process_.operations[branch] = Branch { more, body,
        static_cast<InstructionIndex>(process_.operations.size()),
        UnknownBranchPolicy::when_false };
}

std::optional<Lowerer::HirVhdlShapedProfile>
Lowerer::hir_vhdl_shaped_value_profile(
    const semantic::ExpressionId expression_id) const
{
    auto& memo = hir_vhdl_shaped_query_memo_;
    const auto key = hir_vhdl_shaped_query_memo_key(expression_id);
    if (const auto found = memo.profiles.find(key); found != memo.profiles.end()) {
        return found->second;
    }
    const HirVhdlShapedQueryScope scope { memo };
    auto result = compute_hir_vhdl_shaped_value_profile(expression_id);
    memo.profiles.insert_or_assign(key, result);
    return result;
}

std::optional<Lowerer::HirVhdlShapedProfile>
Lowerer::hir_vhdl_shaped_relation_profile(
    const semantic::ExpressionId expression_id) const
{
    if (auto profile = hir_vhdl_shaped_value_profile(expression_id)) {
        return profile;
    }
    if (hir_expression_width(expression_id, hir_process_scope_)) {
        return std::nullopt;
    }
    // `T'(f(n))` of an unconstrained mark is the call's value (9.3.5).
    if (const auto operand = hir_vhdl_qualified_operand_value(expression_id)) {
        return hir_vhdl_shaped_relation_profile(*operand);
    }
    auto call = hir_vhdl_shaped_call_profile(expression_id);
    if (!call || call->constraints.size() != 1U || call->outer_rank != 0U
        || !call->members.empty() || call->element_width == 0U
        || call->element_domain == frontend::ValueDomain::String) {
        return std::nullopt;
    }
    return call;
}

std::optional<Lowerer::HirVhdlShapedProfile>
Lowerer::compute_hir_vhdl_shaped_value_profile(
    const semantic::ExpressionId expression_id) const
{
    if (!hir_vhdl_shaped_active()) {
        // A conversion of a call whose result is shaped is shaped wherever
        // it is evaluated (9.3.6, 4.2.1).
        if (const auto conversion = hir_vhdl_shaped_conversion(expression_id)) {
            return conversion->second;
        }
        // So is a NUMERIC_STD result of a length known only at run time
        // (TO_UNSIGNED(x, n)), and a concatenation with a slice whose bounds
        // are known only then (9.2.5, 8.5).
        if (!hir_vhdl_shaped_runtime_value(expression_id)) {
            return std::nullopt;
        }
    } else if (const auto* local = hir_vhdl_shaped_name(expression_id)) {
        return local->profile;
    }
    // A slice of a function's result whose range only its value gives
    // (audit r36 O3): the result's profile.
    if (auto sliced = hir_vhdl_shaped_call_result_slice(expression_id)) {
        return sliced;
    }
    // A NUMERIC_STD or NUMERIC_BIT function whose result's length is known
    // only when it is evaluated: the body's RESULT (16.8.5, G.2).
    if (const auto numeric = hir_vhdl_shaped_numeric(expression_id)) {
        if (numeric->relation) {
            return std::nullopt;
        }
        return numeric->profile;
    }
    // A STD_LOGIC_1164 vector conversion of such a value (16.7).
    if (auto logic = hir_vhdl_shaped_logic_conversion(expression_id)) {
        return std::move(logic->profile);
    }
    if (const auto row = hir_vhdl_shaped_row(expression_id)) {
        return hir_vhdl_shaped_row_profile(row->local->profile);
    }
    const auto expression = specialized_hir_unit_->find_expression(expression_id);
    if (!expression || expression->vhdl == nullptr) {
        return std::nullopt;
    }
    const auto& source = *expression->vhdl;
    if (source.kind == semantic::vhdl::ExpressionKind::call
        && source.marker == support::ExpressionMarker::vhdl_qualified
        && source.operands.size() == 1U) {
        return hir_vhdl_shaped_value_profile(source.operands.front());
    }
    if (auto logical = hir_vhdl_shaped_logical_profile(expression_id)) {
        return logical;
    }
    if (auto ranged = hir_vhdl_shaped_range_aggregate_profile(expression_id)) {
        return ranged;
    }
    // A slice of a shaped one-dimensional object has the object's element
    // type and the slice's own index range, known when it is evaluated
    // (IEEE 1076-2008 8.5).
    if (const auto slice = hir_vhdl_shaped_slice(expression_id)) {
        return slice->local->profile;
    }
    if (const auto conversion = hir_vhdl_shaped_conversion(expression_id)) {
        return conversion->second;
    }
    // `(l to r => e)` with bounds known only at run time, in a context that
    // gives its type.
    if (hir_vhdl_shaped_context_profile_
        && source.kind == semantic::vhdl::ExpressionKind::aggregate
        && hir_vhdl_single_dynamic_range_aggregate(source)) {
        const auto choice = specialized_hir_unit_->find_expression(
            source.associations.front().choices.front());
        if (choice && choice->vhdl != nullptr
            && ((choice->vhdl->kind == semantic::vhdl::ExpressionKind::binary
                    && choice->vhdl->operands.size() == 2U)
                || hir_vhdl_shaped_range_choice_prefix(*choice->vhdl))) {
            return hir_vhdl_shaped_context_profile_;
        }
    }
    if ((source.kind == semantic::vhdl::ExpressionKind::binary
            && source.operator_symbol == support::VhdlOperator::concat
            && source.operands.size() == 2U)
        || (source.kind == semantic::vhdl::ExpressionKind::concatenation
            && !source.operands.empty())) {
        for (const auto operand : source.operands) {
            if (auto profile = hir_vhdl_shaped_value_profile(operand);
                profile && profile->constraints.size() == 1U) {
                return profile;
            }
            if (auto profile = hir_vhdl_shaped_dynamic_slice(operand, true)) {
                return profile;
            }
            if (auto profile = hir_vhdl_shaped_concatenation_call(operand)) {
                return profile;
            }
        }
    }
    return std::nullopt;
}

Lowerer::HirPackedRange Lowerer::hir_vhdl_shaped_packed_range(
    const HirVhdlShapedProfile& profile,
    const semantic::ExpressionId value_id,
    const std::size_t width) const
{
    const auto value = specialized_hir_unit_->find_expression(value_id);
    semantic::vhdl::Declaration inferred_value;
    inferred_value.scope = value && value->vhdl != nullptr
        ? value->vhdl->scope : semantic::ScopeId { };
    inferred_value.form = semantic::vhdl::DeclarationForm::constant;
    inferred_value.subtype = profile.subtype;
    std::erase_if(inferred_value.subtype->constraints, [](const auto& constraint) {
        return constraint.kind == semantic::vhdl::RangeKind::array_index;
    });
    inferred_value.subtype->unconstrained = true;
    inferred_value.initializer = value_id;
    if (const auto range = hir_vhdl_unconstrained_constant_range(
            inferred_value, width, hir_process_scope_)) {
        return *range;
    }
    const auto count = profile.element_width == 0U
        ? std::size_t { } : width / profile.element_width;
    return HirPackedRange { 0, static_cast<std::int64_t>(count) - 1, false };
}

std::optional<std::pair<ContainerRegisterId, Lowerer::HirVhdlShapedProfile>>
Lowerer::lower_hir_vhdl_shaped_container(
    const semantic::ExpressionId expression_id,
    const frontend::SourceSpan& span)
{
    if (const auto* local = hir_vhdl_shaped_name(expression_id)) {
        auto bound = bind_hir_vhdl_shaped(*local, span);
        if (!bound) {
            return std::nullopt;
        }
        return std::pair { bound->local.container, bound->local.profile };
    }
    if (auto row = hir_vhdl_shaped_row(expression_id)) {
        const auto bound = bind_hir_vhdl_shaped(*row->local, span);
        if (!bound) {
            return std::nullopt;
        }
        row->local = &bound->local;
        auto operation = lower_hir_vhdl_shaped_access(
            *row, VhdlShapedOperation::element_read);
        if (!operation) {
            return std::nullopt;
        }
        auto profile = hir_vhdl_shaped_row_profile(bound->local.profile);
        const auto result = allocate_container_register(profile.type);
        operation->target = result;
        process_.operations.emplace_back(std::move(*operation));
        return std::pair { result, std::move(profile) };
    }
    // A slice of a shaped object: a value with the slice's own index range
    // (8.5), each bound checked against the prefix's when it is evaluated.
    if (auto slice = hir_vhdl_shaped_slice(expression_id)) {
        const auto bound = bind_hir_vhdl_shaped(*slice->local, span);
        if (!bound) {
            return std::nullopt;
        }
        slice->local = &bound->local;
        auto operation = lower_hir_vhdl_shaped_slice(
            *slice, VhdlShapedOperation::slice);
        if (!operation) {
            return std::nullopt;
        }
        auto profile = bound->local.profile;
        const auto result = allocate_container_register(profile.type);
        operation->target = result;
        operation->type = profile.type;
        emplace_hir_vhdl_shaped_slice(std::move(*operation));
        return std::pair { result, std::move(profile) };
    }
    const auto expression = specialized_hir_unit_->find_expression(expression_id);
    if (!expression || expression->vhdl == nullptr) {
        return std::nullopt;
    }
    const auto& source = *expression->vhdl;
    if (source.kind == semantic::vhdl::ExpressionKind::call
        && source.marker == support::ExpressionMarker::vhdl_qualified
        && source.operands.size() == 1U) {
        return lower_hir_vhdl_shaped_container(source.operands.front(), span);
    }
    // A logical operator of arrays (9.2.2).
    if (auto logical = hir_vhdl_shaped_logical_profile(expression_id)) {
        const auto container
            = lower_hir_vhdl_shaped_logical(expression_id, *logical, span);
        if (!container) {
            return std::nullopt;
        }
        return std::pair { *container, std::move(*logical) };
    }
    // `(a to b => e)`: a value of the choice's range, each element e
    // (9.3.3.3); the bounds and e are evaluated here.
    if (auto ranged = hir_vhdl_shaped_range_aggregate_profile(expression_id)) {
        const auto container
            = lower_hir_vhdl_shaped_range_aggregate(expression_id, *ranged);
        if (!container) {
            return std::nullopt;
        }
        return std::pair { *container, std::move(*ranged) };
    }
    // A NUMERIC_STD or NUMERIC_BIT function of run-time length (16.8.5).
    if (auto numeric = hir_vhdl_shaped_numeric(expression_id);
        numeric && !numeric->relation) {
        const auto container = lower_hir_vhdl_shaped_numeric(expression_id,
            *numeric, span, nullptr);
        if (!container) {
            return std::nullopt;
        }
        return std::pair { *container, std::move(numeric->profile) };
    }
    // A STD_LOGIC_1164 vector conversion or mapping of such a value (16.7).
    if (auto logic = hir_vhdl_shaped_logic_conversion(expression_id)) {
        const auto container
            = lower_hir_vhdl_shaped_logic_conversion(*logic, span);
        if (!container) {
            return std::nullopt;
        }
        return std::pair { *container, std::move(logic->profile) };
    }
    // A slice whose bounds are known only at run time of an object of
    // static length (8.5).
    if (const auto slice = hir_vhdl_shaped_dynamic_slice(expression_id, true)) {
        const auto container = lower_hir_vhdl_shaped_dynamic_slice(
            expression_id, span);
        if (!container) {
            return std::nullopt;
        }
        return std::pair { *container, *slice };
    }
    // A call whose result has the bounds of the value it returns (4.2.1).
    if (auto call = hir_vhdl_shaped_call_profile(expression_id)) {
        const auto container = lower_hir_vhdl_shaped_call(expression_id, *call);
        if (!container) {
            return std::nullopt;
        }
        return std::pair { *container, std::move(*call) };
    }
    // A conversion keeps its operand's elements and bounds (9.3.6); a
    // STRING operand held as text gives them as a STRING value does, a
    // shaped one (a shaped formal or a slice of one, KF-1217-63) as its
    // container does.
    if (const auto conversion = hir_vhdl_shaped_conversion(expression_id)) {
        // Each element of the result belongs to the target's element subtype
        // (9.3.6).
        const auto checked = [&](auto converted) {
            if (converted) {
                emit_hir_vhdl_shaped_conversion_check(
                    expression_id, converted->first, converted->second, span);
            }
            return converted;
        };
        const bool string_operand
            = hir_expression_is_string(conversion->first, hir_process_scope_);
        const auto text = string_operand
            ? lower_hir_vhdl_shaped_string_value(
                  conversion->second, conversion->first, span, true)
            : std::nullopt;
        if (string_operand && !text
            && hir_vhdl_shaped_value_profile(conversion->first)) {
            return checked(lower_hir_vhdl_shaped_container(conversion->first, span));
        }
        if (string_operand) {
            if (!text || !*text) {
                if (support::trace_enabled(
                        support::TraceChannel::hir_lower_failures)) {
                    support::trace(support::TraceChannel::hir_lower_failures,
                        "vhdl shaped conversion "
                            + std::to_string(expression_id.value())
                            + ": STRING operand not lowered as a shaped "
                              "value"
                            + (text ? " (failed)" : " (not a STRING value)"));
                }
                return std::nullopt;
            }
            return checked(std::optional { std::pair { **text, conversion->second } });
        }
        return checked(lower_hir_vhdl_shaped_container(conversion->first, span));
    }
    if (source.kind == semantic::vhdl::ExpressionKind::aggregate) {
        // `(l to r => e)`: every element of the range is e (9.3.3.3).
        auto profile = hir_vhdl_shaped_value_profile(expression_id);
        const auto choice = profile
            ? specialized_hir_unit_->find_expression(
                  source.associations.front().choices.front())
            : std::nullopt;
        // `(x'range => e)`: x's index range, read now (R58-P1).
        if (choice && choice->vhdl != nullptr
            && hir_vhdl_shaped_range_choice_prefix(*choice->vhdl)) {
            const auto container
                = lower_hir_vhdl_shaped_range_aggregate(expression_id, *profile);
            if (!container) {
                return std::nullopt;
            }
            return std::pair { *container, std::move(*profile) };
        }
        if (!choice || choice->vhdl == nullptr
            || choice->vhdl->operands.size() != 2U) {
            return std::nullopt;
        }
        std::vector<RegisterId> bounds;
        for (const auto bound : choice->vhdl->operands) {
            const auto lowered = lower_hir_expression(bound,
                hir_expression_width(bound, hir_process_scope_).value_or(32U));
            if (!lowered) {
                return std::nullopt;
            }
            bounds.push_back(hir_vhdl_shaped_position(bound, *lowered));
        }
        auto element = lower_hir_expression(
            source.associations.front().value, profile->element_width);
        if (!element) {
            return std::nullopt;
        }
        if (register_width(*element) != profile->element_width) {
            element = resize_register(*element, profile->element_width,
                profile->element_signed);
        }
        const auto result = allocate_container_register(profile->type);
        process_.operations.emplace_back(VhdlShaped {
            VhdlShapedOperation::create,
            result,
            { },
            conform_hir_vhdl_shaped_domain(*element, profile->element_domain),
            std::move(bounds),
            { static_cast<std::uint8_t>(choice->vhdl->range_direction == semantic::vhdl::WrittenRangeDirection::downto ? 1U : 0U) },
            profile->type,
            0U,
            VhdlShapedAttribute::length,
            0U,
            { },
        });
        return std::pair { result, std::move(*profile) };
    }
    auto profile = hir_vhdl_shaped_value_profile(expression_id);
    const bool concatenation = (source.kind == semantic::vhdl::ExpressionKind::binary
            && source.operator_symbol == support::VhdlOperator::concat
            && source.operands.size() == 2U)
        || (source.kind == semantic::vhdl::ExpressionKind::concatenation
            && !source.operands.empty());
    if (!profile || !concatenation) {
        return std::nullopt;
    }
    // An operand of the element type contributes one element (9.2.5).
    const auto element_operand = [&](const semantic::ExpressionId operand) {
        const auto node = specialized_hir_unit_->find_expression(operand);
        // An enumeration literal (a character literal 'a' or an identifier)
        // as typing interpreted it (12.5), never by its spelling (NGF 64).
        const bool enumeration_literal = node && node->vhdl != nullptr
            && node->vhdl->kind == semantic::vhdl::ExpressionKind::name
            && node->vhdl->interpretation
                == semantic::vhdl::Interpretation::enumeration_literal;
        if (semantic::lookup_verify_enabled() && node && node->vhdl != nullptr
            && node->vhdl->kind == semantic::vhdl::ExpressionKind::name
            && node->vhdl->text.size() == 3U && node->vhdl->text.front() == '\''
            && node->vhdl->text.back() == '\'' && !enumeration_literal) {
            semantic::lookup_mismatch("hir_vhdl_shaped concatenation element_operand");
        }
        if (node && node->vhdl != nullptr
            && (node->vhdl->kind == semantic::vhdl::ExpressionKind::logic_literal
                || node->vhdl->kind == semantic::vhdl::ExpressionKind::integer_literal
                || node->vhdl->kind == semantic::vhdl::ExpressionKind::real_literal
                || node->vhdl->kind == semantic::vhdl::ExpressionKind::boolean_literal
                || enumeration_literal)) {
            return true;
        }
        const auto subtype = hir_vhdl_expression_subtype(operand);
        if (!subtype) {
            return false;
        }
        auto type_id = subtype->type_mark.target;
        while (type_id.valid()) {
            const auto type = specialized_hir_unit_->find_type(type_id);
            if (!type || type->vhdl == nullptr) {
                return false;
            }
            if (type->vhdl->form == semantic::vhdl::TypeForm::array) {
                return false;
            }
            if (type->vhdl->form != semantic::vhdl::TypeForm::subtype
                && type->vhdl->form != semantic::vhdl::TypeForm::alias) {
                return true;
            }
            type_id = type->vhdl->base.type_mark.target;
        }
        return subtype->builtin_type == semantic::vhdl::BuiltinTypeIdentity::none
            && subtype->executable_width
            && *subtype->executable_width == profile->element_width;
    };
    const auto packed_operand = [&](const semantic::ExpressionId operand)
        -> std::optional<RegisterId> {
        if (element_operand(operand)) {
            auto value = lower_hir_expression(operand, profile->element_width);
            if (value && register_width(*value) != profile->element_width) {
                value = resize_register(*value, profile->element_width,
                    profile->element_signed);
            }
            return value ? std::optional { conform_hir_vhdl_shaped_domain(
                               *value, profile->element_domain) }
                         : std::nullopt;
        }
        return lower_hir_vhdl_shaped_value(operand, *profile, std::nullopt);
    };
    // An operand of run-time length that is not shaped (a STRING held as
    // text) leaves the whole value to its caller, before any operand is
    // evaluated.
    // A slice of run-time bounds of an object of static length is a shaped
    // operand (8.5, F-K-V142).
    const auto shaped_operand = [&](const semantic::ExpressionId operand) {
        return hir_vhdl_shaped_value_profile(operand).has_value()
            || hir_vhdl_shaped_dynamic_slice(operand, true).has_value()
            || hir_vhdl_shaped_concatenation_call(operand).has_value();
    };
    // A null string literal (`""`, 9.3.2) has no element to add (9.2.5).
    const auto null_literal = [&](const semantic::ExpressionId operand) {
        const auto node = specialized_hir_unit_->find_expression(operand);
        return node && node->vhdl != nullptr
            && node->vhdl->kind == semantic::vhdl::ExpressionKind::string_literal
            && hir_expression_width(operand, hir_process_scope_)
                == std::optional<std::size_t> { 0U };
    };
    if (!std::ranges::all_of(source.operands,
            [&](const semantic::ExpressionId operand) {
                return null_literal(operand)
                    || element_operand(operand)
                    || shaped_operand(operand)
                    || hir_vhdl_shaped_sized_value(operand);
            })) {
        return std::nullopt;
    }
    // The left operand starts the result, which then takes each further
    // operand's elements (9.2.5).
    const auto& operands = source.operands;
    const auto result = allocate_container_register(profile->type);
    if (null_literal(operands.front())) {
        const auto range = hir_vhdl_shaped_packed_range(*profile, operands.front(), 0U);
        process_.operations.emplace_back(VhdlShaped {
            VhdlShapedOperation::create,
            result,
            { },
            load_hir_vhdl_shaped_element_default(*profile),
            { load_integer(range.left, 64U, frontend::ValueDomain::Integer),
                load_integer(range.descending ? range.left + 1 : range.left - 1, 64U,
                    frontend::ValueDomain::Integer) },
            { static_cast<std::uint8_t>(range.descending ? 1U : 0U) },
            profile->type,
            0U,
            VhdlShapedAttribute::length,
            0U,
            { },
        });
    } else if (shaped_operand(operands.front())) {
        const auto left = lower_hir_vhdl_shaped_container(operands.front(), span);
        if (!left) {
            return std::nullopt;
        }
        process_.operations.emplace_back(CopyContainerRegister {
            result, left->first });
    } else {
        const auto left = packed_operand(operands.front());
        if (!left) {
            return std::nullopt;
        }
        const auto width = register_width(*left);
        const auto range = element_operand(operands.front())
            ? hir_vhdl_shaped_packed_range(*profile, operands.front(), 0U)
            : hir_vhdl_shaped_packed_range(*profile, operands.front(), width);
        const auto count = static_cast<std::int64_t>(width / profile->element_width);
        const auto right_bound = range.descending ? range.left - (count - 1)
                                                  : range.left + (count - 1);
        const auto fill = load_hir_vhdl_shaped_element_default(*profile);
        process_.operations.emplace_back(VhdlShaped {
            VhdlShapedOperation::create,
            result,
            { },
            fill,
            { load_integer(range.left, 64U, frontend::ValueDomain::Integer),
                load_integer(right_bound, 64U, frontend::ValueDomain::Integer) },
            { static_cast<std::uint8_t>(range.descending ? 1U : 0U) },
            profile->type,
            0U,
            VhdlShapedAttribute::length,
            0U,
            { },
        });
        process_.operations.emplace_back(VhdlShaped {
            VhdlShapedOperation::from_packed,
            result,
            { },
            *left,
            { },
            { },
            { },
            0U,
            VhdlShapedAttribute::length,
            0U,
            { },
        });
    }
    for (std::size_t index = 1U; index < operands.size(); ++index) {
        if (null_literal(operands[index])) {
            continue;
        }
        VhdlShaped append {
            VhdlShapedOperation::append,
            result,
            { },
            { },
            { },
            { },
            { },
            0U,
            VhdlShapedAttribute::length,
            0U,
            { },
        };
        if (shaped_operand(operands[index])) {
            const auto right = lower_hir_vhdl_shaped_container(operands[index], span);
            if (!right) {
                return std::nullopt;
            }
            append.source = right->first;
        } else {
            const auto right = packed_operand(operands[index]);
            if (!right) {
                return std::nullopt;
            }
            append.operation = VhdlShapedOperation::append_packed;
            append.operands.push_back(*right);
        }
        process_.operations.emplace_back(std::move(append));
    }
    // The result's direction is that of the index subtype S of its base
    // type and its left bound is S'LEFT, whatever its operands' bounds
    // (IEEE 1076-2008 9.2.5 a, b); when every operand is null it is the
    // right operand, which the appends left in place (KF-1217-59).
    if (profile->constraints.size() == 1U) {
        const auto index = hir_vhdl_array_index_subtype(profile->subtype);
        if (!index) {
            return std::nullopt;
        }
        const auto length = allocate_register(64U, frontend::ValueDomain::Integer);
        process_.operations.emplace_back(VhdlShaped {
            VhdlShapedOperation::query, { }, result, length, { }, { },
            { }, 0U, VhdlShapedAttribute::length, 64U, { } });
        const auto empty = allocate_register(1U, frontend::ValueDomain::Bit2);
        process_.operations.emplace_back(Binary { BinaryOperator::equal, empty,
            length, load_integer(0, 64U, frontend::ValueDomain::Integer) });
        const auto branch = static_cast<InstructionIndex>(process_.operations.size());
        process_.operations.emplace_back(Branch {
            empty, 0U, 0U, UnknownBranchPolicy::when_false });
        const auto rebase = static_cast<InstructionIndex>(process_.operations.size());
        const auto left = load_integer(index->left, 64U, frontend::ValueDomain::Integer);
        const auto steps = allocate_register(64U, frontend::ValueDomain::Integer);
        process_.operations.emplace_back(IntegerBinary { IntegerBinaryOperator::subtract,
            steps, length, load_integer(1, 64U, frontend::ValueDomain::Integer) });
        const auto right = allocate_register(64U, frontend::ValueDomain::Integer);
        process_.operations.emplace_back(IntegerBinary {
            index->descending ? IntegerBinaryOperator::subtract
                              : IntegerBinaryOperator::add,
            right, left, steps });
        // Its right bound belongs to S (9.2.5).
        process_.operations.emplace_back(IntegerCheck { right,
            std::min(index->left, index->right), std::max(index->left, index->right),
            runtime::simir::RunTimeCheck::index_range });
        const auto rebased = allocate_container_register(profile->type);
        process_.operations.emplace_back(VhdlShaped {
            VhdlShapedOperation::create,
            rebased,
            { },
            load_hir_vhdl_shaped_element_default(*profile),
            { left, right },
            { static_cast<std::uint8_t>(index->descending ? 1U : 0U) },
            profile->type,
            0U,
            VhdlShapedAttribute::length,
            0U,
            { },
        });
        process_.operations.emplace_back(VhdlShaped {
            VhdlShapedOperation::assign, rebased, result, { }, { }, { },
            profile->type, 0U, VhdlShapedAttribute::length, 0U, { } });
        process_.operations.emplace_back(CopyContainerRegister { result, rebased });
        process_.operations[branch] = Branch { empty,
            static_cast<InstructionIndex>(process_.operations.size()), rebase,
            UnknownBranchPolicy::when_false };
    }
    return std::pair { result, std::move(*profile) };
}

std::optional<Lowerer::HirVhdlShapedProfile>
Lowerer::hir_vhdl_shaped_logical_profile(
    const semantic::ExpressionId expression_id) const
{
    using Domain = frontend::ValueDomain;
    using support::VhdlOperator;
    const auto expression = specialized_hir_unit_->find_expression(expression_id);
    if (!expression || expression->vhdl == nullptr) {
        return std::nullopt;
    }
    const auto& source = *expression->vhdl;
    const bool negation = source.kind == semantic::vhdl::ExpressionKind::unary
        && source.operator_symbol == VhdlOperator::not_
        && source.operands.size() == 1U;
    const bool binary = source.kind == semantic::vhdl::ExpressionKind::binary
        && source.operands.size() == 2U
        && support::is_logical(source.operator_symbol);
    if (!negation && !binary) {
        return std::nullopt;
    }
    // A user-declared operator is a call to its function (9.2.1).
    if (source.referenced_name
        && resolve_hir_vhdl_function_call(
            expression_id, hir_process_scope_, 0U)) {
        return std::nullopt;
    }
    // A left array operand of static length gives the result its index
    // range (9.2.2): a packed value of static width, the other operand's
    // length checked at run time (audit r39 N5: `to_string("101" or
    // v(p to q))`). With a run-time left operand the range is run time's
    // although the right operand's length is static.
    if (binary && hir_expression_width(source.operands[0], hir_process_scope_)
        && hir_vhdl_static_array_operand(source.operands[0])) {
        return std::nullopt;
    }
    std::optional<HirVhdlShapedProfile> profile;
    for (const auto operand : source.operands) {
        if (hir_expression_width(operand, hir_process_scope_)) {
            continue;
        }
        // Or a slice whose range only run time gives (`b8(y'RANGE) and
        // g(y'RANGE)`, 8.5; audit r37 N4), or the call of a function whose
        // result has the bounds of the value it returns (4.2.1).
        auto operand_profile = hir_vhdl_shaped_relation_profile(operand);
        if (!operand_profile) {
            operand_profile = hir_vhdl_shaped_dynamic_slice(operand, true);
        }
        if (!operand_profile) {
            return std::nullopt;
        }
        if (!profile) {
            profile = std::move(operand_profile);
        } else if (profile->type != operand_profile->type) {
            return std::nullopt;
        }
    }
    if (!profile || profile->constraints.size() != 1U
        || profile->outer_rank != 0U || !profile->members.empty()
        || !profile->inner.empty() || profile->element_width != 1U
        || (profile->element_domain != Domain::Logic9
            && profile->element_domain != Domain::Bit2
            && profile->element_domain != Domain::Boolean)) {
        return std::nullopt;
    }
    return profile;
}

std::optional<ContainerRegisterId> Lowerer::lower_hir_vhdl_shaped_logical(
    const semantic::ExpressionId expression_id,
    const HirVhdlShapedProfile& profile, const frontend::SourceSpan& span)
{
    using Domain = frontend::ValueDomain;
    using support::VhdlOperator;
    const auto expression = specialized_hir_unit_->find_expression(expression_id);
    if (!expression || expression->vhdl == nullptr) {
        return std::nullopt;
    }
    const auto& source = *expression->vhdl;
    // Both operands are evaluated (9.2.2 has no short circuit for arrays),
    // left to right; one of static length takes its own index range.
    // A scalar operand of the element type applies to every element of
    // the array operand, whose index range the result has (9.2.2; audit r39
    // N1: taken as a one-element array, a false length error).
    std::vector<ContainerRegisterId> operands;
    std::vector<std::optional<RegisterId>> scalars;
    for (const auto operand : source.operands) {
        if (source.operands.size() == 2U
            && hir_expression_width(operand, hir_process_scope_) == profile.element_width
            && !hir_vhdl_static_array_operand(operand)) {
            const auto value = lower_hir_expression(operand, profile.element_width);
            if (!value) {
                return std::nullopt;
            }
            scalars.push_back(*value);
            continue;
        }
        scalars.push_back(std::nullopt);
        if (!hir_expression_width(operand, hir_process_scope_)
            && !hir_vhdl_shaped_value_profile(operand)
            && hir_vhdl_shaped_dynamic_slice(operand, true)) {
            const auto value = lower_hir_vhdl_shaped_dynamic_slice(operand, span);
            if (!value) {
                return std::nullopt;
            }
            operands.push_back(*value);
            continue;
        }
        if (!hir_expression_width(operand, hir_process_scope_)) {
            auto value = lower_hir_vhdl_shaped_container(operand, span);
            if (!value) {
                return std::nullopt;
            }
            operands.push_back(value->first);
            continue;
        }
        const auto value = lower_hir_vhdl_shaped_materialize(
            profile, operand, span);
        if (!value) {
            return std::nullopt;
        }
        operands.push_back(*value);
    }
    if (operands.empty() || scalars.size() != source.operands.size()
        || operands.size() + static_cast<std::size_t>(std::ranges::count_if(
               scalars, [](const auto& scalar) { return scalar.has_value(); }))
            != source.operands.size()) {
        return std::nullopt;
    }
    const auto scalar_left = scalars.front().has_value();
    const auto scalar_right = scalars.size() == 2U && scalars[1].has_value();
    const auto width = static_cast<std::size_t>(
        frontend::vhdl_predefined_integer_storage_width(
            vhdl_integer_standard()));
    const auto query = [&](const ContainerRegisterId container,
                           const VhdlShapedAttribute attribute) {
        const auto destination = allocate_register(width, Domain::Integer);
        process_.operations.emplace_back(VhdlShaped {
            VhdlShapedOperation::query, { }, container, destination, { },
            { }, { }, 0U, attribute, static_cast<std::uint32_t>(width), { } });
        return destination;
    };
    // Elements match by position from the left (9.2.2): the one `offset`
    // places right of an operand's LEFT, by its direction.
    struct Walk {
        ContainerRegisterId container;
        RegisterId left;
        RegisterId ascending;
    };
    const auto walk = [&](const ContainerRegisterId container) {
        return Walk { container, query(container, VhdlShapedAttribute::left),
            resize_register(
                query(container, VhdlShapedAttribute::ascending), 1U, false) };
    };
    const auto left = walk(operands.front());
    const auto length = query(left.container, VhdlShapedAttribute::length);
    std::optional<Walk> right_walk;
    if (operands.size() == 2U) {
        // The operands have the same length (9.2.2).
        const auto right_length = query(operands[1], VhdlShapedAttribute::length);
        right_walk = walk(operands[1]);
        const auto same = allocate_register(1U, Domain::Bit2);
        process_.operations.emplace_back(Binary {
            BinaryOperator::case_equal, same, length, right_length });
        const auto check
            = static_cast<InstructionIndex>(process_.operations.size());
        process_.operations.emplace_back(Branch {
            same, 0U, 0U, UnknownBranchPolicy::when_false });
        const auto mismatch
            = static_cast<InstructionIndex>(process_.operations.size());
        lower_hir_vhdl_statement_failure(
            "VHDL logical operator operands differ in length", span,
            runtime::simir::RunTimeCheck::length);
        const auto matched
            = static_cast<InstructionIndex>(process_.operations.size());
        process_.operations[check] = Branch {
            same, matched, mismatch, UnknownBranchPolicy::when_false };
    }
    const auto operation = source.operator_symbol == VhdlOperator::and_
            || source.operator_symbol == VhdlOperator::nand
        ? BinaryOperator::bit_and
        : source.operator_symbol == VhdlOperator::or_
            || source.operator_symbol == VhdlOperator::nor
        ? BinaryOperator::bit_or
        : BinaryOperator::bit_xor;
    const bool inverted = source.operator_symbol == VhdlOperator::not_
        || source.operator_symbol == VhdlOperator::nand
        || source.operator_symbol == VhdlOperator::nor
        || source.operator_symbol == VhdlOperator::xnor;
    const auto domain = profile.element_domain;
    // The result has the left operand's index range (9.2.2), but for the
    // STD_LOGIC_1164 functions of STD_ULOGIC_VECTOR, whose RESULT is
    // `1 to L'LENGTH` (16.7; audit r38 N4: 'LEFT of the left operand), and
    // the NUMERIC_STD / NUMERIC_BIT ones of two UNSIGNED or SIGNED arrays,
    // whose RESULT is `L'LENGTH - 1 downto 0` (16.8.5; audit r39 N2: 1 to
    // N).
    enum class Rebase : std::uint8_t { none, one_up, zero_down };
    const auto rebase = [&] {
        // (A NUMERIC_STD operator also carries the STD_LOGIC_1164 builtin
        // identity: its package decides first, audit r39 N2.)
        const auto* const native = hir_vhdl_native_callee(expression_id);
        if (native != nullptr
            && (native->package_id == semantic::VhdlNativePackage::ieee_numeric_std
                || native->package_id == semantic::VhdlNativePackage::ieee_numeric_bit)) {
            // With a scalar operand the 2008 bodies convert and call the
            // STD_LOGIC_1164 function (1 to L'LENGTH) or the predefined BIT
            // operator (the array operand's range): `UNSIGNED(L and
            // STD_ULOGIC_VECTOR(R))` (audit r40 N1).
            if (scalar_left || scalar_right) {
                return native->package_id == semantic::VhdlNativePackage::ieee_numeric_std
                    ? Rebase::one_up
                    : Rebase::none;
            }
            return Rebase::zero_down;
        }
        using Builtin = semantic::vhdl::BuiltinOperatorIdentity;
        switch (source.builtin_operator) {
        case Builtin::ieee_std_logic_1164_not:
        case Builtin::ieee_std_logic_1164_and:
        case Builtin::ieee_std_logic_1164_or:
        case Builtin::ieee_std_logic_1164_nand:
        case Builtin::ieee_std_logic_1164_nor:
        case Builtin::ieee_std_logic_1164_xor:
        case Builtin::ieee_std_logic_1164_xnor:
            return Rebase::one_up;
        default:
            break;
        }
        return native != nullptr && domain == Domain::Logic9 ? Rebase::one_up
                                                              : Rebase::none;
    }();
    const bool rebased = rebase != Rebase::none;
    const auto result = allocate_container_register(profile.type);
    if (rebased) {
        const auto count = resize_register(length, 64U, true);
        const auto last = allocate_register(64U, Domain::Integer);
        process_.operations.emplace_back(Binary { BinaryOperator::subtract_signed,
            last, count, load_integer(1, 64U, Domain::Integer) });
        process_.operations.emplace_back(VhdlShaped {
            VhdlShapedOperation::create,
            result,
            { },
            load_hir_vhdl_shaped_element_default(profile),
            rebase == Rebase::one_up
                ? std::vector<RegisterId> { load_integer(1, 64U, Domain::Integer), count }
                : std::vector<RegisterId> { last, load_integer(0, 64U, Domain::Integer) },
            { static_cast<std::uint8_t>(rebase == Rebase::zero_down ? 1U : 0U) },
            profile.type,
            0U,
            VhdlShapedAttribute::length,
            0U,
            { },
        });
    } else {
        process_.operations.emplace_back(
            CopyContainerRegister { result, left.container });
    }
    const auto element_index = [&](const Walk& operand,
                                   const RegisterId offset) {
        const auto up = allocate_register(width, Domain::Integer);
        process_.operations.emplace_back(Binary {
            BinaryOperator::add_signed, up, operand.left, offset });
        const auto down = allocate_register(width, Domain::Integer);
        process_.operations.emplace_back(Binary {
            BinaryOperator::subtract_signed, down, operand.left, offset });
        const auto index = allocate_register(width, Domain::Integer);
        process_.operations.emplace_back(
            ConditionalSelect { index, operand.ascending, up, down });
        return index;
    };
    const auto element = [&](const ContainerRegisterId container,
                             const RegisterId index) {
        const auto value = allocate_register(1U, domain);
        process_.operations.emplace_back(VhdlShaped {
            VhdlShapedOperation::element_read, container, container, value,
            { index }, { }, { }, 0U, VhdlShapedAttribute::length, 1U, { } });
        return value;
    };
    const auto offset = allocate_register(width, Domain::Integer);
    process_.operations.emplace_back(
        CopyRegister { offset, load_integer(0, width, Domain::Integer) });
    const auto step = load_integer(1, width, Domain::Integer);
    const auto head = static_cast<InstructionIndex>(process_.operations.size());
    const auto more = allocate_register(1U, Domain::Boolean);
    process_.operations.emplace_back(
        Binary { BinaryOperator::less_signed, more, offset, length });
    const auto test = static_cast<InstructionIndex>(process_.operations.size());
    process_.operations.emplace_back(Jump { });
    const auto body = static_cast<InstructionIndex>(process_.operations.size());
    const auto index = element_index(left, offset);
    auto combined = element(left.container, index);
    if (right_walk || scalar_left || scalar_right) {
        const auto other = right_walk
            ? element(right_walk->container, element_index(*right_walk, offset))
            : scalar_left ? *scalars.front() : *scalars[1];
        const auto both = allocate_register(1U, domain);
        process_.operations.emplace_back(scalar_left
                ? Binary { operation, both, other, combined }
                : Binary { operation, both, combined, other });
        combined = both;
    }
    if (inverted) {
        const auto complement = allocate_register(1U, domain);
        process_.operations.emplace_back(UnaryNot { complement, combined });
        combined = complement;
    }
    auto result_index = index;
    if (rebase == Rebase::one_up) {
        result_index = allocate_register(width, Domain::Integer);
        process_.operations.emplace_back(Binary {
            BinaryOperator::add_signed, result_index, offset, step });
    } else if (rebase == Rebase::zero_down) {
        // From the left, L'LENGTH - 1 down to 0.
        const auto last = allocate_register(width, Domain::Integer);
        process_.operations.emplace_back(Binary {
            BinaryOperator::subtract_signed, last, length, step });
        result_index = allocate_register(width, Domain::Integer);
        process_.operations.emplace_back(Binary {
            BinaryOperator::subtract_signed, result_index, last, offset });
    }
    process_.operations.emplace_back(VhdlShaped {
        VhdlShapedOperation::element_write, result, result, combined,
        { result_index }, { }, { }, 0U, VhdlShapedAttribute::length, 1U, { } });
    const auto next = allocate_register(width, Domain::Integer);
    process_.operations.emplace_back(
        Binary { BinaryOperator::add_signed, next, offset, step });
    process_.operations.emplace_back(CopyRegister { offset, next });
    process_.operations.emplace_back(Jump { head });
    const auto exit = static_cast<InstructionIndex>(process_.operations.size());
    process_.operations[test] = Branch { more, body, exit,
        UnknownBranchPolicy::when_false };
    return result;
}

bool Lowerer::hir_vhdl_shaped_choices_aggregate(
    const semantic::vhdl::Expression& aggregate) const
{
    const auto& associations = aggregate.associations;
    if (associations.size() < 2U) {
        return false;
    }
    // All positional or all named before the others choice (9.3.3.1); a
    // named choice here is one expression, not a range or a subtype.
    const bool positional = associations.front().positional();
    for (std::size_t position { }; position + 1U < associations.size();
        ++position) {
        const auto& association = associations[position];
        // OTHERS is the last association only. A named choice that is one
        // simple name is left unmarked by the parser (it may name a record
        // element); in an array aggregate it is an index choice.
        if (association.positional() != positional
            || (!positional
                && association.choice_marker
                    == support::ExpressionMarker::vhdl_others_choice)) {
            return false;
        }
        for (const auto choice : association.choices) {
            const auto expression
                = specialized_hir_unit_->find_expression(choice);
            const auto choice_width
                = hir_expression_width(choice, hir_process_scope_);
            if (!expression || expression->vhdl == nullptr
                || expression->vhdl->kind
                    == semantic::vhdl::ExpressionKind::default_choice
                || hir_vhdl_range_choice(choice)
                || hir_vhdl_discrete_subtype_choice(choice)
                || expression->vhdl->predefined_attribute
                || !choice_width || *choice_width == 0U
                || *choice_width > 64U) {
                return false;
            }
        }
    }
    return true;
}

std::optional<Lowerer::HirVhdlShapedProfile>
Lowerer::hir_vhdl_shaped_range_aggregate_profile(
    const semantic::ExpressionId expression_id) const
{
    const auto expression = specialized_hir_unit_->find_expression(expression_id);
    if (!expression || expression->vhdl == nullptr
        || !hir_vhdl_single_dynamic_range_aggregate(*expression->vhdl)) {
        return std::nullopt;
    }
    const auto& association = expression->vhdl->associations.front();
    const auto choice
        = specialized_hir_unit_->find_expression(association.choices.front());
    if (!choice || choice->vhdl == nullptr
        || ((choice->vhdl->kind != semantic::vhdl::ExpressionKind::binary
                || choice->vhdl->range_direction
                    == semantic::vhdl::WrittenRangeDirection::none
                || choice->vhdl->operands.size() != 2U)
            && !hir_vhdl_shaped_range_choice_prefix(*choice->vhdl))) {
        return std::nullopt;
    }
    const auto subtype = hir_vhdl_expression_subtype(expression_id);
    auto profile = subtype ? hir_vhdl_shaped_open_profile(*subtype)
                           : std::nullopt;
    if (!profile || profile->constraints.size() != 1U
        || profile->outer_rank != 0U || !profile->members.empty()
        || !profile->inner.empty() || profile->element_width == 0U) {
        return std::nullopt;
    }
    return profile;
}

bool Lowerer::hir_vhdl_shaped_range_aggregate(
    const semantic::ExpressionId expression_id) const
{
    const auto expression = specialized_hir_unit_->find_expression(expression_id);
    if (!expression || expression->vhdl == nullptr
        || !hir_vhdl_single_dynamic_range_aggregate(*expression->vhdl)) {
        return false;
    }
    const auto choice = specialized_hir_unit_->find_expression(
        expression->vhdl->associations.front().choices.front());
    return choice && choice->vhdl != nullptr
        && ((choice->vhdl->kind == semantic::vhdl::ExpressionKind::binary
                && choice->vhdl->range_direction
                    != semantic::vhdl::WrittenRangeDirection::none
                && choice->vhdl->operands.size() == 2U)
            || hir_vhdl_shaped_range_choice_prefix(*choice->vhdl));
}

std::optional<semantic::ExpressionId> Lowerer::hir_vhdl_shaped_range_choice_prefix(
    const semantic::vhdl::Expression& choice) const
{
    if (choice.kind != semantic::vhdl::ExpressionKind::call
        || (choice.predefined_attribute != semantic::vhdl::PredefinedAttribute::range
            && choice.predefined_attribute
                != semantic::vhdl::PredefinedAttribute::reverse_range)
        || choice.operands.size() != 1U) {
        return std::nullopt;
    }
    const auto profile = hir_vhdl_shaped_value_profile(choice.operands.front());
    if (!profile || profile->constraints.size() != 1U || profile->outer_rank != 0U) {
        return std::nullopt;
    }
    return choice.operands.front();
}

std::optional<ContainerRegisterId>
Lowerer::lower_hir_vhdl_shaped_range_aggregate(
    const semantic::ExpressionId expression_id,
    const HirVhdlShapedProfile& profile)
{
    // An element that is itself an array of static shape (`inner`) is one
    // packed element value, as in the others-choice fill (R59-1).
    if (!hir_vhdl_shaped_range_aggregate(expression_id)
        || profile.constraints.size() != 1U || profile.outer_rank != 0U
        || !profile.members.empty()
        || profile.element_width == 0U) {
        return std::nullopt;
    }
    const auto& aggregate
        = *specialized_hir_unit_->find_expression(expression_id)->vhdl;
    const auto& association = aggregate.associations.front();
    const auto& choice = *specialized_hir_unit_
        ->find_expression(association.choices.front())->vhdl;
    if (const auto prefix = hir_vhdl_shaped_range_choice_prefix(choice)) {
        // x'RANGE or x'REVERSE_RANGE: x's bounds, read now (16.2.3); both
        // name the same values.
        const auto source = lower_hir_vhdl_shaped_container(
            *prefix, hir_source_span(aggregate.source));
        if (!source) {
            return std::nullopt;
        }
        const auto width = static_cast<std::size_t>(
            frontend::vhdl_predefined_integer_storage_width(vhdl_integer_standard()));
        const auto query = [&](const VhdlShapedAttribute attribute) {
            const auto destination = allocate_register(
                attribute == VhdlShapedAttribute::ascending ? 1U : width,
                attribute == VhdlShapedAttribute::ascending
                    ? frontend::ValueDomain::Boolean
                    : frontend::ValueDomain::Integer);
            process_.operations.emplace_back(VhdlShaped {
                VhdlShapedOperation::query, { }, source->first, destination, { },
                { }, { }, 0U, attribute,
                static_cast<std::uint32_t>(register_width(destination)), { } });
            return destination;
        };
        const auto left = query(VhdlShapedAttribute::left);
        const auto right = query(VhdlShapedAttribute::right);
        const auto ascending = query(VhdlShapedAttribute::ascending);
        auto element = lower_hir_expression(association.value, profile.element_width);
        if (!element) {
            return std::nullopt;
        }
        if (register_width(*element) != profile.element_width) {
            element = resize_register(
                *element, profile.element_width, profile.element_signed);
        }
        const auto container = allocate_container_register(profile.type);
        // The aggregate's index range runs in the direction of the index
        // subtype of its base type, from the smallest to the largest choice
        // (9.3.3.3; owner Q-R59-O1), whatever x's direction: x's direction,
        // read now, only says which of its bounds is the smallest.
        bool index_descending = false;
        if (const auto index = hir_vhdl_array_type_index_subtype(
                profile.subtype.type_mark.target, 0U)) {
            const auto range = std::ranges::find_if(index->constraints,
                [](const semantic::vhdl::RangeConstraint& constraint) {
                    return constraint.kind == semantic::vhdl::RangeKind::integer
                        || constraint.kind == semantic::vhdl::RangeKind::discrete
                        || constraint.kind == semantic::vhdl::RangeKind::enumeration;
                });
            index_descending = range != index->constraints.end() && range->descending;
        }
        const auto create_range = [&](const RegisterId low, const RegisterId high) {
            process_.operations.emplace_back(VhdlShaped {
                VhdlShapedOperation::create,
                container,
                { },
                *element,
                index_descending ? std::vector<RegisterId> { high, low }
                                 : std::vector<RegisterId> { low, high },
                { static_cast<std::uint8_t>(index_descending ? 1U : 0U) },
                profile.type,
                0U,
                VhdlShapedAttribute::length,
                0U,
                { },
            });
        };
        const auto branch = static_cast<InstructionIndex>(process_.operations.size());
        process_.operations.emplace_back(Jump { });
        const auto ascending_arm = static_cast<InstructionIndex>(process_.operations.size());
        create_range(left, right);
        const auto join = static_cast<InstructionIndex>(process_.operations.size());
        process_.operations.emplace_back(Jump { });
        const auto descending_arm = static_cast<InstructionIndex>(process_.operations.size());
        create_range(right, left);
        const auto end = static_cast<InstructionIndex>(process_.operations.size());
        process_.operations[branch] = Branch { ascending, ascending_arm, descending_arm,
            UnknownBranchPolicy::when_false };
        process_.operations[join] = Jump { end };
        return container;
    }
    std::vector<RegisterId> bounds;
    for (const auto bound : choice.operands) {
        const auto bound_width = hir_expression_width(
            bound, hir_process_scope_).value_or(32U);
        const auto lowered = lower_hir_expression(bound, bound_width);
        if (!lowered) {
            return std::nullopt;
        }
        bounds.push_back(hir_vhdl_shaped_position(bound, *lowered));
    }
    auto element = lower_hir_expression(association.value, profile.element_width);
    if (!element) {
        return std::nullopt;
    }
    if (register_width(*element) != profile.element_width) {
        element = resize_register(
            *element, profile.element_width, profile.element_signed);
    }
    const auto container = allocate_container_register(profile.type);
    process_.operations.emplace_back(VhdlShaped {
        VhdlShapedOperation::create,
        container,
        { },
        *element,
        std::move(bounds),
        { static_cast<std::uint8_t>(choice.range_direction
                == semantic::vhdl::WrittenRangeDirection::downto
            ? 1U
            : 0U) },
        profile.type,
        0U,
        VhdlShapedAttribute::length,
        0U,
        { },
    });
    return container;
}

bool Lowerer::hir_vhdl_shaped_reducible(
    const semantic::ExpressionId operand) const
{
    using Domain = frontend::ValueDomain;
    const auto profile = hir_vhdl_shaped_value_profile(operand);
    return profile && profile->constraints.size() == 1U
        && profile->outer_rank == 0U && profile->members.empty()
        && profile->inner.empty() && profile->element_width == 1U
        && (profile->element_domain == Domain::Logic9
            || profile->element_domain == Domain::Bit2
            || profile->element_domain == Domain::Boolean);
}

std::optional<std::optional<RegisterId>>
Lowerer::lower_hir_vhdl_shaped_reduction(const semantic::ExpressionId operand,
    const BinaryOperator operation, const bool inverted,
    const frontend::SourceSpan& span)
{
    using Domain = frontend::ValueDomain;
    if (!hir_vhdl_shaped_reducible(operand)) {
        return std::nullopt;
    }
    const auto value = lower_hir_vhdl_shaped_container(operand, span);
    if (!value) {
        return std::optional<RegisterId> { };
    }
    const auto container = value->first;
    const auto domain = value->second.element_domain;
    const auto width = static_cast<std::size_t>(
        frontend::vhdl_predefined_integer_storage_width(
            vhdl_integer_standard()));
    const auto query = [&](const VhdlShapedAttribute attribute) {
        const auto destination = allocate_register(width, Domain::Integer);
        process_.operations.emplace_back(VhdlShaped {
            VhdlShapedOperation::query,
            { },
            container,
            destination,
            { },
            { },
            { },
            0U,
            attribute,
            static_cast<std::uint32_t>(width),
            { },
        });
        return destination;
    };
    const auto assign = [&](const RegisterId destination,
                            const RegisterId source) {
        process_.operations.emplace_back(CopyRegister { destination, source });
    };
    const auto low = query(VhdlShapedAttribute::low);
    const auto length = query(VhdlShapedAttribute::length);
    // RESULT starts at the operator's identity: '1' for AND, '0' for OR
    // and XOR (the STD_LOGIC_1164 bodies; 9.2.2 for BIT and BOOLEAN).
    const bool one = operation == BinaryOperator::bit_and;
    const auto identity = [&] {
        if (domain != Domain::Logic9) {
            return load_integer(one ? 1 : 0, 1U, domain);
        }
        PackedLogic4 constant(1U);
        constant.fill(one ? runtime::Logic9::one : runtime::Logic9::zero);
        return load_constant(std::move(constant), Domain::Logic9);
    }();
    const auto accumulated = allocate_register(1U, domain);
    assign(accumulated, identity);
    const auto offset = allocate_register(width, Domain::Integer);
    assign(offset, load_integer(0, width, Domain::Integer));
    const auto step = load_integer(1, width, Domain::Integer);
    // for offset in 0 to LENGTH-1: the element at LOW + offset (no index
    // past HIGH is formed, so no overflow at INTEGER'HIGH).
    const auto head = static_cast<InstructionIndex>(process_.operations.size());
    const auto more = allocate_register(1U, Domain::Boolean);
    process_.operations.emplace_back(
        Binary { BinaryOperator::less_signed, more, offset, length });
    const auto test = static_cast<InstructionIndex>(process_.operations.size());
    process_.operations.emplace_back(Jump { });
    const auto body = static_cast<InstructionIndex>(process_.operations.size());
    const auto index = allocate_register(width, Domain::Integer);
    process_.operations.emplace_back(
        Binary { BinaryOperator::add_signed, index, low, offset });
    const auto element = allocate_register(1U, domain);
    process_.operations.emplace_back(VhdlShaped {
        VhdlShapedOperation::element_read,
        container,
        container,
        element,
        { index },
        { },
        { },
        0U,
        VhdlShapedAttribute::length,
        1U,
        { },
    });
    const auto combined = allocate_register(1U, domain);
    process_.operations.emplace_back(
        Binary { operation, combined, accumulated, element });
    assign(accumulated, combined);
    const auto next = allocate_register(width, Domain::Integer);
    process_.operations.emplace_back(
        Binary { BinaryOperator::add_signed, next, offset, step });
    assign(offset, next);
    process_.operations.emplace_back(Jump { head });
    const auto exit = static_cast<InstructionIndex>(process_.operations.size());
    process_.operations[test] = Branch { more, body, exit,
        UnknownBranchPolicy::when_false };
    if (!inverted) {
        return std::optional { accumulated };
    }
    const auto complement = allocate_register(1U, domain);
    process_.operations.emplace_back(UnaryNot { complement, accumulated });
    return std::optional { complement };
}

std::optional<semantic::ExpressionId> Lowerer::hir_vhdl_shaped_qualified_value(
    const semantic::ExpressionId initializer, const HirVhdlShapedProfile& profile,
    const semantic::vhdl::SubtypeIndication& designated) const
{
    // The value inside the allocator's qualifications (9.3.5).
    auto value_id = initializer;
    for (;;) {
        const auto qualified = specialized_hir_unit_->find_expression(value_id);
        if (!qualified || qualified->vhdl == nullptr
            || qualified->vhdl->kind != semantic::vhdl::ExpressionKind::call
            || qualified->vhdl->marker != support::ExpressionMarker::vhdl_qualified
            || qualified->vhdl->operands.size() != 1U) {
            break;
        }
        value_id = qualified->vhdl->operands.front();
    }
    if (hir_expression_width(value_id, hir_process_scope_, &designated)) {
        return std::nullopt;
    }
    const auto value = hir_vhdl_shaped_value_profile(value_id);
    if (!value || value->constraints.size() != 1U || !value->members.empty()
        || value->outer_rank != 0U || value->type != profile.type) {
        return std::nullopt;
    }
    return value_id;
}

std::optional<Lowerer::HirVhdlShapedLogicConversion>
Lowerer::hir_vhdl_shaped_logic_conversion(
    const semantic::ExpressionId expression_id) const
{
    using Name = semantic::VhdlNativeName;
    using Domain = frontend::ValueDomain;
    if (specialized_hir_unit_ == nullptr) {
        return std::nullopt;
    }
    const auto expression = specialized_hir_unit_->find_expression(expression_id);
    if (!expression || expression->vhdl == nullptr
        || expression->vhdl->kind != semantic::vhdl::ExpressionKind::call
        || expression->vhdl->operands.empty()
        || expression->vhdl->operands.size() > 2U
        || expression->vhdl->predefined_attribute
        || expression->vhdl->marker != support::ExpressionMarker::none) {
        return std::nullopt;
    }
    const auto& source = *expression->vhdl;
    const auto* native = hir_vhdl_native_callee(expression_id);
    if (native == nullptr || native->kind != semantic::VhdlNativeKind::function
        || native->package_id
            != semantic::VhdlNativePackage::ieee_std_logic_1164) {
        return std::nullopt;
    }
    HirVhdlShapedLogicConversion conversion;
    conversion.name = native->name;
    conversion.ascending = native->name == Name::to_x01
        || native->name == Name::to_x01z || native->name == Name::to_ux01;
    const bool bit_result = native->name == Name::to_bitvector;
    if (!conversion.ascending && !bit_result
        && native->name != Name::to_stdulogicvector
        && native->name != Name::to_stdlogicvector) {
        return std::nullopt;
    }
    // The actuals in the formals' order (typing stored each one's formal):
    // the vector, and TO_BITVECTOR's XMAP.
    for (std::size_t index { }; index < source.operands.size(); ++index) {
        auto position = index;
        if (source.resolved_formals.size() == source.operands.size()
            && source.resolved_formals[index] != semantic::vhdl::no_formal) {
            position = source.resolved_formals[index];
        }
        if (position == 0U && !conversion.operand.valid()) {
            conversion.operand = source.operands[index];
        } else if (position == 1U && bit_result && !conversion.xmap) {
            conversion.xmap = source.operands[index];
        } else {
            return std::nullopt;
        }
    }
    const auto operand = conversion.operand;
    // An argument of static length stays on the static path.
    if (!operand.valid() || hir_vhdl_null_value(operand)
        || hir_expression_width(operand, hir_process_scope_)) {
        return std::nullopt;
    }
    auto operand_profile = hir_vhdl_shaped_value_profile(operand);
    if (!operand_profile) {
        operand_profile = hir_vhdl_shaped_call_profile(operand);
    }
    if (!operand_profile) {
        if (auto converted = hir_vhdl_shaped_conversion(operand)) {
            operand_profile = std::move(converted->second);
        }
    }
    // A slice whose bounds only run time gives of an object of static
    // length (`to_x01(u(0 to len - 1))`, 8.5; KF-1219-5).
    if (!operand_profile) {
        operand_profile = hir_vhdl_shaped_dynamic_slice(operand, true);
    }
    const auto one_dimensional = [](const HirVhdlShapedProfile& profile) {
        return profile.constraints.size() == 1U && profile.outer_rank == 0U
            && profile.members.empty() && profile.inner.empty()
            && profile.element_width == 1U
            && (profile.element_domain == Domain::Logic9
                || profile.element_domain == Domain::Bit2);
    };
    if (!operand_profile || !one_dimensional(*operand_profile)) {
        return std::nullopt;
    }
    // The result type the native declaration declares (16.7), through
    // subprogram aliases (6.6.3).
    auto declaration_id = hir_referenced_declaration(expression_id);
    auto declaration = declaration_id
        ? specialized_hir_unit_->find_declaration(*declaration_id)
        : std::nullopt;
    for (std::size_t steps { }; steps < 16U && declaration
         && declaration->vhdl != nullptr
         && semantic::vhdl_native_of(*declaration->vhdl) == nullptr;
         ++steps) {
        const auto& target = declaration->vhdl->alias_target;
        if (!target || !target->selected) {
            return std::nullopt;
        }
        declaration = specialized_hir_unit_->find_declaration(*target->selected);
    }
    if (!declaration || declaration->vhdl == nullptr
        || !declaration->vhdl->callable
        || !declaration->vhdl->callable->return_type) {
        return std::nullopt;
    }
    const auto declared = hir_effective_vhdl_subtype(
        *declaration->vhdl->callable->return_type);
    auto profile = declared && declared->unconstrained
        ? hir_vhdl_shaped_open_profile(*declared, true)
        : std::nullopt;
    if (!profile || !one_dimensional(*profile)) {
        return std::nullopt;
    }
    conversion.operand_domain = operand_profile->element_domain;
    conversion.profile = std::move(*profile);
    return conversion;
}

std::optional<ContainerRegisterId>
Lowerer::lower_hir_vhdl_shaped_logic_conversion(
    const HirVhdlShapedLogicConversion& conversion,
    const frontend::SourceSpan& span)
{
    using Domain = frontend::ValueDomain;
    using Name = semantic::VhdlNativeName;
    using runtime::Logic9;
    const auto source = lower_hir_vhdl_shaped_container(conversion.operand, span);
    if (!source || source->second.element_domain != conversion.operand_domain) {
        return std::nullopt;
    }
    std::optional<RegisterId> xmap;
    if (conversion.xmap) {
        const auto lowered = lower_hir_expression(*conversion.xmap, 1U);
        if (!lowered || register_width(*lowered) != 1U) {
            return std::nullopt;
        }
        xmap = conform_hir_vhdl_shaped_domain(*lowered, Domain::Bit2);
    }
    const auto binary = [&](const BinaryOperator operation,
                            const RegisterId lhs, const RegisterId rhs,
                            const std::size_t width, const Domain domain) {
        const auto destination = allocate_register(width, domain);
        process_.operations.emplace_back(
            Binary { operation, destination, lhs, rhs });
        return destination;
    };
    const auto query = [&](const VhdlShapedAttribute attribute) {
        const auto destination = allocate_register(64U, Domain::Integer);
        process_.operations.emplace_back(VhdlShaped {
            VhdlShapedOperation::query,
            { },
            source->first,
            destination,
            { },
            { },
            { },
            0U,
            attribute,
            64U,
            { },
        });
        return destination;
    };
    const auto& profile = conversion.profile;
    const auto element_constant = [&](const Domain domain, const Logic9 state) {
        if (domain == Domain::Logic9) {
            return load_constant(PackedLogic4::from_logic9_msb_string(
                                     std::string(1U, runtime::to_char(state))),
                Domain::Logic9);
        }
        return load_integer(state == Logic9::one ? 1 : 0, 1U, domain);
    };
    const auto zero = load_integer(0, 64U, Domain::Integer);
    const auto one = load_integer(1, 64U, Domain::Integer);
    const auto length = query(VhdlShapedAttribute::length);
    const auto source_left = query(VhdlShapedAttribute::left);
    const auto source_ascending = binary(BinaryOperator::not_equal,
        query(VhdlShapedAttribute::ascending), zero, 1U, Domain::Boolean);
    // RESULT (LENGTH-1 downto 0), or (1 to LENGTH) for the mappings.
    const auto last = binary(BinaryOperator::subtract_signed, length, one,
        64U, Domain::Integer);
    const auto result = allocate_container_register(profile.type);
    process_.operations.emplace_back(VhdlShaped {
        VhdlShapedOperation::create,
        result,
        { },
        element_constant(profile.element_domain, Logic9::zero),
        conversion.ascending ? std::vector { one, length }
                             : std::vector { last, zero },
        { static_cast<std::uint8_t>(conversion.ascending ? 0U : 1U) },
        profile.type,
        0U,
        VhdlShapedAttribute::length,
        0U,
        { },
    });
    // The element at each position, from the leftmost of each.
    const auto position = allocate_register(64U, Domain::Integer);
    process_.operations.emplace_back(CopyRegister { position, zero });
    const auto head = static_cast<InstructionIndex>(process_.operations.size());
    const auto more = binary(BinaryOperator::less_signed, position, length,
        1U, Domain::Boolean);
    const auto branch = static_cast<InstructionIndex>(process_.operations.size());
    process_.operations.emplace_back(Branch {
        more, 0U, 0U, UnknownBranchPolicy::when_false });
    const auto body = static_cast<InstructionIndex>(process_.operations.size());
    const auto up = binary(BinaryOperator::add_signed, source_left, position,
        64U, Domain::Integer);
    const auto down = binary(BinaryOperator::subtract_signed, source_left,
        position, 64U, Domain::Integer);
    const auto source_index = allocate_register(64U, Domain::Integer);
    process_.operations.emplace_back(
        ConditionalSelect { source_index, source_ascending, up, down });
    const auto element = allocate_register(1U, conversion.operand_domain);
    process_.operations.emplace_back(VhdlShaped {
        VhdlShapedOperation::element_read,
        source->first,
        source->first,
        element,
        { source_index },
        { },
        { },
        0U,
        VhdlShapedAttribute::length,
        1U,
        { },
    });
    auto mapped = element;
    if (conversion.operand_domain == Domain::Bit2) {
        // A BIT is '0' or '1' of STD_ULOGIC alike.
        if (profile.element_domain != Domain::Bit2) {
            mapped = allocate_register(1U, profile.element_domain);
            process_.operations.emplace_back(CopyRegister { mapped, element });
        }
    } else if (conversion.name != Name::to_stdulogicvector
        && conversion.name != Name::to_stdlogicvector) {
        // The package body's tables: '0' and 'L' to '0', '1' and 'H' to
        // '1', 'Z' kept by TO_X01Z and 'U' by TO_UX01, every other value
        // XMAP (TO_BITVECTOR) or 'X'.
        std::vector<std::pair<Logic9, Logic9>> states {
            { Logic9::zero, Logic9::zero },
            { Logic9::l, Logic9::zero },
            { Logic9::one, Logic9::one },
            { Logic9::h, Logic9::one },
        };
        if (conversion.name == Name::to_x01z) {
            states.emplace_back(Logic9::z, Logic9::z);
        } else if (conversion.name == Name::to_ux01) {
            states.emplace_back(Logic9::u, Logic9::u);
        }
        mapped = xmap ? *xmap
                      : element_constant(profile.element_domain, Logic9::x);
        for (const auto& [state, image] : states) {
            const auto matches = binary(BinaryOperator::case_equal, element,
                element_constant(Domain::Logic9, state), 1U, Domain::Boolean);
            const auto selected = allocate_register(1U, profile.element_domain);
            process_.operations.emplace_back(ConditionalSelect { selected,
                matches, element_constant(profile.element_domain, image),
                mapped });
            mapped = selected;
        }
    }
    const auto result_index = conversion.ascending
        ? binary(BinaryOperator::add_signed, one, position, 64U, Domain::Integer)
        : binary(BinaryOperator::subtract_signed, last, position, 64U,
              Domain::Integer);
    process_.operations.emplace_back(VhdlShaped {
        VhdlShapedOperation::element_write,
        result,
        result,
        mapped,
        { result_index },
        { },
        { },
        0U,
        VhdlShapedAttribute::length,
        0U,
        { },
    });
    process_.operations.emplace_back(CopyRegister { position,
        binary(BinaryOperator::add_signed, position, one, 64U,
            Domain::Integer) });
    process_.operations.emplace_back(Jump { head });
    process_.operations[branch] = Branch {
        more,
        body,
        static_cast<InstructionIndex>(process_.operations.size()),
        UnknownBranchPolicy::when_false,
    };
    return result;
}

std::optional<std::optional<RegisterId>>
Lowerer::lower_hir_vhdl_shaped_to_integer(const semantic::ExpressionId operand,
    const bool signed_operand, const std::size_t width,
    const frontend::SourceSpan& span)
{
    using Domain = frontend::ValueDomain;
    using Logic9 = runtime::Logic9;
    const auto profile = hir_vhdl_shaped_relation_profile(operand);
    if (!profile || profile->constraints.size() != 1U
        || profile->outer_rank != 0U || !profile->members.empty()
        || profile->element_width != 1U
        || (profile->element_domain != Domain::Logic9
            && profile->element_domain != Domain::Bit2)
        || (width != 32U && width != 64U)) {
        return std::nullopt;
    }
    const auto value = lower_hir_vhdl_shaped_container(operand, span);
    if (!value) {
        return std::optional<RegisterId> { };
    }
    const auto container = value->first;
    const auto logic = profile->element_domain == Domain::Logic9;
    const auto emit_binary = [&](const BinaryOperator operation,
                                 const RegisterId lhs, const RegisterId rhs,
                                 const std::size_t bits, const Domain domain) {
        const auto destination = allocate_register(bits, domain);
        process_.operations.emplace_back(
            Binary { operation, destination, lhs, rhs });
        return destination;
    };
    const auto flag_binary = [&](const BinaryOperator operation,
                                 const RegisterId lhs, const RegisterId rhs) {
        return emit_binary(operation, lhs, rhs, 1U, Domain::Boolean);
    };
    const auto query = [&](const VhdlShapedAttribute attribute,
                           const std::size_t bits, const Domain domain) {
        const auto destination = allocate_register(bits, domain);
        process_.operations.emplace_back(VhdlShaped {
            VhdlShapedOperation::query,
            { },
            container,
            destination,
            { },
            { },
            { },
            0U,
            attribute,
            static_cast<std::uint32_t>(bits),
            { },
        });
        return destination;
    };
    const auto assign = [&](const RegisterId destination,
                            const RegisterId source) {
        process_.operations.emplace_back(CopyRegister { destination, source });
    };
    const auto state = [&](const Logic9 which) {
        PackedLogic4 constant(1U);
        constant.fill(which);
        return load_constant(std::move(constant), Domain::Logic9);
    };
    // The element at position `offset` from the left: its value as one
    // known bit, and whether it is 0, 1, L or H (TO_01, 16.8.5.3).
    const auto length = query(VhdlShapedAttribute::length, width,
        Domain::Integer);
    const auto left = query(VhdlShapedAttribute::left, width, Domain::Integer);
    const auto ascending = query(VhdlShapedAttribute::ascending, 1U,
        Domain::Boolean);
    const auto element_at = [&](const RegisterId offset)
        -> std::pair<RegisterId, RegisterId> {
        const auto up = emit_binary(BinaryOperator::add_signed, left, offset,
            width, Domain::Integer);
        const auto down = emit_binary(BinaryOperator::subtract_signed, left,
            offset, width, Domain::Integer);
        const auto index = allocate_register(width, Domain::Integer);
        process_.operations.emplace_back(
            ConditionalSelect { index, ascending, up, down });
        const auto element = allocate_register(1U, profile->element_domain);
        process_.operations.emplace_back(VhdlShaped {
            VhdlShapedOperation::element_read,
            container,
            container,
            element,
            { index },
            { },
            { },
            0U,
            VhdlShapedAttribute::length,
            1U,
            { },
        });
        if (!logic) {
            const auto bit = allocate_register(1U, Domain::Boolean);
            assign(bit, element);
            return { bit, load_integer(1, 1U, Domain::Boolean) };
        }
        const auto is = [&](const Logic9 which) {
            return flag_binary(BinaryOperator::case_equal, element,
                state(which));
        };
        const auto one = flag_binary(BinaryOperator::bit_or, is(Logic9::one),
            is(Logic9::h));
        const auto zero = flag_binary(BinaryOperator::bit_or,
            is(Logic9::zero), is(Logic9::l));
        return { one, flag_binary(BinaryOperator::bit_or, one, zero) };
    };
    const auto zero_offset = load_integer(0, width, Domain::Integer);
    const auto step = load_integer(1, width, Domain::Integer);
    // The value accumulates from the left element: shifted one place and
    // the element added (numeric_std-body TO_INTEGER: RESULT+RESULT), a
    // SIGNED value from all ones when its leftmost element is 1.
    const auto accumulated = allocate_register(width, Domain::Bit2);
    const auto known = allocate_register(1U, Domain::Boolean);
    const auto overflow = allocate_register(1U, Domain::Boolean);
    const auto offset = allocate_register(width, Domain::Integer);
    assign(accumulated, load_integer(0, width, Domain::Bit2));
    assign(known, load_integer(1, 1U, Domain::Boolean));
    assign(overflow, load_integer(0, 1U, Domain::Boolean));
    assign(offset, zero_offset);
    const auto empty = flag_binary(BinaryOperator::equal, length,
        zero_offset);
    if (signed_operand) {
        // A null value has no leftmost element to read.
        const auto skip = static_cast<InstructionIndex>(
            process_.operations.size());
        process_.operations.emplace_back(Jump { });
        const auto read_sign = static_cast<InstructionIndex>(
            process_.operations.size());
        const auto sign = element_at(zero_offset).first;
        const auto all_ones = allocate_register(width, Domain::Bit2);
        process_.operations.emplace_back(ConditionalSelect { all_ones, sign,
            load_constant(PackedLogic4(width, Logic4::one), Domain::Bit2),
            load_integer(0, width, Domain::Bit2) });
        assign(accumulated, all_ones);
        const auto done = static_cast<InstructionIndex>(
            process_.operations.size());
        process_.operations[skip] = Branch { empty, done, read_sign,
            UnknownBranchPolicy::when_false };
    }
    // while offset < length loop
    const auto head = static_cast<InstructionIndex>(process_.operations.size());
    const auto more = flag_binary(BinaryOperator::less_signed, offset, length);
    const auto test = static_cast<InstructionIndex>(process_.operations.size());
    process_.operations.emplace_back(Jump { });
    const auto body = static_cast<InstructionIndex>(process_.operations.size());
    const auto [bit, valid] = element_at(offset);
    assign(known, flag_binary(BinaryOperator::bit_and, known, valid));
    // Shifting out a significant bit leaves INTEGER's range: for UNSIGNED
    // any 1 reaching the sign position, for SIGNED a sign position that
    // differs from the bit after it.
    const auto top = allocate_register(1U, Domain::Bit2);
    process_.operations.emplace_back(Extract { top, accumulated,
        static_cast<std::uint32_t>(width - 1U), 1U });
    const auto next = allocate_register(1U, Domain::Bit2);
    process_.operations.emplace_back(Extract { next, accumulated,
        static_cast<std::uint32_t>(width - 2U), 1U });
    const auto lost = signed_operand
        ? emit_binary(BinaryOperator::bit_xor, top, next, 1U, Domain::Bit2)
        : next;
    const auto lost_flag = allocate_register(1U, Domain::Boolean);
    assign(lost_flag, lost);
    assign(overflow, flag_binary(BinaryOperator::bit_or, overflow, lost_flag));
    const auto doubled = emit_binary(BinaryOperator::add_unsigned, accumulated,
        accumulated, width, Domain::Bit2);
    const auto widened = allocate_register(width, Domain::Bit2);
    assign(widened, resize_register(bit, width, false));
    assign(accumulated, emit_binary(BinaryOperator::bit_or, doubled, widened,
        width, Domain::Bit2));
    assign(offset, emit_binary(BinaryOperator::add_signed, offset, step,
        width, Domain::Integer));
    process_.operations.emplace_back(Jump { head });
    const auto exit = static_cast<InstructionIndex>(process_.operations.size());
    process_.operations[test] = Branch { more, body, exit,
        UnknownBranchPolicy::when_false };
    const auto location = runtime_source_location(span);
    // A null value warns and gives 0 (numeric_std-body and numeric_bit-body
    // TO_INTEGER, by the element type: STD_ULOGIC or BIT).
    process_.operations.emplace_back(Assert {
        flag_binary(BinaryOperator::bit_xor, empty,
            load_integer(1, 1U, Domain::Boolean)),
        logic ? "NUMERIC_STD.TO_INTEGER: null detected, returning 0"
              : "NUMERIC_BIT.TO_INTEGER: null detected, returning 0",
        AssertionSeverity::warning,
        location,
    });
    // A metavalue warns and gives 0, as for a value of static length, with
    // the NUMERIC_STD body's text (only STD_ULOGIC elements hold one).
    process_.operations.emplace_back(Assert {
        known,
        "NUMERIC_STD.TO_INTEGER: metavalue detected, returning 0",
        AssertionSeverity::warning,
        location,
    });
    const auto in_range = allocate_register(1U, Domain::Boolean);
    process_.operations.emplace_back(ConditionalSelect { in_range, known,
        flag_binary(BinaryOperator::bit_xor, overflow,
            load_integer(1, 1U, Domain::Boolean)),
        load_integer(1, 1U, Domain::Boolean) });
    process_.operations.emplace_back(Assert {
        in_range,
        "VHDL numeric to_integer operand is outside the predefined integer "
        "range",
        AssertionSeverity::failure,
        location,
        runtime::simir::RunTimeCheck::value_range,
    });
    const auto result = allocate_register(width, Domain::Integer);
    const auto selected = allocate_register(width, Domain::Bit2);
    process_.operations.emplace_back(ConditionalSelect { selected, known,
        accumulated, load_integer(0, width, Domain::Bit2) });
    assign(result, selected);
    return std::optional { result };
}

RegisterId Lowerer::conform_hir_vhdl_shaped_domain(
    const RegisterId value, const frontend::ValueDomain domain)
{
    // A shaped payload holds its elements in one representation, so an
    // operand in another (a literal typed as STD_ULOGIC, say) is converted.
    if (domain == frontend::ValueDomain::Unknown
        || register_domain(value) == domain) {
        return value;
    }
    if (is_two_state_domain(domain)
        && !is_two_state_domain(register_domain(value))) {
        const auto converted = convert_to_two_state(value);
        if (register_domain(converted) == domain) {
            return converted;
        }
        const auto relabeled = allocate_register(register_width(converted), domain);
        process_.operations.emplace_back(CopyRegister { relabeled, converted });
        return relabeled;
    }
    const auto converted = allocate_register(register_width(value), domain);
    process_.operations.emplace_back(CopyRegister { converted, value });
    return converted;
}

std::optional<Lowerer::HirVhdlShapedProfile>
Lowerer::hir_vhdl_shaped_open_profile(
    const semantic::vhdl::SubtypeIndication& subtype,
    const bool string_elements) const
{
    if (specialized_hir_unit_ == nullptr) {
        return std::nullopt;
    }
    // The array type itself, without the index constraints of subtypes.
    auto current = subtype;
    std::unordered_set<std::uint32_t> visited;
    for (;;) {
        if (current.builtin_type != semantic::vhdl::BuiltinTypeIdentity::none) {
            // The mark as written, with what the analysis stored for it
            // (a STANDARD type has no declaration, 16.3; gate BD2 K3).
            semantic::vhdl::SubtypeIndication open;
            open.type_mark = current.type_mark;
            open.written_type_mark = current.written_type_mark;
            open.provided_type = current.provided_type;
            open.builtin_type = current.builtin_type;
            open.domain = current.domain;
            open.unconstrained = true;
            return hir_vhdl_shaped_profile(open, true, string_elements);
        }
        if (!current.type_mark.target.valid()
            || !visited.insert(current.type_mark.target.value()).second) {
            return std::nullopt;
        }
        const auto type = specialized_hir_unit_->find_type(current.type_mark.target);
        if (!type || type->vhdl == nullptr) {
            return std::nullopt;
        }
        if (type->vhdl->form == semantic::vhdl::TypeForm::array) {
            semantic::vhdl::SubtypeIndication open;
            open.type_mark = current.type_mark;
            open.domain = current.domain;
            open.unconstrained = true;
            return hir_vhdl_shaped_profile(open, true, string_elements);
        }
        if (type->vhdl->form != semantic::vhdl::TypeForm::subtype
            && type->vhdl->form != semantic::vhdl::TypeForm::alias) {
            return std::nullopt;
        }
        current = type->vhdl->base;
    }
}

bool Lowerer::hir_vhdl_elaborated_constant(
    const semantic::vhdl::Declaration& declaration) const
{
    if (declaration.form != semantic::vhdl::DeclarationForm::constant
        || !declaration.subtype || !declaration.initializer) {
        return false;
    }
    // Bounds known only at run time: a shaped object (5.3.2.2), or a
    // shaped record object (5.3.3).
    if (hir_vhdl_shaped_profile(*declaration.subtype)
        || hir_vhdl_shaped_record_object_profile(declaration)) {
        return true;
    }
    const auto effective = hir_effective_vhdl_subtype(*declaration.subtype);
    // An unconstrained array constant takes the bounds of its value
    // (6.4.2.2), here known only when the value is evaluated: the shaped
    // object made when the declaration is elaborated.
    if (effective && effective->unconstrained
        && effective->domain != semantic::vhdl::ValueDomain::string
        && (hir_vhdl_runtime_shaped_argument(*declaration.initializer)
            || hir_vhdl_shaped_value_profile(*declaration.initializer))) {
        return true;
    }
    // A STRING value that does not fold (`constant s : string := d(n)`) is
    // computed once, when the declaration is elaborated (14.4.2.5), not at
    // each read.
    if (effective && effective->domain == semantic::vhdl::ValueDomain::string
        && !specialized_hir_unit_->evaluate_string_expression(
            *declaration.initializer)) {
        return true;
    }
    // A scalar value that does not fold (`constant len : integer :=
    // p'length`, `constant C_INIT_VALUE : std_logic := target` of a signal
    // formal) keeps the value it had when the declaration was elaborated
    // (6.4.2.2, 14.4.2.5), whatever it was computed from changes later.
    // Only a scalar: records and arrays keep their own paths.
    const bool composite = [&] {
        auto type_id = declaration.subtype->type_mark.target;
        while (type_id.valid()) {
            const auto type = specialized_hir_unit_->find_type(type_id);
            if (!type || type->vhdl == nullptr) {
                return true;
            }
            if (type->vhdl->form == semantic::vhdl::TypeForm::array
                || type->vhdl->form == semantic::vhdl::TypeForm::record) {
                return true;
            }
            if (type->vhdl->form != semantic::vhdl::TypeForm::subtype
                && type->vhdl->form != semantic::vhdl::TypeForm::alias) {
                return false;
            }
            type_id = type->vhdl->base.type_mark.target;
        }
        return false;
    }();
    using Domain = semantic::vhdl::ValueDomain;
    const bool scalar_domain = effective
        && (effective->domain == Domain::integer
            || effective->domain == Domain::bit2
            || effective->domain == Domain::logic4
            || effective->domain == Domain::logic9
            || effective->domain == Domain::boolean);
    return scalar_domain && !composite
        && std::ranges::none_of(effective->constraints,
            [](const semantic::vhdl::RangeConstraint& constraint) {
                return constraint.kind
                    == semantic::vhdl::RangeKind::array_index;
            })
        && !hir_constant_integer(*declaration.initializer)
        && (effective->domain == Domain::integer
            || !specialized_hir_unit_->evaluate_vhdl_constant_expression(
                *declaration.initializer));
}

bool Lowerer::hir_vhdl_shaped_active() const
{
    if (specialized_hir_unit_ == nullptr) {
        return false;
    }
    if (!hir_vhdl_shaped_locals_.empty() || hir_vhdl_shaped_context_profile_) {
        return true;
    }
    // The scan reads the design's types through the unit. A unit that
    // replaces no VHDL type finds the design's records, so its scan is the
    // scan of every other such unit of the design: the access types'
    // declarations keep their scope and native identity under declaration
    // replacements (vhdl_standard_library_access_type), and the heap
    // profiles it consults are kept by type until the process reset, which
    // also clears hir_vhdl_shaped_active_unit_. Unit swaps between such
    // units (derived parameter units among them) then do not rescan. A
    // unit that replaces types is scanned for itself.
    const auto* const design = &specialized_hir_unit_->design();
    const bool replaces = specialized_hir_unit_->replaces_vhdl_types();
    const bool current = hir_vhdl_shaped_active_unit_ != nullptr
        && (replaces || hir_vhdl_shaped_active_replaces_
                ? hir_vhdl_shaped_active_unit_ == specialized_hir_unit_
                : hir_vhdl_shaped_active_design_ == design);
    if (!current) {
        hir_vhdl_shaped_active_unit_ = specialized_hir_unit_;
        hir_vhdl_shaped_active_design_ = design;
        hir_vhdl_shaped_active_replaces_ = replaces;
        hir_vhdl_shaped_active_types_ = false;
        for (const auto& stored : specialized_hir_unit_->design().vhdl_hir.types()) {
            const auto type = specialized_hir_unit_->find_type(stored.id);
            if (type && type->vhdl != nullptr
                && type->vhdl->form == semantic::vhdl::TypeForm::access
                && !vhdl_standard_library_access_type(
                    *specialized_hir_unit_, *type->vhdl)
                && hir_vhdl_shaped_heap_profile(*type->vhdl)) {
                hir_vhdl_shaped_active_types_ = true;
                break;
            }
        }
        shaped_rejected(hir_vhdl_shaped_active_types_
                ? "active: shaped access type"
                : "inactive: no shaped access type");
    }
    return hir_vhdl_shaped_active_types_;
}

std::optional<Lowerer::HirVhdlShapedProfile>
Lowerer::hir_vhdl_shaped_heap_profile(
    const semantic::vhdl::TypeDefinition& access_type) const
{
    if (const auto found = hir_vhdl_shaped_heap_profiles_.find(
            access_type.id.value());
        found != hir_vhdl_shaped_heap_profiles_.end()) {
        return found->second;
    }
    std::optional<HirVhdlShapedProfile> profile;
    // Each object of an unconstrained array type has its own bounds
    // (5.3.2.2, 9.3.7), a STRING's included. STD.TEXTIO.LINE, the access
    // type the TEXTIO subprograms read and write (16.4), keeps its STRING
    // objects in string storage, their bounds 1 to their length.
    const bool textio_line
        = hir_resolver().vhdl_provided_type_of(access_type.id)
        == semantic::vhdl::ProvidedType::textio_line;
    if (access_type.designated_subtype && !textio_line) {
        profile = hir_vhdl_shaped_record_profile(
            *access_type.designated_subtype);
        if (!profile) {
            profile = hir_vhdl_shaped_profile(
                *access_type.designated_subtype, true, true);
        }
    }
    hir_vhdl_shaped_heap_profiles_.emplace(access_type.id.value(), profile);
    return profile;
}

const Lowerer::HirVhdlShapedLocal* Lowerer::hir_vhdl_shaped_heap_view(
    const semantic::ExpressionId expression_id, const bool prefix) const
{
    const auto expression = specialized_hir_unit_->find_expression(
        expression_id);
    if (!expression || expression->vhdl == nullptr) {
        return nullptr;
    }
    const auto& source = *expression->vhdl;
    // An array element of a designated record (`p.e`, IEEE 1076-2008 8.3).
    if (const auto path = hir_vhdl_shaped_record_path(expression_id)) {
        return hir_vhdl_shaped_member_view(expression_id, *path);
    }
    std::optional<semantic::ExpressionId> handle;
    // An element or member of a composite as the handle (below).
    bool part_handle { };
    if (source.kind == semantic::vhdl::ExpressionKind::call
        && source.marker == support::ExpressionMarker::vhdl_dereference
        && source.operands.size() == 1U) {
        handle = source.operands.front();
    } else if (prefix
        && (source.kind == semantic::vhdl::ExpressionKind::name
            || source.kind == semantic::vhdl::ExpressionKind::index
            || (source.kind == semantic::vhdl::ExpressionKind::call
                && source.marker == support::ExpressionMarker::vhdl_member))) {
        // An access value held by a variable, or by an element or member
        // of a composite (`r(i).p'RANGE`, `r(i).p(j)`): a prefix of an
        // access type denotes the designated object (IEEE 1076-2008 8.1).
        handle = expression_id;
        part_handle = source.kind != semantic::vhdl::ExpressionKind::name;
    } else {
        return nullptr;
    }
    // A prefix's expression subtype may already be the designated one; the
    // declaration a name denotes names the access type. An element or
    // member has the type its subtype gives: the declaration of its root
    // object (an access value `p` in `p(i).e`) is not its own.
    const semantic::vhdl::TypeDefinition* type { };
    if (const auto subtype = hir_vhdl_expression_subtype(*handle)) {
        type = hir_vhdl_access_type_definition(*subtype);
    }
    for (const auto declaration :
        { hir_target_declaration(*handle), hir_referenced_declaration(*handle) }) {
        if (type != nullptr || !declaration || part_handle) {
            continue;
        }
        const auto found = specialized_hir_unit_->find_declaration(*declaration);
        if (found && found->vhdl != nullptr && found->vhdl->subtype) {
            type = hir_vhdl_access_type_definition(*found->vhdl->subtype);
        }
    }
    if (type == nullptr) {
        {
        const auto handle_expression = specialized_hir_unit_->find_expression(*handle);
        return (shaped_rejected("heap view: no access type for '"
                    + (handle_expression && handle_expression->vhdl != nullptr
                            ? handle_expression->vhdl->text : std::string { })
                    + "'"),
            nullptr);
    }
    }
    auto profile = hir_vhdl_shaped_heap_profile(*type);
    // A designated record is reached through its elements.
    if (!profile || !profile->members.empty()) {
        return nullptr;
    }
    auto& view = hir_vhdl_shaped_heap_views_[handle->value()];
    view.profile = std::move(*profile);
    view.heap_handle = *handle;
    view.access_type = type;
    return &view;
}

const Lowerer::HirVhdlShapedLocal* Lowerer::hir_vhdl_shaped_prefix(
    const semantic::ExpressionId expression_id) const
{
    if (const auto* local = hir_vhdl_shaped_name(expression_id)) {
        return local;
    }
    return hir_vhdl_shaped_heap_view(expression_id, true);
}

std::optional<Lowerer::HirVhdlShapedBound> Lowerer::bind_hir_vhdl_shaped(
    const HirVhdlShapedLocal& local, const frontend::SourceSpan& span,
    const bool load)
{
    HirVhdlShapedBound bound;
    bound.local = local;
    // A row of an array of open arrays (8.4): a value of the row's ranges.
    if (local.row_of) {
        auto row = hir_vhdl_shaped_row(*local.row_of);
        auto base = row ? bind_hir_vhdl_shaped(*row->local, span, load)
                        : std::nullopt;
        if (!base) {
            return std::nullopt;
        }
        row->local = &base->local;
        auto read = lower_hir_vhdl_shaped_access(
            *row, VhdlShapedOperation::element_read);
        if (!read) {
            return std::nullopt;
        }
        bound.local.container = allocate_container_register(
            local.profile.type);
        read->target = bound.local.container;
        bound.row_read = std::move(*read);
        bound.row_base
            = std::make_shared<const HirVhdlShapedBound>(std::move(*base));
        if (load) {
            process_.operations.emplace_back(*bound.row_read);
        }
        return bound;
    }
    // An element of a shaped record object (IEEE 1076-2008 8.3): read from
    // the record's aggregate container, whose index register is ignored,
    // and written back by store_hir_vhdl_shaped.
    if (!local.view_of && local.record_container) {
        bound.local.container = allocate_container_register(
            local.profile.type);
        bound.local.record_container.reset();
        bound.handle = load_integer(0, 32U, frontend::ValueDomain::Bit2);
        bound.heap_objects = *local.record_container;
    } else if (!local.view_of
        && (local.heap_handle || local.heap_handle_declaration)
        && local.access_type != nullptr) {
        auto* heap = hir_vhdl_access_heap(*local.access_type, span);
        if (heap == nullptr || !heap->shaped) {
            return std::nullopt;
        }
        HirVhdlShapedRecordPath path;
        path.handle = local.heap_handle;
        path.handle_declaration = local.heap_handle_declaration;
        const auto handle = lower_hir_vhdl_shaped_handle(path, *heap, span);
        if (!handle) {
            return std::nullopt;
        }
        bound.local.container = allocate_container_register(local.profile.type);
        bound.handle = *handle;
        bound.heap_objects = heap->objects;
    }
    if (load) {
        load_hir_vhdl_shaped(bound);
    }
    return bound;
}

void Lowerer::load_hir_vhdl_shaped(const HirVhdlShapedBound& bound)
{
    if (bound.row_read) {
        load_hir_vhdl_shaped(*bound.row_base);
        process_.operations.emplace_back(*bound.row_read);
        return;
    }
    // A view of a variable (6.6.2): the object's current elements, by
    // position, under the alias's own bounds.
    if (bound.local.view_of) {
        process_.operations.emplace_back(VhdlShaped {
            VhdlShapedOperation::assign,
            bound.local.container,
            *bound.local.view_of,
            { },
            { },
            { },
            { },
            0U,
            VhdlShapedAttribute::length,
            0U,
            { },
        });
        return;
    }
    if (bound.handle) {
        process_.operations.emplace_back(ContainerElementRead {
            bound.local.container, bound.heap_objects, *bound.handle, false,
            bound.local.heap_members });
    }
}

void Lowerer::store_hir_vhdl_shaped(const HirVhdlShapedBound& bound)
{
    if (bound.row_read) {
        auto write = *bound.row_read;
        write.operation = VhdlShapedOperation::element_write;
        write.target = write.source;
        lower_hir_vhdl_shaped_row_copy(write, bound.row_base->local.profile,
            bound.local.container, { });
        store_hir_vhdl_shaped(*bound.row_base);
        return;
    }
    // A write through a view is a write of the viewed variable's elements
    // (6.6.2), which keep the variable's bounds (10.6.2.1).
    if (bound.local.view_of) {
        process_.operations.emplace_back(VhdlShaped {
            VhdlShapedOperation::assign,
            *bound.local.view_of,
            bound.local.container,
            { },
            { },
            { },
            { },
            0U,
            VhdlShapedAttribute::length,
            0U,
            { },
        });
    }
    if (bound.handle) {
        process_.operations.emplace_back(ContainerElementWrite {
            bound.heap_objects, *bound.handle, bound.local.container, false,
            bound.local.heap_members });
    }
}

std::optional<RegisterId> Lowerer::lower_hir_vhdl_shaped_allocator(
    const HirVhdlAccessHeap& heap,
    const std::span<const semantic::vhdl::RangeConstraint> constraints,
    const std::optional<semantic::ExpressionId> initializer,
    const std::optional<semantic::vhdl::SubtypeIndication>& allocated,
    const frontend::SourceSpan& span)
{
    const auto& profile = *heap.shaped;
    // A record: `new T` takes its open elements' ranges from T's element
    // constraints, `new T'(v)` from v (9.3.7).
    if (!profile.members.empty()) {
        const auto container = initializer
            ? lower_hir_vhdl_shaped_materialize(profile, *initializer, span)
            : lower_hir_vhdl_shaped_create(profile,
                  allocated.value_or(profile.subtype));
        if (!container) {
            return (shaped_rejected("record allocator"), std::nullopt);
        }
        return issue_hir_vhdl_access_handle(
            heap, span, [&](const RegisterId handle) {
                process_.operations.emplace_back(ContainerElementWrite {
                    heap.objects, handle, *container, false, { } });
            });
    }
    const auto container = allocate_container_register(profile.type);
    const auto fill = load_hir_vhdl_shaped_element_default(profile);
    const auto create = [&](std::vector<RegisterId> bounds,
                            std::vector<std::uint8_t> directions) {
        process_.operations.emplace_back(VhdlShaped {
            VhdlShapedOperation::create,
            container,
            { },
            fill,
            std::move(bounds),
            std::move(directions),
            profile.type,
            0U,
            VhdlShapedAttribute::length,
            0U,
            { },
        });
    };
    const auto bound_register = [&](const std::optional<std::int64_t> constant,
                                    const std::optional<semantic::ExpressionId> source)
        -> std::optional<RegisterId> {
        if (constant) {
            return load_integer(*constant, 64U, frontend::ValueDomain::Integer);
        }
        if (source) {
            const auto width = hir_expression_width(
                *source, hir_process_scope_).value_or(32U);
            // An enumeration bound is its position, unsigned (audit r50 S2:
            // `new arr(lo to hi)` with BIT bounds '0' and '1' had length 0).
            const auto value = lower_hir_expression(*source, width);
            // STD_ULOGIC bounds stay refused when used (audit r51 F1).
            return value && (register_domain(*value) == frontend::ValueDomain::Bit2
                       || register_domain(*value) == frontend::ValueDomain::Boolean)
                ? discrete_position_register(*value)
                : value;
        }
        return std::nullopt;
    };
    if (!initializer) {
        // `new T(r)`: the allocator's index constraint (9.3.7).
        if (constraints.size() != profile.constraints.size()) {
            return (shaped_rejected("allocator constraints"), std::nullopt);
        }
        std::vector<RegisterId> bounds;
        std::vector<std::uint8_t> directions;
        for (const auto& constraint : constraints) {
            const auto left = bound_register(
                constraint.left ? constraint.left : hir_range_left(constraint),
                constraint.left_expression);
            const auto right = bound_register(
                constraint.right ? constraint.right : hir_range_right(constraint),
                constraint.right_expression);
            if (!left || !right) {
                return (shaped_rejected("allocator bounds"), std::nullopt);
            }
            bounds.push_back(*left);
            bounds.push_back(*right);
            const bool descending = constraint.direction_from_bounds
                ? hir_vhdl_range_direction(constraint, hir_process_scope_)
                      .value_or(constraint.descending)
                : constraint.descending;
            directions.push_back(descending ? 1U : 0U);
        }
        create(std::move(bounds), std::move(directions));
        if (profile.element_domain == frontend::ValueDomain::String) {
            check_hir_vhdl_shaped_string_bounds(container, span);
        } else if (constraints.size() == 1U) {
            check_hir_vhdl_shaped_index_subtype(container,
                heap.designated_subtype, hir_process_scope_, span);
        }
    } else if (const auto shaped_value = constraints.size() == 1U
                   && profile.constraints.size() == 1U
                   && profile.element_domain != frontend::ValueDomain::String
            ? hir_vhdl_shaped_qualified_value(*initializer, profile,
                  heap.designated_subtype)
            : std::nullopt) {
        // `new T'(v)` with T a constrained array subtype and v a value whose
        // length is known only when it is evaluated (a shaped object or
        // call result): the object has T's index range (9.3.7), v's elements
        // by position after the same length check (9.3.5, 10.6.2.1).
        const auto& constraint = constraints.front();
        const auto left = bound_register(
            constraint.left ? constraint.left : hir_range_left(constraint),
            constraint.left_expression);
        const auto right = bound_register(
            constraint.right ? constraint.right : hir_range_right(constraint),
            constraint.right_expression);
        const auto length = lower_hir_vhdl_range_length(
            constraint, std::nullopt, &span);
        const auto source = left && right && length
            ? lower_hir_vhdl_shaped_container(*shaped_value, span)
            : std::nullopt;
        if (!source) {
            return (shaped_rejected("qualified allocator shaped value"),
                std::nullopt);
        }
        const auto value_length = allocate_register(
            register_width(*length), frontend::ValueDomain::Integer);
        process_.operations.emplace_back(VhdlShaped {
            VhdlShapedOperation::query,
            { },
            source->first,
            value_length,
            { },
            { },
            { },
            0U,
            VhdlShapedAttribute::length,
            static_cast<std::uint32_t>(register_width(*length)),
            { },
        });
        const auto same_length = allocate_register(
            1U, frontend::ValueDomain::Boolean);
        process_.operations.emplace_back(Binary {
            BinaryOperator::equal, same_length, *length, value_length });
        process_.operations.emplace_back(Assert {
            same_length,
            "VHDL qualified allocator value does not have the length "
            "of its type mark's subtype (IEEE 1076-2008 9.3.5, 9.3.7)",
            AssertionSeverity::failure,
            runtime_source_location(span),
            runtime::simir::RunTimeCheck::length,
        });
        const bool descending = constraint.direction_from_bounds
            ? hir_vhdl_range_direction(constraint, hir_process_scope_)
                  .value_or(constraint.descending)
            : constraint.descending;
        create({ *left, *right }, { static_cast<std::uint8_t>(
                                      descending ? 1U : 0U) });
        process_.operations.emplace_back(VhdlShaped {
            VhdlShapedOperation::assign,
            container,
            source->first,
            { },
            { },
            { },
            { },
            0U,
            VhdlShapedAttribute::length,
            0U,
            { },
        });
    } else if (constraints.size() == 1U && profile.constraints.size() == 1U
        && profile.element_domain != frontend::ValueDomain::String) {
        // `new T'(v)` with T a constrained array subtype: the qualified
        // expression converts v to T (9.3.5), so the object has T's index
        // range (9.3.7) and v must have its length; an array is never
        // resized (10.6.2.1).
        auto value_id = *initializer;
        for (;;) {
            const auto qualified = specialized_hir_unit_->find_expression(
                value_id);
            if (!qualified || qualified->vhdl == nullptr
                || qualified->vhdl->kind != semantic::vhdl::ExpressionKind::call
                || qualified->vhdl->marker
                    != support::ExpressionMarker::vhdl_qualified
                || qualified->vhdl->operands.size() != 1U) {
                break;
            }
            value_id = qualified->vhdl->operands.front();
        }
        const auto& constraint = constraints.front();
        const auto left = bound_register(
            constraint.left ? constraint.left : hir_range_left(constraint),
            constraint.left_expression);
        const auto right = bound_register(
            constraint.right ? constraint.right : hir_range_right(constraint),
            constraint.right_expression);
        const auto value_width = hir_expression_width(
            value_id, hir_process_scope_, &heap.designated_subtype);
        if (!left || !right || !value_width || *value_width == 0U
            || *value_width % profile.element_width != 0U) {
            return (shaped_rejected("qualified allocator value"),
                std::nullopt);
        }
        const auto value_length = *value_width / profile.element_width;
        const auto length = lower_hir_vhdl_range_length(
            constraint, std::nullopt, &span);
        if (!length) {
            return (shaped_rejected("qualified allocator range"),
                std::nullopt);
        }
        const auto static_left = constraint.left ? constraint.left
                                                 : hir_range_left(constraint);
        const auto static_right = constraint.right
            ? constraint.right : hir_range_right(constraint);
        if (static_left && static_right && !constraint.direction_from_bounds) {
            const bool null_range = constraint.descending
                ? *static_left < *static_right
                : *static_left > *static_right;
            const auto static_length = null_range
                ? std::uint64_t { }
                : index_distance(*static_left, *static_right) + 1U;
            if (static_length != value_length) {
                report("FSIM-ELAB-VHACCESS-023",
                    "the qualified allocator value does not have the length "
                    "of its type mark's subtype (IEEE 1076-2008 9.3.5, "
                    "9.3.7)",
                    span);
                return std::nullopt;
            }
        } else {
            const auto expected = load_integer(
                static_cast<std::int64_t>(value_length), 32U,
                frontend::ValueDomain::Integer);
            const auto same_length = allocate_register(
                1U, frontend::ValueDomain::Boolean);
            process_.operations.emplace_back(Binary {
                BinaryOperator::equal, same_length, *length, expected });
            process_.operations.emplace_back(Assert {
                same_length,
                "VHDL qualified allocator value does not have the length "
                "of its type mark's subtype (IEEE 1076-2008 9.3.5, 9.3.7)",
                AssertionSeverity::failure,
                runtime_source_location(span),
                runtime::simir::RunTimeCheck::length,
            });
        }
        const auto lowered = lower_hir_vhdl_shaped_value(
            value_id, profile, value_width);
        if (!lowered) {
            return std::nullopt;
        }
        const bool descending = constraint.direction_from_bounds
            ? hir_vhdl_range_direction(constraint, hir_process_scope_)
                  .value_or(constraint.descending)
            : constraint.descending;
        create({ *left, *right }, { static_cast<std::uint8_t>(
                                      descending ? 1U : 0U) });
        process_.operations.emplace_back(VhdlShaped {
            VhdlShapedOperation::from_packed,
            container,
            { },
            *lowered,
            { },
            { },
            { },
            0U,
            VhdlShapedAttribute::length,
            0U,
            { },
        });
    } else {
        // `new T'(v)`: the value supplies the bounds (9.3.7).
        auto value_id = *initializer;
        for (;;) {
            const auto qualified = specialized_hir_unit_->find_expression(
                value_id);
            if (!qualified || qualified->vhdl == nullptr
                || qualified->vhdl->kind != semantic::vhdl::ExpressionKind::call
                || qualified->vhdl->marker
                    != support::ExpressionMarker::vhdl_qualified
                || qualified->vhdl->operands.size() != 1U) {
                break;
            }
            value_id = qualified->vhdl->operands.front();
        }
        if (const auto* source = hir_vhdl_shaped_name(value_id)) {
            const auto bound = bind_hir_vhdl_shaped(*source, span);
            if (!bound) {
                return std::nullopt;
            }
            return issue_hir_vhdl_access_handle(
                heap, span, [&](const RegisterId handle) {
                    process_.operations.emplace_back(ContainerElementWrite {
                        heap.objects, handle, bound->local.container, false,
                        { } });
                });
        }
        // A STRING value whose bounds no static subtype gives.
        if (const auto string_value = lower_hir_vhdl_shaped_string_value(
                profile, value_id, span)) {
            if (!*string_value) {
                return std::nullopt;
            }
            return issue_hir_vhdl_access_handle(
                heap, span, [&](const RegisterId handle) {
                    process_.operations.emplace_back(ContainerElementWrite {
                        heap.objects, handle, **string_value, false, { } });
                });
        }
        // An array of unconstrained arrays: the value's element subtype
        // supplies the element's index ranges (5.3.2.2).
        std::vector<HirPackedRange> inner;
        if (profile.outer_rank == 1U) {
            const auto shape = hir_vhdl_shape(value_id);
            if (!shape) {
                return (shaped_rejected("allocator element shape"),
                    std::nullopt);
            }
            const auto element = std::ranges::find_if(
                shape->element_constraints,
                [](const semantic::vhdl::ElementConstraint& constraint) {
                    return constraint.path.size() == 1U
                        && constraint.path.front().empty();
                });
            if (element == shape->element_constraints.end()) {
                return (shaped_rejected("allocator element shape"),
                    std::nullopt);
            }
            for (const auto& constraint : element->constraints) {
                if (constraint.kind != semantic::vhdl::RangeKind::array_index) {
                    continue;
                }
                const auto left = constraint.left ? constraint.left
                    : constraint.left_expression
                    ? hir_constant_integer(*constraint.left_expression)
                    : std::nullopt;
                const auto right = constraint.right ? constraint.right
                    : constraint.right_expression
                    ? hir_constant_integer(*constraint.right_expression)
                    : std::nullopt;
                if (!left || !right) {
                    return (shaped_rejected("allocator element bounds"),
                        std::nullopt);
                }
                inner.push_back({ *left, *right, constraint.descending });
            }
        }
        if (profile.constraints.size() != 1U + inner.size()) {
            return (shaped_rejected("allocator value rank"), std::nullopt);
        }
        const auto value_source = specialized_hir_unit_->find_expression(value_id);
        auto width = hir_expression_width(*initializer, hir_process_scope_,
            &heap.designated_subtype);
        semantic::vhdl::Declaration inferred_value;
        inferred_value.scope = value_source && value_source->vhdl != nullptr
            ? value_source->vhdl->scope : semantic::ScopeId { };
        inferred_value.form = semantic::vhdl::DeclarationForm::constant;
        inferred_value.subtype = heap.designated_subtype;
        inferred_value.subtype->constraints.clear();
        inferred_value.subtype->unconstrained = true;
        inferred_value.initializer = value_id;
        std::size_t proven_width { };
        const auto range = hir_vhdl_unconstrained_constant_range(
            inferred_value, width.value_or(0U), hir_process_scope_,
            &proven_width);
        if (proven_width != 0U) {
            width = proven_width;
        }
        // `new T'("")`: a string literal of no characters, whose context
        // leaves its range open, is a null array from the index subtype's
        // 'LEFT in its direction (IEEE 1076-2008 9.3.2, 9.3.3.3).
        const auto empty_literal = [&] {
            auto literal = value_source;
            if (literal && literal->vhdl != nullptr
                && literal->vhdl->kind == semantic::vhdl::ExpressionKind::call
                && literal->vhdl->marker
                    == support::ExpressionMarker::vhdl_qualified
                && literal->vhdl->operands.size() == 1U) {
                literal = specialized_hir_unit_->find_expression(
                    literal->vhdl->operands.front());
            }
            return literal && literal->vhdl != nullptr
                && literal->vhdl->kind
                    == semantic::vhdl::ExpressionKind::string_literal
                && literal->vhdl->decoded_string
                && literal->vhdl->decoded_string->empty();
        }();
        if (empty_literal && inner.empty()) {
            const auto open = hir_vhdl_open_array_range(
                heap.designated_subtype, inferred_value.scope,
                hir_process_scope_, 1U, 0U);
            if (!open) {
                return (shaped_rejected("allocator null range"), std::nullopt);
            }
            const auto left = open->range.left;
            if (left == (open->range.descending
                        ? std::numeric_limits<std::int64_t>::max()
                        : std::numeric_limits<std::int64_t>::min())) {
                return (shaped_rejected("allocator null range"), std::nullopt);
            }
            create({ load_integer(left, 64U, frontend::ValueDomain::Integer),
                       load_integer(open->range.descending ? left + 1 : left - 1,
                           64U, frontend::ValueDomain::Integer) },
                { open->range.descending ? std::uint8_t { 1U }
                                         : std::uint8_t { 0U } });
            return issue_hir_vhdl_access_handle(
                heap, span, [&](const RegisterId handle) {
                    process_.operations.emplace_back(ContainerElementWrite {
                        heap.objects, handle, container, false, { } });
                });
        }
        // A value whose length is known only when it is evaluated (a
        // concatenation with a dereference, a slice with run-time bounds):
        // the allocated object takes its bounds (9.3.7, 9.2.5, 8.5).
        if ((!range || !width) && inner.empty()
            && profile.constraints.size() == 1U && profile.outer_rank == 0U
            && (hir_vhdl_shaped_value_profile(value_id)
                || hir_vhdl_shaped_dynamic_slice(value_id, true))) {
            const auto source = lower_hir_vhdl_shaped_container(value_id, span);
            if (!source || source->second.element_width != profile.element_width) {
                return (shaped_rejected("allocator run-time value"), std::nullopt);
            }
            return issue_hir_vhdl_access_handle(
                heap, span, [&](const RegisterId handle) {
                    process_.operations.emplace_back(ContainerElementWrite {
                        heap.objects, handle, source->first, false, { } });
                });
        }
        if (!range || !width || *width == 0U
            || *width % profile.element_width != 0U) {
            return (shaped_rejected("allocator value range"), std::nullopt);
        }
        const auto lowered = lower_hir_vhdl_shaped_value(value_id, profile, width);
        if (!lowered) {
            return std::nullopt;
        }
        std::vector<RegisterId> bounds;
        std::vector<std::uint8_t> directions;
        inner.insert(inner.begin(),
            HirPackedRange { range->left, range->right, range->descending });
        for (const auto& dimension : inner) {
            bounds.push_back(load_integer(
                dimension.left, 64U, frontend::ValueDomain::Integer));
            bounds.push_back(load_integer(
                dimension.right, 64U, frontend::ValueDomain::Integer));
            directions.push_back(dimension.descending ? 1U : 0U);
        }
        create(std::move(bounds), std::move(directions));
        process_.operations.emplace_back(VhdlShaped {
            VhdlShapedOperation::from_packed,
            container,
            { },
            *lowered,
            { },
            { },
            { },
            0U,
            VhdlShapedAttribute::length,
            0U,
            { },
        });
    }
    return issue_hir_vhdl_access_handle(
        heap, span, [&](const RegisterId handle) {
            process_.operations.emplace_back(ContainerElementWrite {
                heap.objects, handle, container, false, { } });
        });
}

namespace {

// The function of a NUMERIC_STD / NUMERIC_BIT native declaration a numeric
// shaped operation computes (by its native identity, never its spelling).
std::optional<VhdlShapedNumeric> shaped_numeric_function(
    const semantic::VhdlNativeName name, const std::size_t operands)
{
    using Name = semantic::VhdlNativeName;
    using Function = VhdlShapedNumeric;
    switch (name) {
    case Name::op_plus:
        return operands == 2U ? std::optional { Function::add } : std::nullopt;
    case Name::op_minus:
        return operands == 2U ? Function::subtract : Function::negate;
    case Name::op_times:
        return Function::multiply;
    case Name::op_divide:
        return Function::divide;
    case Name::op_rem:
        return Function::rem;
    case Name::op_mod:
        return Function::mod;
    case Name::op_abs:
        return Function::abs;
    case Name::op_eq:
        return Function::eq;
    case Name::op_ne:
        return Function::ne;
    case Name::op_lt:
        return Function::lt;
    case Name::op_le:
        return Function::le;
    case Name::op_gt:
        return Function::gt;
    case Name::op_ge:
        return Function::ge;
    case Name::std_match:
        return Function::std_match;
    case Name::shift_left:
        return Function::shift_left;
    case Name::shift_right:
        return Function::shift_right;
    case Name::rotate_left:
        return Function::rotate_left;
    case Name::rotate_right:
        return Function::rotate_right;
    case Name::op_sll:
        return Function::sll;
    case Name::op_srl:
        return Function::srl;
    case Name::op_rol:
        return Function::rol;
    case Name::op_ror:
        return Function::ror;
    case Name::op_sla:
        return Function::sla;
    case Name::op_sra:
        return Function::sra;
    case Name::resize:
        return Function::resize;
    case Name::to_unsigned:
    case Name::to_signed:
        return Function::to_vector;
    default:
        return std::nullopt;
    }
}

bool shaped_numeric_relation(const VhdlShapedNumeric function)
{
    switch (function) {
    case VhdlShapedNumeric::eq:
    case VhdlShapedNumeric::ne:
    case VhdlShapedNumeric::lt:
    case VhdlShapedNumeric::le:
    case VhdlShapedNumeric::gt:
    case VhdlShapedNumeric::ge:
    case VhdlShapedNumeric::std_match:
        return true;
    default:
        return false;
    }
}

// The upper-case name of the package of a native declaration, as the
// bodies' messages spell it (output text only).
std::string shaped_numeric_package_text(const semantic::VhdlNativeIntrinsic& native)
{
    std::string text { native.package };
    std::ranges::transform(text, text.begin(), [](const char value) {
        return static_cast<char>(std::toupper(static_cast<unsigned char>(value)));
    });
    return text;
}

// The operator symbol of a relation, as the package bodies' messages spell
// it (output text only).
std::string_view shaped_numeric_relation_text(const VhdlShapedNumeric function)
{
    switch (function) {
    case VhdlShapedNumeric::eq:
        return "=";
    case VhdlShapedNumeric::ne:
        return "/=";
    case VhdlShapedNumeric::lt:
        return "<";
    case VhdlShapedNumeric::le:
        return "<=";
    case VhdlShapedNumeric::gt:
        return ">";
    default:
        return ">=";
    }
}

} // namespace

std::optional<Lowerer::HirVhdlShapedNumeric> Lowerer::hir_vhdl_shaped_numeric(
    const semantic::ExpressionId expression_id, const bool static_operands) const
{
    if (specialized_hir_unit_ == nullptr) {
        return std::nullopt;
    }
    const auto expression = specialized_hir_unit_->find_expression(expression_id);
    if (!expression || expression->vhdl == nullptr
        || (expression->vhdl->kind != semantic::vhdl::ExpressionKind::binary
            && expression->vhdl->kind != semantic::vhdl::ExpressionKind::unary
            && expression->vhdl->kind != semantic::vhdl::ExpressionKind::call)
        || expression->vhdl->operands.empty()
        || expression->vhdl->predefined_attribute
        || expression->vhdl->marker != support::ExpressionMarker::none) {
        return std::nullopt;
    }
    const auto& source = *expression->vhdl;
    const auto* native = hir_vhdl_native_callee(expression_id);
    if (native == nullptr
        || (native->package_id != semantic::VhdlNativePackage::ieee_numeric_std
            && native->package_id
                != semantic::VhdlNativePackage::ieee_numeric_bit)
        || native->kind != semantic::VhdlNativeKind::function) {
        return std::nullopt;
    }
    const auto function = shaped_numeric_function(
        native->name, source.operands.size());
    if (!function) {
        return std::nullopt;
    }
    // Operands of static length stay on the static path (the common case,
    // decided before any formal is read), unless a RESIZE NEW_SIZE or a
    // TO_UNSIGNED / TO_SIGNED SIZE gives a length known only at run time.
    // (The expression's own width is not read here: its computation asks
    // whether the expression is shaped.)
    if (!static_operands && *function != VhdlShapedNumeric::resize
        && *function != VhdlShapedNumeric::to_vector
        && std::ranges::all_of(source.operands,
            [&](const semantic::ExpressionId operand) {
                return hir_expression_width(operand, hir_process_scope_)
                    .has_value();
            })) {
        return std::nullopt;
    }
    // The subprogram declaration typing selected (through an alias).
    auto declaration_id = hir_referenced_declaration(expression_id);
    auto declaration = declaration_id
        ? specialized_hir_unit_->find_declaration(*declaration_id)
        : std::nullopt;
    for (std::size_t steps { }; steps < 16U && declaration
         && declaration->vhdl != nullptr
         && semantic::vhdl_native_of(*declaration->vhdl) == nullptr;
         ++steps) {
        const auto& target = declaration->vhdl->alias_target;
        if (!target || !target->selected) {
            return std::nullopt;
        }
        declaration = specialized_hir_unit_->find_declaration(*target->selected);
    }
    if (!declaration || declaration->vhdl == nullptr
        || !declaration->vhdl->callable
        || declaration->vhdl->callable->formals.size() != source.operands.size()) {
        return std::nullopt;
    }
    const auto& formals = declaration->vhdl->callable->formals;
    HirVhdlShapedNumeric numeric;
    numeric.function = *function;
    numeric.relation = shaped_numeric_relation(*function);
    numeric.native = native;
    // The actuals in the formals' order (typing stored each one's formal).
    numeric.operands.assign(source.operands.size(), semantic::ExpressionId { });
    for (std::size_t index { }; index < source.operands.size(); ++index) {
        auto position = index;
        if (source.resolved_formals.size() == source.operands.size()
            && source.resolved_formals[index] != semantic::vhdl::no_formal) {
            position = source.resolved_formals[index];
        }
        if (position >= formals.size() || numeric.operands[position].valid()) {
            return std::nullopt;
        }
        numeric.operands[position] = source.operands[index];
    }
    std::optional<semantic::vhdl::SubtypeIndication> vector_formal;
    bool shaped_operand { };
    for (std::size_t index { }; index < formals.size(); ++index) {
        const auto formal = specialized_hir_unit_->find_declaration(formals[index]);
        if (!formal || formal->vhdl == nullptr || !formal->vhdl->subtype) {
            return std::nullopt;
        }
        const auto& subtype = *formal->vhdl->subtype;
        const auto* entry = subtype.type_mark.target.valid()
            ? semantic::vhdl_native_type_of(
                  *specialized_hir_unit_, subtype.type_mark.target)
            : nullptr;
        const auto provided = entry != nullptr
            ? semantic::vhdl_native_provided_type(*entry)
            : subtype.provided_type;
        const auto operand = numeric.operands[index];
        switch (provided) {
        case semantic::vhdl::ProvidedType::numeric_std_signed:
        case semantic::vhdl::ProvidedType::numeric_bit_signed:
            numeric.signed_vector = true;
            [[fallthrough]];
        case semantic::vhdl::ProvidedType::numeric_std_unsigned:
        case semantic::vhdl::ProvidedType::numeric_bit_unsigned: {
            numeric.classes.push_back(HirVhdlNumericClass::vector);
            if (!vector_formal) {
                vector_formal = subtype;
            }
            // (Also the call of a function whose result has the bounds of
            // the value it returns, 4.2.1: `resize(g(n), 8)`.)
            if (!static_operands && hir_vhdl_shaped_relation_profile(operand)) {
                shaped_operand = true;
            } else if (!hir_expression_width(operand, hir_process_scope_)
                && !hir_vhdl_null_value(operand)
                // A slice with run-time bounds of an object of static
                // length (lower_hir_vhdl_shaped_operand converts it).
                && (static_operands || !hir_vhdl_shaped_dynamic_slice(operand, true))) {
                return std::nullopt;
            }
            break;
        }
        case semantic::vhdl::ProvidedType::std_ulogic:
        case semantic::vhdl::ProvidedType::std_logic:
        case semantic::vhdl::ProvidedType::bit:
            numeric.classes.push_back(HirVhdlNumericClass::element);
            break;
        // NUMERIC_STD's STD_MATCH of STD_ULOGIC_VECTOR (and of
        // STD_LOGIC_VECTOR before 2008) compares elements the same way as
        // its UNSIGNED and SIGNED forms (16.8.5).
        case semantic::vhdl::ProvidedType::std_ulogic_vector:
        case semantic::vhdl::ProvidedType::std_logic_vector:
            if (*function != VhdlShapedNumeric::std_match) {
                numeric.classes.push_back(HirVhdlNumericClass::integer);
                break;
            }
            numeric.classes.push_back(HirVhdlNumericClass::vector);
            if (!vector_formal) {
                vector_formal = subtype;
            }
            // (Also the call of a function whose result has the bounds of
            // the value it returns, 4.2.1: `resize(g(n), 8)`.)
            if (!static_operands && hir_vhdl_shaped_relation_profile(operand)) {
                shaped_operand = true;
            } else if (!hir_expression_width(operand, hir_process_scope_)
                && !hir_vhdl_null_value(operand)
                // A slice with run-time bounds of an object of static
                // length (lower_hir_vhdl_shaped_operand converts it).
                && (static_operands || !hir_vhdl_shaped_dynamic_slice(operand, true))) {
                return std::nullopt;
            }
            break;
        default:
            numeric.classes.push_back(HirVhdlNumericClass::integer);
            break;
        }
    }
    using Class = HirVhdlNumericClass;
    const auto& classes = numeric.classes;
    switch (*function) {
    // TO_UNSIGNED / TO_SIGNED (ARG, SIZE): the SIZE_RES forms of 2008
    // take their length from a vector and stay on the static path.
    case VhdlShapedNumeric::to_vector:
        if (classes.size() != 2U || classes[0] != Class::integer
            || classes[1] != Class::integer) {
            return std::nullopt;
        }
        numeric.signed_vector
            = native->name == semantic::VhdlNativeName::to_signed;
        break;
    case VhdlShapedNumeric::resize:
    case VhdlShapedNumeric::shift_left:
    case VhdlShapedNumeric::shift_right:
    case VhdlShapedNumeric::rotate_left:
    case VhdlShapedNumeric::rotate_right:
    case VhdlShapedNumeric::sll:
    case VhdlShapedNumeric::srl:
    case VhdlShapedNumeric::rol:
    case VhdlShapedNumeric::ror:
    case VhdlShapedNumeric::sla:
    case VhdlShapedNumeric::sra:
        if (classes.size() != 2U || classes[0] != Class::vector
            || classes[1] != Class::integer) {
            return std::nullopt;
        }
        break;
    case VhdlShapedNumeric::abs:
    case VhdlShapedNumeric::negate:
        if (classes.size() != 1U || classes[0] != Class::vector) {
            return std::nullopt;
        }
        break;
    case VhdlShapedNumeric::std_match:
        if (classes.size() != 2U || classes[0] != Class::vector
            || classes[1] != Class::vector) {
            return std::nullopt;
        }
        break;
    default:
        if (classes.size() != 2U
            || (classes[0] != Class::vector && classes[1] != Class::vector)) {
            return std::nullopt;
        }
        break;
    }
    if (numeric.relation) {
        if ((!shaped_operand && !static_operands) || !vector_formal) {
            return std::nullopt;
        }
        const auto effective = hir_effective_vhdl_subtype(*vector_formal);
        auto profile = effective
            ? hir_vhdl_shaped_open_profile(*effective, false)
            : std::nullopt;
        if (!profile || profile->constraints.size() != 1U
            || profile->outer_rank != 0U || !profile->members.empty()
            || profile->element_width != 1U) {
            return std::nullopt;
        }
        numeric.profile = std::move(*profile);
        return numeric;
    }
    // An array result whose length a static evaluation knows stays on the
    // static path; one of run-time length comes from a run-time sized
    // operand, a NEW_SIZE or SIZE known only at run time.
    if (!shaped_operand && !static_operands
        && ((*function != VhdlShapedNumeric::resize
                && *function != VhdlShapedNumeric::to_vector)
            || hir_constant_integer(numeric.operands[1]))) {
        return std::nullopt;
    }
    const auto& return_type = declaration->vhdl->callable->return_type;
    const auto declared = return_type
        ? hir_effective_vhdl_subtype(*return_type)
        : std::nullopt;
    auto profile = declared
        ? hir_vhdl_shaped_open_profile(*declared, false)
        : std::nullopt;
    if (!profile || profile->constraints.size() != 1U
        || profile->outer_rank != 0U || !profile->members.empty()
        || profile->element_width != 1U) {
        return std::nullopt;
    }
    numeric.profile = std::move(*profile);
    return numeric;
}

std::optional<ContainerRegisterId> Lowerer::lower_hir_vhdl_shaped_operand(
    const semantic::ExpressionId operand, const HirVhdlShapedProfile& profile,
    const frontend::SourceSpan& span, const std::optional<RegisterId> lowered)
{
    if (!lowered && hir_vhdl_shaped_relation_profile(operand)) {
        const auto value = lower_hir_vhdl_shaped_container(operand, span);
        if (!value) {
            return std::nullopt;
        }
        return value->first;
    }
    if (!lowered && hir_vhdl_shaped_dynamic_slice(operand, true)) {
        return lower_hir_vhdl_shaped_dynamic_slice(operand, span);
    }
    // A value of static length: a shaped value of its own index range.
    auto width = lowered ? std::optional { register_width(*lowered) }
                         : hir_expression_width(operand, hir_process_scope_);
    if (!width && hir_vhdl_null_value(operand)) {
        width = 0U;
    }
    if (!width || profile.element_width == 0U) {
        return std::nullopt;
    }
    const auto count = static_cast<std::int64_t>(*width / profile.element_width);
    // The bodies read only the length (they normalize through aliases).
    const auto range = lowered
        ? HirPackedRange { count - 1, 0, true }
        : hir_expression_range(operand, hir_process_scope_)
              .value_or(HirPackedRange { count - 1, 0, true });
    const auto container = allocate_container_register(profile.type);
    process_.operations.emplace_back(VhdlShaped {
        VhdlShapedOperation::create,
        container,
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
    // A null operand is still evaluated, so the functions it calls run
    // (IEEE 1076-2008 9.3.4; F-K-V125).
    if (*width == 0U && !lowered
        && !lower_hir_vhdl_discarded_value(operand)) {
        return std::nullopt;
    }
    if (*width != 0U) {
        const auto value = lowered ? lowered : lower_hir_expression(operand, *width);
        if (!value) {
            return std::nullopt;
        }
        process_.operations.emplace_back(VhdlShaped {
            VhdlShapedOperation::from_packed,
            container,
            { },
            conform_hir_vhdl_shaped_domain(*value, profile.element_domain),
            { },
            { },
            { },
            0U,
            VhdlShapedAttribute::length,
            0U,
            { },
        });
    }
    return container;
}

std::optional<Lowerer::HirVhdlShapedProfile>
Lowerer::hir_vhdl_shaped_dynamic_slice(
    const semantic::ExpressionId expression_id, const bool range_selectors) const
{
    if (specialized_hir_unit_ == nullptr) {
        return std::nullopt;
    }
    // `T'(v(k to m))` of an unconstrained array mark is the slice's value
    // with its index range (9.3.5; audit r38 N3 / O2).
    if (const auto operand = hir_vhdl_qualified_operand_value(expression_id)) {
        return hir_vhdl_shaped_dynamic_slice(*operand, range_selectors);
    }
    const auto expression = specialized_hir_unit_->find_expression(expression_id);
    // Also `c(x'RANGE)` typing decided is a slice (8.5) whose range only
    // run time gives (KF-1217-61: x a shaped formal or a run-time STRING).
    const bool range_selector = range_selectors && expression && expression->vhdl != nullptr
        && expression->vhdl->kind == semantic::vhdl::ExpressionKind::index
        && expression->vhdl->operands.size() == 2U
        && expression->vhdl->interpretation == semantic::vhdl::Interpretation::slice;
    if (!expression || expression->vhdl == nullptr
        || (!range_selector
            && (expression->vhdl->kind != semantic::vhdl::ExpressionKind::slice
                || expression->vhdl->operands.size() != 3U
                || expression->vhdl->range_direction
                    == semantic::vhdl::WrittenRangeDirection::none))) {
        return std::nullopt;
    }
    const auto prefix = expression->vhdl->operands[0];
    // A shaped prefix is sliced by hir_vhdl_shaped_slice; a slice of
    // static length by the static path.
    // (An alias without a constrained subtype has placeholder ranges here,
    // a false length error: audit r39 N3.)
    if (hir_vhdl_shaped_prefix(prefix) != nullptr
        || hir_expression_width(expression_id, hir_process_scope_)
        || !hir_expression_width(prefix, hir_process_scope_)
        || !hir_expression_range(prefix, hir_process_scope_)
        || hir_vhdl_unconstrained_alias_name(prefix)) {
        return std::nullopt;
    }
    const auto subtype = hir_vhdl_expression_subtype(prefix);
    const auto effective = subtype ? hir_effective_vhdl_subtype(*subtype)
                                   : std::nullopt;
    auto profile = effective ? hir_vhdl_shaped_open_profile(*effective, false)
                             : std::nullopt;
    // An array of open arrays whose object constrains the rows
    // (`t(0 to 7)(7 downto 0)`, 5.3.2.2): each row is one element.
    if (profile && profile->outer_rank != 0U) {
        profile = hir_vhdl_shaped_profile(*effective, false, false, true);
    }
    if (!profile || profile->constraints.size() != 1U
        || profile->outer_rank != 0U || !profile->members.empty()
        || profile->element_width == 0U
        || profile->element_domain == frontend::ValueDomain::String) {
        return std::nullopt;
    }
    return profile;
}

std::optional<ContainerRegisterId> Lowerer::lower_hir_vhdl_shaped_dynamic_slice(
    const semantic::ExpressionId expression_id, const frontend::SourceSpan& span)
{
    if (const auto operand = hir_vhdl_qualified_operand_value(expression_id)) {
        return lower_hir_vhdl_shaped_dynamic_slice(*operand, span);
    }
    const auto profile = hir_vhdl_shaped_dynamic_slice(expression_id, true);
    if (!profile) {
        return std::nullopt;
    }
    const auto expression = specialized_hir_unit_->find_expression(expression_id);
    const auto& source = *expression->vhdl;
    // The prefix as a shaped value of its own index range, then sliced
    // with the bounds evaluated now, each checked at run time (8.5).
    const auto prefix = lower_hir_vhdl_shaped_operand(
        source.operands[0], *profile, span);
    if (!prefix) {
        return std::nullopt;
    }
    const auto slice_operation = [&](const ContainerRegisterId sliced,
                                     std::vector<RegisterId> bounds,
                                     const bool descending) {
        process_.operations.emplace_back(VhdlShaped {
            VhdlShapedOperation::slice,
            sliced,
            *prefix,
            { },
            std::move(bounds),
            { static_cast<std::uint8_t>(descending ? 1U : 0U) },
            profile->type,
            0U,
            VhdlShapedAttribute::length,
            0U,
            { },
        });
    };
    if (source.kind == semantic::vhdl::ExpressionKind::index) {
        // `c(x'RANGE)`: the bounds and direction of the range x has now;
        // a direction only run time gives selects the slice then.
        const auto range = lower_hir_vhdl_slice_bounds(expression_id);
        if (!range) {
            return std::nullopt;
        }
        const auto sliced = allocate_container_register(profile->type);
        if (!range->descending_register) {
            slice_operation(sliced, { range->left, range->right }, range->descending);
            return sliced;
        }
        const auto branch = static_cast<InstructionIndex>(process_.operations.size());
        process_.operations.emplace_back(Branch { });
        const auto downward = static_cast<InstructionIndex>(process_.operations.size());
        slice_operation(sliced, { range->left, range->right }, true);
        const auto jump = static_cast<InstructionIndex>(process_.operations.size());
        process_.operations.emplace_back(Jump { });
        const auto upward = static_cast<InstructionIndex>(process_.operations.size());
        slice_operation(sliced, { range->left, range->right }, false);
        const auto done = static_cast<InstructionIndex>(process_.operations.size());
        process_.operations[branch] = Branch {
            *range->descending_register, downward, upward, UnknownBranchPolicy::when_false };
        process_.operations[jump] = Jump { done };
        return sliced;
    }
    std::vector<RegisterId> bounds;
    for (const auto bound : { source.operands[1], source.operands[2] }) {
        const auto lowered = lower_hir_expression(bound,
            hir_expression_width(bound, hir_process_scope_).value_or(32U));
        if (!lowered) {
            return std::nullopt;
        }
        bounds.push_back(hir_vhdl_shaped_position(bound, *lowered));
    }
    const auto sliced = allocate_container_register(profile->type);
    slice_operation(sliced, std::move(bounds),
        source.range_direction == semantic::vhdl::WrittenRangeDirection::downto);
    return sliced;
}

bool Lowerer::hir_vhdl_calls_user_function(
    const semantic::ExpressionId expression) const
{
    std::vector<semantic::ExpressionId> pending { expression };
    while (!pending.empty()) {
        const auto node = specialized_hir_unit_->find_expression(pending.back());
        pending.pop_back();
        if (!node || node->vhdl == nullptr) {
            continue;
        }
        const auto& written = *node->vhdl;
        if (written.interpretation
                == semantic::vhdl::Interpretation::function_call
            || semantic::vhdl::applied_operator(written).application
                == semantic::vhdl::OperatorApplication::declared) {
            return true;
        }
        pending.insert(pending.end(), written.operands.begin(),
            written.operands.end());
        for (const auto& association : written.associations) {
            pending.push_back(association.value);
        }
    }
    return false;
}

std::optional<bool> Lowerer::lower_hir_vhdl_packed_dynamic_slice_assignment(
    const semantic::ExpressionId target_id, const semantic::ExpressionId value_id,
    const frontend::SourceSpan& span)
{
    const auto profile = hir_vhdl_shaped_dynamic_slice(target_id);
    if (!profile) {
        // `v(a'range) := value`: a slice by a range only run time gives.
        return hir_vhdl_shaped_dynamic_slice(target_id, true)
            ? std::optional { lower_hir_vhdl_part_slice_assignment(
                  target_id, value_id, span) }
            : std::nullopt;
    }
    const auto& slice = *specialized_hir_unit_->find_expression(target_id)->vhdl;
    const auto prefix = slice.operands[0];
    // A part of an object (an element, a record element); a slice of a
    // whole object keeps its own lowering.
    const auto part = specialized_hir_unit_->find_expression(prefix);
    const auto refused = [&](const std::string_view why) {
        if (support::trace_enabled(support::TraceChannel::hir_vhdl_shape)) {
            support::trace(support::TraceChannel::hir_vhdl_shape,
                "packed dynamic slice target "
                    + std::to_string(target_id.value()) + ": "
                    + std::string { why });
        }
    };
    // (A record element `r.a` is a name with the element selected; a value
    // of static length keeps its own lowering there. So does a vector; rows
    // of a whole object are placed here, 8.5.)
    if (!part || part->vhdl == nullptr
        || (part->vhdl->kind == semantic::vhdl::ExpressionKind::name
            && ((!hir_vhdl_member_selection(prefix)
                    && profile->element_width <= 1U)
                || hir_expression_width(value_id, hir_process_scope_)))) {
        refused("whole object prefix");
        return std::nullopt;
    }
    // A part below a record field of a dynamically indexed element: its
    // capture is placed at a static offset (audit r20b T2), refused.
    if (hir_vhdl_dynamic_below_member(prefix) != 0 && part && part->vhdl != nullptr
        && part->vhdl->kind != semantic::vhdl::ExpressionKind::call) {
        refused("dynamic element below a field");
        return false;
    }
    // (A part of a variable is located from the variable itself.)
    if (hir_vhdl_nested_local_part(target_id)) {
        return lower_hir_vhdl_access_part_assignment(target_id, value_id);
    }
    const auto range = hir_expression_range(prefix, hir_process_scope_);
    auto update = capture_hir_packed_update_target(prefix);
    if (!range || !update
        || update->width != hir_expression_width(prefix, hir_process_scope_)) {
        refused(!range ? "prefix range" : !update ? "prefix capture"
                                                  : "prefix width");
        return std::nullopt;
    }
    std::vector<RegisterId> bounds;
    for (const auto bound : { slice.operands[1], slice.operands[2] }) {
        const auto lowered = lower_hir_expression(bound,
            hir_expression_width(bound, hir_process_scope_).value_or(32U));
        if (!lowered) {
            refused("bound");
            return false;
        }
        bounds.push_back(hir_vhdl_shaped_position(bound, *lowered));
    }
    const auto container = allocate_container_register(profile->type);
    // (Placed once the value is evaluated: a function the value calls may
    // write the rest of the object.)
    const auto place = [&] {
        if (hir_vhdl_calls_user_function(value_id)) {
            refresh_hir_packed_update_target(*update);
        }
        // p as a shaped value of its own index range, so the slice's bounds are
        // checked against it (8.5).
        process_.operations.emplace_back(VhdlShaped {
            VhdlShapedOperation::create,
            container,
            { },
            load_hir_vhdl_shaped_element_default(*profile),
            { load_integer(range->left, 64U, frontend::ValueDomain::Integer),
                load_integer(range->right, 64U, frontend::ValueDomain::Integer) },
            { static_cast<std::uint8_t>(range->descending ? 1U : 0U) },
            profile->type,
            0U,
            VhdlShapedAttribute::length,
            0U,
            { },
        });
        if (update->width != 0U) {
            process_.operations.emplace_back(VhdlShaped {
                VhdlShapedOperation::from_packed,
                container,
                { },
                conform_hir_vhdl_shaped_domain(
                    update->captured, profile->element_domain),
                { },
                { },
                { },
                0U,
                VhdlShapedAttribute::length,
                0U,
                { },
            });
        }
    };
    VhdlShaped write {
        VhdlShapedOperation::slice_write,
        container,
        { },
        { },
        std::move(bounds),
        { static_cast<std::uint8_t>(slice.range_direction
                    == semantic::vhdl::WrittenRangeDirection::downto
                ? 1U : 0U) },
        profile->type,
        0U,
        VhdlShapedAttribute::length,
        0U,
        { },
    };
    // A value whose length is known only when it is evaluated: the lengths
    // are checked, then the elements assigned by position (10.6.2.1). A
    // range aggregate `(l to r => e)` takes the target's type (9.3.3.3).
    if (hir_vhdl_shaped_range_aggregate(value_id)) {
        const auto source
            = lower_hir_vhdl_shaped_range_aggregate(value_id, *profile);
        if (!source) {
            refused("range aggregate");
            return false;
        }
        place();
        lower_hir_vhdl_shaped_slice_copy(write, *profile, *source, span);
    } else if (hir_vhdl_shaped_relation_profile(value_id)
        || hir_vhdl_shaped_dynamic_slice(value_id, true)) {
        const auto source = lower_hir_vhdl_shaped_container(value_id, span);
        // (An array of rows, `a : t_rows(open)(3 downto 0)`, gives each row
        // as one element; the copy checks its length.)
        const auto* shaped = source ? &source->second : nullptr;
        const bool elements = shaped != nullptr && shaped->outer_rank == 0U
            && shaped->constraints.size() == 1U
            && shaped->element_width == profile->element_width;
        const bool rows = shaped != nullptr && shaped->outer_rank == 1U
            && shaped->constraints.size() == 2U && shaped->members.empty()
            && shaped->inner.empty() && shaped->element_width != 0U
            && shaped->element_domain == profile->element_domain
            && profile->element_width % shaped->element_width == 0U;
        if (!elements && !rows) {
            refused("shaped value");
            return false;
        }
        place();
        lower_hir_vhdl_shaped_slice_copy(write, *profile, source->first, span);
    } else if (const auto source = lower_hir_vhdl_shaped_slice_aggregate(
                   write, *profile, value_id)) {
        place();
        lower_hir_vhdl_shaped_slice_copy(write, *profile, *source, span);
    } else {
        const auto value
            = lower_hir_vhdl_shaped_value(value_id, *profile, std::nullopt);
        if (!value) {
            refused("static-length value");
            return false;
        }
        place();
        write.value = *value;
        process_.operations.emplace_back(std::move(write));
    }
    if (update->width == 0U) {
        return true;
    }
    const auto packed = allocate_register(update->width,
        register_domain(update->captured));
    process_.operations.emplace_back(VhdlShaped {
        VhdlShapedOperation::to_packed,
        { },
        container,
        packed,
        { },
        { },
        { },
        0U,
        VhdlShapedAttribute::length,
        static_cast<std::uint32_t>(update->width),
        { },
    });
    const bool written = write_hir_packed_update_target(*update, packed);
    if (!written) {
        refused("write back");
    }
    return written;
}

// An operand of a concatenation that is a call whose result has the bounds
// of the value it returns, known only when it runs (IEEE 1076-2008 4.2.1,
// 9.2.5): the concatenation is a shaped value of its type. A STRING result
// is text and leaves the concatenation to the text path.
std::optional<Lowerer::HirVhdlShapedProfile>
Lowerer::hir_vhdl_shaped_concatenation_call(
    const semantic::ExpressionId operand) const
{
    // The call profile first: an operand that is no such call (a nested
    // concatenation) is decided without its width, whose query computes
    // the operand's own profile in turn.
    auto profile = hir_vhdl_shaped_call_profile(operand);
    if (!profile || profile->constraints.size() != 1U
        || hir_vhdl_predefined_string_type(profile->subtype)
        || hir_expression_width(operand, hir_process_scope_)) {
        return std::nullopt;
    }
    return profile;
}

std::optional<Lowerer::HirVhdlShapedProfile>
Lowerer::hir_vhdl_shaped_call_result_slice(
    const semantic::ExpressionId expression_id) const
{
    if (specialized_hir_unit_ == nullptr) {
        return std::nullopt;
    }
    const auto expression = specialized_hir_unit_->find_expression(expression_id);
    if (!expression || expression->vhdl == nullptr
        || expression->vhdl->kind != semantic::vhdl::ExpressionKind::slice
        || expression->vhdl->operands.size() != 3U
        || expression->vhdl->range_direction
            == semantic::vhdl::WrittenRangeDirection::none) {
        return std::nullopt;
    }
    const auto prefix = expression->vhdl->operands[0];
    const auto node = specialized_hir_unit_->find_expression(prefix);
    if (!node || node->vhdl == nullptr
        || node->vhdl->kind != semantic::vhdl::ExpressionKind::call
        || node->vhdl->predefined_attribute
        || hir_vhdl_index_range(prefix, hir_process_scope_)) {
        return std::nullopt;
    }
    auto profile = hir_vhdl_shaped_call_profile(prefix);
    if (!profile || profile->constraints.size() != 1U || profile->outer_rank != 0U
        || !profile->members.empty() || profile->element_width == 0U
        || profile->element_domain == frontend::ValueDomain::String) {
        return std::nullopt;
    }
    return profile;
}

bool Lowerer::hir_vhdl_shaped_runtime_value(
    const semantic::ExpressionId expression_id) const
{
    auto& memo = hir_vhdl_shaped_query_memo_;
    const auto key = hir_vhdl_shaped_query_memo_key(expression_id);
    if (const auto found = memo.runtime_values.find(key); found != memo.runtime_values.end()) {
        return found->second;
    }
    const HirVhdlShapedQueryScope scope { memo };
    const auto result = compute_hir_vhdl_shaped_runtime_value(expression_id);
    memo.runtime_values.insert_or_assign(key, result);
    return result;
}

bool Lowerer::compute_hir_vhdl_shaped_runtime_value(
    const semantic::ExpressionId expression_id) const
{
    if (specialized_hir_unit_ == nullptr) {
        return false;
    }
    const auto expression = specialized_hir_unit_->find_expression(expression_id);
    if (!expression || expression->vhdl == nullptr) {
        return false;
    }
    const auto& source = *expression->vhdl;
    // A slice of a function's result whose index range only its value
    // gives (`mkb(7, 2)(5 downto 3)`, 4.2.1, 8.5; lower_hir_vhdl_shaped_expression).
    if (hir_vhdl_shaped_call_result_slice(expression_id)) {
        return true;
    }
    const bool concatenation = (source.kind == semantic::vhdl::ExpressionKind::binary
            && source.operator_symbol == support::VhdlOperator::concat
            && source.operands.size() == 2U)
        || (source.kind == semantic::vhdl::ExpressionKind::concatenation
            && !source.operands.empty());
    if (concatenation) {
        // (A dynamic slice has no static width, so neither has the
        // concatenation; its own width is not read here, as its
        // computation asks whether it is shaped.)
        return std::ranges::any_of(source.operands,
                [&](const semantic::ExpressionId operand) {
                    return hir_vhdl_shaped_dynamic_slice(operand, true).has_value()
                        || hir_vhdl_shaped_runtime_value(operand)
                        || hir_vhdl_shaped_concatenation_call(operand)
                               .has_value();
                });
    }
    if (source.kind != semantic::vhdl::ExpressionKind::binary
        && source.kind != semantic::vhdl::ExpressionKind::unary
        && source.kind != semantic::vhdl::ExpressionKind::call) {
        return false;
    }
    // A predefined logical operation of a slice whose range only run time
    // gives (`b8(y'RANGE) and g(y'RANGE)`, 9.2.2, 8.5; audit r37 N4: sized
    // by a guessed width, a false length error).
    if (((source.kind == semantic::vhdl::ExpressionKind::binary
             && source.operands.size() == 2U
             && support::is_logical(source.operator_symbol))
            || (source.kind == semantic::vhdl::ExpressionKind::unary
                && source.operands.size() == 1U
                && source.operator_symbol == support::VhdlOperator::not_))
        && std::ranges::any_of(source.operands,
            [&](const semantic::ExpressionId operand) {
                return !hir_expression_width(operand, hir_process_scope_)
                    && (hir_vhdl_shaped_dynamic_slice(operand, true).has_value()
                        || hir_vhdl_shaped_relation_profile(operand).has_value());
            })
        && hir_vhdl_shaped_logical_profile(expression_id)) {
        return true;
    }
    // A predefined equality of a slice whose range only run time gives
    // and a value of static length (audit r37 O3;
    // lower_hir_vhdl_shaped_expression).
    if (source.kind == semantic::vhdl::ExpressionKind::binary
        && source.operands.size() == 2U && hir_vhdl_predefined_equality(source)
        && (hir_vhdl_shaped_dynamic_slice_relation_operand(
                source.operands[0], source.operands[1])
            || hir_vhdl_shaped_dynamic_slice_relation_operand(
                source.operands[1], source.operands[0]))) {
        return true;
    }
    // A predefined relation with such a slice (`mkb(7, 2)(3 downto 2) =
    // "10"`, audit r36 O3).
    if (source.kind == semantic::vhdl::ExpressionKind::binary
        && source.operands.size() == 2U
        && (hir_vhdl_shaped_call_result_slice(source.operands[0])
            || hir_vhdl_shaped_call_result_slice(source.operands[1]))) {
        using Operation = semantic::vhdl::PredefinedOperation;
        const auto operation = predefined_array_operation(source);
        if (operation == Operation::lt || operation == Operation::le
            || operation == Operation::gt || operation == Operation::ge
            || hir_vhdl_predefined_equality(source)) {
            return true;
        }
    }
    // A predefined relation of two slices whose ranges only run time gives
    // (KF-1217-80; lower_hir_vhdl_shaped_expression), or of the results of
    // logical operations of such slices (`(v(k to m) and v(p to q)) =
    // (v(p to q) and v(k to m))`, audit r38 C1: a false length error).
    const auto runtime_operand = [&](const semantic::ExpressionId operand) {
        return hir_vhdl_shaped_dynamic_slice(operand, true).has_value()
            || (hir_vhdl_shaped_runtime_value(operand)
                && hir_vhdl_shaped_value_profile(operand).has_value());
    };
    // A predefined relation with the call of a function whose unconstrained
    // result has the bounds of the value it returns (4.2.1), against any
    // value of its type (9.2.3; KF-1219-3: the call took a guessed width).
    // So has an operation of such values, or of slices whose bounds only run
    // time gives (`to_x01(u(0 to len - 1)) = "01"`, KF-1219-5).
    const auto call_operand = [&](const semantic::ExpressionId operand) {
        if (!hir_vhdl_shaped_value_profile(operand)) {
            return hir_vhdl_shaped_relation_profile(operand).has_value();
        }
        return hir_vhdl_shaped_runtime_value(operand)
            && !hir_expression_width(operand, hir_process_scope_);
    };
    if (source.kind == semantic::vhdl::ExpressionKind::binary
        && source.operands.size() == 2U
        && support::is_relational(source.operator_symbol)
        && (call_operand(source.operands[0]) || call_operand(source.operands[1]))) {
        using Operation = semantic::vhdl::PredefinedOperation;
        const auto operation = predefined_array_operation(source);
        if (operation == Operation::lt || operation == Operation::le
            || operation == Operation::gt || operation == Operation::ge
            || hir_vhdl_predefined_equality(source)) {
            return true;
        }
    }
    if (source.kind == semantic::vhdl::ExpressionKind::binary
        && source.operands.size() == 2U
        && support::is_relational(source.operator_symbol)
        && runtime_operand(source.operands[0])
        && runtime_operand(source.operands[1])) {
        using Operation = semantic::vhdl::PredefinedOperation;
        const auto operation = predefined_array_operation(source);
        if (operation == Operation::lt || operation == Operation::le
            || operation == Operation::gt || operation == Operation::ge
            || hir_vhdl_predefined_equality(source)) {
            return true;
        }
    }
    return hir_vhdl_shaped_numeric(expression_id).has_value()
        || hir_vhdl_shaped_logic_conversion(expression_id).has_value();
}

std::optional<VhdlShaped> Lowerer::lower_hir_vhdl_shaped_numeric_operands(
    const HirVhdlShapedNumeric& numeric, const frontend::SourceSpan& span,
    const std::vector<RegisterId>* lowered)
{
    using Operands = VhdlShapedNumericOperands;
    using Class = HirVhdlNumericClass;
    using Function = VhdlShapedNumeric;
    const auto& profile = numeric.profile;
    const auto function = numeric.function;
    const auto& classes = numeric.classes;
    VhdlShaped operation;
    operation.operation = numeric.relation
        ? VhdlShapedOperation::numeric_relation
        : VhdlShapedOperation::numeric;
    operation.numeric = function;
    operation.signed_vector = numeric.signed_vector;
    operation.type = profile.type;
    const bool count_operand = function == Function::shift_left
        || function == Function::shift_right
        || function == Function::rotate_left
        || function == Function::rotate_right || function == Function::sll
        || function == Function::srl || function == Function::rol
        || function == Function::ror || function == Function::sla
        || function == Function::sra || function == Function::resize;
    if (classes.size() == 1U && classes[0] == Class::vector) {
        operation.numeric_operands = Operands::vector;
    } else if (classes.size() == 2U && classes[0] == Class::vector
        && classes[1] == Class::vector) {
        operation.numeric_operands = Operands::vectors;
    } else if (classes.size() == 2U && classes[0] == Class::vector
        && classes[1] == Class::integer) {
        operation.numeric_operands = count_operand ? Operands::vector
                                                   : Operands::vector_integer;
    } else if (classes.size() == 2U && classes[0] == Class::integer
        && classes[1] == Class::vector) {
        operation.numeric_operands = Operands::integer_vector;
    } else if (classes.size() == 2U && classes[0] == Class::vector
        && classes[1] == Class::element) {
        operation.numeric_operands = Operands::vector_element;
    } else if (classes.size() == 2U && classes[0] == Class::element
        && classes[1] == Class::vector) {
        operation.numeric_operands = Operands::element_vector;
    } else if (classes.size() == 2U && classes[0] == Class::integer
        && classes[1] == Class::integer && function == Function::to_vector) {
        operation.numeric_operands = Operands::integer;
    } else {
        return std::nullopt;
    }
    if (lowered != nullptr && lowered->size() != classes.size()) {
        return std::nullopt;
    }
    // The actuals, in order (9.3.4), or the values the caller lowered.
    for (std::size_t index { }; index < classes.size(); ++index) {
        const auto operand = numeric.operands[index];
        if (classes[index] == Class::vector) {
            const auto container = lower_hir_vhdl_shaped_operand(operand,
                profile, span,
                lowered != nullptr ? std::optional { (*lowered)[index] }
                                   : std::nullopt);
            if (!container) {
                return std::nullopt;
            }
            (index == 0U ? operation.source : operation.right) = *container;
            continue;
        }
        auto value = lowered != nullptr ? std::optional { (*lowered)[index] }
            : classes[index] == Class::element
            ? lower_hir_expression(operand, profile.element_width)
            : lower_hir_expression(operand,
                  hir_expression_width(operand, hir_process_scope_)
                      .value_or(64U));
        if (!value) {
            return std::nullopt;
        }
        if (classes[index] == Class::element) {
            value = conform_hir_vhdl_shaped_domain(
                *value, profile.element_domain);
        }
        operation.operands.push_back(*value);
    }
    if (operation.numeric_operands == Operands::integer) {
        PackedLogic4 zero(1U, Logic4::zero);
        if (profile.element_domain == frontend::ValueDomain::Logic9) {
            zero = PackedLogic4::from_logic9_msb_string("0");
        }
        operation.operands.push_back(load_constant(zero, profile.element_domain));
    }
    return operation;
}

RegisterId Lowerer::lower_hir_vhdl_numeric_status_clear(
    const RegisterId status, const std::uint64_t bits)
{
    const auto masked = allocate_register(64U, frontend::ValueDomain::Bit2);
    process_.operations.emplace_back(Binary { BinaryOperator::bit_and,
        masked, status,
        load_integer(static_cast<std::int64_t>(bits), 64U,
            frontend::ValueDomain::Bit2) });
    const auto result = allocate_register(1U, frontend::ValueDomain::Boolean);
    process_.operations.emplace_back(Binary { BinaryOperator::case_equal,
        result, masked, load_integer(0, 64U, frontend::ValueDomain::Bit2) });
    return result;
}

void Lowerer::lower_hir_vhdl_numeric_division_errors(const RegisterId status,
    const std::string& package, const SourceLocation& location)
{
    // One report per '1' element of a dividend whose zero divisor is
    // longer than it (the loop of DIVMOD).
    const auto count = allocate_register(64U, frontend::ValueDomain::Bit2);
    process_.operations.emplace_back(Binary { BinaryOperator::divide_unsigned,
        count, status,
        load_integer(std::int64_t { 1 } << vhdl_numeric_status_count_shift,
            64U, frontend::ValueDomain::Bit2) });
    const auto head = static_cast<InstructionIndex>(process_.operations.size());
    const auto done = allocate_register(1U, frontend::ValueDomain::Boolean);
    process_.operations.emplace_back(Binary { BinaryOperator::case_equal,
        done, count, load_integer(0, 64U, frontend::ValueDomain::Bit2) });
    const auto test = static_cast<InstructionIndex>(process_.operations.size());
    process_.operations.emplace_back(Jump { });
    const auto body = static_cast<InstructionIndex>(process_.operations.size());
    process_.operations.emplace_back(Assert {
        load_integer(0, 1U, frontend::ValueDomain::Boolean),
        package + ".DIVMOD: internal error in the division algorithm",
        AssertionSeverity::error, location });
    process_.operations.emplace_back(Binary { BinaryOperator::subtract_unsigned,
        count, count, load_integer(1, 64U, frontend::ValueDomain::Bit2) });
    process_.operations.emplace_back(Jump { head });
    const auto exit = static_cast<InstructionIndex>(process_.operations.size());
    process_.operations[test] = Branch { done, exit, body,
        UnknownBranchPolicy::when_false };
}

std::optional<ContainerRegisterId> Lowerer::lower_hir_vhdl_shaped_numeric(
    const semantic::ExpressionId expression_id,
    const HirVhdlShapedNumeric& numeric, const frontend::SourceSpan& span,
    RegisterId* const relation_value)
{
    using Class = HirVhdlNumericClass;
    using Function = VhdlShapedNumeric;
    static_cast<void>(expression_id);
    const auto function = numeric.function;
    const auto& classes = numeric.classes;
    auto built = lower_hir_vhdl_shaped_numeric_operands(numeric, span, nullptr);
    if (!built) {
        return std::nullopt;
    }
    auto operation = std::move(*built);
    // The package's name in its messages (output text only).
    const auto package = shaped_numeric_package_text(*numeric.native);
    const auto location = runtime_source_location(span);
    const auto report_unless = [&](const RegisterId condition,
                                   std::string message,
                                   const AssertionSeverity severity) {
        process_.operations.emplace_back(Assert { condition,
            std::move(message), severity, location });
    };
    const auto clear = [&](const RegisterId status, const std::uint64_t bits) {
        return lower_hir_vhdl_numeric_status_clear(status, bits);
    };
    const bool division = function == Function::divide
        || function == Function::rem || function == Function::mod;
    // DIVMOD reports a zero divisor before it fails (the body's assertion,
    // then its index failure or its "internal error" reports).
    if (division) {
        auto probe = operation;
        probe.operation = VhdlShapedOperation::numeric_relation;
        probe.value = allocate_register(64U, frontend::ValueDomain::Bit2);
        const auto status = probe.value;
        process_.operations.emplace_back(std::move(probe));
        report_unless(clear(status, vhdl_numeric_status_true),
            package + ".DIVMOD: DIV, MOD, or REM by zero",
            AssertionSeverity::error);
    }
    const auto status = allocate_register(64U, frontend::ValueDomain::Bit2);
    operation.value = status;
    std::optional<ContainerRegisterId> result;
    if (!numeric.relation) {
        result = allocate_container_register(numeric.profile.type);
        operation.target = *result;
    }
    process_.operations.emplace_back(std::move(operation));
    if (numeric.relation) {
        if (function == Function::std_match) {
            report_unless(clear(status, vhdl_numeric_status_null),
                package + ".STD_MATCH: null detected, returning FALSE",
                AssertionSeverity::warning);
            report_unless(clear(status, vhdl_numeric_status_length),
                package + ".STD_MATCH: L'LENGTH /= R'LENGTH, returning FALSE",
                AssertionSeverity::warning);
        } else {
            const std::string returned
                = function == Function::ne ? "TRUE" : "FALSE";
            const auto symbol = std::string {
                shaped_numeric_relation_text(function) };
            report_unless(clear(status, vhdl_numeric_status_null),
                package + ".\"" + symbol
                    + "\": null argument detected, returning " + returned,
                AssertionSeverity::warning);
            report_unless(clear(status, vhdl_numeric_status_metavalue),
                package + ".\"" + symbol
                    + "\": metavalue detected, returning " + returned,
                AssertionSeverity::warning);
        }
        if (relation_value != nullptr) {
            const auto value = allocate_register(1U, frontend::ValueDomain::Boolean);
            process_.operations.emplace_back(
                UnaryNot { value, clear(status, vhdl_numeric_status_true) });
            *relation_value = value;
        }
        return ContainerRegisterId { };
    }
    // The truncation warnings of the integer conversions and of the integer
    // forms of "/", "rem" and "mod".
    const auto truncated = [&]() -> std::string {
        switch (function) {
        case Function::divide:
            return package + ".\"/\": Quotient Truncated";
        case Function::rem:
            return package + ".\"rem\": Remainder Truncated";
        case Function::mod:
            return package + ".\"mod\": Modulus Truncated";
        default:
            return package
                + (numeric.signed_vector ? ".TO_SIGNED" : ".TO_UNSIGNED")
                + ": vector truncated";
        }
    }();
    const bool may_truncate = function == Function::to_vector
        || ((function == Function::add || function == Function::subtract
                || function == Function::multiply || division)
            && (classes[0] == Class::integer
                || (classes.size() == 2U && classes[1] == Class::integer)));
    if (may_truncate) {
        report_unless(clear(status, vhdl_numeric_status_truncated), truncated,
            AssertionSeverity::warning);
    }
    if (division) {
        lower_hir_vhdl_numeric_division_errors(status, package, location);
    }
    return result;
}

void Lowerer::lower_hir_vhdl_numeric_zero_divisor(
    const semantic::ExpressionId expression_id, const RegisterId lhs,
    const RegisterId rhs, const RegisterId destination)
{
    using Class = HirVhdlNumericClass;
    using Function = VhdlShapedNumeric;
    const auto numeric = hir_vhdl_shaped_numeric(expression_id, true);
    if (!numeric || numeric->relation || numeric->classes.size() != 2U
        || (numeric->function != Function::divide
            && numeric->function != Function::rem
            && numeric->function != Function::mod)) {
        return;
    }
    // The operands at their own lengths (the static lowering extended them
    // to a common width, which keeps their low elements), and the INTEGER
    // operand as the INTEGER it is.
    std::vector<RegisterId> lowered;
    std::array<std::size_t, 2U> lengths { };
    for (std::size_t index { }; index < 2U; ++index) {
        const auto value = index == 0U ? lhs : rhs;
        if (numeric->classes[index] == Class::integer) {
            if (register_domain(value) != frontend::ValueDomain::Integer
                || register_width(value) < 32U) {
                return;
            }
            lowered.push_back(value);
            continue;
        }
        const auto width = hir_expression_width(
            numeric->operands[index], hir_process_scope_);
        if (numeric->classes[index] != Class::vector || !width || *width == 0U
            || *width > register_width(value)) {
            return;
        }
        lengths[index] = *width;
        lowered.push_back(*width == register_width(value)
                ? value
                : resize_register(value, *width, false));
    }
    // The body's result length: "/" has the dividend's (L'LENGTH), "rem"
    // and "mod" the divisor's (R'LENGTH); a NATURAL operand has the other
    // operand's length.
    const auto result_length = numeric->classes[0] == Class::integer ? lengths[1]
        : numeric->classes[1] == Class::integer                       ? lengths[0]
        : numeric->function == Function::divide                       ? lengths[0]
                                                                      : lengths[1];
    const auto expression = specialized_hir_unit_->find_expression(expression_id);
    const auto span = expression && expression->vhdl != nullptr
        ? hir_source_span(expression->vhdl->source)
        : frontend::SourceSpan { };
    // A divisor with a known '1' element is not zero: only one without is
    // tested as DIVMOD tests it (TO_01 first, so 'H' and 'L' count).
    const auto any_one = allocate_register(1U, frontend::ValueDomain::Logic4);
    process_.operations.emplace_back(Reduction { ReductionOperator::bit_or,
        any_one, rhs });
    const auto known_one = allocate_register(1U, frontend::ValueDomain::Boolean);
    process_.operations.emplace_back(Binary { BinaryOperator::case_equal,
        known_one, any_one,
        load_constant(PackedLogic4(1U, Logic4::one),
            frontend::ValueDomain::Logic4) });
    const auto skip = static_cast<InstructionIndex>(process_.operations.size());
    process_.operations.emplace_back(Jump { });
    const auto test_arm = static_cast<InstructionIndex>(process_.operations.size());
    auto built = lower_hir_vhdl_shaped_numeric_operands(*numeric, span, &lowered);
    if (!built) {
        // Nothing was emitted after the jump but containers of no effect.
        process_.operations[skip] = Jump { test_arm };
        return;
    }
    auto operation = std::move(*built);
    const auto package = shaped_numeric_package_text(*numeric->native);
    const auto location = runtime_source_location(span);
    auto probe = operation;
    probe.operation = VhdlShapedOperation::numeric_relation;
    probe.value = allocate_register(64U, frontend::ValueDomain::Bit2);
    const auto probe_status = probe.value;
    process_.operations.emplace_back(std::move(probe));
    const auto not_zero = lower_hir_vhdl_numeric_status_clear(
        probe_status, vhdl_numeric_status_true);
    const auto zero_test = static_cast<InstructionIndex>(process_.operations.size());
    process_.operations.emplace_back(Jump { });
    const auto zero_arm = static_cast<InstructionIndex>(process_.operations.size());
    process_.operations.emplace_back(Assert {
        load_integer(0, 1U, frontend::ValueDomain::Boolean),
        package + ".DIVMOD: DIV, MOD, or REM by zero",
        AssertionSeverity::error, location });
    const auto status = allocate_register(64U, frontend::ValueDomain::Bit2);
    const auto result = allocate_container_register(numeric->profile.type);
    operation.value = status;
    operation.target = result;
    process_.operations.emplace_back(std::move(operation));
    lower_hir_vhdl_numeric_division_errors(status, package, location);
    const auto value = allocate_register(result_length, register_domain(destination));
    process_.operations.emplace_back(VhdlShaped {
        VhdlShapedOperation::to_packed,
        { },
        result,
        value,
        { },
        { },
        { },
        0U,
        VhdlShapedAttribute::length,
        static_cast<std::uint32_t>(result_length),
        { },
    });
    process_.operations.emplace_back(CopyRegister { destination,
        register_width(destination) == result_length
            ? value
            : resize_register(value, register_width(destination),
                  numeric->signed_vector) });
    const auto join = static_cast<InstructionIndex>(process_.operations.size());
    process_.operations[skip] = Branch { known_one, join, test_arm,
        UnknownBranchPolicy::when_false };
    process_.operations[zero_test] = Branch { not_zero, join, zero_arm,
        UnknownBranchPolicy::when_false };
}


std::optional<std::optional<RegisterId>> Lowerer::lower_hir_vhdl_string_range_ascending(
    const semantic::vhdl::RangeConstraint& range)
{
    // `X'range` / `X'reverse_range` of a STRING X held as a runtime string
    // whose direction only run time gives (an unconstrained formal's
    // actual's, 4.2.2.2; a LINE's object): X's direction register
    // (hir_vhdl_runtime_string_bounds), against it for 'REVERSE_RANGE
    // (16.2.3; audit r19 P2).
    if (specialized_hir_unit_ == nullptr || !range.left_expression || !range.right_expression) {
        return std::nullopt;
    }
    const auto left_call = specialized_hir_unit_->find_expression(*range.left_expression);
    const auto right_call = specialized_hir_unit_->find_expression(*range.right_expression);
    if (!left_call || left_call->vhdl == nullptr || !right_call || right_call->vhdl == nullptr
        || left_call->vhdl->kind != semantic::vhdl::ExpressionKind::call
        || right_call->vhdl->kind != semantic::vhdl::ExpressionKind::call
        || left_call->vhdl->operands.size() != 1U || right_call->vhdl->operands.size() != 1U) {
        return std::nullopt;
    }
    using Attribute = semantic::vhdl::PredefinedAttribute;
    const auto is = [](const semantic::vhdl::Expression& call, const Attribute which) {
        return call.predefined_attribute && *call.predefined_attribute == which;
    };
    const bool reverse = is(*left_call->vhdl, Attribute::right) && is(*right_call->vhdl, Attribute::left);
    const bool forward = is(*left_call->vhdl, Attribute::left) && is(*right_call->vhdl, Attribute::right);
    const auto prefix = left_call->vhdl->operands.front();
    if ((!forward && !reverse) || !hir_vhdl_runtime_string_range(prefix)) {
        return std::nullopt;
    }
    const auto bounds = hir_vhdl_runtime_string_bounds(prefix);
    if (!bounds.descending_register && bounds.runtime_direction) {
        // X itself has the direction of its own named range (an alias of
        // `string(Y'range)`, 6.6.2): read from Y.
        const auto inner = lower_hir_vhdl_shaped_range_ascending(
            *bounds.runtime_direction,
            hir_source_span(bounds.runtime_direction->source));
        if (!inner || !*inner) {
            return std::optional<std::optional<RegisterId>> { std::nullopt };
        }
        if (!reverse) {
            return std::optional { **inner };
        }
        const auto descending = allocate_register(1U, frontend::ValueDomain::Boolean);
        process_.operations.emplace_back(UnaryNot { descending, **inner });
        return std::optional { descending };
    }
    if (!bounds.descending_register) {
        return std::nullopt;
    }
    if (reverse) {
        return std::optional { *bounds.descending_register };
    }
    const auto ascending = allocate_register(1U, frontend::ValueDomain::Boolean);
    process_.operations.emplace_back(UnaryNot { ascending, *bounds.descending_register });
    return std::optional { ascending };
}

} // namespace fsim::elaboration

namespace fsim::elaboration {

std::optional<Lowerer::HirVhdlShapedProfile>
Lowerer::hir_vhdl_shaped_dynamic_slice_relation_operand(
    const semantic::ExpressionId slice, const semantic::ExpressionId other) const
{
    auto profile = hir_vhdl_shaped_dynamic_slice(slice, true);
    if (!profile || profile->constraints.size() != 1U || !profile->members.empty()
        || profile->element_width == 0U
        || profile->element_domain == frontend::ValueDomain::String
        || hir_vhdl_shaped_dynamic_slice(other, true)
        || hir_vhdl_shaped_value_profile(other)) {
        // (STRING slices keep the string comparison: element domain String.
        // hir_vhdl_string_comparison_operands also holds for BIT_VECTOR
        // constants, whose string lowering has no slice by a function
        // result's 'RANGE: audit r38 N6.)
        return std::nullopt;
    }
    const auto width = hir_expression_width(other, hir_process_scope_);
    if (!width || *width == 0U || *width % profile->element_width != 0U) {
        return std::nullopt;
    }
    return profile;
}

} // namespace fsim::elaboration

namespace fsim::elaboration {

bool Lowerer::hir_vhdl_shaped_runtime_operation(
    const semantic::ExpressionId expression_id) const
{
    if (specialized_hir_unit_ == nullptr) {
        return false;
    }
    const auto expression = specialized_hir_unit_->find_expression(expression_id);
    if (!expression || expression->vhdl == nullptr) {
        return false;
    }
    const auto& source = *expression->vhdl;
    const bool relation_or_logical
        = (source.kind == semantic::vhdl::ExpressionKind::binary
              && source.operands.size() == 2U
              && (support::is_relational(source.operator_symbol)
                  || support::is_logical(source.operator_symbol)))
        || (source.kind == semantic::vhdl::ExpressionKind::unary
            && source.operands.size() == 1U
            && source.operator_symbol == support::VhdlOperator::not_);
    // (A relation with a slice of static length of a function's result is
    // lowered by the relation itself, its operand through the shaped call:
    // bf1263 bf_vhdl_static_slice_of_call_result_range.)
    if (relation_or_logical && source.kind == semantic::vhdl::ExpressionKind::binary
        && std::ranges::any_of(source.operands,
            [&](const semantic::ExpressionId operand) {
                return hir_vhdl_shaped_call_result_slice(operand).has_value()
                    && hir_expression_width(operand, hir_process_scope_).has_value();
            })) {
        return false;
    }
    // A logical operator whose left array operand has a static length has
    // its range (9.2.2): its value stays packed, of a width to_string, a
    // case expression or a concatenation can take, the other operand's
    // length checked at run time (audit r39 N5: `to_string("101" or
    // v(p to q))`).
    if (relation_or_logical && support::is_logical(source.operator_symbol)
        && source.kind == semantic::vhdl::ExpressionKind::binary
        && hir_expression_width(source.operands[0], hir_process_scope_).has_value()
        && hir_vhdl_static_array_operand(source.operands[0])) {
        return false;
    }
    return relation_or_logical && hir_vhdl_shaped_runtime_value(expression_id);
}

// The positions of a STD_ULOGIC value's elements in its type (U X 0 1 Z W
// L H -, 16.7), from the left, 4 bits each in an unsigned integer whose
// order is the predefined order of the value (9.2.3): the encodings do not
// order the metavalues (audit r39 O1: `'X' < '1'` FALSE, `x <= x` FALSE).
RegisterId Lowerer::lower_hir_vhdl_logic9_positions(const RegisterId value)
{
    using frontend::ValueDomain;
    const auto elements = register_width(value);
    const auto width = static_cast<std::size_t>(std::max<std::size_t>(8U, 4U * elements));
    auto positions = load_integer(0, width, ValueDomain::Integer);
    for (std::size_t index { }; index < elements; ++index) {
        const auto element = elements == 1U
            ? value
            : extract_member_value(value,
                  static_cast<std::uint32_t>(elements - 1U - index), 1U, ValueDomain::Logic9);
        auto position_register = load_integer(0, width, ValueDomain::Integer);
        for (std::int64_t literal_position = 1;
             literal_position <= static_cast<std::int64_t>(runtime::Logic9::dont_care);
             ++literal_position) {
            const auto literal = allocate_register(1U, ValueDomain::Logic9);
            process_.operations.emplace_back(LoadConstant {
                literal,
                PackedLogic4::from_logic9_msb_string(std::string(1U,
                    runtime::to_char(static_cast<runtime::Logic9>(literal_position)))),
            });
            const auto same = allocate_register(1U, ValueDomain::Bit2);
            process_.operations.emplace_back(
                Binary { BinaryOperator::case_equal, same, element, literal });
            const auto chosen = allocate_register(width, ValueDomain::Integer);
            process_.operations.emplace_back(ConditionalSelect { chosen, same,
                load_integer(literal_position, width, ValueDomain::Integer),
                position_register });
            position_register = chosen;
        }
        if (elements == 1U) {
            return position_register;
        }
        const auto shifted = allocate_register(width, ValueDomain::Integer);
        process_.operations.emplace_back(Binary { BinaryOperator::multiply_unsigned,
            shifted, positions, load_integer(16, width, ValueDomain::Integer) });
        const auto added = allocate_register(width, ValueDomain::Integer);
        process_.operations.emplace_back(
            Binary { BinaryOperator::add_unsigned, added, shifted, position_register });
        positions = added;
    }
    return positions;
}

// Whether an operand of static width of a logical operator over one-bit
// elements (BIT, BOOLEAN, STD_ULOGIC) is an array rather than a scalar of
// the element type: wider than one element, a string or bit string literal
// (`"101"`, whose type the context gives), or of an array subtype.
bool Lowerer::hir_vhdl_static_array_operand(const semantic::ExpressionId operand) const
{
    const auto width = hir_expression_width(operand, hir_process_scope_);
    if (width && *width != 1U) {
        return true;
    }
    const auto expression = specialized_hir_unit_ != nullptr
        ? specialized_hir_unit_->find_expression(operand)
        : std::nullopt;
    if (expression && expression->vhdl != nullptr
        && (expression->vhdl->kind == semantic::vhdl::ExpressionKind::string_literal
            || expression->vhdl->kind == semantic::vhdl::ExpressionKind::aggregate)) {
        return true;
    }
    const auto composite = hir_vhdl_composite_root_type(operand);
    return (composite && composite->first == semantic::vhdl::TypeForm::array)
        || hir_vhdl_array_valued(operand);
}

} // namespace fsim::elaboration
