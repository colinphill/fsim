// SPDX-License-Identifier: Apache-2.0

#include "vhdl_index_subtype.hpp"

#include "fsim/semantic/compiled_design.hpp"
#include "fsim/semantic/vhdl_standard_declaration.hpp"
#include "fsim/semantic/vhdl_subtype_marks.hpp"
#include "fsim/support/vhdl_standard_declaration.hpp"

#include <cstddef>
#include <cstdint>
#include <limits>

namespace fsim::semantic {
namespace {

using support::StandardDeclaration;
using vhdl_range::ArrayRange;
using vhdl_range::IndexSubtype;

/// A subtype or alias chain longer than this is a cycle.
constexpr std::size_t maximum_chain = 64U;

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
            return of_standard(vhdl::standard_array_index(standard_array(array)));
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

    [[nodiscard]] static StandardDeclaration standard_mark(
        const vhdl::SubtypeIndication& subtype)
    {
        if (subtype.written_type_mark
            && subtype.written_type_mark->standard != StandardDeclaration::none) {
            return subtype.written_type_mark->standard;
        }
        return standard_declaration_of(subtype.provided_type)
            .value_or(StandardDeclaration::none);
    }

    /// The array type of STD.STANDARD, which has no type definition here, a
    /// chain of subtypes and aliases ends at.
    [[nodiscard]] StandardDeclaration standard_array(
        const vhdl::SubtypeIndication& array) const
    {
        const auto* terminal = &array;
        for (std::size_t depth { };
             terminal->type_mark.target.valid() && depth < maximum_chain; ++depth) {
            const auto type = unit_.find_type(terminal->type_mark.target);
            if (!type || type->vhdl == nullptr) {
                return StandardDeclaration::none;
            }
            terminal = &type->vhdl->base;
        }
        const auto row = standard_mark(*terminal);
        if (row != StandardDeclaration::none
            || !vhdl::is_standard_array_builtin(terminal->builtin_type)) {
            return row;
        }
        return terminal->builtin_type == vhdl::BuiltinTypeIdentity::std_standard_string
            ? StandardDeclaration::string
            : StandardDeclaration::bit_vector;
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
            : shift ? OperatorResultForm::shifted : OperatorResultForm::zero_down;
    case VhdlNativePackage::ieee_numeric_bit:
        return scalar_operand ? OperatorResultForm::operand
            : shift ? OperatorResultForm::shifted : OperatorResultForm::zero_down;
    default:
        return OperatorResultForm::operand;
    }
}

std::optional<vhdl::SubtypeIndication> vhdl_operator_value_subtype(
    const SpecializedHirUnit& unit, const vhdl::Expression& expression,
    const VhdlNativeIntrinsic* const native)
{
    using Kind = vhdl::TypeIdentity::Kind;
    if ((expression.kind != vhdl::ExpressionKind::unary
            && expression.kind != vhdl::ExpressionKind::binary)
        || (native == nullptr
            && vhdl::applied_operator(expression).application
                != vhdl::OperatorApplication::predefined)) {
        return std::nullopt;
    }
    if (expression.type.kind == Kind::standard) {
        return vhdl::standard_subtype(expression.type.standard);
    }
    const auto type = expression.type.kind == Kind::declared
        ? unit.find_type(expression.type.declared) : std::nullopt;
    if (!type || type->vhdl == nullptr) {
        return std::nullopt;
    }
    vhdl::SubtypeIndication value;
    value.type_mark.target = expression.type.declared;
    value.type_mark.spelling = type->vhdl->name;
    return value;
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

} // namespace fsim::semantic
