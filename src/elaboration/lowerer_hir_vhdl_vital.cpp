// SPDX-License-Identifier: Apache-2.0
#include "lowerer_internal.hpp"
#include "lowerer_vhdl_vital_names.hpp"
#include "fsim/semantic/lookup_verify.hpp"

#include <algorithm>
#include <array>
#include <cstdio>
#include <bit>
#include <cctype>
#include <limits>
#include <unordered_set>

namespace fsim::elaboration {
using namespace runtime::simir;

namespace {

// Typing stores the formal of every actual of a VITAL call (4.2.2.1,
// 6.5.7.1, 12.5) and rejects a missing, excessive, duplicate or unknown
// one at analysis, so the lowering never meets one (code VITAL-003
// retired, gate BD2 m44). Verify mode aborts if it does; otherwise the
// call is an internal lowering failure (FSIM-ELAB-HIR-001).
void vital_actual_gap(const char* site)
{
    if (semantic::lookup_verify_enabled()) {
        std::fprintf(stderr,
            "FSIM_VERIFY_LOOKUP_INDEXES: a VITAL call reached the lowering "
            "with an association typing did not store\n");
        semantic::lookup_mismatch(site);
    }
}

using VitalName = semantic::VhdlNativeName;

// The gate families of VITAL_Primitives by native identity (never by the
// spelling of the designator): the function forms with 2..4 inputs and the
// N-bit vector form.
bool vital_is_and(const VitalName name)
{
    return name == VitalName::vitaland || name == VitalName::vitaland2
        || name == VitalName::vitaland3 || name == VitalName::vitaland4;
}
bool vital_is_nand(const VitalName name)
{
    return name == VitalName::vitalnand || name == VitalName::vitalnand2
        || name == VitalName::vitalnand3 || name == VitalName::vitalnand4;
}
bool vital_is_or(const VitalName name)
{
    return name == VitalName::vitalor || name == VitalName::vitalor2
        || name == VitalName::vitalor3 || name == VitalName::vitalor4;
}
bool vital_is_nor(const VitalName name)
{
    return name == VitalName::vitalnor || name == VitalName::vitalnor2
        || name == VitalName::vitalnor3 || name == VitalName::vitalnor4;
}
bool vital_is_xor(const VitalName name)
{
    return name == VitalName::vitalxor || name == VitalName::vitalxor2
        || name == VitalName::vitalxor3 || name == VitalName::vitalxor4;
}
bool vital_is_xnor(const VitalName name)
{
    return name == VitalName::vitalxnor || name == VitalName::vitalxnor2
        || name == VitalName::vitalxnor3 || name == VitalName::vitalxnor4;
}

bool vital_logic_name(const VitalName name)
{
    return vital_is_and(name) || vital_is_nand(name) || vital_is_or(name)
        || vital_is_nor(name) || vital_is_xor(name) || vital_is_xnor(name);
}

// The N-bit (Data vector) form of a gate function.
bool vital_is_vector_gate(const VitalName name)
{
    return name == VitalName::vitaland || name == VitalName::vitalnand
        || name == VitalName::vitalor || name == VitalName::vitalnor
        || name == VitalName::vitalxor || name == VitalName::vitalxnor;
}

// The number of scalar inputs of a 2/3/4-input gate function, else zero.
std::size_t vital_gate_inputs(const VitalName name)
{
    switch (name) {
    case VitalName::vitaland2: case VitalName::vitalnand2:
    case VitalName::vitalor2: case VitalName::vitalnor2:
    case VitalName::vitalxor2: case VitalName::vitalxnor2:
        return 2U;
    case VitalName::vitaland3: case VitalName::vitalnand3:
    case VitalName::vitalor3: case VitalName::vitalnor3:
    case VitalName::vitalxor3: case VitalName::vitalxnor3:
        return 3U;
    case VitalName::vitaland4: case VitalName::vitalnand4:
    case VitalName::vitalor4: case VitalName::vitalnor4:
    case VitalName::vitalxor4: case VitalName::vitalxnor4:
        return 4U;
    default:
        return 0U;
    }
}

// VitalZeroDelay* and VitalDefDelay* constants.
bool vital_is_delay_constant(const VitalName name)
{
    return name == VitalName::vitalzerodelay
        || name == VitalName::vitalzerodelay01
        || name == VitalName::vitalzerodelay01z
        || name == VitalName::vitalzerodelay01zx
        || name == VitalName::vitaldefdelay01
        || name == VitalName::vitaldefdelay01z;
}

// The formal position of each operand of a call: its position in the
// callee's formal list (gate BD D4 resolved_formals), else the operand's
// order when it is positional; empty for a named operand the typing did not
// resolve. Never the spelling of a formal.
std::vector<std::optional<std::size_t>> vital_operand_positions(
    const semantic::vhdl::Expression& call)
{
    std::vector<std::optional<std::size_t>> result(call.operands.size());
    const bool resolved = call.resolved_formals.size() == call.operands.size();
    for (std::size_t index { }; index < result.size(); ++index) {
        if (resolved
            && call.resolved_formals[index] != semantic::vhdl::no_formal) {
            result[index] = call.resolved_formals[index];
        } else if (call.argument_names.empty()
            || call.argument_names[index].empty()) {
            result[index] = index;
        }
    }
    return result;
}

// The widest Data of a VitalDECODER function call: 2**16 elements. A wider
// Data is an explicit error at lowering (VITAL-007), never a width of zero.
constexpr std::size_t vital_decoder_function_limit = 16U;

bool vital_expression_name(const VitalName name)
{
    return name == VitalName::vitaltimingdatainit
        || name == VitalName::vitalperioddatainit
        || name == VitalName::vitalskewdatainit
        || name == VitalName::vitaldefaultoutputmap
        || name == VitalName::vitaldefaultresultmap
        || name == VitalName::vitaldefaultresultzmap
        || vital_is_delay_constant(name)
        || name == VitalName::vitalextendtofilldelay
        || name == VitalName::vitalcalcdelay
        || name == VitalName::vitaltruthtable
        || name == VitalName::vitalmux || name == VitalName::vitalmux2
        || name == VitalName::vitalmux4 || name == VitalName::vitalmux8
        || name == VitalName::vitaldecoder || name == VitalName::vitaldecoder2
        || name == VitalName::vitaldecoder4 || name == VitalName::vitaldecoder8
        || name == VitalName::vitalbufif0 || name == VitalName::vitalbufif1
        || name == VitalName::vitalinvif0 || name == VitalName::vitalinvif1
        || name == VitalName::vitalbuf || name == VitalName::vitalinv
        || name == VitalName::vitalident || vital_logic_name(name);
}

std::optional<std::size_t> fixed_vital_width(const VitalName name)
{
    switch (name) {
    case VitalName::vitaltimingdatainit: return 261U;
    case VitalName::vitalperioddatainit: return 130U;
    case VitalName::vitalskewdatainit: return 259U;
    case VitalName::vitaldefaultoutputmap: return 9U;
    case VitalName::vitaldefaultresultmap: return 4U;
    case VitalName::vitaldefaultresultzmap: return 5U;
    case VitalName::vitalzerodelay: return 64U;
    case VitalName::vitalzerodelay01:
    case VitalName::vitaldefdelay01: return 128U;
    case VitalName::vitalzerodelay01z:
    case VitalName::vitaldefdelay01z: return 384U;
    case VitalName::vitalzerodelay01zx: return 768U;
    case VitalName::vitalcalcdelay: return 64U;
    case VitalName::vitaldecoder2: return 2U;
    case VitalName::vitaldecoder4: return 4U;
    case VitalName::vitaldecoder8: return 8U;
    case VitalName::vitalbuf: case VitalName::vitalinv:
    case VitalName::vitalident:
    case VitalName::vitalbufif0: case VitalName::vitalbufif1:
    case VitalName::vitalinvif0: case VitalName::vitalinvif1:
    case VitalName::vitalmux: case VitalName::vitalmux2:
    case VitalName::vitalmux4: case VitalName::vitalmux8:
        return 1U;
    default:
        return vital_logic_name(name) ? std::optional<std::size_t> { 1U }
                                      : std::nullopt;
    }
}

bool vital_native_package(const semantic::VhdlNativePackage package)
{
    return package == semantic::VhdlNativePackage::ieee_vital_timing
        || package == semantic::VhdlNativePackage::ieee_vital_primitives
        || package == semantic::VhdlNativePackage::ieee_vital_memory;
}

// The native VITAL declaration `id` is (a subprogram alias denotes the one
// subprogram its signature selects, IEEE 1076-2019 6.6.3); null for a user
// declaration or another package's, which keeps its own meaning.
const semantic::VhdlNativeIntrinsic* vital_native_declaration(
    const semantic::SpecializedHirUnit& specialization,
    std::optional<semantic::DeclarationId> id)
{
    for (std::size_t steps = 0; id && steps < 16U; ++steps) {
        const auto declaration = specialization.find_declaration(*id);
        if (!declaration || declaration->vhdl == nullptr) {
            return nullptr;
        }
        if (const auto* entry
            = semantic::vhdl_native_of(*declaration->vhdl)) {
            return vital_native_package(entry->package_id) ? entry : nullptr;
        }
        const auto& target = declaration->vhdl->alias_target;
        id = target ? target->selected : std::nullopt;
    }
    return nullptr;
}

// The native VITAL entry a call or name expression denotes: the declaration
// name analysis stored, else the one the resolver finds when every visible
// candidate is a native declaration of the same VITAL subprogram or constant.
const semantic::VhdlNativeIntrinsic* vital_expression_native(
    const semantic::SpecializedHirUnit& specialization,
    const semantic::ExpressionId expression_id,
    const semantic::CompiledDesignResolver& resolver)
{
    const auto expression = specialization.find_expression(expression_id);
    if (!expression || expression->vhdl == nullptr
        || !expression->vhdl->referenced_name
        || (expression->vhdl->kind != semantic::vhdl::ExpressionKind::name
            && expression->vhdl->kind
                != semantic::vhdl::ExpressionKind::call)) {
        return nullptr;
    }
    if (expression->vhdl->resolved_declaration) {
        return vital_native_declaration(
            specialization, expression->vhdl->resolved_declaration);
    }
    // A synthesized node (null, an allocator, a qualified expression, a
    // record member, ...) or an attribute name (16.2) writes no callee
    // name: it denotes no VITAL subprogram or constant.
    if (expression->vhdl->marker != support::ExpressionMarker::none
        || semantic::vhdl::attribute_name_node(*expression->vhdl)) {
        return nullptr;
    }
    const auto resolved = expression->vhdl->kind
            == semantic::vhdl::ExpressionKind::name
        ? resolver.resolve_expression_name(expression_id).candidates
        : resolver.resolve_vhdl_callable_candidates(
              *expression->vhdl->referenced_name,
              expression->vhdl->scope).candidates;
    const semantic::VhdlNativeIntrinsic* first { };
    for (const auto candidate : resolved) {
        const auto* entry = vital_native_declaration(specialization, candidate);
        if (entry == nullptr
            || (first != nullptr && first->name != entry->name)) {
            return nullptr;
        }
        first = entry;
    }
    return first;
}

// The key of the native-VITAL cache: the expression/statement kind and its
// id, each in its own field (never a shifted xor). Disengaged where the id
// does not fit, so the result is then not cached.
std::optional<std::uint64_t> vital_native_cache_key(
    const bool statement, const std::uint64_t id) noexcept
{
    constexpr std::uint64_t id_limit = UINT64_C(1) << 31U;
    if (id >= id_limit) {
        return std::nullopt;
    }
    return (statement ? (UINT64_C(1) << 63U) : UINT64_C(0)) | (id << 32U);
}

} // namespace

std::optional<VhdlVitalNamedConstant>
resolve_vhdl_vital_named_constant(
    const semantic::SpecializedHirUnit& specialization,
    const semantic::ExpressionId expression_id,
    const std::size_t contextual_width,
    const semantic::CompiledDesignResolver& resolver)
{
    const auto expression = specialization.find_expression(expression_id);
    if (!expression || expression->vhdl == nullptr
        || expression->vhdl->kind
            != semantic::vhdl::ExpressionKind::name
        || !expression->vhdl->referenced_name) {
        return std::nullopt;
    }
    const auto* const native = vital_expression_native(
        specialization, expression_id, resolver);
    if (native == nullptr) {
        return std::nullopt;
    }
    const std::string name { semantic::vhdl_native_designator(*native) };
    const auto native_name = native->name;
    std::optional<std::string_view> mapped;
    if (native_name == VitalName::vitaldefaultoutputmap) {
        mapped = "UX01ZWLH-";
    } else if (native_name == VitalName::vitaldefaultresultmap) {
        mapped = vital_detail::vital_default_result_map(false);
    } else if (native_name == VitalName::vitaldefaultresultzmap) {
        mapped = vital_detail::vital_default_result_map(true);
    }
    const auto delay = vital_is_delay_constant(native_name);
    if (!mapped && !delay) {
        return std::nullopt;
    }

    VhdlVitalNamedConstant result;
    result.canonical_name = name;
    result.default_width = fixed_vital_width(native_name).value_or(0U);
    result.domain = mapped
        ? frontend::ValueDomain::Logic9
        : frontend::ValueDomain::Integer;
    result.exact_width = mapped.has_value();
    const auto width = contextual_width != 0U
        ? contextual_width
        : result.default_width;
    if (mapped) {
        if (width == mapped->size()) {
            result.value
                = PackedLogic4::from_logic9_msb_string(*mapped);
        }
    } else if (width != 0U) {
        result.value = PackedLogic4 { width, Logic4::zero };
    }
    return result;
}

std::optional<VhdlVitalNamedConstant>
resolve_vhdl_vital_named_constant(
    const semantic::SpecializedHirUnit& specialization,
    const semantic::ExpressionId expression_id,
    const std::size_t contextual_width)
{
    const semantic::CompiledDesignResolver resolver { specialization };
    return resolve_vhdl_vital_named_constant(
        specialization, expression_id, contextual_width, resolver);
}

std::optional<Lowerer::HirVhdlIntrinsicProfile>
Lowerer::hir_vhdl_vital_expression_profile(
    const semantic::ExpressionId expression_id) const
{
    if (specialized_hir_unit_ == nullptr) {
        return std::nullopt;
    }
    const auto expression = specialized_hir_unit_->find_expression(
        expression_id);
    if (!expression || expression->vhdl == nullptr
        || (expression->vhdl->kind
                != semantic::vhdl::ExpressionKind::name
            && expression->vhdl->kind
                != semantic::vhdl::ExpressionKind::call)
        || !expression->vhdl->referenced_name) {
        return std::nullopt;
    }
    // The callee is a native declaration of a VITAL package (stamped when
    // the standard library is built, gate BD2 E2): a user declaration of the
    // same name is an ordinary declaration and keeps its own meaning.
    const auto* const native = hir_vhdl_vital_native(expression_id);
    if (native == nullptr) {
        return std::nullopt;
    }
    const auto native_name = native->name;
    if (!vital_expression_name(native_name)) {
        return std::nullopt;
    }

    auto width = fixed_vital_width(native_name).value_or(0U);
    if (native_name == VitalName::vitaldecoder) {
        // VitalDECODER returns 2**Data'LENGTH elements, "X" (one element) for
        // a null Data (body :20855-20862); the result is an ordinary
        // std_logic_vector, so its width is known from the call alone.
        const auto& call = *expression->vhdl;
        std::optional<semantic::ExpressionId> data;
        const auto positions = vital_operand_positions(call);
        for (std::size_t index { }; index < call.operands.size(); ++index) {
            // Data is the first formal of VitalDECODER.
            if (positions[index] && *positions[index] == 0U) {
                data = call.operands[index];
                break;
            }
        }
        if (data) {
            const auto data_width
                = hir_expression_width(*data, hir_process_scope_);
            if (data_width && *data_width <= vital_decoder_function_limit) {
                width = *data_width == 0U
                    ? 1U : std::size_t { 1U } << *data_width;
            }
        }
    }
    auto domain = frontend::ValueDomain::Logic9;
    if (vital_is_delay_constant(native_name)
        || native_name == VitalName::vitalextendtofilldelay
        || native_name == VitalName::vitalcalcdelay) {
        domain = frontend::ValueDomain::Integer;
    }
    return HirVhdlIntrinsicProfile { width, domain, false };
}

Lowerer::HirVhdlIntrinsicAttempt
Lowerer::lower_hir_vhdl_vital_expression(
    const semantic::ExpressionId expression_id,
    const std::size_t expected_width)
{
    const auto profile = hir_vhdl_vital_expression_profile(expression_id);
    if (!profile || specialized_hir_unit_ == nullptr) {
        return { false, std::nullopt };
    }
    const auto expression = specialized_hir_unit_->find_expression(
        expression_id);
    if (!expression || expression->vhdl == nullptr) {
        return { true, std::nullopt };
    }
    const auto& source = *expression->vhdl;
    const auto* const native = hir_vhdl_vital_native(expression_id);
    if (native == nullptr) {
        return { false, std::nullopt };
    }
    const std::string name { semantic::vhdl_native_designator(*native) };
    const auto native_name = native->name;
    const auto span = hir_source_span(source.source);
    const auto width = expected_width != 0U
        ? expected_width
        : profile->width;
    // An actual whose length differs from its constrained array formal
    // (VitalMUX4's std_logic_vector4 Data and std_logic_vector2 dSelect, the
    // decoders' Data, ...) is an error, as for any call (IEEE 1076-2019
    // 4.2.2.1, 14.6); the lowering below reads widths from the actuals.
    if (const auto callee = hir_referenced_declaration(expression_id)) {
        if (const auto actuals
            = bind_hir_function_actuals(expression_id, *callee);
            actuals
            && !hir_vhdl_actual_lengths_fit(
                *callee, *actuals, hir_process_scope_)) {
            report("FSIM-ELAB-VITAL-007",
                name + " has an actual whose length differs from its "
                       "constrained array formal",
                span);
            return { true, std::nullopt };
        }
    }

    const auto load = [&](const PackedLogic4& value,
                          const frontend::ValueDomain domain) {
        const auto result = allocate_register(value.width(), domain);
        process_.operations.emplace_back(LoadConstant { result, value });
        return result;
    };
    const auto state = [&](const runtime::Logic9 value) {
        PackedLogic4 packed(1U);
        packed.fill(value);
        return load(packed, frontend::ValueDomain::Logic9);
    };
    const auto state_matches = [&](const RegisterId value,
                                   const runtime::Logic9 expected) {
        const auto result = allocate_register(
            1U, frontend::ValueDomain::Boolean);
        process_.operations.emplace_back(Binary {
            BinaryOperator::case_equal, result, value, state(expected) });
        return result;
    };
    const auto either = [&](const RegisterId left,
                            const RegisterId right) {
        const auto result = allocate_register(
            1U, frontend::ValueDomain::Boolean);
        process_.operations.emplace_back(Binary {
            BinaryOperator::bit_or, result, left, right });
        return result;
    };
    const auto select = [&](const RegisterId condition,
                            const RegisterId when_true,
                            const RegisterId when_false,
                            const std::size_t selected_width,
                            const frontend::ValueDomain domain) {
        const auto result = allocate_register(selected_width, domain);
        process_.operations.emplace_back(ConditionalSelect {
            result, condition, when_true, when_false });
        return result;
    };
    const auto normalize_ux01 = [&](const RegisterId value) {
        auto normalized = state(runtime::Logic9::x);
        for (const auto& [input, mapped] : {
                 std::pair { runtime::Logic9::u, runtime::Logic9::u },
                 std::pair { runtime::Logic9::zero,
                     runtime::Logic9::zero },
                 std::pair { runtime::Logic9::l,
                     runtime::Logic9::zero },
                 std::pair { runtime::Logic9::one,
                     runtime::Logic9::one },
                 std::pair { runtime::Logic9::h,
                     runtime::Logic9::one } }) {
            normalized = select(state_matches(value, input), state(mapped),
                normalized, 1U, frontend::ValueDomain::Logic9);
        }
        return normalized;
    };
    // To_UX01Z (the cvt_to_ux01z table, body :18373-18374): U X 0 1 Z W L H -
    // map to U X 0 1 Z X 0 1 X.
    const auto normalize_ux01z = [&](const RegisterId value) {
        return select(state_matches(value, runtime::Logic9::z),
            state(runtime::Logic9::z), normalize_ux01(value), 1U,
            frontend::ValueDomain::Logic9);
    };
    const auto operand_span = [&](const semantic::ExpressionId id) {
        return hir_expression_span(id, span);
    };
    // Binds the call's arguments to its `count` formals by the formal's
    // position in the callee's formal list; reports and fails on an unknown
    // or duplicate argument.
    const auto bind_arguments = [&](const std::size_t count)
        -> std::optional<std::vector<std::optional<semantic::ExpressionId>>> {
        std::vector<std::optional<semantic::ExpressionId>> bound(count);
        const auto positions = vital_operand_positions(source);
        for (std::size_t index { }; index < source.operands.size(); ++index) {
            std::optional<std::size_t> target;
            if (positions[index] && *positions[index] < bound.size()) {
                target = positions[index];
            }
            if (!target || bound[*target]) {
                vital_actual_gap("Lowerer::lower_hir_vhdl_vital_expression");
                report("FSIM-ELAB-HIR-001",
                    name + " has an unknown, duplicate, or misplaced argument",
                    operand_span(source.operands[index]));
                return std::nullopt;
            }
            bound[*target] = source.operands[index];
        }
        return bound;
    };
    // VHDL composite generic occurrences retain the formal name in executable
    // HIR. VITAL owns the contextual shape of its delay arrays, so inspect the
    // specialized actual before deciding whether an aggregate can be packed.
    const auto specialized_actual = [&](semantic::ExpressionId id) {
        std::unordered_set<std::uint32_t> visited;
        while (visited.insert(id.value()).second) {
            const auto actual = hir_generic_actual(id);
            if (!actual || !actual->valid()) {
                break;
            }
            id = *actual;
        }
        return id;
    };
    const auto delay_aggregate = [&](const semantic::ExpressionId id)
        -> std::optional<semantic::CompiledExpressionView> {
        const auto actual = specialized_actual(id);
        const auto aggregate_expression
            = specialized_hir_unit_->find_expression(actual);
        if (aggregate_expression
            && aggregate_expression->vhdl != nullptr
            && aggregate_expression->vhdl->kind
                == semantic::vhdl::ExpressionKind::aggregate) {
            return aggregate_expression;
        }
        return std::nullopt;
    };
    const auto lower_delay = [&](const semantic::ExpressionId id,
                                 const std::size_t delay_width)
        -> std::optional<RegisterId> {
        const auto aggregate = delay_aggregate(id);
        if (!aggregate || aggregate->vhdl->associations.empty()
            || aggregate->vhdl->associations.size() * 64U
                != delay_width
            || !std::ranges::all_of(
                aggregate->vhdl->associations,
                [](const semantic::vhdl::AggregateAssociation& association) {
                    return association.positional();
                })) {
            return lower_hir_expression(id, delay_width);
        }
        std::vector<RegisterId> elements;
        elements.reserve(aggregate->vhdl->associations.size());
        for (const auto& association : aggregate->vhdl->associations) {
            const auto element_id = association.value;
            const auto element
                = specialized_hir_unit_->find_expression(element_id);
            if (element && element->vhdl != nullptr
                && element->vhdl->kind
                    == semantic::vhdl::ExpressionKind::unary
                && element->vhdl->operator_symbol
                    == support::VhdlOperator::minus) {
                report("FSIM-ELAB-VITAL-006",
                    "VITAL delay elements must be nonnegative TIME values",
                    operand_span(element_id));
                return std::nullopt;
            }
            const auto value = lower_hir_expression(element_id, 64U);
            if (!value) {
                return std::nullopt;
            }
            elements.push_back(*value);
        }
        const auto result = allocate_register(
            delay_width, frontend::ValueDomain::Integer);
        process_.operations.emplace_back(Concatenate { result,
            std::move(elements),
            static_cast<std::uint32_t>(delay_width) });
        return result;
    };
    const auto promote_logic = [&](std::optional<RegisterId> value,
                                   const std::size_t value_width)
        -> std::optional<RegisterId> {
        if (!value) {
            return std::nullopt;
        }
        if (register_domain(*value) == frontend::ValueDomain::Logic9) {
            return value;
        }
        if (register_domain(*value) != frontend::ValueDomain::Bit2
            && register_domain(*value) != frontend::ValueDomain::Logic4) {
            return std::nullopt;
        }
        const auto promoted = allocate_register(
            value_width, frontend::ValueDomain::Logic9);
        process_.operations.emplace_back(CopyRegister { promoted, *value });
        return promoted;
    };
    // Compiler-owned VITAL profiles supply a std_ulogic context that is not
    // represented by an ordinary callable declaration in HIR. Apply that
    // context before generic enumeration-literal resolution: otherwise a
    // character literal such as 'W' can resolve to STANDARD.CHARACTER and its
    // ordinal is truncated to one bit.
    const auto lower_scalar_logic = [&](const semantic::ExpressionId id)
        -> std::optional<RegisterId> {
        const auto actual = specialized_actual(id);
        const auto operand
            = specialized_hir_unit_->find_expression(actual);
        if (operand && operand->vhdl != nullptr
            && operand->vhdl->kind
                == semantic::vhdl::ExpressionKind::logic_literal
            && operand->vhdl->text.size() == 3U
            && operand->vhdl->text.front() == '\''
            && operand->vhdl->text.back() == '\'') {
            if (const auto parsed
                = runtime::parse_logic9(operand->vhdl->text[1])) {
                return state(*parsed);
            }
        }
        return promote_logic(lower_hir_expression(id, 1U), 1U);
    };
    const auto result_map = [&](const RegisterId raw,
                                const std::optional<semantic::ExpressionId> map,
                                const std::size_t map_width)
        -> std::optional<RegisterId> {
        if (!map) {
            return raw;
        }
        auto packed = promote_logic(
            lower_hir_expression(*map, map_width), map_width);
        if (!packed) {
            report("FSIM-ELAB-VITAL-005",
                name + " requires its exact VITAL result-map type",
                operand_span(*map));
            return std::nullopt;
        }
        auto mapped = state(runtime::Logic9::u);
        for (std::size_t ordinal { }; ordinal < map_width; ++ordinal) {
            const auto element = allocate_register(
                1U, frontend::ValueDomain::Logic9);
            process_.operations.emplace_back(Extract { element, *packed,
                static_cast<std::uint32_t>(map_width - 1U - ordinal), 1U });
            mapped = select(state_matches(raw,
                                static_cast<runtime::Logic9>(ordinal)),
                element, mapped, 1U, frontend::ValueDomain::Logic9);
        }
        return mapped;
    };

    if (source.kind == semantic::vhdl::ExpressionKind::name) {
        const auto named_constant = resolve_vhdl_vital_named_constant(
            *specialized_hir_unit_, expression_id, width,
            hir_resolver());
        if (named_constant) {
            if (!named_constant->value) {
                report("FSIM-ELAB-VITAL-001",
                    named_constant->canonical_name
                        + (named_constant->exact_width
                                ? " requires its exact VITAL map type"
                                : " has no concrete contextual delay type"),
                    span);
                return { true, std::nullopt };
            }
            return { true, load(
                               *named_constant->value,
                               named_constant->domain) };
        }
    }

    if (native_name == VitalName::vitaltimingdatainit
        || native_name == VitalName::vitalperioddatainit
        || native_name == VitalName::vitalskewdatainit) {
        const auto required = fixed_vital_width(native_name).value_or(0U);
        if (width != required || !source.operands.empty()) {
            report("FSIM-ELAB-VITAL-001",
                name + " requires its exact parameterless record type",
                span);
            return { true, std::nullopt };
        }
        PackedLogic4 value(width);
        value.fill(runtime::Logic9::zero);
        if (native_name == VitalName::vitaltimingdatainit) {
            value.set_logic9(259U, runtime::Logic9::x);
            value.set_logic9(193U, runtime::Logic9::x);
        } else if (native_name == VitalName::vitalperioddatainit) {
            value.set_logic9(129U, runtime::Logic9::x);
        }
        return { true, load(value, frontend::ValueDomain::Logic9) };
    }

    if (native_name == VitalName::vitalextendtofilldelay) {
        if (source.operands.size() != 1U
            || !vital_operand_positions(source).front()
            || *vital_operand_positions(source).front() != 0U) {
            vital_actual_gap("Lowerer::lower_hir_vhdl_vital_expression");
            report("FSIM-ELAB-HIR-001",
                "vitalextendtofilldelay requires one Delay argument",
                span);
            return { true, std::nullopt };
        }
        const auto source_expression
            = delay_aggregate(source.operands.front());
        auto source_width = hir_expression_width(
            source.operands.front(), hir_process_scope_);
        if (source_expression
            && !source_expression->vhdl->associations.empty()
            && std::ranges::all_of(
                source_expression->vhdl->associations,
                [](const semantic::vhdl::AggregateAssociation& association) {
                    return association.positional();
                })) {
            source_width
                = source_expression->vhdl->associations.size() * 64U;
        }
        const auto delay_width = [](const std::size_t value) {
            return value == 64U || value == 128U || value == 384U
                || value == 768U;
        };
        if (!source_width || !delay_width(*source_width)
            || !delay_width(width)) {
            report("FSIM-ELAB-VITAL-006",
                "vitalextendtofilldelay requires concrete scalar, 01, 01Z, or 01ZX delay types",
                span);
            return { true, std::nullopt };
        }
        const auto packed_source = lower_delay(
            source.operands.front(), *source_width);
        if (!packed_source) {
            return { true, std::nullopt };
        }
        if (*source_width == width) {
            return { true, packed_source };
        }
        const auto source_count = *source_width / 64U;
        const auto target_count = width / 64U;
        constexpr std::array<std::size_t, 12U> transition_group {
            0U, 1U, 0U, 0U, 1U, 1U, 0U, 0U, 1U, 1U, 0U, 1U
        };
        std::vector<RegisterId> values;
        values.reserve(target_count);
        for (std::size_t target { }; target < target_count; ++target) {
            std::size_t source_index { };
            if (source_count == 2U) {
                source_index = transition_group[target];
            } else if (source_count == 6U) {
                source_index = target < 6U
                    ? target : transition_group[target];
            } else if (source_count == 12U) {
                source_index = target;
            }
            const auto part = allocate_register(
                64U, frontend::ValueDomain::Integer);
            process_.operations.emplace_back(Extract { part,
                *packed_source,
                static_cast<std::uint32_t>(
                    (source_count - 1U - source_index) * 64U),
                64U });
            values.push_back(part);
        }
        const auto result = allocate_register(
            width, frontend::ValueDomain::Integer);
        process_.operations.emplace_back(Concatenate { result,
            std::move(values), static_cast<std::uint32_t>(width) });
        return { true, result };
    }

    if (native_name == VitalName::vitalcalcdelay) {
        const auto bound = bind_arguments(3U);
        if (!bound) {
            return { true, std::nullopt };
        }
        const auto& arguments = *bound;
        // NewVal and OldVal default to 'X' (VITAL_Timing declaration 13.1; the
        // body :9430/:9481 then yields MAXIMUM(tr10, tr01) for both X);
        // Delay has no default.
        if (!arguments[2] || width != 64U) {
            vital_actual_gap("Lowerer::lower_hir_vhdl_vital_expression");
            report("FSIM-ELAB-HIR-001",
                "vitalcalcdelay requires Delay and returns TIME", span);
            return { true, std::nullopt };
        }
        const auto new_value = arguments[0]
            ? lower_scalar_logic(*arguments[0])
            : std::optional<RegisterId> { state(runtime::Logic9::x) };
        const auto old_value = arguments[1]
            ? lower_scalar_logic(*arguments[1])
            : std::optional<RegisterId> { state(runtime::Logic9::x) };
        auto delay_width = hir_expression_width(
            *arguments[2], hir_process_scope_);
        if ((!delay_width || *delay_width == 0U)
            && specialized_hir_unit_->find_expression(*arguments[2])) {
            delay_width = 384U;
        }
        if (!new_value || !old_value || !delay_width
            || (*delay_width != 64U && *delay_width != 128U
                && *delay_width != 384U)) {
            report("FSIM-ELAB-VITAL-006",
                "vitalcalcdelay requires std_ulogic values and a scalar, 01, or 01Z delay",
                span);
            return { true, std::nullopt };
        }
        const auto delay = lower_delay(*arguments[2], *delay_width);
        if (!delay) {
            return { true, std::nullopt };
        }
        const auto count = *delay_width / 64U;
        const auto delay_at = [&](const std::size_t transition) {
            const auto result = allocate_register(
                64U, frontend::ValueDomain::Integer);
            process_.operations.emplace_back(Extract { result, *delay,
                static_cast<std::uint32_t>(
                    (count - 1U - transition) * 64U),
                64U });
            return result;
        };
        if (count == 1U) {
            return { true, delay_at(0U) };
        }
        const auto minimum = [&](const RegisterId left,
                                 const RegisterId right) {
            const auto less = allocate_register(
                1U, frontend::ValueDomain::Boolean);
            process_.operations.emplace_back(Binary {
                BinaryOperator::less_unsigned, less, left, right });
            return select(less, left, right, 64U,
                frontend::ValueDomain::Integer);
        };
        const auto maximum = [&](const RegisterId left,
                                 const RegisterId right) {
            const auto less = allocate_register(
                1U, frontend::ValueDomain::Boolean);
            process_.operations.emplace_back(Binary {
                BinaryOperator::less_unsigned, less, left, right });
            return select(less, right, left, 64U,
                frontend::ValueDomain::Integer);
        };
        const auto new_zero = either(state_matches(*new_value,
                                         runtime::Logic9::zero),
            state_matches(*new_value, runtime::Logic9::l));
        const auto new_one = either(state_matches(*new_value,
                                        runtime::Logic9::one),
            state_matches(*new_value, runtime::Logic9::h));
        const auto new_z = state_matches(*new_value, runtime::Logic9::z);
        const auto old_zero = either(state_matches(*old_value,
                                         runtime::Logic9::zero),
            state_matches(*old_value, runtime::Logic9::l));
        const auto old_one = either(state_matches(*old_value,
                                        runtime::Logic9::one),
            state_matches(*old_value, runtime::Logic9::h));
        const auto old_z = state_matches(*old_value, runtime::Logic9::z);
        const auto rise = delay_at(0U);
        const auto fall = delay_at(1U);
        if (count == 2U) {
            const auto old_other = maximum(fall, rise);
            const auto unknown_target = select(old_zero, rise,
                select(old_one, fall,
                    select(old_z, minimum(fall, rise), old_other, 64U,
                        frontend::ValueDomain::Integer),
                    64U, frontend::ValueDomain::Integer),
                64U, frontend::ValueDomain::Integer);
            const auto z_target = select(old_zero, rise,
                select(old_one, fall, old_other, 64U,
                    frontend::ValueDomain::Integer),
                64U, frontend::ValueDomain::Integer);
            return { true, select(new_zero, fall,
                               select(new_one, rise,
                                   select(new_z, z_target, unknown_target,
                                       64U,
                                       frontend::ValueDomain::Integer),
                                   64U, frontend::ValueDomain::Integer),
                               64U, frontend::ValueDomain::Integer) };
        }
        const auto tr0z = delay_at(2U);
        const auto trz1 = delay_at(3U);
        const auto tr1z = delay_at(4U);
        const auto trz0 = delay_at(5U);
        const auto from_unknown = select(new_zero, maximum(fall, trz0),
            select(new_one, maximum(rise, trz1),
                select(new_z, maximum(tr1z, tr0z), maximum(fall, rise),
                    64U, frontend::ValueDomain::Integer),
                64U, frontend::ValueDomain::Integer),
            64U, frontend::ValueDomain::Integer);
        const auto from_z = select(new_zero, trz0,
            select(new_one, trz1,
                select(new_z, maximum(tr0z, tr1z), minimum(trz1, trz0),
                    64U, frontend::ValueDomain::Integer),
                64U, frontend::ValueDomain::Integer),
            64U, frontend::ValueDomain::Integer);
        const auto from_one = select(new_zero, fall,
            select(new_one, rise,
                select(new_z, tr1z, minimum(fall, tr1z), 64U,
                    frontend::ValueDomain::Integer),
                64U, frontend::ValueDomain::Integer),
            64U, frontend::ValueDomain::Integer);
        const auto from_zero = select(new_zero, fall,
            select(new_one, rise,
                select(new_z, tr0z, minimum(rise, tr0z), 64U,
                    frontend::ValueDomain::Integer),
                64U, frontend::ValueDomain::Integer),
            64U, frontend::ValueDomain::Integer);
        return { true, select(old_zero, from_zero,
                           select(old_one, from_one,
                               select(old_z, from_z, from_unknown, 64U,
                                   frontend::ValueDomain::Integer),
                               64U, frontend::ValueDomain::Integer),
                           64U, frontend::ValueDomain::Integer) };
    }

    const bool unary = native_name == VitalName::vitalbuf
        || native_name == VitalName::vitalinv
        || native_name == VitalName::vitalident;
    if (unary || vital_logic_name(native_name)) {
        if (width != 1U) {
            report("FSIM-ELAB-VITAL-002",
                name + " returns one std_ulogic value", span);
            return { true, std::nullopt };
        }
        std::size_t input_count = unary ? 1U : 0U;
        bool reduction { };
        if (!unary) {
            if (vital_is_vector_gate(native_name)) {
                input_count = 1U;
                reduction = true;
            } else {
                input_count = vital_gate_inputs(native_name);
            }
        }
        std::vector<std::optional<semantic::ExpressionId>> inputs(
            input_count);
        std::optional<semantic::ExpressionId> map;
        // The formals are the inputs (positions 0 .. input_count - 1) and
        // then ResultMap (the declarations of VITAL_Primitives).
        const auto positions = vital_operand_positions(source);
        for (std::size_t index { }; index < source.operands.size(); ++index) {
            const auto position = positions[index];
            if (!position || *position > input_count) {
                vital_actual_gap("Lowerer::lower_hir_vhdl_vital_expression");
                report("FSIM-ELAB-HIR-001",
                    name + " has an unknown, duplicate, or misplaced association",
                    operand_span(source.operands[index]));
                return { true, std::nullopt };
            }
            if (*position == input_count) {
                if (map) {
                    vital_actual_gap("Lowerer::lower_hir_vhdl_vital_expression");
                    report("FSIM-ELAB-HIR-001",
                        name + " has duplicate ResultMap associations",
                        operand_span(source.operands[index]));
                    return { true, std::nullopt };
                }
                map = source.operands[index];
                continue;
            }
            if (inputs[*position]) {
                vital_actual_gap("Lowerer::lower_hir_vhdl_vital_expression");
                report("FSIM-ELAB-HIR-001",
                    name + " has an unknown, duplicate, or misplaced association",
                    operand_span(source.operands[index]));
                return { true, std::nullopt };
            }
            inputs[*position] = source.operands[index];
        }
        if (std::ranges::any_of(inputs,
                [](const auto& input) { return !input; })) {
            vital_actual_gap("Lowerer::lower_hir_vhdl_vital_expression");
            report("FSIM-ELAB-HIR-001",
                name + " is missing a required input", span);
            return { true, std::nullopt };
        }

        RegisterId raw;
        if (reduction) {
            auto input_width = hir_expression_width(
                *inputs.front(), hir_process_scope_);
            const auto input_expression
                = specialized_hir_unit_->find_expression(*inputs.front());
            if (!input_width && input_expression
                && input_expression->vhdl != nullptr
                && input_expression->vhdl->kind
                    == semantic::vhdl::ExpressionKind::string_literal
                && input_expression->vhdl->decoded_string
                && input_expression->vhdl->decoded_string->empty()) {
                input_width = 0U;
            }
            if (!input_width) {
                report("FSIM-ELAB-VITAL-004",
                    name + " requires a concrete std_logic_vector input",
                    operand_span(*inputs.front()));
                return { true, std::nullopt };
            }
            if (*input_width == 0U) {
                raw = state(vital_is_and(native_name)
                            || vital_is_nand(native_name)
                        ? runtime::Logic9::one
                        : runtime::Logic9::zero);
            } else {
                const auto input = promote_logic(lower_hir_expression(
                    *inputs.front(), *input_width), *input_width);
                if (!input) {
                    report("FSIM-ELAB-VITAL-004",
                        name + " requires a standard-logic vector",
                        operand_span(*inputs.front()));
                    return { true, std::nullopt };
                }
                // The body's loop (:20242-20312) folds `Result op Data(i)`
                // from '1' (AND, NAND) or '0' with the nine-value
                // std_logic_1164 operators; those tables are associative and
                // commutative, so it is the nine-valued Reduction (a Logic9
                // source into a Logic9 destination, E2 F7): 'U' survives
                // where no element decides the result.
                raw = allocate_register(
                    1U, frontend::ValueDomain::Logic9);
                process_.operations.emplace_back(Reduction {
                    vital_is_and(native_name) || vital_is_nand(native_name)
                        ? ReductionOperator::bit_and
                        : vital_is_or(native_name) || vital_is_nor(native_name)
                        ? ReductionOperator::bit_or
                        : ReductionOperator::bit_xor,
                    raw, *input });
            }
        } else {
            std::vector<RegisterId> values;
            values.reserve(inputs.size());
            for (const auto input_id : inputs) {
                const auto input = lower_scalar_logic(*input_id);
                if (!input) {
                    report("FSIM-ELAB-VITAL-004",
                        name + " requires std_ulogic inputs",
                        operand_span(*input_id));
                    return { true, std::nullopt };
                }
                values.push_back(*input);
            }
            raw = values.front();
            const auto operation = vital_is_and(native_name)
                    || vital_is_nand(native_name)
                ? BinaryOperator::bit_and
                : vital_is_or(native_name) || vital_is_nor(native_name)
                ? BinaryOperator::bit_or
                : BinaryOperator::bit_xor;
            for (std::size_t index { 1U }; index < values.size(); ++index) {
                const auto combined = allocate_register(
                    1U, frontend::ValueDomain::Logic9);
                process_.operations.emplace_back(Binary {
                    operation, combined, raw, values[index] });
                raw = combined;
            }
        }
        if (native_name == VitalName::vitalinv || vital_is_nand(native_name)
            || vital_is_nor(native_name) || vital_is_xnor(native_name)) {
            const auto inverted = allocate_register(
                1U, frontend::ValueDomain::Logic9);
            process_.operations.emplace_back(UnaryNot { inverted, raw });
            raw = inverted;
        }
        // VitalIDENT returns ResultMap(To_UX01Z(Data)) (body :20563-20569)
        // over the five-element VitalResultZMapType; every other gate returns
        // a UX01 value through the four-element VitalResultMapType.
        if (native_name == VitalName::vitalident) {
            raw = normalize_ux01z(raw);
        } else {
            raw = normalize_ux01(raw);
        }
        return { true, result_map(raw, map,
                           native_name == VitalName::vitalident ? 5U : 4U) };
    }

    if (native_name == VitalName::vitaltruthtable) {
        const auto bound = bind_arguments(2U);
        if (!bound) {
            return { true, std::nullopt };
        }
        std::optional<bool> declared_scalar;
        if (source.resolved_declaration) {
            const auto declaration = specialized_hir_unit_->find_declaration(
                *source.resolved_declaration);
            if (declaration && declaration->vhdl != nullptr
                && declaration->vhdl->callable
                && declaration->vhdl->callable->return_type) {
                if (const auto* const type = hir_vhdl_vital_stored_type_native(
                        *declaration->vhdl->callable->return_type,
                        declaration->vhdl->scope)) {
                    declared_scalar = type->package_id
                            == semantic::VhdlNativePackage::
                                ieee_std_logic_1164
                        && type->name == semantic::VhdlNativeName::std_logic;
                }
            }
        }
        if (!declared_scalar) {
            // The overload (std_logic or std_logic_vector result) is the
            // callee's declared one; with no resolved declaration it is
            // never guessed from the context width.
            report("FSIM-ELAB-VITAL-008",
                "vitaltruthtable call does not resolve to a std_logic or "
                "std_logic_vector overload",
                span);
            return { true, std::nullopt };
        }
        return { true,
            lower_hir_vhdl_vital_truth_table_value((*bound)[0], (*bound)[1],
                *declared_scalar, expected_width, span) };
    }

    if (native_name == VitalName::vitalmux
        || native_name == VitalName::vitalmux2
        || native_name == VitalName::vitalmux4
        || native_name == VitalName::vitalmux8) {
        std::optional<semantic::ExpressionId> data_expression;
        std::optional<semantic::ExpressionId> select_expression;
        std::optional<semantic::ExpressionId> map;
        std::optional<semantic::ExpressionId> data0_expression;
        std::optional<semantic::ExpressionId> data1_expression;
        // The formals of VitalMUX2 are Data1, Data0, dSelect, ResultMap; of
        // the others Data, dSelect, ResultMap.
        const bool mux2 = native_name == VitalName::vitalmux2;
        const auto positions = vital_operand_positions(source);
        for (std::size_t index { }; index < source.operands.size(); ++index) {
            const auto assign_once = [&](auto& target) {
                if (target) {
                    return false;
                }
                target = source.operands[index];
                return true;
            };
            bool assigned { };
            const auto position = positions[index];
            if (position && mux2 && *position == 0U) {
                assigned = assign_once(data1_expression);
            } else if (position && mux2 && *position == 1U) {
                assigned = assign_once(data0_expression);
            } else if (position && !mux2 && *position == 0U) {
                assigned = assign_once(data_expression);
            } else if (position && *position == (mux2 ? 2U : 1U)) {
                assigned = assign_once(select_expression);
            } else if (position && *position == (mux2 ? 3U : 2U)) {
                assigned = assign_once(map);
            }
            if (!assigned) {
                vital_actual_gap("Lowerer::lower_hir_vhdl_vital_expression");
                report("FSIM-ELAB-HIR-001",
                    name + " has an unknown, duplicate, or misplaced argument",
                    operand_span(source.operands[index]));
                return { true, std::nullopt };
            }
        }
        if (width != 1U || !select_expression
            || (native_name == VitalName::vitalmux2
                    ? !data0_expression || !data1_expression
                    : !data_expression)) {
            vital_actual_gap("Lowerer::lower_hir_vhdl_vital_expression");
            report("FSIM-ELAB-HIR-001",
                name + " is missing a required data or select input", span);
            return { true, std::nullopt };
        }
        std::size_t data_width { 2U };
        std::size_t select_width { 1U };
        std::optional<RegisterId> data;
        if (native_name == VitalName::vitalmux2) {
            const auto data1 = lower_scalar_logic(*data1_expression);
            const auto data0 = lower_scalar_logic(*data0_expression);
            if (!data1 || !data0) {
                return { true, std::nullopt };
            }
            const auto packed = allocate_register(
                2U, frontend::ValueDomain::Logic9);
            process_.operations.emplace_back(Concatenate {
                packed, { *data1, *data0 }, 2U });
            data = packed;
        } else {
            const auto inferred_data_width = hir_expression_width(
                *data_expression, hir_process_scope_);
            const auto inferred_select_width = hir_expression_width(
                *select_expression, hir_process_scope_);
            if (!inferred_data_width || !inferred_select_width) {
                report("FSIM-ELAB-VITAL-007",
                    name + " requires concrete vectors", span);
                return { true, std::nullopt };
            }
            if (*inferred_data_width == 0U || *inferred_select_width == 0U) {
                // A null Data leaves lDat all 'X' (:20744) and a null dSelect
                // reaches VInterMux's final ELSE (:20725): both return 'X'.
                return { true, result_map(
                                   state(runtime::Logic9::x), map, 4U) };
            }
            data_width = *inferred_data_width;
            select_width = *inferred_select_width;
            data = promote_logic(lower_hir_expression(
                *data_expression, data_width), data_width);
        }
        const auto selector = promote_logic(lower_hir_expression(
            *select_expression, select_width), select_width);
        if (!data || !selector) {
            report("FSIM-ELAB-VITAL-004",
                name + " requires standard-logic data and select inputs",
                span);
            return { true, std::nullopt };
        }
        if (select_width >= std::numeric_limits<std::size_t>::digits) {
            report("FSIM-ELAB-VITAL-007",
                name + " select width exceeds its index space", span);
            return { true, std::nullopt };
        }
        // lDat is msb = 2**dSelect'LENGTH elements (:20744-20760): Data longer
        // than that contributes its msb rightmost elements (the leftmost
        // excess is ignored), a shorter Data leaves the rest 'X'. Element
        // index k counts from the right, so the rightmost `limit` bits are
        // the candidates; an index beyond them is 'X', and a select level
        // that pairs a candidate with 'X' merges to the candidate for the
        // selecting value and to 'X' otherwise (VitalSame of unequal values).
        const auto limit = select_width < 32U
            ? std::min(data_width, std::size_t { 1U } << select_width)
            : data_width;
        std::vector<RegisterId> candidates;
        candidates.reserve(limit);
        for (std::size_t index { }; index < limit; ++index) {
            const auto bit = allocate_register(
                1U, frontend::ValueDomain::Logic9);
            process_.operations.emplace_back(Extract { bit, *data,
                static_cast<std::uint32_t>(index), 1U });
            candidates.push_back(normalize_ux01(bit));
        }
        const auto unknown = state(runtime::Logic9::x);
        for (std::size_t bit { }; bit < select_width; ++bit) {
            const auto selected_bit = allocate_register(
                1U, frontend::ValueDomain::Logic9);
            process_.operations.emplace_back(Extract { selected_bit,
                *selector, static_cast<std::uint32_t>(bit), 1U });
            const auto select_zero = either(state_matches(selected_bit,
                                                runtime::Logic9::zero),
                state_matches(selected_bit, runtime::Logic9::l));
            const auto select_one = either(state_matches(selected_bit,
                                               runtime::Logic9::one),
                state_matches(selected_bit, runtime::Logic9::h));
            std::vector<RegisterId> next;
            next.reserve((candidates.size() + 1U) / 2U);
            for (std::size_t index { }; index < candidates.size();
                 index += 2U) {
                const auto low = candidates[index];
                const auto high = index + 1U < candidates.size()
                    ? candidates[index + 1U] : unknown;
                const auto equal = allocate_register(
                    1U, frontend::ValueDomain::Boolean);
                process_.operations.emplace_back(Binary {
                    BinaryOperator::case_equal, equal, low, high });
                const auto merged = select(equal, low, unknown, 1U,
                    frontend::ValueDomain::Logic9);
                next.push_back(select(select_zero, low,
                    select(select_one, high, merged,
                        1U, frontend::ValueDomain::Logic9),
                    1U, frontend::ValueDomain::Logic9));
            }
            candidates = std::move(next);
        }
        return { true, result_map(candidates.front(), map, 4U) };
    }

    if (native_name == VitalName::vitaldecoder
        || native_name == VitalName::vitaldecoder2
        || native_name == VitalName::vitaldecoder4
        || native_name == VitalName::vitaldecoder8) {
        std::array<std::optional<semantic::ExpressionId>, 2U> arguments;
        std::optional<semantic::ExpressionId> map;
        // The formals are Data, Enable, ResultMap.
        const auto positions = vital_operand_positions(source);
        for (std::size_t index { }; index < source.operands.size(); ++index) {
            const auto position = positions[index];
            if (position && *position == 2U && !map) {
                map = source.operands[index];
                continue;
            }
            if (!position || *position >= arguments.size()
                || arguments[*position]) {
                vital_actual_gap("Lowerer::lower_hir_vhdl_vital_expression");
                report("FSIM-ELAB-HIR-001",
                    name + " has an unknown, duplicate, or misplaced argument",
                    operand_span(source.operands[index]));
                return { true, std::nullopt };
            }
            arguments[*position] = source.operands[index];
        }
        // The result is the function's own array (std_logic_vector2/4/8,
        // 2**Data'LENGTH elements, or "X" for a null Data, body
        // :20772-20862), never a width the context imposes.
        const auto result_width = profile->width;
        if (!arguments[0] || !arguments[1]) {
            report("FSIM-ELAB-VITAL-007",
                name + " requires Data and Enable", span);
            return { true, std::nullopt };
        }
        if (native_name == VitalName::vitaldecoder && result_width == 1U) {
            // VitalDECODER of a null Data: ELSE RETURN "X" (:20862), the
            // ResultMap is not applied.
            return { true, state(runtime::Logic9::x) };
        }
        if (native_name == VitalName::vitaldecoder && result_width == 0U) {
            // The profile leaves the width at zero for a Data wider than the
            // limit (or of unknown width): say so, not a result-width error.
            report("FSIM-ELAB-VITAL-007",
                name + " supports a Data of at most "
                    + std::to_string(vital_decoder_function_limit)
                    + " elements of known width (2**"
                    + std::to_string(vital_decoder_function_limit)
                    + " results)",
                operand_span(*arguments[0]));
            return { true, std::nullopt };
        }
        if (result_width < 2U || (result_width & (result_width - 1U)) != 0U) {
            report("FSIM-ELAB-VITAL-007",
                name + " requires a power-of-two result width", span);
            return { true, std::nullopt };
        }
        const auto data_width
            = static_cast<std::size_t>(std::bit_width(result_width)) - 1U;
        const auto inferred_width = hir_expression_width(
            *arguments[0], hir_process_scope_);
        if (!inferred_width || *inferred_width != data_width) {
            report("FSIM-ELAB-VITAL-007",
                name + " data width does not match its result width",
                operand_span(*arguments[0]));
            return { true, std::nullopt };
        }
        const auto data = promote_logic(lower_hir_expression(
            *arguments[0], data_width), data_width);
        const auto enable = lower_scalar_logic(*arguments[1]);
        if (!data || !enable) {
            report("FSIM-ELAB-VITAL-004",
                name + " requires standard-logic inputs", span);
            return { true, std::nullopt };
        }
        // The Enable and each Data bit, normalized to UX01 and inverted once
        // (not once per output).
        const auto normalized_enable = normalize_ux01(*enable);
        std::vector<RegisterId> bit_true(data_width);
        std::vector<RegisterId> bit_false(data_width);
        for (std::size_t bit { }; bit < data_width; ++bit) {
            const auto source_bit = allocate_register(
                1U, frontend::ValueDomain::Logic9);
            process_.operations.emplace_back(Extract { source_bit,
                *data, static_cast<std::uint32_t>(bit), 1U });
            bit_true[bit] = normalize_ux01(source_bit);
            bit_false[bit] = allocate_register(
                1U, frontend::ValueDomain::Logic9);
            process_.operations.emplace_back(
                UnaryNot { bit_false[bit], bit_true[bit] });
        }
        std::vector<RegisterId> outputs(result_width);
        for (std::size_t output { }; output < result_width; ++output) {
            auto value = normalized_enable;
            for (std::size_t bit { }; bit < data_width; ++bit) {
                const auto selected_bit = ((output >> bit) & 1U) == 0U
                    ? bit_false[bit] : bit_true[bit];
                const auto combined = allocate_register(
                    1U, frontend::ValueDomain::Logic9);
                process_.operations.emplace_back(Binary {
                    BinaryOperator::bit_and, combined, value,
                    selected_bit });
                value = combined;
            }
            const auto mapped = result_map(value, map, 4U);
            if (!mapped) {
                return { true, std::nullopt };
            }
            outputs[output] = *mapped;
        }
        std::ranges::reverse(outputs);
        const auto result = allocate_register(
            result_width, frontend::ValueDomain::Logic9);
        process_.operations.emplace_back(Concatenate { result,
            std::move(outputs), static_cast<std::uint32_t>(result_width) });
        return { true, result };
    }

    if (native_name == VitalName::vitalbufif0
        || native_name == VitalName::vitalbufif1
        || native_name == VitalName::vitalinvif0
        || native_name == VitalName::vitalinvif1) {
        std::array<std::optional<semantic::ExpressionId>, 2U> arguments;
        std::optional<semantic::ExpressionId> map;
        // The formals are Data, Enable, ResultMap.
        const auto positions = vital_operand_positions(source);
        for (std::size_t index { }; index < source.operands.size(); ++index) {
            const auto position = positions[index];
            if (position && *position == 2U && !map) {
                map = source.operands[index];
                continue;
            }
            if (!position || *position >= arguments.size()
                || arguments[*position]) {
                vital_actual_gap("Lowerer::lower_hir_vhdl_vital_expression");
                report("FSIM-ELAB-HIR-001",
                    name + " has an unknown, duplicate, or misplaced argument",
                    operand_span(source.operands[index]));
                return { true, std::nullopt };
            }
            arguments[*position] = source.operands[index];
        }
        if (width != 1U || !arguments[0] || !arguments[1]) {
            vital_actual_gap("Lowerer::lower_hir_vhdl_vital_expression");
            report("FSIM-ELAB-HIR-001",
                name + " requires Data and Enable std_ulogic inputs", span);
            return { true, std::nullopt };
        }
        auto data = lower_scalar_logic(*arguments[0]);
        const auto enable = lower_scalar_logic(*arguments[1]);
        if (!data || !enable) {
            report("FSIM-ELAB-VITAL-004",
                name + " requires std_ulogic inputs", span);
            return { true, std::nullopt };
        }
        data = normalize_ux01(*data);
        if (native_name == VitalName::vitalinvif0
            || native_name == VitalName::vitalinvif1) {
            const auto inverted = allocate_register(
                1U, frontend::ValueDomain::Logic9);
            process_.operations.emplace_back(UnaryNot { inverted, *data });
            data = inverted;
        }
        const auto low = either(state_matches(*enable,
                                    runtime::Logic9::zero),
            state_matches(*enable, runtime::Logic9::l));
        const auto high = either(state_matches(*enable,
                                     runtime::Logic9::one),
            state_matches(*enable, runtime::Logic9::h));
        const bool active_high = native_name == VitalName::vitalbufif1
            || native_name == VitalName::vitalinvif1;
        // BufIf0/BufIf1/InvIf0/InvIf1_Table (body :18180-18210): an enable
        // of 'U' gives 'U' for every data value, any other non-0/1 enable
        // gives 'X'.
        const auto raw = select(active_high ? high : low, *data,
            select(active_high ? low : high, state(runtime::Logic9::z),
                select(state_matches(*enable, runtime::Logic9::u),
                    state(runtime::Logic9::u), state(runtime::Logic9::x),
                    1U, frontend::ValueDomain::Logic9),
                1U, frontend::ValueDomain::Logic9),
            1U, frontend::ValueDomain::Logic9);
        return { true, result_map(raw, map, 5U) };
    }

    return { false, std::nullopt };
}

// The native VITAL entry of a function call (IEEE 1076.4): none for a user
// declaration, which takes precedence over the intrinsic even when a VITAL
// package is visible, and for every other package's.
void Lowerer::clear_hir_vital_native_cache() const noexcept
{
    hir_vital_native_cache_.clear();
    hir_vital_native_cache_unit_ = nullptr;
}

const semantic::VhdlNativeIntrinsic* Lowerer::hir_vhdl_vital_native(
    const semantic::ExpressionId expression) const
{
    if (specialized_hir_unit_ == nullptr) {
        return nullptr;
    }
    if (hir_vital_native_cache_unit_ != specialized_hir_unit_) {
        hir_vital_native_cache_.clear();
        hir_vital_native_cache_unit_ = specialized_hir_unit_;
    }
    // The resolution depends on the unit and the expression.
    const auto key = vital_native_cache_key(false, expression.value());
    if (key) {
        if (const auto found = hir_vital_native_cache_.find(*key);
            found != hir_vital_native_cache_.end()) {
            return found->second;
        }
    }
    const auto* const native = vital_expression_native(
        *specialized_hir_unit_, expression, hir_resolver());
    if (key) {
        hir_vital_native_cache_.emplace(*key, native);
    }
    return native;
}

// The native VITAL entry a procedure call statement calls: the declaration
// name analysis resolved, else the one every visible candidate is.
const semantic::VhdlNativeIntrinsic* Lowerer::hir_vhdl_vital_native(
    const semantic::StatementId statement_id) const
{
    if (specialized_hir_unit_ == nullptr) {
        return nullptr;
    }
    if (hir_vital_native_cache_unit_ != specialized_hir_unit_) {
        hir_vital_native_cache_.clear();
        hir_vital_native_cache_unit_ = specialized_hir_unit_;
    }
    // The same discipline as the expression overload: the resolution
    // depends on the unit and the statement.
    const auto key = vital_native_cache_key(true, statement_id.value());
    if (key) {
        if (const auto found = hir_vital_native_cache_.find(*key);
            found != hir_vital_native_cache_.end()) {
            return found->second;
        }
    }
    const auto* const native = [&]() -> const semantic::VhdlNativeIntrinsic* {
        const auto statement
            = specialized_hir_unit_->find_statement(statement_id);
        if (!statement || statement->vhdl == nullptr
            || statement->vhdl->kind
                != semantic::vhdl::StatementKind::procedure_call) {
            return nullptr;
        }
        if (statement->vhdl->resolved_procedure) {
            return vital_native_declaration(*specialized_hir_unit_,
                statement->vhdl->resolved_procedure);
        }
        const semantic::VhdlNativeIntrinsic* first { };
        for (const auto candidate : hir_resolver()
                 .resolve_vhdl_callable_candidates(
                     statement->vhdl->procedure, statement->vhdl->scope)
                 .candidates) {
            const auto* entry
                = vital_native_declaration(*specialized_hir_unit_, candidate);
            if (entry == nullptr
                || (first != nullptr && first->name != entry->name)) {
                return nullptr;
            }
            first = entry;
        }
        return first;
    }();
    if (key) {
        hir_vital_native_cache_.emplace(*key, native);
    }
    return native;
}

// The native VITAL type (VitalGlitchDataType, STD_LOGIC ...) a subtype
// indication denotes through its subtype chain; null for another type.
const semantic::VhdlNativeIntrinsic* Lowerer::hir_vhdl_vital_type_native(
    const semantic::vhdl::SubtypeIndication& subtype) const
{
    return specialized_hir_unit_ == nullptr
        ? nullptr
        : semantic::vhdl_native_type_of(
              *specialized_hir_unit_, subtype.type_mark.target);
}

// A written type mark of a unit loaded from a precompiled store keeps the
// declaration its name analysis selected (Name::selected, anchored); the
// resolved TypeMark::target is derived state that the load does not
// restore, so the native identity follows the stored selection.
const semantic::VhdlNativeIntrinsic* Lowerer::hir_vhdl_vital_stored_type_native(
    const semantic::vhdl::SubtypeIndication& subtype,
    const semantic::ScopeId scope) const
{
    if (specialized_hir_unit_ == nullptr) {
        return nullptr;
    }
    if (subtype.type_mark.resolved()) {
        return hir_vhdl_vital_type_native(subtype);
    }
    const auto stored = hir_resolver().stored_vhdl_type_identity(
        subtype, scope);
    return stored && stored->type
        ? semantic::vhdl_native_type_of(*specialized_hir_unit_, *stored->type)
        : nullptr;
}

// The index range of a VITAL decoder call's value, as the printed body
// (1076.4-2000 13.4, std_logic overloads :20772-20862) returns it:
//  - VitalDECODER2/4/8 return std_logic_vector2/4/8, the constrained
//    subtypes (1 DOWNTO 0), (3 DOWNTO 0), (7 DOWNTO 0) (:7855-7858);
//  - VitalDECODER with Data'LENGTH 1, 2, 3 returns exactly those values
//    (a function value keeps the bounds of the returned object, 4.2.1);
//  - with Data'LENGTH > 3 it returns the concatenation of two decoder
//    results (:20855-20860): by IEEE 1076-2019 9.2.5 a) the direction is
//    that of the index subtype S of the base type of the result
//    (std_logic_vector: NATURAL, ascending) and the left bound is S'LEFT
//    (0), so the range is 0 TO width-1;
//  - with a null Data it returns "X" (:20862): a one-element string literal
//    of an unconstrained array type takes S'LEFT and the direction of S
//    (9.3.2, 9.3.3.3), i.e. 0 TO 0.
std::optional<Lowerer::HirPackedRange> Lowerer::hir_vhdl_vital_result_range(
    const semantic::vhdl::Expression& call, const std::size_t width) const
{
    if (specialized_hir_unit_ == nullptr || width == 0U) {
        return std::nullopt;
    }
    const auto* const native = vital_native_declaration(
        *specialized_hir_unit_, call.resolved_declaration);
    if (native == nullptr) {
        return std::nullopt;
    }
    const auto downto = [](const std::size_t count) {
        return HirPackedRange { static_cast<std::int64_t>(count) - 1, 0,
            true };
    };
    switch (native->name) {
    case VitalName::vitaldecoder2: return width == 2U ? std::optional { downto(2U) } : std::nullopt;
    case VitalName::vitaldecoder4: return width == 4U ? std::optional { downto(4U) } : std::nullopt;
    case VitalName::vitaldecoder8: return width == 8U ? std::optional { downto(8U) } : std::nullopt;
    case VitalName::vitaldecoder:
        if (width == 2U || width == 4U || width == 8U) {
            return downto(width);
        }
        if ((width & (width - 1U)) != 0U) {
            return std::nullopt;
        }
        return HirPackedRange { 0, static_cast<std::int64_t>(width) - 1,
            false };
    default:
        return std::nullopt;
    }
}

std::optional<semantic::ExpressionId> Lowerer::HirVitalActuals::find(
    const std::string_view formal, const std::size_t position) const
{
    if (const auto selected = named.find(formal); selected != named.end()) {
        return selected->second;
    }
    return position < positional.size()
        ? std::optional { positional[position] }
        : std::nullopt;
}

Lowerer::HirVitalActuals Lowerer::collect_hir_vital_actuals(
    const std::span<const semantic::vhdl::ProcedureAssociation> arguments,
    const std::string_view code, const std::string_view label, bool& valid)
{
    HirVitalActuals result;
    bool saw_named { };
    for (const auto& association : arguments) {
        if (association.formal) {
            saw_named = true;
            const auto formal = lowercase_ascii_copy(
                vital_detail::vital_simple_name(association.formal->text()));
            if (!result.named.emplace(formal, association.actual).second) {
                report(std::string { code },
                    "duplicate " + std::string { label }
                        + " actual for formal '" + formal + "'",
                    hir_source_span(association.source));
                valid = false;
            }
        } else {
            if (saw_named) {
                report(std::string { code },
                    "a positional " + std::string { label }
                        + " actual cannot follow a named actual",
                    hir_source_span(association.source));
                valid = false;
            }
            result.positional.push_back(association.actual);
        }
    }
    return result;
}

frontend::SourceSpan Lowerer::hir_expression_span(
    const semantic::ExpressionId id,
    const frontend::SourceSpan& fallback) const
{
    const auto expression = specialized_hir_unit_->find_expression(id);
    return expression && expression->vhdl != nullptr
        ? hir_source_span(expression->vhdl->source)
        : fallback;
}

bool Lowerer::hir_vital_static_bool(
    const std::optional<semantic::ExpressionId> expression,
    const std::string_view formal, const bool fallback,
    const std::string_view code, const std::string_view label, bool& valid)
{
    if (!expression) {
        return fallback;
    }
    const auto value = hir_constant_integer(*expression);
    if (!value || (*value != 0 && *value != 1)) {
        report(std::string { code },
            std::string { label } + " formal '" + std::string { formal }
                + "' requires a static Boolean value",
            hir_expression_span(*expression, { }));
        valid = false;
        return fallback;
    }
    return *value != 0;
}

std::string Lowerer::hir_vital_static_string(
    const std::optional<semantic::ExpressionId> expression_id,
    const std::string_view formal, const std::string_view fallback,
    const std::string_view code, const std::string_view label, bool& valid)
{
    if (!expression_id) {
        return std::string { fallback };
    }
    const auto expression = specialized_hir_unit_->find_expression(
        *expression_id);
    if (!expression || expression->vhdl == nullptr
        || expression->vhdl->kind
            != semantic::vhdl::ExpressionKind::string_literal
        || !expression->vhdl->decoded_string) {
        report(std::string { code },
            std::string { label } + " formal '" + std::string { formal }
                + "' requires a static string literal",
            hir_expression_span(*expression_id, { }));
        valid = false;
        return std::string { fallback };
    }
    return *expression->vhdl->decoded_string;
}

std::optional<RegisterId> Lowerer::lower_hir_vhdl_vital_truth_table_value(
    std::optional<semantic::ExpressionId> table_expression,
    const std::optional<semantic::ExpressionId> data_expression,
    const bool scalar_overload, const std::size_t expected_width,
    const frontend::SourceSpan& span)
{
    // The VITAL_Primitives VitalTruthTable functions (IEEE 1076.4-2000
    // :24047-24143), shared by the procedures that call them (:24144-24190).
    const auto state = [&](const runtime::Logic9 value) {
        PackedLogic4 packed(1U);
        packed.fill(value);
        return load_constant(std::move(packed), frontend::ValueDomain::Logic9);
    };
    const auto state_matches = [&](const RegisterId value,
                                   const runtime::Logic9 expected) {
        const auto result = allocate_register(
            1U, frontend::ValueDomain::Boolean);
        process_.operations.emplace_back(Binary {
            BinaryOperator::case_equal, result, value, state(expected) });
        return result;
    };
    const auto either = [&](const RegisterId left,
                            const RegisterId right) {
        const auto result = allocate_register(
            1U, frontend::ValueDomain::Boolean);
        process_.operations.emplace_back(Binary {
            BinaryOperator::bit_or, result, left, right });
        return result;
    };
    const auto select = [&](const RegisterId condition,
                            const RegisterId when_true,
                            const RegisterId when_false,
                            const std::size_t selected_width,
                            const frontend::ValueDomain domain) {
        const auto result = allocate_register(selected_width, domain);
        process_.operations.emplace_back(ConditionalSelect {
            result, condition, when_true, when_false });
        return result;
    };
    const auto operand_span = [&](const semantic::ExpressionId id) {
        return hir_expression_span(id, span);
    };
    const auto promote_logic = [&](std::optional<RegisterId> value,
                                   const std::size_t value_width)
        -> std::optional<RegisterId> {
        if (!value) {
            return std::nullopt;
        }
        if (register_domain(*value) == frontend::ValueDomain::Logic9) {
            return value;
        }
        if (register_domain(*value) != frontend::ValueDomain::Bit2
            && register_domain(*value) != frontend::ValueDomain::Logic4) {
            return std::nullopt;
        }
        const auto promoted = allocate_register(
            value_width, frontend::ValueDomain::Logic9);
        process_.operations.emplace_back(CopyRegister { promoted, *value });
        return promoted;
    };
    const auto data_width = data_expression
        ? hir_expression_width(*data_expression, hir_process_scope_)
        : std::nullopt;
    // A table actual naming a constant stands for the constant's value
    // (the TruthTable formal is an ordinary constant parameter, body
    // :24049): follow the name to its initializer, also through
    // constants initialised by another constant.
    for (std::size_t steps { }; table_expression && steps < 8U; ++steps) {
        const auto declaration
            = hir_referenced_declaration(*table_expression);
        const auto initializer = declaration
            ? hir_constant_initializer(*declaration)
            : std::nullopt;
        if (!initializer || *initializer == *table_expression) {
            break;
        }
        table_expression = initializer;
    }
    const auto table = table_expression
        ? specialized_hir_unit_->find_expression(*table_expression)
        : std::nullopt;
    if (!table || table->vhdl == nullptr || !data_expression
        || !data_width || *data_width == 0U
        || table->vhdl->kind
            != semantic::vhdl::ExpressionKind::aggregate
        || table->vhdl->operands.empty()) {
        report("FSIM-ELAB-VITAL-008",
            "vitaltruthtable requires a nonempty static two-dimensional "
            "table and a non-null DataIn",
            span);
        return std::nullopt;
    }
    // OutSize = TruthTable'LENGTH(2) - DataIn'LENGTH (:24053). The
    // std_logic overload takes a table with more output columns than one
    // too: it calls the vector overload, reports ErrTabResLrg (severity
    // WARNING, :18498, :24131-24135) and returns TempResult(0), the
    // rightmost output column (:24138). Which overload the call
    // denotes follows from the callee's declared return type.
    std::size_t row_columns { };
    {
        const auto first_row = specialized_hir_unit_->find_expression(
            table->vhdl->operands.front());
        if (first_row && first_row->vhdl != nullptr
            && first_row->vhdl->kind
                == semantic::vhdl::ExpressionKind::aggregate) {
            row_columns = first_row->vhdl->operands.size();
        }
    }
    if (row_columns <= *data_width) {
        // ErrTabWidSml (:24114, :24144-24147), severity ERROR: the std_logic
        // overload returns 'X'.
        const auto never = load_constant(unsigned_value(0U, 1U),
            frontend::ValueDomain::Boolean);
        process_.operations.emplace_back(Assert { never,
            InternedString { std::string {
                "VitalTruthTable: Width of the Truth/State table is too small." } },
            AssertionSeverity::error, runtime_source_location(span) });
        if (!scalar_overload) {
            report("FSIM-ELAB-VITAL-008",
                "vitaltruthtable has no output column", span);
            return std::nullopt;
        }
        return state(runtime::Logic9::x);
    }
    const auto out_size = row_columns - *data_width;
    const std::size_t result_width = scalar_overload ? 1U : out_size;
    if (expected_width != 0U && expected_width != result_width) {
        report("FSIM-ELAB-VITAL-008",
            "each vitaltruthtable row must contain exactly "
            "DataIn'length plus result-width symbols",
            span);
        return std::nullopt;
    }
    if (scalar_overload && out_size > 1U) {
        const auto never = load_constant(unsigned_value(0U, 1U),
            frontend::ValueDomain::Boolean);
        process_.operations.emplace_back(Assert { never,
            InternedString { std::string {
                "VitalTruthTable: Result of Truth/State table has too few elements." } },
            AssertionSeverity::warning, runtime_source_location(span) });
    }
    const auto data = promote_logic(lower_hir_expression(
        *data_expression, *data_width), *data_width);
    if (!data) {
        report("FSIM-ELAB-VITAL-004",
            "vitaltruthtable DataIn must be a standard-logic vector",
            operand_span(*data_expression));
        return std::nullopt;
    }
    const auto symbol = [&](const semantic::ExpressionId id)
        -> std::optional<char> {
        const auto value = specialized_hir_unit_->find_expression(id);
        if (!value || value->vhdl == nullptr) {
            return std::nullopt;
        }
        auto text = std::string_view { value->vhdl->text };
        if (text.size() >= 3U && text.front() == '\''
            && text.back() == '\'') {
            text.remove_prefix(1U);
            text.remove_suffix(1U);
        }
        return text.size() == 1U
            ? std::optional { static_cast<char>(std::toupper(
                  static_cast<unsigned char>(text.front()))) }
            : std::nullopt;
    };
    const auto boolean = [&](const bool value) {
        const auto result
            = load_constant(unsigned_value(value ? 1U : 0U, 1U),
                frontend::ValueDomain::Boolean);
        return result;
    };
    std::vector<RegisterId> outputs(
        result_width, state(runtime::Logic9::x));
    // A matched row whose output portion holds 'B' (TruthTableOutMap
    // gives '-', body :18245-18249) is the run-time error ErrOutSym of
    // TruthOutputX01Z (:18909-18925): ERROR "VitalTruthTable: Illegal
    // symbol in the output portion of a Truth/State table." with the
    // symbol, and the whole result is 'X' (:24072-24085). The error is
    // raised only when the row is the first one that matches.
    // An input column symbol VitalTruthTable rejects ('Z':
    // ValidTruthTableInput, body :17693-17696) is the run-time error
    // ErrInpSym of the row the search reaches (every earlier column of
    // the row matched, no earlier row did): ERROR "VitalTruthTable:
    // Illegal symbol in the input portion of a Truth/State table." with
    // the symbol, the search ends (EXIT ColLoop) and the result is 'X'.
    // Both errors are decided in table order by the rows' matches.
    struct RowError {
        std::size_t reverse_index { };
        char symbol { };
        bool input { };
    };
    std::vector<RowError> row_errors;        // reverse table order
    std::vector<RegisterId> row_matches;     // reverse table order, every row
    for (auto row_id = table->vhdl->operands.rbegin();
         row_id != table->vhdl->operands.rend(); ++row_id) {
        const auto row = specialized_hir_unit_->find_expression(*row_id);
        if (!row || row->vhdl == nullptr
            || row->vhdl->kind
                != semantic::vhdl::ExpressionKind::aggregate
            || row->vhdl->operands.size() != row_columns) {
            report("FSIM-ELAB-VITAL-008",
                "each vitaltruthtable row must contain exactly "
                "DataIn'length plus result-width symbols",
                operand_span(*row_id));
            return std::nullopt;
        }
        auto row_match = boolean(true);
        // The row ends at its first rejected input symbol: the body
        // never looks at the columns after it.
        bool bad_input { };
        for (std::size_t column { }; column < *data_width && !bad_input;
             ++column) {
            const auto table_symbol = symbol(
                row->vhdl->operands[column]);
            if (!table_symbol || (*table_symbol != 'X'
                    && *table_symbol != '0' && *table_symbol != '1'
                    && *table_symbol != '-' && *table_symbol != 'B'
                    && *table_symbol != 'Z')) {
                report("FSIM-ELAB-VITAL-009",
                    "a vitaltruthtable input symbol must be a static "
                    "VitalTruthSymbolType literal",
                    operand_span(row->vhdl->operands[column]));
                return std::nullopt;
            }
            if (*table_symbol == 'Z') {
                bad_input = true;
                continue;
            }
            const auto input = allocate_register(
                1U, frontend::ValueDomain::Logic9);
            process_.operations.emplace_back(Extract { input, *data,
                static_cast<std::uint32_t>(
                    *data_width - 1U - column),
                1U });
            const auto is_zero = either(state_matches(input,
                                            runtime::Logic9::zero),
                state_matches(input, runtime::Logic9::l));
            const auto is_one = either(state_matches(input,
                                           runtime::Logic9::one),
                state_matches(input, runtime::Logic9::h));
            auto matches = boolean(true);
            if (*table_symbol == '0') {
                matches = is_zero;
            } else if (*table_symbol == '1') {
                matches = is_one;
            } else if (*table_symbol == 'B') {
                matches = either(is_zero, is_one);
            } else if (*table_symbol == 'X') {
                const auto known = either(is_zero, is_one);
                matches = allocate_register(
                    1U, frontend::ValueDomain::Boolean);
                process_.operations.emplace_back(
                    UnaryNot { matches, known });
            }
            const auto combined = allocate_register(
                1U, frontend::ValueDomain::Boolean);
            process_.operations.emplace_back(Binary {
                BinaryOperator::bit_and, combined, row_match,
                matches });
            row_match = combined;
        }
        // The first illegal output symbol of the row: the vector function
        // converts the columns from the last one on and stops at the
        // first error (:24072-24081); the std_logic overload calls it.
        char bad_output { };
        for (std::size_t column { row_columns };
             !bad_input && column > *data_width && bad_output == 0;
             --column) {
            const auto table_symbol = symbol(
                row->vhdl->operands[column - 1U]);
            if (table_symbol && *table_symbol == 'B') {
                bad_output = 'B';
            }
        }
        if (bad_input) {
            row_errors.push_back({ row_matches.size(), 'Z', true });
        } else if (bad_output != 0) {
            row_errors.push_back({ row_matches.size(), bad_output, false });
        }
        row_matches.push_back(row_match);
        for (std::size_t output { }; output < result_width; ++output) {
            // The std_logic overload keeps the rightmost output column
            // (TempResult(0), :24138); the vector one keeps all of them,
            // the first output column leftmost.
            const auto value_id = row->vhdl->operands[scalar_overload
                    ? row_columns - 1U
                    : *data_width + output];
            const auto table_symbol = symbol(value_id);
            auto value = runtime::Logic9::x;
            if (bad_input || bad_output != 0) {
                // The whole result of the row is 'X'.
            } else if (table_symbol && *table_symbol == '0') {
                value = runtime::Logic9::zero;
            } else if (table_symbol && *table_symbol == '1') {
                value = runtime::Logic9::one;
            } else if (table_symbol && *table_symbol == 'Z') {
                value = runtime::Logic9::z;
            } else if (!table_symbol || (*table_symbol != 'X'
                           && *table_symbol != '-')) {
                report("FSIM-ELAB-VITAL-009",
                    "a vitaltruthtable output symbol must be X, 0, 1, -, "
                    "B, or Z",
                    operand_span(value_id));
                return std::nullopt;
            }
            outputs[output] = select(row_match, state(value),
                outputs[output], 1U, frontend::ValueDomain::Logic9);
        }
    }
    if (!row_errors.empty()) {
        // Forward table order: a row's error is raised when the search
        // reaches it, that is when no earlier row matched or ended it.
        auto earlier_matched = boolean(false);
        const auto rows = row_matches.size();
        auto next_error = row_errors.size();
        for (std::size_t forward { }; forward < rows && next_error != 0U;
             ++forward) {
            const auto reverse_index = rows - 1U - forward;
            const auto row_match = row_matches[reverse_index];
            if (row_errors[next_error - 1U].reverse_index
                == reverse_index) {
                const auto& error = row_errors[next_error - 1U];
                --next_error;
                const auto none_before = allocate_register(
                    1U, frontend::ValueDomain::Boolean);
                process_.operations.emplace_back(
                    UnaryNot { none_before, earlier_matched });
                const auto selected = allocate_register(
                    1U, frontend::ValueDomain::Boolean);
                process_.operations.emplace_back(Binary {
                    BinaryOperator::bit_and, selected, row_match,
                    none_before });
                const auto holds = allocate_register(
                    1U, frontend::ValueDomain::Boolean);
                process_.operations.emplace_back(
                    UnaryNot { holds, selected });
                process_.operations.emplace_back(Assert { holds,
                    InternedString { std::string {
                        error.input
                            ? "VitalTruthTable: Illegal symbol in the "
                              "input portion of a Truth/State table."
                            : "VitalTruthTable: Illegal symbol in the "
                              "output portion of a Truth/State table." }
                        + error.symbol },
                    AssertionSeverity::error,
                    runtime_source_location(span) });
            }
            earlier_matched = either(earlier_matched, row_match);
        }
    }
    if (result_width == 1U) {
        return outputs.front();
    }
    const auto result = allocate_register(
        result_width, frontend::ValueDomain::Logic9);
    process_.operations.emplace_back(Concatenate { result,
        std::move(outputs), static_cast<std::uint32_t>(result_width) });
    return result;
}

} // namespace fsim::elaboration
