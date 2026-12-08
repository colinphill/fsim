// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "fsim/systemc_abi.h"

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace fsim::runtime::simir {
class ProcessExecutionContext;
}

namespace fsim::systemc {

struct PortDescription {
    fsim_sc_handle_v1 handle{};
    std::string name;
    fsim_sc_port_direction_v1 direction{FSIM_SC_INPUT};
    fsim_sc_value_encoding_v1 encoding{FSIM_SC_BIT2};
    std::uint32_t width{};
    fsim_sc_handle_v1 bound_object{};
};

struct ConstructionParameterDescription {
    std::string name;
    fsim_sc_construction_type_v1 type{
        FSIM_SC_CONSTRUCTION_INTEGER};
    std::optional<std::int64_t> default_value;
};

struct SensitivityDescription {
    fsim_sc_handle_v1 object{};
    fsim_sc_edge_kind_v1 edge{FSIM_SC_ANY_EDGE};
};

struct ProcessDescription {
    fsim_sc_handle_v1 handle{};
    std::string name;
    fsim_sc_process_entry_v1 entry{};
    void* user{};
    std::vector<SensitivityDescription> sensitivity;
};

struct InternalSignalDescription {
    fsim_sc_handle_v1 handle{};
    std::string name;
    fsim_sc_value_encoding_v1 encoding{FSIM_SC_BIT2};
    std::uint32_t width{};
    std::vector<std::uint8_t> initial_value;
};

struct ExportDescription {
    fsim_sc_handle_v1 handle{};
    std::string name;
    fsim_sc_value_encoding_v1 encoding{FSIM_SC_BIT2};
    std::uint32_t width{};
    fsim_sc_handle_v1 bound_object{};
    bool writable{true};
};

struct LifecycleDescription {
    fsim_sc_lifecycle_entry_v1 before_end_of_elaboration{};
    fsim_sc_lifecycle_entry_v1 end_of_elaboration{};
    fsim_sc_lifecycle_entry_v1 start_of_simulation{};
    fsim_sc_lifecycle_entry_v1 end_of_simulation{};
    void* user{};
};

/// A native module that stands for an HDL design unit (mark_hdl_module):
/// the unit as a project top spells it and its integer actuals.
struct HdlChildDescription {
    std::string unit;
    std::vector<std::pair<std::string, std::int64_t>> actuals;
};

struct ModuleDescription {
    fsim_sc_handle_v1 handle{};
    fsim_sc_handle_v1 parent{};
    std::string factory;
    std::string instance;
    std::vector<std::pair<std::string, std::int64_t>>
        construction_values;
    std::vector<PortDescription> ports;
    std::vector<ProcessDescription> processes;
    std::vector<InternalSignalDescription> internal_signals;
    std::vector<ExportDescription> exports;
    std::vector<ModuleDescription> native_children;
    LifecycleDescription lifecycle;
    std::optional<HdlChildDescription> hdl;
};

enum class HierarchyObjectKind : std::uint8_t {
    module,
    port,
    foreign_child,
    process,
    signal,
    export_object,
};

struct HierarchyObjectInfo {
    fsim_sc_handle_v1 handle{};
    fsim_sc_handle_v1 parent{};
    std::string name;
    std::string path;
    HierarchyObjectKind kind{HierarchyObjectKind::module};
};

enum class MethodSuspendKind : std::uint8_t {
    halt,
    static_sensitivity,
    wait_for,
    wait_event,
};

struct MethodSuspendResult {
    MethodSuspendKind kind{MethodSuspendKind::halt};
    std::uint64_t delay_ticks{};
    std::vector<std::uint32_t> event_signals;
    bool wait_all{};
    std::optional<std::uint64_t> timeout_ticks;
    // wait_for_input_or_native_activity: the process waits for any of its
    // boundary inputs, which are its elaborated static sensitivity (the
    // bridge's input ports and the channels its HDL children drive), or
    // for timeout_ticks.
    bool boundary_inputs{};
};

/// Owns one loaded SystemC plug-in and every module object constructed from
/// its append-only elaboration factory ABI.
///
/// The resulting descriptions contain no C++ or plug-in-owned layout and can
/// be copied into DesignIR. Module objects stay alive until this registry is
/// destroyed, before the dynamic library is unloaded.
class HierarchyRegistry {
public:
    struct Impl;

