// SPDX-License-Identifier: Apache-2.0
#include "application_standard_library_artifact.hpp"
#include "tcl_internal.hpp"
#include "application_workspace.hpp"
#include "application_workspace_store.hpp"
#include "application_sdf_session.hpp"

#include "fsim/api.h"
#include "fsim/support/path.hpp"
#include "fsim/version.hpp"

#include <algorithm>
#include <cstdlib>
#include <filesystem>
#include <limits>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace fsim::app::tcl_detail {

#if defined(FSIM_HAS_TCL)

    int set_result(Tcl_Interp* interpreter, const std::string_view value)
    {
        Tcl_SetObjResult(
            interpreter,
            Tcl_NewStringObj(value.data(), tcl_size(value.size())));
        return TCL_OK;
    }

    int version_command(
        void*,
        Tcl_Interp* interpreter,
        const Tcl_Size argument_count,
        Tcl_Obj* const arguments[]) noexcept
    {
        try {
            if (argument_count != 1) {
                Tcl_WrongNumArgs(interpreter, 1, arguments, nullptr);
                return TCL_ERROR;
            }
            return set_result(
                interpreter,
                std::string(fsim::version) + " (C API "
                    + std::to_string(FSIM_API_VERSION) + ")");
        } catch (...) {
            Tcl_SetObjResult(
                interpreter,
                Tcl_NewStringObj("fsim::version failed", -1));
            return TCL_ERROR;
        }
    }

    int command_error(
        Tcl_Interp* interpreter,
        const std::string_view message)
    {
        Tcl_SetObjResult(
            interpreter,
            Tcl_NewStringObj(message.data(), tcl_size(message.size())));
        return TCL_ERROR;
    }

    int command_diagnostic_error(
        TclContext& context,
        Tcl_Interp* interpreter,
        const std::string_view fallback)
    {
        const auto& diagnostics = context.diagnostics.diagnostics();
        if (!diagnostics.empty()) {
            return command_error(interpreter, diagnostics.back().message);
        }
        return command_error(interpreter, fallback);
    }

    void dict_put(
        Tcl_Interp* interpreter,
        Tcl_Obj* dictionary,
        const std::string_view key,
        Tcl_Obj* value)
    {
        if (Tcl_DictObjPut(
                interpreter,
                dictionary,
                Tcl_NewStringObj(key.data(), tcl_size(key.size())),
                value)
            != TCL_OK) {
            throw std::runtime_error { "failed to construct a Tcl dictionary" };
        }
    }

    Tcl_Obj* string_object(const std::string_view value)
    {
        return Tcl_NewStringObj(value.data(), tcl_size(value.size()));
    }

    Tcl_Obj* unsigned_object(const std::uint64_t value)
    {
        return string_object(std::to_string(value));
    }

    enum class TclCallback : std::size_t {
        safe_point,
        value_change,
        assertion,
        lifecycle,
    };

    std::optional<TclCallback> callback_kind(const std::string_view name)
    {
        if (name == "safe_point") {
            return TclCallback::safe_point;
        }
        if (name == "value_change") {
            return TclCallback::value_change;
        }
        if (name == "assertion") {
            return TclCallback::assertion;
        }
        if (name == "lifecycle") {
            return TclCallback::lifecycle;
        }
        return std::nullopt;
    }

    std::string_view callback_name(const TclCallback callback)
    {
        switch (callback) {
        case TclCallback::safe_point:
            return "safe_point";
        case TclCallback::value_change:
            return "value_change";
        case TclCallback::assertion:
            return "assertion";
        case TclCallback::lifecycle:
            return "lifecycle";
        }
        return "unknown";
    }

    bool invoke_callback(
        TclContext& context,
        const TclCallback callback,
        const std::vector<std::string>& arguments) noexcept
    {
        try {
            const auto& prefix = context.callbacks.at(static_cast<std::size_t>(callback));
            if (prefix.empty() || context.callback_error) {
                return !context.callback_error;
            }
            if (context.callback_depth != 0) {
                context.callback_error = "recursive Tcl simulation callbacks are not allowed";
                if (context.simulation) {
                    context.simulation->request_stop();
                }
                return false;
            }
            std::vector<Tcl_Obj*> objects;
            objects.reserve(prefix.size() + arguments.size());
            for (const auto& word : prefix) {
                objects.push_back(string_object(word));
            }
            for (const auto& word : arguments) {
                objects.push_back(string_object(word));
            }
            for (auto* object : objects) {
                Tcl_IncrRefCount(object);
            }
            ++context.callback_depth;
            const int result = Tcl_EvalObjv(
                context.interpreter,
                tcl_size(objects.size()),
                objects.data(),
                TCL_EVAL_GLOBAL);
            --context.callback_depth;
            for (auto* object : objects) {
                Tcl_DecrRefCount(object);
            }
            if (result != TCL_OK) {
                context.callback_error = "Tcl " + std::string { callback_name(callback) }
                    + " callback failed: "
                    + std::string { Tcl_GetStringResult(context.interpreter) };
                if (context.simulation) {
                    context.simulation->request_stop();
                }
            }
            return result == TCL_OK;
        } catch (const std::exception& error) {
            try {
                context.callback_error = "Tcl callback dispatch failed: " + std::string { error.what() };
            } catch (...) {
            }
            if (context.simulation) {
                context.simulation->request_stop();
            }
            return false;
        } catch (...) {
            try {
                context.callback_error = "unknown Tcl callback dispatch failure";
            } catch (...) {
            }
            if (context.simulation) {
                context.simulation->request_stop();
            }
            return false;
        }
    }

    void attach_callbacks(TclContext& context)
    {
        if (!context.simulation) {
            return;
        }
        // A value-change callback hears every signal; a safe-point callback
        // runs between the scheduler's deltas.
        if (!context.callbacks.at(static_cast<std::size_t>(TclCallback::value_change))
                .empty()) {
            context.simulation->watch_all_signal_changes();
        }
        if (!context.callbacks.at(static_cast<std::size_t>(TclCallback::safe_point))
                .empty()) {
            context.simulation->open_external_observation();
        }
        if (context.callbacks_attached) {
            return;
        }
        auto* state = &context;
        context.signal_callback_token = context.simulation->add_signal_change_hook(
            [state](
                const runtime::simir::SignalId signal,
                const runtime::PackedLogic4& value,
                const runtime::SimulationTick time,
                const std::uint64_t delta) {
                const auto& objects = state->simulation->design_ir().objects();
                const auto object = std::ranges::find_if(
                    objects, [&](const semantic::design::Object& candidate) {
                        return candidate.kind
                            == semantic::design::ObjectKind::signal
                            && !candidate.parent_object
                            && candidate.runtime_index == signal;
                    });
                const auto name = object == objects.end()
                    ? std::to_string(signal)
                    : std::string {
                        state->simulation->design_ir().path(object->path) };
                (void)invoke_callback(
                    *state,
                    TclCallback::value_change,
                    {
                        name,
                        value.to_msb_string(),
                        std::to_string(time),
                        std::to_string(delta),
                    });
            });
        context.safe_point_callback_token = context.simulation->add_safe_point_hook(
            [state](
                runtime::Scheduler& scheduler,
                const runtime::SchedulerPhase phase) {
                (void)invoke_callback(
                    *state,
                    TclCallback::safe_point,
                    {
                        std::to_string(scheduler.now()),
                        std::to_string(scheduler.delta()),
                        runtime::phase_name(phase),
                    });
            });
        context.callbacks_attached = true;
    }

    void reset_session(TclContext& context)
    {
        context.debugger.reset();
        context.debug_output.reset();
        context.debug_error.reset();
        context.foreign.reset();
        context.simulation.reset();
        context.simulation_engine.reset();
        context.built.reset();
        context.sdf_baseline_design.reset();
        context.sdf_base_cache_key.clear();
        context.sdf_base_specialization_keys.clear();
        context.signal_callback_token = 0;
        context.safe_point_callback_token = 0;
        context.callbacks_attached = false;
        context.lifecycle_started = false;
        context.callback_error.reset();
    }

    std::string simulation_state(const TclContext& context)
    {
        if (!context.simulation) {
            return context.built ? "loaded" : "unloaded";
        }
        if (context.simulation->poisoned()) {
            return "poisoned";
        }
        if (context.simulation->finished()) {
            return "finished";
        }
        return "ready";
    }

    bool ensure_built(TclContext& context, Tcl_Interp* interpreter)
    {
        if (context.built || context.simulation) {
            return true;
        }
        auto built = load_workspace_snapshot(
            context.invocation, context.config, context.diagnostics);
        if (!built) {
            (void)command_diagnostic_error(
                context, interpreter, "fsim snapshot load failed");
            return false;
        }
        if (!context.sdf_request.inputs.empty()) {
            context.sdf_baseline_design = built->design;
            context.sdf_base_cache_key = built->cache_key;
            context.sdf_base_specialization_keys
                = built->specialization_cache_keys;
            auto planned = plan_sdf_session_inputs(built->design,
                built->time_resolution, built->cache_key,
                context.sdf_request, context.sdf_resolved_paths,
                context.diagnostics,
                { &built->design_ir, &built->systemverilog_hir });
            if (!planned) {
                (void)command_diagnostic_error(
                    context, interpreter, "SDF snapshot annotation failed");
                return false;
            }
            built->design = std::move(planned->design);
            apply_sdf_session_cache_identity(*built, *planned->control);
            context.sdf_control = std::move(planned->control);
            context.sdf_request = context.sdf_control->request();
        }
        context.built = std::move(*built);
        return true;
    }

    // The engine `--engine` names, else the simulate.engine key as the
    // session's configuration holds it now (a script of the session may set
    // it at any time, and a snapshot load restores the start-up options), else
    // the compiled one; the command line wins, as for `fsim simulate`.
    SimulationEngine session_engine(const TclContext& context)
    {
        std::optional<std::string> name = context.invocation.engine;
        if (!name && context.configuration.configuration) {
            if (const auto* setting
                = context.configuration.configuration->find(
                    "simulate.engine");
                setting != nullptr && !setting->values.empty()
                && !setting->values.front().empty()) {
                name = setting->values.front();
            }
        }
        if (!name) {
            name = context.config.run.engine;
        }
        if (name == "interpreter") {
            return SimulationEngine::interpreter;
        }
        if (name == "debug") {
            return SimulationEngine::debug;
        }
        if (name == "v4") {
            return SimulationEngine::v4;
        }
        return SimulationEngine::compiled;
    }

    bool ensure_simulation(
        TclContext& context,
        Tcl_Interp* interpreter,
        const std::optional<SimulationEngine> requested_engine)
    {
        if (context.simulation) {
            if (requested_engine
                && context.simulation_engine != requested_engine) {
                (void)command_error(
                    interpreter,
                    "the simulation is already initialized in a different execution "
                    "mode; reload the snapshot before entering Tcl debug control");
                return false;
            }
            return true;
        }
        // The engine of the session is the one --engine names, as for
        // `fsim simulate`; the debugger commands ask for the debug engine.
        // The command line wins over every other choice of engine: a
        // debugger command under an --engine that names another engine is
        // refused, as it is once a plain command has started the session in
        // that engine.
        if (requested_engine && context.invocation.engine
            && session_engine(context) != *requested_engine) {
            (void)command_error(
                interpreter,
                "the session runs in a different execution mode (--engine "
                    + *context.invocation.engine
                    + "); the Tcl debug control needs --engine debug");
            return false;
        }
        const auto engine = requested_engine.value_or(
            session_engine(context));
        if (!ensure_built(context, interpreter)) {
            return false;
        }
        // A Tcl session may examine, deposit and force any signal (at run
        // time, as a foreign library does).
        application_detail::plan_kernel_access(
            *context.built, engine, context.config.run.foreign_probes);
        // The session may deposit and force any std_logic value.
        context.built->kernel_access.weak_sources = true;
        const bool foreign = application_detail::foreign_libraries_requested(context.config);
        // A session may reannotate SDF at any safe point, so its delayed
        // primitives take their delays from slots that a later DEVICE delay
        // replaces (IEEE 1497-2001 5.4.1), as with a library's puts.
        if (context.built->design.bind_primitive_delay_slots() != 0U) {
            context.built->kernel_access.delay_slots = true;
        }
        const auto design_process_count
            = context.built->design.process_count();
        context.simulation = std::make_unique<Simulation>(
            std::move(*context.built),
            context.config.run.max_deltas,
            engine);
        context.simulation->set_foreign_probes(
            context.config.run.foreign_probes);
        context.simulation->set_vhpi_end_of_step_timers(
            context.config.run.vhpi_end_of_step_timers);
        context.simulation->set_output_hook(
            [&context](
                const runtime::simir::ProcessId,
                const std::string_view text,
                const bool newline,
                const runtime::SimulationTick,
                const std::uint64_t) {
                context.output << text;
                if (newline) {
                    context.output << '\n';
                }
            });
        context.simulation->set_report_hook(
            [&context](
                const runtime::simir::ProcessId process_id,
                const std::string_view message,
                const runtime::simir::AssertionSeverity severity,
                const runtime::simir::SourceLocation& source,
                const runtime::SimulationTick,
                const std::uint64_t) {
                if (!source.path.empty()) {
                    context.output << source.path << ':' << source.line << ':'
                                   << source.column << ": ";
                }
                context.output << assertion_severity_name(severity)
                               << "[FSIM-HDL-REPORT]: " << message << '\n';
                diagnostic::SourceSpan span;
                span.path = source.path;
                span.begin.line = source.line;
                span.begin.column = source.column;
                span.end = span.begin;
                context.diagnostics.report(diagnostic::Diagnostic {
                    assertion_diagnostic_severity(severity),
                    "FSIM-TCL-REPORT-0001",
                    std::string { message },
                    std::move(span),
                    { } });
                std::string process = std::to_string(process_id);
                const auto& processes = context.simulation->design_ir().processes();
                const auto process_occurrence = std::ranges::find_if(
                    processes, [&](const semantic::design::ProcessOccurrence& item) {
                        return item.runtime_index == process_id;
                    });
                if (process_occurrence != processes.end()) {
                    process = process_occurrence->name;
                }
                (void)invoke_callback(
                    context,
                    TclCallback::assertion,
                    {
                        std::move(process),
                        std::string { assertion_severity_name(severity) },
                        std::string { message },
                        source.path,
                        std::to_string(source.line),
                        std::to_string(source.column),
                    });
            });
        context.built.reset();
        context.simulation_engine = engine;
        if (foreign) {
            context.foreign = application_detail::attach_foreign_libraries(
                *context.simulation, context.config,
                context.invocation.plusargs, context.diagnostics,
                context.output, application_detail::SimulationOutputSink::callback,
                design_process_count);
            if (!context.foreign) {
                context.simulation.reset();
                context.simulation_engine.reset();
                (void)command_error(
                    interpreter, "a foreign library did not load");
                return false;
            }
        }
        attach_callbacks(context);
        return true;
    }

    const semantic::design::DesignIr* current_design_ir(
        const TclContext& context)
    {
        if (context.simulation) {
            return &context.simulation->design_ir();
        }
        if (context.built) {
            return &context.built->design_ir;
        }
        return nullptr;
    }

    int workspace_command(
        TclContext& context,
        Tcl_Interp* interpreter,
        const Tcl_Size argument_count,
        Tcl_Obj* const arguments[])
    {
        if (argument_count != 1) {
            Tcl_WrongNumArgs(interpreter, 1, arguments, nullptr);
            return TCL_ERROR;
        }
        workspace::Store store(context.config.base_directory);
        std::string error;
        const auto locations = store.library_locations(error);
        if (!locations) {
            context.diagnostics.error("FSIM-WS-TCL001", error);
            return command_error(interpreter, error);
        }
        Tcl_Obj* result = Tcl_NewDictObj();
        dict_put(interpreter, result, "directory",
            string_object(support::path_to_utf8(store.root())));
        dict_put(interpreter, result, "managed_directory",
            string_object(support::path_to_utf8(store.managed_directory())));
        dict_put(interpreter, result, "snapshot",
            string_object(context.invocation.snapshot));
        Tcl_Obj* libraries = Tcl_NewListObj(0, nullptr);
        // The precompiled standard libraries, mapped into every workspace.
        for (const auto& library : standard_library_locations()) {
            Tcl_Obj* entry = Tcl_NewDictObj();
            dict_put(interpreter, entry, "library", string_object(library.name));
            dict_put(interpreter, entry, "path",
                string_object(support::path_to_utf8(library.directory)));
            dict_put(interpreter, entry, "mapped", Tcl_NewBooleanObj(1));
            dict_put(interpreter, entry, "standard", string_object(library.label));
            if (Tcl_ListObjAppendElement(interpreter, libraries, entry) != TCL_OK) {
                return TCL_ERROR;
            }
        }
        for (const auto& library : uvm_library_locations()) {
            Tcl_Obj* entry = Tcl_NewDictObj();
            dict_put(interpreter, entry, "library", string_object(library.name));
            dict_put(interpreter, entry, "path",
                string_object(support::path_to_utf8(library.directory)));
            dict_put(interpreter, entry, "mapped", Tcl_NewBooleanObj(1));
            dict_put(interpreter, entry, "standard", string_object(library.label));
            if (Tcl_ListObjAppendElement(interpreter, libraries, entry) != TCL_OK) {
                return TCL_ERROR;
            }
        }
        for (const auto& location : *locations) {
            Tcl_Obj* entry = Tcl_NewDictObj();
            dict_put(interpreter, entry, "library", string_object(location.name));
            dict_put(interpreter, entry, "path",
                string_object(support::path_to_utf8(location.directory)));
            dict_put(interpreter, entry, "mapped", Tcl_NewBooleanObj(location.mapped));
            if (Tcl_ListObjAppendElement(interpreter, libraries, entry) != TCL_OK) {
                return TCL_ERROR;
            }
        }
        dict_put(interpreter, result, "libraries", libraries);
        Tcl_SetObjResult(interpreter, result);
        return TCL_OK;
    }

    int reload_snapshot(
        TclContext& context,
        Tcl_Interp* interpreter,
        const std::string_view snapshot)
    {
        auto selection = context.invocation;
        selection.snapshot = snapshot;
        diagnostic::Engine load_diagnostics;
        auto built = load_workspace_snapshot(
            selection, context.initial_config, load_diagnostics);
        context.diagnostics.clear();
        for (const auto& diagnostic : load_diagnostics.diagnostics()) {
            context.diagnostics.report(diagnostic);
        }
        if (!built) {
            return command_diagnostic_error(
                context, interpreter, "fsim snapshot load failed");
        }
        std::optional<elaboration::ElaboratedDesign> sdf_baseline;
        std::string sdf_base_cache_key;
        std::vector<std::string> sdf_base_specialization_keys;
        std::shared_ptr<const SdfControlApplication> sdf_control;
        SdfControlRequest sdf_request;
        if (!context.sdf_request.inputs.empty()) {
            sdf_baseline = built->design;
            sdf_base_cache_key = built->cache_key;
            sdf_base_specialization_keys
                = built->specialization_cache_keys;
            auto request = context.sdf_request;
            request.generation = 1U;
            auto planned = plan_sdf_session_inputs(built->design,
                built->time_resolution, built->cache_key,
                std::move(request), context.sdf_resolved_paths,
                context.diagnostics,
                { &built->design_ir, &built->systemverilog_hir });
            if (!planned)
                return command_diagnostic_error(
                    context, interpreter, "SDF snapshot annotation failed");
            apply_sdf_session_cache_identity(*built, *planned->control);
            built->design = std::move(planned->design);
            sdf_request = planned->control->request();
            sdf_control = std::move(planned->control);
        }
        reset_session(context);
        if (context.references) {
            context.references->snapshot_load_completed(true);
        }
        context.invocation.snapshot = std::move(selection.snapshot);
        context.config = context.initial_config;
        context.built = std::move(*built);
        if (sdf_control) {
            context.sdf_baseline_design = std::move(sdf_baseline);
            context.sdf_base_cache_key = std::move(sdf_base_cache_key);
            context.sdf_base_specialization_keys
                = std::move(sdf_base_specialization_keys);
            context.sdf_control = std::move(sdf_control);
            context.sdf_request = std::move(sdf_request);
        }
        Tcl_Obj* result = Tcl_NewDictObj();
        dict_put(interpreter, result, "snapshot",
            string_object(context.invocation.snapshot));
        dict_put(
            interpreter,
            result,
            "top",
            string_object(context.built->design_ir.top()));
        Tcl_Obj* roots = Tcl_NewListObj(0, nullptr);
        for (const auto& root : context.built->design_ir.roots()) {
            if (Tcl_ListObjAppendElement(
                    interpreter, roots,
                    string_object(context.built->design_ir.path(root)))
                != TCL_OK) {
                return TCL_ERROR;
            }
        }
        dict_put(interpreter, result, "roots", roots);
        dict_put(
            interpreter,
            result,
            "signals",
            unsigned_object(static_cast<std::uint64_t>(std::count_if(
                context.built->design_ir.objects().begin(),
                context.built->design_ir.objects().end(),
                [](const auto& object) {
                    return object.kind == semantic::design::ObjectKind::signal
                        && !object.parent_object;
                }))));
        dict_put(
            interpreter,
            result,
            "processes",
            unsigned_object(context.built->design_ir.processes().size()));
        dict_put(
            interpreter,
            result,
            "cache_hit",
            Tcl_NewBooleanObj(context.built->cache_hit));
        Tcl_Obj* mapped_libraries = Tcl_NewListObj(0, nullptr);
        for (const auto& mapped : context.built->mapped_libraries) {
            Tcl_Obj* entry = Tcl_NewDictObj();
            dict_put(interpreter, entry, "library", string_object(mapped.library));
            dict_put(
                interpreter, entry, "metadata_digest",
                string_object(mapped.metadata_digest));
            dict_put(
                interpreter, entry, "units",
                unsigned_object(mapped.unit_checksums.size()));
            dict_put(
                interpreter, entry, "native_accepted",
                Tcl_NewBooleanObj(mapped.native_accepted));
            if (Tcl_ListObjAppendElement(
                    interpreter, mapped_libraries, entry)
                != TCL_OK) {
                return TCL_ERROR;
            }
        }
        dict_put(interpreter, result, "mapped_libraries", mapped_libraries);
        Tcl_SetObjResult(interpreter, result);
        return TCL_OK;
    }

    int load_command(
        TclContext& context,
        Tcl_Interp* interpreter,
        const Tcl_Size argument_count,
        Tcl_Obj* const arguments[])
    {
        if (argument_count < 1 || argument_count > 2) {
            Tcl_WrongNumArgs(interpreter, 1, arguments, "?SNAPSHOT?");
            return TCL_ERROR;
        }
        return reload_snapshot(context, interpreter,
            argument_count == 2
                ? std::string_view { Tcl_GetString(arguments[1]) }
                : std::string_view { context.invocation.snapshot });
    }

    int signals_command(
        TclContext& context,
        Tcl_Interp* interpreter,
        const Tcl_Size argument_count,
        Tcl_Obj* const arguments[])
    {
        if (argument_count != 1) {
            Tcl_WrongNumArgs(interpreter, 1, arguments, nullptr);
            return TCL_ERROR;
        }
        if (!ensure_built(context, interpreter)) {
            return TCL_ERROR;
        }
        Tcl_Obj* result = Tcl_NewListObj(0, nullptr);
        std::vector<std::string_view> paths;
        const auto* design_ir = current_design_ir(context);
        for (const auto& object : design_ir->objects()) {
            const auto signal_bearing_systemc_object = object.kind == semantic::design::ObjectKind::systemc_port
                || object.kind == semantic::design::ObjectKind::systemc_event
                || object.kind == semantic::design::ObjectKind::systemc_signal
                || object.kind == semantic::design::ObjectKind::systemc_export;
            // A variable of an unnamed block has no hierarchical name
            // (IEEE 1800-2023 6.21).
            if (object.no_hierarchical_name) {
                continue;
            }
            if (object.kind == semantic::design::ObjectKind::signal
                || (signal_bearing_systemc_object && object.width != 0)) {
                paths.push_back(design_ir->path(object.path));
            }
        }
        std::sort(paths.begin(), paths.end());
        paths.erase(std::unique(paths.begin(), paths.end()), paths.end());
        for (const auto path : paths) {
            if (Tcl_ListObjAppendElement(
                    interpreter, result, string_object(path))
                != TCL_OK) {
                return TCL_ERROR;
            }
        }
        Tcl_SetObjResult(interpreter, result);
        return TCL_OK;
    }

    int provenance_command(
        TclContext& context,
        Tcl_Interp* interpreter,
        const Tcl_Size argument_count,
        Tcl_Obj* const arguments[])
    {
        if (argument_count < 1 || argument_count > 2) {
            Tcl_WrongNumArgs(interpreter, 1, arguments, "?PATH?");
            return TCL_ERROR;
        }
        if (!ensure_built(context, interpreter)) {
            return TCL_ERROR;
        }
        std::vector<VerilogScopeProvenance> provenance;
        const auto all_provenance = [&] {
            return context.simulation
                ? context.simulation->verilog_scope_provenance()
                : fsim::app::verilog_scope_provenance(*context.built);
        }();
        if (argument_count == 2) {
            const std::string_view path { Tcl_GetString(arguments[1]) };
            const VerilogScopeProvenance* selected = nullptr;
            for (const auto& candidate : all_provenance) {
                const bool owns_path = path == candidate.path
                    || (path.size() > candidate.path.size()
                        && path.starts_with(candidate.path)
                        && path[candidate.path.size()] == '.');
                if (owns_path
                    && (selected == nullptr
                        || candidate.path.size() > selected->path.size())) {
                    selected = &candidate;
                }
            }
            if (selected != nullptr) {
                provenance.push_back(*selected);
            }
        } else {
            provenance = all_provenance;
        }
        Tcl_Obj* result = Tcl_NewListObj(0, nullptr);
        for (const auto& item : provenance) {
            Tcl_Obj* entry = Tcl_NewDictObj();
            dict_put(interpreter, entry, "path", string_object(item.path));
            dict_put(interpreter, entry, "unit_id", unsigned_object(item.unit.value()));
            dict_put(
                interpreter, entry, "source_id", unsigned_object(item.source.value()));
            dict_put(interpreter, entry, "library", string_object(item.library));
            dict_put(interpreter, entry, "unit", string_object(item.unit_name));
            dict_put(
                interpreter, entry, "source_path", string_object(item.source_path));
            dict_put(
                interpreter, entry, "source_line", unsigned_object(item.source_line));
            dict_put(interpreter, entry, "source_column",
                unsigned_object(item.source_column));
            dict_put(interpreter, entry, "language",
                string_object(item.language == semantic::Language::verilog
                        ? "verilog"
                        : "systemverilog"));
            dict_put(interpreter, entry, "standard", string_object(item.standard));
            dict_put(interpreter, entry, "compatibility_profile",
                string_object(item.compatibility_profile));
            if (Tcl_ListObjAppendElement(interpreter, result, entry) != TCL_OK) {
                return TCL_ERROR;
            }
        }
        Tcl_SetObjResult(interpreter, result);
        return TCL_OK;
    }

    std::optional<runtime::simir::SignalId> command_signal(
        TclContext& context,
        Tcl_Interp* interpreter,
        Tcl_Obj* argument)
    {
        if (!ensure_simulation(context, interpreter)) {
            return std::nullopt;
        }
        const std::string path { Tcl_GetString(argument) };
        const auto signal = context.simulation->find_signal(path);
        if (!signal) {
            (void)command_error(
                interpreter, "unknown signal path '" + path + "'");
        }
        return signal;
    }

    int read_command(
        TclContext& context,
        Tcl_Interp* interpreter,
        const Tcl_Size argument_count,
        Tcl_Obj* const arguments[])
    {
        if (argument_count != 2) {
            Tcl_WrongNumArgs(interpreter, 1, arguments, "signal");
            return TCL_ERROR;
        }
        const auto signal = command_signal(context, interpreter, arguments[1]);
        if (!signal) {
            return TCL_ERROR;
        }
        return set_result(
            interpreter,
            context.simulation->read_signal(*signal).to_msb_string());
    }

    int mutate_command(
        TclContext& context,
        Tcl_Interp* interpreter,
        const Tcl_Size argument_count,
        Tcl_Obj* const arguments[],
        const std::string_view operation)
    {
        const bool release = operation == "release";
        if (argument_count != (release ? 2 : 3)) {
            Tcl_WrongNumArgs(
                interpreter,
                1,
                arguments,
                release ? "signal" : "signal value");
            return TCL_ERROR;
        }
        const auto signal = command_signal(context, interpreter, arguments[1]);
        if (!signal) {
            return TCL_ERROR;
        }
        if (release) {
            context.simulation->release_signal(*signal);
            return set_result(
                interpreter,
                context.simulation->read_signal(*signal).to_msb_string());
        }
        const auto& design_objects = context.simulation->design_ir().objects();
        const auto info = std::ranges::find_if(
            design_objects, [&](const semantic::design::Object& object) {
                return object.kind == semantic::design::ObjectKind::signal
                    && !object.parent_object && object.runtime_index == *signal;
            });
        if (info == design_objects.end()) {
            return command_error(
                interpreter, "signal lacks its DesignIR runtime adapter");
        }
        std::string parse_error;
        auto value = parse_value(
            Tcl_GetString(arguments[2]), info->width, parse_error);
        if (!value) {
            return command_error(interpreter, parse_error);
        }
        if (operation == "deposit") {
            context.simulation->deposit_signal(*signal, std::move(*value));
        } else {
            context.simulation->force_signal(*signal, std::move(*value));
        }
        return set_result(
            interpreter,
            context.simulation->read_signal(*signal).to_msb_string());
    }

    int status_command(
        TclContext& context,
        Tcl_Interp* interpreter,
        const Tcl_Size argument_count,
        Tcl_Obj* const arguments[])
    {
        if (argument_count != 1) {
            Tcl_WrongNumArgs(interpreter, 1, arguments, nullptr);
            return TCL_ERROR;
        }
        Tcl_Obj* result = Tcl_NewDictObj();
        dict_put(
            interpreter,
            result,
            "state",
            string_object(simulation_state(context)));
        dict_put(
            interpreter,
            result,
            "time",
            unsigned_object(
                context.simulation ? context.simulation->now() : 0));
        dict_put(
            interpreter,
            result,
            "delta",
            unsigned_object(
                context.simulation ? context.simulation->delta() : 0));
        Tcl_SetObjResult(interpreter, result);
        return TCL_OK;
    }

    SdfDelaySelection tcl_sdf_selection(const std::string_view value)
    {
        if (value == "min") {
            return SdfDelaySelection::Minimum;
        }
        if (value == "typ") {
            return SdfDelaySelection::Typical;
        }
        if (value == "max") {
            return SdfDelaySelection::Maximum;
        }
        throw std::invalid_argument { "SDF selection must be min, typ, or max" };
    }

    int sdf_control_error(
        TclContext& context,
        Tcl_Interp* interpreter,
        const SdfControlResult& result)
    {
        if (result.diagnostics.empty()) {
            return command_error(interpreter, "SDF control failed");
        }
        for (const auto& entry : result.diagnostics) {
            context.diagnostics.error(entry.code, entry.message);
        }
        return command_error(interpreter, result.diagnostics.back().message);
    }

    void put_sdf_summary(
        Tcl_Interp* interpreter,
        Tcl_Obj* dictionary,
        const SdfControlApplication* application)
    {
        const SdfControlSummary empty;
        const auto& summary = application ? application->summary() : empty;
        dict_put(
            interpreter, dictionary, "inputs", unsigned_object(summary.input_count));
        dict_put(
            interpreter, dictionary, "files", unsigned_object(summary.file_count));
        dict_put(interpreter,
            dictionary,
            "paths",
            unsigned_object(summary.applied_path_count));
        dict_put(interpreter,
            dictionary,
            "timing_checks",
            unsigned_object(summary.applied_timing_check_count));
        dict_put(interpreter,
            dictionary,
            "report_entries",
            unsigned_object(summary.report_entry_count));
        dict_put(interpreter,
            dictionary,
            "generation",
            unsigned_object(summary.generation));
        dict_put(interpreter,
            dictionary,
            "effective",
            Tcl_NewBooleanObj(summary.effective));
        dict_put(interpreter,
            dictionary,
            "truncated",
            Tcl_NewBooleanObj(summary.report_truncated));
        dict_put(interpreter,
            dictionary,
            "identity",
            string_object(application ? application->semantic_identity() : ""));
    }

    int sdf_command(
        TclContext& context,
        Tcl_Interp* interpreter,
        const Tcl_Size argument_count,
        Tcl_Obj* const arguments[])
    {
        if (argument_count == 2
            && std::string_view { Tcl_GetString(arguments[1]) } == "status") {
            Tcl_Obj* result = Tcl_NewDictObj();
            put_sdf_summary(interpreter, result, context.sdf_control.get());
            Tcl_SetObjResult(interpreter, result);
            return TCL_OK;
        }
        if (argument_count == 2
            && std::string_view { Tcl_GetString(arguments[1]) } == "report") {
            Tcl_Obj* result = Tcl_NewListObj(0, nullptr);
            if (context.sdf_control) {
                for (const auto& entry : context.sdf_control->report()) {
                    Tcl_Obj* item = Tcl_NewDictObj();
                    dict_put(interpreter,
                        item,
                        "kind",
                        string_object(entry.kind == SdfControlEntryKind::Input
                                ? "input"
                                : entry.kind == SdfControlEntryKind::Path ? "path"
                                                                          : "timing_check"));
                    dict_put(interpreter,
                        item,
                        "source",
                        string_object(entry.source_identity));
                    dict_put(interpreter,
                        item,
                        "object",
                        string_object(entry.object_identity));
                    dict_put(interpreter,
                        item,
                        "identity",
                        string_object(entry.canonical_identity));
                    if (Tcl_ListObjAppendElement(interpreter, result, item) != TCL_OK) {
                        return TCL_ERROR;
                    }
                }
            }
            Tcl_SetObjResult(interpreter, result);
            return TCL_OK;
        }
        if (argument_count < 4 || argument_count > 7
            || std::string_view { Tcl_GetString(arguments[1]) } != "configure") {
            Tcl_WrongNumArgs(interpreter,
                1,
                arguments,
                "status|report|configure source root ?cell? ?min|typ|max? ?reportLimit?");
            return TCL_ERROR;
        }
        if (context.callback_depth != 0
            && (!context.simulation
                || !context.simulation->at_sdf_reannotation_safe_point())) {
            return command_error(
                interpreter, "SDF configuration is not safe inside a callback");
        }
        SdfControlRequest candidate = context.sdf_request;
        candidate.generation = 0U;
        candidate.phase = context.lifecycle_started ? SdfControlPhase::Simulate
                                                    : SdfControlPhase::Elaborate;
        const auto source = std::string { Tcl_GetString(arguments[2]) };
        const auto root = std::string { Tcl_GetString(arguments[3]) };
        const auto cell = argument_count >= 5
            ? std::string { Tcl_GetString(arguments[4]) }
            : std::string { "*" };
        if (source.empty() || root.empty() || cell.empty()) {
            return command_error(
                interpreter, "SDF source, root, and cell must be non-empty");
        }
        if (argument_count >= 6) {
            candidate.selection = tcl_sdf_selection(Tcl_GetString(arguments[5]));
        }
        if (argument_count == 7) {
            Tcl_WideInt limit = 0;
            if (Tcl_GetWideIntFromObj(interpreter, arguments[6], &limit) != TCL_OK
                || limit <= 0) {
                return command_error(
                    interpreter, "SDF report limit must be a positive integer");
            }
            candidate.report_limit = static_cast<std::size_t>(limit);
        }
        candidate.inputs.push_back(SdfControlInput { source,
            root,
            cell,
            static_cast<std::uint64_t>(candidate.inputs.size()),
            0 });
        auto resolved_paths = context.sdf_resolved_paths;
        resolved_paths.push_back(std::filesystem::absolute(
            fsim::support::path_from_utf8(source)).lexically_normal());
        auto configured = apply_sdf_control(std::move(candidate));
        if (!configured.ok()) {
            return sdf_control_error(context, interpreter, configured);
        }
        if (context.simulation || context.built) {
            const auto* design = context.simulation
                ? &context.simulation->design() : &context.built->design;
            if (!context.sdf_baseline_design) {
                context.sdf_baseline_design = *design;
                if (context.built) {
                    context.sdf_base_cache_key = context.built->cache_key;
                    context.sdf_base_specialization_keys
                        = context.built->specialization_cache_keys;
                }
            }
            auto effective_request = configured.application->request();
            effective_request.generation = context.sdf_control
                ? context.sdf_control->summary().generation + 1U : 1U;
            auto planned = plan_sdf_session_inputs(
                *context.sdf_baseline_design,
                context.simulation ? context.simulation->time_resolution()
                                   : context.built->time_resolution,
                context.sdf_base_cache_key.empty()
                    ? std::string_view { "tcl-sdf-session" }
                    : std::string_view { context.sdf_base_cache_key },
                std::move(effective_request), resolved_paths,
                context.diagnostics,
                context.simulation
                    ? SdfPortSource { &context.simulation->design_ir(),
                          &context.simulation->systemverilog_hir() }
                    : SdfPortSource { &context.built->design_ir,
                          &context.built->systemverilog_hir });
            if (!planned)
                return command_diagnostic_error(
                    context, interpreter, "SDF annotation failed");
            auto next_request = planned->control->request();
            std::string next_cache_key;
            std::vector<std::string> next_specialization_keys;
            if (context.built) {
                next_cache_key = context.sdf_base_cache_key;
                next_specialization_keys = context.sdf_base_specialization_keys;
                apply_sdf_session_cache_identity(next_cache_key,
                    next_specialization_keys, *planned->control);
            }
            if (context.simulation) {
                auto committed = context.simulation->commit_sdf_reannotation(
                    *planned->control->effective(), &planned->design,
                    planned->device_gates);
                if (!committed.ok()) {
                    for (const auto& entry : committed.diagnostics)
                        context.diagnostics.error(entry.code, entry.message);
                    return command_diagnostic_error(
                        context, interpreter, "SDF annotation commit failed");
                }
            } else {
                context.built->design = std::move(planned->design);
                context.built->cache_key = std::move(next_cache_key);
                context.built->specialization_cache_keys
                    = std::move(next_specialization_keys);
            }
            context.sdf_control = std::move(planned->control);
            context.sdf_request = std::move(next_request);
        } else {
            context.sdf_control = std::move(configured.application);
            context.sdf_request = context.sdf_control->request();
        }
        context.sdf_resolved_paths = std::move(resolved_paths);
        Tcl_Obj* result = Tcl_NewDictObj();
        put_sdf_summary(interpreter, result, context.sdf_control.get());
        Tcl_SetObjResult(interpreter, result);
        return TCL_OK;
    }

    int clear_diagnostics_command(
        TclContext& context,
        Tcl_Interp* interpreter,
        const Tcl_Size argument_count,
        Tcl_Obj* const arguments[])
    {
        if (argument_count != 1) {
            Tcl_WrongNumArgs(interpreter, 1, arguments, nullptr);
            return TCL_ERROR;
        }
        context.diagnostics.clear();
        return set_result(interpreter, "0");
    }

    int diagnostics_command(
        TclContext& context,
        Tcl_Interp* interpreter,
        const Tcl_Size argument_count,
        Tcl_Obj* const arguments[])
    {
        if (argument_count != 1) {
            Tcl_WrongNumArgs(interpreter, 1, arguments, nullptr);
            return TCL_ERROR;
        }
        Tcl_Obj* result = Tcl_NewListObj(0, nullptr);
        for (const auto& entry : context.diagnostics.diagnostics()) {
            Tcl_Obj* item = Tcl_NewDictObj();
            dict_put(
                interpreter,
                item,
                "severity",
                string_object(diagnostic::to_string(entry.severity)));
            dict_put(
                interpreter, item, "code", string_object(entry.code));
            dict_put(
                interpreter, item, "message", string_object(entry.message));
            dict_put(
                interpreter, item, "path", string_object(entry.span.path));
            dict_put(
                interpreter,
                item,
                "line",
                unsigned_object(entry.span.begin.line));
            dict_put(
                interpreter,
                item,
                "column",
                unsigned_object(entry.span.begin.column));
            if (Tcl_ListObjAppendElement(interpreter, result, item) != TCL_OK) {
                return TCL_ERROR;
            }
        }
        Tcl_SetObjResult(interpreter, result);
        return TCL_OK;
    }

    int on_command(
        TclContext& context,
        Tcl_Interp* interpreter,
        const Tcl_Size argument_count,
        Tcl_Obj* const arguments[])
    {
        if (argument_count != 3) {
            Tcl_WrongNumArgs(
                interpreter, 1, arguments, "EVENT COMMAND_PREFIX");
            return TCL_ERROR;
        }
        const std::string_view event { Tcl_GetString(arguments[1]) };
        const auto kind = callback_kind(event);
        if (!kind) {
            return command_error(
                interpreter,
                "callback event must be safe_point, value_change, assertion, or "
                "lifecycle");
        }
        Tcl_Size word_count { };
        Tcl_Obj** words { };
        if (Tcl_ListObjGetElements(
                interpreter, arguments[2], &word_count, &words)
            != TCL_OK) {
            return TCL_ERROR;
        }
        if (word_count == 0) {
            return command_error(
                interpreter, "callback command prefix cannot be empty");
        }
        auto& callback = context.callbacks.at(static_cast<std::size_t>(*kind));
        callback.clear();
        callback.reserve(static_cast<std::size_t>(word_count));
        for (Tcl_Size index = 0; index < word_count; ++index) {
            callback.emplace_back(Tcl_GetString(words[index]));
        }
        attach_callbacks(context);
        return set_result(interpreter, event);
    }

    int off_command(
        TclContext& context,
        Tcl_Interp* interpreter,
        const Tcl_Size argument_count,
        Tcl_Obj* const arguments[])
    {
        if (argument_count != 2) {
            Tcl_WrongNumArgs(interpreter, 1, arguments, "EVENT");
            return TCL_ERROR;
        }
        const std::string_view event { Tcl_GetString(arguments[1]) };
        const auto kind = callback_kind(event);
        if (!kind) {
            return command_error(
                interpreter,
                "callback event must be safe_point, value_change, assertion, or "
                "lifecycle");
        }
        context.callbacks.at(static_cast<std::size_t>(*kind)).clear();
        return set_result(interpreter, event);
    }

    int callbacks_command(
        TclContext& context,
        Tcl_Interp* interpreter,
        const Tcl_Size argument_count,
        Tcl_Obj* const arguments[])
    {
        if (argument_count != 1) {
            Tcl_WrongNumArgs(interpreter, 1, arguments, nullptr);
            return TCL_ERROR;
        }
        Tcl_Obj* result = Tcl_NewDictObj();
        for (const auto kind : {
                 TclCallback::safe_point,
                 TclCallback::value_change,
                 TclCallback::assertion,
                 TclCallback::lifecycle,
             }) {
            Tcl_Obj* prefix = Tcl_NewListObj(0, nullptr);
            for (const auto& word :
                context.callbacks.at(static_cast<std::size_t>(kind))) {
                if (Tcl_ListObjAppendElement(
                        interpreter, prefix, string_object(word))
                    != TCL_OK) {
                    return TCL_ERROR;
                }
            }
            dict_put(interpreter, result, callback_name(kind), prefix);
        }
        Tcl_SetObjResult(interpreter, result);
        return TCL_OK;
    }

    int stop_command(
        TclContext& context,
        Tcl_Interp* interpreter,
        const Tcl_Size argument_count,
        Tcl_Obj* const arguments[])
    {
        if (argument_count != 1) {
            Tcl_WrongNumArgs(interpreter, 1, arguments, nullptr);
            return TCL_ERROR;
        }
        if (!ensure_simulation(context, interpreter)) {
            return TCL_ERROR;
        }
        context.simulation->request_stop();
        return set_result(interpreter, "stop_requested");
    }

    std::string_view assertion_severity_name(
        const runtime::simir::AssertionSeverity severity)
    {
        switch (severity) {
        case runtime::simir::AssertionSeverity::note:
            return "note";
        case runtime::simir::AssertionSeverity::warning:
            return "warning";
        case runtime::simir::AssertionSeverity::error:
            return "error";
        case runtime::simir::AssertionSeverity::failure:
            return "failure";
        }
        return "error";
    }

    diagnostic::Severity assertion_diagnostic_severity(
        const runtime::simir::AssertionSeverity severity)
    {
        switch (severity) {
        case runtime::simir::AssertionSeverity::note:
            return diagnostic::Severity::note;
        case runtime::simir::AssertionSeverity::warning:
            return diagnostic::Severity::warning;
        case runtime::simir::AssertionSeverity::error:
            return diagnostic::Severity::error;
        case runtime::simir::AssertionSeverity::failure:
            return diagnostic::Severity::fatal;
        }
        return diagnostic::Severity::error;
    }

    int report_assertion(
        TclContext& context,
        Tcl_Interp* interpreter,
        const runtime::simir::AssertionError& error)
    {
        const auto& source = error.source();
        if (!error.reported()) {
            diagnostic::SourceSpan span;
            span.path = source.path;
            span.begin.line = source.line;
            span.begin.column = source.column;
            span.end = span.begin;
            // A failed language check is the run's FSIM-RUN-CHECK error
            // (F-K-V174), not an assertion statement.
            const bool check
                = error.check() != runtime::simir::RunTimeCheck::none;
            context.diagnostics.report(diagnostic::Diagnostic {
                assertion_diagnostic_severity(error.severity()),
                check ? "FSIM-RUN-CHECK" : "FSIM-TCL-ASSERT-0001",
                check ? error.message() : std::string { error.what() },
                std::move(span),
                { } });
            std::string process = std::to_string(error.process());
            const auto& processes = context.simulation->design_ir().processes();
            const auto process_occurrence = std::ranges::find_if(
                processes, [&](const semantic::design::ProcessOccurrence& item) {
                    return item.runtime_index == error.process();
                });
            if (process_occurrence != processes.end()) {
                process = process_occurrence->name;
            }
            (void)invoke_callback(
                context,
                TclCallback::assertion,
                {
                    std::move(process),
                    std::string {
                        assertion_severity_name(error.severity()) },
                    error.what(),
                    source.path,
                    std::to_string(source.line),
                    std::to_string(source.column),
                });
        }
        (void)invoke_callback(
            context, TclCallback::lifecycle, { "stopped" });
        if (context.callback_error) {
            auto callback_error = std::move(*context.callback_error);
            context.callback_error.reset();
            return command_error(interpreter, callback_error);
        }
        return command_error(interpreter, error.what());
    }

    int run_command(
        TclContext& context,
        Tcl_Interp* interpreter,
        const Tcl_Size argument_count,
        Tcl_Obj* const arguments[])
    {
        if (argument_count < 1 || argument_count > 2) {
            Tcl_WrongNumArgs(interpreter, 1, arguments, "?until?");
            return TCL_ERROR;
        }
        if (!ensure_simulation(context, interpreter)) {
            return TCL_ERROR;
        }
        std::optional<runtime::SimulationTick> until;
        if (argument_count == 2) {
            std::string parse_error;
            until = parse_time(
                Tcl_GetString(arguments[1]),
                context.simulation->time_resolution(),
                parse_error);
            if (!until) {
                return command_error(interpreter, parse_error);
            }
        }
        if (context.simulation->finished()) {
            return command_error(interpreter, "simulation has finished");
        }
        context.simulation->clear_stop();
        if (!context.lifecycle_started) {
            context.lifecycle_started = true;
            if (!invoke_callback(
                    context, TclCallback::lifecycle, { "started" })) {
                auto error = std::move(*context.callback_error);
                context.callback_error.reset();
                return command_error(interpreter, error);
            }
        }
        runtime::RunResult run;
        try {
            run = context.simulation->run(until);
        } catch (const runtime::simir::AssertionError& error) {
            return report_assertion(context, interpreter, error);
        }
        Tcl_Obj* result = Tcl_NewDictObj();
        std::string_view status = "stopped";
        if (run.status == runtime::RunStatus::completed) {
            status = "completed";
        } else if (run.status == runtime::RunStatus::time_limit) {
            status = "time_limit";
        }
        dict_put(interpreter, result, "status", string_object(status));
        dict_put(interpreter, result, "time", unsigned_object(run.time));
        dict_put(interpreter, result, "delta", unsigned_object(run.delta));
        dict_put(
            interpreter,
            result,
            "callbacks",
            unsigned_object(run.callbacks_executed));
        const std::string lifecycle_event = context.simulation->finished()
            ? "finished"
            : run.status == runtime::RunStatus::time_limit ? "time_limit"
                                                           : "stopped";
        (void)invoke_callback(
            context, TclCallback::lifecycle, { lifecycle_event });
        if (context.callback_error) {
            auto error = std::move(*context.callback_error);
            context.callback_error.reset();
            return command_error(interpreter, error);
        }
        Tcl_SetObjResult(interpreter, result);
        return TCL_OK;
    }

    // fsim::save FILE ?incremental?: write the run state of the loaded
    // simulation to FILE (IEEE 1800-2023 D.9 $save, $incsave). The session
    // must be at a save point: between run commands, at the end of a time
    // slot.
    int save_command(
        TclContext& context,
        Tcl_Interp* const interpreter,
        const Tcl_Size argument_count,
        Tcl_Obj* const arguments[])
    {
        if (argument_count < 2 || argument_count > 3) {
            Tcl_WrongNumArgs(interpreter, 1, arguments, "FILE ?incremental?");
            return TCL_ERROR;
        }
        bool incremental = false;
        if (argument_count == 3) {
            if (std::string_view { Tcl_GetString(arguments[2]) } != "incremental") {
                return command_error(
                    interpreter, "the optional argument must be incremental");
            }
            incremental = true;
        }
        if (!ensure_simulation(context, interpreter)) {
            return TCL_ERROR;
        }
        const std::string file { Tcl_GetString(arguments[1]) };
        const auto saved = context.simulation->save_state(
            fsim::support::path_from_utf8(file), incremental);
        if (!saved.ok) {
            return command_error(interpreter, saved.error);
        }
        Tcl_SetObjResult(interpreter, Tcl_NewStringObj(file.data(),
            tcl_size(file.size())));
        return TCL_OK;
    }

    // fsim::restart FILE: restore the run state of the loaded simulation from
    // a file written by fsim::save, $save or --save-at (IEEE 1800-2023 D.9
    // $restart). The simulation must have been loaded with the same design
    // and the same command line.
    int restart_command(
        TclContext& context,
        Tcl_Interp* const interpreter,
        const Tcl_Size argument_count,
        Tcl_Obj* const arguments[])
    {
        if (argument_count != 2) {
            Tcl_WrongNumArgs(interpreter, 1, arguments, "FILE");
            return TCL_ERROR;
        }
        if (!ensure_simulation(context, interpreter)) {
            return TCL_ERROR;
        }
        const std::string file { Tcl_GetString(arguments[1]) };
        const auto restored = context.simulation->restore_state(
            fsim::support::path_from_utf8(file));
        if (!restored.ok) {
            return command_error(interpreter, restored.error);
        }
        Tcl_SetObjResult(interpreter, Tcl_NewStringObj(file.data(),
            tcl_size(file.size())));
        return TCL_OK;
    }

    int execute_debug_command(
        TclContext& context,
        Tcl_Interp* interpreter,
        const std::vector<std::string>& command)
    {
        if (!ensure_simulation(
                context, interpreter, SimulationEngine::debug)) {
            return TCL_ERROR;
        }
        if (!context.debugger) {
            context.debug_output = std::make_unique<std::ostringstream>();
            context.debug_error = std::make_unique<std::ostringstream>();
            context.simulation->start();
            context.debugger = std::make_unique<DebuggerControl>(
                *context.simulation,
                *context.debug_output,
                *context.debug_error,
                context.config,
                context.diagnostics);
        }

        context.debug_output->str({ });
        context.debug_output->clear();
        context.debug_error->str({ });
        context.debug_error->clear();
        context.debugger->execute(command);
        if (context.callback_error) {
            auto callback_error = std::move(*context.callback_error);
            context.callback_error.reset();
            return command_error(interpreter, callback_error);
        }
        const auto error = context.debug_error->str();
        if (!error.empty()) {
            return command_error(interpreter, error);
        }
        auto output = context.debug_output->str();
        while (!output.empty()
            && (output.back() == '\n' || output.back() == '\r')) {
            output.pop_back();
        }
        return set_result(interpreter, output);
    }

    int debug_command(
        TclContext& context,
        Tcl_Interp* interpreter,
        const Tcl_Size argument_count,
        Tcl_Obj* const arguments[])
    {
        if (argument_count < 2) {
            Tcl_WrongNumArgs(
                interpreter, 1, arguments, "command ?argument ...?");
            return TCL_ERROR;
        }
        std::vector<std::string> command;
        command.reserve(static_cast<std::size_t>(argument_count - 1));
        for (Tcl_Size index = 1; index < argument_count; ++index) {
            command.emplace_back(Tcl_GetString(arguments[index]));
        }
        return execute_debug_command(context, interpreter, command);
    }

    int trace_command(
        TclContext& context,
        Tcl_Interp* interpreter,
        const Tcl_Size argument_count,
        Tcl_Obj* const arguments[])
    {
        if (argument_count < 2) {
            Tcl_WrongNumArgs(
                interpreter, 1, arguments,
                "configure|disable|status|report|add|add_all|remove|clear|list|flush|close");
            return TCL_ERROR;
        }
        const auto apply_configuration
            = [&](project::RunSection candidate)
            -> std::shared_ptr<const TraceControlApplication> {
            auto applied = apply_trace_control(trace_control_request(candidate,
                TraceControlSurface::Tcl, TraceControlPhase::Simulate));
            if (!applied.ok()) {
                command_error(interpreter, applied.diagnostics.front().message);
                return { };
            }
            publish_trace_control(*applied.application, context.config.run);
            return applied.application;
        };
        const std::string_view operation { Tcl_GetString(arguments[1]) };
        if (operation == "configure") {
            if (argument_count < 3) {
                Tcl_WrongNumArgs(
                    interpreter, 2, arguments,
                    "FILE ?-format VALUE? ?-compression VALUE? ?-select GLOB? ?-report-limit COUNT? ?-lifecycle configured|disabled? ?FILTER ...?");
                return TCL_ERROR;
            }
            if (context.simulation) {
                return command_error(
                    interpreter,
                    "trace output must be configured before simulation starts");
            }
            auto candidate = context.config.run;
            std::filesystem::path path { Tcl_GetString(arguments[2]) };
            if (path.is_relative()) {
                path = context.config.base_directory / path;
            }
            candidate.trace_file = path.lexically_normal();
            candidate.trace_filters.clear();
            candidate.trace_enabled = true;
            for (Tcl_Size index = 3; index < argument_count; ++index) {
                const std::string_view option { Tcl_GetString(arguments[index]) };
                if (option == "-format") {
                    if (++index >= argument_count) {
                        return command_error(
                            interpreter, "trace -format requires a value");
                    }
                    const auto parsed = project::parse_trace_format(
                        Tcl_GetString(arguments[index]));
                    if (!parsed) {
                        return command_error(interpreter,
                            "trace format must be auto, vcd, or fst");
                    }
                    candidate.trace_format = *parsed;
                } else if (option == "-compression") {
                    if (++index >= argument_count) {
                        return command_error(interpreter,
                            "trace -compression requires a value");
                    }
                    const auto parsed = project::parse_trace_compression(
                        Tcl_GetString(arguments[index]));
                    if (!parsed) {
                        return command_error(interpreter,
                            "trace compression must be auto, none, or deterministic");
                    }
                    candidate.trace_compression = *parsed;
                } else if (option == "-select") {
                    if (++index >= argument_count) {
                        return command_error(
                            interpreter, "trace -select requires a glob");
                    }
                    candidate.trace_filters.emplace_back(
                        Tcl_GetString(arguments[index]));
                } else if (option == "-report-limit") {
                    if (++index >= argument_count) {
                        return command_error(interpreter,
                            "trace -report-limit requires a positive integer");
                    }
                    Tcl_WideInt limit = 0;
                    if (Tcl_GetWideIntFromObj(
                            interpreter, arguments[index], &limit)
                            != TCL_OK
                        || limit <= 0
                        || static_cast<std::uint64_t>(limit)
                            > std::numeric_limits<std::size_t>::max()) {
                        return command_error(interpreter,
                            "trace report limit must be a positive size");
                    }
                    candidate.trace_report_limit
                        = static_cast<std::size_t>(limit);
                } else if (option == "-lifecycle") {
                    if (++index >= argument_count) {
                        return command_error(interpreter,
                            "trace -lifecycle requires configured or disabled");
                    }
                    const std::string_view lifecycle {
                        Tcl_GetString(arguments[index])
                    };
                    if (lifecycle == "configured" || lifecycle == "enabled") {
                        candidate.trace_enabled = true;
                    } else if (lifecycle == "disabled" || lifecycle == "off") {
                        candidate.trace_enabled = false;
                    } else {
                        return command_error(interpreter,
                            "trace lifecycle must be configured or disabled");
                    }
                } else if (option.starts_with('-')) {
                    return command_error(interpreter,
                        "unknown trace configure option '"
                            + std::string { option } + "'");
                } else {
                    candidate.trace_filters.emplace_back(option);
                }
            }
            const auto application = apply_configuration(std::move(candidate));
            if (!application) {
                return TCL_ERROR;
            }
            return set_result(
                interpreter,
                fsim::support::path_to_utf8(application->request().output));
        }
        if (operation == "disable" && argument_count == 2) {
            if (context.simulation) {
                return command_error(
                    interpreter,
                    "trace output must be disabled before simulation starts");
            }
            auto candidate = context.config.run;
            candidate.trace_file.reset();
            candidate.trace_filters.clear();
            candidate.trace_enabled = false;
            if (!apply_configuration(std::move(candidate))) {
                return TCL_ERROR;
            }
            return set_result(interpreter, "");
        }
        if ((operation == "status" || operation == "report")
            && argument_count == 2) {
            auto configured = apply_trace_control(trace_control_request(
                context.config.run, TraceControlSurface::Tcl,
                TraceControlPhase::Simulate));
            if (!configured.ok()) {
                return command_error(
                    interpreter, configured.diagnostics.front().message);
            }
            if (operation == "report") {
                Tcl_Obj* result = Tcl_NewListObj(0, nullptr);
                const auto runtime_report = context.debugger
                    ? context.debugger->trace_report()
                    : std::span<const TraceControlReportEntry> { };
                const auto report = runtime_report.empty()
                    ? configured.application->report()
                    : runtime_report;
                for (const auto& entry : report) {
                    Tcl_Obj* item = Tcl_NewDictObj();
                    dict_put(interpreter, item, "kind",
                        string_object(trace_control_entry_kind_name(entry.kind)));
                    dict_put(interpreter, item, "name", string_object(entry.name));
                    dict_put(interpreter, item, "value", string_object(entry.value));
                    dict_put(interpreter, item, "identity",
                        string_object(entry.canonical_identity));
                    if (Tcl_ListObjAppendElement(interpreter, result, item)
                        != TCL_OK) {
                        return TCL_ERROR;
                    }
                }
                Tcl_SetObjResult(interpreter, result);
                return TCL_OK;
            }
            std::string runtime_status;
            auto status = configured.application->status();
            if (context.debugger) {
                if (const auto live = context.debugger->trace_status()) {
                    status = *live;
                }
                context.debug_output->str({ });
                context.debug_output->clear();
                context.debug_error->str({ });
                context.debug_error->clear();
                context.debugger->execute({ "trace", "status" });
                const auto debug_error = context.debug_error->str();
                if (!debug_error.empty()) {
                    return command_error(interpreter, debug_error);
                }
                runtime_status = context.debug_output->str();
                while (!runtime_status.empty()
                    && (runtime_status.back() == '\n'
                        || runtime_status.back() == '\r')) {
                    runtime_status.pop_back();
                }
            }
            Tcl_Obj* result = Tcl_NewDictObj();
            dict_put(
                interpreter,
                result,
                "file",
                string_object(fsim::support::path_to_utf8(
                    configured.application->request().output)));
            dict_put(interpreter, result, "format",
                string_object(project::to_string(
                    status.effective_format)));
            dict_put(interpreter, result, "compression",
                string_object(project::to_string(
                    status.effective_compression)));
            dict_put(interpreter, result, "lifecycle",
                string_object(trace_lifecycle_name(
                    status.lifecycle)));
            Tcl_Obj* filters = Tcl_NewListObj(0, nullptr);
            for (const auto& filter : configured.application->request().selection) {
                if (Tcl_ListObjAppendElement(
                        interpreter, filters, string_object(filter))
                    != TCL_OK) {
                    return TCL_ERROR;
                }
            }
            dict_put(interpreter, result, "filters", filters);
            dict_put(interpreter, result, "report_count",
                Tcl_NewWideIntObj(static_cast<Tcl_WideInt>(
                    status.report_entry_count)));
            dict_put(interpreter, result, "report_truncated",
                Tcl_NewBooleanObj(status.report_truncated));
            dict_put(interpreter, result, "identity",
                string_object(configured.application->semantic_identity()));
            dict_put(
                interpreter, result, "runtime",
                string_object(runtime_status));
            Tcl_SetObjResult(interpreter, result);
            return TCL_OK;
        }
        // The debugger's own trace vocabulary names add_all as "all"; Tcl
        // keeps every tracing subcommand a verb.
        if (operation == "all") {
            return command_error(
                interpreter, "unknown tracing subcommand 'all'; use add_all");
        }
        std::vector<std::string> command { "trace" };
        command.reserve(static_cast<std::size_t>(argument_count));
        for (Tcl_Size index = 1; index < argument_count; ++index) {
            command.emplace_back(Tcl_GetString(arguments[index]));
        }
        if (operation == "add_all") {
            command[1] = "all";
        }
        return execute_debug_command(context, interpreter, command);
    }

    int fsim_command(
        void* client_data,
        Tcl_Interp* interpreter,
        const Tcl_Size argument_count,
        Tcl_Obj* const arguments[]) noexcept
    {
        auto& context = *static_cast<TclContext*>(client_data);
        try {
            const std::string_view command { Tcl_GetString(arguments[0]) };
            if (context.callback_depth != 0
                && command != "::fsim::get_workspace"
                && command != "fsim::get_workspace"
                && command != "::fsim::get_signals"
                && command != "fsim::get_signals"
                && command != "::fsim::get_provenance"
                && command != "fsim::get_provenance"
                && command != "::fsim::read_signal"
                && command != "fsim::read_signal"
                && command != "::fsim::get_simulation"
                && command != "fsim::get_simulation"
                && command != "::fsim::get_diagnostics"
                && command != "fsim::get_diagnostics"
                && command != "::fsim::clear_diagnostics"
                && command != "fsim::clear_diagnostics"
                && command != "::fsim::sdf"
                && command != "fsim::sdf"
                && command != "::fsim::stop"
                && command != "fsim::stop") {
                return command_error(
                    interpreter,
                    "this fsim command is not safe inside a simulation callback");
            }
            if (command == "::fsim::get_workspace"
                || command == "fsim::get_workspace") {
                return workspace_command(
                    context, interpreter, argument_count, arguments);
            }
            if (command == "::fsim::load_snapshot" || command == "fsim::load_snapshot") {
                return load_command(
                    context, interpreter, argument_count, arguments);
            }
            if (command == "::fsim::get_signals" || command == "fsim::get_signals") {
                return signals_command(
                    context, interpreter, argument_count, arguments);
            }
            if (command == "::fsim::get_provenance"
                || command == "fsim::get_provenance") {
                return provenance_command(
                    context, interpreter, argument_count, arguments);
            }
            if (command == "::fsim::read_signal" || command == "fsim::read_signal") {
                return read_command(
                    context, interpreter, argument_count, arguments);
            }
            if (command == "::fsim::deposit_signal"
                || command == "fsim::deposit_signal") {
                return mutate_command(
                    context,
                    interpreter,
                    argument_count,
                    arguments,
                    "deposit");
            }
            if (command == "::fsim::force_signal" || command == "fsim::force_signal") {
                return mutate_command(
                    context,
                    interpreter,
                    argument_count,
                    arguments,
                    "force");
            }
            if (command == "::fsim::release_signal"
                || command == "fsim::release_signal") {
                return mutate_command(
                    context,
                    interpreter,
                    argument_count,
                    arguments,
                    "release");
            }
            if (command == "::fsim::run" || command == "fsim::run") {
                return run_command(
                    context, interpreter, argument_count, arguments);
            }
            if (command == "::fsim::save" || command == "fsim::save") {
                return save_command(
                    context, interpreter, argument_count, arguments);
            }
            if (command == "::fsim::restart" || command == "fsim::restart") {
                return restart_command(
                    context, interpreter, argument_count, arguments);
            }
            if (command == "::fsim::get_simulation"
                || command == "fsim::get_simulation") {
                return status_command(
                    context, interpreter, argument_count, arguments);
            }
            if (command == "::fsim::get_diagnostics"
                || command == "fsim::get_diagnostics") {
                return diagnostics_command(
                    context, interpreter, argument_count, arguments);
            }
            if (command == "::fsim::clear_diagnostics"
                || command == "fsim::clear_diagnostics") {
                return clear_diagnostics_command(
                    context, interpreter, argument_count, arguments);
            }
            if (command == "::fsim::sdf" || command == "fsim::sdf") {
                return sdf_command(
                    context, interpreter, argument_count, arguments);
            }
            if (command == "::fsim::add_callback" || command == "fsim::add_callback") {
                return on_command(
                    context, interpreter, argument_count, arguments);
            }
            if (command == "::fsim::remove_callback"
                || command == "fsim::remove_callback") {
                return off_command(
                    context, interpreter, argument_count, arguments);
            }
            if (command == "::fsim::get_callbacks"
                || command == "fsim::get_callbacks") {
                return callbacks_command(
                    context, interpreter, argument_count, arguments);
            }
            if (command == "::fsim::stop" || command == "fsim::stop") {
                return stop_command(
                    context, interpreter, argument_count, arguments);
            }
            if (command == "::fsim::tracing" || command == "fsim::tracing") {
                return trace_command(
                    context, interpreter, argument_count, arguments);
            }
            if (command == "::fsim::debug" || command == "fsim::debug") {
                return debug_command(
                    context, interpreter, argument_count, arguments);
            }
            return command_error(interpreter, "unknown fsim Tcl command");
        } catch (const std::exception& exception) {
            return command_error(interpreter, exception.what());
        } catch (...) {
            return command_error(
                interpreter, "unknown failure in an fsim Tcl command");
        }
    }

#endif

} // namespace fsim::app::tcl_detail
