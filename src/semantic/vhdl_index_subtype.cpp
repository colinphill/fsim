// SPDX-License-Identifier: Apache-2.0

#include "vhdl_index_subtype.hpp"

#include "fsim/semantic/compiled_design.hpp"
#include "fsim/semantic/vhdl_native_identity.hpp"
#include "fsim/semantic/vhdl_standard_declaration.hpp"
#include "fsim/semantic/vhdl_subtype_marks.hpp"
#include "fsim/support/vhdl_standard_declaration.hpp"

#include <algorithm>
#include <bit>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <utility>
#include <vector>

namespace fsim::semantic {
namespace {

using support::StandardDeclaration;
using vhdl_range::ArrayRange;
using vhdl_range::IndexSubtype;

/// A subtype or alias chain longer than this is a cycle.
constexpr std::size_t maximum_chain = 64U;

/// The STD.STANDARD array type (16.3) of a builtin identity.
[[nodiscard]] constexpr StandardDeclaration standard_array_row(
    const vhdl::BuiltinTypeIdentity identity) noexcept
{
    using Identity = vhdl::BuiltinTypeIdentity;
    switch (identity) {
    case Identity::std_standard_string: return StandardDeclaration::string;
    case Identity::std_standard_bit_vector: return StandardDeclaration::bit_vector;
    case Identity::std_standard_boolean_vector: return StandardDeclaration::boolean_vector;
    case Identity::std_standard_integer_vector: return StandardDeclaration::integer_vector;
    case Identity::std_standard_real_vector: return StandardDeclaration::real_vector;
    case Identity::std_standard_time_vector: return StandardDeclaration::time_vector;
    default: return StandardDeclaration::none;
    }
}

[[nodiscard]] StandardDeclaration standard_mark(const vhdl::SubtypeIndication& subtype)
{
    if (subtype.written_type_mark
        && subtype.written_type_mark->standard != StandardDeclaration::none) {
        return subtype.written_type_mark->standard;
    }
    return standard_declaration_of(subtype.provided_type)
        .value_or(StandardDeclaration::none);
}

/// `subtype`, then each subtype its type mark names in turn, down to the
/// first that is no subtype or alias of another.
template <typename Visit>
void walk_subtype_chain(const SpecializedHirUnit& unit,
    const vhdl::SubtypeIndication& subtype, const Visit& visit)
{
    const auto* current = &subtype;
    for (std::size_t depth { }; depth < maximum_chain; ++depth) {
        visit(*current);
        const auto type = current->type_mark.target.valid()
            ? unit.find_type(current->type_mark.target) : std::nullopt;
        if (!type || type->vhdl == nullptr
            || (type->vhdl->form != vhdl::TypeForm::subtype
                && type->vhdl->form != vhdl::TypeForm::alias)) {
            return;
        }
        current = &type->vhdl->base;
    }
}

/// The array type of STD.STANDARD, which has no type definition here, a
/// chain of subtypes and aliases ends at.
[[nodiscard]] StandardDeclaration standard_array(
    const SpecializedHirUnit& unit, const vhdl::SubtypeIndication& array)
{
    const vhdl::SubtypeIndication* terminal { };
    walk_subtype_chain(unit, array,
        [&](const vhdl::SubtypeIndication& subtype) { terminal = &subtype; });
    if (terminal->type_mark.target.valid()) {
        return StandardDeclaration::none;
    }
    const auto row = standard_mark(*terminal);
    return row != StandardDeclaration::none
        ? row : standard_array_row(terminal->builtin_type);
}

class IndexSubtypes {
public:
    IndexSubtypes(const SpecializedHirUnit& unit, const VhdlRangeEvaluator& evaluate)
        : unit_ { unit }
        , evaluate_ { evaluate }
    {
    }

    /// The range of the discrete subtype an index subtype mark denotes.
    [[nodiscard]] std::optional<IndexSubtype> of_mark(const vhdl::Name& mark) const
    {
        if (mark.standard != StandardDeclaration::none) {
            return of_standard(mark.standard);
        }
        const auto declaration = mark.selected ? unit_.find_declaration(*mark.selected)
                                               : std::nullopt;
        if (!declaration || declaration->vhdl == nullptr) {
            return std::nullopt;
        }
        if (declaration->vhdl->subtype) {
            return of_subtype(*declaration->vhdl->subtype, 0U);
        }
        return declaration->vhdl->declared_type
            ? of_type(*declaration->vhdl->declared_type, 0U)
            : std::nullopt;
    }

