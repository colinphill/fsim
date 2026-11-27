// SPDX-License-Identifier: Apache-2.0
#include "lowerer_internal.hpp"

#include <algorithm>
#include <array>
#include <bit>
#include <cctype>
#include <cmath>
#include <functional>
#include <limits>
#include <span>
#include <string>

namespace fsim::elaboration {
using namespace runtime::simir;

namespace {

using Name = semantic::VhdlNativeName;

// A subtype of IEEE.FLOAT_PKG's FLOAT, by the identity analysis stamped on
// the type mark where it is written (12.3, 12.4): a type that only spells like
// FLOAT is another type.
bool float_subtype_name(const semantic::vhdl::SubtypeIndication& subtype)
{
    return subtype.provided_type == semantic::vhdl::ProvidedType::ieee_float;
}

// A FLOAT subtype by the native declaration on the mark's subtype chain (6.3:
// `subtype num_type is float32` is one), else by the type identity stamped
// where the mark is written.
bool float_subtype_of(const semantic::SpecializedHirUnit& unit,
    const semantic::vhdl::SubtypeIndication& subtype)
{
    if (subtype.type_mark.target.valid()) {
        if (const auto* const entry = semantic::vhdl_native_type_of(
                unit, subtype.type_mark.target)) {
            return semantic::vhdl_native_provided_type(*entry)
                == semantic::vhdl::ProvidedType::ieee_float;
        }
    }
    return float_subtype_name(subtype);
}

// The native declarations (by identity, never by spelling) whose result is a
// binary32 FLOAT.
bool float_result_name(const Name name)
{
    switch (name) {
    case Name::to_float:
    case Name::to_float32:
    case Name::zerofp:
    case Name::neg_zerofp:
    case Name::nanfp:
    case Name::qnanfp:
    case Name::pos_inffp:
    case Name::neg_inffp:
    case Name::add:
    case Name::subtract:
    case Name::multiply:
    case Name::divide:
    case Name::sqrt:
    case Name::resize:
    case Name::copysign:
    case Name::scalb:
    case Name::nextafter:
    case Name::reciprocal:
    case Name::dividebyp2:
    case Name::mac:
    case Name::remainder:
    case Name::modulo:
    case Name::maximum:
    case Name::minimum:
        return true;
    default:
        return false;
    }
}

bool float_constant_name(const Name name)
{
    return name == Name::zerofp || name == Name::neg_zerofp
        || name == Name::nanfp || name == Name::qnanfp
        || name == Name::pos_inffp || name == Name::neg_inffp;
}

bool boolean_result_name(const Name name)
{
    switch (name) {
    case Name::finite:
    case Name::isnan:
    case Name::unordered:
    case Name::is_negative:
    case Name::eq:
    case Name::ne:
    case Name::lt:
    case Name::le:
    case Name::gt:
    case Name::ge:
        return true;
    default:
        return false;
    }
}

bool packed_result_name(const Name name)
{
    return name == Name::to_slv || name == Name::to_stdlogicvector
        || name == Name::to_sulv || name == Name::to_stdulogicvector;
}

// TO_UFIXED / TO_SFIXED (arg : UNRESOLVED_float, ...) (float_generic_pkg
// :511-567): the native is the float package's own, so a call reaching it has
// a FLOAT argument.
bool fixed_result_name(const Name name)
{
    return name == Name::to_ufixed || name == Name::to_sfixed;
}

// to_integer and the INTEGER form of logb.
bool integer_result_name(const Name name)
{
    return name == Name::to_integer || name == Name::logb;
}

// classfp returns valid_fpstate, an ordinary enumeration of eleven literals
// (float_generic_pkg :156-167), held as its position in four bits.
bool enumeration_result_name(const Name name)
{
    return name == Name::classfp;
}

// The SIGNED overload of logb (:4690-4699): decided by the declared return
// type of the resolved callee (through subprogram aliases), never by the text
// of its key; the other overload returns INTEGER.
bool logb_signed_form(const semantic::SpecializedHirUnit& unit,
    std::optional<semantic::DeclarationId> id)
{
    for (std::size_t steps = 0; id && steps < 16U; ++steps) {
        const auto declaration = unit.find_declaration(*id);
        if (!declaration || declaration->vhdl == nullptr) {
            return false;
        }
        if (declaration->vhdl->callable
            && declaration->vhdl->callable->return_type) {
            return declaration->vhdl->callable->return_type->provided_type
                == semantic::vhdl::ProvidedType::numeric_std_signed;
        }
        const auto& target = declaration->vhdl->alias_target;
        id = target ? target->selected : std::nullopt;
    }
    return false;
}

// The operators of the floating types, by the operator symbol of the node
// (IEEE 1076-2019 9.2; gate BD2 E7.1): the callee is the float_generic_pkg
// operator (checked separately), so the symbol only selects within it.
bool float_arithmetic_operator(const support::VhdlOperator op)
{
    return op == support::VhdlOperator::plus
        || op == support::VhdlOperator::minus
        || support::is_multiplying(op);
}

bool float_relational_operator(const support::VhdlOperator op)
{
    return support::is_relational(op);
}

bool float_unary_operator(const support::VhdlOperator op)
{
    return op == support::VhdlOperator::minus
        || op == support::VhdlOperator::abs;
}

// E2 F2c: the trailing arguments round_style, guard, check_error and
// denormalize of a float_generic_pkg subprogram (G.5), or the generics
// float_round_style, float_guard_bits, float_check_error and
// float_denormalize of its package instance when a call leaves one out
// (float_generic_pkg.vhdl :76-83). round is the position of the round_type
// literal: round_nearest 0, round_inf 1, round_neginf 2, round_zero 3.
struct FloatStyle {
    std::int64_t round { 0 };
    std::int64_t guard { 3 };
    bool check_error { true };
    bool denormalize { true };

