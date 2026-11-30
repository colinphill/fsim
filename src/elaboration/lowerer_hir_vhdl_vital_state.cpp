// SPDX-License-Identifier: Apache-2.0
#include "lowerer_internal.hpp"
#include "lowerer_vhdl_vital_names.hpp"
#include "fsim/semantic/lookup_verify.hpp"

#include <array>
#include <cstdio>
#include <cctype>
#include <string_view>

namespace fsim::elaboration {
using namespace runtime::simir;
using namespace vital_detail;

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

std::optional<char> vital_state_symbol(
    const semantic::vhdl::Expression& expression)
{
    auto text = expression.decoded_string
        ? std::string_view { *expression.decoded_string }
        : std::string_view { expression.text };
    if (text.size() >= 3U && text.front() == '\'' && text.back() == '\'') {
        text.remove_prefix(1U);
        text.remove_suffix(1U);
    }
    if (text.size() != 1U) {
        return std::nullopt;
    }
    return text.front();
}

} // namespace

bool Lowerer::is_hir_vhdl_vital_state_table_call(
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
    // The VitalStateTable procedures and the signal VitalTruthTable
    // procedures (IEEE 1076.4-2000 :24144-24190) of VITAL_Primitives.
    const auto* const native = hir_vhdl_vital_native(statement_id);
    return native != nullptr
        && native->package_id
            == semantic::VhdlNativePackage::ieee_vital_primitives
        && (native->name == semantic::VhdlNativeName::vitalstatetable
            || native->name == semantic::VhdlNativeName::vitaltruthtable);
}

namespace {

// The VITAL_Primitives VitalError messages of the table procedures
// (IEEE 1076.4-2000 :12099-12104), both of severity WARNING (:12087-12088).
constexpr std::string_view vital_truth_table_result_small {
    "VitalTruthTable: Result of Truth/State table has too many elements."
};
constexpr std::string_view vital_truth_table_result_large {
    "VitalTruthTable: Result of Truth/State table has too few elements."
};

} // namespace