    [[nodiscard]] std::optional<IndexSubtype> of_array(
        const vhdl::SubtypeIndication& array,
        const std::optional<std::size_t> position) const
    {
        const auto* const definition = array.type_mark.target.valid()
            ? vhdl_base_type_definition(unit_, array.type_mark.target)
            : nullptr;
        if (definition == nullptr) {
            return of_standard(vhdl::standard_array_index(standard_array(unit_, array)));
        }
        if (definition->form != vhdl::TypeForm::array
            || (position ? *position >= definition->array_dimensions.size()
                         : definition->array_dimensions.size() != 1U)) {
            return std::nullopt;
        }
        const auto& dimension = definition->array_dimensions[position.value_or(0U)];
        // A constrained array definition's index subtype is the one its
        // discrete range defines (5.3.2.1).
        if (dimension.implied_index_subtype) {
            return dimension.constraint
                ? constrained(*dimension.constraint, integer_type())
                : std::nullopt;
        }
        return of_mark(dimension.index_subtype);
    }

private:
    [[nodiscard]] static IndexSubtype whole(
        const std::int64_t low, const std::int64_t high,
        const bool enumeration = false) noexcept
    {
        return { low, high, low, high, false, low, high, enumeration };
    }

    [[nodiscard]] IndexSubtype integer_type() const
    {
        return unit_.design().vhdl_wide_integer()
            ? whole(std::numeric_limits<std::int64_t>::min(),
                  std::numeric_limits<std::int64_t>::max())
            : whole(std::numeric_limits<std::int32_t>::min(),
                  std::numeric_limits<std::int32_t>::max());
    }

    /// A discrete type or subtype of STD.STANDARD (16.3).
    [[nodiscard]] std::optional<IndexSubtype> of_standard(
        const StandardDeclaration declaration) const
    {
        auto integer = integer_type();
        switch (declaration) {
        case StandardDeclaration::integer:
            return integer;
        case StandardDeclaration::natural:
            integer.left = integer.minimum = 0;
            return integer;
        case StandardDeclaration::positive:
            integer.left = integer.minimum = 1;
            return integer;
        case StandardDeclaration::boolean:
        case StandardDeclaration::bit:
            return whole(0, 1, true);
        case StandardDeclaration::severity_level:
            return whole(0, 3, true);
        case StandardDeclaration::character:
            return whole(0, 255, true);
        default:
            return std::nullopt;
        }
    }

    /// The subtype `range` gives a type whose values `type` describes. No
    /// value belongs to a null range (its minimum exceeds its maximum).
    [[nodiscard]] std::optional<IndexSubtype> constrained(
        const vhdl::RangeConstraint& range, const IndexSubtype& type) const
    {
        const auto known = evaluate_(range);
        if (!known) {
            return std::nullopt;
        }
        return IndexSubtype { known->left, known->right,
            known->descending ? known->right : known->left,
            known->descending ? known->left : known->right,
            known->descending, type.base_minimum, type.base_maximum, type.enumeration };
    }

    [[nodiscard]] std::optional<IndexSubtype> of_subtype(
        const vhdl::SubtypeIndication& subtype, const std::size_t depth) const
    {
        if (depth > maximum_chain) {
            return std::nullopt;
        }
        const auto type = subtype.type_mark.target.valid()
            ? of_type(subtype.type_mark.target, depth + 1U)
            : of_standard(standard_mark(subtype));
        // (A discrete subtype has at most one constraint, a range: 5.2.1.)
        if (subtype.constraints.empty()) {
            return type;
        }
        return constrained(subtype.constraints.front(), type ? *type : integer_type());
    }

