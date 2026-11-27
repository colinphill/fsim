// SPDX-License-Identifier: Apache-2.0
// VHDL array objects whose index ranges are known only when they are
// elaborated at run time (IEEE 1076-2008 5.3.2.2, 14.4.2.5), such as a
// subprogram's `variable r : int3d(1 to x, 1 to y, 1 to z)`. Such an object
// lives in a container register holding its shape and one packed payload;
// see runtime::simir::VhdlShaped.
#include "lowerer_internal.hpp"
#include "fsim/support/stack_growth.hpp"

#include <cstdlib>
#include <iostream>
#include <limits>
#include <span>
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
    if (!call || call->vhdl == nullptr || !call->vhdl->referenced_name
        || (call->vhdl->kind != semantic::vhdl::ExpressionKind::call
            && call->vhdl->kind != semantic::vhdl::ExpressionKind::unary
            && call->vhdl->kind != semantic::vhdl::ExpressionKind::binary)) {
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
    if (!call || call->vhdl == nullptr || !call->vhdl->referenced_name
        || (call->vhdl->kind != semantic::vhdl::ExpressionKind::call
            && call->vhdl->kind != semantic::vhdl::ExpressionKind::unary
            && call->vhdl->kind != semantic::vhdl::ExpressionKind::binary)) {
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
    // `base + c`, `base - c`, `c + base` or a constant `c`.
    struct Linear {
        std::optional<semantic::ExpressionId> base;
        std::int64_t constant { };
    };
    const auto linear = [&](const semantic::ExpressionId id) -> Linear {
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
    const bool open_array, const bool string_elements) const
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
    // Only a range that does not fold needs a run-time shape.
    if (!open_array && std::ranges::all_of(profile.constraints,
            [&](const semantic::vhdl::RangeConstraint& constraint) {
                return (constraint.left
                           || (constraint.left_expression
                               && hir_constant_integer(
                                   *constraint.left_expression)))
                    && (constraint.right
                        || (constraint.right_expression
                            && hir_constant_integer(
                                *constraint.right_expression)));
            })) {
        return (shaped_rejected("profile check 3"), std::nullopt);
    }
    if (array == nullptr) {
        // The predefined one-dimensional arrays (IEEE 1076-2008 5.3.2.4,
        // 5.3.2.3, 16.7): BIT, BOOLEAN, INTEGER, CHARACTER and STD_ULOGIC
        // elements.
        const bool integer = builtin == Builtin::std_standard_integer_vector;
        const bool logic = builtin == Builtin::ieee_std_logic_1164_std_logic_vector
            || builtin == Builtin::ieee_std_logic_1164_std_ulogic_vector;
        if (builtin == Builtin::std_standard_string) {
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
            : logic ? Provided::std_ulogic
            : builtin == Builtin::std_standard_boolean_vector
            ? Provided::boolean
            : Provided::bit;
        profile.element_subtype.executable_width = profile.element_width;
        profile.element_subtype.domain = integer
            ? semantic::vhdl::ValueDomain::integer
            : logic ? semantic::vhdl::ValueDomain::logic9
            : builtin == Builtin::std_standard_boolean_vector
            ? semantic::vhdl::ValueDomain::boolean
            : semantic::vhdl::ValueDomain::bit2;
        profile.element_subtype.signed_value = integer;
    } else {
        const auto declared_element = hir_vhdl_chain_element_subtype(
            subtype, *array->element_subtype);
        // An element of an unconstrained array type takes its index ranges
        // from each object as well (5.3.2.2): an object's shape is its own
        // ranges then its element's, and `v(i)(j)` names a leaf (8.4).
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
            || element->domain == semantic::vhdl::ValueDomain::string
            || element->domain == semantic::vhdl::ValueDomain::unknown) {
            return (shaped_rejected("profile check 4"), std::nullopt);
        }
        profile.element_subtype = *element;
        profile.element_width
            = static_cast<std::size_t>(*element->executable_width);
        profile.element_domain = vhdl_value_domain(element->domain);
        profile.element_signed = element->signed_value;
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
            if (!left || !right) {
                profile.inner.clear();
                break;
            }
            VhdlShapeRange range { *left, *right, constraint.descending };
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
    const semantic::DeclarationId declaration_id)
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
              false, true)
        : hir_vhdl_shaped_profile(*declaration->vhdl->subtype);
    if (!profile) {
        return shaped_rejected("profile " + declaration->vhdl->name);
    }
    // The bounds are evaluated when the declaration is elaborated (IEEE
    // 1076-2008 14.4.2.5).
    std::vector<RegisterId> bounds;
    std::vector<std::uint8_t> directions;
    // The one dimension whose direction is read at run time, and the
    // one-bit register that holds it (1 when ascending).
    std::optional<std::pair<std::size_t, RegisterId>> runtime_ascending;
    const auto bound = [&](const std::optional<std::int64_t> constant,
                           const std::optional<semantic::ExpressionId> source)
        -> std::optional<RegisterId> {
        if (source) {
            const auto width = hir_expression_width(
                *source, hir_process_scope_).value_or(32U);
            return lower_hir_expression(*source, width);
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
        if (!direction && !runtime_ascending) {
            const auto runtime = lower_hir_vhdl_shaped_range_ascending(
                constraint,
                hir_source_span(declaration->vhdl->source));
            if (runtime && !*runtime) {
                return false;
            }
            if (runtime) {
                runtime_ascending = std::pair {
                    directions.size(), **runtime };
                directions.push_back(0U);
                continue;
            }
        }
        if (!direction) {
            return shaped_rejected("direction " + declaration->vhdl->name);
        }
        directions.push_back(*direction ? 1U : 0U);
    }
    const auto fill = load_constant(profile->element_default,
        profile->element_domain);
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
    if (!runtime_ascending) {
        create(directions);
    } else {
        // Created ascending or descending as the direction read says.
        const auto branch = static_cast<InstructionIndex>(
            process_.operations.size());
        process_.operations.emplace_back(Jump { });
        const auto ascending_arm = static_cast<InstructionIndex>(
            process_.operations.size());
        create(directions);
        const auto join = static_cast<InstructionIndex>(
            process_.operations.size());
        process_.operations.emplace_back(Jump { });
        const auto descending_arm = static_cast<InstructionIndex>(
            process_.operations.size());
        auto descending = directions;
        descending[runtime_ascending->first] = 1U;
        create(std::move(descending));
        const auto end = static_cast<InstructionIndex>(
            process_.operations.size());
        process_.operations[branch] = Branch { runtime_ascending->second,
            ascending_arm, descending_arm, UnknownBranchPolicy::when_false };
        process_.operations[join] = Jump { end };
    }
    const auto container = local.container;
    hir_vhdl_shaped_locals_.insert_or_assign(
        declaration_id.value(), std::move(local));
    if (declaration->vhdl->initializer) {
        const auto assigned = lower_hir_vhdl_shaped_whole_assignment(
            container,
            hir_vhdl_shaped_locals_.at(declaration_id.value()).profile,
            *declaration->vhdl->initializer);
        if (!assigned) {
            hir_vhdl_shaped_locals_.erase(declaration_id.value());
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
        || !range.right_expression || !hir_vhdl_shaped_active()) {
        return std::nullopt;
    }
    const auto left_call = specialized_hir_unit_->find_expression(
        *range.left_expression);
    const auto right_call = specialized_hir_unit_->find_expression(
        *range.right_expression);
    if (!left_call || left_call->vhdl == nullptr || !right_call
        || right_call->vhdl == nullptr
        || left_call->vhdl->kind != semantic::vhdl::ExpressionKind::call
        || right_call->vhdl->kind != semantic::vhdl::ExpressionKind::call
        || left_call->vhdl->operands.size() != 1U
        || right_call->vhdl->operands.size() != 1U) {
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
    const auto* const local = forward || reverse
        ? hir_vhdl_shaped_prefix(left_call->vhdl->operands.front())
        : nullptr;
    const auto* const other = local != nullptr
        ? hir_vhdl_shaped_prefix(right_call->vhdl->operands.front())
        : nullptr;
    if (local == nullptr || other == nullptr
        || local->container != other->container) {
        return std::nullopt;
    }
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
        0U,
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
        return true;
    }
    // Through a subtype indication the alias has that subtype's bounds over
    // the object's elements, matched by position (6.6.2). The elements of
    // an object never written are its value when the alias is elaborated,
    // so the alias is that value converted to the subtype (a length check,
    // 14.4.2.5); a variable's would have to stay a view, which a copy is
    // not.
    if (target.heap_handle || target.heap_handle_declaration) {
        return std::nullopt;
    }
    const auto object_declaration = object
        ? specialized_hir_unit_->find_declaration(*object)
        : std::nullopt;
    if (!object_declaration || object_declaration->vhdl == nullptr
        || (object_declaration->vhdl->object_class
                != semantic::vhdl::ObjectClass::constant
            && object_declaration->vhdl->direction
                != semantic::vhdl::Direction::input)) {
        return std::nullopt;
    }
    if (!lower_hir_vhdl_shaped_declaration(declaration_id)) {
        return false;
    }
    const auto alias = hir_vhdl_shaped_locals_.find(declaration_id.value());
    if (alias == hir_vhdl_shaped_locals_.end()
        || alias->second.profile.type != target.profile.type) {
        hir_vhdl_shaped_locals_.erase(declaration_id.value());
        return false;
    }
    // With an initializer the declaration assigned the object already.
    if (!declaration->vhdl->initializer) {
        process_.operations.emplace_back(VhdlShaped {
            VhdlShapedOperation::assign,
            alias->second.container,
            target.container,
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
        if (local == nullptr && source.text.find('.') != std::string::npos) {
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
    const auto* local = hir_vhdl_shaped_prefix(expression->vhdl->operands.front());
    // A row of an array of open arrays has the ranges after the array's
    // own (5.3.2.2).
    std::size_t first { };
    if (local == nullptr) {
        if (const auto row = hir_vhdl_shaped_row(
                expression->vhdl->operands.front())) {
            local = row->local;
            first = local->profile.outer_rank;
        }
    }
    if (local == nullptr) {
        return std::nullopt;
    }
    std::uint32_t dimension { };
    if (expression->vhdl->operands.size() == 2U) {
        const auto selected = hir_constant_integer(expression->vhdl->operands[1]);
        if (!selected || *selected < 1
            || static_cast<std::size_t>(*selected)
                > local->profile.constraints.size() - first) {
            return std::nullopt;
        }
        dimension = static_cast<std::uint32_t>(*selected - 1);
    }
    return HirVhdlShapedAttributeUse { local, *attribute,
        static_cast<std::uint32_t>(dimension + first) };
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
        || expression->vhdl->operands.size() < 2U) {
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
            slice && slice->local->profile.outer_rank == 0U) {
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
        result.operands.push_back(*lowered);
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
        && source.text.find('.') != std::string::npos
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

std::optional<StringRegisterId> Lowerer::lower_hir_vhdl_shaped_image(
    const semantic::ExpressionId expression_id, const bool characters)
{
    // A call whose result has the bounds of the value it returns (4.2.1)
    // is a shaped value wherever it is evaluated; a STRING call's text is
    // its own (lower_hir_string_function_call).
    auto call = characters ? std::nullopt
                           : hir_vhdl_shaped_call_profile(expression_id);
    if (call && call->element_domain == frontend::ValueDomain::String) {
        call.reset();
    }
    if (!call && !hir_vhdl_shaped_active()) {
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
        process_.operations.emplace_back(std::move(*operation));
        const auto destination = allocate_string_register();
        process_.operations.emplace_back(FormatContainerPattern {
            destination, part });
        return destination;
    }
    const auto profile = call ? call
        : hir_vhdl_shaped_value_profile(expression_id);
    if (!profile || profile->constraints.size() != 1U) {
        return std::nullopt;
    }
    const bool character_elements
        = profile->element_domain == frontend::ValueDomain::String;
    const bool bit_elements = profile->element_width == 1U
        && (profile->element_domain == frontend::ValueDomain::Bit2
            || profile->element_domain == frontend::ValueDomain::Logic4
            || profile->element_domain == frontend::ValueDomain::Logic9);
    if (!character_elements && (characters || !bit_elements)) {
        return std::nullopt;
    }
    const auto value = lower_hir_vhdl_shaped_container(expression_id, span);
    if (!value) {
        return std::nullopt;
    }
    const auto destination = allocate_string_register();
    process_.operations.emplace_back(FormatContainerPattern {
        destination, value->first });
    return destination;
}

std::optional<Lowerer::HirVhdlShapedSlice> Lowerer::hir_vhdl_shaped_slice(
    const semantic::ExpressionId expression_id) const
{
    if (!hir_vhdl_shaped_active()) {
        return std::nullopt;
    }
    const auto expression = specialized_hir_unit_->find_expression(
        expression_id);
    if (!expression || expression->vhdl == nullptr
        || expression->vhdl->kind != semantic::vhdl::ExpressionKind::slice
        || expression->vhdl->operands.size() != 3U
        || (expression->vhdl->range_direction == semantic::vhdl::WrittenRangeDirection::none)) {
        return std::nullopt;
    }
    const auto* local = hir_vhdl_shaped_prefix(expression->vhdl->operands[0]);
    if (local == nullptr || local->profile.constraints.size() != 1U) {
        return std::nullopt;
    }
    return HirVhdlShapedSlice { local, expression->vhdl->operands[1],
        expression->vhdl->operands[2], expression->vhdl->range_direction == semantic::vhdl::WrittenRangeDirection::downto };
}

std::optional<VhdlShaped> Lowerer::lower_hir_vhdl_shaped_slice(
    const HirVhdlShapedSlice& slice, const VhdlShapedOperation operation)
{
    VhdlShaped result;
    result.operation = operation;
    result.target = slice.local->container;
    result.source = slice.local->container;
    for (const auto bound : { slice.first, slice.last }) {
        const auto lowered = lower_hir_expression(bound,
            hir_expression_width(bound, hir_process_scope_).value_or(32U));
        if (!lowered) {
            return std::nullopt;
        }
        result.operands.push_back(*lowered);
    }
    result.directions.push_back(slice.descending ? 1U : 0U);
    return result;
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
        return use->attribute == VhdlShapedAttribute::ascending
            ? 1U
            : static_cast<std::size_t>(
                  frontend::vhdl_predefined_integer_storage_width(
                      vhdl_integer_standard()));
    }
    // A slice whose bounds fold, or differ by a constant (8.5).
    if (const auto slice = hir_vhdl_shaped_slice(expression_id)) {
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
        && !hir_vhdl_shaped_conversion(expression_id)) {
        return std::nullopt;
    }
    const auto span = [&] {
        const auto expression = specialized_hir_unit_->find_expression(
            expression_id);
        return expression && expression->vhdl != nullptr
            ? hir_source_span(expression->vhdl->source)
            : frontend::SourceSpan { };
    };
    // Array equality with a value of run-time length: equal lengths and
    // elements (9.2.3).
    if (const auto comparison = specialized_hir_unit_->find_expression(
            expression_id);
        comparison && comparison->vhdl != nullptr
        && comparison->vhdl->kind == semantic::vhdl::ExpressionKind::binary
        && comparison->vhdl->operands.size() == 2U
        && hir_vhdl_predefined_equality(*comparison->vhdl)) {
        const auto& operands = comparison->vhdl->operands;
        const bool lhs_shaped = hir_vhdl_shaped_value_profile(operands[0]).has_value();
        const bool rhs_shaped = hir_vhdl_shaped_value_profile(operands[1]).has_value();
        if (lhs_shaped || rhs_shaped) {
            const auto shaped = lhs_shaped ? operands[0] : operands[1];
            const auto other = lhs_shaped ? operands[1] : operands[0];
            // A STRING whose length only its value gives, held as text: the
            // two STRING values are compared as their texts (9.2.3).
            if (!(lhs_shaped && rhs_shaped)
                && hir_vhdl_shaped_value_profile(shaped)->element_domain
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
        process_.operations.emplace_back(std::move(*operation));
        return std::optional { destination };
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
    // The whole object in a context of known length (14.7.3.4).
    if (const auto* local = hir_vhdl_shaped_name(expression_id);
        local != nullptr && expected_width != 0U) {
        const auto bound = bind_hir_vhdl_shaped(*local, span());
        if (!bound) {
            return std::optional<RegisterId> { };
        }
        const auto destination = allocate_register(
            expected_width, local->profile.element_domain);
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
    if (auto access = hir_vhdl_shaped_access(target_id)) {
        const auto bound = bind_hir_vhdl_shaped(*access->local, span);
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
            : lower_hir_expression(value_id, width);
        if (!value) {
            return false;
        }
        if (register_width(*value) != width) {
            value = resize_register(*value, width, signed_value);
        }
        operation->value = *value;
        process_.operations.emplace_back(std::move(*operation));
        store_hir_vhdl_shaped(*bound);
        return true;
    }
    // A row of an array of open arrays takes a value of its length.
    if (auto row = hir_vhdl_shaped_row(target_id)) {
        const auto bound = bind_hir_vhdl_shaped(*row->local, span);
        if (!bound) {
            return false;
        }
        row->local = &bound->local;
        auto operation = lower_hir_vhdl_shaped_access(
            *row, VhdlShapedOperation::element_write);
        const auto value = operation
            ? lower_hir_vhdl_shaped_value(value_id,
                  hir_vhdl_shaped_row_profile(bound->local.profile),
                  std::nullopt)
            : std::nullopt;
        if (!value) {
            return false;
        }
        operation->value = *value;
        process_.operations.emplace_back(std::move(*operation));
        store_hir_vhdl_shaped(*bound);
        return true;
    }
    if (auto slice = hir_vhdl_shaped_slice(target_id)) {
        const auto bound = bind_hir_vhdl_shaped(*slice->local, span);
        if (!bound) {
            return false;
        }
        slice->local = &bound->local;
        auto operation = lower_hir_vhdl_shaped_slice(
            *slice, VhdlShapedOperation::slice_write);
        if (!operation) {
            return false;
        }
        const auto value = lower_hir_vhdl_shaped_value(value_id,
            slice->local->profile, hir_vhdl_shaped_width(target_id));
        if (!value) {
            return false;
        }
        operation->value = *value;
        process_.operations.emplace_back(std::move(*operation));
        store_hir_vhdl_shaped(*bound);
        return true;
    }
    if (const auto* local = hir_vhdl_shaped_name(target_id)) {
        const auto bound = bind_hir_vhdl_shaped(*local, span);
        if (!bound
            || !lower_hir_vhdl_shaped_whole_assignment(
                bound->local.container, bound->local.profile, value_id)) {
            return false;
        }
        store_hir_vhdl_shaped(*bound);
        return true;
    }
    return std::nullopt;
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
        load_constant(profile.element_default, profile.element_domain),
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
    });
}

std::optional<std::optional<ContainerRegisterId>>
Lowerer::lower_hir_vhdl_shaped_string_value(
    const HirVhdlShapedProfile& profile, const semantic::ExpressionId value_id,
    const frontend::SourceSpan& span)
{
    using frontend::ValueDomain;
    using Result = std::optional<std::optional<ContainerRegisterId>>;
    if (profile.element_domain != ValueDomain::String
        || profile.constraints.size() != 1U || profile.outer_rank != 0U
        || !profile.members.empty()) {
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
            load_constant(profile.element_default, profile.element_domain),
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
                bounds.push_back(*lowered);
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
    // - a STD.TEXTIO.LINE object, held as text, is 1 to its length (16.4);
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
            if (const auto access = hir_vhdl_expression_subtype(
                    node.operands.front());
                access && hir_vhdl_textio_line_subtype(*access, node.scope)) {
                return 1;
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
        && source.kind == semantic::vhdl::ExpressionKind::name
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
        outer.push_back(register_width(*lowered) == 64U ? *lowered
                : resize_register(*lowered, 64U, true));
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
    const auto fill = load_constant(
        profile.element_default, profile.element_domain);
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

std::optional<std::optional<RegisterId>> Lowerer::lower_hir_vhdl_shaped_ordering(
    const semantic::vhdl::Expression& comparison,
    const frontend::SourceSpan& span)
{
    using frontend::ValueDomain;
    const auto& operands = comparison.operands;
    const auto lhs_profile = hir_vhdl_shaped_value_profile(operands[0]);
    const auto rhs_profile = hir_vhdl_shaped_value_profile(operands[1]);
    if (!lhs_profile && !rhs_profile) {
        return std::nullopt;
    }
    const auto& profile = lhs_profile ? *lhs_profile : *rhs_profile;
    // Scalar elements whose encodings order as their values: INTEGER
    // (signed), and BIT, BOOLEAN, CHARACTER (a STRING's elements) and the
    // other two-valued encodings (unsigned positions). REAL and nine-valued
    // elements keep their own lowerings.
    if (profile.constraints.size() != 1U || profile.outer_rank != 0U
        || !profile.members.empty() || profile.element_width == 0U
        || (profile.element_domain != ValueDomain::Integer
            && profile.element_domain != ValueDomain::Bit2
            && profile.element_domain != ValueDomain::Boolean
            && profile.element_domain != ValueDomain::String)
        || hir_vhdl_subtype_is_real(profile.element_subtype)) {
        return std::nullopt;
    }
    const auto container = [&](const std::size_t index,
                               const std::optional<HirVhdlShapedProfile>& own)
        -> std::optional<ContainerRegisterId> {
        if (own) {
            const auto value = lower_hir_vhdl_shaped_container(
                operands[index], span);
            return value ? std::optional { value->first } : std::nullopt;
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
    const auto left_element = element(left,
        index_of(left_bound, left_ascending));
    const auto right_element = element(right,
        index_of(right_bound, right_ascending));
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
    if (!declaration || declaration->vhdl == nullptr
        || (declaration->vhdl->form != semantic::vhdl::DeclarationForm::type
            && declaration->vhdl->form
                != semantic::vhdl::DeclarationForm::subtype)
        || !declaration->vhdl->subtype) {
        return std::nullopt;
    }
    const auto effective = hir_effective_vhdl_subtype(
        *declaration->vhdl->subtype);
    if (!effective || !effective->unconstrained) {
        return std::nullopt;
    }
    const auto operand = expression->vhdl->operands.front();
    auto profile = hir_vhdl_shaped_call_profile(operand);
    if (!profile) {
        profile = hir_vhdl_shaped_value_profile(operand);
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

std::optional<Lowerer::HirVhdlShapedProfile>
Lowerer::hir_vhdl_shaped_value_profile(
    const semantic::ExpressionId expression_id) const
{
    if (!hir_vhdl_shaped_active()) {
        // A conversion of a call whose result is shaped is shaped wherever
        // it is evaluated (9.3.6, 4.2.1).
        if (const auto conversion = hir_vhdl_shaped_conversion(expression_id)) {
            return conversion->second;
        }
        return std::nullopt;
    }
    if (const auto* local = hir_vhdl_shaped_name(expression_id)) {
        return local->profile;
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
            && choice->vhdl->kind == semantic::vhdl::ExpressionKind::binary
            && choice->vhdl->operands.size() == 2U) {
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
    // A call whose result has the bounds of the value it returns (4.2.1).
    if (auto call = hir_vhdl_shaped_call_profile(expression_id)) {
        const auto container = lower_hir_vhdl_shaped_call(expression_id, *call);
        if (!container) {
            return std::nullopt;
        }
        return std::pair { *container, std::move(*call) };
    }
    // A conversion keeps its operand's elements and bounds (9.3.6).
    if (const auto conversion = hir_vhdl_shaped_conversion(expression_id)) {
        return lower_hir_vhdl_shaped_container(conversion->first, span);
    }
    if (source.kind == semantic::vhdl::ExpressionKind::aggregate) {
        // `(l to r => e)`: every element of the range is e (9.3.3.3).
        auto profile = hir_vhdl_shaped_value_profile(expression_id);
        const auto choice = profile
            ? specialized_hir_unit_->find_expression(
                  source.associations.front().choices.front())
            : std::nullopt;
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
            bounds.push_back(*lowered);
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
        if (node && node->vhdl != nullptr
            && (node->vhdl->kind == semantic::vhdl::ExpressionKind::logic_literal
                || node->vhdl->kind == semantic::vhdl::ExpressionKind::integer_literal
                || node->vhdl->kind == semantic::vhdl::ExpressionKind::boolean_literal
                || (node->vhdl->kind == semantic::vhdl::ExpressionKind::name
                    && node->vhdl->text.size() == 3U
                    && node->vhdl->text.front() == '\''
                    && node->vhdl->text.back() == '\''))) {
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
    if (!std::ranges::all_of(source.operands,
            [&](const semantic::ExpressionId operand) {
                return element_operand(operand)
                    || hir_vhdl_shaped_value_profile(operand)
                    || hir_vhdl_shaped_sized_value(operand);
            })) {
        return std::nullopt;
    }
    // The left operand starts the result, which then takes each further
    // operand's elements (9.2.5).
    const auto& operands = source.operands;
    const auto result = allocate_container_register(profile->type);
    if (hir_vhdl_shaped_value_profile(operands.front())) {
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
        const auto fill = load_constant(profile->element_default,
            profile->element_domain);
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
        if (hir_vhdl_shaped_value_profile(operands[index])) {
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
    return std::pair { result, std::move(*profile) };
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
    // An integer value that does not fold (`constant len : integer :=
    // p'length`) keeps the value it had when the declaration was elaborated,
    // whatever it was computed from changes later.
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
    return effective && !composite
        && effective->domain == semantic::vhdl::ValueDomain::integer
        && std::ranges::none_of(effective->constraints,
            [](const semantic::vhdl::RangeConstraint& constraint) {
                return constraint.kind
                    == semantic::vhdl::RangeKind::array_index;
            })
        && !hir_constant_integer(*declaration.initializer);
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
    if (source.kind == semantic::vhdl::ExpressionKind::call
        && source.marker == support::ExpressionMarker::vhdl_dereference
        && source.operands.size() == 1U) {
        handle = source.operands.front();
    } else if (prefix && source.kind == semantic::vhdl::ExpressionKind::name) {
        handle = expression_id;
    } else {
        return nullptr;
    }
    // A prefix's expression subtype may already be the designated one; its
    // declaration names the access type.
    const semantic::vhdl::TypeDefinition* type { };
    if (const auto subtype = hir_vhdl_expression_subtype(*handle)) {
        type = hir_vhdl_access_type_definition(*subtype);
    }
    for (const auto declaration :
        { hir_target_declaration(*handle), hir_referenced_declaration(*handle) }) {
        if (type != nullptr || !declaration) {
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
    const HirVhdlShapedLocal& local, const frontend::SourceSpan& span)
{
    HirVhdlShapedBound bound { local, std::nullopt, { } };
    // An element of a shaped record object (IEEE 1076-2008 8.3): read from
    // the record's aggregate container, whose index register is ignored,
    // and written back by store_hir_vhdl_shaped.
    if (local.record_container) {
        bound.local.container = allocate_container_register(
            local.profile.type);
        bound.local.record_container.reset();
        bound.handle = load_integer(0, 32U, frontend::ValueDomain::Bit2);
        bound.heap_objects = *local.record_container;
        process_.operations.emplace_back(ContainerElementRead {
            bound.local.container, *local.record_container, *bound.handle,
            false, local.heap_members });
        return bound;
    }
    if ((!local.heap_handle && !local.heap_handle_declaration)
        || local.access_type == nullptr) {
        return bound;
    }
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
    process_.operations.emplace_back(ContainerElementRead {
        bound.local.container, heap->objects, *handle, false,
        local.heap_members });
    return bound;
}

void Lowerer::store_hir_vhdl_shaped(const HirVhdlShapedBound& bound)
{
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
    const auto fill = load_constant(profile.element_default,
        profile.element_domain);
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
            return lower_hir_expression(*source, width);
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
        }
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

} // namespace fsim::elaboration
