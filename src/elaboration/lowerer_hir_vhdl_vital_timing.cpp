// SPDX-License-Identifier: Apache-2.0
#include "lowerer_internal.hpp"
#include "lowerer_vhdl_vital_names.hpp"

#include <cctype>

namespace fsim::elaboration {
using namespace runtime::simir;
using namespace vital_detail;
using runtime::SimulationTick;

namespace {

// The VITAL_Timing timing-check procedures (IEEE 1076.4-2000 8.2), by the
// native identity of the callee.
bool vital_timing_procedure_name(const semantic::VhdlNativeName name)
{
    using Name = semantic::VhdlNativeName;
    return name == Name::vitalsetupholdcheck
        || name == Name::vitalrecoveryremovalcheck
        || name == Name::vitalperiodpulsecheck
        || name == Name::vitalinphaseskewcheck
        || name == Name::vitaloutphaseskewcheck;
}

// The edge set of a VitalEdgeSymbolType value: one bit for the symbol at
// `position` in VitalTableSymbolType ('/' to '*', the first sixteen
// literals, IEEE 1076.4-2000 VITAL_Timing), its value and not its spelling.
std::optional<std::uint16_t> vital_timing_edge(
    const std::optional<std::int64_t> position)
{
    if (!position || *position < 0 || *position >= 16) {
        return std::nullopt;
    }
    return static_cast<std::uint16_t>(
        std::uint16_t { 1U } << static_cast<unsigned>(*position));
}

} // namespace

bool Lowerer::is_hir_vhdl_vital_timing_call(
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
    return native != nullptr
        && native->package_id == semantic::VhdlNativePackage::ieee_vital_timing
        && vital_timing_procedure_name(native->name);
}

bool Lowerer::lower_hir_vhdl_vital_timing_call(
    const semantic::StatementId statement_id)
{
    if (!is_hir_vhdl_vital_timing_call(statement_id)) {
        return false;
    }
    const auto statement = specialized_hir_unit_->find_statement(
        statement_id);
    if (!statement || statement->vhdl == nullptr) {
        return false;
    }
    const auto& source = *statement->vhdl;
    const auto statement_span = hir_source_span(source.source);
    using Name = semantic::VhdlNativeName;
    const auto* const callee = hir_vhdl_vital_native(statement_id);
    const auto name = callee->name;
    // The callee's designator, for diagnostics only.
    const auto designator = semantic::vhdl_native_designator(*callee);
    const bool setup_hold = name == Name::vitalsetupholdcheck;
    const bool recovery_removal = name == Name::vitalrecoveryremovalcheck;
    const bool period_pulse = name == Name::vitalperiodpulsecheck;
    const bool in_phase = name == Name::vitalinphaseskewcheck;
    const bool out_phase = name == Name::vitaloutphaseskewcheck;
    const bool skew = in_phase || out_phase;

    bool valid = true;
    const auto actuals = collect_hir_vital_actuals(source.procedure_arguments,
        "FSIM-ELAB-VITAL-010", "VITAL timing", valid);
    const auto formals = [&] {
        if (period_pulse) {
            return std::vector<std::string_view> {
                "violation", "perioddata", "testsignal",
                "testsignalname", "testdelay", "period",
                "pulsewidthhigh", "pulsewidthlow", "checkenabled",
                "headermsg", "xon", "msgon", "msgseverity"
            };
        }
        if (setup_hold) {
            return std::vector<std::string_view> {
                "violation", "timingdata", "testsignal",
                "testsignalname", "testdelay", "refsignal",
                "refsignalname", "refdelay", "setuphigh", "setuplow",
                "holdhigh", "holdlow", "checkenabled", "reftransition",
                "headermsg", "xon", "msgon", "msgseverity",
                "enablesetupontest", "enablesetuponref",
                "enableholdonref", "enableholdontest"
            };
        }
        if (recovery_removal) {
            return std::vector<std::string_view> {
                "violation", "timingdata", "testsignal",
                "testsignalname", "testdelay", "refsignal",
                "refsignalname", "refdelay", "recovery", "removal",
                "activelow", "checkenabled", "reftransition",
                "headermsg", "xon", "msgon", "msgseverity",
                "enablerecontest", "enablereconref", "enableremonref",
                "enableremontest"
            };
        }
        return std::vector<std::string_view> {
            "violation", "skewdata", "signal1", "signal1name",
            "signal1delay", "signal2", "signal2name", "signal2delay",
            in_phase ? "skews1s2riserise" : "skews1s2risefall",
            in_phase ? "skews2s1riserise" : "skews2s1risefall",
            in_phase ? "skews1s2fallfall" : "skews1s2fallrise",
            in_phase ? "skews2s1fallfall" : "skews2s1fallrise",
            "checkenabled", "xon", "msgon", "msgseverity", "headermsg",
            "trigger"
        };
    }();
    if (actuals.positional.size() > formals.size()) {
        report("FSIM-ELAB-VITAL-010",
            std::string { designator } + " has too many positional actuals",
            statement_span);
        valid = false;
    }
    for (const auto& [formal, expression_id] : actuals.named) {
        if (std::ranges::find(formals, std::string_view { formal })
            == formals.end()) {
            report("FSIM-ELAB-VITAL-010",
                std::string { designator } + " has no formal parameter '"
                    + formal + "'",
                hir_expression_span(expression_id, statement_span));
            valid = false;
        }
    }

    const auto static_time = [&](const std::string_view formal,
                                 const std::size_t position,
                                 const SimulationTick fallback) {
        const auto expression = actuals.find(formal, position);
        if (!expression) {
            return fallback;
        }
        const auto value = hir_constant_integer(*expression);
        if (!value || *value < 0) {
            report("FSIM-ELAB-VITAL-011",
                "VITAL timing formal '" + std::string { formal }
                    + "' requires a static nonnegative time in project ticks",
                hir_expression_span(*expression, statement_span));
            valid = false;
            return SimulationTick { };
        }
        return static_cast<SimulationTick>(*value);
    };
    // A limit is a TIME and may be negative (a negative setup or hold
    // constraint, IEEE 1076.4-2000 8.2.1); TIME'HIGH stays the largest. A
    // limit that is not static (a variable the model computes, X_FF's
    // `tmp_removal`) is evaluated at each call, as an IN actual is (IEEE
    // 1076-2008 4.2.2.2): its register is read when the check runs.
    std::array<std::optional<RegisterId>, 4> runtime_limits {};
    const auto static_limit = [&](const std::string_view formal,
                                  const std::size_t position,
                                  const std::int64_t fallback,
                                  const std::size_t slot) {
        const auto expression = actuals.find(formal, position);
        if (!expression) {
            return fallback;
        }
        if (const auto value = hir_constant_integer(*expression)) {
            return *value;
        }
        auto lowered = lower_hir_expression(*expression, 64U);
        if (lowered && register_width(*lowered) != 64U) {
            lowered = resize_register(*lowered, 64U, true);
        }
        if (!lowered) {
            report("FSIM-ELAB-VITAL-011",
                "VITAL timing formal '" + std::string { formal }
                    + "' requires a TIME value",
                hir_expression_span(*expression, statement_span));
            valid = false;
            return std::int64_t { };
        }
        runtime_limits[slot] = *lowered;
        return std::int64_t { };
    };
    const auto static_bool = [&](const std::string_view formal,
                                 const std::size_t position,
                                 const bool fallback) {
        return hir_vital_static_bool(actuals.find(formal, position), formal,
            fallback, "FSIM-ELAB-VITAL-011", "VITAL timing", valid);
    };
    const auto static_string = [&](const std::string_view formal,
                                   const std::size_t position,
                                   const std::string_view fallback) {
        return hir_vital_static_string(actuals.find(formal, position),
            formal, fallback, "FSIM-ELAB-VITAL-011", "VITAL timing", valid);
    };
    const auto runtime_binding = [&](const semantic::ExpressionId expression,
                                     const bool require_storage)
        -> std::optional<HirRuntimeBinding> {
        if (const auto direct = hir_direct_signal_binding(expression)) {
            return direct;
        }
        const auto declaration = hir_target_declaration(expression);
        return declaration
            ? hir_runtime_binding(
                  *declaration, hir_process_scope_, require_storage)
            : std::nullopt;
    };
    const auto required_local = [&](const std::string_view formal,
                                    const std::size_t position,
                                    const std::optional<Name> type)
        -> std::optional<RegisterId> {
        const auto expression = actuals.find(formal, position);
        const auto binding = expression
            ? runtime_binding(*expression, true)
            : std::nullopt;
        bool compatible = binding && binding->local;
        if (compatible && !type) {
            compatible = binding->domain == frontend::ValueDomain::Logic9
                && binding->width == 1U;
        } else if (compatible) {
            const auto subtype = hir_vhdl_expression_subtype(*expression);
            const auto* const native = subtype
                ? hir_vhdl_vital_type_native(*subtype)
                : nullptr;
            compatible = native != nullptr
                && native->package_id
                    == semantic::VhdlNativePackage::ieee_vital_timing
                && native->name == *type;
        }
        if (!compatible) {
            report("FSIM-ELAB-VITAL-012",
                "VITAL timing formal '" + std::string { formal }
                    + "' requires a writable variable of the expected type",
                expression ? hir_expression_span(*expression, statement_span)
                           : statement_span);
            valid = false;
            return std::nullopt;
        }
        return binding->local;
    };
    // The signal a signal formal's actual denotes and the elements of it
    // that the actual selects: the whole signal, or the element or slice a
    // static name selects (`TestSignal => s(1)`; the actual of a signal
    // formal is a static signal name, IEEE 1076-2008 6.5.7.1). The check
    // reads the actual itself: the bodies use TestDelay, RefDelay,
    // Signal1Delay and Signal2Delay in their arithmetic only (IEEE
    // 1076.4-2000 package body :10177-10342, :10720-10848, :10877-11600),
    // never to delay a signal. `range` is the index range of an array
    // actual (its elements' names in a vector check's reports).
    struct SignalActual {
        SignalId signal { };
        std::size_t offset { };
        std::size_t width { };
        bool selected { };
        std::optional<HirPackedRange> range;
    };
    const auto signal_actual = [&](const std::string_view formal,
                                   const std::size_t position)
        -> std::optional<SignalActual> {
        const auto expression = actuals.find(formal, position);
        const auto binding = expression
            ? runtime_binding(*expression, false)
            : std::nullopt;
        if (!binding || !binding->signal) {
            report("FSIM-ELAB-VITAL-012",
                "VITAL timing formal '" + std::string { formal }
                    + "' requires a visible signal",
                expression ? hir_expression_span(*expression, statement_span)
                           : statement_span);
            valid = false;
            return std::nullopt;
        }
        // A signal that a SystemVerilog net carries is stored in the
        // four-state domain; its VHDL type decides (see
        // vital_standard_logic_type).
        const auto declared_type = binding->domain
                == frontend::ValueDomain::Logic4
            ? hir_vhdl_expression_subtype(*expression)
            : std::nullopt;
        const bool four_state_storage = declared_type
            && vital_standard_logic_type(
                hir_vhdl_vital_type_native(*declared_type));
        if (binding->domain != frontend::ValueDomain::Logic9
            && !four_state_storage) {
            report("FSIM-ELAB-VITAL-012",
                "VITAL timing formal '" + std::string { formal }
                    + "' requires a std_ulogic signal or vector",
                hir_expression_span(*expression, statement_span));
            valid = false;
            return std::nullopt;
        }
        SignalActual result;
        result.signal = *hir_identity_signal(binding->signal, "vital");
        result.width = design_.signal_info_[hir_signal_info_id(*binding->signal)].width;
        // The element an indexed or sliced name, or a record element name,
        // selects, as signal attributes of such a name find it (16.2.4,
        // hir_vhdl_signal_attribute_profile): the binding names the
        // declared signal. The name is static (6.5.7.1): an index that is
        // not is no element the check can watch.
        std::optional<HirConstantSelection> selection;
        const auto node = specialized_hir_unit_->find_expression(*expression);
        const bool indexed = node && node->vhdl != nullptr
            && (node->vhdl->kind == semantic::vhdl::ExpressionKind::index
                || node->vhdl->kind == semantic::vhdl::ExpressionKind::slice);
        if (indexed) {
            selection
                = hir_object_constant_selection(*expression, hir_process_scope_);
            if (!selection) {
                report("FSIM-ELAB-VITAL-012",
                    "VITAL timing formal '" + std::string { formal }
                        + "' requires a static signal name",
                    hir_expression_span(*expression, statement_span));
                valid = false;
                return std::nullopt;
            }
        } else if (const auto member = hir_vhdl_member_selection(*expression);
                   member && !member->index && !member->access_object_root
                   && member->width != 0U) {
            selection = HirConstantSelection { member->offset, member->width };
        }
        if (selection
            && (selection->offset != 0U || selection->width != result.width)) {
            if (selection->offset > result.width
                || selection->width > result.width - selection->offset) {
                report("FSIM-ELAB-VITAL-012",
                    "VITAL timing formal '" + std::string { formal }
                        + "' selects outside its signal",
                    hir_expression_span(*expression, statement_span));
                valid = false;
                return std::nullopt;
            }
            result.offset = selection->offset;
            result.width = selection->width;
            result.selected = true;
        }
        if (result.width != 1U) {
            result.range = hir_vhdl_index_range(*expression, hir_process_scope_);
        }
        record_implicit_signal_dependency(*binding->signal);
        return result;
    };
    // The selection of a scalar element actual, where the check reads its
    // events or writes it.
    const auto element_selection = [](const std::optional<SignalActual>& actual)
        -> std::optional<SignalSelection> {
        if (!actual || !actual->selected) {
            return std::nullopt;
        }
        return SignalSelection { static_cast<std::uint32_t>(actual->offset),
            static_cast<std::uint32_t>(actual->width) };
    };
    const auto severity = [&](const std::size_t position) {
        const auto expression_id = actuals.find("msgseverity", position);
        if (!expression_id) {
            return AssertionSeverity::warning;
        }
        const auto decoded = vital_severity(
            hir_constant_integer(*expression_id));
        if (!decoded) {
            report("FSIM-ELAB-VITAL-011",
                "VITAL MsgSeverity requires a static severity_level value",
                hir_expression_span(*expression_id, statement_span));
            valid = false;
            return AssertionSeverity::warning;
        }
        return *decoded;
    };
    // `missing` is the diagnostic text for an absent RefTransition actual.
    const auto reference_edges = [&](const std::size_t position,
                                     const std::string_view missing)
        -> std::optional<std::uint16_t> {
        const auto expression_id = actuals.find("reftransition", position);
        if (!expression_id) {
            report("FSIM-ELAB-VITAL-010", std::string { missing },
                statement_span);
            valid = false;
            return std::nullopt;
        }
        const auto decoded = vital_timing_edge(
            hir_constant_integer(*expression_id));
        if (!decoded) {
            report("FSIM-ELAB-VITAL-011",
                "VITAL RefTransition requires a static edge symbol",
                hir_expression_span(*expression_id, statement_span));
            valid = false;
        }
        return decoded;
    };

    // Violation is a variable name (IEEE 1076.4-2000 8.2), which may be an
    // element of a vector variable (`Violation => Tviol(i)`, a static name,
    // IEEE 1076-2008 8.1): the check computes the flag into a register and
    // writes that element of the variable after each call.
    std::optional<std::pair<RegisterId, std::uint32_t>> violation_element;
    const auto violation = [&]() -> std::optional<RegisterId> {
        if (const auto expression = actuals.find("violation", 0U)) {
            const auto binding = runtime_binding(*expression, true);
            if (binding && binding->local
                && binding->domain == frontend::ValueDomain::Logic9
                && binding->width > 1U) {
                const auto selection = hir_object_constant_selection(
                    *expression, hir_process_scope_);
                if (selection && selection->width == 1U
                    && selection->offset < binding->width) {
                    violation_element = std::pair { *binding->local,
                        static_cast<std::uint32_t>(selection->offset) };
                    return allocate_register(
                        1U, frontend::ValueDomain::Logic9);
                }
            }
        }
        return required_local("violation", 0U, std::nullopt);
    }();
    const auto state_type = period_pulse
        ? Name::vitalperioddatatype
        : skew
        ? Name::vitalskewdatatype
        : Name::vitaltimingdatatype;
    (void)required_local(period_pulse
            ? "perioddata"
            : skew
            ? "skewdata"
            : "timingdata",
        1U, state_type);

    VitalTimingCheck operation;
    operation.source = runtime_source_location(statement_span);
    // CheckEnabled is an IN BOOLEAN formal (IEEE 1076.4-2000 8.2): its
    // actual is evaluated at each call (IEEE 1076-2008 4.2.2.2), so a
    // run-time expression (`CheckEnabled => (To_X01(GSR) = '0')`) is
    // lowered to a register the check reads each time; a static one is
    // folded.
    const auto check_enabled = [&](const std::size_t position) {
        const auto expression = actuals.find("checkenabled", position);
        if (!expression) {
            return;
        }
        if (const auto value = hir_constant_integer(*expression);
            value && (*value == 0 || *value == 1)) {
            operation.check_enabled = *value != 0;
            return;
        }
        const auto lowered = lower_hir_expression(*expression, 1U);
        if (!lowered || register_width(*lowered) != 1U) {
            report("FSIM-ELAB-VITAL-011",
                "VITAL timing formal 'checkenabled' requires a Boolean value",
                hir_expression_span(*expression, statement_span));
            valid = false;
            return;
        }
        operation.check_enabled_register = *lowered;
    };
    std::size_t test_width { 1U };
    std::size_t test_offset { };
    if (period_pulse) {
        operation.delays = { static_time("testdelay", 4U, 0U), 0U };
        const auto test = signal_actual("testsignal", 2U);
        if (test) {
            operation.test_signal = SignalRef::direct(test->signal);
            test_offset = test->offset;
            test_width = test->width;
            operation.test_selection = element_selection(test);
            if (test_width != 1U) {
                report("FSIM-ELAB-VITAL-012",
                    "VitalPeriodPulseCheck test signal must be scalar",
                    statement_span);
                valid = false;
            }
        }
        operation.kind = VitalTimingCheckKind::period_pulse;
        operation.limits = { static_limit("period", 5U, 0U, 0U),
            static_limit("pulsewidthhigh", 6U, 0U, 1U),
            static_limit("pulsewidthlow", 7U, 0U, 2U), 0U };
        check_enabled(8U);
        operation.message = static_string("headermsg", 9U, " ");
        operation.test_name = static_string("testsignalname", 3U, "");
        operation.x_on = static_bool("xon", 10U, true);
        operation.message_on = static_bool("msgon", 11U, true);
        operation.severity = severity(12U);
    } else if (setup_hold || recovery_removal) {
        operation.delays = { static_time("testdelay", 4U, 0U),
            static_time("refdelay", 7U, 0U) };
        operation.test_name = static_string("testsignalname", 3U, "");
        operation.reference_name = static_string("refsignalname", 6U, "");
        const auto test = signal_actual("testsignal", 2U);
        const auto reference = signal_actual("refsignal", 5U);
        if (test) {
            operation.test_signal = SignalRef::direct(test->signal);
            test_offset = test->offset;
            test_width = test->width;
            // The std_logic_vector overload (:10455-10610) names an element
            // by its index in the actual's range.
            if (test_width != 1U) {
                if (!test->range) {
                    report("FSIM-ELAB-VITAL-012",
                        "VITAL timing test signal vector has no static index "
                        "range",
                        statement_span);
                    valid = false;
                } else {
                    operation.test_left_index = test->range->left;
                    operation.test_descending = test->range->descending;
                }
            }
        }
        if (reference) {
            operation.reference_signal = SignalRef::direct(reference->signal);
            operation.reference_offset
                = static_cast<std::uint32_t>(reference->offset);
            if (reference->width != 1U) {
                report("FSIM-ELAB-VITAL-012",
                    "VITAL timing reference signal must be scalar",
                    statement_span);
                valid = false;
            }
        }
        if (recovery_removal && test && test_width != 1U) {
            report("FSIM-ELAB-VITAL-012",
                "VitalRecoveryRemovalCheck test signal must be scalar",
                statement_span);
            valid = false;
        }
        operation.kind = setup_hold
            ? VitalTimingCheckKind::setup_hold
            : VitalTimingCheckKind::recovery_removal;
        if (setup_hold) {
            operation.limits = { static_limit("setuphigh", 8U, 0U, 0U),
                static_limit("setuplow", 9U, 0U, 1U),
                static_limit("holdhigh", 10U, 0U, 2U),
                static_limit("holdlow", 11U, 0U, 3U) };
            check_enabled(12U);
            if (const auto edges = reference_edges(
                    13U, "VitalSetupHoldCheck requires RefTransition")) {
                operation.reference_edges = *edges;
            }
            operation.message = static_string("headermsg", 14U, " ");
            operation.x_on = static_bool("xon", 15U, true);
            operation.message_on = static_bool("msgon", 16U, true);
            operation.severity = severity(17U);
            operation.enables = {
                static_bool("enablesetupontest", 18U, true),
                static_bool("enablesetuponref", 19U, true),
                static_bool("enableholdonref", 20U, true),
                static_bool("enableholdontest", 21U, true),
            };
        } else {
            operation.limits = { static_limit("recovery", 8U, 0U, 0U),
                static_limit("removal", 9U, 0U, 1U), 0U, 0U };
            operation.active_low = static_bool("activelow", 10U, true);
            check_enabled(11U);
            if (const auto edges = reference_edges(
                    12U, "VitalRecoveryRemovalCheck requires RefTransition")) {
                operation.reference_edges = *edges;
            }
            operation.message = static_string("headermsg", 13U, " ");
            operation.x_on = static_bool("xon", 14U, true);
            operation.message_on = static_bool("msgon", 15U, true);
            operation.severity = severity(16U);
            operation.enables = {
                static_bool("enablerecontest", 17U, true),
                static_bool("enablereconref", 18U, true),
                static_bool("enableremonref", 19U, true),
                static_bool("enableremontest", 20U, true),
            };
        }
    } else {
        operation.delays = { static_time("signal1delay", 4U, 0U),
            static_time("signal2delay", 7U, 0U) };
        const auto signal1 = signal_actual("signal1", 2U);
        const auto signal2 = signal_actual("signal2", 5U);
        if (signal1) {
            operation.test_signal = SignalRef::direct(signal1->signal);
            test_offset = signal1->offset;
            test_width = signal1->width;
            operation.test_selection = element_selection(signal1);
        }
        if (signal2) {
            operation.reference_signal = SignalRef::direct(signal2->signal);
            operation.reference_offset
                = static_cast<std::uint32_t>(signal2->offset);
            operation.reference_selection = element_selection(signal2);
        }
        if ((signal1 && test_width != 1U)
            || (signal2 && signal2->width != 1U)) {
            report("FSIM-ELAB-VITAL-012",
                "VITAL skew check signals must be scalar", statement_span);
            valid = false;
        }
        operation.kind = in_phase
            ? VitalTimingCheckKind::in_phase_skew
            : VitalTimingCheckKind::out_phase_skew;
        operation.limits = {
            static_limit(in_phase ? "skews1s2riserise"
                                 : "skews1s2risefall",
                8U, std::numeric_limits<std::int64_t>::max(), 0U),
            static_limit(in_phase ? "skews2s1riserise"
                                 : "skews2s1risefall",
                9U, std::numeric_limits<std::int64_t>::max(), 1U),
            static_limit(in_phase ? "skews1s2fallfall"
                                 : "skews1s2fallrise",
                10U, std::numeric_limits<std::int64_t>::max(), 2U),
            static_limit(in_phase ? "skews2s1fallfall"
                                 : "skews2s1fallrise",
                11U, std::numeric_limits<std::int64_t>::max(), 3U),
        };
        check_enabled(12U);
        operation.x_on = static_bool("xon", 13U, true);
        operation.message_on = static_bool("msgon", 14U, true);
        operation.severity = severity(15U);
        operation.message = static_string("headermsg", 16U, "");
        operation.test_name = static_string("signal1name", 3U, "");
        operation.reference_name = static_string("signal2name", 6U, "");
        const auto trigger = signal_actual("trigger", 17U);
        if (trigger) {
            if (trigger->width != 1U) {
                report("FSIM-ELAB-VITAL-012",
                    "VITAL skew Trigger must be a scalar standard-logic signal",
                    statement_span);
                valid = false;
            } else {
                operation.trigger_signal = SignalRef::direct(trigger->signal);
                operation.trigger_selection = element_selection(trigger);
            }
        }
    }

    if (!valid || !violation) {
        return true;
    }
    if (test_width == 0U
        || test_width > std::numeric_limits<std::uint32_t>::max()) {
        report("FSIM-ELAB-VITAL-012",
            "VITAL timing test signal has no bounded executable width",
            statement_span);
        return true;
    }
    // One call, a vector test signal's elements included: the
    // std_logic_vector overload keeps each element's state and reports
    // them together (:10455-10610).
    operation.test_offset = static_cast<std::uint32_t>(test_offset);
    operation.test_width = static_cast<std::uint32_t>(test_width);
    operation.destination = *violation;
    operation.limit_registers = runtime_limits;
    process_.operations.emplace_back(std::move(operation));
    if (violation_element) {
        process_.operations.emplace_back(Insert { violation_element->first,
            violation_element->first, *violation,
            violation_element->second });
    }
    return true;
}

} // namespace fsim::elaboration
