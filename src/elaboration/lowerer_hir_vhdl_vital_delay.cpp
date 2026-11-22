// SPDX-License-Identifier: Apache-2.0
#include "lowerer_internal.hpp"
#include "lowerer_vhdl_vital_names.hpp"

#include <algorithm>
#include <cctype>
#include <functional>

namespace fsim::elaboration {
using namespace runtime::simir;
using namespace vital_detail;

namespace {

bool is_vital_delay_name(const semantic::VhdlNativeName name)
{
    using Name = semantic::VhdlNativeName;
    return name == Name::vitalsignaldelay || name == Name::vitalwiredelay
        || name == Name::vitalpathdelay || name == Name::vitalpathdelay01
        || name == Name::vitalpathdelay01z;
}

// The concurrent logic-primitive procedures of VITAL_Primitives (IEEE
// 1076.4-2000 13.4), recognised by native identity.
struct VitalPrimitiveProcedure {
    enum class Form : std::uint8_t {
        gate, buffer, inverter, ident, three_state, mux, decoder, resolve
    };
    Form form { Form::gate };
    // One of the vital_primitive_* codes (0 for VitalResolve).
    std::uint8_t function { };
    // 2..4 for the scalar gates, 0 for the vector (Data) forms.
    std::size_t inputs { };
    // The exact Data width of VitalMUX4/8 and VitalDECODER2/4/8, else 0.
    std::size_t fixed_data { };
    bool mux2 { };
};

std::optional<VitalPrimitiveProcedure> vital_primitive_procedure(
    const semantic::VhdlNativeName name)
{
    using Form = VitalPrimitiveProcedure::Form;
    using Name = semantic::VhdlNativeName;
    const auto gate = [](const std::uint8_t function,
                          const std::size_t inputs) {
        return VitalPrimitiveProcedure { Form::gate, function, inputs, 0U,
            false };
    };
    switch (name) {
    case Name::vitaland: return gate(vital_primitive_and, 0U);
    case Name::vitaland2: return gate(vital_primitive_and, 2U);
    case Name::vitaland3: return gate(vital_primitive_and, 3U);
    case Name::vitaland4: return gate(vital_primitive_and, 4U);
    case Name::vitalor: return gate(vital_primitive_or, 0U);
    case Name::vitalor2: return gate(vital_primitive_or, 2U);
    case Name::vitalor3: return gate(vital_primitive_or, 3U);
    case Name::vitalor4: return gate(vital_primitive_or, 4U);
    case Name::vitalxor: return gate(vital_primitive_xor, 0U);
    case Name::vitalxor2: return gate(vital_primitive_xor, 2U);
    case Name::vitalxor3: return gate(vital_primitive_xor, 3U);
    case Name::vitalxor4: return gate(vital_primitive_xor, 4U);
    case Name::vitalnand: return gate(vital_primitive_nand, 0U);
    case Name::vitalnand2: return gate(vital_primitive_nand, 2U);
    case Name::vitalnand3: return gate(vital_primitive_nand, 3U);
    case Name::vitalnand4: return gate(vital_primitive_nand, 4U);
    case Name::vitalnor: return gate(vital_primitive_nor, 0U);
    case Name::vitalnor2: return gate(vital_primitive_nor, 2U);
    case Name::vitalnor3: return gate(vital_primitive_nor, 3U);
    case Name::vitalnor4: return gate(vital_primitive_nor, 4U);
    case Name::vitalxnor: return gate(vital_primitive_xnor, 0U);
    case Name::vitalxnor2: return gate(vital_primitive_xnor, 2U);
    case Name::vitalxnor3: return gate(vital_primitive_xnor, 3U);
    case Name::vitalxnor4: return gate(vital_primitive_xnor, 4U);
    case Name::vitalbuf:
        return VitalPrimitiveProcedure { Form::buffer, vital_primitive_buf,
            1U, 0U, false };
    case Name::vitalinv:
        return VitalPrimitiveProcedure { Form::inverter, vital_primitive_inv,
            1U, 0U, false };
    case Name::vitalident:
        return VitalPrimitiveProcedure { Form::ident, vital_primitive_ident,
            1U, 0U, false };
    case Name::vitalbufif0:
        return VitalPrimitiveProcedure { Form::three_state,
            vital_primitive_bufif0, 2U, 0U, false };
    case Name::vitalbufif1:
        return VitalPrimitiveProcedure { Form::three_state,
            vital_primitive_bufif1, 2U, 0U, false };
    case Name::vitalinvif0:
        return VitalPrimitiveProcedure { Form::three_state,
            vital_primitive_invif0, 2U, 0U, false };
    case Name::vitalinvif1:
        return VitalPrimitiveProcedure { Form::three_state,
            vital_primitive_invif1, 2U, 0U, false };
    case Name::vitalmux2:
        return VitalPrimitiveProcedure { Form::mux, vital_primitive_mux, 3U,
            2U, true };
    case Name::vitalmux4:
        return VitalPrimitiveProcedure { Form::mux, vital_primitive_mux, 0U,
            4U, false };
    case Name::vitalmux8:
        return VitalPrimitiveProcedure { Form::mux, vital_primitive_mux, 0U,
            8U, false };
    case Name::vitalmux:
        return VitalPrimitiveProcedure { Form::mux, vital_primitive_mux, 0U,
            0U, false };
    case Name::vitaldecoder2:
        return VitalPrimitiveProcedure { Form::decoder,
            vital_primitive_decoder, 1U, 1U, false };
    case Name::vitaldecoder4:
        return VitalPrimitiveProcedure { Form::decoder,
            vital_primitive_decoder, 0U, 2U, false };
    case Name::vitaldecoder8:
        return VitalPrimitiveProcedure { Form::decoder,
            vital_primitive_decoder, 0U, 3U, false };
    case Name::vitaldecoder:
        return VitalPrimitiveProcedure { Form::decoder,
            vital_primitive_decoder, 0U, 0U, false };
    case Name::vitalresolve:
        return VitalPrimitiveProcedure { Form::resolve, 0U, 0U, 0U, false };
    default:
        return std::nullopt;
    }
}

std::optional<VitalGlitchMode> vital_glitch_mode(
    const semantic::vhdl::Expression& expression)
{
    const auto literal = vital_literal_name(expression);
    if (!literal) {
        return std::nullopt;
    }
    const auto name = *literal;
    if (equal_ignoring_ascii_case(name, "onevent")) {
        return VitalGlitchMode::on_event;
    }
    if (equal_ignoring_ascii_case(name, "ondetect")) {
        return VitalGlitchMode::on_detect;
    }
    if (equal_ignoring_ascii_case(name, "vitalinertial")) {
        return VitalGlitchMode::inertial;
    }
    if (equal_ignoring_ascii_case(name, "vitaltransport")) {
        return VitalGlitchMode::transport;
    }
    return std::nullopt;
}

} // namespace

bool Lowerer::is_hir_vhdl_vital_delay_call(
    const semantic::StatementId statement_id) const
{
    if (specialized_hir_unit_ == nullptr) {
        return false;
    }
    const auto statement = specialized_hir_unit_->find_statement(
        statement_id);
    if (!statement || statement->vhdl == nullptr
        || statement->vhdl->kind
            != semantic::vhdl::StatementKind::procedure_call) {
        return false;
    }
    const auto* const native = hir_vhdl_vital_native(statement_id);
    if (native != nullptr
        && native->package_id
            == semantic::VhdlNativePackage::ieee_vital_primitives) {
        return vital_primitive_procedure(native->name).has_value();
    }
    return native != nullptr
        && native->package_id == semantic::VhdlNativePackage::ieee_vital_timing
        && is_vital_delay_name(native->name);
}

bool Lowerer::lower_hir_vhdl_vital_delay_call(
    const semantic::StatementId statement_id)
{
    if (!is_hir_vhdl_vital_delay_call(statement_id)) {
        return false;
    }
    const auto statement = specialized_hir_unit_->find_statement(
        statement_id);
    if (!statement || statement->vhdl == nullptr) {
        return false;
    }
    const auto* const native = hir_vhdl_vital_native(statement_id);
    if (native == nullptr) {
        return false;
    }
    if (native->package_id
        == semantic::VhdlNativePackage::ieee_vital_primitives) {
        return lower_hir_vhdl_vital_primitive_call(statement_id);
    }
    const auto& source = *statement->vhdl;
    const auto statement_span = hir_source_span(source.source);
    const auto native_name = native->name;
    const auto name = semantic::vhdl_native_designator(*native);
    const bool signal_delay
        = native_name == semantic::VhdlNativeName::vitalsignaldelay;
    const bool wire_delay
        = native_name == semantic::VhdlNativeName::vitalwiredelay;
    const bool path_single
        = native_name == semantic::VhdlNativeName::vitalpathdelay;
    const bool path_01
        = native_name == semantic::VhdlNativeName::vitalpathdelay01;
    const bool path_01z
        = native_name == semantic::VhdlNativeName::vitalpathdelay01z;
    const bool path_delay = path_single || path_01 || path_01z;

    bool valid = true;
    const auto actuals = collect_hir_vital_actuals(source.procedure_arguments,
        "FSIM-ELAB-VITAL-017", "VITAL delay", valid);
    const auto formals = path_delay
        ? std::vector<std::string_view> {
              "outsignal", "glitchdata", "outsignalname", "outtemp",
              "paths", "defaultdelay", "mode", "xon", "msgon",
              "msgseverity", "outputmap", "negpreempton",
              "ignoredefaultdelay", "rejectfastpath" }
        : signal_delay
        ? std::vector<std::string_view> { "outsig", "insig", "dly" }
        : std::vector<std::string_view> { "outsig", "insig", "twire" };
    const auto maximum_position = path_single ? 12U : path_01 ? 13U : 14U;
    if (actuals.positional.size() > (path_delay ? maximum_position : 3U)) {
        report(
            "FSIM-ELAB-VITAL-017",
            std::string { name } + " has too many positional actuals",
            statement_span);
        valid = false;
    }
    for (const auto& [formal, expression_id] : actuals.named) {
        if (std::ranges::find(formals, std::string_view { formal })
                == formals.end()
            || (!path_01z && formal == "outputmap")
            || (path_single && formal == "rejectfastpath")) {
            report(
                "FSIM-ELAB-VITAL-017",
                std::string { name } + " has no formal parameter '"
                    + formal + "'",
                hir_expression_span(expression_id, statement_span));
            valid = false;
        }
    }
    const auto static_bool = [&](const std::string_view formal,
                                 const std::size_t position,
                                 const bool fallback) {
        return hir_vital_static_bool(actuals.find(formal, position), formal,
            fallback, "FSIM-ELAB-VITAL-018", "VITAL delay", valid);
    };
    const auto static_string = [&](const std::string_view formal,
                                   const std::size_t position,
                                   const std::string_view fallback) {
        return hir_vital_static_string(actuals.find(formal, position),
            formal, fallback, "FSIM-ELAB-VITAL-018", "VITAL delay", valid);
    };
    // `element` receives the element offset when the actual is a constant
    // index of a bus signal, one expansion of a generate over the bus.
    const auto signal = [&](const std::string_view formal,
                            const std::size_t position,
                            std::optional<std::uint32_t>* const element
                            = nullptr)
        -> std::optional<SignalId> {
        const auto expression = actuals.find(formal, position);
        auto binding = expression
            ? hir_direct_signal_binding(*expression)
            : std::nullopt;
        if (!binding && expression) {
            const auto declaration = hir_target_declaration(*expression);
            binding = declaration
                ? hir_runtime_binding(
                      *declaration, hir_process_scope_, false)
                : std::nullopt;
        }
        if (!binding && expression) {
            const auto source_expression
                = specialized_hir_unit_->find_expression(*expression);
            if (source_expression && source_expression->vhdl != nullptr
                && source_expression->vhdl->kind
                    == semantic::vhdl::ExpressionKind::name) {
                // VITAL procedures are compiler intrinsics rather than HIR
                // callables, so their formals do not create a callable
                // binding frame. Retain the lexical signal-name fallback
                // used by precompiled VITAL models when the reference ID is
                // absent from an intrinsic actual.
                const auto found = signals_.find(
                    source_expression->vhdl->text);
                if (found != signals_.end()
                    && found->second < design_.signal_info_.size()) {
                    const auto& info = design_.signal_info_[found->second];
                    HirRuntimeBinding direct;
                    direct.kind = HirRuntimeBindingKind::signal;
                    direct.name = info.name;
                    direct.width = info.width;
                    direct.domain = info.source_domain;
                    direct.signed_value = info.is_signed;
                    direct.integer_range = info.integer_range;
                    direct.signal = found->second;
                    binding = std::move(direct);
                }
            }
        }
        if (!binding || !binding->signal) {
            report("FSIM-ELAB-VITAL-019",
                "VITAL delay formal '" + std::string { formal }
                    + "' is not a visible signal",
                expression ? hir_expression_span(*expression, statement_span)
                           : statement_span);
            valid = false;
            return std::nullopt;
        }
        // The port of a VHDL instance that a SystemVerilog net drives or
        // reads is stored in the four-state domain; its VHDL type is still
        // standard logic, and the runtime converts the value at the signal.
        const auto declared_type = binding->domain
                == frontend::ValueDomain::Logic4
            ? hir_vhdl_expression_subtype(*expression)
            : std::nullopt;
        const bool four_state_storage = declared_type
            && vital_standard_logic_type(
                hir_vhdl_vital_type_native(*declared_type));
        bool selected_element { };
        if (element != nullptr && binding->width > 1U && expression
            && binding->domain == frontend::ValueDomain::Logic9
            && !binding->signal_selection) {
            const auto view = specialized_hir_unit_->find_expression(
                *expression);
            if (view && view->vhdl != nullptr
                && view->vhdl->kind
                    == semantic::vhdl::ExpressionKind::index) {
                const auto selection = hir_root_constant_selection(
                    *expression, hir_process_scope_);
                if (selection && selection->width == 1U
                    && selection->offset < binding->width) {
                    *element = static_cast<std::uint32_t>(selection->offset);
                    selected_element = true;
                }
            }
        }
        if ((binding->width != 1U && !selected_element)
            || (binding->domain != frontend::ValueDomain::Logic9
                && !four_state_storage)) {
            report(
                "FSIM-ELAB-VITAL-019",
                "VITAL delay formal '" + std::string { formal }
                    + "' requires a scalar standard-logic signal",
                hir_expression_span(*expression, statement_span));
            valid = false;
            return std::nullopt;
        }
        return binding->signal;
    };
    const auto zero_register = [&] {
        const auto result = load_constant(
            unsigned_value(0U, 64U), frontend::ValueDomain::Integer);
        return result;
    };
    const auto contains_negative = [&](const auto& self,
                                       const semantic::ExpressionId id)
        -> bool {
        const auto expression = specialized_hir_unit_->find_expression(id);
        if (!expression || expression->vhdl == nullptr) {
            return false;
        }
        const auto& value = *expression->vhdl;
        if (value.kind == semantic::vhdl::ExpressionKind::unary
            && value.text == "-") {
            return true;
        }
        if (value.kind == semantic::vhdl::ExpressionKind::aggregate
            && std::ranges::any_of(value.operands,
                [&](const semantic::ExpressionId element) {
                    return self(self, element);
                })) {
            return true;
        }
        const auto evaluated = hir_constant_integer(id);
        return evaluated && *evaluated < 0;
    };
    const auto delay_set = [&](const std::optional<semantic::ExpressionId>
                                   expression,
                               const std::size_t count,
                               const std::string_view formal)
        -> std::optional<std::array<RegisterId, 6>> {
        std::array<RegisterId, 6> result { };
        const auto zero = zero_register();
        result.fill(zero);
        if (!expression) {
            return result;
        }
        if (contains_negative(contains_negative, *expression)) {
            report(
                "FSIM-ELAB-VITAL-020",
                "VITAL delay formal '" + std::string { formal }
                    + "' requires nonnegative delay values",
                hir_expression_span(*expression, statement_span));
            valid = false;
            return std::nullopt;
        }
        const auto delay_expression = specialized_hir_unit_->find_expression(
            *expression);
        if (delay_expression && delay_expression->vhdl != nullptr
            && delay_expression->vhdl->kind
                == semantic::vhdl::ExpressionKind::aggregate) {
            if (delay_expression->vhdl->operands.size() != count
                || delay_expression->vhdl->associations.size() != count
                || std::ranges::any_of(
                    delay_expression->vhdl->associations,
                    [](const semantic::vhdl::AggregateAssociation& item) {
                        return !item.choices.empty();
                    })) {
                report(
                    "FSIM-ELAB-VITAL-020",
                    "VITAL delay formal '" + std::string { formal }
                        + "' requires exactly " + std::to_string(count)
                        + " positional delay values",
                    hir_expression_span(*expression, statement_span));
                valid = false;
                return std::nullopt;
            }
            for (std::size_t index { }; index < count; ++index) {
                const auto element = lower_hir_expression(
                    delay_expression->vhdl->operands[index], 64U);
                if (!element) {
                    report("FSIM-ELAB-VITAL-020",
                        "VITAL delay formal '" + std::string { formal }
                            + "' contains an incompatible delay value",
                        hir_expression_span(
                            delay_expression->vhdl->operands[index],
                            statement_span));
                    valid = false;
                    return std::nullopt;
                }
                result[index] = register_width(*element) == 64U
                    ? *element
                    : resize_register(*element, 64U, false);
            }
            return result;
        }
        std::optional<RegisterId> value;
        value = lower_hir_expression(*expression, count * 64U);
        if (!value) {
            report(
                "FSIM-ELAB-VITAL-020",
                "VITAL delay formal '" + std::string { formal }
                    + "' requires a compatible nonnegative delay value",
                hir_expression_span(*expression, statement_span));
            valid = false;
            return std::nullopt;
        }
        for (std::size_t index { }; index < count; ++index) {
            result[index] = allocate_register(
                64U, frontend::ValueDomain::Integer);
            process_.operations.emplace_back(Extract {
                result[index], *value,
                static_cast<std::uint32_t>(
                    (count - 1U - index) * 64U),
                64U });
        }
        return result;
    };

    VitalDelay operation;
    operation.source_location = runtime_source_location(statement_span);
    operation.severity = AssertionSeverity::warning;
    if (signal_delay || wire_delay) {
        operation.kind = signal_delay
            ? VitalDelayKind::signal
            : VitalDelayKind::wire;
        std::optional<std::uint32_t> output_element;
        std::optional<std::uint32_t> input_element;
        const auto output = signal("outsig", 0U, &output_element);
        const auto input = signal("insig", 1U, &input_element);
        if (output_element.has_value() != input_element.has_value()) {
            report("FSIM-ELAB-VITAL-019",
                std::string { name } + " requires both signals to be "
                    "scalar or both to be an element of a bus",
                statement_span);
            valid = false;
        }
        const auto delay_expression = actuals.find(
            signal_delay ? "dly" : "twire", 2U);
        if (!delay_expression) {
            report(
                "FSIM-ELAB-VITAL-017",
                std::string { name } + " requires its delay actual",
                statement_span);
            return true;
        }
        std::size_t count = 1U;
        if (wire_delay) {
            const auto expression = specialized_hir_unit_->find_expression(
                *delay_expression);
            const auto width = hir_expression_width(
                *delay_expression, hir_process_scope_);
            if (width && (*width == 128U || *width == 384U)) {
                count = *width / 64U;
            } else if (expression && expression->vhdl != nullptr
                && expression->vhdl->kind
                    == semantic::vhdl::ExpressionKind::aggregate) {
                count = expression->vhdl->operands.size();
            }
            if (count != 1U && count != 2U && count != 6U) {
                report(
                    "FSIM-ELAB-VITAL-020",
                    "VitalWireDelay requires scalar, 01, or 01Z delay type",
                    hir_expression_span(*delay_expression, statement_span));
                return true;
            }
        }
        if (wire_delay) {
            // The generic that the delay actual names: the multiple source
            // mode of the SDF annotation gives its call one location for
            // each source of the input (IEEE 1076.4-2000 5.2.7.1.5, 6.4.1).
            // An element of a vector generic (`tipd_A(i)`) names it by the
            // prefix of the index and keeps the index.
            auto named = specialized_hir_unit_->find_expression(
                *delay_expression);
            if (named && named->vhdl != nullptr && output_element
                && named->vhdl->kind
                    == semantic::vhdl::ExpressionKind::index
                && named->vhdl->operands.size() == 2U) {
                const auto wire_index = hir_constant_integer(
                    named->vhdl->operands.back());
                named = specialized_hir_unit_->find_expression(
                    named->vhdl->operands.front());
                if (wire_index) {
                    operation.wire.edit().wire_index = wire_index;
                } else {
                    named.reset();
                }
            }
            if (named && named->vhdl != nullptr
                && named->vhdl->kind
                    == semantic::vhdl::ExpressionKind::name) {
                auto& generic = operation.wire.edit().wire_generic;
                generic = std::string { named->vhdl->text };
                std::ranges::transform(generic,
                    generic.begin(), [](const char c) {
                        return static_cast<char>(std::tolower(
                            static_cast<unsigned char>(c)));
                    });
            }
        }
        operation.shape = count == 1U
            ? VitalDelayShape::single
            : count == 2U ? VitalDelayShape::delay01
                          : VitalDelayShape::delay01z;
        if (operation.shape == VitalDelayShape::delay01z) {
            operation.output_map = allocate_register(
                9U, frontend::ValueDomain::Logic9);
            process_.operations.emplace_back(LoadConstant {
                operation.output_map,
                runtime::PackedLogic4::from_logic9_msb_string(
                    "UX01ZWLH-") });
        }
        const auto delays = delay_set(
            delay_expression, count, signal_delay ? "dly" : "twire");
        if (output) {
            operation.output = *output;
        }
        if (input) {
            // A concurrent procedure call waits on its signal actuals
            // (IEEE 1076-2008 11.4), so the process wakes on the input.
            if (!input_element) {
                record_implicit_signal_dependency(*input);
            }
            operation.source = allocate_register(
                1U, frontend::ValueDomain::Logic9);
            if (input_element) {
                // One element of the bus: the process wakes only on a change
                // of that element, and the call reads it from the bus.
                record_implicit_signal_dependency(*input, *input_element, 1U);
                const auto bus = allocate_register(
                    design_.signal_info_[*input].width,
                    frontend::ValueDomain::Logic9);
                process_.operations.emplace_back(ReadSignal { bus, *input });
                process_.operations.emplace_back(
                    Extract { operation.source, bus, *input_element, 1U });
                operation.wire.edit().input_offset = input_element;
                operation.wire.edit().output_offset = output_element;
            } else {
                process_.operations.emplace_back(
                    ReadSignal { operation.source, *input });
            }
        }
        if (delays) {
            operation.default_delays = *delays;
        }
        operation.mode = VitalGlitchMode::transport;
        if (valid && output && input && delays) {
            process_.operations.emplace_back(std::move(operation));
        }
        return true;
    }

    operation.kind = VitalDelayKind::path;
    const auto delay_count = path_single ? 1U : path_01 ? 2U : 6U;
    operation.shape = path_single
        ? VitalDelayShape::single
        : path_01 ? VitalDelayShape::delay01
                  : VitalDelayShape::delay01z;
    const auto output = signal("outsignal", 0U);
    const auto out_temp = actuals.find("outtemp", 3U);
    if (!out_temp) {
        report(
            "FSIM-ELAB-VITAL-017",
            std::string { name } + " requires OutTemp",
            statement_span);
        valid = false;
    } else {
        const auto lowered = lower_hir_expression(*out_temp, 1U);
        if (!lowered
            || register_domain(*lowered)
                != frontend::ValueDomain::Logic9) {
            report(
                "FSIM-ELAB-VITAL-019",
                "VITAL path OutTemp requires a scalar standard-logic value",
                hir_expression_span(*out_temp, statement_span));
            valid = false;
        } else {
            operation.source = *lowered;
        }
    }
    const auto glitch = actuals.find("glitchdata", 1U);
    const auto glitch_declaration = glitch
        ? hir_target_declaration(*glitch)
        : std::nullopt;
    const auto glitch_binding = glitch_declaration
        ? hir_runtime_binding(
              *glitch_declaration, hir_process_scope_, true)
        : std::nullopt;
    const auto glitch_subtype = glitch
        ? hir_vhdl_expression_subtype(*glitch)
        : std::nullopt;
    if (!glitch || !glitch_binding || !glitch_binding->local
        || !glitch_subtype
        || hir_vhdl_vital_type_native(*glitch_subtype) == nullptr
        || hir_vhdl_vital_type_native(*glitch_subtype)->package_id
            != semantic::VhdlNativePackage::ieee_vital_timing
        || hir_vhdl_vital_type_native(*glitch_subtype)->name
            != semantic::VhdlNativeName::vitalglitchdatatype) {
        report("FSIM-ELAB-VITAL-019",
            "VITAL path GlitchData requires a writable "
            "VitalGlitchDataType variable",
            glitch ? hir_expression_span(*glitch, statement_span)
                   : statement_span);
        valid = false;
    } else {
        operation.glitch_data = *glitch_binding->local;
    }
    const auto paths = actuals.find("paths", 4U);
    const auto paths_expression = paths
        ? specialized_hir_unit_->find_expression(*paths)
        : std::nullopt;
    if (!paths_expression || paths_expression->vhdl == nullptr
        || paths_expression->vhdl->kind
            != semantic::vhdl::ExpressionKind::aggregate) {
        report("FSIM-ELAB-VITAL-021",
            "VITAL path Paths requires a static array aggregate",
            paths ? hir_expression_span(*paths, statement_span)
                  : statement_span);
        valid = false;
    } else {
        const auto& path_array = *paths_expression->vhdl;
        if (path_array.associations.size()
            != path_array.operands.size()) {
            report(
                "FSIM-ELAB-VITAL-021",
                "VITAL path array aggregate metadata is inconsistent",
                hir_expression_span(*paths, statement_span));
            valid = false;
        }
        for (std::size_t row_index { };
            row_index < path_array.operands.size(); ++row_index) {
            const auto row_id = path_array.operands[row_index];
            std::size_t copies = 1U;
            if (row_index < path_array.associations.size()) {
                const auto& association
                    = path_array.associations[row_index];
                if (!association.choices.empty()) {
                    copies = 0U;
                }
                for (const auto choice_id : association.choices) {
                    const auto choice
                        = specialized_hir_unit_->find_expression(choice_id);
                    if (!choice || choice->vhdl == nullptr) {
                        valid = false;
                        continue;
                    }
                    const auto& choice_source = *choice->vhdl;
                    if (choice_source.kind
                            == semantic::vhdl::ExpressionKind::default_choice
                        || choice_source.marker
                            == support::ExpressionMarker::vhdl_others_choice) {
                        report(
                            "FSIM-ELAB-VITAL-021",
                            "an unconstrained VITAL path aggregate cannot "
                            "use others",
                            hir_expression_span(choice_id, statement_span));
                        valid = false;
                        continue;
                    }
                    if (choice_source.kind
                            == semantic::vhdl::ExpressionKind::binary
                        && (choice_source.range_direction != semantic::vhdl::WrittenRangeDirection::none)
                        && choice_source.operands.size() == 2U) {
                        const auto left = hir_constant_integer(
                            choice_source.operands.front());
                        const auto right = hir_constant_integer(
                            choice_source.operands.back());
                        if (!left || !right) {
                            report(
                                "FSIM-ELAB-VITAL-021",
                                "VITAL path range choices require static "
                                "integer bounds",
                                hir_expression_span(choice_id, statement_span));
                            valid = false;
                            continue;
                        }
                        const bool descending
                            = choice_source.range_direction == semantic::vhdl::WrittenRangeDirection::downto;
                        if ((descending && *left < *right)
                            || (!descending && *left > *right)) {
                            continue;
                        }
                        const auto distance
                            = support::index_distance(*left, *right);
                        if (distance
                                >= std::numeric_limits<std::size_t>::max()
                            || copies
                                > std::numeric_limits<std::size_t>::max()
                                    - static_cast<std::size_t>(distance)
                                    - 1U) {
                            report(
                                "FSIM-ELAB-VITAL-021",
                                "VITAL path range is not representable by "
                                "the host",
                                hir_expression_span(choice_id, statement_span));
                            valid = false;
                            continue;
                        }
                        copies += static_cast<std::size_t>(distance) + 1U;
                        continue;
                    }
                    if (!hir_constant_integer(choice_id)) {
                        report(
                            "FSIM-ELAB-VITAL-021",
                            "VITAL path choices require static integer "
                            "indices",
                            hir_expression_span(choice_id, statement_span));
                        valid = false;
                        continue;
                    }
                    ++copies;
                }
            }
            if (copies == 0U) {
                continue;
            }
            const auto row = specialized_hir_unit_->find_expression(row_id);
            if (!row || row->vhdl == nullptr
                || row->vhdl->kind
                    != semantic::vhdl::ExpressionKind::aggregate
                || row->vhdl->operands.size() != 3U) {
                report(
                    "FSIM-ELAB-VITAL-021",
                    "each VITAL path record requires InputChangeTime, "
                    "PathDelay, and PathCondition",
                    hir_expression_span(row_id, statement_span));
                valid = false;
                continue;
            }
            VitalPathCandidate candidate;
            const auto input_change = lower_hir_expression(
                row->vhdl->operands[0], 64U);
            const auto delays = delay_set(
                row->vhdl->operands[1], delay_count, "pathdelay");
            const auto condition = lower_hir_expression(
                row->vhdl->operands[2], 1U);
            if (!input_change || !delays || !condition
                || register_domain(*condition)
                    != frontend::ValueDomain::Boolean) {
                report(
                    "FSIM-ELAB-VITAL-021",
                    "a VITAL path record has an incompatible time, delay, "
                    "or Boolean field",
                    hir_expression_span(row_id, statement_span));
                valid = false;
                continue;
            }
            candidate.input_change_time = *input_change;
            candidate.delays = *delays;
            candidate.condition = *condition;
            for (std::size_t copy { }; copy < copies; ++copy) {
                operation.paths.push_back(candidate);
            }
        }
    }
    const auto defaults = delay_set(
        actuals.find("defaultdelay", 5U), delay_count, "defaultdelay");
    if (defaults) {
        operation.default_delays = *defaults;
    }
    if (const auto mode = actuals.find("mode", 6U)) {
        const auto expression = specialized_hir_unit_->find_expression(
            *mode);
        const auto decoded = expression && expression->vhdl != nullptr
            ? vital_glitch_mode(*expression->vhdl)
            : std::nullopt;
        if (!decoded) {
            report(
                "FSIM-ELAB-VITAL-018",
                "VITAL path Mode requires a static VitalGlitchKindType "
                "literal",
                hir_expression_span(*mode, statement_span));
            valid = false;
        } else {
            operation.mode = *decoded;
        }
    }
    operation.x_on = static_bool("xon", 7U, true);
    operation.message_on = static_bool("msgon", 8U, true);
    if (const auto severity = actuals.find("msgseverity", 9U)) {
        const auto expression = specialized_hir_unit_->find_expression(
            *severity);
        const auto decoded = expression && expression->vhdl != nullptr
            ? vital_severity(*expression->vhdl)
            : std::nullopt;
        if (!decoded) {
            report(
                "FSIM-ELAB-VITAL-018",
                "VITAL path MsgSeverity requires a static severity_level "
                "literal",
                hir_expression_span(*severity, statement_span));
            valid = false;
        } else {
            operation.severity = *decoded;
        }
    }
    const auto output_name = static_string("outsignalname", 2U, "");
    operation.message = "VitalPathDelay(" + output_name + ")";
    operation.negative_preemption = static_bool(
        "negpreempton", path_01z ? 11U : 10U, false);
    operation.ignore_default_delay = static_bool(
        "ignoredefaultdelay", path_01z ? 12U : 11U, false);
    operation.reject_fast_path = !path_single && static_bool(
        "rejectfastpath", path_01z ? 13U : 12U, false);
    const auto default_map = [&] {
        const auto result = allocate_register(
            9U, frontend::ValueDomain::Logic9);
        process_.operations.emplace_back(LoadConstant {
            result,
            runtime::PackedLogic4::from_logic9_msb_string(
                "UX01ZWLH-") });
        return result;
    }();
    operation.output_map = default_map;
    if (path_01z) {
        if (const auto map = actuals.find("outputmap", 10U)) {
            const auto lowered = lower_hir_expression(*map, 9U);
            if (!lowered
                || register_domain(*lowered)
                    != frontend::ValueDomain::Logic9) {
                report(
                    "FSIM-ELAB-VITAL-020",
                    "VitalPathDelay01Z OutputMap requires "
                    "VitalOutputMapType",
                    hir_expression_span(*map, statement_span));
                valid = false;
            } else {
                operation.output_map = *lowered;
            }
        }
    }
    if (output) {
        operation.output = *output;
    }
    if (valid && output && defaults) {
        process_.operations.emplace_back(std::move(operation));
    }
    return true;
}

// The concurrent logic primitives of VITAL_Primitives (IEEE 1076.4-2000
// 13.4 package body :20869-24409). The call is one VitalDelay operation of
// kind `primitive` (a VitalPrimitiveCall): the process wakes on the signal
// actuals (the procedure's WAIT ON, IEEE 1076-2008 11.4), reads the current
// value of every input element and the delays of its tpd actuals, and the
// runtime keeps the call's schedules and glitch data (simir_vital.cpp); one
// operation per call site, O(inputs) per event. The formals are taken by
// their position in the callee's formal list (resolved_formals), never by
// spelling. VitalResolve is the zero-delay `q <= resolved(Data)` (body
// :24397-24407).
bool Lowerer::lower_hir_vhdl_vital_primitive_call(
    const semantic::StatementId statement_id)
{
    using Form = VitalPrimitiveProcedure::Form;
    const auto statement = specialized_hir_unit_->find_statement(
        statement_id);
    if (!statement || statement->vhdl == nullptr) {
        return false;
    }
    const auto& source = *statement->vhdl;
    const auto statement_span = hir_source_span(source.source);
    const auto* const native = hir_vhdl_vital_native(statement_id);
    if (native == nullptr) {
        return false;
    }
    const auto shape = vital_primitive_procedure(native->name);
    if (!shape) {
        return false;
    }
    const std::string name { semantic::vhdl_native_designator(*native) };
    bool valid = true;

    // The actual of each formal, by the formal's position.
    std::vector<std::optional<semantic::ExpressionId>> actual;
    {
        const auto& arguments = source.procedure_arguments;
        const bool resolved
            = source.resolved_formals.size() == arguments.size();
        for (std::size_t index { }; index < arguments.size(); ++index) {
            std::size_t position { };
            if (resolved
                && source.resolved_formals[index]
                    != semantic::vhdl::no_formal) {
                position = source.resolved_formals[index];
            } else if (!arguments[index].formal) {
                position = index;
            } else {
                report("FSIM-ELAB-VITAL-017",
                    name + " has an actual whose formal is not resolved",
                    hir_source_span(arguments[index].source));
                valid = false;
                continue;
            }
            if (position >= actual.size()) {
                actual.resize(position + 1U);
            }
            if (actual[position]) {
                report("FSIM-ELAB-VITAL-017",
                    name + " has two actuals for one formal",
                    hir_source_span(arguments[index].source));
                valid = false;
            }
            actual[position] = arguments[index].actual;
        }
    }
    const auto actual_at = [&](const std::size_t position)
        -> std::optional<semantic::ExpressionId> {
        return position < actual.size() ? actual[position] : std::nullopt;
    };
    if (!valid) {
        return true;
    }

    // A signal actual: a standard-logic signal of `width` elements (zero:
    // any width of at least one).
    struct SignalActual {
        HirRuntimeBinding binding;
        std::size_t width { };
    };
    const auto signal_of = [&](const std::size_t position,
                               const std::string_view formal,
                               const std::size_t width)
        -> std::optional<SignalActual> {
        const auto expression = actual_at(position);
        if (!expression) {
            report("FSIM-ELAB-VITAL-017",
                name + " requires its '" + std::string { formal }
                    + "' signal actual",
                statement_span);
            valid = false;
            return std::nullopt;
        }
        auto binding = hir_direct_signal_binding(*expression);
        if (!binding) {
            const auto declaration = hir_target_declaration(*expression);
            binding = declaration
                ? hir_runtime_binding(
                      *declaration, hir_process_scope_, false)
                : std::nullopt;
        }
        if (!binding || !binding->signal
            || binding->domain != frontend::ValueDomain::Logic9
            || binding->width == 0U
            || (width != 0U && binding->width != width)) {
            report("FSIM-ELAB-VITAL-019",
                name + " formal '" + std::string { formal }
                    + "' requires a standard-logic signal"
                    + (width == 1U ? " of one element" : "")
                    + (width > 1U ? " of " + std::to_string(width)
                              + " elements" : ""),
                hir_expression_span(*expression, statement_span));
            valid = false;
            return std::nullopt;
        }
        const auto width_value = binding->width;
        return SignalActual { std::move(*binding), width_value };
    };

    if (shape->form == Form::resolve) {
        const auto output = signal_of(0U, "q", 1U);
        const auto data = signal_of(1U, "Data", 0U);
        if (!valid || !output || !data) {
            return true;
        }
        record_implicit_signal_dependency(*data->binding.signal);
        const auto whole = allocate_register(
            data->width, frontend::ValueDomain::Logic9);
        process_.operations.emplace_back(
            ReadSignal { whole, *data->binding.signal });
        std::vector<RegisterId> elements;
        for (std::size_t element { }; element < data->width; ++element) {
            const auto bit = allocate_register(
                1U, frontend::ValueDomain::Logic9);
            process_.operations.emplace_back(Extract { bit, whole,
                static_cast<std::uint32_t>(data->width - 1U - element), 1U });
            elements.push_back(bit);
        }
        const auto state = [&](const runtime::Logic9 symbol) {
            PackedLogic4 packed(1U);
            packed.fill(symbol);
            return load_constant(packed, frontend::ValueDomain::Logic9);
        };
        const auto matches = [&](const RegisterId candidate,
                                 const runtime::Logic9 expected) {
            const auto result = allocate_register(
                1U, frontend::ValueDomain::Boolean);
            process_.operations.emplace_back(Binary {
                BinaryOperator::case_equal, result, candidate,
                state(expected) });
            return result;
        };
        const auto either = [&](const RegisterId left,
                                const RegisterId right) {
            const auto result = allocate_register(
                1U, frontend::ValueDomain::Boolean);
            process_.operations.emplace_back(
                Binary { BinaryOperator::bit_or, result, left, right });
            return result;
        };
        const auto both = [&](const RegisterId left, const RegisterId right) {
            const auto result = allocate_register(
                1U, frontend::ValueDomain::Boolean);
            process_.operations.emplace_back(
                Binary { BinaryOperator::bit_and, result, left, right });
            return result;
        };
        const auto choose = [&](const RegisterId condition,
                                const RegisterId when_true,
                                const RegisterId when_false) {
            const auto result = allocate_register(
                1U, frontend::ValueDomain::Logic9);
            process_.operations.emplace_back(ConditionalSelect {
                result, condition, when_true, when_false });
            return result;
        };
        // resolved(uData) (:24397-24407): the std_logic resolution of all
        // elements; a single element is its own resolution.
        const auto resolve = [&](const RegisterId left,
                                 const RegisterId right) {
            const auto any = [&](const runtime::Logic9 symbol) {
                return either(matches(left, symbol), matches(right, symbol));
            };
            const auto weak_equal = allocate_register(
                1U, frontend::ValueDomain::Boolean);
            process_.operations.emplace_back(Binary {
                BinaryOperator::case_equal, weak_equal, left, right });
            const auto weak = choose(weak_equal, left,
                state(runtime::Logic9::w));
            const auto strong0 = any(runtime::Logic9::zero);
            const auto strong1 = any(runtime::Logic9::one);
            auto result = choose(strong0, state(runtime::Logic9::zero),
                choose(strong1, state(runtime::Logic9::one), weak));
            result = choose(both(strong0, strong1),
                state(runtime::Logic9::x), result);
            result = choose(matches(right, runtime::Logic9::z), left, result);
            result = choose(matches(left, runtime::Logic9::z), right, result);
            result = choose(either(any(runtime::Logic9::x),
                                any(runtime::Logic9::dont_care)),
                state(runtime::Logic9::x), result);
            return choose(any(runtime::Logic9::u),
                state(runtime::Logic9::u), result);
        };
        auto value = elements.front();
        for (std::size_t index { 1U }; index < elements.size(); ++index) {
            value = resolve(value, elements[index]);
        }
        process_.operations.emplace_back(
            WriteUpdate { *output->binding.signal, value });
        return true;
    }

    // The layout of the formals (declarations, vital_primitives.vhdl).
    VitalPrimitiveCall call;
    call.function = shape->function;
    std::size_t output_position { };
    std::vector<SignalActual> input_signals;
    // Each input signal formal: its position, the delay formal and the
    // delay type (2 values: VitalDelayType01; 6: VitalDelayType01Z); the
    // delay of an array formal is an array of the pairs, one per element.
    struct InputFormal {
        std::size_t position { };
        std::string_view name;
        std::size_t width { };
        std::size_t delay_position { };
        std::string_view delay_name;
        std::size_t delay_slots { 2U };
        bool vector { };
        bool selector { };
    };
    std::vector<InputFormal> formals;
    std::size_t map_position { };
    bool z_map { };
    static constexpr std::array<std::string_view, 4U> scalar_names {
        "a", "b", "c", "d" };
    static constexpr std::array<std::string_view, 4U> scalar_delays {
        "tpd_a_q", "tpd_b_q", "tpd_c_q", "tpd_d_q" };
    std::size_t output_width { 1U };
    // The widths of the vector formals are the actuals' widths.
    const auto vector_width = [&](const std::size_t position,
                                  const std::string_view formal,
                                  const std::size_t required)
        -> std::optional<std::size_t> {
        const auto signal = signal_of(position, formal, required);
        if (!signal) {
            return std::nullopt;
        }
        return signal->width;
    };
    switch (shape->form) {
    case Form::gate:
        if (shape->inputs != 0U) {
            for (std::size_t index { }; index < shape->inputs; ++index) {
                formals.push_back({ 1U + index, scalar_names[index], 1U,
                    1U + shape->inputs + index, scalar_delays[index], 2U,
                    false, false });
            }
            map_position = 1U + 2U * shape->inputs;
        } else {
            const auto width = vector_width(1U, "Data", 0U);
            if (!width) {
                return true;
            }
            const bool parity = shape->function == vital_primitive_xor
                || shape->function == vital_primitive_xnor;
            // With every delay zero the body's simple model applies (:21038-
            // :21075, AllZeroDelay: q <= VitalXOR(Data, ResultMap)), which
            // has no minimum length; only the delay selection with a
            // non-zero delay recurses on Leng-1 down from Leng with its
            // base case at Leng = 2 (VitalXOR :13581-13595), so fewer than
            // two elements never reach it. The delays are zero when the
            // actual is statically all zero.
            if (parity && *width < 2U) {
                const std::function<bool(semantic::ExpressionId, unsigned)>
                    all_zero = [&](const semantic::ExpressionId delay,
                                   const unsigned depth) {
                        if (depth > 8U) {
                            return false;
                        }
                        const auto expression
                            = specialized_hir_unit_->find_expression(delay);
                        if (!expression || expression->vhdl == nullptr) {
                            return false;
                        }
                        if (expression->vhdl->kind
                            == semantic::vhdl::ExpressionKind::aggregate) {
                            return !expression->vhdl->operands.empty()
                                && std::ranges::all_of(
                                    expression->vhdl->operands,
                                    [&](const semantic::ExpressionId part) {
                                        return all_zero(part, depth + 1U);
                                    });
                        }
                        if (const auto value = hir_constant_integer(delay)) {
                            return *value == 0;
                        }
                        // A constant name (VitalZeroDelay01): its initializer.
                        const auto declaration_id
                            = hir_referenced_declaration(delay);
                        const auto declaration = declaration_id
                            ? specialized_hir_unit_->find_declaration(
                                *declaration_id)
                            : std::nullopt;
                        return declaration && declaration->vhdl != nullptr
                            && declaration->vhdl->object_class
                                == semantic::vhdl::ObjectClass::constant
                            && declaration->vhdl->initializer
                            && all_zero(
                                *declaration->vhdl->initializer, depth + 1U);
                    };
                const auto delay_actual = actual_at(2U);
                if (!delay_actual || !all_zero(*delay_actual, 0U)) {
                    report("FSIM-ELAB-VITAL-007",
                        name + " requires a Data vector of at least two "
                            "elements unless every delay is zero (the "
                            "body's delay selection has no smaller case)",
                        statement_span);
                    return true;
                }
            }
            formals.push_back({ 1U, "Data", *width, 2U, "tpd_data_q", 2U,
                true, false });
            call.vector_form = 1U;
            map_position = 3U;
        }
        break;
    case Form::buffer:
    case Form::inverter:
        formals.push_back({ 1U, "a", 1U, 2U, "tpd_a_q", 2U, false, false });
        map_position = 3U;
        break;
    case Form::ident:
        formals.push_back({ 1U, "a", 1U, 2U, "tpd_a_q", 6U, false, false });
        map_position = 3U;
        z_map = true;
        break;
    case Form::three_state:
        formals.push_back({ 1U, "Data", 1U, 3U, "tpd_data_q", 2U, false,
            false });
        formals.push_back({ 2U, "Enable", 1U, 4U, "tpd_enable_q", 6U, false,
            false });
        map_position = 5U;
        z_map = true;
        break;
    case Form::mux:
        if (shape->mux2) {
            formals.push_back({ 1U, "d1", 1U, 4U, "tpd_d1_q", 2U, false,
                false });
            formals.push_back({ 2U, "d0", 1U, 5U, "tpd_d0_q", 2U, false,
                false });
            formals.push_back({ 3U, "dSel", 1U, 6U, "tpd_dsel_q", 2U, false,
                true });
            call.data_count = 2U;
            call.select_count = 1U;
            map_position = 7U;
        } else {
            const auto data_width = vector_width(1U, "Data", shape->fixed_data);
            const auto select_width = vector_width(2U, "dSel",
                shape->fixed_data == 4U ? 2U : shape->fixed_data == 8U ? 3U
                                                                       : 0U);
            if (!data_width || !select_width) {
                return true;
            }
            // 2**select elements are addressed; a select of more than 16
            // elements cannot be a design-sized mux.
            if (*select_width > 16U) {
                report("FSIM-ELAB-VITAL-007",
                    name + " supports at most 16 select elements (2**16 "
                        "data elements)",
                    statement_span);
                return true;
            }
            formals.push_back({ 1U, "Data", *data_width, 3U, "tpd_data_q",
                2U, true, false });
            formals.push_back({ 2U, "dSel", *select_width, 4U, "tpd_dsel_q",
                2U, true, true });
            call.data_count = static_cast<std::uint32_t>(*data_width);
            call.select_count = static_cast<std::uint32_t>(*select_width);
            map_position = 5U;
        }
        break;
    case Form::decoder: {
        std::optional<std::size_t> data_width { 1U };
        if (shape->inputs == 0U) {
            data_width = vector_width(1U, "Data",
                shape->fixed_data);
            // A vector Data (VitalDECODER/4/8): the run time tells it from
            // the scalar-Data VitalDECODER2, whose Enable schedule starts
            // at DefSchedType (IEEE 1076.4-2000 13.4).
            call.vector_form = 1U;
        } else {
            data_width = vector_width(1U, "Data", 1U);
        }
        if (!data_width) {
            return true;
        }
        // The decoder has 2**Data'LENGTH outputs; the limit keeps the
        // per-event work and the output signal within design size.
        constexpr std::size_t decoder_width_limit = 16U;
        if (*data_width > decoder_width_limit) {
            report("FSIM-ELAB-VITAL-007",
                name + " supports at most " + std::to_string(decoder_width_limit)
                    + " Data elements (2**" + std::to_string(decoder_width_limit)
                    + " outputs)",
                statement_span);
            return true;
        }
        formals.push_back({ 1U, "Data", *data_width, 3U, "tpd_data_q", 2U,
            shape->inputs == 0U, false });
        formals.push_back({ 2U, "Enable", 1U, 4U, "tpd_enable_q", 2U, false,
            false });
        call.data_count = static_cast<std::uint32_t>(*data_width);
        output_width = std::size_t { 1U } << *data_width;
        call.output_count = static_cast<std::uint32_t>(output_width);
        map_position = 5U;
        break;
    }
    case Form::resolve:
        break;
    }
    if (!valid) {
        return true;
    }
    const auto output = signal_of(output_position, "q", output_width);
    if (!output) {
        return true;
    }
    for (const auto& formal : formals) {
        const auto signal = signal_of(formal.position, formal.name,
            formal.width);
        if (!signal) {
            return true;
        }
        input_signals.push_back(*signal);
    }

    // The operation, which sets up each input element and its delays.
    // Elements are listed in the textual order of the formals (left to
    // right), and every vector formal is read whole then split.
    const auto zero = load_constant(
        unsigned_value(0U, 64U), frontend::ValueDomain::Integer);
    for (std::size_t index { }; index < formals.size(); ++index) {
        const auto& formal = formals[index];
        const auto& signal = input_signals[index];
        record_implicit_signal_dependency(*signal.binding.signal);
        const auto whole = allocate_register(
            signal.width, frontend::ValueDomain::Logic9);
        process_.operations.emplace_back(
            ReadSignal { whole, *signal.binding.signal });
        // The delay actual: absent is the default (VitalDefDelay01[Z],
        // all zero); the array form of a vector formal has one pair per
        // element, and it is required (no default).
        const auto delay_expression = actual_at(formal.delay_position);
        const auto slots = formal.delay_slots;
        const auto elements = formal.width;
        std::optional<RegisterId> delays;
        std::array<RegisterId, 6> literal_delays { };
        bool literal_pair { };
        if (delay_expression && elements == 1U && slots == 2U) {
            // A delay pair written as an aggregate (rise, fall).
            const auto aggregate = specialized_hir_unit_->find_expression(
                *delay_expression);
            if (aggregate && aggregate->vhdl != nullptr
                && aggregate->vhdl->kind
                    == semantic::vhdl::ExpressionKind::aggregate
                && aggregate->vhdl->operands.size() == 2U
                && aggregate->vhdl->associations.size() == 2U
                && std::ranges::all_of(aggregate->vhdl->associations,
                    &semantic::vhdl::AggregateAssociation::positional)) {
                // Positional only (rise, fall): an aggregate with choices
                // lowers through the general expression path below, by
                // choice.
                for (std::size_t edge { }; edge < 2U; ++edge) {
                    const auto value = lower_hir_expression(
                        aggregate->vhdl->operands[edge], 64U);
                    if (!value) {
                        report("FSIM-ELAB-VITAL-020",
                            name + " has an incompatible delay value",
                            hir_expression_span(
                                aggregate->vhdl->operands[edge],
                                statement_span));
                        return true;
                    }
                    literal_delays[edge] = register_width(*value) == 64U
                        ? *value : resize_register(*value, 64U, false);
                }
                literal_pair = true;
            }
        }
        if (delay_expression && !literal_pair) {
            const auto expected = elements * slots * 64U;
            delays = lower_hir_expression(*delay_expression, expected);
            if (!delays || register_width(*delays) != expected) {
                report("FSIM-ELAB-VITAL-020",
                    name + " formal '" + std::string { formal.delay_name }
                        + "' requires " + std::to_string(elements)
                        + (slots == 2U ? " VitalDelayType01 value(s)"
                                       : " VitalDelayType01Z value(s)"),
                    hir_expression_span(*delay_expression, statement_span));
                return true;
            }
        } else if (formal.vector) {
            report("FSIM-ELAB-VITAL-017",
                name + " requires its '" + std::string { formal.delay_name }
                    + "' actual",
                statement_span);
            return true;
        }
        for (std::size_t element { }; element < elements; ++element) {
            VitalPrimitiveInput input;
            input.value = allocate_register(
                1U, frontend::ValueDomain::Logic9);
            process_.operations.emplace_back(Extract { input.value, whole,
                static_cast<std::uint32_t>(elements - 1U - element), 1U });
            input.delay_count = static_cast<std::uint8_t>(slots);
            input.from_unknown = formal.vector ? 1U : 0U;
            for (std::size_t slot { }; slot < slots; ++slot) {
                if (literal_pair) {
                    input.delays[slot] = literal_delays[slot];
                    continue;
                }
                if (!delays) {
                    input.delays[slot] = zero;
                    continue;
                }
                const auto time = allocate_register(
                    64U, frontend::ValueDomain::Integer);
                process_.operations.emplace_back(Extract { time, *delays,
                    static_cast<std::uint32_t>(
                        (elements - 1U - element) * slots * 64U
                        + (slots - 1U - slot) * 64U),
                    64U });
                input.delays[slot] = time;
            }
            call.inputs.push_back(input);
        }
    }
    // The result map: VitalResultMapType (UX01) or VitalResultZMapType
    // (UX01Z); absent is the identity (VitalDefaultResultMap).
    const std::size_t map_size = z_map ? 5U : 4U;
    call.result_map_size = static_cast<std::uint8_t>(map_size);
    if (const auto map = actual_at(map_position)) {
        const auto packed = lower_hir_expression(*map, map_size);
        if (!packed
            || register_domain(*packed) != frontend::ValueDomain::Logic9
            || register_width(*packed) != map_size) {
            report("FSIM-ELAB-VITAL-005",
                name + " requires its exact VITAL result-map type",
                hir_expression_span(*map, statement_span));
            return true;
        }
        call.result_map = *packed;
    } else {
        call.result_map = load_constant(
            runtime::PackedLogic4::from_logic9_msb_string(
                z_map ? "UX01Z" : "UX01"),
            frontend::ValueDomain::Logic9);
    }

    VitalDelay operation;
    operation.kind = VitalDelayKind::primitive;
    operation.shape = VitalDelayShape::delay01;
    operation.output = *output->binding.signal;
    operation.severity = AssertionSeverity::warning;
    operation.source_location = runtime_source_location(statement_span);
    operation.message = name;
    operation.wire.edit().primitive = std::move(call);
    process_.operations.emplace_back(std::move(operation));
    return true;
}

} // namespace fsim::elaboration
