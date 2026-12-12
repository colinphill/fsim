// SPDX-License-Identifier: Apache-2.0
#include "application_runtime_path_codec.hpp"
#include "../elaboration/elaborated_design_process_access.hpp"
#include "../runtime/simir_operation_list_sharing.hpp"

#include "application_design_artifact_codec_internal.hpp"
#include "application_hierarchy_path_codec.hpp"
#include "application_phase_profile.hpp"

#include "fsim/app/artifact_schema.hpp"
#include "fsim/support/sha256.hpp"
#include "fsim/support/trace.hpp"

#include <boost/pfr.hpp>

#include <algorithm>
#include <concepts>
#include <functional>
#include <limits>
#include <new>
#include <set>
#include <stdexcept>
#include <type_traits>
#include <utility>

namespace fsim::app::runtime_path_codec {
namespace {

using State = elaboration::ElaboratedDesignState;
using Paths = semantic::HierarchyPathTable;
using PathId = semantic::HierarchyPathId;
using PathTablePayload = hierarchy_path_codec::Payload;
using codec_detail::DecodeBudget;
using codec_detail::Reader;
using codec_detail::Writer;

constexpr std::string_view kRuntimeMagic = "FSIMRUN1";
constexpr std::string_view kCode = "FSIM-ART-0013";
constexpr std::uint32_t kSchema = kRuntimeStateSchema;
constexpr std::uint8_t kInlinePathMode = 0U;
constexpr std::uint8_t kExternalPathMode = 1U;
constexpr std::uint32_t kInvalidPathId
    = std::numeric_limits<std::uint32_t>::max();

struct RuntimeStatePathWireDto {
    // IDs follow visit_runtime_paths() order. Path strings in state are empty
    // placeholders on the wire and are restored from these explicit IDs.
    std::vector<std::uint32_t> path_ids;
    State state;
    std::shared_ptr<elaboration::detail::RuntimeProcessProgramTable>
        process_table;
};

struct PreparedRuntimeState {
    std::uint8_t path_mode { };
    std::string path_binding;
    // External mode: string-table entries that spell a path become its ID.
    const Paths* external_paths { };
    RuntimeStatePathWireDto dto;
};

template <typename Path>
void clear_path(Path& path)
{
    path = std::remove_cvref_t<Path> { };
}

template <typename Path>
void assign_path(Path& path, const std::string_view spelling)
{
    if constexpr (requires { path.assign(spelling); }) {
        path.assign(spelling);
    } else {
        path = spelling;
    }
}

void report_error(
    diagnostic::Engine& diagnostics,
    std::string message,
    const std::string_view source_name = { })
{
    if (source_name.empty()) {
        diagnostics.error(std::string { kCode }, std::move(message));
        return;
    }
    diagnostics.error(std::string { kCode }, std::move(message),
        { std::string { source_name }, { 1, 1, 0 }, { 1, 1, 0 } });
}

template <typename IdRange>
[[nodiscard]] bool canonical_ids_within(
    const IdRange& ids, const std::size_t limit) noexcept
{
    std::optional<std::uint32_t> previous;
    for (const auto id : ids) {
        if (id >= limit || (previous && id <= *previous)) {
            return false;
        }
        previous = id;
    }
    return true;
}

template <typename ProcessRows>
[[nodiscard]] bool validate_package_startup_rows(
    const State& state,
    const ProcessRows& process_rows,
    diagnostic::Engine& diagnostics,
    const std::string_view source_name = { })
{
    using namespace runtime::simir;
    std::set<std::uint64_t> startup_orders;
    for (const auto& row : process_rows) {
        const auto& process = row.instance;
        const bool package_initializer
            = process.startup_phase
                == ProcessStartupPhase::package_static_initializer;
        const bool class_initializer
            = process.startup_phase
                == ProcessStartupPhase::class_static_initializer;
        if (process.startup_phase != ProcessStartupPhase::ordinary
            && process.startup_phase != ProcessStartupPhase::after_procedures
            && process.startup_phase
                != ProcessStartupPhase::declaration_initializer
            && !package_initializer && !class_initializer) {
            report_error(diagnostics,
                "runtime process has an invalid startup phase", source_name);
            return false;
        }
        if ((package_initializer || class_initializer)
            && !startup_orders.insert(process.rare_fields().startup_order).second) {
            report_error(diagnostics,
                "runtime package startup order is duplicated", source_name);
            return false;
        }
        if (!package_initializer && !class_initializer) {
            if (process.rare_fields().startup_package_owner_id != 0U
                || !process.rare_fields().startup_writable_package_owner_ids.empty()
                || !process.rare_fields().startup_writable_string_object_ids.empty()
                || !process.rare_fields().startup_writable_container_object_ids.empty()) {
                report_error(diagnostics,
                    "ordinary runtime process carries package object permissions",
                    source_name);
                return false;
            }
            continue;
        }
        // A package's initializer writes its own storage; class code (a
        // class static initializer, or the constructor of a package
        // class-handle initializer) also that of the packages its class
        // depends on, which the process lists.
        const auto permitted_owner = [&](const std::uint32_t owner) {
            return startup_owner_writable(process.rare_fields().startup_package_owner_id,
                process.rare_fields().startup_writable_package_owner_ids, owner);
        };
        if ((package_initializer && process.rare_fields().startup_package_owner_id == 0U)
            || !canonical_startup_owner_ids(
                process.rare_fields().startup_writable_package_owner_ids)
            || !canonical_ids_within(
                process.rare_fields().startup_writable_string_object_ids,
                state.string_objects.size())
            || !canonical_ids_within(
                process.rare_fields().startup_writable_container_object_ids,
                state.container_objects.size())) {
            report_error(diagnostics,
                "runtime package process object permissions are invalid",
                source_name);
            return false;
        }
        std::vector<StringObjectId> operation_string_writes;
        std::vector<ContainerObjectId> operation_container_writes;
        for (const auto& operation : process.operations) {
            if (const auto* string_write
                = operation_get_if<WriteStringObject>(&operation)) {
                operation_string_writes.push_back(string_write->object);
            } else if (const auto* container_write
                = operation_get_if<WriteContainerObject>(&operation)) {
                if (container_write->nonblocking
                    || container_write->transaction_signal) {
                    report_error(diagnostics,
                        "runtime package process contains a deferred container write",
                        source_name);
                    return false;
                }
                operation_container_writes.push_back(container_write->object.id());
            } else if (const auto* element_write
                = operation_get_if<WriteContainerObjectElement>(
                    &operation)) {
                if (element_write->nonblocking
                    || element_write->transaction_signal) {
                    report_error(diagnostics,
                        "runtime package process contains a deferred container element write",
                        source_name);
                    return false;
                }
                operation_container_writes.push_back(element_write->object);
            }
        }
        const auto canonicalize = [](auto& ids) {
            std::ranges::sort(ids);
            ids.erase(std::unique(ids.begin(), ids.end()), ids.end());
        };
        canonicalize(operation_string_writes);
        canonicalize(operation_container_writes);
        if (operation_string_writes
                != process.rare_fields().startup_writable_string_object_ids
            || operation_container_writes
                != process.rare_fields().startup_writable_container_object_ids) {
            report_error(diagnostics,
                "runtime package process object permissions do not match its writes",
                source_name);
            return false;
        }
        for (const auto object : process.rare_fields().startup_writable_string_object_ids) {
            if (object >= state.string_object_info.size()
                || object >= state.string_objects.size()) {
                report_error(diagnostics,
                    "runtime package process string permission is out of range",
                    source_name);
                return false;
            }
            const auto& info = state.string_object_info[object];
            if (info.id != object || info.is_port
                || info.name != state.string_objects[object].name
                || !permitted_owner(
                    state.string_objects[object].package_owner_id)) {
                report_error(diagnostics,
                    "runtime package process string permission has a foreign owner",
                    source_name);
                return false;
            }
        }
        for (const auto object : process.rare_fields().startup_writable_container_object_ids) {
            if (object >= state.container_object_info.size()
                || object >= state.container_objects.size()) {
                report_error(diagnostics,
                    "runtime package process container permission is out of range",
                    source_name);
                return false;
            }
            const auto& info = state.container_object_info[object];
            const bool has_signal_alias
                = std::ranges::any_of(state.container_signal_aliases,
                      [object](const auto& alias) {
                          return alias.object == object;
                      })
                || std::ranges::any_of(
                    state.container_aggregate_signal_aliases,
                    [object](const auto& alias) {
                        return alias.object == object;
                    })
                || std::ranges::any_of(
                    state.container_element_signal_aliases,
                    [object](const auto& alias) {
                        return alias.object == object;
                    });
            if (info.id != object || info.is_port || info.slice_alias
                || state.container_objects[object].slice_alias
                || info.name != state.container_objects[object].name
                || !permitted_owner(
                    state.container_objects[object].package_owner_id)
                || has_signal_alias) {
                report_error(diagnostics,
                    "runtime package process container permission is not direct owned storage",
                    source_name);
                return false;
            }
        }
    }
    return true;
}

template <typename ProcessTable>
[[nodiscard]] bool validate_typed_mailbox_operations(
    const ProcessTable& process_table,
    diagnostic::Engine& diagnostics,
    const std::string_view source_name = { })
{
    using namespace runtime::simir;
    for (const auto& row : process_table.rows) {
        if (row.template_id >= process_table.templates.size()
            || !process_table.templates[row.template_id]) {
            report_error(diagnostics,
                "runtime mailbox validation found an invalid process template",
                source_name);
            return false;
        }
        const auto& process_template
            = *process_table.templates[row.template_id];
        for (const auto& operation : row.instance.operations) {
            bool valid = true;
            std::string_view error;
            const auto valid_kind_width = [](
                const MailboxElementKind kind,
                const std::uint32_t width) {
                return (kind == MailboxElementKind::packed && width != 0U)
                    || ((kind == MailboxElementKind::string
                            || kind == MailboxElementKind::container)
                        && width == 0U);
            };
            visit_operation(
                [&](const auto& item) {
                    using Type = std::remove_cvref_t<decltype(item)>;
                    if constexpr (std::is_same_v<Type, MailboxCreate>) {
                        valid = (valid_kind_width(
                                     item.element_kind, item.element_width)
                                    || (item.element_kind
                                            == MailboxElementKind::dynamic
                                        && item.element_width == 0U))
                            && item.destination
                                < process_template.register_count
                            && item.capacity
                                < process_template.register_count;
                        error = "MailboxCreate has invalid typed registers or shape";
                    } else if constexpr (
                        std::is_same_v<Type, MailboxPut>) {
                        valid = valid_kind_width(
                                    item.element_kind, item.element_width)
                            && item.receiver
                                < process_template.register_count
                            && (!item.result
                                || *item.result
                                    < process_template.register_count)
                            && (item.element_kind == MailboxElementKind::packed
                                ? item.source < process_template.register_count
                                : item.element_kind
                                        == MailboxElementKind::container
                                ? item.container_source
                                    < process_template.container_register_count
                                : item.string_source
                                    < process_template.string_register_count);
                        error = "MailboxPut has invalid typed registers or shape";
                    } else if constexpr (
                        std::is_same_v<Type, MailboxGet>) {
                        valid = valid_kind_width(
                                    item.element_kind, item.element_width)
                            && item.receiver
                                < process_template.register_count
                            && (!item.result
                                || *item.result
                                    < process_template.register_count)
                            && (item.element_kind == MailboxElementKind::packed
                                ? item.destination
                                    < process_template.register_count
                                : item.element_kind
                                        == MailboxElementKind::container
                                ? item.container_destination
                                    < process_template.container_register_count
                                : item.string_destination
                                    < process_template.string_register_count);
                        error = "MailboxGet has invalid typed registers or shape";
                    } else if constexpr (
                        std::is_same_v<Type, MailboxNum>) {
                        valid = item.receiver
                                    < process_template.register_count
                            && item.destination
                                < process_template.register_count;
                        error = "MailboxNum has an invalid register ID";
                    } else if constexpr (
                        std::is_same_v<Type, runtime::simir::DynamicEvent>) {
                        valid = item.receiver
                                    < process_template.register_count
                            && item.destination
                                < process_template.register_count;
                        error = "DynamicEvent has an invalid register ID";
                    }
                },
                operation);
            if (!valid) {
                report_error(diagnostics,
                    "runtime process contains an invalid typed mailbox operation: "
                        + std::string { error },
                    source_name);
                return false;
            }
        }
    }
    return true;
}

[[nodiscard]] std::string_view path_codec_error(
    const hierarchy_path_codec::Error error) noexcept
{
    using Error = hierarchy_path_codec::Error;
    switch (error) {
    case Error::none: return "none";
    case Error::payload_limit: return "payload limit exceeded";
    case Error::path_count_limit: return "path count limit exceeded";
    case Error::path_length_limit: return "path length limit exceeded";
    case Error::total_path_bytes_limit:
        return "total path bytes limit exceeded";
    case Error::invalid_magic: return "invalid path-table magic";
    case Error::unsupported_schema:
        return "unsupported path-table schema";
    case Error::truncated: return "truncated path table";
    case Error::trailing_bytes: return "trailing path-table bytes";
    case Error::invalid_utf8: return "path is not valid UTF-8";
    case Error::embedded_nul: return "path contains an embedded NUL";
    case Error::duplicate_path: return "path table contains a duplicate";
    case Error::unsorted_path: return "path table is not canonical";
    case Error::invalid_reference: return "invalid path reference";
    case Error::unmapped_reference:
        return "path reference is absent from the canonical table";
    case Error::allocation_failure:
        return "path-table allocation failed or exceeded host limits";
    }
    return "unknown path-table error";
}

template <typename StateType, typename ProcessRange, typename Callback>
bool visit_runtime_paths(
    StateType& state, ProcessRange& processes, Callback&& callback)
{
    const auto visit = [&](auto& path, const bool empty_allowed) {
        return std::invoke(callback, path, empty_allowed);
    };

    if (!visit(state.top, false)) {
        return false;
    }
    for (auto& root : state.roots) {
        if (!visit(root, false)) {
            return false;
        }
    }
    for (auto& signal : state.signal_info) {
        if (!visit(signal.name, false)) {
            return false;
        }
        for (auto& binding : signal.vhdl_mode_view_bindings) {
            for (auto& element : binding.elements) {
                if (!visit(element.formal_path, false)
                    || !visit(element.actual_path, false)) {
                    return false;
                }
            }
        }
    }
    for (auto& conversion : state.boundary_conversions) {
        if (!visit(conversion.path, false)) {
            return false;
        }
    }
    for (auto& signal : state.signals) {
        if (!visit(signal.name, false)) {
            return false;
        }
    }
    for (auto& object : state.string_object_info) {
        if (!visit(object.name, false)) {
            return false;
        }
    }
    for (auto& object : state.string_objects) {
        if (!visit(object.name, false)) {
            return false;
        }
    }
    for (auto& object : state.container_object_info) {
        if (!visit(object.name, false)) {
            return false;
        }
    }
    for (auto& object : state.container_objects) {
        if (!visit(object.name, false)) {
            return false;
        }
    }
    for (auto& object : state.vhdl_protected_object_info) {
        if (!visit(object.name, false)) {
            return false;
        }
    }
    for (auto& process_row : processes) {
        auto& process = [&]() -> auto& {
            if constexpr (requires { process_row.instance; }) {
                return process_row.instance;
            } else {
                return process_row;
            }
        }();
        if (!visit(process.name, false)) {
            return false;
        }
        // Paths live in instance overrides and debug-scope remaps; the
        // shared body (and its canonical scopes) is stored verbatim.
        using Share = runtime::simir::operation_list_detail::ShareAccess;
        for (const auto index :
            Share::instance_override_indices(process.operations)) {
            // Only coverage and debug operations carry paths; test the kind
            // on the stored operation before expanding instance fields.
            if (const auto& stored = process.operations.unbound(index);
                !runtime::simir::operation_holds<
                    runtime::simir::CoverageControl>(stored)
                && !runtime::simir::operation_holds<
                    runtime::simir::CoverageAccess>(stored)
                && !runtime::simir::operation_holds<
                    runtime::simir::DebugPoint>(stored)) {
                continue;
            }
            auto operation = process.operations.expanded(index);
            bool has_path { };
            bool changed { };
            const auto visit_operation_path = [&](auto& path,
                                                  const bool empty_allowed) {
                has_path = true;
                const bool was_empty = path.empty();
                if (!visit(path, empty_allowed)) {
                    return false;
                }
                changed = changed || (was_empty != path.empty());
                return true;
            };
            const auto valid = runtime::simir::visit_operation(
                [&](auto& value) {
                    using Operation
                        = std::remove_cvref_t<decltype(value)>;
                    if constexpr (std::same_as<Operation,
                                      runtime::simir::CoverageControl>) {
                        return visit_operation_path(
                            value.instance_context, false);
                    } else if constexpr (std::same_as<Operation,
                                             runtime::simir::CoverageAccess>) {
                        return visit_operation_path(
                            value.instance_context,
                            !value.selector.has_value());
                    } else if constexpr (std::same_as<Operation,
                                             runtime::simir::DebugPoint>) {
                        return visit_operation_path(value.scope, true);
                    } else {
                        return true;
                    }
                },
                operation);
            if (!valid) {
                return false;
            }
            if constexpr (!std::is_const_v<StateType>) {
                if (has_path && changed) {
                    process.operations.replace(index, std::move(operation));
                }
            }
        }
        for (std::size_t scope = 0;
             scope < Share::debug_scope_count(process.operations); ++scope) {
            if (!visit(Share::debug_scope_instance(process.operations, scope),
                    true)) {
                return false;
            }
        }
    }
    for (auto& specialization : state.specializations) {
        if (!visit(specialization.instance, false)) {
            return false;
        }
    }
    for (auto& specify : state.verilog_specify_paths) {
        if (!visit(specify.instance, false)) {
            return false;
        }
    }
    for (auto& instance : state.systemc_instances) {
        if (!visit(instance.instance, false)) {
            return false;
        }
    }
    for (auto& object : state.systemc_objects) {
        if (!visit(object.name, false) || !visit(object.parent, true)) {
            return false;
        }
    }
    for (auto& entry : state.signal_names) {
        if (!visit(entry.first, false)) {
            return false;
        }
    }
    for (auto& entry : state.string_names) {
        if (!visit(entry.first, false)) {
            return false;
        }
    }
    for (auto& entry : state.container_names) {
        if (!visit(entry.first, false)) {
            return false;
        }
    }
    if (state.code_coverage_inventory) {
        for (auto& instance : state.code_coverage_inventory->instances) {
            if (!visit(instance.instance, false)) {
                return false;
            }
        }
    }
    return true;
}

template <typename StateType, typename Callback>
bool visit_runtime_paths(StateType& state, Callback&& callback)
{
    return visit_runtime_paths(
        state, state.processes, std::forward<Callback>(callback));
}

[[nodiscard]] bool account_path_table_allocations(
    DecodeBudget& budget,
    const std::string_view encoded_table)
{
    constexpr std::size_t kPathRecordOverhead
        = sizeof(std::string) + 2U * sizeof(void*);
    if (encoded_table.size() < 16U) {
        return false;
    }
    std::uint32_t path_count { };
    for (unsigned shift = 0U; shift < 32U; shift += 8U) {
        path_count |= static_cast<std::uint32_t>(
            static_cast<unsigned char>(encoded_table[12U + shift / 8U]))
            << shift;
    }
    return budget.consume(encoded_table.size(), 2U)
        && budget.consume(path_count, kPathRecordOverhead);
}

[[nodiscard]] std::optional<PathTablePayload> canonical_payload_for_table(
    const Paths& paths,
    diagnostic::Engine& diagnostics,
    const std::string_view source_name = { })
{
    auto result = hierarchy_path_codec::encode_inline_hierarchy_paths(
        paths);
    if (!result) {
        report_error(diagnostics,
            "runtime hierarchy path table is invalid: "
                + std::string { path_codec_error(result.error) },
            source_name);
        return std::nullopt;
    }
    return std::move(result.payload);
}

[[nodiscard]] bool has_canonical_ids(
    const Paths& supplied, const Paths& canonical) noexcept
{
    if (supplied.size() != canonical.size()) {
        return false;
    }
    for (std::size_t index = 0; index < supplied.size(); ++index) {
        const auto id = PathId::from_index(
            static_cast<std::uint32_t>(index));
        if (supplied.view(id) != canonical.view(id)) {
            return false;
        }
    }
    return true;
}

[[nodiscard]] State copy_runtime_state_without_processes(const State& state)
{
    return State {
        state.top, state.roots, state.signal_info,
        state.boundary_conversions, state.signals,
        state.string_object_info, state.string_objects,
        state.container_object_info, state.container_objects,
        state.container_signal_aliases,
        state.container_element_signal_aliases,
        state.container_aggregate_signal_aliases,
        state.vhdl_protected_object_info, { }, state.specializations,
        state.udp_tables, state.verilog_specify_paths,
        state.verilog_timing_checks, state.systemc_instances,
        state.systemc_processes, state.systemc_objects,
        state.signal_names, state.string_names, state.container_names,
        state.code_coverage_inventory, state.signal_driver_inventory,
        state.verilog_primitives, state.sdf_net_delays,
        state.systemverilog_interface_handles, state.hierarchical_reads,
        state.uses_simulation_control, state.class_container_types,
        state.process_random_ordinals, state.class_static_storage_names,
        state.subprograms,
    };
}

[[nodiscard]] std::shared_ptr<const
    elaboration::detail::RuntimeProcessProgramTable>
process_table_from_design(
    const elaboration::ElaboratedDesign& design,
    diagnostic::Engine& diagnostics)
{
    try {
        auto table
            = std::make_shared<elaboration::detail::RuntimeProcessProgramTable>();
        const auto process_count
            = elaboration::detail::ElaboratedDesignProcessAccess::process_count(
                design);
        table->rows.reserve(process_count);
        runtime::simir::ProcessProgramTemplatePool templates;
        std::unordered_map<const runtime::simir::ProcessProgramTemplate*,
            std::uint32_t> template_ids;
        template_ids.reserve(process_count);
        for (std::size_t index = 0; index < process_count; ++index) {
            const auto process
                = elaboration::detail::ElaboratedDesignProcessAccess::process_view(
                    design, index);
            if (!process.valid()) {
                report_error(diagnostics,
                    "runtime design contains an invalid process row");
                return { };
            }
            auto process_template = templates.intern(process);
            auto position = template_ids.find(process_template.get());
            if (position == template_ids.end()) {
                if (table->templates.size()
                    > std::numeric_limits<std::uint32_t>::max()) {
                    report_error(diagnostics,
                        "runtime process template table exceeds the portable "
                        "index range");
                    return { };
                }
                const auto template_id
                    = static_cast<std::uint32_t>(table->templates.size());
                table->templates.push_back(process_template);
                position = template_ids.emplace(
                    process_template.get(), template_id).first;
            }
            table->rows.push_back({
                position->second,
                runtime::simir::ProcessInstanceProgram { process }
            });
        }
        return table;
    } catch (const std::bad_alloc&) {
        report_error(diagnostics,
            "runtime process row allocation failed while serializing");
    } catch (const std::length_error&) {
        report_error(diagnostics,
            "runtime process row allocation exceeds a host container limit");
    }
    return { };
}

[[nodiscard]] std::optional<PreparedRuntimeState> prepare_runtime_state(
    const State& state,
    std::shared_ptr<const elaboration::detail::RuntimeProcessProgramTable>
        process_table,
    const Paths* const external_paths,
    diagnostic::Engine& diagnostics,
    State* const owned_state = nullptr,
    const bool trusted_source = false)
{
    try {
        if (process_table && !state.processes.empty()) {
            report_error(diagnostics,
                "runtime state supplies both process rows and facade records");
            return std::nullopt;
        }
        std::shared_ptr<elaboration::detail::RuntimeProcessProgramTable>
            projected_process_table;
        if (!process_table) {
            projected_process_table
                = std::make_shared<elaboration::detail::RuntimeProcessProgramTable>();
            runtime::simir::ProcessProgramTemplatePool templates;
            std::unordered_map<const runtime::simir::ProcessProgramTemplate*,
                std::uint32_t> template_ids;
            projected_process_table->rows.reserve(state.processes.size());
            template_ids.reserve(state.processes.size());
            for (const auto& process : state.processes) {
                auto process_template = templates.intern(process);
                auto position = template_ids.find(process_template.get());
                if (position == template_ids.end()) {
                    if (projected_process_table->templates.size()
                        > std::numeric_limits<std::uint32_t>::max()) {
                        report_error(diagnostics,
                            "runtime process template table exceeds the "
                            "portable index range");
                        return std::nullopt;
                    }
                    const auto template_id
                        = static_cast<std::uint32_t>(
                            projected_process_table->templates.size());
                    projected_process_table->templates.push_back(
                        process_template);
                    position = template_ids.emplace(
                        process_template.get(), template_id).first;
                }
                projected_process_table->rows.push_back({
                    position->second,
                    runtime::simir::ProcessInstanceProgram { process }
                });
            }
            process_table = projected_process_table;
        }
        if (process_table->rows.size()
                > static_cast<std::uint64_t>(
                    std::numeric_limits<runtime::simir::ProcessId>::max())
                    + 1U) {
            report_error(diagnostics,
                "runtime process rows exceed the dense process-ID range");
            return std::nullopt;
        }
        std::size_t next_template_id { };
        for (std::size_t index = 0;
            index < process_table->rows.size(); ++index) {
            const auto& row = process_table->rows[index];
            if (row.template_id >= process_table->templates.size()
                || !process_table->templates[row.template_id]
                || row.instance.id != index
                || row.template_id > next_template_id) {
                report_error(diagnostics,
                    "runtime process row table is not canonical");
                return std::nullopt;
            }
            if (row.template_id == next_template_id) {
                ++next_template_id;
            }
        }
        if (next_template_id != process_table->templates.size()) {
            report_error(diagnostics,
                "runtime process template table contains an unused entry");
            return std::nullopt;
        }
        // A design the elaborator just produced is not re-validated on
        // publish; FSIM_VERIFY_ARTIFACT=1 keeps the checks.
        if (!trusted_source
            || elaboration::detail::TrustedArtifactLoad::verify_requested()) {
            if (!validate_typed_mailbox_operations(
                    *process_table, diagnostics)) {
                return std::nullopt;
            }
            if (!validate_package_startup_rows(
                    state, process_table->rows, diagnostics)) {
                return std::nullopt;
            }
        }

        std::optional<application_detail::ScopedPhaseProfile> stage;
        stage.emplace("runtime_encode_collect");
        PreparedRuntimeState prepared;
        prepared.path_mode = external_paths == nullptr
            ? kInlinePathMode
            : kExternalPathMode;
        prepared.external_paths = external_paths;
        semantic::HierarchyPathTable::Builder source_builder;
        auto& ids = prepared.dto.path_ids;
        std::optional<std::string> path_error;
        const bool paths_visited = visit_runtime_paths(
            state, process_table->rows,
            [&](const auto& path, const bool empty_allowed) {
                const std::string_view spelling { path };
                if (spelling.empty()) {
                    if (!empty_allowed) {
                        path_error
                            = "runtime state contains an empty required "
                              "hierarchy path";
                        return false;
                    }
                    ids.push_back(kInvalidPathId);
                    return true;
                }
                const auto id = external_paths == nullptr
                    ? std::optional<PathId> { source_builder.intern(spelling) }
                    : external_paths->find(spelling);
                if (!id) {
                    path_error = "runtime state hierarchy path is missing "
                                 "from the external canonical table: ";
                    path_error->append(spelling);
                    return false;
                }
                ids.push_back(id->value());
                return ids.size() < kInvalidPathId;
            });
        if (!paths_visited) {
            report_error(diagnostics,
                path_error.value_or(
                    "runtime state hierarchy path collection failed"));
            return std::nullopt;
        }

        stage.emplace("runtime_encode_table");
        // A table decoded from or encoded as its canonical payload has
        // canonical IDs and a known digest: bind to it without re-encoding.
        const bool canonical_bound = external_paths != nullptr
            && !external_paths->canonical_digest().empty();
        if (canonical_bound) {
            prepared.path_binding
                = std::string { external_paths->canonical_digest() };
        } else {
            Paths path_table;
            if (external_paths == nullptr) {
                path_table = std::move(source_builder).freeze();
            } else {
                path_table = *external_paths;
            }
            auto payload = canonical_payload_for_table(
                path_table, diagnostics);
            if (!payload) {
                return std::nullopt;
            }
            if (external_paths != nullptr
                && !has_canonical_ids(path_table, payload->paths)) {
                report_error(diagnostics,
                    "external runtime hierarchy path table IDs are not in "
                    "canonical order");
                return std::nullopt;
            }
            for (auto& raw_id : ids) {
                if (raw_id == kInvalidPathId) {
                    continue;
                }
                const auto spelling = path_table.view(
                    PathId::from_index(raw_id));
                const auto canonical_id = payload->paths.find(spelling);
                if (!canonical_id) {
                    report_error(diagnostics,
                        "runtime path could not be mapped into its canonical "
                        "path table");
                    return std::nullopt;
                }
                raw_id = canonical_id->value();
            }
            if (external_paths == nullptr) {
                prepared.path_binding = std::move(payload->bytes);
            } else {
                prepared.path_binding = std::move(payload->digest);
            }
        }
        stage.emplace("runtime_encode_project");
        // Path projection clears process names and path-bearing operations in
        // the wire DTO. Keep the design's immutable runtime rows untouched,
        // unless the caller owns the state and the table exclusively.
        if (owned_state != nullptr) {
            prepared.dto.state = std::move(*owned_state);
        } else {
            prepared.dto.state = copy_runtime_state_without_processes(state);
        }
        if (!projected_process_table) {
            if (owned_state != nullptr && process_table.use_count() == 1) {
                projected_process_table = std::const_pointer_cast<
                    elaboration::detail::RuntimeProcessProgramTable>(
                    std::move(process_table));
            } else {
                projected_process_table = std::make_shared<
                    elaboration::detail::RuntimeProcessProgramTable>(
                    *process_table);
            }
        }
        prepared.dto.process_table = std::move(projected_process_table);
        std::size_t cleared_paths { };
        const bool cleared = visit_runtime_paths(
            prepared.dto.state, prepared.dto.process_table->rows,
            [&](auto& path, const bool) {
                clear_path(path);
                ++cleared_paths;
                return true;
            });
        if (!cleared || cleared_paths != ids.size()) {
            report_error(diagnostics,
                "runtime state path projection did not match its ID table");
            return std::nullopt;
        }
        return prepared;
    } catch (const std::bad_alloc&) {
        report_error(diagnostics,
            "runtime state allocation failed while building path IDs");
    } catch (const std::length_error&) {
        report_error(diagnostics,
            "runtime state path-ID table exceeds the host container limit");
    } catch (const std::exception& error) {
        report_error(diagnostics,
            "runtime state path projection failed: "
                + std::string { error.what() });
    }
    return std::nullopt;
}

void write_prepared_runtime_state(
    Writer& writer, const PreparedRuntimeState& prepared)
{
    writer.set_runtime_path_projection(true);
    writer.set_runtime_operation_body_sharing(true);
    writer.set_runtime_process_layout_sharing(true);
    writer.set_runtime_string_table(true);
    writer.raw(kRuntimeMagic);
    writer.write(kSchema);
    writer.write(prepared.path_mode);
    writer.write(prepared.path_binding);
    writer.set_runtime_path_strings(prepared.external_paths);
    writer.write(prepared.dto.path_ids);
    if (support::trace_enabled(support::TraceChannel::artifact_bytes)) {
        // Each state field encoded alone (its own string table): which
        // fields grow with the design (ElaboratedDesignState field order).
        std::string message = "runtime_state_fields";
        std::size_t field_index = 0U;
        boost::pfr::for_each_field(prepared.dto.state, [&](const auto& field) {
            Writer scratch;
            scratch.set_runtime_path_projection(true);
            scratch.set_runtime_operation_body_sharing(true);
            scratch.set_runtime_process_layout_sharing(true);
            scratch.set_runtime_string_table(true);
            scratch.write(field);
            message += " " + std::to_string(field_index++) + "="
                + std::to_string(std::move(scratch).finish().size());
        });
        support::trace(support::TraceChannel::artifact_bytes, message);
    }
    writer.write(prepared.dto.state);
    writer.write(prepared.dto.process_table);
    writer.set_runtime_path_strings(nullptr);
}

template <typename ReaderType>
std::optional<DecodedRuntimeProgramState> read_runtime_state(
    ReaderType& reader,
    DecodeBudget& budget,
    const std::string_view source_name,
    const Paths* const external_paths,
    diagnostic::Engine& diagnostics)
{
    std::uint32_t schema { };
    if (!reader.raw(kRuntimeMagic) || !reader.read(schema)) {
        report_error(diagnostics, reader.failure(), source_name);
        return std::nullopt;
    }
    if (schema != kSchema) {
        report_error(diagnostics,
            diagnostic::unsupported_artifact_identity(
                "runtime state FSIMRUN1", "schema " + std::to_string(schema),
                "schema " + std::to_string(kSchema), ".fsimdesign"),
            source_name);
        return std::nullopt;
    }
    reader.set_runtime_operation_body_sharing(true);
    reader.set_runtime_process_layout_sharing(true);
    reader.set_runtime_string_table(true);

    std::uint8_t path_mode { };
    std::string path_binding;
    if (!reader.read(path_mode) || !reader.read(path_binding)) {
        report_error(diagnostics, reader.failure(), source_name);
        return std::nullopt;
    }
    if ((path_mode == kInlinePathMode) != (external_paths == nullptr)
        || (path_mode != kInlinePathMode
            && path_mode != kExternalPathMode)) {
        report_error(diagnostics,
            "runtime state hierarchy path-table mode does not match its "
            "enclosing artifact", source_name);
        return std::nullopt;
    }

    std::optional<PathTablePayload> path_payload;
    const Paths* path_table { };
    if (path_mode == kInlinePathMode) {
        if (!account_path_table_allocations(budget, path_binding)) {
            report_error(diagnostics,
                "runtime path table exceeds the aggregate decode allocation "
                "budget", source_name);
            return std::nullopt;
        }
        auto decoded
            = hierarchy_path_codec::decode_hierarchy_paths(path_binding);
        if (!decoded) {
            report_error(diagnostics,
                "runtime path table is invalid: "
                    + std::string { path_codec_error(decoded.error) },
                source_name);
            return std::nullopt;
        }
        path_payload = std::move(decoded.payload);
    } else if (!external_paths->canonical_digest().empty()) {
        // A table decoded from its canonical payload: its IDs are canonical
        // and its digest known, so it is used in place.
        if (path_binding != external_paths->canonical_digest()) {
            report_error(diagnostics,
                "runtime state path-table digest does not match the "
                "enclosing artifact", source_name);
            return std::nullopt;
        }
    } else {
        path_payload = canonical_payload_for_table(
            *external_paths, diagnostics, source_name);
        if (!path_payload) {
            return std::nullopt;
        }
        if (!has_canonical_ids(*external_paths, path_payload->paths)) {
            report_error(diagnostics,
                "external runtime hierarchy path table IDs are not in "
                "canonical order", source_name);
            return std::nullopt;
        }
        if (!budget.consume(path_payload->bytes.size(), 2U)
            || !budget.consume(path_payload->paths.size(),
                sizeof(std::string) + 2U * sizeof(void*))) {
            report_error(diagnostics,
                "external runtime path table exceeds the aggregate decode "
                "allocation budget", source_name);
            return std::nullopt;
        }
        if (path_binding != path_payload->digest) {
            report_error(diagnostics,
                "runtime state path-table digest does not match the "
                "enclosing artifact", source_name);
            return std::nullopt;
        }
    }
    path_table = path_payload ? &path_payload->paths : external_paths;

    RuntimeStatePathWireDto dto;
    std::shared_ptr<elaboration::detail::RuntimeProcessProgramTable>
        mutable_process_table;
    // External IDs are canonical (checked above).
    reader.set_runtime_path_strings(external_paths);
    const bool read = reader.read(dto.path_ids) && reader.read(dto.state)
        && reader.read(mutable_process_table);
    reader.set_runtime_path_strings(nullptr);
    if (!read) {
        report_error(diagnostics, reader.failure(), source_name);
        return std::nullopt;
    }
    if (!mutable_process_table || !dto.state.processes.empty()) {
        report_error(diagnostics,
            "runtime state is missing its process-row table", source_name);
        return std::nullopt;
    }
    // A trusted artifact's derived package startup metadata is not
    // cross-checked again; FSIM_VERIFY_ARTIFACT=1 keeps the check.
    const bool trusted = elaboration::detail::TrustedArtifactLoad::active();
    if (!trusted
        && !validate_package_startup_rows(
            dto.state, mutable_process_table->rows, diagnostics, source_name)) {
        return std::nullopt;
    }
    if (reader.remaining() != 0U) {
        report_error(diagnostics,
            "runtime state contains trailing bytes", source_name);
        return std::nullopt;
    }

    std::size_t next_path { };
    std::optional<std::string> reference_error;
    // Many fields name the same path (a process's debug scopes); intern each
    // distinct path once.
    std::vector<runtime::simir::InternedString> interned(path_table->size());
    const bool restored = visit_runtime_paths(
        dto.state, mutable_process_table->rows,
        [&](auto& path, const bool empty_allowed) {
            if (!path.empty()) {
                reference_error
                    = "runtime state path-bearing DTO field is not an "
                      "empty placeholder";
                return false;
            }
            if (next_path >= dto.path_ids.size()) {
                reference_error
                    = "runtime state path-ID vector is shorter than its "
                      "path-bearing records";
                return false;
            }
            const auto raw_id = dto.path_ids[next_path++];
            if (raw_id == kInvalidPathId) {
                if (!empty_allowed) {
                    reference_error
                        = "runtime state uses an empty-path sentinel for a "
                          "required hierarchy path";
                    return false;
                }
                clear_path(path);
                return true;
            }
            const auto id
                = hierarchy_path_codec::decode_path_reference(*path_table,
                    raw_id);
            if (!id) {
                reference_error
                    = "runtime state contains an invalid hierarchy path ID";
                return false;
            }
            const auto spelling = path_table->view(*id);
            if (spelling.empty()) {
                reference_error
                    = "runtime state uses an empty table entry for a "
                      "hierarchy path";
                return false;
            }
            if (!budget.consume(spelling.size(), sizeof(char))) {
                reference_error
                    = "runtime state path reconstruction exceeds the "
                      "aggregate decode allocation budget";
                return false;
            }
            if constexpr (std::is_same_v<std::remove_cvref_t<decltype(path)>,
                              runtime::simir::InternedString>) {
                auto& cached = interned[id->value()];
                if (cached.empty()) {
                    cached = spelling;
                }
                path = cached;
            } else {
                assign_path(path, spelling);
            }
            return true;
        });
    if (!restored) {
        report_error(diagnostics,
            reference_error.value_or(
                "runtime state hierarchy path reconstruction failed"),
            source_name);
        return std::nullopt;
    }
    if (next_path != dto.path_ids.size()) {
        report_error(diagnostics,
            "runtime state path-ID vector has trailing references",
            source_name);
        return std::nullopt;
    }
    std::size_t next_template_id { };
    if (mutable_process_table->rows.size()
            > static_cast<std::uint64_t>(
                std::numeric_limits<runtime::simir::ProcessId>::max())
                + 1U) {
        report_error(diagnostics,
            "runtime process rows exceed the dense process-ID range",
            source_name);
        return std::nullopt;
    }
    for (std::size_t index = 0;
        index < mutable_process_table->rows.size(); ++index) {
        const auto& row = mutable_process_table->rows[index];
        if (row.template_id >= mutable_process_table->templates.size()
            || !mutable_process_table->templates[row.template_id]
            || row.instance.id != index
            || row.template_id > next_template_id) {
            report_error(diagnostics,
                "runtime process row table is not canonical", source_name);
            return std::nullopt;
        }
        if (row.template_id == next_template_id) {
            ++next_template_id;
        }
    }
    if (next_template_id != mutable_process_table->templates.size()) {
        report_error(diagnostics,
            "runtime process template table contains an unused entry",
            source_name);
        return std::nullopt;
    }
    if (!trusted
        && !validate_typed_mailbox_operations(
            *mutable_process_table, diagnostics, source_name)) {
        return std::nullopt;
    }
    dto.process_table = std::move(mutable_process_table);
    return DecodedRuntimeProgramState {
        std::move(dto.state), std::move(dto.process_table)
    };
}

template <typename ReaderFactory>
std::optional<DecodedRuntimeProgramState> decode_runtime_payload(
    ReaderFactory&& make_reader,
    const std::uint64_t size,
    std::string source_name,
    const Paths* const external_paths,
    diagnostic::Engine& diagnostics)
{
    if (size > kMaximumPayloadBytes
        || size > std::numeric_limits<std::size_t>::max()) {
        report_error(diagnostics,
            "runtime state exceeds the maximum payload size",
            source_name);
        return std::nullopt;
    }
    DecodeBudget budget { kMaximumDecodeAllocationBytes };
    auto reader = std::invoke(std::forward<ReaderFactory>(make_reader), &budget);
    try {
        return read_runtime_state(reader, budget, source_name,
            external_paths, diagnostics);
    } catch (const std::bad_alloc&) {
        report_error(diagnostics,
            "runtime state allocation failed while decoding", source_name);
    } catch (const std::length_error&) {
        report_error(diagnostics,
            "runtime state allocation exceeds a host container limit",
            source_name);
    } catch (const std::exception& error) {
        report_error(diagnostics,
            "runtime state decoding failed: " + std::string { error.what() },
            source_name);
    }
    return std::nullopt;
}

[[nodiscard]] std::optional<State> materialize_public_runtime_state(
    DecodedRuntimeProgramState decoded,
    const std::string_view source_name,
    diagnostic::Engine& diagnostics)
{
    try {
        if (!decoded.process_rows || !decoded.state.processes.empty()) {
            report_error(diagnostics,
                "runtime state cannot materialize an invalid process table",
                source_name);
            return std::nullopt;
        }
        auto& processes = decoded.state.processes;
        processes.reserve(decoded.process_rows->rows.size());
        for (const auto& row : decoded.process_rows->rows) {
            if (row.template_id >= decoded.process_rows->templates.size()
                || !decoded.process_rows->templates[row.template_id]) {
                report_error(diagnostics,
                    "runtime process row references an unknown template",
                    source_name);
                return std::nullopt;
            }
            processes.push_back(runtime::simir::ProcessProgramView(
                *decoded.process_rows->templates[row.template_id],
                row.instance).materialize());
        }
        return std::move(decoded.state);
    } catch (const std::bad_alloc&) {
        report_error(diagnostics,
            "runtime Process facade allocation failed while decoding",
            source_name);
    } catch (const std::length_error&) {
        report_error(diagnostics,
            "runtime Process facade allocation exceeds a host limit",
            source_name);
    } catch (const std::exception& error) {
        report_error(diagnostics,
            "runtime Process facade reconstruction failed: "
                + std::string { error.what() },
            source_name);
    }
    return std::nullopt;
}

} // namespace

std::optional<std::string> serialize_runtime_path_state(
    const elaboration::ElaboratedDesignState& state,
    const semantic::HierarchyPathTable* const external_paths,
    diagnostic::Engine& diagnostics)
{
    auto prepared = prepare_runtime_state(
        state, { }, external_paths, diagnostics);
    if (!prepared) {
        return std::nullopt;
    }
    const auto output_capacity = codec_detail::add_serialization_capacity(
        kRuntimeMagic.size() + sizeof(std::uint32_t) + sizeof(std::uint8_t),
        codec_detail::add_serialization_capacity(
            prepared->path_binding.size(),
            codec_detail::add_serialization_capacity(
                codec_detail::serialization_capacity_hint(
                    prepared->dto.path_ids),
                codec_detail::serialization_capacity_hint(
                    prepared->dto.state))));
    Writer writer { output_capacity };
    write_prepared_runtime_state(writer, *prepared);
    if (!writer.failure().empty()) {
        report_error(diagnostics, writer.failure());
        return std::nullopt;
    }
    return std::move(writer).finish();
}

namespace {

// Shared by both serialize_runtime_design_state overloads: an rvalue design
// has its runtime vectors moved into the wire state instead of copied.
// With `output`, the state streams to it (returning an empty string on
// success); otherwise it is returned whole.
template <typename Design>
std::optional<std::string> serialize_design_rows(
    Design&& design,
    const semantic::HierarchyPathTable* const external_paths,
    diagnostic::Engine& diagnostics,
    std::ostream* const output = nullptr)
{
    constexpr bool consume = !std::is_lvalue_reference_v<Design>;
    try {
        // The rows are taken before the state is moved out of the design.
        auto process_table
            = elaboration::detail::ElaboratedDesignProcessAccess::process_table(
                design);
        if (!process_table) {
            process_table = process_table_from_design(design, diagnostics);
            if (!process_table) {
                return std::nullopt;
            }
        }
        auto state = [&] {
            if constexpr (consume) {
                return elaboration::detail::ElaboratedDesignProcessAccess::
                    take_artifact_state(std::move(design));
            } else {
                return elaboration::detail::ElaboratedDesignProcessAccess::
                    artifact_state(design);
            }
        }();
        auto prepared = prepare_runtime_state(
            state, std::move(process_table), external_paths, diagnostics,
            consume ? &state : nullptr, true);
        if (!prepared) {
            return std::nullopt;
        }
        if (output != nullptr) {
            Writer streamed { output, nullptr };
            write_prepared_runtime_state(streamed, *prepared);
            if (!streamed.complete()) {
                report_error(diagnostics, streamed.failure());
                return std::nullopt;
            }
            return std::string { };
        }
        const auto output_capacity = codec_detail::add_serialization_capacity(
            kRuntimeMagic.size() + sizeof(std::uint32_t) + sizeof(std::uint8_t),
            codec_detail::add_serialization_capacity(
                prepared->path_binding.size(),
                codec_detail::add_serialization_capacity(
                    codec_detail::serialization_capacity_hint(
                        prepared->dto.path_ids),
                    codec_detail::add_serialization_capacity(
                        codec_detail::serialization_capacity_hint(
                            prepared->dto.state),
                        codec_detail::serialization_capacity_hint(
                            prepared->dto.process_table)))));
        Writer writer { output_capacity };
        write_prepared_runtime_state(writer, *prepared);
        if (!writer.failure().empty()) {
            report_error(diagnostics, writer.failure());
            return std::nullopt;
        }
        return std::move(writer).finish();
    } catch (const std::bad_alloc&) {
        report_error(diagnostics,
            "runtime state allocation failed while serializing design rows");
    } catch (const std::length_error&) {
        report_error(diagnostics,
            "runtime state allocation exceeds a host container limit");
    }
    return std::nullopt;
}

} // namespace

std::optional<std::string> serialize_runtime_design_state(
    const elaboration::ElaboratedDesign& design,
    const semantic::HierarchyPathTable* const external_paths,
    diagnostic::Engine& diagnostics)
{
    return serialize_design_rows(design, external_paths, diagnostics);
}

std::optional<std::string> serialize_runtime_design_state(
    elaboration::ElaboratedDesign&& design,
    const semantic::HierarchyPathTable* const external_paths,
    diagnostic::Engine& diagnostics)
{
    return serialize_design_rows(
        std::move(design), external_paths, diagnostics);
}

bool serialize_runtime_design_state(
    const elaboration::ElaboratedDesign& design,
    const semantic::HierarchyPathTable* const external_paths,
    std::ostream& output,
    diagnostic::Engine& diagnostics)
{
    return serialize_design_rows(design, external_paths, diagnostics, &output)
        .has_value();
}

bool serialize_runtime_design_state(
    elaboration::ElaboratedDesign&& design,
    const semantic::HierarchyPathTable* const external_paths,
    std::ostream& output,
    diagnostic::Engine& diagnostics)
{
    return serialize_design_rows(
               std::move(design), external_paths, diagnostics, &output)
        .has_value();
}

bool serialize_runtime_path_state(
    const elaboration::ElaboratedDesignState& state,
    const semantic::HierarchyPathTable* const external_paths,
    std::ostream& output,
    diagnostic::Engine& diagnostics)
{
    auto prepared = prepare_runtime_state(
        state, { }, external_paths, diagnostics);
    if (!prepared) {
        return false;
    }
    Writer writer { &output, nullptr };
    write_prepared_runtime_state(writer, *prepared);
    if (!writer.complete()) {
        report_error(diagnostics, writer.failure());
        return false;
    }
    return true;
}

std::optional<std::string> runtime_path_state_checksum(
    const elaboration::ElaboratedDesignState& state,
    const semantic::HierarchyPathTable* const external_paths,
    diagnostic::Engine& diagnostics)
{
    auto prepared = prepare_runtime_state(
        state, { }, external_paths, diagnostics);
    if (!prepared) {
        return std::nullopt;
    }
    support::Sha256 checksum;
    Writer writer { nullptr, &checksum };
    write_prepared_runtime_state(writer, *prepared);
    if (!writer.complete()) {
        report_error(diagnostics, writer.failure());
        return std::nullopt;
    }
    return support::Sha256::hex(checksum.finish());
}

std::optional<elaboration::ElaboratedDesignState>
deserialize_runtime_path_state(
    const std::string_view bytes,
    std::string source_name,
    const semantic::HierarchyPathTable* const external_paths,
    diagnostic::Engine& diagnostics)
{
    auto decoded = deserialize_runtime_program_state(
        bytes, source_name, external_paths, diagnostics);
    if (!decoded) {
        return std::nullopt;
    }
    return materialize_public_runtime_state(
        std::move(*decoded), source_name, diagnostics);
}

std::optional<DecodedRuntimeProgramState> deserialize_runtime_program_state(
    const std::string_view bytes,
    std::string source_name,
    const semantic::HierarchyPathTable* const external_paths,
    diagnostic::Engine& diagnostics)
{
    if (bytes.size() > kMaximumPayloadBytes) {
        report_error(diagnostics,
            "runtime state exceeds the maximum payload size", source_name);
        return std::nullopt;
    }
    return decode_runtime_payload(
        [&](DecodeBudget* const budget) {
            return Reader { bytes, budget };
        },
        bytes.size(), std::move(source_name), external_paths, diagnostics);
}

std::optional<elaboration::ElaboratedDesignState>
deserialize_runtime_path_state(
    std::istream& input,
    const std::uint64_t size,
    std::string source_name,
    const semantic::HierarchyPathTable* const external_paths,
    diagnostic::Engine& diagnostics)
{
    auto decoded = deserialize_runtime_program_state(
        input, size, source_name, external_paths, diagnostics);
    if (!decoded) {
        return std::nullopt;
    }
    return materialize_public_runtime_state(
        std::move(*decoded), source_name, diagnostics);
}

std::optional<DecodedRuntimeProgramState> deserialize_runtime_program_state(
    std::istream& input,
    const std::uint64_t size,
    std::string source_name,
    const semantic::HierarchyPathTable* const external_paths,
    diagnostic::Engine& diagnostics)
{
    return decode_runtime_payload(
        [&](DecodeBudget* const budget) {
            return Reader { input, size, budget };
        },
        size, std::move(source_name), external_paths, diagnostics);
}

} // namespace fsim::app::runtime_path_codec