    // The profile the host-double lowering implements: round_nearest, three
    // guard bits, error checking and denormalisation on.
    [[nodiscard]] bool is_default() const noexcept
    {
        return round == 0 && guard == 3 && check_error && denormalize;
    }
};

// The formal positions (in the callee's formal list, float_generic_pkg.vhdl
// :198-290, :347-600, :820-852) of the style arguments of a native
// subprogram; -1 for an argument the subprogram does not declare.
struct FloatStylePositions {
    int round { -1 };
    int guard { -1 };
    int check_error { -1 };
    int denormalize { -1 };
};

FloatStylePositions float_style_positions(const Name name,
    const bool size_res_form, const bool real_argument)
{
    switch (name) {
    case Name::add:
    case Name::subtract:
    case Name::multiply:
    case Name::divide:
    case Name::remainder:
    case Name::modulo:
    case Name::dividebyp2:
        return { 2, 3, 4, 5 };
    case Name::mac:
        return { 3, 4, 5, 6 };
    case Name::reciprocal:
    case Name::sqrt:
        return { 1, 2, 3, 4 };
    case Name::to_float:
        // (arg, exponent_width, fraction_width, round_style[, denormalize])
        // or (arg, size_res, round_style[, denormalize]); only the REAL
        // form has denormalize.
        if (size_res_form) {
            return { 2, -1, -1, real_argument ? 3 : -1 };
        }
        return { 3, -1, -1, real_argument ? 4 : -1 };
    case Name::to_integer:
        return { 1, -1, 2, -1 };
    case Name::to_real:
        return { -1, -1, 1, 2 };
    case Name::classfp:
        return { -1, -1, 1, -1 };
    case Name::scalb:
        return { 2, -1, 3, 4 };
    case Name::nextafter:
        return { -1, -1, 2, 3 };
    case Name::eq:
    case Name::ne:
    case Name::lt:
    case Name::le:
    case Name::gt:
    case Name::ge:
        return { -1, -1, 2, 3 };
    default:
        return { };
    }
}

// The largest number of guard bits the body's integer algorithm of a
// subprogram is lowered for: the intermediate fractions are 64-bit
// registers (a value of more bits is a FSIM-ELAB-VHFLT-001 error, never a
// silent narrowing); -1 for a subprogram without guard bits.
std::int64_t float_guard_limit(const Name name, const support::VhdlOperator op)
{
    if (op != support::VhdlOperator::none) {
        if (op == support::VhdlOperator::times) {
            return 23;
        }
        if (op == support::VhdlOperator::divide) {
            return 15;
        }
        return 24;
    }
    switch (name) {
    case Name::add:
    case Name::subtract:
    case Name::remainder:
    case Name::modulo:
        return 24;
    case Name::multiply:
    case Name::mac:
        return 23;
    case Name::divide:
        return 15;
    case Name::reciprocal:
        return 8;
    case Name::sqrt:
        return 4;
    default:
        return -1;
    }
}

} // namespace

bool Lowerer::hir_vhdl_float_subtype(
    const semantic::vhdl::SubtypeIndication& subtype)
{
    return float_subtype_name(subtype);
}

const semantic::VhdlNativeIntrinsic* Lowerer::hir_vhdl_template_native(
    const semantic::ExpressionId expression_id,
    const semantic::VhdlNativePackage package) const
{
    const auto* const native = hir_vhdl_native_callee(expression_id);
    return native != nullptr && native->package_id == package ? native
                                                              : nullptr;
}

std::string Lowerer::hir_vhdl_template_name(
    const semantic::ExpressionId expression_id,
    const semantic::VhdlNativePackage package) const
{
    const auto* const native
        = hir_vhdl_template_native(expression_id, package);
    return native != nullptr
        ? std::string { semantic::vhdl_native_designator(*native) }
        : std::string { };
}

std::string Lowerer::hir_vhdl_template_instance_path(
    const semantic::ExpressionId expression_id) const
{
    auto declaration_id = hir_referenced_declaration(expression_id);
    // The callee's native declaration, through subprogram aliases, as
    // hir_vhdl_template_generic finds it; its scope is the instance's.
    std::optional<semantic::ScopeId> scope;
    for (std::size_t steps = 0; declaration_id && steps < 16U; ++steps) {
        const auto declaration
            = specialized_hir_unit_->find_declaration(*declaration_id);
        if (!declaration || declaration->vhdl == nullptr) {
            return { };
        }
        if (semantic::vhdl_native_of(*declaration->vhdl) != nullptr) {
            scope = declaration->vhdl->scope;
            break;
        }
        const auto& target = declaration->vhdl->alias_target;
        declaration_id = target ? target->selected : std::nullopt;
    }
    const auto& design = specialized_hir_unit_->design();
    const auto& scopes = design.semantics.scopes();
    if (!scope || !scope->valid() || scope->value() >= scopes.size()) {
        return { };
    }
    // Basic identifiers in lowercase; an extended identifier as written
    // (16.2.5).
    const auto element = [](std::string text) {
        if (!text.starts_with('\\')) {
            lowercase_ascii(text);
        }
        return text;
    };
    const auto unit = design.find_unit(scopes[scope->value()].unit);
    if (!unit || unit->vhdl == nullptr) {
        return { };
    }
    // A library-level instance (4.9, 13.1) is an instance unit: the callee
    // is a declaration of the copy in the unit's own scope, and the unit is
    // an element of the full path (16.2.5 full_path_instance_element,
    // package_simple_name), ":<library>:<unit name>:".
    if (unit->vhdl->package_instance) {
        return ":" + element(unit->vhdl->library) + ":"
            + element(unit->vhdl->name) + ":";
    }
    // A local instance (4.9): the callee is a declaration of the copy of
    // the uninstantiated package, whose region is the nested scope of the
    // package instantiation declaration in the region that holds it. That
    // declaration is an element of the full path to the instance, named by
    // its simple name (IEEE 1076-2019 16.2.5 full_path_instance_element
    // package_simple_name), so the path is that of any declaration of the
    // region followed by the instance's name and the closing leader.
    const auto& copy = scopes[scope->value()];
    if (!copy.parent) {
        return { };
    }
    const auto holders = design.vhdl_declarations_in_scope(*copy.parent);
    if (!holders) {
        return { };
    }
    for (const auto holder_id : *holders) {
        const auto holder = specialized_hir_unit_->find_declaration(holder_id);
        if (!holder || holder->vhdl == nullptr
            || holder->vhdl->form
                != semantic::vhdl::DeclarationForm::package_instance
            || holder->vhdl->nested_scope != scope) {
            continue;
        }
        const auto expression
            = specialized_hir_unit_->find_expression(expression_id);
        const auto use_scope = expression && expression->vhdl != nullptr
            ? expression->vhdl->scope
            : semantic::ScopeId { };
        const auto path = hir_vhdl_path_text(element(holder->vhdl->name),
            true, holder_id, std::nullopt, use_scope);
        return path ? *path + ":" : std::string { };
    }
    // The uninstantiated package itself: it has no instance path.
    return { };
}

std::optional<std::int64_t> Lowerer::hir_vhdl_template_generic(
    const semantic::ExpressionId expression_id,
    const std::string_view generic) const
{
    auto declaration_id = hir_referenced_declaration(expression_id);
    // The callee's native declaration, through subprogram aliases; its scope
    // is the package instance whose generic constants precede its items.
    std::optional<semantic::ScopeId> scope;
    semantic::VhdlNativePackage native_package { };
    for (std::size_t steps = 0; declaration_id && steps < 16U; ++steps) {
        const auto declaration
            = specialized_hir_unit_->find_declaration(*declaration_id);
        if (!declaration || declaration->vhdl == nullptr) {
            return std::nullopt;
        }
        if (const auto* const native
            = semantic::vhdl_native_of(*declaration->vhdl);
            native != nullptr) {
            scope = declaration->vhdl->scope;
            native_package = native->package_id;
            break;
        }
        const auto& target = declaration->vhdl->alias_target;
        declaration_id = target ? target->selected : std::nullopt;
    }
    if (!scope) {
        return std::nullopt;
    }
    // The instance's generic constants are the leading declarations of its
    // scope, one per generic of the template in the template's generic
    // order, each initialized with the instance's actual (or the template's
    // default where the generic map leaves it out). That holds for the copy
    // of the analyzed template an instantiation makes, local (the instance's
    // nested scope) or a library-level instance unit (the unit's own scope):
    // instantiate_vhdl_package copies the template's declarations in table
    // order, a formal generic constant becoming a constant whose initializer
    // is the actual or the default (4.9).
    // The generic is therefore found by its position in the template's
    // generic list, never by a lookup that could return one of several
    // homographs; the callee's native declaration (stamped on the template,
    // carried by the copy field for field) names the template package and
    // so the list.
    struct GenericPosition {
        std::string_view generic;
        std::size_t position;
    };
    static constexpr std::array<GenericPosition, 4U> fixed_generics { {
        { "fixed_round_style", 0U }, { "fixed_overflow_style", 1U },
        { "fixed_guard_bits", 2U }, { "no_warning", 3U } } };
    static constexpr std::array<GenericPosition, 7U> float_generics { {
        { "float_exponent_width", 0U }, { "float_fraction_width", 1U },
        { "float_round_style", 2U }, { "float_denormalize", 3U },
        { "float_check_error", 4U }, { "float_guard_bits", 5U },
        { "no_warning", 6U } } };
    const std::span<const GenericPosition> generics = native_package
            == semantic::VhdlNativePackage::ieee_float_generic_pkg
        ? std::span<const GenericPosition> { float_generics }
        : std::span<const GenericPosition> { fixed_generics };
    const auto entry = std::ranges::find_if(generics,
        [&](const GenericPosition& candidate) {
            return candidate.generic == generic;
        });
    if (entry == generics.end()) {
        return std::nullopt;
    }
    const auto declarations = specialized_hir_unit_->design()
        .vhdl_declarations_in_scope(*scope);
    if (!declarations || entry->position >= declarations->size()) {
        return std::nullopt;
    }
    const auto constant = specialized_hir_unit_->find_declaration(
        (*declarations)[entry->position]);
    if (!constant || constant->vhdl == nullptr
        || constant->vhdl->object_class != semantic::vhdl::ObjectClass::constant
        || !constant->vhdl->initializer) {
        return std::nullopt;
    }
    return hir_constant_integer(*constant->vhdl->initializer);
}

std::optional<Lowerer::HirVhdlFixedStyle>
Lowerer::hir_vhdl_fixed_instance_style(
    const semantic::ExpressionId expression_id, const bool defaults_only,
    const frontend::SourceSpan& span)
{
    // fixed_float_types: (fixed_round, fixed_truncate) and
    // (fixed_saturate, fixed_wrap), in declaration order (IEEE 1076-2019 G.4).
    const auto round = hir_vhdl_template_generic(
        expression_id, "fixed_round_style");
    const auto overflow = hir_vhdl_template_generic(
        expression_id, "fixed_overflow_style");
    const auto guard = hir_vhdl_template_generic(
        expression_id, "fixed_guard_bits");
    if (!round || !overflow || !guard) {
        report("FSIM-ELAB-VHFIX-001",
            "the fixed_generic_pkg instance's fixed_round_style, "
            "fixed_overflow_style and fixed_guard_bits must be locally "
            "static constants",
            span);
        return std::nullopt;
    }
    HirVhdlFixedStyle style;
    style.round = *round == 0;
    style.saturate = *overflow == 0;
    // Only RESIZE implements the other styles; every other operation rounds
    // to nearest (a tie to even) and saturates, with the three guard bits of
    // the default instance.
    if ((defaults_only && !style.defaults()) || *guard != 3) {
        report("FSIM-ELAB-VHFIX-001",
            "this fixed_generic_pkg operation is implemented only for "
            "fixed_round, fixed_saturate and fixed_guard_bits => 3",
            span);
        return std::nullopt;
    }
    return style;
}

bool Lowerer::hir_vhdl_float_instance_supported(
    const semantic::ExpressionId expression_id,
    const frontend::SourceSpan& span)
{
    // float_generic_pkg generics (IEEE 1076-2019 G.5) of the binary32
    // profile: exponent 8, fraction 23. float_round_style, float_guard_bits,
    // float_check_error and float_denormalize take any locally static value
    // (E2 F2c): the subprograms read them as the defaults of their trailing
    // arguments (lower_hir_vhdl_float_function).
    const auto expect = [&](const std::string_view generic,
                            const std::int64_t value) {
        return hir_vhdl_template_generic(expression_id, generic)
            == std::optional<std::int64_t> { value };
    };
    if (expect("float_exponent_width", 8)
        && expect("float_fraction_width", 23)) {
        return true;
    }
    report("FSIM-ELAB-VHFLT-002",
        "the floating profile implements float_generic_pkg instances with "
        "float_exponent_width => 8 and float_fraction_width => 23",
        span);
    return false;
}

bool Lowerer::hir_vhdl_float_valued(
    const semantic::ExpressionId expression_id) const
{
    if (specialized_hir_unit_ == nullptr) {
        return false;
    }
    const auto expression = specialized_hir_unit_->find_expression(
        expression_id);
    if (!expression || expression->vhdl == nullptr) {
        return false;
    }
    const auto& source = *expression->vhdl;
    if (source.kind == semantic::vhdl::ExpressionKind::binary) {
        return float_arithmetic_operator(source.operator_symbol)
            && is_hir_vhdl_float_operator(expression_id);
    }
    if (source.kind == semantic::vhdl::ExpressionKind::unary) {
        // The unary "-" and "abs" of FLOAT (G.5.3) have a FLOAT result.
        return float_unary_operator(source.operator_symbol)
            && source.operands.size() == 1U
            && hir_vhdl_template_native(expression_id,
                   semantic::VhdlNativePackage::ieee_float_generic_pkg)
                != nullptr
            && hir_vhdl_float_valued(source.operands.front());
    }
    if (source.kind == semantic::vhdl::ExpressionKind::call) {
        const auto* const native = hir_vhdl_template_native(expression_id,
            semantic::VhdlNativePackage::ieee_float_generic_pkg);
        if (native != nullptr && float_result_name(native->name)
            && is_hir_vhdl_float_function(expression_id)) {
            return true;
        }
    }
    auto subtype = hir_vhdl_expression_subtype(expression_id);
    // A user subtype of a float type (`subtype t is float32`) is one too.
    const auto float_subtype = [&](const semantic::vhdl::SubtypeIndication& value) {
        const auto effective = hir_effective_vhdl_subtype(value);
        return float_subtype_of(*specialized_hir_unit_, value)
            || (effective
                && float_subtype_of(*specialized_hir_unit_, *effective));
    };
    if (subtype && !float_subtype(*subtype)) {
        subtype = hir_effective_vhdl_subtype(*subtype);
    }
    return subtype && float_subtype(*subtype)
        && hir_expression_width(expression_id, hir_process_scope_)
            == std::optional<std::size_t> { 32U };
}

bool Lowerer::is_hir_vhdl_float_operator(
    const semantic::ExpressionId expression_id) const
{
    if (specialized_hir_unit_ == nullptr) {
        return false;
    }
    const auto expression = specialized_hir_unit_->find_expression(
        expression_id);
    if (!expression || expression->vhdl == nullptr
        || expression->vhdl->kind != semantic::vhdl::ExpressionKind::binary
        || expression->vhdl->operands.size() != 2U
        || (!float_arithmetic_operator(expression->vhdl->operator_symbol)
            && !float_relational_operator(expression->vhdl->operator_symbol))) {
        return false;
    }
    // Only the operator float_generic_pkg declares (stamped native, any
    // instance of it): a user overload or another package's operator keeps
    // its own meaning (IEEE 1076-2019 12.3).
    if (hir_vhdl_template_native(expression_id,
            semantic::VhdlNativePackage::ieee_float_generic_pkg)
        == nullptr) {
        return false;
    }
    const auto& source = *expression->vhdl;
    const auto lhs = hir_vhdl_float_valued(source.operands[0]);
    const auto rhs = hir_vhdl_float_valued(source.operands[1]);
    if (!lhs && !rhs) {
        return false;
    }
    const auto other = lhs ? source.operands[1] : source.operands[0];
    return (lhs && rhs) || hir_vhdl_expression_is_real(other)
        || hir_expression_domain(other, hir_process_scope_)
            == std::optional { frontend::ValueDomain::Integer };
}

std::optional<RegisterId> Lowerer::lower_hir_vhdl_float_as_real(
    const semantic::ExpressionId expression_id,
    std::optional<RegisterId>* const unknown)
{
    using Kind = frontend::SystemVerilogScalarKind;
    if (hir_vhdl_float_valued(expression_id)) {
        const auto bits = lower_hir_expression(expression_id, 32U);
        if (!bits) {
            return std::nullopt;
        }
        // A metavalue makes the operand class isx (float_generic_pkg
        // classfp); its payload converts as +0.0 and callers give the
        // class's result.
        const auto parity = allocate_register(
            1U, frontend::ValueDomain::Logic4);
        process_.operations.emplace_back(Reduction {
            ReductionOperator::bit_xor, parity, *bits });
        const auto unknown_x = load_constant(
            PackedLogic4(1U, Logic4::x), frontend::ValueDomain::Logic4);
        const auto metavalue = allocate_register(
            1U, frontend::ValueDomain::Bit2);
        process_.operations.emplace_back(Binary {
            BinaryOperator::case_equal, metavalue, parity, unknown_x });
        const auto domain = register_domain(*bits);
        const auto zero = load_constant(
            PackedLogic4(32U, Logic4::zero), domain);
        const auto known = allocate_register(32U, domain);
        process_.operations.emplace_back(ConditionalSelect {
            known, metavalue, zero, *bits });
        const auto payload = allocate_register(
            32U, frontend::ValueDomain::Bit2);
        process_.operations.emplace_back(CopyRegister { payload, known });
        const auto real = allocate_register(64U, frontend::ValueDomain::Bit2);
        process_.operations.emplace_back(SystemVerilogScalarBinary {
            runtime::SystemVerilogScalarBinaryOperator::Convert, real,
            payload, payload, Kind::ShortReal, Kind::ShortReal, Kind::Real });
        if (unknown != nullptr) {
            *unknown = metavalue;
        }
        return real;
    }
    if (hir_vhdl_expression_is_real(expression_id)) {
        return lower_hir_expression(expression_id, 64U, Kind::Real);
    }
    if (hir_expression_domain(expression_id, hir_process_scope_)
        == std::optional { frontend::ValueDomain::Integer }) {
        const auto width = hir_expression_width(
            expression_id, hir_process_scope_).value_or(32U);
        const auto integer = lower_hir_expression(expression_id, width);
        if (!integer) {
            return std::nullopt;
        }
        const auto real = allocate_register(64U, frontend::ValueDomain::Bit2);
        process_.operations.emplace_back(SystemVerilogMath {
            .function = runtime::SystemVerilogMathFunction::Itor,
            .destination = real,
            .first = *integer,
            .first_width = static_cast<std::uint32_t>(
                register_width(*integer)),
            .first_signed = true,
        });
        return real;
    }
    return std::nullopt;
}

RegisterId Lowerer::hir_vhdl_real_to_float_bits(const RegisterId real)
{
    using Kind = frontend::SystemVerilogScalarKind;
    const auto payload = allocate_register(32U, frontend::ValueDomain::Bit2);
    process_.operations.emplace_back(SystemVerilogScalarBinary {
        runtime::SystemVerilogScalarBinaryOperator::Convert, payload, real,
        real, Kind::Real, Kind::Real, Kind::ShortReal });
    const auto bits = allocate_register(32U, frontend::ValueDomain::Logic9);
    process_.operations.emplace_back(CopyRegister { bits, payload });
    return bits;
}

bool Lowerer::is_hir_vhdl_float_function(
    const semantic::ExpressionId expression_id) const
{
    if (specialized_hir_unit_ == nullptr) {
        return false;
    }
    if (is_hir_vhdl_float_operator(expression_id)) {
        return true;
    }
    const auto expression = specialized_hir_unit_->find_expression(
        expression_id);
    if (!expression || expression->vhdl == nullptr) {
        return false;
    }
    const auto& source = *expression->vhdl;
    const auto* const native = hir_vhdl_template_native(
        expression_id, semantic::VhdlNativePackage::ieee_float_generic_pkg);
    if (native == nullptr) {
        return false;
    }
    // The unary "-" and "abs" of FLOAT (G.5.3): no other operand type.
    if (source.kind == semantic::vhdl::ExpressionKind::unary) {
        return float_unary_operator(source.operator_symbol)
            && source.operands.size() == 1U
            && hir_vhdl_float_valued(source.operands.front());
    }
    if (source.kind != semantic::vhdl::ExpressionKind::call
        || !source.referenced_name) {
        return false;
    }
    const auto name = native->name;
    if (!float_result_name(name) && !boolean_result_name(name)
        && !packed_result_name(name) && !integer_result_name(name)
        && !enumeration_result_name(name) && name != Name::to_real
        && !fixed_result_name(name)) {
        return false;
    }
    if (name == Name::to_float || float_constant_name(name)) {
        return true;
    }
    if (source.operands.empty()) {
        return true;
    }
    // A call with a FLOAT among its operands (maximum/minimum also take a
    // REAL or INTEGER first operand).
    return std::any_of(source.operands.begin(), source.operands.end(),
        [&](const semantic::ExpressionId operand) {
            return hir_vhdl_float_valued(operand);
        });
}

std::optional<Lowerer::HirVhdlFixedRange>
Lowerer::hir_vhdl_float_to_fixed_bounds(
    const semantic::ExpressionId expression_id) const
{
    const auto* const native = hir_vhdl_template_native(
        expression_id, semantic::VhdlNativePackage::ieee_float_generic_pkg);
    const auto expression = specialized_hir_unit_ != nullptr
        ? specialized_hir_unit_->find_expression(expression_id)
        : std::nullopt;
    if (native == nullptr || !fixed_result_name(native->name) || !expression
        || expression->vhdl == nullptr) {
        return std::nullopt;
    }
    const auto& source = *expression->vhdl;
    // The actual of formal `position`: by the stored formal positions, or
    // by position when every association is positional (6.5.7.1).
    const auto actual_at = [&](const std::size_t position)
        -> std::optional<semantic::ExpressionId> {
        if (source.resolved_formals.size() == source.operands.size()) {
            for (std::size_t index { }; index < source.operands.size();
                 ++index) {
                if (source.resolved_formals[index] == position) {
                    return source.operands[index];
                }
            }
            return std::nullopt;
        }
        if (std::ranges::any_of(source.argument_symbols,
                [](const support::SymbolId symbol) { return symbol.valid(); })) {
            return std::nullopt;
        }
        return position < source.operands.size()
            ? std::optional { source.operands[position] }
            : std::nullopt;
    };
    const bool signed_result = native->name == Name::to_sfixed;
    const auto second = actual_at(1U);
    if (!second) {
        return std::nullopt;
    }
    // left_index is an INTEGER; size_res is a fixed value (:550-567).
    if (const auto size_res = hir_vhdl_fixed_range(*second)) {
        return HirVhdlFixedRange { size_res->left, size_res->right,
            signed_result };
    }
    const auto third = actual_at(2U);
    const auto left = hir_constant_integer(*second);
    const auto right = third ? hir_constant_integer(*third) : std::nullopt;
    if (!left || !right || *left < *right) {
        return std::nullopt;
    }
    return HirVhdlFixedRange { *left, *right, signed_result };
}

std::optional<Lowerer::HirVhdlIntrinsicProfile>
Lowerer::hir_vhdl_float_function_profile(
    const semantic::ExpressionId expression_id) const
{
    if (!is_hir_vhdl_float_function(expression_id)) {
        return std::nullopt;
    }
    const auto expression = specialized_hir_unit_->find_expression(
        expression_id);
    if (expression->vhdl->kind == semantic::vhdl::ExpressionKind::binary) {
        return float_relational_operator(expression->vhdl->operator_symbol)
            ? HirVhdlIntrinsicProfile {
                  1U, frontend::ValueDomain::Boolean, false }
            : HirVhdlIntrinsicProfile {
                  32U, frontend::ValueDomain::Logic9, false };
    }
    if (expression->vhdl->kind == semantic::vhdl::ExpressionKind::unary) {
        return HirVhdlIntrinsicProfile {
            32U, frontend::ValueDomain::Logic9, false };
    }
    const auto* const native = hir_vhdl_template_native(expression_id,
        semantic::VhdlNativePackage::ieee_float_generic_pkg);
    const auto name = native->name;
    if (name == Name::to_real) {
        return HirVhdlIntrinsicProfile {
            64U, frontend::ValueDomain::Bit2, false };
    }
    if (float_result_name(name)) {
        return HirVhdlIntrinsicProfile {
            32U, frontend::ValueDomain::Logic9, false };
    }
    if (fixed_result_name(name)) {
        // (arg, left_index, right_index, ...) or (arg, size_res, ...).
        const auto bounds = hir_vhdl_float_to_fixed_bounds(expression_id);
        return HirVhdlIntrinsicProfile {
            bounds ? static_cast<std::size_t>(bounds->left - bounds->right + 1)
                   : 0U,
            frontend::ValueDomain::Logic9, name == Name::to_sfixed };
    }
    if (boolean_result_name(name)) {
        return HirVhdlIntrinsicProfile {
            1U, frontend::ValueDomain::Boolean, false };
    }
    if (packed_result_name(name)) {
        return HirVhdlIntrinsicProfile {
            32U, frontend::ValueDomain::Logic9, false };
    }
    if (enumeration_result_name(name)) {
        // valid_fpstate: positions 0 (nan) .. 10 (isx) in four bits, the
        // representation of every enumeration of that size.
        return HirVhdlIntrinsicProfile {
            4U, frontend::ValueDomain::Bit2, false };
    }
    if (name == Name::logb
        && logb_signed_form(*specialized_hir_unit_,
            hir_referenced_declaration(expression_id))) {
        // logb (x) return SIGNED (exponent_width-1 downto 0) (:4690-4699).
        return HirVhdlIntrinsicProfile {
            8U, frontend::ValueDomain::Logic9, false };
    }
    return HirVhdlIntrinsicProfile {
        static_cast<std::size_t>(
            frontend::vhdl_predefined_integer_storage_width(vhdl_integer_standard())),
        frontend::ValueDomain::Integer,
        true,
    };
}

bool Lowerer::validate_hir_vhdl_float_context(
    const semantic::ExpressionId expression_id,
    const semantic::vhdl::SubtypeIndication& context)
{
    if (!is_hir_vhdl_float_function(expression_id)) {
        return true;
    }
    const auto expression = specialized_hir_unit_->find_expression(
        expression_id);
    const auto* const native = hir_vhdl_template_native(expression_id,
        semantic::VhdlNativePackage::ieee_float_generic_pkg);
    if (expression->vhdl->kind != semantic::vhdl::ExpressionKind::call
        || native == nullptr || !float_result_name(native->name)) {
        return true;
    }
    const auto name = hir_vhdl_template_name(expression_id,
        semantic::VhdlNativePackage::ieee_float_generic_pkg);
    const auto effective = hir_effective_vhdl_subtype(context)
        .value_or(context);
    auto valid = float_subtype_of(*specialized_hir_unit_, effective)
        || float_subtype_of(*specialized_hir_unit_, context);
    if (valid && !effective.constraints.empty()) {
        const auto& range = effective.constraints.front();
        const auto left = hir_range_left(range);
        const auto right = hir_range_right(range);
        valid = left == std::optional<std::int64_t> { 8 }
            && right == std::optional<std::int64_t> { -23 }
            && range.descending;
    }
    if (valid && (!effective.executable_width
            || *effective.executable_width == 32U)) {
        return true;
    }
    report(
        "FSIM-ELAB-VHFLT-002",
        "the bounded floating profile requires float(8 downto -23) context for "
            + name,
        hir_source_span(expression->vhdl->source));
    return false;
}

Lowerer::HirVhdlIntrinsicAttempt Lowerer::lower_hir_vhdl_float_function(
    const semantic::ExpressionId expression_id,
    const std::size_t expected_width)
{
    if (!is_hir_vhdl_float_function(expression_id)) {
        return { };
    }
    const ValueRestoreGuard report_prefix { hir_vhdl_native_report_prefix_ };
    hir_vhdl_native_report_prefix_
        = hir_vhdl_template_instance_path(expression_id);
    const auto expression = specialized_hir_unit_->find_expression(
        expression_id);
    const auto& source = *expression->vhdl;
    const auto* const native = hir_vhdl_template_native(expression_id,
        semantic::VhdlNativePackage::ieee_float_generic_pkg);
    const bool is_binary = source.kind
        == semantic::vhdl::ExpressionKind::binary;
    const bool is_unary = source.kind
        == semantic::vhdl::ExpressionKind::unary;
    // Only read for a call: operators carry their own text.
    const auto name = native != nullptr ? native->name : Name::add;
    const auto span = hir_source_span(source.source);
    if (!hir_vhdl_float_instance_supported(expression_id, span)) {
        return { true, std::nullopt };
    }
    using ScalarKind = frontend::SystemVerilogScalarKind;
    using ScalarOperator = runtime::SystemVerilogScalarBinaryOperator;
    using Provided = semantic::vhdl::ProvidedType;
    constexpr auto bit2 = frontend::ValueDomain::Bit2;
    const auto fail = [&](const char* code, const std::string& message)
        -> HirVhdlIntrinsicAttempt {
        report(code, message, span);
        return { true, std::nullopt };
    };
    if (!is_binary && !is_unary && expected_width != 0U
        && expected_width != 32U && float_result_name(name)) {
        return fail("FSIM-ELAB-VHFLT-002",
            "the bounded floating profile requires float(8 downto -23) "
            "context for "
                + hir_vhdl_template_name(expression_id,
                    semantic::VhdlNativePackage::ieee_float_generic_pkg)
                + " (received width " + std::to_string(expected_width) + ")");
    }

    // ---- E2 F2c: round_style, guard, check_error and denormalize. A call
    // leaves an argument out to the generic of the package instance
    // (float_round_style, float_guard_bits, float_check_error,
    // float_denormalize, float_generic_pkg.vhdl :76-83); a written argument
    // is found by its formal position in the callee (named or positional,
    // resolved_formals), and must be locally static. Never a silent default.
    // An association the analysis did not resolve to a formal (or a formal
    // list of another length) cannot be placed: an explicit error, never the
    // operand index and never the instance default.
    const auto complete = [&](const std::vector<std::uint32_t>& formals) {
        return formals.size() == source.operands.size()
            && std::find(formals.begin(), formals.end(),
                   semantic::vhdl::no_formal)
            == formals.end();
    };
    // A call into a package instance's expansion is typed with the
    // instance in gate BD2 E3 (V4), so compile time stores no formals for
    // it. Its associations are then placed on the callee's formal list by
    // 6.5.7.1 as the typing places them: a positional actual on the formal
    // of its position, a named one on the formal whose designator is its
    // (interned, 15.4) formal designator, each formal once, no positional
    // actual after a named one.
    const auto callee_formals = [&]() -> std::vector<std::uint32_t> {
        const auto callee_id = hir_referenced_declaration(expression_id);
        const auto callee = callee_id
            ? specialized_hir_unit_->find_declaration(*callee_id)
            : std::nullopt;
        if (!callee || callee->vhdl == nullptr || !callee->vhdl->callable) {
            return { };
        }
        const auto& formal_ids = callee->vhdl->callable->formals;
        std::vector<support::SymbolId> designators;
        designators.reserve(formal_ids.size());
        for (const auto formal_id : formal_ids) {
            const auto formal = specialized_hir_unit_->find_declaration(
                formal_id);
            if (!formal || formal->vhdl == nullptr) {
                return { };
            }
            designators.push_back(support::vhdl_symbol(formal->vhdl->name));
        }
        std::vector<std::uint32_t> result(source.operands.size(),
            semantic::vhdl::no_formal);
        std::vector<bool> taken(formal_ids.size());
        bool named = false;
        for (std::size_t index { }; index < source.operands.size(); ++index) {
            const bool is_named = index < source.argument_symbols.size()
                && source.argument_symbols[index].valid();
            std::size_t formal = index;
            if (is_named) {
                named = true;
                const auto found = std::ranges::find(designators,
                    source.argument_symbols[index]);
                if (found == designators.end()) {
                    return { };
                }
                formal = static_cast<std::size_t>(found - designators.begin());
            } else if (named) {
                return { };
            }
            if (formal >= formal_ids.size() || taken[formal]) {
                return { };
            }
            taken[formal] = true;
            result[index] = static_cast<std::uint32_t>(formal);
        }
        return result;
    };
    const auto formals = is_binary || is_unary || complete(source.resolved_formals)
        ? source.resolved_formals
        : callee_formals();
    if (!is_binary && !is_unary && !complete(formals)) {
        return fail("FSIM-ELAB-VHFLT-001",
            "a floating-point call has an association that is not resolved "
            "to a formal of the callee");
    }
    const auto actual_at = [&](const std::size_t position)
        -> std::optional<semantic::ExpressionId> {
        for (std::size_t index { }; index < source.operands.size(); ++index) {
            const auto formal = is_binary || is_unary
                ? index
                : static_cast<std::size_t>(formals[index]);
            if (formal == position) {
                return source.operands[index];
            }
        }
        return std::nullopt;
    };
    FloatStyle style;
    {
        const auto round = hir_vhdl_template_generic(
            expression_id, "float_round_style");
        const auto guard = hir_vhdl_template_generic(
            expression_id, "float_guard_bits");
        const auto check = hir_vhdl_template_generic(
            expression_id, "float_check_error");
        const auto denormalize = hir_vhdl_template_generic(
            expression_id, "float_denormalize");
        if (!round || !guard || !check || !denormalize || *round < 0
            || *round > 3 || *guard < 0) {
            return fail("FSIM-ELAB-VHFLT-001",
                "the float_round_style, float_guard_bits, float_check_error "
                "and float_denormalize generics of the float_generic_pkg "
                "instance must be locally static constants");
        }
        style.round = *round;
        style.guard = *guard;
        style.check_error = *check != 0;
        style.denormalize = *denormalize != 0;
    }
    if (!is_binary && !is_unary) {
        const auto second = actual_at(1U);
        const auto first = actual_at(0U);
        const auto positions = float_style_positions(name,
            second && hir_vhdl_float_valued(*second),
            first && hir_vhdl_expression_is_real(*first));
        // One written argument: its value, locally static and in range.
        const auto written = [&](const int position, const char* what,
                                 const std::int64_t high,
                                 std::int64_t& target) {
            if (position < 0) {
                return true;
            }
            const auto actual = actual_at(static_cast<std::size_t>(position));
            if (!actual) {
                return true;
            }
            const auto value = hir_constant_integer(*actual);
            if (!value || *value < 0 || *value > high) {
                report("FSIM-ELAB-VHFLT-001",
                    std::string { "the " } + what + " argument of "
                        + hir_vhdl_template_name(expression_id,
                            semantic::VhdlNativePackage::ieee_float_generic_pkg)
                        + " must be a locally static value of its type",
                    span);
                return false;
            }
            target = *value;
            return true;
        };
        auto check = std::int64_t { style.check_error ? 1 : 0 };
        auto denormalize = std::int64_t { style.denormalize ? 1 : 0 };
        if (!written(positions.round, "round_style", 3, style.round)
            || !written(positions.guard, "guard", 1000, style.guard)
            || !written(positions.check_error, "check_error", 1, check)
            || !written(positions.denormalize, "denormalize", 1,
                denormalize)) {
            return { true, std::nullopt };
        }
        style.check_error = check != 0;
        style.denormalize = denormalize != 0;
    }
    if (!is_binary && !is_unary && fixed_result_name(name)) {
        // TO_UFIXED / TO_SFIXED (FLOAT) (float_generic_pkg-body): the value
        // truncated to three bits below right_index (result_big), then
        // RESIZE with the call's round_style and overflow_style; a metavalue
        // or NaN gives 'X' bits; a negative value gives 0 for UFIXED; +inf
        // saturates; -inf gives the most negative SFIXED.
        const auto template_name = hir_vhdl_template_name(expression_id,
            semantic::VhdlNativePackage::ieee_float_generic_pkg);
        const auto range = hir_vhdl_float_to_fixed_bounds(expression_id);
        if (!range) {
            return fail("FSIM-ELAB-VHFLT-001",
                template_name
                    + " requires locally static left_index and right_index "
                      "(or a size_res of a fixed-point type)");
        }
        const auto width
            = static_cast<std::size_t>(range->left - range->right + 1);
        if (expected_width != 0U && expected_width != width) {
            return fail("FSIM-ELAB-VHFIX-004",
                "fixed-point result bounds do not match the contextual "
                "fixed-point range");
        }
        const auto second = actual_at(1U);
        const bool size_res_form
            = second && hir_vhdl_fixed_range(*second).has_value();
        const std::size_t style_base = size_res_form ? 2U : 3U;
        // overflow_style and round_style: the written argument, else the
        // formal's default expression (fixed_overflow_style /
        // fixed_round_style of the instance's fixed_pkg, 6.5.7.1).
        const auto callee_id = hir_referenced_declaration(expression_id);
        const auto callee = callee_id
            ? specialized_hir_unit_->find_declaration(*callee_id)
            : std::nullopt;
        const auto style_value = [&](const std::size_t position)
            -> std::optional<std::int64_t> {
            if (const auto actual = actual_at(position)) {
                return hir_constant_integer(*actual);
            }
            if (!callee || callee->vhdl == nullptr || !callee->vhdl->callable
                || position >= callee->vhdl->callable->formals.size()) {
                return std::nullopt;
            }
            const auto formal = specialized_hir_unit_->find_declaration(
                callee->vhdl->callable->formals[position]);
            return formal && formal->vhdl != nullptr
                    && formal->vhdl->initializer
                ? hir_constant_integer(*formal->vhdl->initializer)
                : std::nullopt;
        };
        const auto overflow = style_value(style_base);
        const auto round = style_value(style_base + 1U);
        if (!overflow || !round || *overflow < 0 || *overflow > 1
            || *round < 0 || *round > 1) {
            return fail("FSIM-ELAB-VHFLT-001",
                "the overflow_style and round_style of " + template_name
                    + " must be locally static values of their types");
        }
        // fixed_overflow_style_type is (fixed_saturate, fixed_wrap); a
        // run-time value is lowered for fixed_saturate, as TO_UFIXED (REAL).
        if (*overflow != 0) {
            return fail("FSIM-ELAB-VHFLT-001",
                template_name
                    + " of a FLOAT is implemented only for fixed_saturate");
        }
        // check_error FALSE (Classfp without checks) and denormalize FALSE
        // (a denormal read as a normal number) are other algorithms.
        if (!style.check_error || !style.denormalize) {
            return fail("FSIM-ELAB-VHFLT-001",
                template_name
                    + " of a FLOAT is implemented only for check_error and "
                      "denormalize TRUE");
        }
        const auto arg = actual_at(0U);
        if (!arg || !hir_vhdl_float_valued(*arg)) {
            return fail("FSIM-ELAB-VHFLT-001",
                "a float-to-fixed conversion has no FLOAT argument");
        }
        std::optional<RegisterId> metavalue;
        const auto real = lower_hir_vhdl_float_as_real(*arg, &metavalue);
        if (!real || !metavalue) {
            return { true, std::nullopt };
        }
        const auto value = lower_hir_vhdl_real_to_fixed_guarded(*real,
            *range, 3, *round == 0, span, false);
        if (!value) {
            return fail("FSIM-ELAB-VHFLT-001",
                template_name
                    + " is implemented for results of at most 57 bits");
        }
        // isx, nan, quiet_nan (Classfp): every bit 'X'.
        const auto not_a_number = allocate_register(1U, bit2);
        process_.operations.emplace_back(SystemVerilogScalarBinary {
            ScalarOperator::NotEqual, not_a_number, *real, *real,
            ScalarKind::Real, ScalarKind::Real, ScalarKind::None });
        const auto unknown = allocate_register(1U, bit2);
        process_.operations.emplace_back(Binary {
            BinaryOperator::bit_or, unknown, not_a_number, *metavalue });
        const auto all_x = load_constant(
            PackedLogic4(width, Logic4::x).promoted_to_logic9(),
            frontend::ValueDomain::Logic9);
        const auto result = allocate_register(
            width, frontend::ValueDomain::Logic9);
        process_.operations.emplace_back(
            ConditionalSelect { result, unknown, all_x, *value });
        return { true, result };
    }
    {
        const auto limit = is_binary
            ? (float_arithmetic_operator(source.operator_symbol)
                      ? float_guard_limit(Name::add, source.operator_symbol)
                      : std::int64_t { -1 })
            : is_unary ? std::int64_t { -1 }
                       : float_guard_limit(name, support::VhdlOperator::none);
        if (limit >= 0 && style.guard > limit) {
            return fail("FSIM-ELAB-VHFLT-001",
                "the floating profile lowers this operation for at most "
                    + std::to_string(limit) + " guard bits (received "
                    + std::to_string(style.guard) + ")");
        }
    }

    // ---- register toolbox: two-state registers, every operation is an
    // ordinary kernel op (no helper call) ----
    const auto konst = [&](const std::uint64_t value,
                           const std::size_t width) {
        return load_constant(unsigned_value(value, width), bit2);
    };
    const auto binop = [&](const BinaryOperator operation,
                           const RegisterId lhs, const RegisterId rhs,
                           const std::size_t width) {
        const auto destination = allocate_register(width, bit2);
        process_.operations.emplace_back(
            Binary { operation, destination, lhs, rhs });
        return destination;
    };
    const auto flag = [&](const BinaryOperator operation,
                          const RegisterId lhs, const RegisterId rhs) {
        return binop(operation, lhs, rhs, 1U);
    };
    const auto land = [&](const RegisterId lhs, const RegisterId rhs) {
        return flag(BinaryOperator::bit_and, lhs, rhs);
    };
    const auto lor = [&](const RegisterId lhs, const RegisterId rhs) {
        return flag(BinaryOperator::bit_or, lhs, rhs);
    };
    const auto lnot = [&](const RegisterId value) {
        return flag(BinaryOperator::bit_xor, value, konst(1U, 1U));
    };
    const auto choose = [&](const RegisterId condition,
                            const RegisterId when_true,
                            const RegisterId when_false) {
        const auto destination = allocate_register(
            register_width(when_true), register_domain(when_true));
        process_.operations.emplace_back(ConditionalSelect {
            destination, condition, when_true, when_false });
        return destination;
    };
    const auto part = [&](const RegisterId value, const std::size_t offset,
                          const std::size_t width) {
        const auto destination = allocate_register(
            width, register_domain(value));
        process_.operations.emplace_back(Extract { destination, value,
            static_cast<std::uint32_t>(offset),
            static_cast<std::uint32_t>(width) });
        return destination;
    };
    const auto shift_by = [&](const ShiftOperator operation,
                              const RegisterId value,
                              const RegisterId amount) {
        const auto destination = allocate_register(
            register_width(value), register_domain(value));
        process_.operations.emplace_back(
            Shift { operation, destination, value, amount, false });
        return destination;
    };
    const auto shift_const = [&](const ShiftOperator operation,
                                 const RegisterId value,
                                 const std::size_t amount) {
        return shift_by(operation, value, konst(amount, 32U));
    };
    const auto widen = [&](const RegisterId value, const std::size_t width,
                           const bool sign_extend) {
        return resize_register(value, width, sign_extend);
    };
    const auto to_two_state = [&](const RegisterId value) {
        const auto destination = allocate_register(
            register_width(value), bit2);
        process_.operations.emplace_back(CopyRegister { destination, value });
        return destination;
    };
    const auto logic9_copy = [&](const RegisterId value) {
        const auto destination = allocate_register(
            register_width(value), frontend::ValueDomain::Logic9);
        process_.operations.emplace_back(CopyRegister { destination, value });
        return destination;
    };
    // One bit: a vector holds a metavalue (not 0/1/L/H), by the parity of
    // the vector (an X when any bit is not known).
    const auto has_metavalue = [&](const RegisterId raw) {
        const auto parity = allocate_register(
            1U, frontend::ValueDomain::Logic4);
        process_.operations.emplace_back(Reduction {
            ReductionOperator::bit_xor, parity, raw });
        const auto unknown_x = load_constant(
            PackedLogic4(1U, Logic4::x), frontend::ValueDomain::Logic4);
        const auto metavalue = allocate_register(1U, bit2);
        process_.operations.emplace_back(Binary {
            BinaryOperator::case_equal, metavalue, parity, unknown_x });
        return metavalue;
    };
    // The bits of `raw` as two-state, zeros where a metavalue is.
    const auto zero_if = [&](const RegisterId condition,
                             const RegisterId raw) {
        const auto zero = load_constant(
            PackedLogic4(register_width(raw), Logic4::zero),
            register_domain(raw));
        const auto known = allocate_register(
            register_width(raw), register_domain(raw));
        process_.operations.emplace_back(ConditionalSelect {
            known, condition, zero, raw });
        return to_two_state(known);
    };

    // ---- REAL (double) toolbox ----
    const auto real_const = [&](const double value) {
        return konst(std::bit_cast<std::uint64_t>(value), 64U);
    };
    const auto rarith = [&](const ScalarOperator operation,
                            const RegisterId lhs, const RegisterId rhs) {
        const auto destination = allocate_register(64U, bit2);
        process_.operations.emplace_back(SystemVerilogScalarBinary {
            operation, destination, lhs, rhs, ScalarKind::Real,
            ScalarKind::Real, ScalarKind::Real });
        return destination;
    };
    const auto rcmp = [&](const ScalarOperator operation,
                          const RegisterId lhs, const RegisterId rhs) {
        const auto destination = allocate_register(1U, bit2);
        process_.operations.emplace_back(SystemVerilogScalarBinary {
            operation, destination, lhs, rhs, ScalarKind::Real,
            ScalarKind::Real, ScalarKind::None });
        return destination;
    };
    // binary32 bits to the exact REAL, and a REAL rounded once (to nearest,
    // a tie to even; denormals and overflow as IEEE) to binary32 bits.
    const auto bits_to_real = [&](const RegisterId bits) {
        const auto destination = allocate_register(64U, bit2);
        process_.operations.emplace_back(SystemVerilogScalarBinary {
            ScalarOperator::Convert, destination, bits, bits,
            ScalarKind::ShortReal, ScalarKind::ShortReal, ScalarKind::Real });
        return destination;
    };
    const auto real_to_bits = [&](const RegisterId real) {
        const auto destination = allocate_register(32U, bit2);
        process_.operations.emplace_back(SystemVerilogScalarBinary {
            ScalarOperator::Convert, destination, real, real,
            ScalarKind::Real, ScalarKind::Real, ScalarKind::ShortReal });
        return destination;
    };
    const auto itor = [&](const RegisterId value) {
        const auto destination = allocate_register(64U, bit2);
        process_.operations.emplace_back(SystemVerilogMath {
            .function = runtime::SystemVerilogMathFunction::Itor,
            .destination = destination,
            .first = value,
            .first_width = 64U,
            .first_signed = true,
        });
        return destination;
    };
    // 2**exponent for a signed exponent register in [-1022, 1023].
    const auto pow2 = [&](const RegisterId exponent) {
        const auto wide = widen(exponent, 64U, true);
        const auto biased = binop(BinaryOperator::add_unsigned, wide,
            konst(1023U, 64U), 64U);
        return shift_const(ShiftOperator::logical_left, biased, 52U);
    };

    // ---- binary32 class of a two-state payload (Classfp :585-647) ----
    struct Class {
        RegisterId sign;
        RegisterId exponent;
        RegisterId fraction;
        RegisterId nan;      // nan or quiet_nan
        RegisterId snan;     // class nan (fraction bit -1 set)
        RegisterId inf;
        RegisterId zero;
        RegisterId denormal; // exponent 0, fraction /= 0
    };
    // Classfp (x, check_error) :585-647. The default check_error is the
    // style's (the call's argument or the instance generic); with it off an
    // all-ones exponent is an ordinary normal number (:604-630): no nan, no
    // infinity.
    const auto classify = [&](const RegisterId bits,
                              const std::optional<bool> given = std::nullopt) {
        const bool check_error = given.value_or(style.check_error);
        Class c;
        c.sign = part(bits, 31U, 1U);
        c.exponent = part(bits, 23U, 8U);
        c.fraction = part(bits, 0U, 23U);
        const auto exp_ones = flag(BinaryOperator::equal, c.exponent,
            konst(0xFFU, 8U));
        const auto exp_zero = flag(BinaryOperator::equal, c.exponent,
            konst(0U, 8U));
        const auto frac_set = flag(BinaryOperator::not_equal, c.fraction,
            konst(0U, 23U));
        if (check_error) {
            c.nan = land(exp_ones, frac_set);
            c.snan = land(c.nan, part(bits, 22U, 1U));
            c.inf = land(exp_ones, lnot(frac_set));
        } else {
            c.nan = konst(0U, 1U);
            c.snan = konst(0U, 1U);
            c.inf = konst(0U, 1U);
        }
        c.zero = land(exp_zero, lnot(frac_set));
        c.denormal = land(exp_zero, frac_set);
        return c;
    };
    // The body's invalid-operation result: qnanfp (:4963), not the host NaN.
    const auto qnan_bits = [&]() { return konst(0x7F800001U, 32U); };
    const auto canonical = [&](const RegisterId bits) {
        return choose(classify(bits).nan, qnan_bits(), bits);
    };
    const auto finish = [&](const RegisterId bits,
                            const std::optional<RegisterId> metavalue) {
        const auto value = logic9_copy(bits);
        if (!metavalue) {
            return value;
        }
        const auto all_x = load_constant(PackedLogic4(32U, Logic4::x),
            frontend::ValueDomain::Logic9);
        return choose(*metavalue, all_x, value);
    };
    const auto merge_meta = [&](const std::optional<RegisterId> lhs,
                                const std::optional<RegisterId> rhs)
        -> std::optional<RegisterId> {
        if (lhs && rhs) {
            return lor(*lhs, *rhs);
        }
        return lhs ? lhs : rhs;
    };

    // ---- operands ----
    struct Num {
        RegisterId bits;                     // two-state binary32 payload
        std::optional<RegisterId> metavalue; // 1 bit; payload is then zero
        RegisterId raw;                      // the Logic9 value
    };
    const auto provided_of = [&](const semantic::ExpressionId id) {
        auto subtype = hir_vhdl_expression_subtype(id);
        if (!subtype) {
            return Provided::none;
        }
        if (subtype->provided_type != Provided::none) {
            return subtype->provided_type;
        }
        const auto effective = hir_effective_vhdl_subtype(*subtype);
        return effective ? effective->provided_type : Provided::none;
    };
    // An integer register of `width` bits (signed or not) to binary32 bits,
    // one rounding to nearest-even (to_float(INTEGER/SIGNED/UNSIGNED),
    // :2640-2857). A magnitude beyond 53 bits is shifted down with a sticky
    // bit so the REAL conversion stays exact.
    const auto int_to_bits = [&](const RegisterId value,
                                 const std::size_t width,
                                 const bool is_signed) {
        const auto narrow = to_two_state(value);
        const auto wide = widen(narrow, 64U, is_signed);
        const auto negative = is_signed ? part(wide, 63U, 1U)
                                        : konst(0U, 1U);
        const auto negated = binop(BinaryOperator::subtract_unsigned,
            konst(0U, 64U), wide, 64U);
        auto magnitude = choose(negative, negated, wide);
        std::optional<RegisterId> real_scale;
        if (width > 53U) {
            const auto drop = width - 53U;
            const auto lost = flag(BinaryOperator::not_equal,
                binop(BinaryOperator::bit_and, magnitude,
                    konst((std::uint64_t { 1 } << drop) - 1U, 64U), 64U),
                konst(0U, 64U));
            const auto high = shift_const(
                ShiftOperator::logical_right, magnitude, drop);
            magnitude = binop(BinaryOperator::bit_or, high,
                widen(lost, 64U, false), 64U);
            real_scale = real_const(std::ldexp(1.0, static_cast<int>(drop)));
        }
        auto real = itor(magnitude);
        if (real_scale) {
            real = rarith(ScalarOperator::Multiply, real, *real_scale);
        }
        const auto magnitude_bits = real_to_bits(real);
        const auto sign_bit = shift_const(ShiftOperator::logical_left,
            widen(negative, 32U, false), 31U);
        return binop(BinaryOperator::bit_or, magnitude_bits, sign_bit, 32U);
    };
    // A REAL to binary32 bits as to_float(REAL) :2564-2640 does it: a
    // magnitude below 2**-149 is zero, [2**128, 2**129) gives the exponent
    // field all ones with the rounded fraction, -0.0 is +0.
    const auto real_to_body_bits = [&](const RegisterId real) {
        const auto zero = real_const(0.0);
        const auto negative = rcmp(ScalarOperator::Less, real, zero);
        const auto negated = rarith(ScalarOperator::Subtract, zero, real);
        const auto magnitude = choose(negative, negated, real);
        const auto host = binop(BinaryOperator::bit_and,
            real_to_bits(magnitude), konst(0x7FFFFFFFU, 32U), 32U);
        const auto tiny = rcmp(ScalarOperator::Less, magnitude,
            real_const(std::ldexp(1.0, -149)));
        const auto big = land(
            rcmp(ScalarOperator::GreaterEqual, magnitude,
                real_const(std::ldexp(1.0, 128))),
            rcmp(ScalarOperator::Less, magnitude,
                real_const(std::ldexp(1.0, 129))));
        const auto scaled = rarith(ScalarOperator::Multiply, magnitude,
            real_const(std::ldexp(1.0, -128)));
        const auto rounded = real_to_bits(scaled);
        const auto carry = flag(BinaryOperator::greater_equal_unsigned,
            rounded, konst(0x40000000U, 32U));
        const auto fraction = binop(BinaryOperator::bit_and, rounded,
            konst(0x7FFFFFU, 32U), 32U);
        const auto special = choose(carry, konst(0U, 32U),
            binop(BinaryOperator::bit_or, fraction,
                konst(0x7F800000U, 32U), 32U));
        auto bits = choose(big, special, host);
        bits = choose(tiny, konst(0U, 32U), bits);
        const auto sign_bit = shift_const(ShiftOperator::logical_left,
            widen(negative, 32U, false), 31U);
        return binop(BinaryOperator::bit_or, bits, sign_bit, 32U);
    };
    const auto float_operand = [&](const semantic::ExpressionId id)
        -> std::optional<Num> {
        const auto raw = lower_hir_expression(id, 32U);
        if (!raw) {
            return std::nullopt;
        }
        const auto metavalue = has_metavalue(*raw);
        return Num { zero_if(metavalue, *raw), metavalue, *raw };
    };
    // The size arguments at formal positions `first` and `first + 1`:
    // (exponent_width, fraction_width) = (8, 23), a FLOAT of that size as
    // size_res, or the defaults of the binary32 instance.
    const auto size_arguments_ok = [&](const std::size_t first) {
        const auto lead = actual_at(first);
        if (!lead) {
            return true;
        }
        const auto trail = actual_at(first + 1U);
        if (!trail) {
            return hir_vhdl_float_valued(*lead);
        }
        return hir_constant_integer(*lead)
                == std::optional<std::int64_t> { 8 }
            && hir_constant_integer(*trail)
                == std::optional<std::int64_t> { 23 };
    };
    const auto integer_width = static_cast<std::size_t>(
        frontend::vhdl_predefined_integer_storage_width(
            vhdl_integer_standard()));
    // An INTEGER-domain register of a signed two-state value.
    const auto integer_result = [&](const RegisterId wide) {
        const auto narrow = widen(wide, integer_width, true);
        const auto destination = allocate_register(
            integer_width, frontend::ValueDomain::Integer);
        process_.operations.emplace_back(CopyRegister { destination, narrow });
        return destination;
    };
    const auto boolean_result = [&](const RegisterId one_bit) {
        const auto destination = allocate_register(
            1U, frontend::ValueDomain::Boolean);
        process_.operations.emplace_back(CopyRegister { destination, one_bit });
        return destination;
    };
    const auto handled = [&](const RegisterId value) {
        return HirVhdlIntrinsicAttempt { true, value };
    };
    const auto runtime_assert = [&](const RegisterId holds,
                                    const char* message,
                                    const runtime::simir::AssertionSeverity
                                        severity) {
        process_.operations.emplace_back(Assert {
            holds,
            InternedString { hir_vhdl_native_report_prefix_
                + std::string { message } },
            severity, runtime_source_location(span) });
    };
    const auto sign_shifted = [&](const RegisterId sign_bit) {
        return shift_const(ShiftOperator::logical_left,
            widen(sign_bit, 32U, false), 31U);
    };
    const auto with_sign = [&](const RegisterId bits,
                               const RegisterId sign_bit) {
        return binop(BinaryOperator::bit_or,
            binop(BinaryOperator::bit_and, bits, konst(0x7FFFFFFFU, 32U), 32U),
            sign_shifted(sign_bit), 32U);
    };

    const auto operand_count = source.operands.size();
    const auto operand_failure = [&](const std::string& what) {
        return fail("FSIM-ELAB-VHFLT-003", what);
    };
    // A binary32 FLOAT operand (every FLOAT operand of a named subprogram).
    const auto float_at = [&](const std::size_t index)
        -> std::optional<Num> {
        if (index >= operand_count
            || !hir_vhdl_float_valued(source.operands[index])) {
            return std::nullopt;
        }
        return float_operand(source.operands[index]);
    };
    const auto magnitude_mask = [&](const RegisterId bits) {
        return binop(BinaryOperator::bit_and, bits, konst(0x7FFFFFFFU, 32U),
            32U);
    };
    const auto add_constant = [&](const RegisterId value,
                                  const std::uint64_t amount,
                                  const std::size_t width) {
        return binop(BinaryOperator::add_unsigned, value,
            konst(amount, width), width);
    };
    const auto subtract_constant = [&](const RegisterId value,
                                       const std::uint64_t amount,
                                       const std::size_t width) {
        return binop(BinaryOperator::subtract_unsigned, value,
            konst(amount, width), width);
    };
    // The unbiased exponent E (denormals: -126) of a payload and its
    // significand with the hidden bit, as 64 bits (break_number :258-296).
    // break_number :258-296 with denormalize off: a denormal reads as
    // 1.f * 2**(-expon_base-1) (:279-281); a zero keeps its zero fraction.
    const auto exponent_of = [&](const Class& c) {
        const auto field = widen(c.exponent, 32U, false);
        const auto is_zero_field = flag(BinaryOperator::equal, c.exponent,
            konst(0U, 8U));
        const auto field_zero_exponent = style.denormalize
            ? konst(static_cast<std::uint32_t>(-126), 32U)
            : choose(c.denormal, konst(static_cast<std::uint32_t>(-127), 32U),
                konst(static_cast<std::uint32_t>(-126), 32U));
        return choose(is_zero_field, field_zero_exponent,
            subtract_constant(field, 127U, 32U));
    };
    const auto significand_of = [&](const Class& c) {
        const auto is_zero_field = flag(BinaryOperator::equal, c.exponent,
            konst(0U, 8U));
        const auto fraction = widen(c.fraction, 64U, false);
        const auto hidden = style.denormalize
            ? konst(0U, 64U)
            : choose(c.denormal, konst(std::uint64_t { 1 } << 23U, 64U),
                konst(0U, 64U));
        return binop(BinaryOperator::bit_or, fraction,
            choose(is_zero_field, hidden,
                konst(std::uint64_t { 1 } << 23U, 64U)),
            64U);
    };
    // remainder :1586-1688 for two payloads without a metavalue.
    const auto remainder_core = [&](const RegisterId lbits,
                                    const RegisterId rbits) {
        const auto lc = classify(lbits);
        const auto rc = classify(rbits);
        const auto exponent_l = exponent_of(lc);
        const auto exponent_r = exponent_of(rc);
        const auto left = shift_const(ShiftOperator::logical_left,
            significand_of(lc), 3U);
        const auto right = shift_const(ShiftOperator::logical_left,
            significand_of(rc), 3U);
        const auto distance = binop(BinaryOperator::subtract_unsigned,
            exponent_l, exponent_r, 32U);
        const auto positive = flag(BinaryOperator::greater_signed, distance,
            konst(0U, 32U));
        const auto right_shifted = choose(positive,
            shift_by(ShiftOperator::logical_right, right, distance), right);
        const auto vanished = flag(BinaryOperator::equal, right_shifted,
            konst(0U, 64U));
        const auto divisor = choose(vanished, konst(1U, 64U), right_shifted);
        const auto remainder = binop(BinaryOperator::modulo_unsigned, left,
            divisor, 64U);
        const auto scaled = rarith(ScalarOperator::Multiply, itor(remainder),
            pow2(subtract_constant(exponent_l, 26U, 32U)));
        auto result = with_sign(real_to_bits(scaled), lc.sign);
        result = choose(vanished, konst(0U, 32U), result);
        const auto smaller = rcmp(ScalarOperator::Less,
            bits_to_real(magnitude_mask(lbits)),
            bits_to_real(magnitude_mask(rbits)));
        result = choose(smaller, lbits, result);
        result = choose(rc.inf, konst(0U, 32U), result);
        const auto invalid = lor(lor(lc.nan, rc.nan), lor(lc.inf, rc.zero));
        return choose(invalid, qnan_bits(), result);
    };

    // ---- 32-bit signed integer toolbox (exponent arithmetic) ----
    const auto k32 = [&](const std::int64_t value) {
        return konst(static_cast<std::uint64_t>(value) & UINT64_C(0xFFFFFFFF),
            32U);
    };
    const auto add32 = [&](const RegisterId lhs, const RegisterId rhs) {
        return binop(BinaryOperator::add_unsigned, lhs, rhs, 32U);
    };
    const auto sub32 = [&](const RegisterId lhs, const RegisterId rhs) {
        return binop(BinaryOperator::subtract_unsigned, lhs, rhs, 32U);
    };
    // A 64-bit value shifted by an unsigned 32-bit amount; an amount of 64
    // or more shifts everything out (numeric_std shift_left/shift_right).
    const auto var_shift = [&](const ShiftOperator operation,
                               const RegisterId value,
                               const RegisterId amount) {
        const auto big = flag(BinaryOperator::greater_unsigned, amount,
            konst(63U, 32U));
        const auto bounded = choose(big, konst(0U, 32U), amount);
        return choose(big, konst(0U, 64U),
            shift_by(operation, value, bounded));
    };
    // 2**count - 1 as 64 bits (all ones for a count of 64 or more).
    const auto low_ones = [&](const RegisterId count) {
        return binop(BinaryOperator::subtract_unsigned,
            var_shift(ShiftOperator::logical_left, konst(1U, 64U), count),
            konst(1U, 64U), 64U);
    };
    // find_leftmost (value, '1') of a value below 2**53 as a signed 32-bit
    // register: the index of its highest set bit, -1 for zero. The exponent
    // of the exactly converted REAL is that index.
    const auto leftmost = [&](const RegisterId value) {
        const auto real = itor(value);
        const auto field = widen(part(real, 52U, 11U), 32U, false);
        const auto index = subtract_constant(field, 1023U, 32U);
        return choose(flag(BinaryOperator::equal, value, konst(0U, 64U)),
            k32(-1), index);
    };
    // break_number (:258-296) of a finite payload, denormalize true: the
    // 24-bit significand (the hidden bit only for a normal number) and the
    // exponent in the body's "E - 1" form (zero and denormal: -127).
    struct Broken {
        RegisterId significand; // 64 bits
        RegisterId exponent;    // signed 32 bits
    };
    const auto break_bits = [&](const Class& c) {
        const auto field_zero = flag(BinaryOperator::equal, c.exponent,
            konst(0U, 8U));
        // A denormal with denormalize off: -expon_base-1 (:279-281).
        const auto zero_exponent = style.denormalize
            ? k32(-127)
            : choose(c.denormal, k32(-128), k32(-127));
        return Broken { significand_of(c),
            choose(field_zero, zero_exponent,
                subtract_constant(widen(c.exponent, 32U, false), 128U, 32U)) };
    };
    // normalize (fract, expon, sign, sticky, 8, 23, round_nearest, true,
    // nguard) :411-494 for the binary32 profile. `fract` holds `width` bits
    // (UNSIGNED (width-1 downto 0)), `expon` is the signed exponent
    // normalised by -1, `sign` and `sticky` are one bit each.
    const auto normalize_bits = [&](const RegisterId fract,
                                    const std::size_t width,
                                    const std::size_t nguard,
                                    const RegisterId expon,
                                    const RegisterId sign,
                                    const RegisterId sticky) {
        // shiftr := find_leftmost (fract) - fraction_width - nguard (:448).
        const auto zero = flag(BinaryOperator::equal, fract, konst(0U, 64U));
        const auto nonzero = lnot(zero);
        const auto shiftr0 = subtract_constant(
            leftmost(fract), 23U + nguard, 32U);
        const auto exp = add32(expon, shiftr0);
        // :450-460: denormal range exp <= -expon_base-1 = -128, a zero
        // result below -expon_base-fraction_width-1 = -151, infinity above
        // expon_base-1 = 126.
        // With denormalize off the denormal range is `exp < -expon_base-1`
        // and every such value is a zero (:450-460).
        const auto under = style.denormalize
            ? flag(BinaryOperator::less_equal_signed, exp, k32(-128))
            : flag(BinaryOperator::less_signed, exp, k32(-128));
        const auto in_range = flag(BinaryOperator::greater_equal_signed, exp,
            k32(-151));
        const auto denormal_path = style.denormalize
            ? land(nonzero, land(under, in_range))
            : konst(0U, 1U);
        const auto zero_result = style.denormalize
            ? lor(zero, land(under, lnot(in_range)))
            : lor(zero, under);
        const auto infinity_result = land(nonzero,
            land(lnot(under), flag(BinaryOperator::greater_signed, exp,
                                   k32(126))));
        // The denormal shift is -to_integer (expon + expon_base) (:458).
        const auto shiftr = choose(denormal_path,
            sub32(k32(0), add_constant(expon, 127U, 32U)), shiftr0);
        const auto exp_effective = choose(denormal_path, k32(-128), exp);
        // sfract := fract srl shiftr (a negative count shifts left).
        const auto non_negative = flag(BinaryOperator::greater_equal_signed,
            shiftr, k32(0));
        const auto positive = flag(BinaryOperator::greater_signed, shiftr,
            k32(0));
        const auto mask = konst((std::uint64_t { 1 } << width) - 1U, 64U);
        const auto sfract = choose(non_negative,
            var_shift(ShiftOperator::logical_right, fract, shiftr),
            binop(BinaryOperator::bit_and,
                var_shift(ShiftOperator::logical_left, fract,
                    sub32(k32(0), shiftr)),
                mask, 64U));
        auto round = konst(0U, 1U);
        if (nguard > 0U && style.round != 3) {
            // stickyx := sticky or smallfract (fract, shiftr-1) (:466-470):
            // the bits shifted out, then check_round (:128-139) with the
            // round bit sfract (nguard-1).
            const auto lost = flag(BinaryOperator::not_equal,
                binop(BinaryOperator::bit_and, fract,
                    low_ones(shiftr), 64U),
                konst(0U, 64U));
            const auto stickyx = choose(positive, lor(sticky, lost), sticky);
            const auto round_bit = part(sfract, nguard - 1U, 1U);
            const auto lowest = part(sfract, nguard, 1U);
            const auto below = nguard > 1U
                ? flag(BinaryOperator::not_equal,
                      binop(BinaryOperator::bit_and, sfract,
                          konst((std::uint64_t { 1 } << (nguard - 1U)) - 1U,
                              64U),
                          64U),
                      konst(0U, 64U))
                : konst(0U, 1U);
            if (style.round == 0) {
                round = land(round_bit, lor(lor(below, stickyx), lowest));
            } else {
                // round_inf rounds up a positive value, round_neginf a
                // negative one, when any remainder bit or the sticky bit
                // is set (check_round :122-139).
                const auto remainder = flag(BinaryOperator::not_equal,
                    binop(BinaryOperator::bit_and, sfract,
                        konst((std::uint64_t { 1 } << nguard) - 1U, 64U), 64U),
                    konst(0U, 64U));
                const auto any = lor(remainder, stickyx);
                round = land(any,
                    style.round == 1 ? lnot(sign) : sign);
            }
        }
        // rfract := sfract (fraction_width-1+nguard downto nguard); fp_round
        // (:230-244) carries into the exponent when it is all ones.
        const auto fraction = binop(BinaryOperator::bit_and,
            shift_const(ShiftOperator::logical_right, sfract, nguard),
            konst(0x7FFFFFU, 64U), 64U);
        const auto all_ones = flag(BinaryOperator::equal, fraction,
            konst(0x7FFFFFU, 64U));
        const auto carry = land(round, all_ones);
        const auto rexp = choose(carry, add_constant(exp_effective, 1U, 32U),
            exp_effective);
        const auto rounded = choose(round,
            choose(all_ones, konst(0U, 64U),
                add_constant(fraction, 1U, 64U)),
            fraction);
        // rexpon := rexp (7 downto 0) with the top bit inverted.
        const auto field = binop(BinaryOperator::bit_xor,
            binop(BinaryOperator::bit_and, rexp, konst(0xFFU, 32U), 32U),
            konst(0x80U, 32U), 32U);
        auto bits = binop(BinaryOperator::bit_or,
            shift_const(ShiftOperator::logical_left, field, 23U),
            widen(part(rounded, 0U, 23U), 32U, false), 32U);
        bits = choose(infinity_result, konst(0x7F800000U, 32U), bits);
        bits = choose(zero_result, konst(0U, 32U), bits);
        // result (exponent_width) := sign (:491), also on zero and infinity.
        return binop(BinaryOperator::bit_or, bits, sign_shifted(sign), 32U);
    };

    // ===== E2 F2c: the body's algorithms for a style other than the host
    // double's (round_nearest, 3 guard bits, check_error, denormalize) =====
    const auto guard_bits = static_cast<std::size_t>(style.guard);
    const auto one_bit = [&](const bool value) {
        return konst(value ? 1U : 0U, 1U);
    };
    // The magnitude `m` (a REAL >= 0) on the binary32 grid: the 31-bit
    // pattern rounded by the style's round_style for the sign `negative`
    // (round_inf rounds a positive value up, round_neginf a negative one;
    // the pattern order is the magnitude order).
    const auto round_grid = [&](const RegisterId m, const RegisterId negative) {
        const auto nearest = binop(BinaryOperator::bit_and, real_to_bits(m),
            konst(0x7FFFFFFFU, 32U), 32U);
        if (style.round == 0) {
            return nearest;
        }
        const auto host = bits_to_real(nearest);
        const auto above = rcmp(ScalarOperator::Greater, host, m);
        const auto below = rcmp(ScalarOperator::Less, host, m);
        const auto down = choose(above, subtract_constant(nearest, 1U, 32U),
            nearest);
        if (style.round == 3) {
            return down;
        }
        const auto up = choose(below, add_constant(nearest, 1U, 32U), nearest);
        return choose(style.round == 1 ? lnot(negative) : negative, up, down);
    };
    // to_float (REAL) :2569-2656 under the style: test_boundary :149-205
    // (zero below 2**-149, or 2**-127 with denormalize off; infinity from
    // 2**129; [2**128, 2**129) keeps the exponent field all ones), then the
    // body's rounding of the fraction (:2625-2640).
    const auto real_to_bits_styled = [&](const RegisterId real) {
        if (style.round == 0 && style.denormalize) {
            return real_to_body_bits(real);
        }
        const auto zero = real_const(0.0);
        const auto negative = rcmp(ScalarOperator::Less, real, zero);
        const auto negated = rarith(ScalarOperator::Subtract, zero, real);
        const auto magnitude = choose(negative, negated, real);
        const auto host = round_grid(magnitude, negative);
        const auto tiny = rcmp(ScalarOperator::Less, magnitude,
            real_const(std::ldexp(1.0, style.denormalize ? -149 : -127)));
        const auto huge = rcmp(ScalarOperator::GreaterEqual, magnitude,
            real_const(std::ldexp(1.0, 129)));
        const auto big = land(
            rcmp(ScalarOperator::GreaterEqual, magnitude,
                real_const(std::ldexp(1.0, 128))),
            lnot(huge));
        const auto scaled = rarith(ScalarOperator::Multiply, magnitude,
            real_const(std::ldexp(1.0, -128)));
        const auto rounded = round_grid(scaled, negative);
        const auto carry = flag(BinaryOperator::greater_equal_unsigned,
            rounded, konst(0x40000000U, 32U));
        const auto special = choose(carry, konst(0U, 32U),
            binop(BinaryOperator::bit_or,
                binop(BinaryOperator::bit_and, rounded, konst(0x7FFFFFU, 32U),
                    32U),
                konst(0x7F800000U, 32U), 32U));
        auto bits = host;
        if (!style.denormalize) {
            // [2**-127, 2**-126): exponent field 0 with the fraction of
            // m / 2**-127 (:187-205, test_boundary "can still represent").
            const auto middle = land(
                rcmp(ScalarOperator::GreaterEqual, magnitude,
                    real_const(std::ldexp(1.0, -127))),
                rcmp(ScalarOperator::Less, magnitude,
                    real_const(std::ldexp(1.0, -126))));
            const auto aligned = round_grid(rarith(ScalarOperator::Multiply,
                magnitude, real_const(std::ldexp(1.0, 127))), negative);
            bits = choose(middle,
                subtract_constant(aligned, 0x3F800000U, 32U), bits);
        }
        bits = choose(big, special, bits);
        bits = choose(huge, konst(0x7F800000U, 32U), bits);
        bits = choose(tiny, konst(0U, 32U), bits);
        return binop(BinaryOperator::bit_or, bits,
            shift_const(ShiftOperator::logical_left,
                widen(negative, 32U, false), 31U),
            32U);
    };
    // to_float (INTEGER / SIGNED / UNSIGNED) :2659-2860 under the style: the
    // magnitude rounded by check_round with its remainder bits.
    const auto int_to_bits_styled = [&](const RegisterId value,
                                        const std::size_t width,
                                        const bool is_signed) {
        if (style.round == 0) {
            return int_to_bits(value, width, is_signed);
        }
        const auto narrow = to_two_state(value);
        const auto wide = widen(narrow, 64U, is_signed);
        const auto negative = is_signed ? part(wide, 63U, 1U)
                                        : konst(0U, 1U);
        const auto negated = binop(BinaryOperator::subtract_unsigned,
            konst(0U, 64U), wide, 64U);
        auto magnitude = choose(negative, negated, wide);
        std::size_t drop = 0U;
        if (width > 53U) {
            drop = width - 53U;
            const auto lost = flag(BinaryOperator::not_equal,
                binop(BinaryOperator::bit_and, magnitude,
                    konst((std::uint64_t { 1 } << drop) - 1U, 64U), 64U),
                konst(0U, 64U));
            magnitude = binop(BinaryOperator::bit_or,
                shift_const(ShiftOperator::logical_right, magnitude, drop),
                widen(lost, 64U, false), 64U);
        }
        // value = magnitude * 2**drop; with three guard bits expon = 25+drop
        // gives the result exponent leftmost+drop.
        return normalize_bits(magnitude, 62U, 3U,
            k32(static_cast<std::int64_t>(25U + drop)), negative,
            konst(0U, 1U));
    };
    // A FLOAT, REAL or INTEGER operand of an operator, as binary32 (the
    // other operand is rounded to the FLOAT type first: "+"(FLOAT, REAL)
    // :3752, to_float(r, l'high, -l'low)).
    const auto numeric_operand = [&](const semantic::ExpressionId id)
        -> std::optional<Num> {
        if (hir_vhdl_float_valued(id)) {
            return float_operand(id);
        }
        if (hir_vhdl_expression_is_real(id)) {
            const auto real = lower_hir_expression(id, 64U, ScalarKind::Real);
            if (!real) {
                return std::nullopt;
            }
            const auto bits = real_to_bits_styled(*real);
            return Num { bits, std::nullopt, logic9_copy(bits) };
        }
        if (hir_expression_domain(id, hir_process_scope_)
            == std::optional { frontend::ValueDomain::Integer }) {
            const auto width = hir_expression_width(id, hir_process_scope_)
                                   .value_or(32U);
            const auto integer = lower_hir_expression(id, width);
            if (!integer) {
                return std::nullopt;
            }
            const auto bits = int_to_bits_styled(*integer, width, true);
            return Num { bits, std::nullopt, logic9_copy(bits) };
        }
        return std::nullopt;
    };
    const auto signed_zero_bits = [&](const RegisterId sign) {
        return with_sign(konst(0U, 32U), sign);
    };
    const auto signed_inf_bits = [&](const RegisterId sign) {
        return with_sign(konst(0x7F800000U, 32U), sign);
    };
    // add (:726-860) for operands that are not metavalues: the special
    // classes of the body, else its integer algorithm with `guard` guard
    // bits, normalized by the style.
    const auto add_value = [&](const RegisterId lbits, const RegisterId rbits,
                               const bool check_error) {
        const std::size_t g = guard_bits;
        const auto lc = classify(lbits, check_error);
        const auto rc = classify(rbits, check_error);
        const auto bl = break_bits(lc);
        const auto br = break_bits(rc);
        const auto fractl = shift_const(ShiftOperator::logical_left,
            bl.significand, g);
        const auto fractr = shift_const(ShiftOperator::logical_left,
            br.significand, g);
        const auto high = static_cast<std::int64_t>(24U + g);
        const auto shiftx = sub32(bl.exponent, br.exponent);
        const auto far_right = flag(BinaryOperator::less_signed, shiftx,
            k32(-high));
        const auto below_zero = flag(BinaryOperator::less_signed, shiftx,
            k32(0));
        const auto same_exponent = flag(BinaryOperator::equal, shiftx,
            k32(0));
        const auto far_left = flag(BinaryOperator::greater_signed, shiftx,
            k32(high));
        const auto right_first = lor(far_right, below_zero);
        const auto r_larger = flag(BinaryOperator::greater_unsigned, fractr,
            fractl);
        const auto count = sub32(k32(0), shiftx);
        const auto zero64 = konst(0U, 64U);
        const auto fractc = choose(right_first, fractr,
            choose(same_exponent, choose(r_larger, fractr, fractl), fractl));
        const auto rexpon = choose(right_first, br.exponent, bl.exponent);
        const auto leftright = choose(right_first, one_bit(false),
            choose(same_exponent, lnot(r_larger), one_bit(true)));
        // :1039-1085 of add: cases a..e of the body, in its order.
        const auto fracts_shifted = choose(far_right, zero64,
            choose(below_zero,
                var_shift(ShiftOperator::logical_right, fractl, count),
                choose(same_exponent, choose(r_larger, fractl, fractr),
                    choose(far_left, zero64,
                        var_shift(ShiftOperator::logical_right, fractr,
                            shiftx)))));
        const auto nonzero_of = [&](const RegisterId value) {
            return flag(BinaryOperator::not_equal, value, zero64);
        };
        const auto sticky_b = nonzero_of(binop(BinaryOperator::bit_and, fractl,
            low_ones(add_constant(count, 1U, 32U)), 64U));
        const auto sticky_e = nonzero_of(binop(BinaryOperator::bit_and, fractr,
            low_ones(add_constant(shiftx, 1U, 32U)), 64U));
        const auto sticky = choose(far_right, nonzero_of(fractl),
            choose(below_zero, sticky_b,
                choose(same_exponent, one_bit(false),
                    choose(far_left, nonzero_of(fractr), sticky_e))));
        const auto fracts = binop(BinaryOperator::bit_or, fracts_shifted,
            widen(sticky, 64U, false), 64U);
        const auto same_sign = flag(BinaryOperator::equal, lc.sign, rc.sign);
        const auto mask = konst((std::uint64_t { 1 } << (25U + g)) - 1U, 64U);
        const auto ufract = binop(BinaryOperator::bit_and,
            choose(same_sign,
                binop(BinaryOperator::add_unsigned, fractc, fracts, 64U),
                binop(BinaryOperator::subtract_unsigned, fractc, fracts, 64U)),
            mask, 64U);
        auto sign = choose(same_sign, lc.sign,
            choose(leftright, lc.sign, rc.sign));
        sign = choose(flag(BinaryOperator::equal, ufract, zero64),
            one_bit(false), sign);
        auto result = normalize_bits(ufract, 25U + g, g, rexpon, sign, sticky);
        // The special classes in the body's order of precedence.
        const auto l_pos_inf = land(lc.inf, lnot(lc.sign));
        const auto l_neg_inf = land(lc.inf, lc.sign);
        const auto r_pos_inf = land(rc.inf, lnot(rc.sign));
        const auto r_neg_inf = land(rc.inf, rc.sign);
        result = choose(land(land(lc.zero, lc.sign), land(rc.zero, rc.sign)),
            konst(0x80000000U, 32U), result);
        result = choose(lor(l_neg_inf, r_neg_inf), konst(0xFF800000U, 32U),
            result);
        result = choose(lor(l_pos_inf, r_pos_inf), konst(0x7F800000U, 32U),
            result);
        result = choose(lor(land(l_pos_inf, r_neg_inf),
                            land(l_neg_inf, r_pos_inf)),
            qnan_bits(), result);
        return choose(lor(lc.nan, rc.nan), qnan_bits(), result);
    };
    // multiply (:862-960).
    const auto multiply_value = [&](const RegisterId lbits,
                                    const RegisterId rbits) {
        const std::size_t g = guard_bits;
        const auto lc = classify(lbits);
        const auto rc = classify(rbits);
        const auto bl = break_bits(lc);
        const auto br = break_bits(rc);
        const auto shift_l = sub32(k32(23), leftmost(bl.significand));
        const auto shift_r = sub32(k32(23), leftmost(br.significand));
        const auto fract_r = choose(rc.denormal,
            var_shift(ShiftOperator::logical_left, br.significand, shift_r),
            br.significand);
        const auto fract_l = choose(rc.denormal, bl.significand,
            choose(lc.denormal,
                var_shift(ShiftOperator::logical_left, bl.significand,
                    shift_l),
                bl.significand));
        const auto shifty = choose(rc.denormal, shift_r,
            choose(lc.denormal, shift_l, k32(0)));
        const auto rexpon = add_constant(
            sub32(add32(bl.exponent, br.exponent), shifty), 1U, 32U);
        const auto product = binop(BinaryOperator::multiply_unsigned, fract_l,
            fract_r, 64U);
        const auto drop = 23U - g;
        const auto sfract = shift_const(ShiftOperator::logical_right, product,
            drop);
        const auto sticky = flag(BinaryOperator::not_equal,
            binop(BinaryOperator::bit_and, product,
                konst((std::uint64_t { 1 } << drop) - 1U, 64U), 64U),
            konst(0U, 64U));
        const auto sign = flag(BinaryOperator::bit_xor, lc.sign, rc.sign);
        auto result = normalize_bits(sfract, 25U + g, g, rexpon, sign, sticky);
        result = choose(lor(lc.inf, rc.inf), signed_inf_bits(sign), result);
        result = choose(lor(land(lc.inf, rc.zero), land(rc.inf, lc.zero)),
            qnan_bits(), result);
        return choose(lor(lc.nan, rc.nan), qnan_bits(), result);
    };
    // divide (:1128-1260): the body's class order, then the restoring
    // division floor (ulfract * 2**(fw+g+1) / urfract) :975-1000, sticky '1'.
    const auto divide_value = [&](const RegisterId lbits,
                                  const RegisterId rbits) {
        const std::size_t g = guard_bits;
        const auto lc = classify(lbits);
        const auto rc = classify(rbits);
        const auto bl = break_bits(lc);
        const auto br = break_bits(rc);
        const auto shift_r = sub32(k32(23), leftmost(br.significand));
        const auto shift_l = sub32(k32(23), leftmost(bl.significand));
        const auto urfract = choose(rc.denormal,
            var_shift(ShiftOperator::logical_left, br.significand, shift_r),
            br.significand);
        const auto ulfract = choose(lc.denormal,
            var_shift(ShiftOperator::logical_left, bl.significand, shift_l),
            bl.significand);
        auto rexpon = sub32(sub32(bl.exponent, br.exponent), k32(2));
        rexpon = choose(rc.denormal, add32(rexpon, shift_r), rexpon);
        rexpon = choose(lc.denormal, sub32(rexpon, shift_l), rexpon);
        const auto divisor = choose(
            flag(BinaryOperator::equal, urfract, konst(0U, 64U)),
            konst(1U, 64U), urfract);
        const auto quotient = binop(BinaryOperator::divide_unsigned,
            shift_const(ShiftOperator::logical_left, ulfract, 24U + g),
            divisor, 64U);
        const auto sfract = binop(BinaryOperator::bit_and, quotient,
            konst((std::uint64_t { 1 } << (25U + g)) - 1U, 64U), 64U);
        const auto sign = flag(BinaryOperator::bit_xor, lc.sign, rc.sign);
        const auto general = normalize_bits(sfract, 25U + g, g, rexpon, sign,
            konst(1U, 1U));
        // l finite divisor: nan, infinity, zero decide before the quotient.
        auto finite_divisor = choose(lc.zero, signed_zero_bits(sign), general);
        finite_divisor = choose(lc.inf, signed_inf_bits(sign), finite_divisor);
        finite_divisor = choose(lc.nan, qnan_bits(), finite_divisor);
        const auto zero_divisor = choose(lor(lc.zero, lc.nan), qnan_bits(),
            signed_inf_bits(sign));
        const auto inf_divisor = choose(lor(lc.inf, lc.nan), qnan_bits(),
            signed_zero_bits(sign));
        auto result = choose(rc.zero, zero_divisor,
            choose(rc.inf, inf_divisor, finite_divisor));
        return choose(rc.nan, qnan_bits(), result);
    };
    // remainder (:1586-1688) for two payloads, `check_error` classes, the
    // body's guard-bit integer remainder normalized by the style.
    const auto remainder_value = [&](const RegisterId lbits,
                                     const RegisterId rbits,
                                     const bool check_error) {
        const std::size_t g = guard_bits;
        const auto lc = classify(lbits, check_error);
        const auto rc = classify(rbits, check_error);
        const auto exponent_l = exponent_of(lc);
        const auto exponent_r = exponent_of(rc);
        const auto left = shift_const(ShiftOperator::logical_left,
            significand_of(lc), g);
        const auto right = shift_const(ShiftOperator::logical_left,
            significand_of(rc), g);
        const auto distance = sub32(exponent_l, exponent_r);
        const auto positive = flag(BinaryOperator::greater_signed, distance,
            k32(0));
        const auto right_shifted = choose(positive,
            var_shift(ShiftOperator::logical_right, right, distance), right);
        const auto vanished = flag(BinaryOperator::equal, right_shifted,
            konst(0U, 64U));
        const auto divisor = choose(vanished, konst(1U, 64U), right_shifted);
        const auto remainder = binop(BinaryOperator::modulo_unsigned, left,
            divisor, 64U);
        auto result = normalize_bits(remainder, 24U + g, g,
            sub32(exponent_l, k32(1)), lc.sign, konst(0U, 1U));
        result = choose(vanished, konst(0U, 32U), result);
        const auto smaller = rcmp(ScalarOperator::Less,
            bits_to_real(magnitude_mask(lbits)),
            bits_to_real(magnitude_mask(rbits)));
        result = choose(smaller, lbits, result);
        result = choose(rc.inf, konst(0U, 32U), result);
        const auto invalid = lor(lor(lc.nan, rc.nan), lor(lc.inf, rc.zero));
        return choose(invalid, qnan_bits(), result);
    };
    // std_ulogic "xor" of the two sign bits as they are written (a
    // metavalue operand gives an 'X' sign): `l(l'high) xor r(r'high)`.
    const auto raw_sign_xor = [&](const RegisterId lraw,
                                  const RegisterId rraw) {
        const auto destination = allocate_register(
            1U, frontend::ValueDomain::Logic9);
        process_.operations.emplace_back(Binary {
            BinaryOperator::bit_xor, destination, part(lraw, 31U, 1U),
            part(rraw, 31U, 1U) });
        return destination;
    };
    // `bits` (two-state) as a FLOAT whose sign bit is `sign` when `use_sign`
    // holds, else the sign bit of `bits`.
    const auto with_logic_sign = [&](const RegisterId bits,
                                     const RegisterId use_sign,
                                     const RegisterId sign) {
        const auto value = logic9_copy(bits);
        const auto result = allocate_register(32U,
            frontend::ValueDomain::Logic9);
        process_.operations.emplace_back(Insert { result, value,
            choose(use_sign, sign, part(value, 31U, 1U)), 31U });
        return result;
    };
    const auto all_unknown = [&]() {
        return load_constant(PackedLogic4(32U, Logic4::x),
            frontend::ValueDomain::Logic9);
    };

    // ===== the unary "-" and "abs" (G.5.3, :691-721) =====
    if (is_unary) {
        const auto operand = float_operand(source.operands.front());
        if (!operand) {
            return { true, std::nullopt };
        }
        if (source.operator_symbol == support::VhdlOperator::abs) {
            // Sign bit forced to '0' (:699); a metavalue makes every other
            // bit 'X' (to_01 (arg, 'X')).
            auto pattern = PackedLogic4(32U, Logic4::x);
            pattern.set(31U, Logic4::zero);
            const auto unknown = load_constant(pattern.promoted_to_logic9(),
                frontend::ValueDomain::Logic9);
            return handled(choose(*operand->metavalue, unknown,
                logic9_copy(magnitude_mask(operand->bits))));
        }
        // The sign bit inverted (:707-721).
        return handled(finish(
            binop(BinaryOperator::bit_xor, operand->bits,
                konst(0x80000000U, 32U), 32U),
            operand->metavalue));
    }

    // ===== operators and their named forms with FLOAT/REAL/INTEGER =====
    enum class Operation {
        add, subtract, multiply, divide, remainder, modulo,
        eq, ne, lt, le, gt, ge
    };
    std::optional<Operation> operation;
    if (is_binary) {
        using Op = support::VhdlOperator;
        const auto op = source.operator_symbol;
        operation = op == Op::plus ? Operation::add
            : op == Op::minus      ? Operation::subtract
            : op == Op::times      ? Operation::multiply
            : op == Op::divide     ? Operation::divide
            : op == Op::rem        ? Operation::remainder
            : op == Op::mod        ? Operation::modulo
            : op == Op::eq         ? Operation::eq
            : op == Op::ne         ? Operation::ne
            : op == Op::lt         ? Operation::lt
            : op == Op::le         ? Operation::le
            : op == Op::gt         ? Operation::gt
                                   : Operation::ge;
    } else {
        switch (name) {
        case Name::add: operation = Operation::add; break;
        case Name::subtract: operation = Operation::subtract; break;
        case Name::multiply: operation = Operation::multiply; break;
        case Name::divide: operation = Operation::divide; break;
        case Name::remainder: operation = Operation::remainder; break;
        case Name::modulo: operation = Operation::modulo; break;
        case Name::eq: operation = Operation::eq; break;
        case Name::ne: operation = Operation::ne; break;
        case Name::lt: operation = Operation::lt; break;
        case Name::le: operation = Operation::le; break;
        case Name::gt: operation = Operation::gt; break;
        case Name::ge: operation = Operation::ge; break;
        default: break;
        }
    }
    if (operation) {
        if (operand_count < 2U) {
            return operand_failure("binary32 operator '" + source.text
                + "' requires two operands");
        }
        const auto lhs = numeric_operand(source.operands[0]);
        const auto rhs = lhs ? numeric_operand(source.operands[1])
                             : std::nullopt;
        if (!lhs || !rhs) {
            return operand_failure("binary32 operator '" + source.text
                + "' requires FLOAT, REAL or INTEGER operands");
        }
        const auto metavalue = merge_meta(lhs->metavalue, rhs->metavalue);
        if (!style.check_error
            && (*operation == Operation::eq || *operation == Operation::ne
                || *operation == Operation::lt || *operation == Operation::le
                || *operation == Operation::gt
                || *operation == Operation::ge)) {
            // eq/lt/gt (:1834-2068) compare the bit patterns, a NaN
            // included, without the unordered test: not lowered.
            return fail("FSIM-ELAB-VHFLT-001",
                "a floating relation with check_error false (the argument "
                "or float_check_error) is not implemented by the binary32 "
                "profile");
        }
        const auto left = bits_to_real(lhs->bits);
        const auto right = bits_to_real(rhs->bits);
        const auto relation = [&](const ScalarOperator relational) {
            auto result = rcmp(relational, left, right);
            // A metavalue operand is unordered: only "/=" holds
            // (eq, ne, Unordered :1834-2049, :4888).
            if (metavalue) {
                result = choose(*metavalue,
                    konst(*operation == Operation::ne ? 1U : 0U, 1U), result);
            }
            return handled(boolean_result(result));
        };
        switch (*operation) {
        case Operation::eq: return relation(ScalarOperator::Equal);
        case Operation::ne: return relation(ScalarOperator::NotEqual);
        case Operation::lt: return relation(ScalarOperator::Less);
        case Operation::le: return relation(ScalarOperator::LessEqual);
        case Operation::gt: return relation(ScalarOperator::Greater);
        case Operation::ge: return relation(ScalarOperator::GreaterEqual);
        case Operation::remainder:
        case Operation::modulo: {
            // remainder :1586-1688, modulo :1691-1749.
            if (*operation == Operation::remainder) {
                return handled(finish(style.is_default()
                        ? remainder_core(lhs->bits, rhs->bits)
                        : remainder_value(lhs->bits, rhs->bits,
                            style.check_error),
                    metavalue));
            }
            const auto lc = classify(lhs->bits);
            const auto rc = classify(rhs->bits);
            const auto special = lor(lor(lc.nan, rc.nan),
                lor(lor(lc.inf, rc.zero), rc.inf));
            // modulo calls remainder and add with check_error => false.
            const auto core = style.is_default()
                ? remainder_core(
                    magnitude_mask(lhs->bits), magnitude_mask(rhs->bits))
                : remainder_value(magnitude_mask(lhs->bits),
                    magnitude_mask(rhs->bits), false);
            const auto signed_core = choose(lc.sign,
                binop(BinaryOperator::bit_xor, core, konst(0x80000000U, 32U),
                    32U),
                core);
            const auto core_zero = flag(BinaryOperator::equal,
                magnitude_mask(signed_core), konst(0U, 32U));
            const auto same_sign = flag(BinaryOperator::equal, lc.sign,
                rc.sign);
            const auto sum = style.is_default()
                ? canonical(real_to_bits(rarith(
                    ScalarOperator::Add, bits_to_real(signed_core), right)))
                : add_value(signed_core, rhs->bits, false);
            auto result = choose(lor(same_sign, core_zero), signed_core, sum);
            result = choose(special, core, result);
            return handled(finish(result, metavalue));
        }
        default:
            break;
        }
        const auto arithmetic = *operation == Operation::add
            ? ScalarOperator::Add
            : *operation == Operation::subtract ? ScalarOperator::Subtract
            : *operation == Operation::multiply ? ScalarOperator::Multiply
                                                : ScalarOperator::Divide;
        if (*operation == Operation::divide) {
            // divide (:1140-1260): the class of r decides first. A
            // metavalue r gives 'X'; a NaN r a quiet NaN; an infinite r a
            // quiet NaN for an infinite or NaN l, else a zero; a zero r a
            // quiet NaN for a zero or NaN l, else (after the error report,
            // :1185-1187) an infinity; a finite r looks at l, where a
            // metavalue gives 'X'. The sign of those zeros and infinities
            // is `l(l'high) xor r(r'high)` as written, so a metavalue
            // dividend gives them its raw sign bits.
            const auto lc = classify(lhs->bits);
            const auto rc = classify(rhs->bits);
            const auto no_flag = konst(0U, 1U);
            const auto lmeta = lhs->metavalue ? *lhs->metavalue : no_flag;
            const auto rmeta = rhs->metavalue ? *rhs->metavalue : no_flag;
            const auto lzero = land(lc.zero, lnot(lmeta));
            const auto rnormal = lnot(lor(lor(rc.nan, rc.inf),
                lor(rc.zero, rmeta)));
            const auto holds = lnot(land(land(rc.zero, lnot(rmeta)),
                lnot(lor(lzero, lc.nan))));
            runtime_assert(holds, "DIVIDE: Floating Point divide by zero",
                runtime::simir::AssertionSeverity::error);
            const auto host = style.is_default()
                ? canonical(real_to_bits(rarith(arithmetic, left, right)))
                : divide_value(lhs->bits, rhs->bits);
            // A metavalue dividend carries a zero payload: the zero or
            // infinity the body returns for an infinite or zero divisor.
            auto bits = choose(land(lmeta, rc.inf), konst(0U, 32U), host);
            bits = choose(land(lmeta, rc.zero), konst(0x7F800000U, 32U), bits);
            const auto raw_sign = land(lmeta, lor(rc.inf, rc.zero));
            const auto unknown = lor(rmeta, land(rnormal, lmeta));
            if (!lhs->metavalue && !rhs->metavalue) {
                return handled(finish(host, std::nullopt));
            }
            return handled(choose(unknown, all_unknown(),
                with_logic_sign(bits, raw_sign,
                    raw_sign_xor(lhs->raw, rhs->raw))));
        }
        if (!style.is_default()) {
            // add, subtract and multiply by the body's algorithm.
            RegisterId value = *operation == Operation::multiply
                ? multiply_value(lhs->bits, rhs->bits)
                : add_value(lhs->bits,
                    *operation == Operation::subtract
                        ? binop(BinaryOperator::bit_xor, rhs->bits,
                            konst(0x80000000U, 32U), 32U)
                        : rhs->bits,
                    style.check_error);
            return handled(finish(value, metavalue));
        }
        // Rounded once to binary32 (round_nearest); an invalid operation or
        // a NaN operand gives the body's qnanfp (:757-763, :925-936).
        return handled(finish(
            canonical(real_to_bits(rarith(arithmetic, left, right))),
            metavalue));
    }

    // ===== constants (:4934-5069), plain and size_res forms =====
    if (float_constant_name(name)) {
        if (!size_arguments_ok(0U)) {
            return fail("FSIM-ELAB-VHFLT-001",
                "the floating profile requires the sizes (8, 23) or a "
                "binary32 FLOAT as size_res");
        }
        const auto value = name == Name::neg_zerofp ? UINT32_C(0x80000000)
            : name == Name::nanfp                   ? UINT32_C(0x7FC00000)
            : name == Name::qnanfp                  ? UINT32_C(0x7F800001)
            : name == Name::pos_inffp               ? UINT32_C(0x7F800000)
            : name == Name::neg_inffp               ? UINT32_C(0xFF800000)
                                                    : UINT32_C(0);
        return handled(finish(konst(value, 32U), std::nullopt));
    }

    // ===== to_float (:2540-2876) =====
    if (name == Name::to_float) {
        if (operand_count < 1U || !size_arguments_ok(1U)) {
            return fail("FSIM-ELAB-VHFLT-001",
                "the floating profile requires to_float sizes (8, 23) or a "
                "binary32 FLOAT as size_res");
        }
        const auto written_argument = actual_at(0U);
        if (!written_argument) {
            return operand_failure("to_float requires its first argument");
        }
        const auto argument = *written_argument;
        const auto kind = provided_of(argument);
        const auto width = hir_expression_width(argument, hir_process_scope_)
                               .value_or(0U);
        if (kind == Provided::std_ulogic_vector
            || kind == Provided::std_logic_vector) {
            // The bits reinterpreted (:2862-2876).
            if (width != 32U) {
                return operand_failure(
                    "to_float of a bit vector requires 32 bits");
            }
            const auto raw = lower_hir_expression(argument, 32U);
            return { true, raw };
        }
        if (kind == Provided::numeric_std_unsigned
            || kind == Provided::numeric_std_signed) {
            if (width == 0U || width > 64U) {
                return operand_failure(
                    "to_float of UNSIGNED/SIGNED requires 1 to 64 bits");
            }
            const auto raw = lower_hir_expression(argument, width);
            if (!raw) {
                return { true, std::nullopt };
            }
            const auto metavalue = has_metavalue(*raw);
            const auto known = zero_if(metavalue, *raw);
            return handled(finish(
                int_to_bits_styled(known, width,
                    kind == Provided::numeric_std_signed),
                metavalue));
        }
        const auto converted = numeric_operand(argument);
        if (!converted || hir_vhdl_float_valued(argument)) {
            return operand_failure(
                "to_float requires an INTEGER, REAL, UNSIGNED, SIGNED or "
                "bit vector operand");
        }
        return handled(finish(converted->bits, std::nullopt));
    }

    // ===== to_float32 / resize with the binary32 sizes: bits unchanged
    // (:2385-2489) =====
    if (name == Name::resize || name == Name::to_float32) {
        // The same size: the body copies the bits whatever round_style,
        // check_error and denormalize say (:2455-2487).
        if (operand_count < 1U || !hir_vhdl_float_valued(source.operands[0])
            || (name == Name::resize && !size_arguments_ok(1U))) {
            return fail("FSIM-ELAB-VHFLT-003",
                "the floating profile resizes a binary32 FLOAT to the "
                "binary32 sizes only");
        }
        return { true, lower_hir_expression(source.operands[0], 32U) };
    }

    // ===== bit conversions: the bits of the operand (:404-407) =====
    if (packed_result_name(name)) {
        if (operand_count != 1U || !hir_vhdl_float_valued(source.operands[0])) {
            return operand_failure(
                "binary32 vector conversion requires one FLOAT operand");
        }
        return { true, lower_hir_expression(source.operands[0], 32U) };
    }

    // ===== copysign :4578 =====
    if (name == Name::copysign) {
        if (operand_count != 2U || !hir_vhdl_float_valued(source.operands[0])
            || !hir_vhdl_float_valued(source.operands[1])) {
            return operand_failure("copysign requires two FLOAT operands");
        }
        const auto x = lower_hir_expression(source.operands[0], 32U);
        const auto y = x ? lower_hir_expression(source.operands[1], 32U)
                         : std::nullopt;
        if (!x || !y) {
            return { true, std::nullopt };
        }
        const auto result = allocate_register(32U, register_domain(*x));
        process_.operations.emplace_back(Insert {
            result, *x, part(*y, 31U, 1U), 31U });
        return handled(result);
    }

    // ===== classfp (:588-647): the position of the valid_fpstate literal
    // (nan 0, quiet_nan 1, neg_inf 2, neg_normal 3, neg_denormal 4,
    // neg_zero 5, pos_zero 6, pos_denormal 7, pos_normal 8, pos_inf 9,
    // isx 10; float_generic_pkg :156-167) =====
    if (name == Name::classfp) {
        const auto operand = float_at(0U);
        if (!operand || operand_count < 1U || operand_count > 2U) {
            return operand_failure(
                "classfp requires one binary32 FLOAT operand and an optional "
                "check_error");
        }
        // check_error (default float_check_error = true): with it off an
        // all-ones exponent is an ordinary normal number (:604-630).
        // check_error is a locally static argument (style).
        const auto check = one_bit(style.check_error);
        const auto c = classify(operand->bits);
        const auto position = [&](const unsigned value) {
            return konst(value, 4U);
        };
        const auto pick = [&](const RegisterId negative, const unsigned when_negative,
                              const unsigned when_positive) {
            return choose(negative, position(when_negative),
                position(when_positive));
        };
        auto result = pick(c.sign, 3U, 8U);                    // normal
        result = choose(c.denormal, pick(c.sign, 4U, 7U), result);
        result = choose(c.zero, pick(c.sign, 5U, 6U), result);
        result = choose(land(check, c.inf), pick(c.sign, 2U, 9U), result);
        result = choose(land(check, c.nan),
            choose(c.snan, position(0U), position(1U)), result);
        // to_01 (x, 'X') with a metavalue: arg (0) = 'X' (:597-599).
        result = choose(*operand->metavalue, position(10U), result);
        return handled(result);
    }

    // ===== the predicates on one FLOAT operand =====
    if (name == Name::is_negative) {
        const auto operand = float_at(0U);
        if (!operand || operand_count != 1U) {
            return operand_failure("is_negative requires one FLOAT operand");
        }
        // to_x01 (arg (arg'high)) = '1' (:1825-1829), whatever the other
        // bits hold.
        const auto sign = part(operand->raw, 31U, 1U);
        const auto domain = register_domain(sign);
        const auto is_one = flag(BinaryOperator::case_equal, sign,
            load_constant(PackedLogic4::from_logic9_msb_string("1"), domain));
        const auto is_high = flag(BinaryOperator::case_equal, sign,
            load_constant(PackedLogic4::from_logic9_msb_string("H"), domain));
        return handled(boolean_result(lor(is_one, is_high)));
    }
    if (name == Name::finite || name == Name::isnan) {
        const auto operand = float_at(0U);
        if (!operand || operand_count != 1U) {
            return operand_failure(std::string { "finite/isnan" }
                + " require one FLOAT operand");
        }
        // finite is TRUE only for an infinity (:4905-4916); isnan for a
        // nan or quiet_nan (:4919-4932); a metavalue is neither.
        const auto c = classify(operand->bits);
        auto result = name == Name::finite ? c.inf : c.nan;
        result = land(result, lnot(*operand->metavalue));
        return handled(boolean_result(result));
    }
    if (name == Name::unordered) {
        const auto x = float_at(0U);
        const auto y = x ? float_at(1U) : std::nullopt;
        if (!x || !y || operand_count != 2U) {
            return operand_failure("unordered requires two FLOAT operands");
        }
        // :4888-4902: a nan or quiet_nan or a metavalue on either side.
        const auto result = lor(lor(classify(x->bits).nan,
                                    classify(y->bits).nan),
            lor(*x->metavalue, *y->metavalue));
        return handled(boolean_result(result));
    }

    // ===== to_integer (:3155-3226) =====
    // isx, NaN, zero and denormal give 0 (:3174), an infinity INTEGER'high or
    // 'low (:3175-3178); a normal number rounds to nearest, a tie to even
    // (:3214-3219), |x| < 0.5 gives 0 (:3194). The body multiplies the
    // 24-bit significand by 2**(base-23) in INTEGER arithmetic (:3192), which
    // overflows for |x| >= 2**(INTEGER'width-1): a run-time error of the
    // multiplication (the IntegerCheck below), the exact value -2**31
    // included.
    if (name == Name::to_integer) {
        const auto operand = float_at(0U);
        if (!operand || operand_count < 1U) {
            return operand_failure(
                "floating to_integer requires one binary32 FLOAT operand");
        }
        const auto c = classify(operand->bits);
        if (style.round != 0 || !style.check_error) {
            // The body's integer algorithm (:3155-3226) for any round_style
            // and check_error: base = exponent, the 24-bit significand
            // shifted down, the round bit and the bits below it.
            const auto significand = significand_of(c);
            const auto base = sub32(widen(c.exponent, 32U, false), k32(127));
            const auto round_position = sub32(k32(22), base);
            const auto integral = var_shift(ShiftOperator::logical_right,
                significand, sub32(k32(23), base));
            const auto round_bit = part(var_shift(
                ShiftOperator::logical_right, significand, round_position),
                0U, 1U);
            const auto lowest = part(integral, 0U, 1U);
            const auto below = flag(BinaryOperator::not_equal,
                binop(BinaryOperator::bit_and, significand,
                    low_ones(round_position), 64U),
                konst(0U, 64U));
            // round_inf / round_neginf test the round bit only (:3203-3209).
            const auto round = style.round == 0
                ? land(round_bit, lor(lowest, below))
                : style.round == 1 ? land(round_bit, lnot(c.sign))
                : style.round == 2 ? land(round_bit, c.sign)
                                   : konst(0U, 1U);
            const auto small = binop(BinaryOperator::add_unsigned, integral,
                widen(round, 64U, false), 64U);
            const auto large = var_shift(ShiftOperator::logical_left,
                significand, sub32(base, k32(23)));
            auto magnitude = choose(flag(BinaryOperator::greater_equal_signed,
                                        base, k32(23)),
                large, small);
            // |x| < 0.5 (base < -1) gives 0 (:3194-3195).
            magnitude = choose(flag(BinaryOperator::less_signed, base,
                                   k32(-1)),
                konst(0U, 64U), magnitude);
            const auto beyond = flag(BinaryOperator::greater_equal_signed, base,
                k32(static_cast<std::int64_t>(integer_width) - 1));
            const auto special = lor(c.inf, c.nan);
            const auto overflow = land(land(beyond, lnot(special)),
                lnot(*operand->metavalue));
            auto value = choose(c.sign,
                binop(BinaryOperator::subtract_unsigned, konst(0U, 64U),
                    magnitude, 64U),
                magnitude);
            auto styled = integer_result(value);
            const auto styled_constant = [&](const std::int64_t constant) {
                return load_integer(constant, integer_width,
                    frontend::ValueDomain::Integer);
            };
            styled = choose(land(c.inf, lnot(c.sign)),
                styled_constant(integer_width == 64U
                        ? std::numeric_limits<std::int64_t>::max()
                        : std::int64_t { 2147483647 }),
                styled);
            styled = choose(land(c.inf, c.sign),
                styled_constant(integer_width == 64U
                        ? std::numeric_limits<std::int64_t>::min()
                        : std::int64_t { -2147483647 - 1 }),
                styled);
            styled = choose(lor(c.nan, *operand->metavalue),
                styled_constant(0), styled);
            const auto raised = allocate_register(
                64U, frontend::ValueDomain::Integer);
            process_.operations.emplace_back(CopyRegister { raised,
                widen(overflow, 64U, false) });
            process_.operations.emplace_back(IntegerCheck { raised, 0, 0 });
            return handled(styled);
        }
        const auto real = bits_to_real(operand->bits);
        const auto zero_real = real_const(0.0);
        const auto magic = real_const(6755399441055744.0); // 1.5 * 2**52
        const auto nearest = rarith(ScalarOperator::Subtract,
            rarith(ScalarOperator::Add, real, magic), magic);
        const auto negative = rcmp(ScalarOperator::Less, real, zero_real);
        const auto magnitude = choose(negative,
            rarith(ScalarOperator::Subtract, zero_real, real), real);
        const auto integral = rcmp(ScalarOperator::GreaterEqual, magnitude,
            real_const(std::ldexp(1.0, 52)));
        const auto rounded = choose(integral, real, nearest);
        const auto bound = integer_width == 64U ? std::ldexp(1.0, 63)
                                                : std::ldexp(1.0, 31);
        const auto above = rcmp(ScalarOperator::GreaterEqual, real,
            real_const(bound));
        const auto below = rcmp(ScalarOperator::LessEqual, real,
            real_const(-bound));
        const auto beyond = lor(above, below);
        // A finite operand beyond the INTEGER range is the overflow.
        const auto overflow = land(beyond, lnot(c.inf));
        const auto unsafe = lor(beyond, c.nan);
        const auto safe = choose(unsafe, zero_real, rounded);
        auto result = lower_hir_vhdl_real_to_integer(
            safe, integer_width, std::nullopt);
        const auto integer_constant = [&](const std::int64_t value) {
            return load_integer(value, integer_width,
                frontend::ValueDomain::Integer);
        };
        result = choose(land(c.inf, lnot(c.sign)),
            integer_constant(integer_width == 64U
                    ? std::numeric_limits<std::int64_t>::max()
                    : std::int64_t { 2147483647 }),
            result);
        result = choose(land(c.inf, c.sign),
            integer_constant(integer_width == 64U
                    ? std::numeric_limits<std::int64_t>::min()
                    : std::int64_t { -2147483647 - 1 }),
            result);
        // NaN, zero, denormal and a metavalue give 0 (a denormal rounds to
        // 0 in the host conversion already).
        result = choose(lor(c.nan, *operand->metavalue),
            integer_constant(0), result);
        const auto flagged = allocate_register(
            64U, frontend::ValueDomain::Integer);
        process_.operations.emplace_back(CopyRegister { flagged,
            widen(overflow, 64U, false) });
        process_.operations.emplace_back(IntegerCheck { flagged, 0, 0 });
        return handled(result);
    }

    // ===== to_real (:3578-3628) =====
    if (name == Name::to_real) {
        const auto operand = float_at(0U);
        if (!operand || operand_count < 1U) {
            return operand_failure(
                "to_real requires one binary32 FLOAT operand");
        }
        const auto c = classify(operand->bits);
        auto result = bits_to_real(operand->bits);
        if (!style.check_error || !style.denormalize) {
            // Not a nan or infinity (check_error off) and a denormal read as
            // normal numbers (denormalize off): sign * 2**exp * (1 + frac)
            // (:3601-3618), exp = 128 for an all-ones exponent, -127 for a
            // zero one.
            const auto one_plus = bits_to_real(binop(BinaryOperator::bit_or,
                konst(0x3F800000U, 32U), widen(c.fraction, 32U, false), 32U));
            const auto signed_real = [&](const RegisterId magnitude) {
                return choose(c.sign,
                    rarith(ScalarOperator::Subtract, real_const(0.0),
                        magnitude),
                    magnitude);
            };
            if (!style.check_error) {
                const auto ones = flag(BinaryOperator::equal, c.exponent,
                    konst(0xFFU, 8U));
                result = choose(ones,
                    signed_real(rarith(ScalarOperator::Multiply, one_plus,
                        real_const(std::ldexp(1.0, 128)))),
                    result);
            }
            if (!style.denormalize) {
                result = choose(c.denormal,
                    signed_real(rarith(ScalarOperator::Multiply, one_plus,
                        real_const(std::ldexp(1.0, -127)))),
                    result);
            }
        }
        // Zeros, NaN and a metavalue give 0.0; the infinities REAL'high
        // and REAL'low.
        result = choose(lor(c.zero, c.nan), real_const(0.0), result);
        result = choose(land(c.inf, lnot(c.sign)),
            real_const(std::numeric_limits<double>::max()), result);
        result = choose(land(c.inf, c.sign),
            real_const(std::numeric_limits<double>::lowest()), result);
        return handled(result);
    }

    // ===== sqrt (:1752-1823): the body's truncating Newton iteration on
    // ufixed values: fact (2 downto -F), resb (3 downto -F), F = 23 + guard.
    // The loop count (F / 4 + 1, :1812) is fixed by the guard bits, which are
    // locally static: 7 iterations for the default 3 guard bits, unrolled
    // (about 25 operations each). resb is never zero: it starts at
    // (fact + 1) / 2 >= 0.5 (:1809) and each step is the mean of resb and
    // fact / resb, at least sqrt (fact) >= 2**-12 for any fact >= 2**-23, far
    // above the 2**-F grid; so the divisor is never 0 (the interpreter would
    // give an all-X quotient for a zero divisor) =====
    if (name == Name::sqrt) {
        const auto operand = float_at(0U);
        if (!operand || operand_count < 1U) {
            return operand_failure(
                "sqrt requires one binary32 FLOAT operand");
        }
        const std::size_t g = guard_bits;
        const std::size_t fraction = 23U + g;   // F
        const auto c = classify(operand->bits);
        const auto exponent = exponent_of(c);
        auto fact = shift_const(ShiftOperator::logical_left,
            significand_of(c), g);
        const auto odd = part(exponent, 0U, 1U);
        fact = choose(odd,
            shift_const(ShiftOperator::logical_left, fact, 1U), fact);
        const auto half = shift_const(ShiftOperator::arithmetic_right,
            exponent, 1U);
        // resb := (fact + 1) sra 1
        auto resb = shift_const(ShiftOperator::logical_right,
            add_constant(fact, std::uint64_t { 1 } << fraction, 64U), 1U);
        for (std::size_t step = 0U; step <= fraction / 4U; ++step) {
            // fact/resb: the quotient to F+7 fraction bits, rounded to F+4
            // (fixed_round, 3 guard bits); resize (... fixed_truncate,
            // fixed_wrap) of (resb + quotient) sra 1.
            const auto dividend = shift_const(ShiftOperator::logical_left,
                fact, fraction + 7U);
            const auto quotient_wide = binop(BinaryOperator::divide_unsigned,
                dividend, resb, 64U);
            const auto quotient = shift_const(ShiftOperator::logical_right,
                quotient_wide, 3U);
            const auto round_bit = part(quotient_wide, 2U, 1U);
            const auto lowest = part(quotient_wide, 3U, 1U);
            const auto below = flag(BinaryOperator::not_equal,
                binop(BinaryOperator::bit_and, quotient_wide, konst(3U, 64U),
                    64U),
                konst(0U, 64U));
            const auto rounds = land(round_bit, lor(lowest, below));
            const auto rounded = binop(BinaryOperator::add_unsigned,
                quotient, widen(rounds, 64U, false), 64U);
            const auto sum = binop(BinaryOperator::add_unsigned,
                shift_const(ShiftOperator::logical_left, resb, 4U),
                rounded, 64U);
            resb = binop(BinaryOperator::bit_and,
                shift_const(ShiftOperator::logical_right, sum, 5U),
                konst((std::uint64_t { 1 } << (fraction + 4U)) - 1U, 64U),
                64U);
        }
        // normalize (resb, floor (E/2) - 1, nguard => guard) :1812-1820.
        auto result = style.is_default()
            ? real_to_bits(rarith(ScalarOperator::Multiply, itor(resb),
                  pow2(subtract_constant(half, 26U, 32U))))
            : normalize_bits(resb, 27U + g, g, subtract_constant(half, 1U, 32U),
                  konst(0U, 1U), konst(0U, 1U));
        result = choose(c.inf, operand->bits, result);
        result = choose(c.zero, operand->bits, result);
        result = choose(land(c.sign, lnot(c.zero)), qnan_bits(), result);
        result = choose(c.nan, qnan_bits(), result);
        return handled(finish(result, operand->metavalue));
    }

    // ===== scalb (:4586-4631): y * 2**n =====
    if (name == Name::scalb) {
        const auto operand = float_at(0U);
        if (!operand || operand_count < 2U) {
            return operand_failure("scalb requires a FLOAT and an exponent");
        }
        const auto count = source.operands[1];
        const auto count_kind = provided_of(count);
        const auto count_width = hir_expression_width(count,
            hir_process_scope_).value_or(32U);
        if (count_width > 64U) {
            return operand_failure(
                "scalb requires an exponent of at most 64 bits");
        }
        const auto count_raw = lower_hir_expression(count, count_width);
        if (!count_raw
            || (count_kind != Provided::numeric_std_signed
                && hir_expression_domain(count, hir_process_scope_)
                    != std::optional { frontend::ValueDomain::Integer })) {
            return operand_failure(
                "scalb requires an INTEGER or SIGNED exponent");
        }
        const auto wide_count = widen(to_two_state(*count_raw), 64U, true);
        // The result is 0 or infinity far beyond +-400.
        const auto too_high = flag(BinaryOperator::greater_signed,
            wide_count, konst(400U, 64U));
        const auto too_low = flag(BinaryOperator::less_signed, wide_count,
            konst(static_cast<std::uint64_t>(-400), 64U));
        const auto clamped = choose(too_high, konst(400U, 64U),
            choose(too_low, konst(static_cast<std::uint64_t>(-400), 64U),
                wide_count));
        const auto c = classify(operand->bits);
        // The body's exponent addition and normalize (nguard => 0, so no
        // rounding bits: round_style cannot matter, a denormal result
        // truncates) :4604-4628, for every style.
        const auto broken = break_bits(c);
        auto result = normalize_bits(broken.significand, 24U, 0U,
            add32(broken.exponent, widen(clamped, 32U, false)), c.sign,
            konst(0U, 1U));
        result = choose(c.nan, qnan_bits(), result);
        return handled(finish(result, operand->metavalue));
    }

    // ===== logb (:4653-4699): the INTEGER form, and the SIGNED form
    // to_signed (Logb (x), exponent_width) =====
    if (name == Name::logb) {
        const auto operand = float_at(0U);
        if (!operand || operand_count != 1U) {
            return operand_failure("logb requires one FLOAT operand");
        }
        const auto c = classify(operand->bits);
        // Zero and infinity take the "others" branch (:4682-4686): the
        // biased exponent field with its top bit inverted, plus 1, in
        // SIGNED (7 downto 0): zero gives -127, an infinity wraps to -128.
        const auto normal = subtract_constant(
            widen(widen(c.exponent, 32U, false), 64U, false), 127U, 64U);
        // A denormal: the index of the first '1' of the fraction, found
        // through the exponent of its REAL value (:4676-4681).
        const auto fraction_real = itor(widen(c.fraction, 64U, false));
        const auto real_exponent = binop(BinaryOperator::bit_and,
            shift_const(ShiftOperator::logical_right, fraction_real, 52U),
            konst(0x7FFU, 64U), 64U);
        const auto denormal = subtract_constant(real_exponent, 1023U + 149U,
            64U);
        auto result = choose(c.denormal, denormal, normal);
        // An all-ones exponent wraps in SIGNED (7 downto 0) to -128: an
        // infinity, and with check_error off a nan too (Classfp (arg), the
        // instance's float_check_error, :4660).
        result = choose(flag(BinaryOperator::equal, c.exponent,
                            konst(0xFFU, 8U)),
            konst(static_cast<std::uint64_t>(-128), 64U), result);
        // isx, nan and quiet_nan give 0 (:4670-4673).
        result = choose(lor(c.nan, *operand->metavalue), konst(0U, 64U),
            result);
        if (logb_signed_form(*specialized_hir_unit_,
                hir_referenced_declaration(expression_id))) {
            return handled(logic9_copy(part(result, 0U, 8U)));
        }
        return handled(integer_result(result));
    }

    // ===== nextafter (:4704-4885) =====
    if (name == Name::nextafter) {
        const auto x = float_at(0U);
        const auto y = x ? float_at(1U) : std::nullopt;
        if (!x || !y) {
            return operand_failure("nextafter requires two FLOAT operands");
        }
        const auto cx = classify(x->bits);
        const auto cy = classify(y->bits);
        const auto rx = bits_to_real(x->bits);
        const auto ry = bits_to_real(y->bits);
        const auto greater = rcmp(ScalarOperator::Greater, ry, rx);
        const auto same = rcmp(ScalarOperator::Equal, rx, ry);
        const auto magnitude = magnitude_mask(x->bits);
        const auto away = flag(BinaryOperator::bit_xor, greater, cx.sign);
        const auto at_maximum = flag(BinaryOperator::equal, magnitude,
            konst(0x7F7FFFFFU, 32U));
        const auto outward = choose(at_maximum, konst(0x7F800000U, 32U),
            add_constant(magnitude, 1U, 32U));
        const auto inward = subtract_constant(magnitude, 1U, 32U);
        auto result = with_sign(choose(away, outward, inward), cx.sign);
        // the smallest denormal toward zero is +0 (zerofp)
        result = choose(land(lnot(away),
                            flag(BinaryOperator::equal, magnitude,
                                konst(1U, 32U))),
            konst(0U, 32U), result);
        result = choose(cx.zero,
            choose(greater, konst(1U, 32U), konst(0x80000001U, 32U)), result);
        result = choose(same, x->bits, result);
        const auto any_nan = lor(cx.nan, cy.nan);
        result = choose(any_nan, qnan_bits(), result);
        result = choose(lor(cx.snan, cy.snan), konst(0x7FC00000U, 32U),
            result);
        const auto metavalue = merge_meta(x->metavalue, y->metavalue);
        auto holds = lnot(land(away, at_maximum));
        holds = lor(holds, lor(any_nan, same));
        runtime_assert(holds, "FP_NEXTAFTER: NextAfter overflow",
            runtime::simir::AssertionSeverity::warning);
        return handled(finish(result, metavalue));
    }

    // ===== reciprocal (:1032-1126) =====
    // The body divides 2**53 by the 27-bit significand with a restoring
    // divider (a truncated quotient, :1002-1029) and normalizes it with
    // sticky => '1' and the guard bits (:1112-1121); the exponent is
    // -expon - 3 + denorm_offset in SIGNED (7 downto 0) (:1101, it wraps).
    if (name == Name::reciprocal) {
        const auto operand = float_at(0U);
        if (!operand || operand_count < 1U) {
            return operand_failure("reciprocal requires one FLOAT operand");
        }
        const auto c = classify(operand->bits);
        const auto top_bit = part(operand->bits, 22U, 1U);
        const auto second_bit = part(operand->bits, 21U, 1U);
        const auto fraction = widen(c.fraction, 64U, false);
        // fractg (:1085-1100): the significand (a denormal shifted so that
        // its first '1' is the top bit) with the three guard bits.
        const std::size_t g = guard_bits;
        const auto normal_fractg = binop(BinaryOperator::bit_or,
            konst(std::uint64_t { 1 } << (23U + g), 64U),
            shift_const(ShiftOperator::logical_left, fraction, g), 64U);
        const auto fractg = choose(c.denormal,
            choose(top_bit,
                shift_const(ShiftOperator::logical_left, fraction, g + 1U),
                shift_const(ShiftOperator::logical_left, fraction, g + 2U)),
            normal_fractg);
        const auto offset = choose(c.denormal,
            choose(top_bit, k32(1), k32(2)), k32(0));
        const auto broken = break_bits(c);
        // expon := - expon - 3 + denorm_offset, wrapped to 8 bits.
        const auto wide_expon = add32(
            subtract_constant(sub32(k32(0), broken.exponent), 3U, 32U),
            offset);
        const auto expon = sub32(
            binop(BinaryOperator::bit_xor,
                binop(BinaryOperator::bit_and, wide_expon, konst(0xFFU, 32U),
                    32U),
                konst(0x80U, 32U), 32U),
            konst(0x80U, 32U));
        // onedivy: floor (2**53 / fractg) resized to 28 bits (:1043-1054).
        const auto quotient = binop(BinaryOperator::bit_and,
            binop(BinaryOperator::divide_unsigned,
                konst(std::uint64_t { 1 } << (47U + 2U * g), 64U), fractg, 64U),
            konst((std::uint64_t { 1 } << (25U + g)) - 1U, 64U), 64U);
        auto result = normalize_bits(quotient, 25U + g, g, expon, c.sign,
            konst(1U, 1U));
        // 1/denormal is infinity unless one of the two top fraction bits
        // is set (:1081-1085).
        const auto top_bits = lor(top_bit, second_bit);
        result = choose(land(c.denormal, lnot(top_bits)),
            with_sign(konst(0x7F800000U, 32U), c.sign), result);
        result = choose(c.inf, konst(0U, 32U), result);
        result = choose(c.zero, konst(0x7F800000U, 32U), result);
        result = choose(c.nan, qnan_bits(), result);
        runtime_assert(lor(lnot(c.zero), *operand->metavalue),
            "RECIPROCAL: Floating Point divide by zero",
            runtime::simir::AssertionSeverity::error);
        return handled(finish(result, operand->metavalue));
    }

    // ===== dividebyp2 (:1278-1402) =====
    // The class of r decides first (:1297-1330): a metavalue r gives 'X', a
    // NaN divisor a quiet NaN, an infinite divisor a quiet NaN for an
    // infinite dividend and else a zero, a zero divisor a quiet NaN for a
    // zero dividend and else (after the error report) an infinity; the
    // sign of those zeros and infinities is `l(l'high) xor r(r'high)` as
    // written. A finite divisor then looks at l (:1331-1369). The general
    // result (:1370-1402) divides by the exponent of r only, and
    // normalize (..., nguard => 0) truncates a denormal result.
    if (name == Name::dividebyp2) {
        const auto l = float_at(0U);
        const auto r = l ? float_at(1U) : std::nullopt;
        if (!l || !r || operand_count < 2U) {
            return operand_failure("dividebyp2 requires two FLOAT operands");
        }
        const auto lc = classify(l->bits);
        const auto rc = classify(r->bits);
        const auto lmeta = *l->metavalue;
        const auto rmeta = *r->metavalue;
        const auto lzero = land(lc.zero, lnot(lmeta));
        const auto rnormal = lnot(lor(lor(rc.nan, rc.inf),
            lor(rc.zero, rmeta)));
        const auto sign = flag(BinaryOperator::bit_xor, lc.sign, rc.sign);
        const auto broken_l = break_bits(lc);
        const auto broken_r = break_bits(rc);
        // rexpon := exponl - exponr - 1.
        const auto generic = normalize_bits(broken_l.significand, 24U, 0U,
            subtract_constant(
                sub32(broken_l.exponent, broken_r.exponent), 1U, 32U),
            sign, konst(1U, 1U));
        const auto zero_signed = with_sign(konst(0U, 32U), sign);
        const auto infinity_signed = with_sign(konst(0x7F800000U, 32U), sign);
        auto finite_divisor = choose(lzero, zero_signed, generic);
        finite_divisor = choose(lc.inf, infinity_signed, finite_divisor);
        finite_divisor = choose(lc.nan, qnan_bits(), finite_divisor);
        auto result = choose(rc.zero,
            choose(lzero, qnan_bits(), infinity_signed),
            choose(rc.inf,
                choose(lc.inf, qnan_bits(), zero_signed), finite_divisor));
        result = choose(rc.nan, qnan_bits(), result);
        // The sign of a zero or infinity produced from a metavalue dividend
        // is the 'xor' of the raw sign bits.
        const auto raw_sign = lor(
            lor(land(rc.inf, lnot(lc.inf)), land(rc.zero, lnot(lzero))),
            land(rnormal, lor(lc.inf, lzero)));
        const auto unknown = lor(rmeta, land(rnormal, lmeta));
        const auto assembled = choose(unknown, all_unknown(),
            with_logic_sign(result, raw_sign,
                raw_sign_xor(l->raw, r->raw)));
        // The reports (:1312-1322, :1384-1392): a zero divisor whose
        // dividend is not a zero, and the fraction of a finite divisor.
        const auto zero_holds = lnot(land(land(rc.zero, lnot(rmeta)),
            lnot(lzero)));
        const auto general = land(land(rnormal, lnot(lmeta)),
            lnot(lor(lor(lc.nan, lc.inf), lzero)));
        const auto power_holds = lnot(land(general,
            flag(BinaryOperator::not_equal, rc.fraction, konst(0U, 23U))));
        runtime_assert(zero_holds,
            "DIVIDEBYP2: Floating Point divide by zero",
            runtime::simir::AssertionSeverity::error);
        runtime_assert(power_holds,
            "DIVIDEBYP2: Dividebyp2 called with a non power of two divisor",
            runtime::simir::AssertionSeverity::error);
        return handled(assembled);
    }

    // ===== mac (:1403-1583): l*r + c, the body's algorithm =====
    // The 24x24-bit product is added to the significand of c (three guard
    // bits) in 28 bits with a sticky bit, then normalized once (:1458-1561).
    if (name == Name::mac) {
        const auto l = float_at(0U);
        const auto r = l ? float_at(1U) : std::nullopt;
        const auto c = r ? float_at(2U) : std::nullopt;
        if (!l || !r || !c) {
            return operand_failure("mac requires three FLOAT operands");
        }
        const auto lc = classify(l->bits);
        const auto rc = classify(r->bits);
        const auto cc = classify(c->bits);
        const auto broken_l = break_bits(lc);
        const auto broken_r = break_bits(rc);
        const auto broken_c = break_bits(cc);
        // A denormal factor is shifted up to a leading '1' (:1486-1495): r
        // first, else l; the exponent compensates (shifty).
        const auto shift_l = sub32(k32(23), leftmost(broken_l.significand));
        const auto shift_r = sub32(k32(23), leftmost(broken_r.significand));
        const auto fract_r = choose(rc.denormal,
            var_shift(ShiftOperator::logical_left, broken_r.significand,
                shift_r),
            broken_r.significand);
        const auto fract_l = choose(rc.denormal, broken_l.significand,
            choose(lc.denormal,
                var_shift(ShiftOperator::logical_left, broken_l.significand,
                    shift_l),
                broken_l.significand));
        const auto shifty = choose(rc.denormal, shift_r,
            choose(lc.denormal, shift_l, k32(0)));
        const auto product = binop(BinaryOperator::multiply_unsigned,
            fract_l, fract_r, 64U);                    // rfract, 48 bits
        // rexpon := exponl + exponr - shifty + 1; shiftx := rexpon - exponc.
        const auto rexpon = add_constant(
            sub32(add32(broken_l.exponent, broken_r.exponent), shifty), 1U,
            32U);
        const auto shiftx = sub32(rexpon, broken_c.exponent);
        const std::size_t g = guard_bits;
        const std::size_t drop = 23U - g;
        const auto fract_x = shift_const(ShiftOperator::logical_left,
            broken_c.significand, g);                  // fractx, 24+g bits
        // rfract (47 downto 20) and the bits below it.
        const auto top = shift_const(ShiftOperator::logical_right, product,
            drop);
        const auto low_bits = flag(BinaryOperator::not_equal,
            binop(BinaryOperator::bit_and, product,
                konst((std::uint64_t { 1 } << drop) - 1U, 64U), 64U),
            konst(0U, 64U));
        const auto zero64 = konst(0U, 64U);
        const auto in_a = flag(BinaryOperator::less_signed, shiftx, k32(-23));
        const auto in_b = land(lnot(in_a),
            flag(BinaryOperator::less_signed, shiftx, k32(0)));
        const auto in_c = flag(BinaryOperator::equal, shiftx, k32(0));
        const auto in_d = flag(BinaryOperator::greater_signed, shiftx,
            k32(static_cast<std::int64_t>(23U + g)));
        const auto top_greater = flag(BinaryOperator::greater_unsigned, top,
            fract_x);
        const auto negated = sub32(k32(0), shiftx);
        // shiftx < -23: only c counts (:1507-1511).
        // -23 <= shiftx < 0: the product is shifted down (:1512-1521).
        // shiftx = 0: the larger of the two is "fractc" (:1522-1535).
        // shiftx > 26: c vanishes into the sticky bit (:1536-1542).
        // else c is shifted down (:1543-1549).
        const auto fracts = choose(in_a, zero64,
            choose(in_b,
                var_shift(ShiftOperator::logical_right, top, negated),
                choose(in_c, choose(top_greater, top, fract_x),
                    choose(in_d, zero64,
                        var_shift(ShiftOperator::logical_right, fract_x,
                            shiftx)))));
        const auto fractc = choose(lor(in_a, in_b), fract_x,
            choose(in_c, choose(top_greater, fract_x, top), top));
        const auto exponent2 = choose(lor(lor(in_a, in_b), in_c),
            broken_c.exponent, rexpon);
        const auto left_used = choose(lor(in_a, in_b), konst(0U, 1U),
            choose(in_c, lnot(top_greater), konst(1U, 1U)));
        const auto fract_x_set = flag(BinaryOperator::not_equal, fract_x,
            zero64);
        const auto sticky_a = flag(BinaryOperator::not_equal, product,
            zero64);
        const auto sticky_b = flag(BinaryOperator::not_equal,
            binop(BinaryOperator::bit_and, product,
                low_ones(add_constant(negated, drop, 32U)), 64U),
            zero64);
        const auto sticky_e = lor(flag(BinaryOperator::not_equal,
                                      binop(BinaryOperator::bit_and, fract_x,
                                          low_ones(add_constant(shiftx, 1U,
                                              32U)),
                                          64U),
                                      zero64),
            low_bits);
        const auto sticky = choose(in_a, sticky_a,
            choose(in_b, sticky_b,
                choose(in_c, low_bits,
                    choose(in_d, lor(fract_x_set, low_bits), sticky_e))));
        // fracts (0) := fracts (0) or sticky (:1550).
        const auto fracts_sticky = binop(BinaryOperator::bit_or, fracts,
            widen(sticky, 64U, false), 64U);
        // Equal signs add, else the difference carries the sign of the
        // larger side (:1551-1563); the sums are 28 bits wide.
        const auto sign = flag(BinaryOperator::bit_xor, lc.sign, rc.sign);
        const auto same = flag(BinaryOperator::equal, sign, cc.sign);
        const auto mask28 = konst((std::uint64_t { 1 } << (25U + g)) - 1U, 64U);
        const auto ufract = binop(BinaryOperator::bit_and,
            choose(same,
                binop(BinaryOperator::add_unsigned, fractc, fracts_sticky,
                    64U),
                binop(BinaryOperator::subtract_unsigned, fractc,
                    fracts_sticky, 64U)),
            mask28, 64U);
        const auto result_sign = choose(same, sign,
            choose(left_used, sign, cc.sign));
        auto result = normalize_bits(ufract, 25U + g, g, exponent2,
            result_sign, sticky);
        const auto any_inf = lor(lor(lc.inf, rc.inf), cc.inf);
        result = choose(any_inf, with_sign(konst(0x7F800000U, 32U), sign),
            result);
        const auto invalid = lor(land(lc.inf, rc.zero), land(rc.inf, lc.zero));
        result = choose(invalid, qnan_bits(), result);
        result = choose(lor(lor(lc.nan, rc.nan), cc.nan), qnan_bits(), result);
        return handled(finish(result,
            merge_meta(merge_meta(l->metavalue, r->metavalue),
                c->metavalue)));
    }

    // ===== maximum / minimum (:2346-2378) =====
    if (name == Name::maximum || name == Name::minimum) {
        if (operand_count != 2U) {
            return operand_failure(
                "maximum/minimum require two operands");
        }
        const auto l = numeric_operand(source.operands[0]);
        const auto r = l ? numeric_operand(source.operands[1])
                         : std::nullopt;
        if (!l || !r) {
            return operand_failure(
                "maximum/minimum require FLOAT, REAL or INTEGER operands");
        }
        auto greater = rcmp(ScalarOperator::Greater, bits_to_real(l->bits),
            bits_to_real(r->bits));
        if (const auto metavalue = merge_meta(l->metavalue, r->metavalue)) {
            greater = choose(*metavalue, konst(0U, 1U), greater);
        }
        return handled(name == Name::maximum
                ? choose(greater, l->raw, r->raw)
                : choose(greater, r->raw, l->raw));
    }

    return fail("FSIM-ELAB-VHFLT-003",
        "this float_generic_pkg subprogram is not implemented by the "
        "binary32 profile");
}

} // namespace fsim::elaboration
