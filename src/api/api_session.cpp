// SPDX-License-Identifier: Apache-2.0
#include "api_internal.hpp"
#include "fsim/support/path.hpp"

#include <limits>
#include <map>
#include <set>
#include <tuple>
#include <unordered_set>

namespace fsim::api::detail {

std::mutex registry_mutex;
std::unordered_map<fsim_session_t, std::shared_ptr<Session>> sessions;
std::atomic_uint64_t next_session{1};

CallbackGuard::CallbackGuard(Session& value) : session(value) {
  session.callback_depth.fetch_add(1, std::memory_order_acq_rel);
}

CallbackGuard::~CallbackGuard() {
  session.callback_depth.fetch_sub(1, std::memory_order_acq_rel);
}

std::shared_ptr<Session> find_session(const fsim_session_t handle) {
  std::lock_guard lock(registry_mutex);
  const auto iterator = sessions.find(handle);
  return iterator == sessions.end() ? nullptr : iterator->second;
}

fsim_string_view_t view(const std::string_view value) noexcept {
  return {value.data(), value.size()};
}

fsim_severity_t convert_severity(
    const fsim::diagnostic::Severity severity) noexcept {
  switch (severity) {
    case fsim::diagnostic::Severity::note:
      return FSIM_SEVERITY_NOTE;
    case fsim::diagnostic::Severity::warning:
      return FSIM_SEVERITY_WARNING;
    case fsim::diagnostic::Severity::error:
      return FSIM_SEVERITY_ERROR;
    case fsim::diagnostic::Severity::fatal:
      return FSIM_SEVERITY_FATAL;
  }
  return FSIM_SEVERITY_ERROR;
}

fsim_safe_point_kind_t convert_safe_point_kind(
    const fsim::runtime::simir::ExecutionPointKind kind) noexcept {
  using Kind = fsim::runtime::simir::ExecutionPointKind;
  switch (kind) {
    case Kind::statement:
      return FSIM_SAFE_POINT_STATEMENT;
    case Kind::call:
      return FSIM_SAFE_POINT_CALL;
    case Kind::wait:
      return FSIM_SAFE_POINT_WAIT;
    case Kind::assertion:
      return FSIM_SAFE_POINT_ASSERTION;
    case Kind::process_entry:
      return FSIM_SAFE_POINT_PROCESS_ENTRY;
    case Kind::process_suspend:
      return FSIM_SAFE_POINT_PROCESS_SUSPEND;
    // Not delivered to the API (Simulation::install_execution_point_hooks).
    case Kind::call_return:
    case Kind::frame_start:
    case Kind::frame_end:
    case Kind::thread_start:
    case Kind::thread_end:
    case Kind::thread_enter:
    case Kind::object_created:
    case Kind::assertion_pass:
    case Kind::assertion_fail:
    case Kind::block_exit:
    case Kind::call_value:
      return FSIM_SAFE_POINT_CALL;
  }
  return FSIM_SAFE_POINT_SCHEDULER;
}

fsim_scheduler_phase_t convert_scheduler_phase(
    const fsim::runtime::SchedulerPhase phase) noexcept {
  using Phase = fsim::runtime::SchedulerPhase;
  switch (phase) {
    case Phase::active:
      return FSIM_SCHEDULER_PHASE_ACTIVE;
    case Phase::inactive:
      return FSIM_SCHEDULER_PHASE_INACTIVE;
    case Phase::update:
      return FSIM_SCHEDULER_PHASE_UPDATE;
    case Phase::observed:
        return FSIM_SCHEDULER_PHASE_OBSERVED;
    case Phase::reactive:
      return FSIM_SCHEDULER_PHASE_REACTIVE;
    case Phase::re_inactive:
        return FSIM_SCHEDULER_PHASE_RE_INACTIVE;
    case Phase::re_update:
        return FSIM_SCHEDULER_PHASE_RE_UPDATE;
    case Phase::postponed:
      return FSIM_SCHEDULER_PHASE_POSTPONED;
  }
  return FSIM_SCHEDULER_PHASE_UNKNOWN;
}

bool valid_struct_header(
    const std::uint32_t struct_size,
    const std::uint32_t api_version,
    const std::size_t required_size) noexcept {
  return struct_size >= required_size && api_version == FSIM_API_VERSION;
}

bool struct_contains(
    const std::uint32_t struct_size,
    const std::size_t offset,
    const std::size_t field_size) noexcept {
  return offset <= struct_size && field_size <= struct_size - offset;
}

fsim_status_t with_session(
    const fsim_session_t handle,
    const std::function<fsim_status_t(Session&)>& function) noexcept {
  try {
    auto session = find_session(handle);
    if (!session) {
      return FSIM_STATUS_INVALID_HANDLE;
    }
    std::lock_guard lock(session->mutex);
    if (session->destroyed.load(std::memory_order_acquire)) {
      return FSIM_STATUS_INVALID_HANDLE;
    }
    // The design file a load decodes its VHDL HIR from on first use
    // changed meanwhile (Q-C4-9): reported, not an internal error (audit
    // X9).
    try {
      return function(*session);
    } catch (const fsim::app::DesignArtifactChanged& changed) {
      session->diagnostics.error("FSIM-WS-006", changed.what());
      return FSIM_STATUS_IO_ERROR;
    }
  } catch (const std::bad_alloc&) {
    return FSIM_STATUS_INTERNAL_ERROR;
  } catch (...) {
    return FSIM_STATUS_INTERNAL_ERROR;
  }
}

bool ready(Session& session, const std::string_view operation) {
  if (session.simulation) {
    return true;
  }
  session.diagnostics.error(
      "FSIM-API-0003",
      std::string(operation) + " requires a successfully built design");
  return false;
}

void advance_design_generation(Session& session) noexcept {
  ++session.design_generation;
  if (session.design_generation == 0) {
    ++session.design_generation;
  }
}

fsim_object_t object_handle(
    const Session& session,
    const std::uint32_t payload) noexcept {
  return (static_cast<fsim_object_t>(session.design_generation) << 32U)
      | payload;
}

bool current_object(
    const Session& session,
    const fsim_object_t object) noexcept {
  return static_cast<std::uint32_t>(object >> 32U)
      == session.design_generation;
}

std::uint32_t object_payload(const fsim_object_t object) noexcept {
  return static_cast<std::uint32_t>(object & UINT32_MAX);
}

fsim_object_t systemc_object_handle(
    const Session& session, const std::size_t object) {
  if (object > kSystemCObjectIndexMask) {
    return FSIM_INVALID_OBJECT;
  }
  return object_handle(
      session,
      kSystemCObjectPayload | static_cast<std::uint32_t>(object));
}

std::optional<std::size_t> object_systemc(
    const Session& session, const fsim_object_t object) {
  if (!session.simulation || !current_object(session, object)) {
    return std::nullopt;
  }
  const auto payload = object_payload(object);
  if ((payload & ~kSystemCObjectIndexMask) != kSystemCObjectPayload) {
    return std::nullopt;
  }
  const auto index =
      static_cast<std::size_t>(payload & kSystemCObjectIndexMask);
  if (index >= session.systemc_design_object_by_object.size()) {
    return std::nullopt;
  }
  return index;
}

const fsim::semantic::design::Object* design_systemc_object(
    const Session& session, const std::size_t object) noexcept {
  if (!session.simulation
      || object >= session.systemc_design_object_by_object.size()) {
    return nullptr;
  }
  const auto id = session.systemc_design_object_by_object[object];
  return id ? &session.simulation->design_ir().objects()[id->value()]
            : nullptr;
}

const fsim::semantic::design::ProcessOccurrence* design_systemc_process(
    const Session& session, const std::size_t object) noexcept {
  if (!session.simulation
      || object >= session.systemc_design_process_by_object.size()) {
    return nullptr;
  }
  const auto id = session.systemc_design_process_by_object[object];
  return id ? &session.simulation->design_ir().processes()[id->value()]
            : nullptr;
}

std::optional<std::size_t> systemc_adapter_for_object(
    const Session& session,
    const fsim::semantic::design::ObjectId object) noexcept {
  const auto found = std::ranges::find(
      session.systemc_design_object_by_object,
      std::optional<fsim::semantic::design::ObjectId>{object});
  return found == session.systemc_design_object_by_object.end()
      ? std::nullopt
      : std::optional<std::size_t>{static_cast<std::size_t>(
            std::distance(
                session.systemc_design_object_by_object.begin(), found))};
}

std::optional<std::size_t> systemc_adapter_for_process(
    const Session& session,
    const fsim::semantic::design::ProcessOccurrenceId process) noexcept {
  const auto found = std::ranges::find(
      session.systemc_design_process_by_object,
      std::optional<fsim::semantic::design::ProcessOccurrenceId>{process});
  return found == session.systemc_design_process_by_object.end()
      ? std::nullopt
      : std::optional<std::size_t>{static_cast<std::size_t>(
            std::distance(
                session.systemc_design_process_by_object.begin(), found))};
}

const fsim::semantic::design::Object* design_signal(
    const Session& session,
    const fsim::runtime::simir::SignalId signal) noexcept {
  if (!session.simulation) {
    return nullptr;
  }
  const auto& objects = session.simulation->design_ir().objects();
  const auto found = std::ranges::find_if(
      objects, [&](const fsim::semantic::design::Object& candidate) {
        return candidate.kind == fsim::semantic::design::ObjectKind::signal
            && !candidate.parent_object
            && candidate.runtime_index == signal;
      });
  return found == objects.end() ? nullptr : &*found;
}

const fsim::semantic::design::ProcessOccurrence* design_process(
    const Session& session, const std::size_t process) noexcept {
  if (!session.simulation) {
    return nullptr;
  }
  const auto& processes = session.simulation->design_ir().processes();
  const auto found = std::ranges::find_if(
      processes,
      [&](const fsim::semantic::design::ProcessOccurrence& candidate) {
        return candidate.runtime_index == process;
      });
  return found == processes.end() ? nullptr : &*found;
}

DesignSourceLocation design_source(
    const Session& session,
    const std::optional<fsim::semantic::SourceSpanId> source) {
  if (!session.simulation || !source) {
    return {};
  }
  const auto& semantics = session.simulation->semantics();
  if (source->value() >= semantics.source_spans().size()) {
    return {};
  }
  const auto& span = semantics.source_spans()[source->value()];
  if (span.file.value() >= semantics.source_files().size()) {
    return {};
  }
  return {
      span.logical_name.empty()
          ? semantics.source_files()[span.file.value()].physical_name
          : span.logical_name,
      span.begin.line,
      span.begin.column};
}

fsim_object_t debug_systemc_object_handle(
    const Session& session, const std::size_t object) {
  const auto* design_object = design_systemc_object(session, object);
  const auto* design_process_object = design_systemc_process(session, object);
  if (design_object == nullptr && design_process_object == nullptr) {
    return FSIM_INVALID_OBJECT;
  }
  if (design_object != nullptr
      && design_object->kind
          == fsim::semantic::design::ObjectKind::systemc_module) {
    const auto& design = session.simulation->design_ir();
    if (!has_synthetic_root(design)
        && is_design_root(design, design.path(design_object->path))) {
      return root_handle(session);
    }
    if (object < session.systemc_scope_by_object.size()
        && session.systemc_scope_by_object[object]) {
      return scope_handle(
          session, *session.systemc_scope_by_object[object]);
    }
  }
  return systemc_object_handle(session, object);
}

fsim_object_t root_handle(const Session& session) noexcept {
  return object_handle(session, kRootPayload);
}

fsim_object_t signal_handle(
    const Session& session,
    const fsim::runtime::simir::SignalId signal) {
  if (signal > kObjectIndexMask) {
    return FSIM_INVALID_OBJECT;
  }
  return object_handle(session, kSignalPayload | signal);
}

std::optional<fsim::runtime::simir::SignalId> object_signal(
    const Session& session,
    const fsim_object_t object) {
  if (!session.simulation || !current_object(session, object)) {
    return std::nullopt;
  }
  if (const auto systemc = object_systemc(session, object)) {
    const auto* design_object = design_systemc_object(session, *systemc);
    if (design_object == nullptr || design_object->width == 0
        || design_object->runtime_index
            > std::numeric_limits<fsim::runtime::simir::SignalId>::max()) {
      return std::nullopt;
    }
    return static_cast<fsim::runtime::simir::SignalId>(
        design_object->runtime_index);
  }
  const auto payload = object_payload(object);
  if ((payload & ~kObjectIndexMask) != kSignalPayload) {
    return std::nullopt;
  }
  const auto index = payload & kObjectIndexMask;
  if (index > std::numeric_limits<fsim::runtime::simir::SignalId>::max()
      || design_signal(
             session,
             static_cast<fsim::runtime::simir::SignalId>(index)) == nullptr) {
    return std::nullopt;
  }
  return static_cast<fsim::runtime::simir::SignalId>(index);
}

fsim_object_t process_handle(const Session& session, const std::size_t process) {
  if (process < session.systemc_object_by_process.size()
      && session.systemc_object_by_process[process]) {
    return systemc_object_handle(
        session, *session.systemc_object_by_process[process]);
  }
  if (process > kObjectIndexMask) {
    return FSIM_INVALID_OBJECT;
  }
  return object_handle(
      session, kProcessPayload | static_cast<std::uint32_t>(process));
}

std::optional<std::size_t> object_process(
    const Session& session,
    const fsim_object_t object) {
  if (!session.simulation) {
    return std::nullopt;
  }
  if (!current_object(session, object)) {
    return std::nullopt;
  }
  if (const auto systemc = object_systemc(session, object)) {
    const auto* process = design_systemc_process(session, *systemc);
    if (process == nullptr) {
      return std::nullopt;
    }
    return static_cast<std::size_t>(process->runtime_index);
  }
  const auto payload = object_payload(object);
  if ((payload & ~kObjectIndexMask) != kProcessPayload) {
    return std::nullopt;
  }
  const auto index = payload & kObjectIndexMask;
  if (design_process(session, index) == nullptr) {
    return std::nullopt;
  }
  return static_cast<std::size_t>(index);
}

fsim_object_t variable_handle(
    const Session& session, const std::size_t variable) {
  if (variable > kObjectIndexMask) {
    return FSIM_INVALID_OBJECT;
  }
  return object_handle(
      session,
      kVariablePayload | static_cast<std::uint32_t>(variable));
}

std::optional<std::size_t> object_variable(
    const Session& session,
    const fsim_object_t object) {
  if (!session.simulation || !current_object(session, object)) {
    return std::nullopt;
  }
  const auto payload = object_payload(object);
  if ((payload & ~kObjectIndexMask) != kVariablePayload) {
    return std::nullopt;
  }
  const auto index =
      static_cast<std::size_t>(payload & kObjectIndexMask);
  if (index >= session.variables.size()) {
    return std::nullopt;
  }
  return index;
}

fsim_object_t scope_handle(
    const Session& session, const std::size_t scope) {
  if (scope > kScopeIndexMask - kScopePayloadBase) {
    return FSIM_INVALID_OBJECT;
  }
  return object_handle(
      session,
      kScopePayloadBase + static_cast<std::uint32_t>(scope));
}

std::optional<std::size_t> object_scope(
    const Session& session,
    const fsim_object_t object) {
  if (!session.simulation || !current_object(session, object)) {
    return std::nullopt;
  }
  const auto payload = object_payload(object);
  if ((payload & ~kScopeIndexMask) != 0
      || payload < kScopePayloadBase) {
    return std::nullopt;
  }
  const auto index =
      static_cast<std::size_t>(payload - kScopePayloadBase);
  if (index >= session.scopes.size()) {
    return std::nullopt;
  }
  return index;
}

fsim_object_t driver_handle(
    const Session& session, const std::size_t driver) {
  if (driver > kDriverIndexMask) {
    return FSIM_INVALID_OBJECT;
  }
  return object_handle(
      session,
      kDriverPayload | static_cast<std::uint32_t>(driver));
}

std::optional<std::size_t> object_driver(
    const Session& session,
    const fsim_object_t object) {
  if (!session.simulation || !current_object(session, object)) {
    return std::nullopt;
  }
  const auto payload = object_payload(object);
  if ((payload & ~kDriverIndexMask) != kDriverPayload) {
    return std::nullopt;
  }
  const auto index =
      static_cast<std::size_t>(payload & kDriverIndexMask);
  if (index >= session.drivers.size()) {
    return std::nullopt;
  }
  return index;
}


std::optional<std::size_t> debug_scope_of(const Session& session,
    const std::optional<fsim::semantic::design::HierarchyScopeId> scope) {
  if (!scope || scope->value() >= session.debug_scope_by_design_scope.size()) {
    return std::nullopt;
  }
  return session.debug_scope_by_design_scope[scope->value()];
}

namespace {

// The DesignIR scopes the debug API publishes as scopes (gate BE H5): the
// instances (HDL, SystemC module) other than the design root, and the
// generate blocks. Another scope's objects belong to its nearest enclosing
// debug scope.
std::optional<ScopeObjectKind> debug_scope_kind(
    const fsim::semantic::design::DesignIr& design,
    const fsim::semantic::design::HierarchyScope& scope) {
  using Kind = fsim::semantic::design::HierarchyScopeKind;
  switch (scope.kind) {
    case Kind::root:
    case Kind::instance:
    case Kind::package:
    case Kind::primitive_instance:
      if (!scope.instance && !scope.object) {
        return std::nullopt;
      }
      // A root scope's name is its whole path.
      if (!scope.parent && !has_synthetic_root(design)
          && is_design_root(design, scope.name)) {
        return std::nullopt;
      }
      return ScopeObjectKind::instance;
    case Kind::generate_block:
      return ScopeObjectKind::generate;
    default:
      return std::nullopt;
  }
}

DebugChildren& children_of(
    Session& session, const std::optional<std::size_t> scope) {
  return scope ? session.scope_children[*scope] : session.root_children;
}

} // namespace

bool rebuild_debug_objects(Session& session) {
  session.scopes.clear();
  session.process_names.clear();
  session.variables.clear();
  session.drivers.clear();
  session.systemc_scope_by_object.clear();
  session.systemc_object_by_process.clear();
  session.systemc_design_object_by_object.clear();
  session.systemc_design_process_by_object.clear();
  session.debug_scope_by_design_scope.clear();
  session.process_scope.clear();
  session.process_leaf.clear();
  session.systemc_parent_scope.clear();
  session.scope_children.clear();
  session.process_children.clear();
  session.root_children = { };
  session.signal_drivers.clear();
  if (!session.simulation) {
    return true;
  }
  const auto fail = [&] {
    session.scopes.clear();
    session.variables.clear();
    session.scope_children.clear();
    session.process_children.clear();
    session.root_children = { };
    return false;
  };
  const auto& runtime_design = session.simulation->runtime_adapter();
  const auto& design = session.simulation->design_ir();
  const auto process_count = design.processes().size();
  const auto& systemc_objects = runtime_design.systemc_objects();
  if (systemc_objects.size() > kSystemCObjectIndexMask) {
    return false;
  }
  session.systemc_scope_by_object.resize(systemc_objects.size());
  session.systemc_object_by_process.resize(process_count);
  session.systemc_design_object_by_object.resize(systemc_objects.size());
  session.systemc_design_process_by_object.resize(systemc_objects.size());
  session.systemc_parent_scope.resize(systemc_objects.size());

  using SystemCKind = fsim::elaboration::SystemCNamedObjectKind;
  std::vector<std::optional<std::size_t>> adapter_by_object(
      design.objects().size());
  for (std::size_t index = 0; index < systemc_objects.size(); ++index) {
    const auto& adapter = systemc_objects[index];
    if (adapter.kind == SystemCKind::process) {
      const auto boundary = std::ranges::find_if(
          design.boundaries(), [&](const auto& candidate) {
            return candidate.kind
                    == fsim::semantic::design::BoundaryKind::systemc_process
                && design.path(candidate.path) == adapter.name
                && candidate.process;
          });
      if (boundary == design.boundaries().end()) {
        return false;
      }
      session.systemc_design_process_by_object[index] = *boundary->process;
      const auto process = static_cast<std::size_t>(
          design.processes()[boundary->process->value()].runtime_index);
      if (process >= session.systemc_object_by_process.size()) {
        return false;
      }
      session.systemc_object_by_process[process] = index;
      continue;
    }
    const auto expected_kind = [&] {
      using ObjectKind = fsim::semantic::design::ObjectKind;
      switch (adapter.kind) {
        case SystemCKind::module:
        case SystemCKind::foreign_child:
          return ObjectKind::systemc_module;
        case SystemCKind::port:
          return ObjectKind::systemc_port;
        case SystemCKind::event:
          return ObjectKind::systemc_event;
        case SystemCKind::primitive_channel:
          return ObjectKind::systemc_channel;
        case SystemCKind::signal:
          return ObjectKind::systemc_signal;
        case SystemCKind::export_object:
          return ObjectKind::systemc_export;
        case SystemCKind::process:
          break;
      }
      return ObjectKind::systemc_module;
    }();
    const auto object = std::ranges::find_if(
        design.objects(), [&](const auto& candidate) {
          return candidate.kind == expected_kind
              && design.path(candidate.path) == adapter.name;
        });
    if (object == design.objects().end()) {
      return false;
    }
    session.systemc_design_object_by_object[index] = object->id;
    adapter_by_object[object->id.value()] = index;
  }

  // The debug scopes, from the scope table: a scope's parent comes before
  // it there (gate BE H5).
  const auto& design_scopes = design.scopes();
  session.debug_scope_by_design_scope.resize(design_scopes.size());
  // Each scope's path: its parent's and its own name (DesignIr::scope_path).
  std::vector<std::string> design_scope_paths(design_scopes.size());
  for (std::size_t index = 0; index < design_scopes.size(); ++index) {
    const auto& scope = design_scopes[index];
    design_scope_paths[index] = scope.parent
        ? design_scope_paths[scope.parent->value()] + "." + scope.name
        : scope.name;
    const auto parent = scope.parent
        ? session.debug_scope_by_design_scope[scope.parent->value()]
        : std::nullopt;
    const auto kind = debug_scope_kind(design, scope);
    if (!kind) {
      session.debug_scope_by_design_scope[index] = parent;
      continue;
    }
    if (session.scopes.size() > kScopeIndexMask - kScopePayloadBase) {
      return fail();
    }
    ScopeObject debug;
    debug.kind = *kind;
    debug.parent_scope = parent;
    debug.full_name = design_scope_paths[index];
    debug.name = scope.name;
    if (scope.object) {
      // A SystemC module instance.
      const auto& object = design.objects()[scope.object->value()];
      const auto source = design_source(session, object.source);
      debug.type_name = object.external_type;
      debug.source = { std::string { source.path }, source.line,
          source.column };
      debug.systemc_object = adapter_by_object[scope.object->value()];
    } else if (scope.instance) {
      const auto& instance = design.instances()[scope.instance->value()];
      debug.type_name = instance.target;
      debug.source = { std::string {
          design_source(session, instance.source).path }, 1, 1 };
    } else {
      debug.type_name = "generate";
      debug.source = parent ? fsim::runtime::simir::SourceLocation {
          session.scopes[*parent].source.path, 1, 1 }
          : fsim::runtime::simir::SourceLocation { std::string { }, 1, 1 };
    }
    const auto debug_index = session.scopes.size();
    if (debug.systemc_object) {
      session.systemc_scope_by_object[*debug.systemc_object] = debug_index;
    }
    session.scopes.push_back(std::move(debug));
    session.scope_children.emplace_back();
    children_of(session, parent).scopes.push_back(debug_index);
    session.debug_scope_by_design_scope[index] = debug_index;
  }

  // SystemC objects and processes: children of the scope holding them; a
  // module is listed as its scope.
  std::unordered_map<std::uint64_t, std::vector<std::size_t>>
      value_adapters_by_runtime;
  for (std::size_t index = 0; index < systemc_objects.size(); ++index) {
    const auto* object = design_systemc_object(session, index);
    const auto* process = design_systemc_process(session, index);
    const auto parent = debug_scope_of(session,
        object != nullptr ? object->scope
            : process != nullptr ? process->scope
                                 : std::nullopt);
    session.systemc_parent_scope[index] = parent;
    if (object != nullptr
        && object->kind
            == fsim::semantic::design::ObjectKind::systemc_module) {
      continue;
    }
    if (object != nullptr && object->width != 0) {
      value_adapters_by_runtime[object->runtime_index].push_back(index);
    }
    children_of(session, parent).systemc.push_back(index);
  }

  // Signals: children of their scope's debug scope, unless a SystemC
  // object of the same name there stands for the same signal.
  for (const auto& signal : design.objects()) {
    if (signal.kind != fsim::semantic::design::ObjectKind::signal
        || signal.parent_object) {
      continue;
    }
    const auto parent = debug_scope_of(session, signal.scope);
    if (const auto adapters = value_adapters_by_runtime.find(
            signal.runtime_index);
        adapters != value_adapters_by_runtime.end()
        && std::ranges::any_of(adapters->second, [&](const std::size_t adapter) {
             return design_systemc_object(session, adapter)->name
                     == signal.name
                 && session.systemc_parent_scope[adapter] == parent;
           })) {
      continue;
    }
    children_of(session, parent).signals.push_back(
        static_cast<fsim::runtime::simir::SignalId>(signal.runtime_index));
  }

  std::unordered_set<std::string_view> scope_names;
  for (const auto& scope : session.scopes) {
    scope_names.insert(scope.full_name);
  }
  session.process_names.resize(process_count);
  session.process_scope.resize(process_count);
  session.process_leaf.resize(process_count);
  session.process_children.resize(process_count);
  // A process's lexical scopes, by (process, parent scope, name).
  std::map<std::tuple<std::size_t, std::size_t, std::string_view>,
      std::size_t> lexical_scopes;
  constexpr auto no_parent = std::numeric_limits<std::size_t>::max();
  std::vector<std::pair<std::size_t, std::optional<std::size_t>>>
      process_parents;
  process_parents.reserve(process_count);
  for (const auto& occurrence : design.processes()) {
    const auto process = static_cast<std::size_t>(occurrence.runtime_index);
    if (process >= process_count) {
      return false;
    }
    const auto& program = session.simulation->process_program(
        static_cast<fsim::runtime::simir::ProcessId>(process));
    for (std::size_t local = 0;
         local < program.debug_locals.size(); ++local) {
      const auto& debug_local = program.debug_locals[local];
      // A function's result register and a method's receiver belong to the
      // foreign interfaces.
      if (debug_local.frame.role
              == fsim::runtime::simir::DebugFrameRole::result
          || debug_local.frame.role
              == fsim::runtime::simir::DebugFrameRole::receiver) {
        continue;
      }
      std::optional<std::size_t> parent_scope;
      auto full_name = occurrence.name;
      for (const auto& segment : debug_local.scope_path) {
        full_name += ".";
        full_name += segment;
        const auto key = std::tuple { process,
            parent_scope.value_or(no_parent), std::string_view { segment } };
        if (const auto found = lexical_scopes.find(key);
            found != lexical_scopes.end()) {
          parent_scope = found->second;
          continue;
        }
        if (session.scopes.size() > kScopeIndexMask - kScopePayloadBase) {
          return fail();
        }
        const auto lexical = session.scopes.size();
        session.scopes.push_back(ScopeObject {
            ScopeObjectKind::lexical,
            process,
            parent_scope,
            full_name,
            "scope",
            debug_local.source,
            std::nullopt,
            segment });
        session.scope_children.emplace_back();
        (parent_scope ? session.scope_children[*parent_scope]
                      : session.process_children[process])
            .scopes.push_back(lexical);
        lexical_scopes.emplace(key, lexical);
        scope_names.insert(session.scopes.back().full_name);
        parent_scope = lexical;
      }
      if (session.variables.size() > kObjectIndexMask) {
        return fail();
      }
      (parent_scope ? session.scope_children[*parent_scope]
                    : session.process_children[process])
          .variables.push_back(session.variables.size());
      session.variables.push_back({
          process,
          local,
          parent_scope,
          occurrence.name + "." + debug_local.name,
          debug_local.leaf});
    }
    // Its own name: within its scope's path (gate BE H5).
    const auto parent = debug_scope_of(session, occurrence.scope);
    session.process_scope[process] = parent;
    auto leaf = occurrence.name;
    if (occurrence.scope) {
      const auto& scope = design_scopes[occurrence.scope->value()];
      const std::string_view scope_path
          = design_scope_paths[occurrence.scope->value()];
      const std::string_view name = occurrence.name;
      if (name == scope_path) {
        leaf = scope.name;
      } else if (name.size() > scope_path.size()
          && name.starts_with(scope_path) && name[scope_path.size()] == '.') {
        leaf = std::string { name.substr(scope_path.size() + 1U) };
      }
    }
    auto name = occurrence.name;
    if (scope_names.contains(name)) {
      name += ".$process";
      leaf = "$process";
    }
    session.process_names[process] = std::move(name);
    session.process_leaf[process] = std::move(leaf);
    if (!session.systemc_object_by_process[process]) {
      children_of(session, parent).processes.push_back(process);
    }
  }

  std::set<std::pair<std::size_t, fsim::runtime::simir::SignalId>>
      driver_pairs;
  std::map<fsim::runtime::simir::SignalId, std::size_t> driver_ordinals;
  for (const auto& driver : design.drivers()) {
    const auto& object = design.objects()[driver.object.value()];
    const auto& process = design.processes()[driver.process.value()];
    if (object.runtime_index
            > std::numeric_limits<fsim::runtime::simir::SignalId>::max()
        || process.runtime_index >= process_count) {
      return false;
    }
    const auto signal = static_cast<fsim::runtime::simir::SignalId>(
        object.runtime_index);
    if (!driver_pairs.emplace(process.runtime_index, signal).second) {
      continue;
    }
    if (session.drivers.size() > kDriverIndexMask) {
      return false;
    }
    const auto ordinal = driver_ordinals[signal]++;
    auto name = "$driver[" + std::to_string(ordinal) + "]";
    session.signal_drivers[signal].push_back(session.drivers.size());
    session.drivers.push_back(DriverObject{
        signal,
        process.runtime_index,
        std::string { design.path(object.path) } + "." + name,
        std::move(name)});
  }
  return true;
}


bool variable_initialized(
    Session& session, const VariableObject& variable) {
  try {
    (void)session.simulation->read_process_local(
        static_cast<fsim::runtime::simir::ProcessId>(
            variable.process),
        variable.local);
    return true;
  } catch (const std::logic_error&) {
    return false;
  }
}

bool scope_entered(Session& session, const ScopeObject& scope) {
  if (scope.kind != ScopeObjectKind::lexical || !scope.process) {
    return false;
  }
  const auto prefix = scope.full_name + ".";
  for (const auto& variable : session.variables) {
    if (variable.process == *scope.process
        && variable.full_name.starts_with(prefix)
        && variable_initialized(session, variable)) {
      return true;
    }
  }
  return false;
}

void lifecycle(Session& session, const fsim_lifecycle_event_t event) {
  if (session.callbacks.lifecycle) {
    CallbackGuard guard{session};
    session.callbacks.lifecycle(
        session.handle, event, session.callbacks.user_data);
  }
}

void invoke_safe_point(
    Session& session,
    fsim::runtime::Scheduler& scheduler,
    const fsim_object_t process,
    const fsim::runtime::simir::ExecutionPoint* point,
    const std::optional<fsim::runtime::SchedulerPhase> phase) {
  if (session.stop_requested.exchange(false, std::memory_order_relaxed)) {
    session.external_stop_seen.store(true, std::memory_order_relaxed);
    scheduler.request_stop();
  }
  if (session.callbacks.safe_point) {
    CallbackGuard guard{session};
    session.callbacks.safe_point(
        session.handle,
        process,
        scheduler.now(),
        scheduler.delta(),
        session.callbacks.user_data);
  }
  if (session.callbacks.safe_point_info) {
    fsim_safe_point_info_t info{};
    info.struct_size = sizeof(info);
    info.api_version = FSIM_API_VERSION;
    info.process = process;
    info.time = scheduler.now();
    info.delta = scheduler.delta();
    info.instruction = UINT64_MAX;
    info.kind = FSIM_SAFE_POINT_SCHEDULER;
    info.phase = FSIM_SCHEDULER_PHASE_UNKNOWN;
    info.provenance_unit_id = UINT32_MAX;
    info.provenance_source_id = UINT32_MAX;
    std::optional<fsim::app::VerilogScopeProvenance> provenance;
    if (point != nullptr) {
      info.instruction = point->instruction;
      info.kind = convert_safe_point_kind(point->kind);
      info.source_path = view(point->source.path);
      info.source_line = point->source.line;
      info.source_column = point->source.column;
      const auto occurrence = std::ranges::find_if(
          session.simulation->design_ir().processes(),
          [&](const auto& candidate) {
            return candidate.runtime_index == point->process;
          });
      if (occurrence != session.simulation->design_ir().processes().end()) {
        provenance = session.simulation->verilog_scope_provenance(
            occurrence->name);
      }
      if (!provenance && point->process < session.process_names.size()) {
        provenance = session.simulation->verilog_scope_provenance(
            session.process_names.at(point->process));
      }
      if (!provenance && !point->source.path.empty()) {
        const auto candidates
            = session.simulation->verilog_scope_provenance();
        const auto source_owner = std::ranges::find_if(
            candidates, [&](const auto& candidate) {
              return candidate.source_path == point->source.path.str()
                  || fsim::support::path_from_utf8(candidate.source_path)
                          .filename()
                      == fsim::support::path_from_utf8(
                             point->source.path.str())
                             .filename();
            });
        if (source_owner != candidates.end()) {
          provenance = *source_owner;
        }
      }
    } else if (phase) {
      info.phase = convert_scheduler_phase(*phase);
    }
    if (provenance) {
      info.provenance_unit = view(provenance->semantic_unit);
      info.provenance_source_path = view(provenance->source_path);
      info.provenance_language = view(
          provenance->language == fsim::semantic::Language::verilog
              ? "verilog" : "systemverilog");
      info.provenance_standard = view(provenance->standard);
      info.provenance_compatibility_profile
          = view(provenance->compatibility_profile);
      info.provenance_unit_id = provenance->unit.value();
      info.provenance_source_id = provenance->source.value();
      info.provenance_source_line = provenance->source_line;
      info.provenance_source_column = provenance->source_column;
    }
    CallbackGuard guard{session};
    session.callbacks.safe_point_info(
        session.handle, &info, session.callbacks.user_data);
  }
}

void attach_callbacks(Session& session) {
  auto* state = &session;
  session.simulation->set_signal_change_hook(
      [state](
          const fsim::runtime::simir::SignalId signal,
          const fsim::runtime::PackedLogic4&,
          const fsim::runtime::SimulationTick time,
          const std::uint64_t delta) {
        if (state->callbacks.value_change) {
          CallbackGuard guard{*state};
          state->callbacks.value_change(
              state->handle,
              signal_handle(*state, signal),
              time,
              delta,
              state->callbacks.user_data);
        }
      });
  session.simulation->set_safe_point_hook(
      [state](
          fsim::runtime::Scheduler& scheduler,
          const fsim::runtime::SchedulerPhase phase) {
        invoke_safe_point(
            *state,
            scheduler,
            FSIM_INVALID_OBJECT,
            nullptr,
            phase);
      });
  session.simulation->set_report_hook(
      [state](
          const fsim::runtime::simir::ProcessId process,
          const std::string_view message,
          const fsim::runtime::simir::AssertionSeverity severity,
          const fsim::runtime::simir::SourceLocation& source,
          const fsim::runtime::SimulationTick,
          const std::uint64_t) {
        fsim::diagnostic::Severity diagnostic_severity =
            fsim::diagnostic::Severity::error;
        switch (severity) {
        case fsim::runtime::simir::AssertionSeverity::note:
          diagnostic_severity = fsim::diagnostic::Severity::note;
          break;
        case fsim::runtime::simir::AssertionSeverity::warning:
          diagnostic_severity = fsim::diagnostic::Severity::warning;
          break;
        case fsim::runtime::simir::AssertionSeverity::error:
          diagnostic_severity = fsim::diagnostic::Severity::error;
          break;
        case fsim::runtime::simir::AssertionSeverity::failure:
          diagnostic_severity = fsim::diagnostic::Severity::fatal;
          break;
        }
        fsim::diagnostic::SourceSpan span;
        span.path = source.path;
        span.begin.line = source.line;
        span.begin.column = source.column;
        span.end = span.begin;
        state->diagnostics.report(fsim::diagnostic::Diagnostic{
            diagnostic_severity,
            "FSIM-API-REPORT-0001",
            std::string{message},
            std::move(span),
            {}});
        if (!state->callbacks.assertion) {
          return;
        }
        const auto& stored =
            state->diagnostics.diagnostics().back();
        fsim_diagnostic_t diagnostic{};
        diagnostic.struct_size = sizeof(diagnostic);
        diagnostic.api_version = FSIM_API_VERSION;
        diagnostic.severity = convert_severity(stored.severity);
        diagnostic.code = view(stored.code);
        diagnostic.message = view(stored.message);
        diagnostic.path = view(stored.span.path);
        diagnostic.line = stored.span.begin.line;
        diagnostic.column = stored.span.begin.column;
        CallbackGuard guard{*state};
        state->callbacks.assertion(
            state->handle,
            process_handle(*state, process),
            &diagnostic,
            state->callbacks.user_data);
      });
  if (session.callbacks.safe_point
      || session.callbacks.safe_point_info) {
    session.simulation->set_execution_point_hook(
        [state](
            fsim::runtime::Scheduler& scheduler,
            const fsim::runtime::simir::ExecutionPoint& point) {
          invoke_safe_point(
              *state,
              scheduler,
              process_handle(*state, point.process),
              &point);
        });
  } else {
    session.simulation->set_execution_point_hook({});
  }
}

fsim_status_t runtime_failure(Session& session, const std::exception& error) {
  session.finished = true;
  if (dynamic_cast<const fsim::app::DesignArtifactChanged*>(&error) != nullptr) {
    session.diagnostics.error("FSIM-WS-006", error.what());
    lifecycle(session, FSIM_LIFECYCLE_SIMULATION_STOPPED);
    return FSIM_STATUS_IO_ERROR;
  }
  session.diagnostics.error("FSIM-API-RUN-0001", error.what());
  lifecycle(session, FSIM_LIFECYCLE_SIMULATION_STOPPED);
  return FSIM_STATUS_RUNTIME_ERROR;
}

fsim::diagnostic::Severity assertion_severity(
    const fsim::runtime::simir::AssertionSeverity severity) noexcept {
  switch (severity) {
    case fsim::runtime::simir::AssertionSeverity::note:
      return fsim::diagnostic::Severity::note;
    case fsim::runtime::simir::AssertionSeverity::warning:
      return fsim::diagnostic::Severity::warning;
    case fsim::runtime::simir::AssertionSeverity::error:
      return fsim::diagnostic::Severity::error;
    case fsim::runtime::simir::AssertionSeverity::failure:
      return fsim::diagnostic::Severity::fatal;
  }
  return fsim::diagnostic::Severity::error;
}

fsim_status_t assertion_failure(
    Session& session,
    const fsim::runtime::simir::AssertionError& error) {
  session.finished = true;
  if (error.reported()) {
    lifecycle(session, FSIM_LIFECYCLE_SIMULATION_STOPPED);
    return FSIM_STATUS_RUNTIME_ERROR;
  }
  const auto& location = error.source();
  fsim::diagnostic::SourceSpan span;
  span.path = location.path;
  span.begin.line = location.line;
  span.begin.column = location.column;
  span.end = span.begin;
  session.diagnostics.report(fsim::diagnostic::Diagnostic{
      assertion_severity(error.severity()),
      "FSIM-API-ASSERT-0001",
      error.what(),
      std::move(span),
      {}});
  if (session.callbacks.assertion) {
    const auto& source = session.diagnostics.diagnostics().back();
    fsim_diagnostic_t diagnostic{};
    diagnostic.struct_size = sizeof(diagnostic);
    diagnostic.api_version = FSIM_API_VERSION;
    diagnostic.severity = convert_severity(source.severity);
    diagnostic.code = view(source.code);
    diagnostic.message = view(source.message);
    diagnostic.path = view(source.span.path);
    diagnostic.line = source.span.begin.line;
    diagnostic.column = source.span.begin.column;
    CallbackGuard guard{session};
    session.callbacks.assertion(
        session.handle,
        process_handle(session, error.process()),
        &diagnostic,
        session.callbacks.user_data);
  }
  lifecycle(session, FSIM_LIFECYCLE_SIMULATION_STOPPED);
  return FSIM_STATUS_RUNTIME_ERROR;
}

bool mutation_forbidden(const Session& session) noexcept {
  return session.running.load(std::memory_order_acquire)
      || session.callback_depth.load(std::memory_order_acquire) != 0;
}

fsim_status_t run_session(
    Session& session,
    const std::optional<fsim::runtime::SimulationTick> until) {
  if (mutation_forbidden(session)) {
    return FSIM_STATUS_UNAVAILABLE;
  }
  if (!ready(session, "simulation")) {
    return FSIM_STATUS_INVALID_ARGUMENT;
  }
  if (session.finished) {
    return FSIM_STATUS_STOPPED;
  }
  struct RunningGuard {
    std::atomic_bool& running;
    ~RunningGuard() {
      running.store(false, std::memory_order_release);
    }
  };
  session.running.store(true, std::memory_order_release);
  RunningGuard guard{session.running};
  session.stop_requested.store(false, std::memory_order_relaxed);
  session.external_stop_seen.store(false, std::memory_order_relaxed);
  session.simulation->clear_stop();
  lifecycle(session, FSIM_LIFECYCLE_SIMULATION_STARTED);
  try {
    const auto result = session.simulation->run(until);
    if (result.status == fsim::runtime::RunStatus::stopped) {
      const auto external =
          session.external_stop_seen.load(std::memory_order_relaxed);
      // A step or asynchronous stop may be observed at the same safe point as
      // a terminal HDL stop. The simulator's terminal lifecycle takes
      // precedence; only a genuinely nonterminal external stop is resumable.
      session.finished = session.simulation->finished() || !external;
      const auto trace_ok = !session.finished || !session.trace_runtime
          || session.trace_runtime->close(session.diagnostics);
      lifecycle(
          session,
          session.finished ? FSIM_LIFECYCLE_SIMULATION_FINISHED
                           : FSIM_LIFECYCLE_SIMULATION_STOPPED);
      if (!trace_ok) {
        return FSIM_STATUS_RUNTIME_ERROR;
      }
      return FSIM_STATUS_STOPPED;
    }
    if (result.status == fsim::runtime::RunStatus::completed) {
      session.finished = true;
      const auto trace_ok = !session.trace_runtime
          || session.trace_runtime->close(session.diagnostics);
      lifecycle(session, FSIM_LIFECYCLE_SIMULATION_FINISHED);
      if (!trace_ok) {
        return FSIM_STATUS_RUNTIME_ERROR;
      }
    } else {
      lifecycle(session, FSIM_LIFECYCLE_SIMULATION_STOPPED);
    }
    return FSIM_STATUS_OK;
  } catch (const fsim::runtime::simir::AssertionError& error) {
    if (session.trace_runtime) {
      session.trace_runtime->fail(session.diagnostics, error.what());
    }
    return assertion_failure(session, error);
  } catch (const std::exception& error) {
    if (session.trace_runtime) {
      session.trace_runtime->fail(session.diagnostics, error.what());
    }
    return runtime_failure(session, error);
  }
}


} // namespace fsim::api::detail