    HierarchyRegistry(const HierarchyRegistry&) = delete;
    HierarchyRegistry& operator=(const HierarchyRegistry&) = delete;
    virtual ~HierarchyRegistry();

    /// Defined in libfsim_systemc. fsim's other libraries never link it:
    /// they reach it through fsim_systemc_entries_v1 (systemc_entries.hpp)
    /// and call the registry through this interface only, so the SystemC
    /// runtime is loaded only by commands that use SystemC.
    [[nodiscard]] static std::unique_ptr<HierarchyRegistry> load(
        const std::filesystem::path& path,
        std::string& error,
        bool isolated_kernel = false);

    [[nodiscard]] virtual bool has_factory(std::string_view name) const noexcept = 0;
    [[nodiscard]] virtual std::size_t factory_count() const noexcept = 0;
    [[nodiscard]] virtual std::vector<std::string> factory_names() const = 0;
    [[nodiscard]] virtual bool owns_handle(fsim_sc_handle_v1 handle) const noexcept = 0;

    /// Return copied, ABI-neutral metadata for one live hierarchy object.
    [[nodiscard]] virtual std::optional<HierarchyObjectInfo> object_info(
        fsim_sc_handle_v1 handle) const = 0;

    /// Return direct children in stable registration-handle order.
    [[nodiscard]] virtual std::vector<HierarchyObjectInfo> child_objects(
        fsim_sc_handle_v1 parent) const = 0;

    /// Find an absolute or root-relative path within one live factory root.
    [[nodiscard]] virtual std::optional<HierarchyObjectInfo> find_object(
        fsim_sc_handle_v1 root,
        std::string_view path) const = 0;
    [[nodiscard]] virtual std::optional<
        std::vector<ConstructionParameterDescription>>
    factory_parameters(std::string_view name) const = 0;

    [[nodiscard]] virtual std::optional<ModuleDescription> instantiate(
        std::string_view factory,
        std::string_view instance,
        fsim_sc_handle_v1 parent,
        std::string& error) = 0;
    [[nodiscard]] virtual std::optional<ModuleDescription> instantiate(
        std::string_view factory,
        std::string_view instance,
        fsim_sc_handle_v1 parent,
        std::span<const std::pair<std::string, std::int64_t>>
            construction_actuals,
        std::string& error) = 0;

    /// Bind one plug-in object handle to its dense common-runtime signal.
    /// Bindings are immutable and may be shared by repeated simulations of
    /// the same built design.
    virtual void bind_runtime_object(
        fsim_sc_handle_v1 object,
        std::uint32_t signal) = 0;

    /// Set the exact number of femtoseconds represented by one common
    /// simulation tick. Must be called before process execution.
    virtual void set_time_resolution(std::uint64_t femtoseconds_per_tick) = 0;

    /// Invoke before_end_of_elaboration for every selected root, then
    /// end_of_elaboration for every root. Each phase runs at most once.
    virtual void complete_elaboration(
        std::span<const fsim_sc_handle_v1> roots) = 0;

    /// Invoke start_of_simulation once for every selected root.
    virtual void start_simulation(
        std::span<const fsim_sc_handle_v1> roots) = 0;

    /// Invoke end_of_simulation once in reverse root order.
    virtual void end_simulation(
        std::span<const fsim_sc_handle_v1> roots,
        std::uint64_t current_time = 0) = 0;

    /// Invoke or resume a registered SystemC process with host reads/writes
    /// redirected to the supplied common-kernel execution context.
    [[nodiscard]] virtual MethodSuspendResult invoke_process(
        fsim_sc_handle_v1 process,
        runtime::simir::ProcessExecutionContext& context) = 0;

    [[nodiscard]] virtual const std::filesystem::path& path() const noexcept = 0;

protected:
    HierarchyRegistry() = default;
};

} // namespace fsim::systemc
