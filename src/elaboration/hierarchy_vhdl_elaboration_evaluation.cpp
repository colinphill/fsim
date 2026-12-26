// SPDX-License-Identifier: Apache-2.0
// Elaboration-time evaluation of VHDL expressions that do not fold
// statically, such as a signal's initial value given by a function with
// loops (IEEE 1076-2008 14.4.2.5, 6.4.2.3): the expression is lowered into
// a one-shot program and run by the SimIR interpreter against the objects
// elaborated so far.
#include "hierarchy_builder_internal.hpp"
#include "lowerer_internal.hpp"
#include "fsim/runtime/simir_interpreter.hpp"
#include "fsim/support/stack_growth.hpp"
#include "../runtime/simir_operation_list_sharing.hpp"

#include <algorithm>
#include <cstdint>
#include <exception>
#include <stdexcept>
#include <iostream>
#include <map>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <tuple>
#include <typeinfo>
#include <unordered_map>
#include <utility>
#include <vector>

namespace fsim::elaboration {
namespace {

// Whether the failed `check` of `instruction` of `operations` (the calls
// `call_sites` active, outermost first) converts the value the program
// writes into the subtype of the signal it initializes (10.6.2.1,
// 14.4.2.5): a shaped value's conversion (to_packed, to_result) whose
// result the program writes to a signal, or the conversion of a function's
// returned value into the result its call's context gave it, climbed as
// statement_source climbs it (F-K-V178) to a call the program makes, when
// no other call follows it before the program's Halt. A check of another operation
// (an operator's operands, a body's own statement) is not the value's.
bool vhdl_value_conversion(const runtime::simir::OperationList& operations,
    const runtime::simir::InstructionIndex instruction,
    const std::span<const runtime::simir::InstructionIndex> call_sites,
    const runtime::simir::RunTimeCheck check)
{
    using runtime::simir::Call;
    using runtime::simir::VhdlShaped;
    using runtime::simir::VhdlShapedOperation;
    using runtime::simir::Halt;
    using runtime::simir::WriteBlocking;
    using runtime::simir::WriteUpdate;
    auto at = instruction;
    auto callers = call_sites.size();
    while (callers != 0U
        && runtime::simir::result_conversion(operations, at, check)) {
        at = call_sites[--callers];
    }
    if (callers != 0U || at >= operations.size()) {
        return false;
    }
    const auto operation = operations.expanded(at);
    const auto* const shaped = operation_get_if<VhdlShaped>(&operation);
    // A call of a body, or an invocation of a shared program (gate BF P1).
    const auto calls = [](const runtime::simir::Operation& candidate) {
        return operation_get_if<Call>(&candidate) != nullptr
            || operation_get_if<runtime::simir::InvokeSubprogram>(&candidate)
            != nullptr;
    };
    const bool call = calls(operation);
    if (!call
        && (shaped == nullptr
            || (shaped->operation != VhdlShapedOperation::to_packed
                && shaped->operation != VhdlShapedOperation::to_result))) {
        return false;
    }
    // The program's own operations end at its Halt (the bodies it calls
    // follow).
    for (auto index = std::size_t { at } + 1U;
         index < operations.size(); ++index) {
        const auto later = operations.expanded(index);
        if (calls(later)) {
            return false;
        }
        if (operation_get_if<Halt>(&later) != nullptr) {
            return call;
        }
        if (shaped == nullptr) {
            continue;
        }
        if (const auto* const write = operation_get_if<WriteBlocking>(&later);
            write != nullptr && write->source == shaped->value) {
            return true;
        }
        if (const auto* const write = operation_get_if<WriteUpdate>(&later);
            write != nullptr && write->source == shaped->value) {
            return true;
        }
    }
    return false;
}

void trace_evaluation(const std::string_view stage, const std::string_view detail)
{
    if (elaboration_detail::trace_lowering_failures()) {
        std::cerr << "[fsim-hir-lower] vhdl-elaboration-evaluation " << stage
                  << ": " << detail << '\n';
    }
}

// The one-shot program reads the values elaborated so far. A resolved or
// converted signal's resolver and conversion programs run in the design's
// own processes, which this interpreter does not have.
void add_elaboration_signals(runtime::simir::Interpreter& interpreter,
    const std::vector<runtime::simir::Signal>& signals)
{
    for (const auto& signal : signals) {
        if (!signal.vhdl_resolver && signal.vhdl_conversion_drivers.empty()) {
            static_cast<void>(interpreter.add_signal(signal));
            continue;
        }
        auto value = signal;
        value.vhdl_resolver.reset();
        value.vhdl_conversion_drivers.clear();
        static_cast<void>(interpreter.add_signal(std::move(value)));
    }
}

// Whether a one-shot program's value depends only on its operations and
// the values of the signals it names: it covers nothing and reads no
// container object or string, which the run takes from the whole design.
// A report or assertion does not prevent it: the same program on the same
// values reports the same, so a hit issues the reports its run collected
// again (issue_compiled_vhdl_elaboration_reports), and a run whose reports
// are not collected (no report hook) drops them as a hit does (F-K-V174P:
// refusing such programs re-ran every instance's ROM initializer).
bool elaboration_program_memoizable(const runtime::simir::Process& process)
{
    using namespace runtime::simir;
    if (process.string_register_count != 0U) {
        trace_evaluation("memo", "string registers");
        return false;
    }
    // Its operations compare structurally, invocations of the design's
    // shared subprogram programs included (REPLAN R4: the memo compares the
    // programs it reaches by id, their signals by the renamed sequence).
    using operation_list_detail::ShareAccess;
    if (const auto refused = std::ranges::find_if(process.operations,
            [](const Operation& operation) {
                return !ShareAccess::comparable_operation(operation);
            });
        refused != process.operations.end()) {
        if (elaboration_detail::trace_lowering_failures()) {
            visit_operation([](const auto& value) {
                trace_evaluation("memo",
                    std::string { "operation without a structural comparison " }
                        + typeid(value).name());
            }, *refused);
        }
        return false;
    }
    if (std::ranges::any_of(process.operations,
            [](const Operation& operation) {
                const auto* const invoke
                    = operation_get_if<InvokeSubprogram>(&operation);
                // A program bound to container objects reads them, which
                // the memo does not compare (REPLAN R4 protected methods).
                return operation_get_if<ReadContainerObject>(&operation)
                    != nullptr
                    || (invoke != nullptr && !invoke->containers.empty())
                    || operation_get_if<CodeCoverageHit>(&operation) != nullptr
                    || operation_get_if<CodeCoverageToggle>(&operation)
                        != nullptr
                    || operation_get_if<CoverageControl>(&operation) != nullptr
                    || operation_get_if<CoverageAccess>(&operation) != nullptr;
            })) {
        trace_evaluation("memo", "container object or coverage operations");
        return false;
    }
    return true;
}

} // namespace

std::optional<PackedLogic4> HierarchyBuilder::evaluate_compiled_vhdl_value(
    const semantic::SpecializedHirUnit& specialization,
    const semantic::ExpressionId expression,
    const SignalId destination,
    const std::optional<semantic::vhdl::SubtypeIndication>& subtype,
    const std::string& path,
    SignalMap& signals,
    ReadOnlySignalSet& read_only_signals,
    ContainerMap& container_objects,
    VhdlElaborationReports* const reports,
    VhdlElaborationResult* const result)
{
    if (result == nullptr && destination >= design_.signals_.size()) {
        return std::nullopt;
    }
    // A failed attempt leaves no diagnostics or generated processes.
    const auto diagnostics_before = diagnostics_.size();
    const auto processes_before = design_.process_count();
    StringMap strings;
    ReadOnlyStringSet read_only_strings;
    ReadOnlyContainerSet read_only_containers;
    Lowerer lowerer {
        design_,
        signals,
        read_only_signals,
        strings,
        read_only_strings,
        container_objects,
        read_only_containers,
        diagnostics_,
    };
    lowerer.set_specialized_hir_unit(&specialization);
    // The bodies the program calls are the design's shared subprogram
    // programs (REPLAN R4): the run copies the ones it invokes
    // (run_compiled_vhdl_elaboration_program).
    lowerer.set_vhdl_lowering_index(
        &vhdl_lowering_index_);
    // The design entity instance (or region) being elaborated, whose
    // constants the expression reads (gate BE H6).
    lowerer.set_occurrence(active_vhdl_instance_occurrence_
            ? active_vhdl_instance_occurrence_
            : vhdl_storage_occurrence_);
    lowerer.set_package_constant_signal(
        [&](const semantic::DeclarationId constant) {
            return compiled_vhdl_package_constant_signal(
                specialization, constant);
        });
    lowerer.set_package_protected_object(
        [&](const semantic::DeclarationId object) {
            return compiled_vhdl_package_protected_object(
                specialization, object);
        });
    auto process = result != nullptr
        ? lowerer.lower_hir_vhdl_result_object(
              expression, result->object, path)
        : lowerer.lower_hir_input_actual(expression, destination,
              frontend::Language::Vhdl2008, path, 0U, subtype);
    // A part of the program that could not be lowered (a callable body
    // reports and is left out) leaves no value to evaluate.
    if (!process || lowerer.has_generated_processes()
        || design_.process_count() != processes_before
        || diagnostics_.size() != diagnostics_before) {
        for (auto index = diagnostics_before; index < diagnostics_.size();
             ++index) {
            trace_evaluation("lowering", diagnostics_[index].message);
        }
        if (!process) {
            trace_evaluation("lowering", "no process");
        }
        diagnostics_.resize(diagnostics_before);
        return std::nullopt;
    }
    // The reports of this run only: a run that fails for another reason
    // issues none (its value is computed another way or not at all).
    VhdlElaborationReports issued;
    // Outside the run: a failed check is placed in its program.
    runtime::simir::Interpreter interpreter;
    try {
        if (reports != nullptr) {
            // A report statement or a failed assertion of severity note,
            // warning or error (and any of a 2019 report) reaches the hook
            // as at run time (IEEE 1076-2008 10.3, 10.4).
            interpreter.set_report_hook(
                [&issued](const auto, const std::string_view message,
                    const runtime::simir::AssertionSeverity severity,
                    const runtime::simir::SourceLocation& source, const auto,
                    const auto) {
                    issued.reports.push_back(VhdlElaborationReport {
                        severity, std::string { message }, source });
                });
        }
        std::optional<PackedLogic4> value;
        static_cast<void>(run_compiled_vhdl_elaboration_program(
            interpreter, std::move(*process),
            result != nullptr ? std::nullopt : std::optional { destination },
            result != nullptr ? nullptr : &value,
            reports != nullptr ? &issued : nullptr));
        if (result != nullptr) {
            result->value = interpreter.container_object_value_snapshot(
                result->object);
        }
        diagnostics_.resize(diagnostics_before);
        if (reports != nullptr) {
            *reports = std::move(issued);
        }
        return value;
    } catch (const runtime::simir::AssertionError& error) {
        // An assertion of severity failure ends the evaluation as it ends
        // the simulation at run time.
        trace_evaluation("run", error.what());
        diagnostics_.resize(diagnostics_before);
        if (reports != nullptr) {
            issued.failure = VhdlElaborationReport { error.severity(),
                error.message(), error.source(), error.check(),
                error.reported() };
            *reports = std::move(issued);
        }
        return std::nullopt;
    } catch (const runtime::simir::InterpreterError& error) {
        // A failed language check ends the evaluation as it ends the
        // simulation at run time (FSIM-RUN-CHECK, F-K-V174): the value is
        // computed when the declaration is elaborated (IEEE 1076-2008
        // 14.4.2.1), never again at run time.
        trace_evaluation("run", error.what());
        diagnostics_.resize(diagnostics_before);
        if (reports != nullptr
            && error.check() != runtime::simir::RunTimeCheck::none) {
            // The frame the check is a statement of, across the invocations
            // of shared programs (gate BF P1, F-K-V178).
            const auto frame = runtime::simir::check_frame(error,
                [&](const std::optional<runtime::simir::SubprogramId> program)
                    -> const runtime::simir::OperationList* {
                    if (!program) {
                        return &interpreter.process_program(error.process())
                                    .operations;
                    }
                    return *program < interpreter.subprogram_program_count()
                        ? &interpreter.subprogram_operations(*program)
                        : nullptr;
                });
            // A check the program places at no statement is the evaluated
            // expression's.
            auto source = frame
                ? runtime::simir::statement_source(*frame->operations,
                      frame->instruction, frame->call_sites, error.check())
                : std::nullopt;
            if (!source) {
                if (const auto evaluated
                    = specialization.find_expression(expression);
                    evaluated && evaluated->vhdl != nullptr) {
                    source = runtime_source_location(compiled_source_span(
                        *compiled_, evaluated->vhdl->source));
                }
            }
            issued.failure = VhdlElaborationReport {
                runtime::simir::AssertionSeverity::failure, error.message(),
                source.value_or(runtime::simir::SourceLocation { }),
                error.check(), false,
                frame
                    && vhdl_value_conversion(*frame->operations,
                        frame->instruction, frame->call_sites, error.check()) };
            *reports = std::move(issued);
        }
        return std::nullopt;
    } catch (const std::exception& error) {
        trace_evaluation("run", error.what());
        diagnostics_.resize(diagnostics_before);
        return std::nullopt;
    }
}

bool HierarchyBuilder::issue_compiled_vhdl_elaboration_reports(
    const VhdlElaborationReports& reports)
{
    using runtime::simir::AssertionSeverity;
    // The place the run-time report names: the statement's source.
    const auto span_of = [](const runtime::simir::SourceLocation& source) {
        frontend::SourceSpan span;
        if (!source.path.empty()) {
            span.source_name = frontend::SourceName { source.path.str() };
            span.begin.line = source.line;
            span.begin.column = source.column;
            span.end = span.begin;
        }
        return span;
    };
    bool stop { };
    for (const auto& report : reports.reports) {
        if (report.severity == AssertionSeverity::note
            || report.severity == AssertionSeverity::warning) {
            if (messages_ != nullptr) {
                messages_->push_back(frontend::Diagnostic {
                    report.severity == AssertionSeverity::note
                        ? frontend::DiagnosticSeverity::Note
                        : frontend::DiagnosticSeverity::Warning,
                    "FSIM-HDL-REPORT",
                    report.message,
                    span_of(report.source),
                    { },
                });
            }
            continue;
        }
        // Severity error (or a 2019 failure report): the run-time report
        // line, and elaboration stops.
        diagnostics_.push_back(
            { "FSIM-HDL-REPORT", report.message, span_of(report.source) });
        stop = true;
    }
    if (reports.failure) {
        // A failed language check is FSIM-RUN-CHECK (F-K-V174); a failure
        // the report hook issued above is not repeated (F-K-V177).
        const bool check
            = reports.failure->check != runtime::simir::RunTimeCheck::none;
        if (check || !reports.failure->reported) {
            diagnostics_.push_back({
                check ? "FSIM-RUN-CHECK" : "FSIM-RUN-ASSERT-0001",
                reports.failure->message, span_of(reports.failure->source),
                { }, DiagnosticSeverity::fatal });
        }
        stop = true;
    }
    return stop;
}

bool HierarchyBuilder::issue_compiled_vhdl_value_reports(
    const VhdlElaborationReports& reports, const bool value_used)
{
    using runtime::simir::AssertionSeverity;
    const bool stops = reports.failure
        || std::ranges::any_of(reports.reports,
            [](const VhdlElaborationReport& report) {
                return report.severity != AssertionSeverity::note
                    && report.severity != AssertionSeverity::warning;
            });
    return (value_used || stops)
        && issue_compiled_vhdl_elaboration_reports(reports);
}

std::optional<SignalId> HierarchyBuilder::compiled_vhdl_held_generic_signal(
    const semantic::SpecializedHirUnit& specialization,
    const semantic::vhdl::Declaration& declaration,
    const semantic::SpecializedHirActualIdentity& actual,
    const semantic::vhdl::SubtypeIndication& subtype, const std::string& path,
    const std::optional<OccurrenceId> owner, SignalMap& signals,
    ReadOnlySignalSet& read_only_signals, ContainerMap& container_objects)
{
    const auto key = std::pair { path, declaration.id };
    if (const auto found = vhdl_held_generic_signals_.find(key);
        found != vhdl_held_generic_signals_.end()) {
        return found->second;
    }
    const auto name = path + "."
        + support::vhdl_path_simple_name(
            declaration.name, declaration.spelling);
    const auto& bits = *actual.vhdl_elaborated_bits;
    const auto id = add_compiled_vhdl_composite_value_signal(specialization,
        subtype, declaration.scope, declaration.source, name, owner,
        // Nine-state digits keep their STD_ULOGIC value.
        bits.find_first_not_of("01xzXZ") == std::string::npos
            ? PackedLogic4::from_msb_string(bits)
            : PackedLogic4::from_logic9_msb_string(bits),
        std::nullopt, path, signals, read_only_signals, container_objects);
    if (id) {
        design_.signal_by_name_.emplace(name, *id);
        vhdl_held_generic_signals_.emplace(key, *id);
    }
    return id;
}

std::optional<SignalId> HierarchyBuilder::publish_compiled_vhdl_held_generic(
    const semantic::SpecializedHirUnit& specialization,
    const semantic::DeclarationId id, const std::string& path,
    const std::optional<OccurrenceId> owner, SignalMap& signals,
    ReadOnlySignalSet& read_only_signals, ContainerMap& container_objects)
{
    const auto* const actual
        = specialization.specialization().actual_identities.find(id);
    const auto generic = actual != nullptr && actual->vhdl_elaborated_bits
            && !actual->vhdl_elaborated_bits->empty()
        ? specialization.find_declaration(id)
        : std::nullopt;
    if (!generic || generic->vhdl == nullptr) {
        return std::nullopt;
    }
    const auto declared
        = semantic::vhdl_declared_subtype(specialization, *generic->vhdl);
    // A STRING generic is read as a string, not from a signal.
    if (!declared
        || declared->domain == semantic::vhdl::ValueDomain::string) {
        return std::nullopt;
    }
    const auto signal = compiled_vhdl_held_generic_signal(
        specialization, *generic->vhdl, *actual, *declared, path, owner,
        signals, read_only_signals, container_objects);
    if (signal) {
        signals.assign_storage(vhdl_object_key(id), *signal);
        read_only_signals.insert(*signal);
    }
    return signal;
}

std::optional<PackedLogic4>
HierarchyBuilder::evaluate_compiled_vhdl_port_default(
    const semantic::SpecializedHirUnit& specialization,
    const semantic::ExpressionId expression, const SignalId destination,
    const std::optional<semantic::vhdl::SubtypeIndication>& subtype,
    const std::string& path, const std::optional<OccurrenceId> owner,
    const SignalMap& signals, const ReadOnlySignalSet& read_only_signals,
    ContainerMap& container_objects, VhdlElaborationReports& reports)
{
    SignalMap visible { &signals };
    ReadOnlySignalSet read_only { &read_only_signals };
    const auto read = [&](const auto& self,
                          const semantic::ExpressionId id) -> void {
        const auto source = specialization.find_expression(id);
        if (!source || source->vhdl == nullptr) {
            return;
        }
        if (source->vhdl->referenced_name
            && source->vhdl->referenced_name->selected) {
            publish_compiled_vhdl_held_generic(specialization,
                *source->vhdl->referenced_name->selected, path, owner,
                visible, read_only, container_objects);
        }
        for (const auto operand : source->vhdl->operands) {
            support::with_stack([&] { self(self, operand); });
        }
        for (const auto& association : source->vhdl->associations) {
            if (association.value.valid()) {
                support::with_stack([&] { self(self, association.value); });
            }
        }
    };
    read(read, expression);
    return evaluate_compiled_vhdl_value(specialization, expression, destination,
        subtype, path, visible, read_only, container_objects, &reports);
}

std::optional<SignalId> HierarchyBuilder::run_compiled_vhdl_elaboration_program(
    runtime::simir::Interpreter& interpreter,
    runtime::simir::Process process,
    const std::optional<SignalId> result,
    std::optional<PackedLogic4>* const value,
    VhdlElaborationReports* const reports)
{
    process.id = 0U;
    process.initialize = true;
    // The program usually names a few of the elaborated signals: number
    // those densely so the interpreter holds only them. An operation that
    // can name signals in ways the renumbering does not cover keeps every
    // signal under its own id.
    std::map<SignalId, SignalId> images;
    std::vector<SignalId> sources;
    std::vector<SignalId> sequence;
    const auto rename = [&](SignalId& signal) {
        if (signal >= design_.signals_.size()) {
            return false;
        }
        const auto [found, inserted] = images.try_emplace(
            signal, static_cast<SignalId>(sources.size()));
        if (inserted) {
            sources.push_back(signal);
        }
        signal = found->second;
        sequence.push_back(signal);
        return true;
    };
    auto compacted = process;
    bool compact = !compacted.switch_source && !compacted.switch_target
        && !compacted.switch_control;
    for (std::size_t index = 0;
         compact && index < compacted.operations.size(); ++index) {
        auto operation = compacted.operations.expanded(index);
        bool changed { };
        compact = remap_operation_signals(
            operation, rename, std::nullopt, &changed);
        if (compact && changed) {
            compacted.operations.replace(index, std::move(operation));
        }
    }
    for (auto& sensitivity : compacted.static_sensitivity) {
        compact = compact && rename(sensitivity.signal);
    }
    for (auto& driver : compacted.driver_regions) {
        compact = compact && rename(driver.signal);
    }
    // The design's shared subprogram programs the run invokes (REPLAN R4),
    // in the order first reached: the run's interpreter holds copies of
    // those only, numbered densely in that order. Their signals are named
    // after the process's (the memo compares the whole sequence and their
    // values: a callee reads the package signals it names).
    std::vector<runtime::simir::SubprogramId> callees;
    std::unordered_map<runtime::simir::SubprogramId, runtime::simir::SubprogramId>
        local_callees;
    const auto reach = [&](const runtime::simir::Process& program) {
        for (const auto& operation : program.operations) {
            if (const auto* const invoke
                = runtime::simir::operation_get_if<runtime::simir::InvokeSubprogram>(
                    &operation);
                invoke != nullptr
                && local_callees
                       .try_emplace(invoke->callee,
                           static_cast<runtime::simir::SubprogramId>(
                               callees.size()))
                       .second) {
                if (invoke->callee >= design_.subprograms_.size()) {
                    throw std::logic_error(
                        "elaboration program invokes an unknown subprogram program");
                }
                callees.push_back(invoke->callee);
            }
        }
    };
    reach(process);
    std::vector<runtime::simir::Process> callee_programs;
    std::vector<runtime::simir::Process> renamed_callees;
    for (std::size_t next = 0; next < callees.size(); ++next) {
        const auto& program = design_.subprograms_[callees[next]];
        reach(program);
        callee_programs.push_back(program);
        if (!compact) {
            continue;
        }
        auto renamed = program;
        for (std::size_t index = 0;
             compact && index < renamed.operations.size(); ++index) {
            auto operation = renamed.operations.expanded(index);
            bool changed { };
            compact = remap_operation_signals(
                operation, rename, std::nullopt, &changed);
            if (compact && changed) {
                renamed.operations.replace(index, std::move(operation));
            }
        }
        renamed_callees.push_back(std::move(renamed));
    }
    // Each invocation names its program's copy.
    const auto number_callees = [&](runtime::simir::Process& program) {
        std::vector<std::size_t> invocations;
        std::size_t at { };
        for (const auto& operation : program.operations) {
            if (runtime::simir::operation_get_if<runtime::simir::InvokeSubprogram>(
                    &operation)
                != nullptr) {
                invocations.push_back(at);
            }
            ++at;
        }
        for (const auto index : invocations) {
            auto operation = program.operations.expanded(index);
            auto& invoke
                = *runtime::simir::operation_get_if<runtime::simir::InvokeSubprogram>(
                    &operation);
            invoke.callee = local_callees.at(invoke.callee);
            program.operations.replace(index, std::move(operation));
        }
    };
    // The signals the program itself names; the container objects' change
    // signals follow.
    const auto named_signals = sources.size();
    const auto named_sequence = sequence.size();
    const auto memo_key = std::tuple { compacted.operations.size(),
        named_signals, compacted.register_count };
    const auto same_inputs
        = [&](const VhdlElaborationProgramMemo& entry) {
              for (std::size_t index = 0; index < named_signals; ++index) {
                  const auto& signal = design_.signals_[sources[index]];
                  if (entry.inputs[index].second != signal.value_kind
                      || !(entry.inputs[index].first
                          == signal.initial_value)) {
                      return false;
                  }
              }
              return true;
          };
    // BD2 E1 R2d: the memo decision needs nothing the container walk below
    // computes except whether every change signal is a valid signal (the
    // walk's only effect on `compact`), which the design keeps as a maximum.
    // A result that is already named has its final image now (later renames
    // only add images numbered from named_signals up). A hit therefore
    // returns before the walk, whose renames would only append unnamed
    // sources after the named ones.
    const bool named_result = result && *result < design_.signals_.size()
        && images.contains(*result);
    const bool memoize_early = value != nullptr && compact && named_result
        && design_.container_change_signals_below(design_.signals_.size())
        && elaboration_program_memoizable(compacted)
        && std::ranges::all_of(renamed_callees,
            [](const runtime::simir::Process& program) {
                return elaboration_program_memoizable(program);
            })
        && std::ranges::none_of(
            std::span { sources }.first(named_signals),
            [&](const SignalId signal) {
                return vhdl_unprotected_shared_signals_.contains(signal);
            });
    if (memoize_early) {
        // Operations name only the first named_signals signals, so those are
        // the signals a structural comparison can index.
        std::vector<runtime::simir::Signal> named;
        named.reserve(named_signals);
        for (std::size_t index = 0; index < named_signals; ++index) {
            named.push_back(design_.signals_[sources[index]]);
        }
        const auto named_result_image = images.at(*result);
        if (const auto bucket = vhdl_elaboration_program_memo_.find(memo_key);
            bucket != vhdl_elaboration_program_memo_.end()) {
            for (const auto& entry : bucket->second) {
                if (entry.result != named_result_image
                    || entry.signal_sequence != sequence
                    || !same_inputs(entry)) {
                    continue;
                }
                // The signal sequences match, so equal operations name the
                // same signals.
                // Both lists are comparable (elaboration_program_memoizable).
                auto candidate = compacted;
                if (runtime::simir::process_program_detail::share_operations(
                        runtime::simir::ProcessProgramView { entry.program },
                        candidate, named, nullptr, true)) {
                    if (entry.failure) {
                        trace_evaluation("memo", "an earlier run's failure");
                        throw std::runtime_error { *entry.failure };
                    }
                    trace_evaluation("memo", "an earlier run's value");
                    *value = entry.value;
                    if (reports != nullptr) {
                        reports->reports.insert(reports->reports.end(),
                            entry.reports.begin(), entry.reports.end());
                    }
                    return named_result_image;
                }
            }
        }
    }
    // No memo hit: the signals the container objects' change signals name
    // follow the named ones, then the result.
    for (const auto& object : design_.container_objects_) {
        auto change_signal = object.change_signal;
        compact = compact && (!change_signal || rename(*change_signal));
    }
    auto result_image = result;
    compact = compact && (!result_image || rename(*result_image));
    // A value-only program whose result is a signal it names, reading no
    // shared variable, is kept among the programs already run (the decision
    // made before the walk).
    const bool memoize = memoize_early;
    sequence.resize(named_sequence);
    std::vector<runtime::simir::Signal> signals;
    if (compact) {
        signals.reserve(sources.size());
        for (const auto source : sources) {
            signals.push_back(design_.signals_[source]);
        }
    }
    std::optional<VhdlElaborationProgramMemo> memo_entry;
    if (memoize) {
        memo_entry = VhdlElaborationProgramMemo {
            compacted, sequence, { }, *result_image, PackedLogic4 { },
            std::nullopt, { } };
        memo_entry->inputs.reserve(named_signals);
        for (std::size_t index = 0; index < named_signals; ++index) {
            memo_entry->inputs.emplace_back(
                signals[index].initial_value, signals[index].value_kind);
        }
    }
    // The design's container objects are copied only for a run, not for a
    // value the memo already holds.
    auto containers = design_.container_objects_;
    if (compact) {
        runtime::simir::normalize_sensitivities(
            compacted.static_sensitivity);
        // A hint indexed by the sorted sensitivities; the interpreter
        // ignores it.
        compacted.static_trigger_regions = { };
        add_elaboration_signals(interpreter, signals);
        process = std::move(compacted);
        for (auto& object : containers) {
            if (object.change_signal) {
                object.change_signal = images.at(*object.change_signal);
            }
        }
    } else {
        add_elaboration_signals(interpreter, design_.signals_);
        result_image = result;
    }
    for (auto object : design_.string_objects_) {
        // Nothing deposits into an elaboration-time run.
        object.change_signal.reset();
        static_cast<void>(interpreter.add_string_object(std::move(object)));
    }
    for (auto& object : containers) {
        static_cast<void>(interpreter.add_container_object(std::move(object)));
    }
    auto& programs = compact ? renamed_callees : callee_programs;
    for (auto& program : programs) {
        number_callees(program);
        static_cast<void>(interpreter.add_subprogram(std::move(program)));
    }
    number_callees(process);
    static_cast<void>(interpreter.add_process(std::move(process)));
    // A value too costly to compute at elaboration is rejected, not
    // computed indefinitely. The budget counts operations and their work
    // (the interpreter's charge): a few seconds, so a large memory's
    // initializer (some 10^8 words of copies) is elaborated.
    constexpr std::uint64_t maximum_elaboration_operations
        = std::uint64_t { 1024U } * 1024U * 1024U;
    interpreter.set_operation_budget(maximum_elaboration_operations);
    constexpr std::size_t maximum_memo_entries { 4096U };
    try {
        interpreter.start();
        static_cast<void>(interpreter.run());
    } catch (const std::exception& error) {
        // A run an assertion or check of severity failure ends is not kept
        // when its reports are collected: the evaluation reports it
        // (VhdlElaborationReports::failure), which a kept error would not.
        // Nor is one a failed language check ends (F-K-V174).
        const auto* const interpreter_error
            = dynamic_cast<const runtime::simir::InterpreterError*>(&error);
        if (memo_entry
            && (reports == nullptr
                || interpreter_error == nullptr
                || (dynamic_cast<const runtime::simir::AssertionError*>(
                        &error) == nullptr
                    && interpreter_error->check()
                        == runtime::simir::RunTimeCheck::none))
            && vhdl_elaboration_program_memo_entries_
                < maximum_memo_entries) {
            memo_entry->failure = error.what();
            vhdl_elaboration_program_memo_[memo_key].push_back(
                std::move(*memo_entry));
            ++vhdl_elaboration_program_memo_entries_;
        }
        throw;
    }
    keep_compiled_vhdl_elaboration_state(
        interpreter, compact ? &images : nullptr);
    if (value != nullptr && result_image) {
        *value = interpreter.signal_value_snapshot(*result_image);
        if (memo_entry
            && vhdl_elaboration_program_memo_entries_
                < maximum_memo_entries) {
            memo_entry->value = **value;
            if (reports != nullptr) {
                memo_entry->reports = reports->reports;
            }
            vhdl_elaboration_program_memo_[memo_key].push_back(
                std::move(*memo_entry));
            ++vhdl_elaboration_program_memo_entries_;
        }
    }
    return result_image;
}

std::optional<PackedLogic4> HierarchyBuilder::evaluate_vhdl_resolver_null_value(
    const SignalId signal, runtime::simir::Process program,
    const RegisterId output)
{
    using namespace runtime::simir;
    if (signal >= design_.signals_.size()) {
        return std::nullopt;
    }
    // Each halt ends the pass: it becomes a jump to a write of the result
    // to a scratch signal of the resolved signal's subtype, then a halt.
    const auto tail = static_cast<InstructionIndex>(program.operations.size());
    bool halts { };
    for (std::size_t index = 0U; index < program.operations.size(); ++index) {
        const auto operation = program.operations.expanded(index);
        if (operation_get_if<Halt>(&operation) != nullptr) {
            program.operations.replace(index, Jump { tail });
            halts = true;
        }
    }
    if (!halts) {
        return std::nullopt;
    }
    const auto scratch = static_cast<SignalId>(design_.signals_.size());
    program.operations.push_back(WriteBlocking {
        SignalRef::direct(scratch), output });
    program.operations.push_back(Halt { });
    auto image = design_.signals_[signal];
    image.vhdl_resolver.reset();
    image.vhdl_conversion_drivers.clear();
    image.resolution = ResolutionKind::none;
    design_.signals_.push_back(std::move(image));
    std::optional<PackedLogic4> value;
    try {
        Interpreter interpreter;
        static_cast<void>(run_compiled_vhdl_elaboration_program(
            interpreter, std::move(program), scratch, &value));
    } catch (const std::exception& error) {
        trace_evaluation("resolver null value", error.what());
        value.reset();
    }
    design_.signals_.pop_back();
    return value;
}

void HierarchyBuilder::keep_compiled_vhdl_elaboration_state(
    const runtime::simir::Interpreter& interpreter,
    const std::map<SignalId, SignalId>* const images)
{
    // Elaboration calls a function once for each evaluation; the state an
    // impure function leaves in a shared variable is seen by later
    // elaboration and by simulation (IEEE 1076-2008 14.4.2.1, 14.4.2.3).
    // BD2 E1 R2c: PASS. This runs after an elaboration program ran, and every
    // run copies all container objects (and string objects) into the
    // interpreter, which is at least as large as this registry.
    for (const auto& object : design_.vhdl_protected_object_info_) {
        for (const auto& member : object.members) {
            if (member.storage < design_.container_objects_.size()) {
                design_.container_objects_[member.storage].initial_value
                    = interpreter.container_object_value_snapshot(
                        member.storage);
            }
        }
    }
    for (const auto signal : vhdl_unprotected_shared_signals_) {
        if (signal >= design_.signals_.size()) {
            continue;
        }
        // A signal the program does not name keeps its value.
        const auto image = images == nullptr
            ? std::optional { signal }
            : images->contains(signal)
            ? std::optional { images->at(signal) }
            : std::nullopt;
        if (image) {
            design_.signals_[signal].initial_value
                = interpreter.signal_value_snapshot(*image);
        }
    }
}

std::optional<std::int64_t> HierarchyBuilder::evaluate_compiled_vhdl_integer(
    const semantic::SpecializedHirUnit& specialization,
    const semantic::ExpressionId expression,
    const std::size_t width,
    const std::string& path,
    SignalMap& signals,
    ReadOnlySignalSet& read_only_signals,
    ContainerMap& container_objects,
    const frontend::ValueDomain domain,
    VhdlElaborationReports* const reports)
{
    if (const auto folded
        = specialization.evaluate_integral_expression(expression)) {
        return folded;
    }
    const bool boolean = domain == frontend::ValueDomain::Boolean;
    if (width == 0U || width > 64U) {
        return std::nullopt;
    }
    // The value runs into a scratch INTEGER signal that nothing else refers
    // to. It is removed again unless the evaluation materialized signals
    // after it (a package constant used for the first time, 14.4.2.1);
    // then it stays as an unnamed signal without drivers or readers.
    const auto scratch = static_cast<SignalId>(design_.signals_.size());
    SignalInfo info;
    info.id = scratch;
    info.name = path + ".@elaboration-integer";
    info.width = width;
    // BOOLEAN and BIT values are the positions 0 and 1.
    const bool position = domain != frontend::ValueDomain::Integer;
    info.type_name = boolean ? "boolean" : position ? "bit" : "integer";
    info.source_domain = domain;
    info.is_signed = !position;
    // Kept, it is bookkeeping storage of the evaluation: no declaration,
    // no hierarchy scope (gate BE H5).
    info.origin = support::GeneratedObjectOrigin::vhdl_support_storage;
    ElaboratedDesign::record_owner(design_.signal_owners_,
        design_.signal_info_.size(), std::optional<OccurrenceId> { });
    design_.signal_info_.push_back(std::move(info));
    design_.signals_.push_back(runtime::simir::Signal {
        path + ".@elaboration-integer",
        PackedLogic4 { width },
        ResolutionKind::none,
        value_kind(domain),
        std::nullopt,
        { StrengthRank::pull, StrengthRank::pull },
        std::nullopt,
        std::nullopt,
        frontend::SystemVerilogScalarKind::None,
    });
    const auto value = evaluate_compiled_vhdl_value(specialization,
        expression, scratch, std::nullopt, path, signals, read_only_signals,
        container_objects, reports);
    if (design_.signals_.size() != design_.signal_info_.size()) {
        throw std::logic_error(
            "VHDL elaboration-time evaluation left signal records unpaired");
    }
    if (design_.signals_.size() == scratch + 1U) {
        design_.signals_.pop_back();
        design_.signal_info_.pop_back();
    }
    if (!value || value->width() != width) {
        return std::nullopt;
    }
    const auto bits = position ? value->known_unsigned_value()
                               : std::optional<std::uint64_t> { };
    const auto result = !position ? value->known_signed_value()
        : bits ? std::optional { static_cast<std::int64_t>(*bits) }
               : std::nullopt;
    if (!result) {
        trace_evaluation("run", "integer value has unknown bits");
    }
    return result;
}

std::optional<bool> HierarchyBuilder::evaluate_compiled_vhdl_descending(
    const semantic::SpecializedHirUnit& specialization,
    const semantic::vhdl::RangeConstraint& range,
    const std::string& path,
    SignalMap& signals,
    ReadOnlySignalSet& read_only_signals,
    ContainerMap& container_objects)
{
    using Attribute = semantic::vhdl::PredefinedAttribute;
    const auto evaluated = [&](const semantic::vhdl::RangeConstraint& open)
        -> std::optional<bool> {
        const auto bound = open.left_expression
            ? specialization.find_expression(*open.left_expression)
            : std::nullopt;
        if (!bound || bound->vhdl == nullptr
            || (bound->vhdl->predefined_attribute != Attribute::left
                && bound->vhdl->predefined_attribute != Attribute::right)) {
            return std::nullopt;
        }
        // The left bound's node, asked for 'ASCENDING of the same prefix.
        auto attribute = *bound->vhdl;
        const bool reversed = attribute.predefined_attribute == Attribute::right;
        attribute.text = "'ascending";
        attribute.predefined_attribute = Attribute::ascending;
        attribute.nominal_type.clear();
        attribute.type = { };
        attribute.type.kind = semantic::vhdl::TypeIdentity::Kind::standard;
        attribute.type.standard = support::StandardDeclaration::boolean;
        auto asked = specialization;
        if (!asked.replace(std::move(attribute))) {
            return std::nullopt;
        }
        const auto ascending = evaluate_compiled_vhdl_integer(asked,
            *open.left_expression, 1U, path, signals, read_only_signals,
            container_objects, frontend::ValueDomain::Boolean);
        return ascending ? std::optional { (*ascending == 0) != reversed }
                         : std::nullopt;
    };
    return semantic::vhdl_range_descending(specialization, range, evaluated);
}

namespace {

/// The initial value of the constant `expression` names, followed through
/// constants initialized with constants, when only pure functions compute it
/// (IEEE 1076-2008 4.2): evaluated again it is the constant's value.
/// `expression` itself when it names no such constant.
semantic::ExpressionId constant_initial_value(
    const semantic::SpecializedHirUnit& specialization, semantic::ExpressionId expression)
{
    const auto pure = [&](const auto& self, const semantic::ExpressionId id,
                          const unsigned depth) -> bool {
        const auto node = specialization.find_expression(id);
        if (depth > 64U || !node || node->vhdl == nullptr) {
            return false;
        }
        const auto& source = *node->vhdl;
        const auto callee = source.referenced_name ? source.referenced_name->selected
                                                   : source.resolved_declaration;
        const auto declaration
            = callee ? specialization.find_declaration(*callee) : std::nullopt;
        if (declaration && declaration->vhdl != nullptr && declaration->vhdl->callable
            && (!declaration->vhdl->callable->pure || declaration->vhdl->callable->foreign)) {
            return false;
        }
        return std::ranges::all_of(source.operands,
                   [&](const auto operand) { return self(self, operand, depth + 1U); })
            && std::ranges::all_of(source.associations, [&](const auto& association) {
                   return self(self, association.value, depth + 1U);
               });
    };
    for (unsigned steps { }; steps < 64U; ++steps) {
        const auto node = specialization.find_expression(expression);
        const auto constant = node && node->vhdl != nullptr
                && node->vhdl->kind == semantic::vhdl::ExpressionKind::name
                && node->vhdl->referenced_name && node->vhdl->referenced_name->selected
                && node->vhdl->operands.empty()
            ? specialization.find_declaration(*node->vhdl->referenced_name->selected)
            : std::nullopt;
        if (!constant || constant->vhdl == nullptr
            || constant->vhdl->form != semantic::vhdl::DeclarationForm::constant
            || !constant->vhdl->subtype || !constant->vhdl->subtype->constraints.empty()
            || !constant->vhdl->initializer || !pure(pure, *constant->vhdl->initializer, 0U)) {
            return expression;
        }
        expression = *constant->vhdl->initializer;
    }
    return expression;
}

} // namespace

std::optional<std::pair<semantic::vhdl::RangeConstraint, PackedLogic4>>
HierarchyBuilder::evaluate_compiled_vhdl_call_result(
    const semantic::SpecializedHirUnit& specialization,
    semantic::ExpressionId call,
    const std::string& path,
    SignalMap& signals,
    ReadOnlySignalSet& read_only_signals,
    ContainerMap& container_objects)
{
    call = constant_initial_value(specialization, call);
    // The value runs into a scratch container object that nothing else refers
    // to. It is removed again unless the evaluation materialized objects
    // after it (a package's protected object used for the first time,
    // 14.4.2.1); then it stays as an unnamed object no process names.
    VhdlElaborationResult result;
    result.object = static_cast<ContainerObjectId>(
        design_.container_objects_.size());
    const auto name = path + ".@elaboration-result";
    ElaboratedDesign::record_owner(design_.container_owners_,
        design_.container_object_info_.size(), std::optional<OccurrenceId> { });
    ContainerObjectInfo info;
    info.id = result.object;
    info.name = name;
    info.origin = support::GeneratedObjectOrigin::vhdl_support_storage;
    design_.container_object_info_.push_back(std::move(info));
    design_.container_objects_.push_back(ContainerObject {
        name, runtime::simir::ContainerValue { }, std::nullopt });
    VhdlElaborationReports reports;
    static_cast<void>(evaluate_compiled_vhdl_value(specialization, call, 0U,
        std::nullopt, path, signals, read_only_signals, container_objects,
        &reports, &result));
    if (design_.container_objects_.size() == result.object + 1U) {
        design_.container_objects_.pop_back();
        design_.container_object_info_.pop_back();
    }
    const bool returned = result.value.type.vhdl_shaped
        && result.value.shape.size() == 1U
        && result.value.elements.size() == 1U;
    if (issue_compiled_vhdl_value_reports(reports, returned) || !returned) {
        return std::nullopt;
    }
    const auto& bounds = result.value.shape.front();
    semantic::vhdl::RangeConstraint range;
    range.kind = semantic::vhdl::RangeKind::array_index;
    range.left = bounds.left;
    range.right = bounds.right;
    range.descending = bounds.descending;
    range.null = range.descending ? *range.left < *range.right
                                  : *range.left > *range.right;
    return std::pair { range, std::move(result.value.elements.front()) };
}

std::optional<semantic::vhdl::SubtypeIndication>
HierarchyBuilder::compiled_vhdl_initialized_object_subtype(
    const semantic::SpecializedHirUnit& specialization,
    const semantic::ExpressionId initializer,
    const semantic::vhdl::SubtypeIndication& declared,
    const semantic::ScopeId scope,
    SignalMap& signals,
    ReadOnlySignalSet& read_only_signals,
    ContainerMap& container_objects)
{
    const auto diagnostics_before = diagnostics_.size();
    StringMap strings;
    ReadOnlyStringSet read_only_strings;
    ReadOnlyContainerSet read_only_containers;
    Lowerer lowerer {
        design_,
        signals,
        read_only_signals,
        strings,
        read_only_strings,
        container_objects,
        read_only_containers,
        diagnostics_,
    };
    lowerer.set_specialized_hir_unit(&specialization);
    // Only the shape is asked: nothing runs, so no body becomes a program.
    lowerer.set_shared_subprograms_allowed(false);
    lowerer.set_vhdl_lowering_index(
        &vhdl_lowering_index_);
    lowerer.set_occurrence(active_vhdl_instance_occurrence_ // gate BE H6
            ? active_vhdl_instance_occurrence_
            : vhdl_storage_occurrence_);
    lowerer.set_package_constant_signal(
        [&](const semantic::DeclarationId constant) {
            return compiled_vhdl_package_constant_signal(
                specialization, constant);
        });
    lowerer.set_package_protected_object(
        [&](const semantic::DeclarationId object) {
            return compiled_vhdl_package_protected_object(
                specialization, object);
        });
    auto subtype = lowerer.hir_vhdl_initialized_object_subtype(
        initializer, declared, scope);
    diagnostics_.resize(diagnostics_before);
    if (!subtype) {
        trace_evaluation("shape", "initial value has no known shape");
    }
    return subtype;
}

bool HierarchyBuilder::vhdl_text_range_static(
    const semantic::SpecializedHirUnit& specialization,
    const semantic::ExpressionId value,
    const semantic::vhdl::SubtypeIndication& declared,
    const semantic::ScopeId scope,
    SignalMap& signals,
    ReadOnlySignalSet& read_only_signals,
    ContainerMap& container_objects)
{
    return specialization.evaluate_string_expression(value)
        && compiled_vhdl_initialized_object_subtype(specialization, value, declared,
            scope, signals, read_only_signals, container_objects);
}
} // namespace fsim::elaboration
