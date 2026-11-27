// SPDX-License-Identifier: Apache-2.0
// The Synopsys STD_LOGIC_MISC functions with no other lowering: strength_map,
// strength_map_z, Drive, Sense, STD_ULOGICtoBIT and the two *toBIT_VECTOR
// conversions, and the gate functions fun_BUF3S, fun_BUF3SL, fun_MUX2x1,
// fun_MAJ23 and fun_WiredX. Each follows the package body
// (third_party/synopsys-ieee/std_logic_misc-body.vhdl, "M:" below) and is
// identified by its native declaration (VhdlNativePackage + VhdlNativeName),
// never by spelling. The tables are the body's constant tables, copied.
#include "lowerer_internal.hpp"
#include "elaborator_internal.hpp"
#include "fsim/support/vhdl_identifier.hpp"

#include <array>
#include <string>
#include <string_view>

namespace fsim::elaboration {
using namespace runtime::simir;

namespace {

// STD_ULOGIC position order: U X 0 1 Z W L H - (the Logic9 order).
constexpr std::string_view kLogicOrder = "UX01ZWLH-";

// tbl_STRN_STD_ULOGIC [input STD_ULOGIC][strength] (M:31-43),
// tbl_STRN_STD_ULOGIC_Z (M:54-66), tbl_BUF3S [strength][enable UX01][input
// UX01] (M:622-667), tbl_BUF3SL (M:676-721), tbl_MUX2x1 [input1][sel][input0]
// (M:730-751), tbl_MAJ23 [input0][input1][input2] (M:764-786) and
// fun_WiredX's resolution_table [input0][input1] (M:798-812), flattened in
// row-major order (generated from the body's text).
constexpr std::string_view kStrnStdUlogic =
    "UUUUUUUUUU"
    "XXXXXWWWWW"
    "00L0ZLLZ0L"
    "1H1Z1HZHH1"
    "XXXXXWWWWW"
    "XXXXXWWWWW"
    "00L0ZLLZ0L"
    "1H1Z1HZHH1"
    "XXXXXWWWWW";
constexpr std::string_view kStrnStdUlogicZ =
    "UUUUUUUUUU"
    "XXXXXWWWWW"
    "00L0ZLLZ0L"
    "1H1Z1HZHH1"
    "ZZZZZZZZZZ"
    "XXXXXWWWWW"
    "00L0ZLLZ0L"
    "1H1Z1HZHH1"
    "XXXXXWWWWW";
constexpr std::string_view kBuf3s =
    "UUUUUXXX"
    "ZZZZUX01"
    "UUUUUXXX"
    "ZZZZUX0H"
    "UUUUUXXX"
    "ZZZZUXL1"
    "UUUZUXXZ"
    "ZZZZUX0Z"
    "UUUUUXXX"
    "ZZZZUXZ1"
    "UUUUUWWW"
    "ZZZZUWLH"
    "UUUUUWWZ"
    "ZZZZUWLZ"
    "UUUUUWWW"
    "ZZZZUWZH"
    "UUUUUWWW"
    "ZZZZUW0H"
    "UUUUUWWW"
    "ZZZZUWL1";
constexpr std::string_view kBuf3sl =
    "UUUUUXXX"
    "UX01ZZZZ"
    "UUUUUXXX"
    "UX0HZZZZ"
    "UUUUUXXX"
    "UXL1ZZZZ"
    "UUUZUXXZ"
    "UX0ZZZZZ"
    "UUUUUXXX"
    "UXZ1ZZZZ"
    "UUUUUWWW"
    "UWLHZZZZ"
    "UUUUUWWZ"
    "UWLZZZZZ"
    "UUUUUWWW"
    "UWZHZZZZ"
    "UUUUUWWW"
    "UW0HZZZZ"
    "UUUUUWWW"
    "UWL1ZZZZ";
constexpr std::string_view kMux2x1 =
    "UUUUUUUU"
    "UX01UUUU"
    "UXUUUXXX"
    "UX01XXXX"
    "UU0UUX0X"
    "UX010000"
    "UUU1UXX1"
    "UX011111";
constexpr std::string_view kMaj23 =
    "UUUUUUUU"
    "UU0UUUU1"
    "UUUUUXXX"
    "UX0XUXX1"
    "UU0UUX0X"
    "0000UX01"
    "UUU1UXX1"
    "UX011111";
constexpr std::string_view kWiredX =
    "UUUUUUUUU"
    "UXXXXXXXX"
    "UX0X0000X"
    "UXX11111X"
    "UX01ZWLHX"
    "UX01WWWWX"
    "UX01LWLWX"
    "UX01HWWHX"
    "UXXXXXXXX";

enum class MiscKind {
    strength_map,
    strength_map_z,
    sense,
    drive,
    to_bit,
    to_bit_vector,
    buf3s,
    buf3sl,
    mux2x1,
    maj23,
    wiredx,
};

std::optional<MiscKind> misc_kind(
    const semantic::VhdlNativeIntrinsic* native)
{
    using Name = semantic::VhdlNativeName;
    if (native == nullptr
        || native->package_id != semantic::VhdlNativePackage::ieee_std_logic_misc
        || native->kind != semantic::VhdlNativeKind::function) {
        return std::nullopt;
    }
    switch (native->name) {
    case Name::strength_map: return MiscKind::strength_map;
    case Name::strength_map_z: return MiscKind::strength_map_z;
    case Name::sense: return MiscKind::sense;
    case Name::drive: return MiscKind::drive;
    case Name::std_ulogictobit: return MiscKind::to_bit;
    case Name::std_logic_vectortobit_vector:
    case Name::std_ulogic_vectortobit_vector: return MiscKind::to_bit_vector;
    case Name::fun_buf3s: return MiscKind::buf3s;
    case Name::fun_buf3sl: return MiscKind::buf3sl;
    case Name::fun_mux2x1: return MiscKind::mux2x1;
    case Name::fun_maj23: return MiscKind::maj23;
    case Name::fun_wiredx: return MiscKind::wiredx;
    default: return std::nullopt;
    }
}

bool misc_vector_kind(const MiscKind kind)
{
    return kind == MiscKind::sense || kind == MiscKind::drive
        || kind == MiscKind::to_bit_vector;
}

// The native declaration a call's declaration denotes, through subprogram
// aliases (IEEE 1076-2019 6.6.3).
const semantic::vhdl::Declaration* misc_callee_declaration(
    const semantic::SpecializedHirUnit& specialization,
    std::optional<semantic::DeclarationId> id)
{
    for (std::size_t steps = 0; id && steps < 16U; ++steps) {
        const auto declaration = specialization.find_declaration(*id);
        if (!declaration || declaration->vhdl == nullptr) {
            return nullptr;
        }
        if (semantic::vhdl_native_of(*declaration->vhdl) != nullptr) {
            return declaration->vhdl;
        }
        const auto& target = declaration->vhdl->alias_target;
        if (!target || !target->selected) {
            return nullptr;
        }
        id = target->selected;
    }
    return nullptr;
}

} // namespace

bool Lowerer::is_hir_vhdl_synopsys_misc_function(
    const semantic::ExpressionId expression_id) const
{
    if (specialized_hir_unit_ == nullptr) {
        return false;
    }
    const auto expression = specialized_hir_unit_->find_expression(
        expression_id);
    return expression && expression->vhdl != nullptr
        && expression->vhdl->kind == semantic::vhdl::ExpressionKind::call
        && expression->vhdl->referenced_name
        && misc_kind(hir_vhdl_native_callee(expression_id)).has_value();
}

std::optional<std::vector<std::optional<semantic::ExpressionId>>>
Lowerer::hir_vhdl_synopsys_misc_actuals(
    const semantic::ExpressionId expression_id) const
{
    if (!is_hir_vhdl_synopsys_misc_function(expression_id)) {
        return std::nullopt;
    }
    const auto expression = specialized_hir_unit_->find_expression(
        expression_id);
    const auto& source = *expression->vhdl;
    const auto* const callee = misc_callee_declaration(
        *specialized_hir_unit_, hir_referenced_declaration(expression_id));
    if (callee == nullptr || !callee->callable) {
        return std::nullopt;
    }
    // The actuals by formal position: the analysis resolved every
    // association (named or positional) to its formal's position in the
    // callee (IEEE 1076-2019 4.2.2.1, 9.3.4; resolved_formals). An
    // association left without a formal gives no actuals (the caller reports
    // the call), not a guess by name.
    const auto& formals = callee->callable->formals;
    if (source.resolved_formals.size() != source.operands.size()) {
        return std::nullopt;
    }
    std::vector<std::optional<semantic::ExpressionId>> actuals(formals.size());
    for (std::size_t index { }; index < source.operands.size(); ++index) {
        const std::size_t position = source.resolved_formals[index];
        if (source.resolved_formals[index] == semantic::vhdl::no_formal
            || position >= actuals.size() || actuals[position]) {
            return std::nullopt;
        }
        actuals[position] = source.operands[index];
    }
    return actuals;
}

std::optional<Lowerer::HirVhdlIntrinsicProfile>
Lowerer::hir_vhdl_synopsys_misc_profile(
    const semantic::ExpressionId expression_id) const
{
    if (!is_hir_vhdl_synopsys_misc_function(expression_id)) {
        return std::nullopt;
    }
    const auto kind = *misc_kind(hir_vhdl_native_callee(expression_id));
    if (kind == MiscKind::to_bit) {
        return HirVhdlIntrinsicProfile {
            1U, frontend::ValueDomain::Bit2, false };
    }
    if (!misc_vector_kind(kind)) {
        return HirVhdlIntrinsicProfile {
            1U, frontend::ValueDomain::Logic9, false };
    }
    // The result has the argument's length (M:98-122, M:135-233, M:256-418).
    const auto actuals = hir_vhdl_synopsys_misc_actuals(expression_id);
    if (!actuals || actuals->empty() || !actuals->front()) {
        return std::nullopt;
    }
    auto width = hir_expression_width(*actuals->front(), hir_process_scope_);
    if (!width && hir_vhdl_null_value(*actuals->front())) {
        width = 0U;
    }
    if (!width) {
        return std::nullopt;
    }
    return HirVhdlIntrinsicProfile { *width,
        kind == MiscKind::to_bit_vector ? frontend::ValueDomain::Bit2
                                        : frontend::ValueDomain::Logic9,
        false };
}

std::optional<semantic::vhdl::SubtypeIndication>
Lowerer::hir_vhdl_synopsys_misc_result_subtype(
    const semantic::ExpressionId expression_id) const
{
    if (!is_hir_vhdl_synopsys_misc_function(expression_id)) {
        return std::nullopt;
    }
    const auto kind = *misc_kind(hir_vhdl_native_callee(expression_id));
    if (!misc_vector_kind(kind)) {
        return std::nullopt;
    }
    const auto profile = hir_vhdl_synopsys_misc_profile(expression_id);
    const auto* const callee = misc_callee_declaration(
        *specialized_hir_unit_, hir_referenced_declaration(expression_id));
    if (!profile || callee == nullptr || !callee->callable
        || !callee->callable->return_type) {
        return std::nullopt;
    }
    // The result is constrained to V'LENGTH-1 downto 0 (the body's result
    // variables and aliases, M:98-233, M:256-418), whatever the argument's
    // bounds and direction.
    auto result = *callee->callable->return_type;
    const bool bit_result = kind == MiscKind::to_bit_vector;
    if (bit_result) {
        result.builtin_type
            = semantic::vhdl::BuiltinTypeIdentity::std_standard_bit_vector;
    } else if (const auto* const type_entry = semantic::vhdl_native_type_of(
                   *specialized_hir_unit_, result.type_mark.target)) {
        result.builtin_type = semantic::vhdl_native_builtin_type(*type_entry);
    }
    result.domain = bit_result ? semantic::vhdl::ValueDomain::bit2
                               : semantic::vhdl::ValueDomain::logic9;
    const auto width = static_cast<std::int64_t>(profile->width);
    result.executable_width = profile->width;
    result.unconstrained = false;
    result.constraints.clear();
    semantic::vhdl::RangeConstraint range;
    range.kind = semantic::vhdl::RangeKind::array_index;
    range.left = width - 1;
    range.right = 0;
    range.descending = true;
    range.null = width == 0;
    range.direction_from_bounds = false;
    const auto expression = specialized_hir_unit_->find_expression(
        expression_id);
    if (expression && expression->vhdl != nullptr) {
        result.type_mark.source = expression->vhdl->source;
        range.source = expression->vhdl->source;
    }
    result.constraints.push_back(std::move(range));
    return result;
}

Lowerer::HirVhdlIntrinsicAttempt Lowerer::lower_hir_vhdl_synopsys_misc_function(
    const semantic::ExpressionId expression_id,
    const std::size_t expected_width)
{
    // The result width is fixed by the profile (the argument's length, or one
    // element): `expected_width` only hints the target's width, and a target
    // of another length is a length error reported by the assignment, so it
    // is not used here.
    (void)expected_width;
    if (!is_hir_vhdl_synopsys_misc_function(expression_id)) {
        return { };
    }
    // An argument whose bounds are known only when it is evaluated is
    // passed to the package's body (hir_vhdl_runtime_shaped_argument).
    if (const auto arguments = hir_vhdl_synopsys_misc_actuals(expression_id);
        arguments
        && std::ranges::any_of(*arguments,
            [&](const std::optional<semantic::ExpressionId> argument) {
                return argument && hir_vhdl_runtime_shaped_argument(*argument);
            })) {
        return { };
    }
    using Name = semantic::VhdlNativeName;
    using Domain = frontend::ValueDomain;
    const auto* const native = hir_vhdl_native_callee(expression_id);
    const auto kind = *misc_kind(native);
    const auto expression = specialized_hir_unit_->find_expression(
        expression_id);
    const auto& source = *expression->vhdl;
    const auto span = hir_source_span(source.source);
    const auto actuals = hir_vhdl_synopsys_misc_actuals(expression_id);
    const auto profile = hir_vhdl_synopsys_misc_profile(expression_id);
    if (!actuals || !profile) {
        report("FSIM-ELAB-VHLOGIC-002",
            "a STD_LOGIC_MISC call has an argument of unknown length or an "
            "association that is not resolved to a formal", span);
        return { true, std::nullopt };
    }
    const auto location = runtime_source_location(span);

    // Each state constant is loaded once per call site.
    std::array<std::optional<RegisterId>, 9U> state_registers { };
    const auto logic_constant = [&](const char state) {
        const auto position = kLogicOrder.find(state);
        if (!state_registers[position]) {
            state_registers[position] = load_constant(
                PackedLogic4::from_logic9_msb_string(std::string(1U, state)),
                Domain::Logic9);
        }
        return *state_registers[position];
    };
    const auto bit_constant = [&](const bool one) {
        return load_constant(unsigned_value(one ? 1U : 0U, 1U), Domain::Bit2);
    };
    const auto boolean_binary = [&](const BinaryOperator operation,
                                    const RegisterId left,
                                    const RegisterId right) {
        const auto destination = allocate_register(1U, Domain::Boolean);
        process_.operations.emplace_back(
            Binary { operation, destination, left, right });
        return destination;
    };
    const auto select = [&](const Domain domain, const RegisterId condition,
                            const RegisterId when_true,
                            const RegisterId when_false) {
        const auto destination = allocate_register(1U, domain);
        process_.operations.emplace_back(ConditionalSelect {
            destination, condition, when_true, when_false });
        return destination;
    };
    const auto is_state = [&](const RegisterId value, const char state) {
        return boolean_binary(
            BinaryOperator::case_equal, value, logic_constant(state));
    };
    const auto element = [&](const RegisterId value, const std::size_t width,
                             const std::size_t bit) {
        if (width == 1U) {
            return value;
        }
        const auto destination = allocate_register(1U, Domain::Logic9);
        process_.operations.emplace_back(Extract {
            destination, value, static_cast<std::uint32_t>(bit), 1U });
        return destination;
    };
    // The actual `index` as a register of `width` elements (0: its own
    // width); an absent actual takes the declared default (M:256-259: BIT '0'
    // and BOOLEAN FALSE). `domain` Unknown accepts the actual's own domain.
    const auto actual = [&](const std::size_t index, const std::size_t width,
                            const Domain domain) -> std::optional<RegisterId> {
        if (index < actuals->size() && (*actuals)[index]) {
            auto wanted = width;
            if (wanted == 0U) {
                wanted = hir_expression_width(
                    *(*actuals)[index], hir_process_scope_).value_or(0U);
            }
            const auto value = lower_hir_expression(*(*actuals)[index], wanted);
            if (value && domain != Domain::Unknown
                && register_domain(*value) != domain) {
                report("FSIM-ELAB-VHLOGIC-002",
                    "a STD_LOGIC_MISC argument has the wrong value domain",
                    span);
                return std::nullopt;
            }
            return value;
        }
        // An absent actual takes the formal's declared default (IEEE
        // 1076-2019 4.2.2.1, 6.5.2); a formal without one cannot be omitted.
        const auto* const callee = misc_callee_declaration(
            *specialized_hir_unit_, hir_referenced_declaration(expression_id));
        const auto formal = callee != nullptr && callee->callable
                && index < callee->callable->formals.size()
            ? specialized_hir_unit_->find_declaration(
                  callee->callable->formals[index])
            : std::nullopt;
        if (!formal || formal->vhdl == nullptr
            || !formal->vhdl->initializer) {
            report("FSIM-ELAB-VHLOGIC-002",
                "a STD_LOGIC_MISC call omits an argument that has no default",
                span);
            return std::nullopt;
        }
        const auto value = lower_hir_expression(
            *formal->vhdl->initializer, width == 0U ? 1U : width);
        if (!value
            || (domain != Domain::Unknown && register_domain(*value) != domain)) {
            report("FSIM-ELAB-VHLOGIC-002",
                "a STD_LOGIC_MISC argument default has the wrong value domain",
                span);
            return std::nullopt;
        }
        return value;
    };
    const auto actual_logic = [&](const std::size_t index) {
        return actual(index, 1U, Domain::Logic9);
    };

    // A table lookup: nested selects over the position of each index.
    struct TableIndex {
        RegisterId value;
        bool logic { };
        std::size_t positions { };
    };
    const auto lookup = [&](const std::string_view table,
                            const std::vector<TableIndex>& indices) {
        std::vector<std::vector<RegisterId>> matches;
        for (const auto& index : indices) {
            std::vector<RegisterId> equal;
            for (std::size_t position { }; position + 1U < index.positions;
                 ++position) {
                equal.push_back(index.logic
                        ? is_state(index.value, kLogicOrder[position])
                        : boolean_binary(BinaryOperator::case_equal,
                              index.value,
                              load_integer(static_cast<std::int64_t>(position),
                                  register_width(index.value),
                                  register_domain(index.value))));
            }
            matches.push_back(std::move(equal));
        }
        const auto leaf = [&](const std::size_t offset) {
            return logic_constant(table[offset]);
        };
        const auto build = [&](const auto& self, const std::size_t level,
                               const std::size_t offset) -> RegisterId {
            if (level == indices.size()) {
                return leaf(offset);
            }
            std::size_t stride = 1U;
            for (auto next = level + 1U; next < indices.size(); ++next) {
                stride *= indices[next].positions;
            }
            const auto count = indices[level].positions;
            auto result
                = self(self, level + 1U, offset + (count - 1U) * stride);
            for (auto position = count - 1U; position-- > 0U;) {
                result = select(Domain::Logic9, matches[level][position],
                    self(self, level + 1U, offset + position * stride), result);
            }
            return result;
        };
        return build(build, 0U, 0U);
    };
    const auto strength_index = [&](const std::size_t index)
        -> std::optional<TableIndex> {
        const auto value = actual(index, 0U, Domain::Unknown);
        if (!value) {
            return std::nullopt;
        }
        return TableIndex { *value, false, 10U };
    };
    const auto logic_index = [&](const std::size_t index,
                                 const std::size_t positions)
        -> std::optional<TableIndex> {
        const auto value = actual_logic(index);
        if (!value) {
            return std::nullopt;
        }
        if (positions < 9U) {
            // The subtype UX01 (positions 4): any other STD_ULOGIC value
            // violates the parameter's subtype, a run-time error (IEEE
            // 1076-2019 4.2.2.1, 5.3.2.2), never the table's last entry.
            auto inside = is_state(*value, kLogicOrder[0]);
            for (std::size_t position = 1U; position < positions; ++position) {
                inside = boolean_binary(BinaryOperator::bit_or, inside,
                    is_state(*value, kLogicOrder[position]));
            }
            process_.operations.emplace_back(Assert { inside,
                InternedString { "a STD_LOGIC_MISC argument of subtype UX01 "
                                 "is not 'U', 'X', '0' or '1'" },
                AssertionSeverity::failure, location });
        }
        return TableIndex { *value, true, positions };
    };
    const auto null_result = [&](const Domain domain) {
        return domain == Domain::Logic9
            ? load_constant(PackedLogic4::from_logic9_msb_string(""), domain)
            : load_constant(PackedLogic4(0U, Logic4::zero), domain);
    };
    const auto assemble = [&](std::vector<RegisterId> bits, const Domain domain)
        -> RegisterId {
        const auto width = bits.size();
        if (width == 1U) {
            return bits.front();
        }
        const auto destination = allocate_register(width, domain);
        process_.operations.emplace_back(Concatenate {
            destination, std::move(bits), static_cast<std::uint32_t>(width) });
        return destination;
    };

    switch (kind) {
    case MiscKind::strength_map:
    case MiscKind::strength_map_z: {
        // strength_map = tbl_STRN_STD_ULOGIC(input, strn) (M:76-80);
        // strength_map_z uses tbl_STRN_STD_ULOGIC_Z (M:83-87).
        const auto input = logic_index(0U, 9U);
        const auto strength = input ? strength_index(1U) : std::nullopt;
        if (!input || !strength) {
            return { true, std::nullopt };
        }
        return { true, lookup(kind == MiscKind::strength_map
                                  ? kStrnStdUlogic
                                  : kStrnStdUlogicZ,
                           { *input, *strength }) };
    }
    case MiscKind::buf3s:
    case MiscKind::buf3sl: {
        // tbl_BUF3S(Strn, Enable, Input) (M:622-667), tbl_BUF3SL (M:676-721).
        const auto input = logic_index(0U, 4U);
        const auto enable = input ? logic_index(1U, 4U) : std::nullopt;
        const auto strength = enable ? strength_index(2U) : std::nullopt;
        if (!input || !enable || !strength) {
            return { true, std::nullopt };
        }
        return { true, lookup(kind == MiscKind::buf3s ? kBuf3s : kBuf3sl,
                           { *strength, *enable, *input }) };
    }
    case MiscKind::mux2x1: {
        // tbl_MUX2x1(Input1, Sel, Input0) (M:730-751).
        const auto input0 = logic_index(0U, 4U);
        const auto input1 = input0 ? logic_index(1U, 4U) : std::nullopt;
        const auto sel = input1 ? logic_index(2U, 4U) : std::nullopt;
        if (!input0 || !input1 || !sel) {
            return { true, std::nullopt };
        }
        return { true, lookup(kMux2x1, { *input1, *sel, *input0 }) };
    }
    case MiscKind::maj23: {
        // tbl_MAJ23(Input0, Input1, Input2) (M:764-786).
        const auto input0 = logic_index(0U, 4U);
        const auto input1 = input0 ? logic_index(1U, 4U) : std::nullopt;
        const auto input2 = input1 ? logic_index(2U, 4U) : std::nullopt;
        if (!input0 || !input1 || !input2) {
            return { true, std::nullopt };
        }
        return { true, lookup(kMaj23, { *input0, *input1, *input2 }) };
    }
    case MiscKind::wiredx: {
        // resolution_table(Input0, Input1) (M:798-812).
        const auto input0 = logic_index(0U, 9U);
        const auto input1 = input0 ? logic_index(1U, 9U) : std::nullopt;
        if (!input0 || !input1) {
            return { true, std::nullopt };
        }
        return { true, lookup(kWiredX, { *input0, *input1 }) };
    }
    case MiscKind::drive: {
        // Drive: the elements, positionally, as the other vector type
        // (M:98-122).
        if (profile->width == 0U) {
            return { true, null_result(Domain::Logic9) };
        }
        return { true, actual(0U, profile->width, Domain::Logic9) };
    }
    case MiscKind::sense: {
        // Sense: Z -> vZ, U -> vU, '-' -> vDC, any other value unchanged,
        // for a scalar (M:135-148) and every vector form (M:152-233).
        if (profile->width == 0U) {
            return { true, null_result(Domain::Logic9) };
        }
        const auto value = actual(0U, profile->width, Domain::Logic9);
        const auto v_z = value ? actual_logic(1U) : std::nullopt;
        const auto v_u = v_z ? actual_logic(2U) : std::nullopt;
        const auto v_dc = v_u ? actual_logic(3U) : std::nullopt;
        if (!value || !v_z || !v_u || !v_dc) {
            return { true, std::nullopt };
        }
        std::vector<RegisterId> bits(profile->width);
        for (std::size_t bit { }; bit < profile->width; ++bit) {
            const auto item = element(*value, profile->width, bit);
            bits[profile->width - bit - 1U] = select(Domain::Logic9,
                is_state(item, 'Z'), *v_z,
                select(Domain::Logic9, is_state(item, 'U'), *v_u,
                    select(Domain::Logic9, is_state(item, '-'), *v_dc, item)));
        }
        return { true, assemble(std::move(bits), Domain::Logic9) };
    }
    case MiscKind::to_bit:
    case MiscKind::to_bit_vector: {
        // STD_ULOGICtoBIT (M:442-506), STD_LOGIC_VECTORtoBIT_VECTOR
        // (M:256-325) and STD_ULOGIC_VECTORtoBIT_VECTOR (M:349-418): 0/L -> 0,
        // 1/H -> 1; X and W -> vX if Xflag, Z -> vZ if Zflag, U -> vU if
        // Uflag, '-' -> vDC if DCflag, else '0' with a WARNING
        // "<function>: <value> --> 0" (per element, leftmost first).
        const std::string_view designator
            = native->name == Name::std_ulogictobit ? "STD_ULOGICtoBIT"
            : native->name == Name::std_logic_vectortobit_vector
            ? "STD_LOGIC_VECTORtoBIT_VECTOR"
            : "STD_ULOGIC_VECTORtoBIT_VECTOR";
        const auto width = profile->width;
        if (width == 0U) {
            return { true, null_result(Domain::Bit2) };
        }
        const auto value = actual(0U, width, Domain::Logic9);
        // vX, vZ, vU, vDC (positions 1-4), Xflag, Zflag, Uflag, DCflag
        // (positions 5-8).
        std::array<std::optional<RegisterId>, 4U> replacements { };
        std::array<std::optional<RegisterId>, 4U> flags { };
        bool ok = value.has_value();
        for (std::size_t slot { }; ok && slot < 4U; ++slot) {
            replacements[slot] = actual(1U + slot, 1U, Domain::Bit2);
            flags[slot] = actual(5U + slot, 1U, Domain::Boolean);
            ok = replacements[slot] && flags[slot];
        }
        if (!ok) {
            return { true, std::nullopt };
        }
        // Per call site: the zero and one constants, the replacement each
        // metavalue class yields (its replacement when the flag is TRUE, else
        // '0', M:271-319) and each state constant are computed once. Per
        // element: seven state tests, two joins, five selects and the five
        // body warnings (one per class, since each names its value).
        const auto zero = bit_constant(false);
        const auto one = bit_constant(true);
        std::array<RegisterId, 4U> effective { };
        for (std::size_t slot { }; slot < 4U; ++slot) {
            effective[slot] = select(
                Domain::Bit2, *flags[slot], *replacements[slot], zero);
        }
        struct Warning {
            char state;
            std::size_t slot;
        };
        constexpr std::array<Warning, 5U> warnings { { { 'X', 0U },
            { 'W', 0U }, { 'Z', 1U }, { 'U', 2U }, { '-', 3U } } };
        std::vector<RegisterId> bits(width);
        for (auto bit = width; bit-- > 0U;) {
            const auto item = element(*value, width, bit);
            std::array<RegisterId, 5U> here { };
            for (std::size_t index { }; index < warnings.size(); ++index) {
                here[index] = is_state(item, warnings[index].state);
            }
            const auto is_one = boolean_binary(BinaryOperator::bit_or,
                is_state(item, '1'), is_state(item, 'H'));
            const auto x_or_w = boolean_binary(
                BinaryOperator::bit_or, here[0], here[1]);
            // 0 and L give '0'; the metavalue classes give their effective
            // replacement; every other value is covered by the cases above.
            auto result = select(Domain::Bit2, here[4], effective[3], zero);
            result = select(Domain::Bit2, here[3], effective[2], result);
            result = select(Domain::Bit2, here[2], effective[1], result);
            result = select(Domain::Bit2, x_or_w, effective[0], result);
            bits[width - bit - 1U] = select(Domain::Bit2, is_one, one, result);
            for (std::size_t index { }; index < warnings.size(); ++index) {
                // assert FALSE ... severity WARNING when the class is met and
                // its flag is FALSE: passes = (class implies flag).
                const auto passes = boolean_binary(
                    BinaryOperator::less_equal_unsigned, here[index],
                    *flags[warnings[index].slot]);
                std::string message { designator };
                message += ": ";
                message += warnings[index].state;
                message += " --> 0";
                process_.operations.emplace_back(Assert {
                    passes, InternedString { std::move(message) },
                    AssertionSeverity::warning, location });
            }
        }
        return { true, assemble(std::move(bits), Domain::Bit2) };
    }
    }
    return { true, std::nullopt };
}

} // namespace fsim::elaboration