bool Lowerer::lower_hir_vhdl_vital_state_table_call(
    const semantic::StatementId statement_id)
{
    if (!is_hir_vhdl_vital_state_table_call(statement_id)) {
        return false;
    }
    if (const auto* const native = hir_vhdl_vital_native(statement_id);
        native != nullptr
        && native->name == semantic::VhdlNativeName::vitaltruthtable) {
        // The signal VitalTruthTable procedures (:24144-24190).
        const auto truth_table_call = [&]() -> bool {
            const auto statement = specialized_hir_unit_->find_statement(
                statement_id);
            if (!statement || statement->vhdl == nullptr) {
                return false;
            }
            const auto& source = *statement->vhdl;
            const auto statement_span = hir_source_span(source.source);
            // Result, TruthTable, DataIn by the formal each actual is associated
            // with (4.2.2.1, 6.5.7.1): the typing's resolved positions, else the
            // actual's own position when it is positional.
            std::array<std::optional<semantic::ExpressionId>, 3U> bound;
            const bool resolved = source.resolved_formals.size()
                == source.procedure_arguments.size();
            for (std::size_t index { }; index < source.procedure_arguments.size();
                 ++index) {
                const auto& association = source.procedure_arguments[index];
                std::optional<std::size_t> position;
                if (resolved
                    && source.resolved_formals[index] != semantic::vhdl::no_formal) {
                    position = source.resolved_formals[index];
                } else if (!association.formal) {
                    position = index;
                }
                if (!position || *position >= bound.size() || bound[*position]) {
                    vital_actual_gap("Lowerer::lower_hir_vhdl_vital_state_table_call");
                    report("FSIM-ELAB-HIR-001",
                        "VitalTruthTable has an unknown, duplicate, or misplaced "
                        "actual",
                        hir_source_span(association.source));
                    return true;
                }
                bound[*position] = association.actual;
            }
            if (!bound[0] || !bound[1] || !bound[2]) {
                vital_actual_gap("Lowerer::lower_hir_vhdl_vital_state_table_call");
                report("FSIM-ELAB-HIR-001",
                    "VitalTruthTable is missing its Result, TruthTable, or DataIn "
                    "actual",
                    statement_span);
                return true;
            }
            // Result: a whole signal of the overload's type (std_logic or
            // std_logic_vector), the overload being the callee's declared one.
            const auto signal_binding = [&](const semantic::ExpressionId actual)
                -> std::optional<HirRuntimeBinding> {
                if (const auto direct = hir_direct_signal_binding(actual)) {
                    return direct;
                }
                const auto declaration = hir_target_declaration(actual);
                return declaration
                    ? hir_runtime_binding(*declaration, hir_process_scope_, true)
                    : std::nullopt;
            };
            const auto result_binding = signal_binding(*bound[0]);
            const auto result_expression = specialized_hir_unit_->find_expression(
                *bound[0]);
            if (!result_binding || !result_binding->signal
                || result_binding->domain != frontend::ValueDomain::Logic9
                || result_binding->width == 0U || !result_expression
                || result_expression->vhdl == nullptr
                || result_expression->vhdl->kind
                    != semantic::vhdl::ExpressionKind::name) {
                report("FSIM-ELAB-VITAL-004",
                    "VitalTruthTable Result must be a whole standard-logic signal",
                    hir_expression_span(*bound[0], statement_span));
                return true;
            }
            std::optional<bool> scalar_result;
            if (source.resolved_procedure) {
                const auto procedure = specialized_hir_unit_->find_declaration(
                    *source.resolved_procedure);
                const auto formal = procedure && procedure->vhdl != nullptr
                        && procedure->vhdl->callable
                        && !procedure->vhdl->callable->formals.empty()
                    ? specialized_hir_unit_->find_declaration(
                          procedure->vhdl->callable->formals.front())
                    : std::nullopt;
                if (formal && formal->vhdl != nullptr && formal->vhdl->subtype) {
                    if (const auto* const type = hir_vhdl_vital_stored_type_native(
                            *formal->vhdl->subtype, formal->vhdl->scope)) {
                        scalar_result = type->package_id
                                == semantic::VhdlNativePackage::ieee_std_logic_1164
                            && type->name == semantic::VhdlNativeName::std_logic;
                    }
                }
            }
            if (!scalar_result) {
                report("FSIM-ELAB-VITAL-008",
                    "VitalTruthTable call does not resolve to its std_logic or "
                    "std_logic_vector Result overload",
                    statement_span);
                return true;
            }
            // DataIn is a signal formal: the call reads its value (and a concurrent
            // call waits on it, 11.4).
            if (const auto data_binding = signal_binding(*bound[2]);
                data_binding && data_binding->signal) {
                record_implicit_signal_dependency(*data_binding->signal);
            }
            // TempResult := VitalTruthTable (TruthTable, DataIn), the vector
            // function of ActResLen elements (:24155, :24178).
            const auto temporary = lower_hir_vhdl_vital_truth_table_value(
                bound[1], bound[2], false, 0U, statement_span);
            if (!temporary) {
                return true;
            }
            const auto actual_length = register_width(*temporary);
            const auto warn = [&](const std::string_view message) {
                const auto never = load_constant(unsigned_value(0U, 1U),
                    frontend::ValueDomain::Boolean);
                process_.operations.emplace_back(Assert { never,
                    InternedString { std::string { message } },
                    AssertionSeverity::warning,
                    runtime_source_location(statement_span) });
            };
            if (*scalar_result) {
                // IF 1 < ActResLen: ErrTabResLrg; Result <= TempResult(0), the
                // rightmost output column (:24180-24188).
                if (actual_length > 1U) {
                    warn(vital_truth_table_result_large);
                }
                auto element = *temporary;
                if (actual_length > 1U) {
                    element = allocate_register(1U, frontend::ValueDomain::Logic9);
                    process_.operations.emplace_back(
                        Extract { element, *temporary, 0U, 1U });
                }
                process_.operations.emplace_back(
                    WriteUpdate { *result_binding->signal, element });
                return true;
            }
            // ResLeng against ActResLen: ErrTabResSml / ErrTabResLrg, then
            // Result <= TempResult, whose lengths must match (10.5.2.2, 14.7.3.1:
            // a run-time error otherwise) (:24157-24165).
            const auto result_length = result_binding->width;
            if (result_length > actual_length) {
                warn(vital_truth_table_result_small);
            } else if (result_length < actual_length) {
                warn(vital_truth_table_result_large);
            }
            if (result_length != actual_length) {
                process_.operations.emplace_back(Report {
                    "VHDL value length does not match the length of its target",
                    runtime::simir::AssertionSeverity::failure,
                    runtime_source_location(statement_span),
                    runtime::simir::RunTimeCheck::length,
                });
                process_.operations.emplace_back(Halt { false });
                return true;
            }
            process_.operations.emplace_back(
                WriteUpdate { *result_binding->signal, *temporary });
            return true;
        };
        return truth_table_call();
    }
    const auto statement = specialized_hir_unit_->find_statement(
        statement_id);
    if (!statement || statement->vhdl == nullptr) {
        return false;
    }
    const auto& source = *statement->vhdl;
    const auto statement_span = hir_source_span(source.source);

    bool valid = true;
    const auto actuals = collect_hir_vital_actuals(source.procedure_arguments,
        "FSIM-ELAB-VITAL-013", "VITAL state table", valid);
    for (const auto& [formal, expression_id] : actuals.named) {
        if (formal != "result" && formal != "previousdatain"
            && formal != "statetable" && formal != "datain"
            && formal != "numstates") {
            report("FSIM-ELAB-VITAL-013",
                "VitalStateTable has no formal parameter '" + formal + "'",
                hir_expression_span(expression_id, statement_span));
            valid = false;
        }
    }
    const auto binding = [&](const semantic::ExpressionId expression_id,
                             const bool require_storage)
        -> std::optional<HirRuntimeBinding> {
        if (const auto direct = hir_direct_signal_binding(expression_id)) {
            return direct;
        }
        const auto declaration = hir_target_declaration(expression_id);
        return declaration
            ? hir_runtime_binding(
                  *declaration, hir_process_scope_, require_storage)
            : std::nullopt;
    };

    const auto result_expression = actuals.find("result", 0U);
    const auto result_binding = result_expression
        ? binding(*result_expression, true)
        : std::nullopt;
    if (!result_binding
        || (!result_binding->local && !result_binding->signal)) {
        report("FSIM-ELAB-VITAL-014",
            "VitalStateTable Result requires a writable variable or signal",
            result_expression
                ? hir_expression_span(*result_expression, statement_span)
                : statement_span);
        return true;
    }
    const bool variable_profile = result_binding->local.has_value();
    if (result_binding->domain != frontend::ValueDomain::Logic9
        || result_binding->width == 0U) {
        report("FSIM-ELAB-VITAL-014",
            "VitalStateTable Result must have a concrete standard-logic width",
            hir_expression_span(*result_expression, statement_span));
        return true;
    }
    const auto result_width = result_binding->width;
    auto result_register = result_binding->local.value_or(RegisterId { });
    if (!variable_profile) {
        result_register = allocate_register(
            result_width, frontend::ValueDomain::Logic9);
        process_.operations.emplace_back(
            ReadSignal { result_register, *result_binding->signal });
    }

    const auto previous_expression = variable_profile
        ? actuals.find("previousdatain", 1U)
        : std::nullopt;
    auto table_expression = actuals.find(
        "statetable", variable_profile ? 2U : 1U);
    const auto data_expression = actuals.find(
        "datain", variable_profile ? 3U : 2U);
    const auto states_expression = actuals.find(
        "numstates", variable_profile ? 4U : 3U);
    const auto maximum_actuals = variable_profile ? 5U : 4U;
    if (actuals.positional.size() > maximum_actuals) {
        report("FSIM-ELAB-VITAL-013",
            "VitalStateTable has too many positional actuals",
            statement_span);
        valid = false;
    }
    if (!table_expression || !data_expression
        || (variable_profile && !previous_expression)) {
        report("FSIM-ELAB-VITAL-013",
            "VitalStateTable is missing a required table, data, or state actual",
            statement_span);
        return true;
    }
    // A table actual naming a constant stands for its value.
    if (const auto declaration
        = hir_referenced_declaration(*table_expression)) {
        if (const auto initializer = hir_constant_initializer(*declaration)) {
            table_expression = *initializer;
        }
    }
    const auto table = specialized_hir_unit_->find_expression(
        *table_expression);
    if (!table || table->vhdl == nullptr
        || table->vhdl->kind != semantic::vhdl::ExpressionKind::aggregate
        || table->vhdl->operands.empty()) {
        report("FSIM-ELAB-VITAL-015",
            "VitalStateTable requires a nonempty static two-dimensional table",
            hir_expression_span(*table_expression, statement_span));
        return true;
    }

    std::size_t data_width { };
    std::optional<SignalId> data_signal;
    std::optional<RegisterId> data_register;
    if (variable_profile) {
        const auto data_view = specialized_hir_unit_->find_expression(
            *data_expression);
        const auto* const data_source = data_view ? &*data_view : nullptr;
        const auto null_string = data_source
            && data_source->vhdl != nullptr
            && data_source->vhdl->kind
                == semantic::vhdl::ExpressionKind::string_literal
            && data_source->vhdl->decoded_string
            && data_source->vhdl->decoded_string->empty();
        const auto width = null_string
            ? std::optional<std::size_t> { 0U }
            : hir_expression_width(*data_expression, hir_process_scope_);
        if (!width) {
            report("FSIM-ELAB-VITAL-014",
                "VitalStateTable DataIn requires a concrete vector width",
                hir_expression_span(*data_expression, statement_span));
            return true;
        }
        data_width = *width;
        if (data_width != 0U) {
            // DataIn is a STD_LOGIC_VECTOR formal; an aggregate actual takes
            // that type (IEEE 1076-2008 9.3.3.1, IEEE 1076.4 7.3.3).
            semantic::vhdl::SubtypeIndication data_type;
            data_type.provided_type
                = semantic::vhdl::ProvidedType::std_logic_vector;
            data_type.type_mark.spelling = std::string {
                semantic::vhdl_provided_type_name(data_type.provided_type) };
            data_type.builtin_type = semantic::vhdl::BuiltinTypeIdentity::
                ieee_std_logic_1164_std_logic_vector;
            data_type.domain = semantic::vhdl::ValueDomain::logic9;
            data_type.unconstrained = true;
            data_type.executable_width = data_width;
            data_register = lower_hir_expression(*data_expression, data_width,
                frontend::SystemVerilogScalarKind::None, &data_type);
            // A string literal of type STD_LOGIC_VECTOR (the formal's type,
            // IEEE 1076-2019 9.3.2) is lowered by its characters alone, so
            // "01" arrives in the two-state domain (lower_hir_expression_impl
            // string_literal branch ignores the context type). Its element
            // type is STD_ULOGIC: every character it carries ('0' or '1'
            // when two-state; any other literal is already nine-valued)
            // keeps its value in the nine-value domain.
            if (data_register && data_source != nullptr
                && data_source->vhdl != nullptr
                && data_source->vhdl->kind
                    == semantic::vhdl::ExpressionKind::string_literal
                && register_domain(*data_register)
                    == frontend::ValueDomain::Bit2) {
                const auto promoted = allocate_register(
                    data_width, frontend::ValueDomain::Logic9);
                process_.operations.emplace_back(
                    CopyRegister { promoted, *data_register });
                data_register = promoted;
            }
            if (!data_register
                || register_domain(*data_register)
                    != frontend::ValueDomain::Logic9) {
                report("FSIM-ELAB-VITAL-014",
                    "VitalStateTable DataIn must be a standard-logic vector",
                    hir_expression_span(*data_expression, statement_span));
                return true;
            }
        }
    } else {
        const auto data_binding = binding(*data_expression, false);
        if (!data_binding || !data_binding->signal) {
            report("FSIM-ELAB-VITAL-014",
                "the signal VitalStateTable profile requires a signal DataIn",
                hir_expression_span(*data_expression, statement_span));
            return true;
        }
        if (data_binding->domain != frontend::ValueDomain::Logic9) {
            report("FSIM-ELAB-VITAL-014",
                "VitalStateTable DataIn must be a standard-logic vector",
                hir_expression_span(*data_expression, statement_span));
            return true;
        }
        data_width = data_binding->width;
        data_signal = data_binding->signal;
        if (data_width != 0U) {
            data_register = allocate_register(
                data_width, frontend::ValueDomain::Logic9);
            process_.operations.emplace_back(
                ReadSignal { *data_register, *data_signal });
        }
        record_implicit_signal_dependency(*data_signal);
    }

    std::size_t num_states = result_width == 1U ? 1U : 0U;
    if (states_expression) {
        const auto value = hir_constant_integer(*states_expression);
        if (!value || *value < 0) {
            report("FSIM-ELAB-VITAL-015",
                "VitalStateTable NumStates must be a static natural value",
                hir_expression_span(*states_expression, statement_span));
            valid = false;
        } else {
            num_states = static_cast<std::size_t>(*value);
        }
    } else if (result_width != 1U) {
        report("FSIM-ELAB-VITAL-013",
            "the vector VitalStateTable profile requires NumStates",
            statement_span);
        valid = false;
    }
    if (num_states > result_width) {
        report("FSIM-ELAB-VITAL-015",
            "VitalStateTable NumStates exceeds the Result width",
            statement_span);
        valid = false;
    }

    std::optional<RegisterId> previous_register;
    auto previous_width = data_width;
    // PreviousDataIn shorter than DataIn is the run-time error ErrVctLng of
    // the body (IEEE 1076.4-2000 VitalStateTable, :17813-17818), not a
    // static one: ERROR "VitalStateTable: Vector (array) lengths not equal.
    // PreviousDataIn<DataIn" and Result becomes all 'X'.
    bool previous_too_short { };
    if (variable_profile) {
        const auto previous_binding = binding(*previous_expression, true);
        if (!previous_binding || !previous_binding->local
            || previous_binding->domain != frontend::ValueDomain::Logic9) {
            report("FSIM-ELAB-VITAL-014",
                "VitalStateTable PreviousDataIn must be a writable "
                "standard-logic vector",
                hir_expression_span(*previous_expression, statement_span));
            return true;
        }
        previous_too_short = previous_binding->width < data_width;
        previous_register = previous_binding->local;
        previous_width = previous_binding->width;
    } else if (data_width != 0U) {
        previous_register = allocate_register(
            data_width, frontend::ValueDomain::Logic9);
        process_.operations.emplace_back(
            SignalLastValue { *previous_register, *data_signal });
    }
    if (!valid) {
        return true;
    }
    if (previous_too_short) {
        const auto never = load_constant(unsigned_value(0U, 1U),
            frontend::ValueDomain::Boolean);
        process_.operations.emplace_back(Assert { never,
            InternedString { std::string {
                "VitalStateTable: Vector (array) lengths not equal. "
                "PreviousDataIn<DataIn" } },
            AssertionSeverity::error, runtime_source_location(statement_span) });
        const auto unknown = allocate_register(
            result_width, frontend::ValueDomain::Logic9);
        runtime::PackedLogic4 packed(result_width);
        packed.fill(runtime::Logic9::x);
        process_.operations.emplace_back(
            LoadConstant { unknown, std::move(packed) });
        process_.operations.emplace_back(
            CopyRegister { result_register, unknown });
        return true;
    }

    const auto bool_constant = [&](const bool value) {
        const auto result = load_constant(unsigned_value(value ? 1U : 0U, 1U),
            frontend::ValueDomain::Boolean);
        return result;
    };
    const auto logic_constant = [&](const runtime::Logic9 value) {
        const auto result = allocate_register(
            1U, frontend::ValueDomain::Logic9);
        runtime::PackedLogic4 packed(1U);
        packed.fill(value);
        process_.operations.emplace_back(
            LoadConstant { result, std::move(packed) });
        return result;
    };
    const auto is_state = [&](const RegisterId value,
                              const runtime::Logic9 state) {
        const auto result = allocate_register(
            1U, frontend::ValueDomain::Boolean);
        process_.operations.emplace_back(Binary {
            BinaryOperator::case_equal, result, value,
            logic_constant(state) });
        return result;
    };
    const auto combine = [&](const BinaryOperator operation,
                             const RegisterId left,
                             const RegisterId right) {
        const auto result = allocate_register(
            1U, frontend::ValueDomain::Boolean);
        process_.operations.emplace_back(
            Binary { operation, result, left, right });
        return result;
    };
    const auto either = [&](const RegisterId left, const RegisterId right) {
        return combine(BinaryOperator::bit_or, left, right);
    };
    const auto both = [&](const RegisterId left, const RegisterId right) {
        return combine(BinaryOperator::bit_and, left, right);
    };
    const auto inverted = [&](const RegisterId value) {
        const auto result = allocate_register(
            1U, frontend::ValueDomain::Boolean);
        process_.operations.emplace_back(UnaryNot { result, value });
        return result;
    };
    const auto bit = [&](const RegisterId value, const std::size_t width,
                         const std::size_t left_index) {
        const auto result = allocate_register(
            1U, frontend::ValueDomain::Logic9);
        process_.operations.emplace_back(Extract { result, value,
            static_cast<std::uint32_t>(width - 1U - left_index), 1U });
        return result;
    };
    const auto x01_classes = [&](const RegisterId value) {
        const auto zero = either(
            is_state(value, runtime::Logic9::zero),
            is_state(value, runtime::Logic9::l));
        const auto one = either(
            is_state(value, runtime::Logic9::one),
            is_state(value, runtime::Logic9::h));
        return std::array<RegisterId, 3U> {
            inverted(either(zero, one)), zero, one
        };
    };
    // To_X01 of one element: L and 0 -> 0, H and 1 -> 1, anything else X.
    const auto x01_value = [&](const RegisterId value) {
        const auto classes = x01_classes(value);
        const auto one_or_x = allocate_register(
            1U, frontend::ValueDomain::Logic9);
        process_.operations.emplace_back(ConditionalSelect { one_or_x,
            classes[2], logic_constant(runtime::Logic9::one),
            logic_constant(runtime::Logic9::x) });
        const auto result = allocate_register(
            1U, frontend::ValueDomain::Logic9);
        process_.operations.emplace_back(ConditionalSelect { result,
            classes[1], logic_constant(runtime::Logic9::zero), one_or_x });
        return result;
    };
    const auto symbol_match = [&](const char symbol,
                                  const RegisterId previous,
                                  const RegisterId current,
                                  const bool state_column)
        -> std::optional<RegisterId> {
        const auto before = x01_classes(previous);
        const auto after = x01_classes(current);
        if (symbol == '-') {
            return bool_constant(true);
        }
        if (symbol == 'X') {
            return after[0];
        }
        if (symbol == '0') {
            return after[1];
        }
        if (symbol == '1') {
            return after[2];
        }
        if (symbol == 'B') {
            return either(after[1], after[2]);
        }
        if (state_column) {
            return std::nullopt;
        }
        if (symbol == 'S') {
            return either(both(before[1], after[1]),
                both(before[2], after[2]));
        }
        static constexpr std::array<char, 16U> edges {
            '/', '\\', 'P', 'N', 'r', 'f', 'p', 'n',
            'R', 'F', '^', 'v', 'E', 'A', 'D', '*'
        };
        const auto found = std::ranges::find(edges, symbol);
        if (found == edges.end()) {
            return std::nullopt;
        }
        const auto ordinal = static_cast<unsigned>(
            std::distance(edges.begin(), found));
        constexpr std::array<std::array<std::uint16_t, 3U>, 3U> masks { {
            { { 0U, 0xDA08U, 0xB504U } },
            { { 0xA150U, 0U, 0x8145U } },
            { { 0xC2A0U, 0x828AU, 0U } },
        } };
        auto match = bool_constant(false);
        for (std::size_t old_class { }; old_class < 3U; ++old_class) {
            for (std::size_t new_class { }; new_class < 3U; ++new_class) {
                if ((masks[old_class][new_class]
                        & (std::uint16_t { 1U } << ordinal))
                    != 0U) {
                    match = either(match,
                        both(before[old_class], after[new_class]));
                }
            }
        }
        return match;
    };

    std::vector<RegisterId> outputs(
        result_width, logic_constant(runtime::Logic9::x));
    // A matched row whose output portion holds a symbol StateTableOutMap maps
    // to '-' (an edge symbol, 'B'; body :18245-18249) is the run-time error
    // ErrOutSym of StateOutputX01Z (:18955-18968): ERROR "VitalStateTable:
    // Illegal symbol in the output portion of a Truth/State table." with the
    // symbol, and the whole result is 'X' (:19045-19075). Rows in table order
    // are matched first-to-last, so the error is raised only when this row is
    // the one that matched (no earlier row matched).
    // An input column holding 'Z' (ValidStateTableInput) or a present-state
    // column holding a symbol other than X, 0, 1, -, B (ValidStateTableState)
    // is the run-time error ErrInpSym / ErrStaSym of StateMatch
    // (:18980-19017): ERROR "VitalStateTable: Illegal symbol in the input
    // portion of a Truth/State table." / "... in the state portion of a State
    // table." with the symbol, raised when the search reaches that column
    // (every earlier column of the row matched, no earlier row matched). The
    // row then does not match and the search goes on with the next row
    // (StateTableLookUp exits RowLoop before testing Err, :19095-19098).
    struct RowErrors {
        RegisterId row_match;
        char bad_output { };
        std::optional<RegisterId> symbol_reached;
        char bad_symbol { };
        bool state_symbol { };
    };
    std::vector<RowErrors> rows;  // in reverse table order
    for (auto row_id = table->vhdl->operands.rbegin();
         row_id != table->vhdl->operands.rend(); ++row_id) {
        const auto row = specialized_hir_unit_->find_expression(*row_id);
        const auto required_width = data_width + num_states + result_width;
        if (!row || row->vhdl == nullptr
            || row->vhdl->kind != semantic::vhdl::ExpressionKind::aggregate
            || row->vhdl->operands.size() != required_width) {
            report("FSIM-ELAB-VITAL-015",
                "each VitalStateTable row must contain DataIn, "
                "present-state, and Result symbols with exact profile widths",
                row && row->vhdl != nullptr
                    ? hir_source_span(row->vhdl->source)
                    : hir_expression_span(*row_id, statement_span));
            return true;
        }
        auto row_match = bool_constant(true);
        RowErrors errors;
        for (std::size_t column { }; column < data_width; ++column) {
            const auto symbol_expression
                = specialized_hir_unit_->find_expression(
                    row->vhdl->operands[column]);
            const auto symbol = symbol_expression
                    && symbol_expression->vhdl != nullptr
                ? vital_state_symbol(*symbol_expression->vhdl)
                : std::nullopt;
            if (symbol && *symbol == 'Z') {
                errors.symbol_reached = row_match;
                errors.bad_symbol = 'Z';
                break;
            }
            if (!symbol) {
                report("FSIM-ELAB-VITAL-016",
                    "a VitalStateTable input column symbol must be a static "
                    "VitalStateSymbolType literal",
                    hir_expression_span(
                        row->vhdl->operands[column], statement_span));
                return true;
            }
            const auto matched = symbol_match(*symbol,
                bit(*previous_register, previous_width, column),
                bit(*data_register, data_width, column), false);
            if (!matched) {
                report("FSIM-ELAB-VITAL-016",
                    "a VitalStateTable input column contains an invalid state "
                    "symbol",
                    hir_expression_span(
                        row->vhdl->operands[column], statement_span));
                return true;
            }
            row_match = both(row_match, *matched);
        }
        for (std::size_t column { };
             column < num_states && !errors.symbol_reached; ++column) {
            const auto table_column = data_width + column;
            const auto symbol_expression
                = specialized_hir_unit_->find_expression(
                    row->vhdl->operands[table_column]);
            const auto symbol = symbol_expression
                    && symbol_expression->vhdl != nullptr
                ? vital_state_symbol(*symbol_expression->vhdl)
                : std::nullopt;
            if (symbol && *symbol != 'X' && *symbol != '0' && *symbol != '1'
                && *symbol != '-' && *symbol != 'B') {
                errors.symbol_reached = row_match;
                errors.bad_symbol = *symbol;
                errors.state_symbol = true;
                break;
            }
            const auto current = bit(result_register, result_width, column);
            const auto matched = symbol
                ? symbol_match(*symbol, current, current, true)
                : std::nullopt;
            if (!matched) {
                report("FSIM-ELAB-VITAL-016",
                    "a VitalStateTable present-state column requires a static "
                    "VitalStateSymbolType literal",
                    hir_expression_span(
                        row->vhdl->operands[table_column], statement_span));
                return true;
            }
            row_match = both(row_match, *matched);
        }
        if (errors.symbol_reached) {
            row_match = bool_constant(false);
        }
        // The first illegal output symbol, the rightmost column first (k = 0
        // is the last column of the row, body :19062-19070).
        char bad_output { };
        for (std::size_t k { }; k < result_width && bad_output == 0; ++k) {
            const auto table_column = data_width + num_states
                + (result_width - 1U - k);
            const auto symbol_expression
                = specialized_hir_unit_->find_expression(
                    row->vhdl->operands[table_column]);
            const auto symbol = symbol_expression
                    && symbol_expression->vhdl != nullptr
                ? vital_state_symbol(*symbol_expression->vhdl)
                : std::nullopt;
            if (!symbol) {
                report("FSIM-ELAB-VITAL-016",
                    "a VitalStateTable output column requires X, 0, 1, -, Z, "
                    "or S",
                    hir_expression_span(
                        row->vhdl->operands[table_column], statement_span));
                return true;
            }
            if (*symbol != 'X' && *symbol != '0' && *symbol != '1'
                && *symbol != '-' && *symbol != 'Z' && *symbol != 'S') {
                bad_output = *symbol;
            }
        }
        errors.row_match = row_match;
        errors.bad_output = bad_output;
        rows.push_back(errors);
        for (std::size_t output { }; output < result_width; ++output) {
            const auto table_column = data_width + num_states + output;
            const auto symbol_expression
                = specialized_hir_unit_->find_expression(
                    row->vhdl->operands[table_column]);
            const auto symbol = symbol_expression
                    && symbol_expression->vhdl != nullptr
                ? vital_state_symbol(*symbol_expression->vhdl)
                : std::nullopt;
            RegisterId value { };
            if (bad_output != 0) {
                value = logic_constant(runtime::Logic9::x);
            } else if (symbol && *symbol == 'X') {
                value = logic_constant(runtime::Logic9::x);
            } else if (symbol && *symbol == '0') {
                value = logic_constant(runtime::Logic9::zero);
            } else if (symbol && *symbol == '1') {
                value = logic_constant(runtime::Logic9::one);
            } else if (symbol && *symbol == 'Z') {
                value = logic_constant(runtime::Logic9::z);
            } else if (symbol && *symbol == '-') {
                // StateTableOutMap maps '-' to 'X' (body :18245-18249).
                value = logic_constant(runtime::Logic9::x);
            } else if (symbol && *symbol == 'S') {
                // 'S' maps to 'W', which StateOutputX01Z (:18937-18954)
                // turns into To_X01Z(PrevOut); PrevOut is the present state
                // already converted by To_X01 (:24209-24211).
                value = x01_value(bit(result_register, result_width, output));
            } else {
                report("FSIM-ELAB-VITAL-016",
                    "a VitalStateTable output column requires X, 0, 1, -, Z, "
                    "or S",
                    hir_expression_span(
                        row->vhdl->operands[table_column], statement_span));
                return true;
            }
            const auto selected = allocate_register(
                1U, frontend::ValueDomain::Logic9);
            process_.operations.emplace_back(ConditionalSelect {
                selected, row_match, value, outputs[output] });
            outputs[output] = selected;
        }
    }

    {
        // Forward table order: a row's error is raised when it matches and no
        // earlier row did.
        // Every row counts: a valid row that matched ends the search too.
        auto earlier_matched = bool_constant(false);
        for (auto row = rows.rbegin(); row != rows.rend(); ++row) {
            if (row->symbol_reached) {
                const auto selected = both(*row->symbol_reached,
                    inverted(earlier_matched));
                process_.operations.emplace_back(Assert {
                    inverted(selected),
                    InternedString { std::string { row->state_symbol
                            ? "VitalStateTable: Illegal symbol in the state "
                              "portion of a State table."
                            : "VitalStateTable: Illegal symbol in the input "
                              "portion of a Truth/State table." }
                        + row->bad_symbol },
                    AssertionSeverity::error,
                    runtime_source_location(statement_span) });
            }
            if (row->bad_output != 0) {
                const auto selected = both(row->row_match,
                    inverted(earlier_matched));
                process_.operations.emplace_back(Assert {
                    inverted(selected),
                    InternedString { std::string {
                        "VitalStateTable: Illegal symbol in the output portion "
                        "of a Truth/State table." }
                        + row->bad_output },
                    AssertionSeverity::error,
                    runtime_source_location(statement_span) });
            }
            earlier_matched = either(earlier_matched, row->row_match);
        }
    }
    auto evaluated = outputs.front();
    if (result_width > 1U) {
        evaluated = allocate_register(
            result_width, frontend::ValueDomain::Logic9);
        process_.operations.emplace_back(Concatenate { evaluated,
            std::move(outputs), static_cast<std::uint32_t>(result_width) });
    }
    if (variable_profile) {
        process_.operations.emplace_back(
            CopyRegister { result_register, evaluated });
        // PrevDataAlias(0 TO InputSize - 1) := To_X01(DataIn) and
        // PreviousDataIn := PrevDataAlias, itself To_X01(PreviousDataIn)
        // elsewhere (body :24209-24251): the whole vector is stored
        // converted.
        if (previous_width != 0U) {
            std::vector<RegisterId> converted;
            converted.reserve(previous_width);
            for (std::size_t column { }; column < previous_width; ++column) {
                converted.push_back(column < data_width
                        ? x01_value(bit(*data_register, data_width, column))
                        : x01_value(bit(
                              *previous_register, previous_width, column)));
            }
            auto stored = converted.front();
            if (previous_width > 1U) {
                stored = allocate_register(
                    previous_width, frontend::ValueDomain::Logic9);
                process_.operations.emplace_back(Concatenate { stored,
                    std::move(converted),
                    static_cast<std::uint32_t>(previous_width) });
            }
            process_.operations.emplace_back(
                CopyRegister { *previous_register, stored });
        }
    } else {
        process_.operations.emplace_back(
            WriteUpdate { *result_binding->signal, evaluated });
    }
    return true;
}

} // namespace fsim::elaboration