    [[nodiscard]] std::optional<IndexSubtype> of_type(
        const TypeId id, const std::size_t depth) const
    {
        const auto type = unit_.find_type(id);
        if (!type || type->vhdl == nullptr) {
            return std::nullopt;
        }
        const auto& definition = *type->vhdl;
        if (definition.form == vhdl::TypeForm::enumeration) {
            if (definition.enumeration_literals.empty()) {
                return std::nullopt;
            }
            return whole(0, static_cast<std::int64_t>(
                                definition.enumeration_literals.size() - 1U), true);
        }
        if (definition.form == vhdl::TypeForm::subtype
            || definition.form == vhdl::TypeForm::alias) {
            return definition.scalar_range
                ? constrained(*definition.scalar_range,
                      of_subtype(definition.base, depth).value_or(integer_type()))
                : of_subtype(definition.base, depth);
        }
        return definition.scalar_range
            ? constrained(*definition.scalar_range, integer_type())
            : std::nullopt;
    }

    const SpecializedHirUnit& unit_;
    const VhdlRangeEvaluator& evaluate_;
};

} // namespace

vhdl_range::OperatorResultForm vhdl_operator_result_form(
    const VhdlNativeIntrinsic* const callee, const bool scalar_operand) noexcept
{
    using vhdl_range::OperatorResultForm;
    if (callee == nullptr) {
        return OperatorResultForm::operand;
    }
    using Name = VhdlNativeName;
    const auto name = callee->name;
    const bool shift = name == Name::op_sll || name == Name::op_srl || name == Name::op_sla
        || name == Name::op_sra || name == Name::op_rol || name == Name::op_ror;
    switch (callee->package_id) {
    case VhdlNativePackage::ieee_std_logic_1164:
        return OperatorResultForm::one_up;
    case VhdlNativePackage::ieee_numeric_std:
        return scalar_operand ? OperatorResultForm::one_up
            : shift ? OperatorResultForm::numeric : OperatorResultForm::zero_down;
    case VhdlNativePackage::ieee_numeric_bit:
        return scalar_operand ? OperatorResultForm::operand
            : shift ? OperatorResultForm::numeric : OperatorResultForm::zero_down;
    default:
        return OperatorResultForm::operand;
    }
}

std::optional<vhdl_range::OperatorResultForm> vhdl_function_result_form(
    const VhdlNativeIntrinsic& callee, const VhdlOperatorOperands operands) noexcept
{
    using vhdl_range::OperatorResultForm;
    using Name = VhdlNativeName;
    using Package = VhdlNativePackage;
    // (The _UNSIGNED packages convert the value of NUMERIC_STD's and
    // NUMERIC_BIT's functions.)
    const bool numeric = callee.package_id == Package::ieee_numeric_std
        || callee.package_id == Package::ieee_numeric_bit
        || vhdl_unsigned_vector_callee(&callee);
    // STD_LOGIC_ARITH's results are LENGTH - 1 downto 0; those of
    // STD_LOGIC_SIGNED and STD_LOGIC_UNSIGNED have the range of their only
    // vector operand.
    const bool arith = callee.package_id == Package::ieee_std_logic_arith;
    const bool synopsys = arith
        || callee.package_id == Package::ieee_std_logic_signed
        || callee.package_id == Package::ieee_std_logic_unsigned;
    const bool logic = callee.package_id == Package::ieee_std_logic_1164;
    switch (callee.name) {
    case Name::to_x01:
    case Name::to_x01z:
    case Name::to_ux01:
        // (NUMERIC_STD's convert the value of STD_LOGIC_1164's.)
        return numeric || logic ? std::optional { OperatorResultForm::one_up }
                                : std::nullopt;
    case Name::to_01:
        return numeric ? std::optional { OperatorResultForm::numeric }
            : logic ? std::optional { OperatorResultForm::zero_down } : std::nullopt;
    case Name::to_bitvector:
    case Name::to_stdlogicvector:
    case Name::to_stdulogicvector:
        return logic ? std::optional { OperatorResultForm::zero_down } : std::nullopt;
    case Name::to_unsigned:
    case Name::to_signed:
    case Name::resize:
    case Name::shift_left:
    case Name::shift_right:
    case Name::rotate_left:
    case Name::rotate_right:
    case Name::minimum:
    case Name::maximum:
        return numeric ? std::optional { OperatorResultForm::numeric } : std::nullopt;
    case Name::op_abs:
        // (STD_LOGIC_ARITH's gives its operand or 0 - operand.)
        if (arith) {
            return std::nullopt;
        }
        [[fallthrough]];
    case Name::op_plus:
    case Name::op_minus:
        if (synopsys) {
            return (arith ? operands == VhdlOperatorOperands::unary
                            && callee.name == Name::op_plus
                          : operands != VhdlOperatorOperands::arrays)
                ? OperatorResultForm::operand : OperatorResultForm::zero_down;
        }
        return numeric ? std::optional { OperatorResultForm::numeric } : std::nullopt;
    case Name::op_times:
        if (synopsys) {
            return OperatorResultForm::zero_down;
        }
        return numeric ? std::optional { OperatorResultForm::numeric } : std::nullopt;
    case Name::shl:
    case Name::shr:
    case Name::conv_unsigned:
    case Name::conv_signed:
    case Name::conv_std_logic_vector:
    case Name::ext:
    case Name::sxt:
        return synopsys ? std::optional { OperatorResultForm::zero_down } : std::nullopt;
    case Name::op_divide:
    case Name::op_rem:
    case Name::op_mod:
        return numeric ? std::optional { OperatorResultForm::numeric } : std::nullopt;
    case Name::sense:
    case Name::drive:
    case Name::std_logic_vectortobit_vector:
    case Name::std_ulogic_vectortobit_vector:
        return callee.package_id == Package::ieee_std_logic_misc
            ? std::optional { OperatorResultForm::zero_down } : std::nullopt;
    default:
        return std::nullopt;
    }
}

std::optional<vhdl::SubtypeIndication> vhdl_operator_value_subtype(
    const SpecializedHirUnit& unit, const vhdl::Expression& expression,
    const VhdlNativeIntrinsic* const native)
{
    using Kind = vhdl::TypeIdentity::Kind;
    // The predefined MINIMUM and MAXIMUM are operations of their type (5.3.2.4).
    const bool extremum = vhdl_predefined_extremum(expression).has_value();
    const bool call = expression.kind == vhdl::ExpressionKind::call && !extremum;
    if (extremum ? !expression.type
            : call ? native == nullptr || !vhdl_function_result_form(*native)
             : (expression.kind != vhdl::ExpressionKind::unary
                   && expression.kind != vhdl::ExpressionKind::binary)
                || (native == nullptr
                    && vhdl::applied_operator(expression).application
                        != vhdl::OperatorApplication::predefined)) {
        return std::nullopt;
    }
    // (The packages' functions of one element, `to_x01(s(0))`, have a scalar
    // subtype of their own.)
    if (expression.type.kind == Kind::standard) {
        return call && vhdl::standard_array_element(expression.type.standard)
                    == StandardDeclaration::none
            ? std::nullopt
            : std::optional { vhdl::standard_subtype(expression.type.standard) };
    }
    const auto type = expression.type.kind == Kind::declared
        ? unit.find_type(expression.type.declared) : std::nullopt;
    if (!type || type->vhdl == nullptr) {
        return std::nullopt;
    }
    if (const auto* const base = call
            ? vhdl_base_type_definition(unit, expression.type.declared) : nullptr;
        call && (base == nullptr || base->form != vhdl::TypeForm::array)) {
        return std::nullopt;
    }
    vhdl::SubtypeIndication value;
    value.type_mark.target = expression.type.declared;
    value.type_mark.spelling = type->vhdl->name;
    return value;
}

namespace {

// The subtype a mark of the compiler-served STD.REFLECTION denotes: its INDEX
// types are integer ranges and TYPE_CLASS an enumeration of literal positions
// (IEEE 1076-2019 16.12.2, 16.12.3.2); none for its other types.
[[nodiscard]] std::optional<vhdl::SubtypeIndication> served_type_subtype(const vhdl::Name& mark)
{
    using Reflection = support::VhdlReflectionMember;
    switch (mark.served_member) {
    case Reflection::index:
        return vhdl::standard_subtype(StandardDeclaration::integer);
    case Reflection::natural_index:
        return vhdl::standard_subtype(StandardDeclaration::natural);
    case Reflection::positive_index:
    case Reflection::dimension:
        return vhdl::standard_subtype(StandardDeclaration::positive);
    default:
        break;
    }
    if (support::vhdl_reflection_base_type(mark.served_member) != Reflection::type_class) {
        return std::nullopt;
    }
    vhdl::SubtypeIndication subtype;
    subtype.type_mark.spelling = mark.spelling;
    subtype.written_type_mark = mark;
    subtype.domain = vhdl::ValueDomain::bit2;
    subtype.executable_width = static_cast<std::uint64_t>(std::bit_width(
        static_cast<std::uint64_t>(
            support::vhdl_reflection_declaration(Reflection::class_protected).position)));
    return subtype;
}

} // namespace

std::optional<vhdl::SubtypeIndication> vhdl_marked_value_subtype(
    const SpecializedHirUnit& unit, const CompiledDesignResolver& resolver,
    const ExpressionId expression_id)
{
    const auto expression = unit.find_expression(expression_id);
    if (!expression || expression->vhdl == nullptr
        || expression->vhdl->kind != vhdl::ExpressionKind::call
        || expression->vhdl->operands.size() != 1U) {
        return std::nullopt;
    }
    const auto& source = *expression->vhdl;
    const bool qualified = source.marker == support::ExpressionMarker::vhdl_qualified;
    if (!qualified && source.interpretation != vhdl::Interpretation::conversion
        && source.interpretation != vhdl::Interpretation::none) {
        return std::nullopt;
    }
    const auto* const mark = qualified
        ? (source.qualified_type_mark ? &*source.qualified_type_mark : nullptr)
        : (source.referenced_name ? &*source.referenced_name : nullptr);
    const auto resolved = resolver.resolve_expression_name(
        expression_id, is_vhdl_type_declaration);
    auto selected = resolved.unique();
    if (!selected && mark != nullptr && mark->selected) {
        // A type declared in a process or subprogram is the one the mark's
        // analysis selected (12.3).
        const auto local = unit.find_declaration(*mark->selected);
        if (local && local->vhdl != nullptr
            && local->vhdl->form == vhdl::DeclarationForm::type) {
            selected = mark->selected;
        }
    }
    if (const auto declaration = selected ? unit.find_declaration(*selected) : std::nullopt;
        declaration && declaration->vhdl != nullptr) {
        auto subtype = declaration->vhdl->subtype
            ? *declaration->vhdl->subtype : vhdl::SubtypeIndication { };
        if (declaration->vhdl->declared_type) {
            subtype.type_mark.target = *declaration->vhdl->declared_type;
            subtype.type_mark.spelling = declaration->vhdl->name;
        }
        return subtype;
    }
    if (mark == nullptr) {
        return std::nullopt;
    }
    if (mark->entity == vhdl::NameEntity::served
        && mark->served_member != support::VhdlReflectionMember::none) {
        return served_type_subtype(*mark);
    }
    if (mark->standard == StandardDeclaration::none) {
        return std::nullopt;
    }
    auto subtype = vhdl::standard_subtype(mark->standard);
    subtype.written_type_mark = *mark;
    return subtype;
}

std::optional<ArrayRange> vhdl_stored_range(const vhdl::RangeConstraint& range)
{
    return range.left && range.right && !range.direction_from_bounds
        ? std::optional { vhdl_range::slice(*range.left, *range.right, range.descending) }
        : std::nullopt;
}

std::optional<IndexSubtype> vhdl_array_index_subtype(const SpecializedHirUnit& unit,
    const vhdl::SubtypeIndication& array, const VhdlRangeEvaluator& evaluate,
    const std::optional<std::size_t> dimension)
{
    return IndexSubtypes { unit, evaluate }.of_array(array, dimension);
}

vhdl::SubtypeIndication vhdl_open_array_subtype(
    const SpecializedHirUnit& unit, vhdl::SubtypeIndication array)
{
    const vhdl::SubtypeIndication* constrained { };
    walk_subtype_chain(unit, array, [&](const vhdl::SubtypeIndication& subtype) {
        if (!vhdl::index_ranges(subtype.constraints).empty()) {
            constrained = &subtype;
        }
    });
    if (constrained != nullptr && constrained != &array) {
        array.type_mark = constrained->type_mark;
        array.written_type_mark = constrained->written_type_mark;
        array.builtin_type = constrained->builtin_type;
        array.provided_type = constrained->provided_type;
    }
    // An array type declared with its index ranges has no name for the type
    // without them (5.3.2.1): the ranges of its other values are not known.
    if (const auto* const definition = array.type_mark.target.valid()
            ? vhdl_base_type_definition(unit, array.type_mark.target)
            : nullptr;
        definition != nullptr && definition->form == vhdl::TypeForm::array
        && !definition->array_dimensions.empty()
        && std::ranges::none_of(definition->array_dimensions,
            [](const vhdl::ArrayDimension& dimension) { return dimension.unconstrained; })) {
        return vhdl::with_unknown_index_ranges(
            std::move(array), definition->array_dimensions.size());
    }
    return vhdl::without_index_range(std::move(array));
}

vhdl::SubtypeIndication vhdl_constrained_member_subtype(
    const SpecializedHirUnit& unit, const vhdl::SubtypeIndication& owner,
    vhdl::SubtypeIndication member, const std::string_view step)
{
    std::vector<const vhdl::SubtypeIndication*> owners;
    walk_subtype_chain(unit, owner, [&](const vhdl::SubtypeIndication& subtype) {
        if (!subtype.element_constraints.empty()) {
            owners.push_back(&subtype);
        }
    });
    for (auto next = owners.rbegin(); next != owners.rend(); ++next) {
        member = vhdl::constrained_element_subtype(**next, step, std::move(member));
    }
    return member;
}

std::optional<vhdl::SubtypeIndication> vhdl_array_element_subtype(
    const SpecializedHirUnit& unit, const vhdl::SubtypeIndication& array)
{
    const auto* const definition = array.type_mark.target.valid()
        ? vhdl_base_type_definition(unit, array.type_mark.target)
        : nullptr;
    if (definition != nullptr && definition->form == vhdl::TypeForm::array
        && definition->element_subtype) {
        return vhdl_constrained_member_subtype(unit, array, *definition->element_subtype);
    }
    const auto element = vhdl::standard_array_element(standard_array(unit, array));
    return element != StandardDeclaration::none
        ? std::optional { vhdl::standard_subtype(element) }
        : std::nullopt;
}

bool vhdl_unsigned_vector_callee(const VhdlNativeIntrinsic* const callee) noexcept
{
    return callee != nullptr
        && (callee->package_id == VhdlNativePackage::ieee_numeric_std_unsigned
            || callee->package_id == VhdlNativePackage::ieee_numeric_bit_unsigned);
}

bool vhdl_numeric_array(
    const SpecializedHirUnit& unit, const vhdl::SubtypeIndication& subtype)
{
    const auto* const entry = subtype.type_mark.target.valid()
        ? vhdl_native_type_of(unit, subtype.type_mark.target) : nullptr;
    switch (entry != nullptr ? vhdl_native_provided_type(*entry) : subtype.provided_type) {
    case vhdl::ProvidedType::numeric_std_unsigned:
    case vhdl::ProvidedType::numeric_std_signed:
    case vhdl::ProvidedType::numeric_bit_unsigned:
    case vhdl::ProvidedType::numeric_bit_signed:
    case vhdl::ProvidedType::std_logic_arith_unsigned:
    case vhdl::ProvidedType::std_logic_arith_signed:
        return true;
    default:
        return false;
    }
}

std::optional<vhdl::ValueDomain> vhdl_array_value_domain(
    const SpecializedHirUnit& unit, const CompiledDesignResolver& resolver,
    const vhdl::SubtypeIndication& array)
{
    const auto element = vhdl_array_element_subtype(unit, array);
    const auto effective = element ? resolver.effective_vhdl_subtype(*element, ScopeId { }) : std::nullopt;
    if (!effective || effective->domain == vhdl::ValueDomain::unknown) {
        return std::nullopt;
    }
    // An array of STRING values is a composite of their characters' bits.
    return effective->domain == vhdl::ValueDomain::string
        ? vhdl::ValueDomain::bit2 : effective->domain;
}

} // namespace fsim::semantic
