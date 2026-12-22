// SPDX-License-Identifier: Apache-2.0
#include "fsim/runtime/scheduler_events.hpp"
#include "fsim/runtime/simir_interpreter.hpp"
#include "fsim/runtime/systemverilog_string.hpp"
#include "simir_internal.hpp"
#include "simir_static_kernel.hpp"
#include "simir_static_kernel_state.hpp"

#include <algorithm>
#include <cmath>
#include <ctime>
#include <cstdlib>
#include <iostream>
#include <limits>
#include <map>
#include <memory>
#include <ranges>
#include "fsim/runtime/run_state_image.hpp"
#include "simir_execution_context.hpp"
#include "fsim/runtime/logic.hpp"
#include "fsim/runtime/packed_value.hpp"
#include "fsim/runtime/scheduler.hpp"
#include "fsim/runtime/simir.hpp"
#include "fsim/runtime/simir_container_value.hpp"
#include "fsim/runtime/simir_ids.hpp"
#include "fsim/runtime/simir_operation_storage.hpp"
#include "fsim/runtime/simir_operations_extended.hpp"
#include "fsim/runtime/simir_shared_vector.hpp"
#include "fsim/runtime/simir_signal_queries.hpp"
#include "fsim/runtime/simir_vital.hpp"
#include "fsim/runtime/sva_engine.hpp"
#include "fsim/runtime/systemverilog_scalar.hpp"
#include "fsim/support/teardown.hpp"
#include "simir_driver_table.hpp"
#include "simir_operation_kinds.hpp"
#include "simir_process_program.hpp"
#include "simir_signal_storage.hpp"
#include <bit>
#include <chrono>
#include <iomanip>
#include <numeric>
#include <sstream>
#include <array>
#include <cstdint>
#include <exception>
#include <filesystem>
#include <functional>
#include <optional>
#include <set>
#include <span>
#include <stdexcept>
#include <string>
#include <string_view>
#include <type_traits>
#include <unordered_map>
#include <utility>
#include <vector>

namespace fsim::runtime::simir {

void Interpreter::set_file_root(std::filesystem::path root)
{
    impl_->set_file_root(std::move(root));
}

FileHandle Interpreter::mcd_open(const std::string_view name)
{
    return impl_->mcd_open(name);
}

FileHandle Interpreter::mcd_close(const FileHandle descriptor)
{
    return impl_->mcd_close(descriptor);
}

std::optional<std::string> Interpreter::mcd_name(
    const FileHandle descriptor) const
{
    return impl_->mcd_name(descriptor);
}

bool Interpreter::mcd_write(
    const FileHandle descriptor, const std::string_view text)
{
    return impl_->mcd_write(descriptor, text);
}

bool Interpreter::mcd_flush(const FileHandle descriptor)
{
    return impl_->mcd_flush(descriptor);
}

void Interpreter::set_operation_budget(const std::uint64_t operations)
{
    impl_->operation_budget = operations;
}

void Interpreter::set_reset_values(
    const std::int32_t count, const std::int32_t value) noexcept
{
    impl_->reset_count_result = count;
    impl_->reset_value_result = value;
}

void Interpreter::set_plusargs(const std::span<const std::string> plusargs)
{
    if (impl_->started) {
        throw std::logic_error {
            "cannot set SimIR plusargs after start"
        };
    }
    impl_->plusargs.assign(plusargs.begin(), plusargs.end());
    ++impl_->kernel_environment_revision;
}

void Interpreter::set_time_resolution_femtoseconds(
    const std::uint64_t femtoseconds)
{
    if (impl_->started) {
        throw std::logic_error {
            "cannot set SimIR time resolution after start"
        };
    }
    if (femtoseconds == 0) {
        throw std::invalid_argument {
            "SimIR time resolution must be positive"
        };
    }
    impl_->time_format.resolution_femtoseconds = femtoseconds;
    auto magnitude = femtoseconds;
    auto exponent = std::int32_t { -15 };
    while (magnitude >= 10 && exponent < 0) {
        magnitude /= 10;
        ++exponent;
    }
    impl_->time_format.units = exponent;
}

void Interpreter::set_process_random_ordinals(
    std::vector<std::uint64_t> ordinals)
{
    impl_->process_random_ordinals = std::move(ordinals);
}

std::optional<std::uint64_t> Interpreter::take_class_allocation_seed()
{
    if (auto pending = std::exchange(
            impl_->pending_class_allocation_seed, std::nullopt)) {
        return pending;
    }
    if (impl_->allocation_random_draw) {
        const auto high = impl_->allocation_random_draw();
        return (static_cast<std::uint64_t>(high) << 32U)
            | impl_->allocation_random_draw();
    }
    return std::nullopt;
}

void Interpreter::set_class_allocate_context_hook(
    ClassAllocateContextHook hook)
{
    impl_->class_allocate_context_hook = std::move(hook);
}

void Interpreter::set_coverage_sample_hook(CoverageSampleHook hook)
{
    impl_->coverage_sample_hook = std::move(hook);
}

void Interpreter::set_coverage_query_hook(CoverageQueryHook hook)
{
    impl_->coverage_query_hook = std::move(hook);
}

void Interpreter::set_coverage_option_hook(CoverageOptionHook hook)
{
    impl_->coverage_option_hook = std::move(hook);
}

void Interpreter::set_vhdl_psl_api_hook(VhdlPslApiHook hook)
{
    impl_->vhdl_psl_api_hook = std::move(hook);
}

void Interpreter::set_vhdl_psl_sample_hook(VhdlPslSampleHook hook)
{
    impl_->vhdl_psl_sample_hook = std::move(hook);
}

void Interpreter::set_coverage_control_hook(CoverageControlHook hook)
{
    impl_->coverage_control_hook = std::move(hook);
}

void Interpreter::set_system_command_hook(SystemCommandHook hook)
{
    impl_->system_command_hook = std::move(hook);
}

void Interpreter::set_vcd_control_hook(VcdControlHook hook)
{
    impl_->vcd_control_hook = std::move(hook);
}

void Interpreter::set_coverage_database_control_hook(
    CoverageDatabaseControlHook hook)
{
    impl_->coverage_database_control_hook = std::move(hook);
}

void Interpreter::set_class_property_read_hook(ClassPropertyReadHook hook)
{
    impl_->class_property_read_hook = std::move(hook);
}

void Interpreter::set_class_property_write_hook(ClassPropertyWriteHook hook)
{
    impl_->class_property_write_hook = std::move(hook);
}

void Interpreter::set_event_object_hook(EventObjectHook hook)
{
    impl_->event_object_hook = std::move(hook);
}

void Interpreter::set_class_property_container_hook(
    ClassPropertyContainerHook hook)
{
    impl_->class_property_container_hook = std::move(hook);
}

void Interpreter::set_class_container_watched_hook(
    ClassContainerWatchedHook hook)
{
    impl_->class_container_watched_hook = std::move(hook);
}

void Interpreter::set_class_method_call_context_hook(
    ClassMethodCallContextHook hook)
{
    impl_->class_method_call_context_hook = std::move(hook);
}

void Interpreter::set_class_static_property_read_hook(
    ClassStaticPropertyReadHook hook)
{
    impl_->class_static_property_read_hook = std::move(hook);
}

void Interpreter::set_class_static_property_write_hook(
    ClassStaticPropertyWriteHook hook)
{
    impl_->class_static_property_write_hook = std::move(hook);
}

void Interpreter::set_class_static_method_call_context_hook(
    ClassStaticMethodCallContextHook hook)
{
    impl_->class_static_method_call_context_hook = std::move(hook);
}

void Interpreter::set_dpi_function_call_hook(DpiFunctionCallHook hook)
{
    impl_->dpi_function_call_hook = std::move(hook);
}

void Interpreter::set_dpi_site_hooks(DpiSiteHooks hooks)
{
    impl_->dpi_site_hooks = std::move(hooks);
    impl_->dpi_sites.clear();
}

SignalId Interpreter::add_signal(Signal signal)
{
    if (impl_->started || impl_->start_in_progress) {
        throw std::logic_error("cannot add a SimIR signal after start");
    }
    return impl_->push_signal_late(std::move(signal));
}

SignalId Interpreter::Impl::push_signal_late(Signal signal)
{
    const auto id = static_cast<SignalId>(signals.size());
    if (static_cast<std::size_t>(id) != signals.size()) {
        throw std::length_error("too many SimIR signals");
    }
    const auto valid_strength = [](const StrengthRank rank) {
        return static_cast<std::underlying_type_t<StrengthRank>>(rank)
            <= static_cast<std::underlying_type_t<StrengthRank>>(
                StrengthRank::supply);
    };
    if (!valid_strength(signal.implicit_drive_strength.zero)
        || !valid_strength(signal.implicit_drive_strength.one)
        || (signal.charge_strength
            && !valid_strength(*signal.charge_strength))) {
        throw std::invalid_argument { "invalid SimIR signal strength metadata" };
    }
    if (signal.systemverilog_scalar != SystemVerilogScalarKind::None) {
        const auto scalar = decode_systemverilog_scalar_payload(
            signal.initial_value, signal.systemverilog_scalar);
        const auto classification = scalar
            ? classify_systemverilog_scalar(scalar.value)
            : SystemVerilogScalarClassification {
                  .error = SystemVerilogScalarError::InvalidKind
              };
        const bool valid_value = signal.systemverilog_scalar
                == SystemVerilogScalarKind::Time
            ? signal.initial_value.width() == 64U
                && !signal.initial_value.is_logic9()
            : scalar
                && (signal.systemverilog_scalar
                        == SystemVerilogScalarKind::Chandle
                    || (classification && classification.finite));
        // A real net of a user-defined nettype resolves with its function
        // (IEEE 1800-2023 6.6.7).
        const bool nettype_resolved
            = signal.resolution == ResolutionKind::user_function
            && signal.vhdl_resolver
            && signal.vhdl_resolver->systemverilog_nettype;
        if (!valid_value
            || (signal.resolution != ResolutionKind::none
                && !nettype_resolved)
            || signal.implicit_driver || signal.charge_strength
            || signal.charge_decay) {
            throw std::invalid_argument {
                "invalid SimIR SystemVerilog scalar signal metadata"
            };
        }
    }
    signal.initial_value = Interpreter::Impl::coerce_value_kind(
        std::move(signal.initial_value), signal.value_kind);
    // A net's X bits come from delayed continuous assignments, whose
    // drivers read X until their first value matures.
    if ((signal.resolution == ResolutionKind::sv_wire
            || signal.resolution == ResolutionKind::sv_wand
            || signal.resolution == ResolutionKind::sv_wor)
        && !signal.initial_value.is_logic9()) {
        for (std::size_t bit = 0; bit < signal.initial_value.width(); ++bit) {
            if (signal.initial_value.get(bit) == Logic4::x) {
                delayed_net_initial_values.emplace(
                    id, signal.initial_value);
                break;
            }
        }
    }
    driven_values.push_back(signal.initial_value);
    driver_values.emplace_back();
    direct_single_driver_routes.emplace_back();
    direct_single_driver_word_scratch.emplace_back();
    direct_single_driver_logic9_word_scratch.emplace_back();
    native_word_update_signals.emplace_back();
    native_logic9_word_update_signals.emplace_back();
    direct_single_driver_processes.push_back(
        std::numeric_limits<ProcessId>::max());
    stable_single_writer_processes.push_back(
        std::numeric_limits<ProcessId>::max());
    signal_transaction_observed.push_back(false);
    signal_writer_counts.push_back(0U);
    forced_driver_values.emplace_back();
    forced_driver_masks.emplace_back();
    external_driver_values.emplace_back();
    charge_decay_handles.emplace_back();
    charge_values.push_back(
        signal.charge_strength
            ? std::make_unique<PackedLogic4>(signal.initial_value)
            : nullptr);
    signal_last_values.push_back(signal.initial_value);
    signal_selection_histories.emplace_back();
    signal_selection_transaction_region_pending.push_back(0U);
    signal_selection_transaction_pending_listed.push_back(0U);
    signal_container_aggregate_aliases.emplace_back(std::nullopt);
    aggregate_signal_current_projection.emplace_back(std::nullopt);
    aggregate_signal_stored_projection.emplace_back(std::nullopt);
    aggregate_signal_batches.emplace_back();
    aggregate_signal_current_projection_revisions.push_back(0U);
    aggregate_signal_stored_projection_revisions.push_back(0U);
    aggregate_signal_last_changes.emplace_back(std::nullopt);
    aggregate_signal_last_projection_revisions.push_back(0U);
    forced_values.emplace_back();
    forced_masks.emplace_back();
    if (!signal.initial_value.is_logic9()
        && signal.initial_value.width() <= 64U) {
        const auto word = signal.initial_value.unchecked_low_word();
        direct_signal_aval.push_back(word.aval);
        direct_signal_bval.push_back(word.bval);
        direct_signal_last_aval.push_back(word.aval);
        direct_signal_last_bval.push_back(word.bval);
    } else {
        direct_signal_aval.push_back(0U);
        direct_signal_bval.push_back(0U);
        direct_signal_last_aval.push_back(0U);
        direct_signal_last_bval.push_back(0U);
    }
    if (signal.initial_value.is_logic9()
        && signal.initial_value.width() != 0U
        && signal.initial_value.width() <= 64U) {
        direct_signal_logic9_plane0.resize(id, 0U);
        direct_signal_logic9_plane1.resize(id, 0U);
        direct_signal_logic9_plane2.resize(id, 0U);
        direct_signal_logic9_plane3.resize(id, 0U);
        direct_signal_last_logic9_plane0.resize(id, 0U);
        direct_signal_last_logic9_plane1.resize(id, 0U);
        direct_signal_last_logic9_plane2.resize(id, 0U);
        direct_signal_last_logic9_plane3.resize(id, 0U);
        const auto word = signal.initial_value.logic9_low_word();
        direct_signal_logic9_plane0.push_back(word.planes[0]);
        direct_signal_logic9_plane1.push_back(word.planes[1]);
        direct_signal_logic9_plane2.push_back(word.planes[2]);
        direct_signal_logic9_plane3.push_back(word.planes[3]);
        direct_signal_last_logic9_plane0.push_back(word.planes[0]);
        direct_signal_last_logic9_plane1.push_back(word.planes[1]);
        direct_signal_last_logic9_plane2.push_back(word.planes[2]);
        direct_signal_last_logic9_plane3.push_back(word.planes[3]);
    }
    direct_signal_materialization_pending.push_back(0U);
    if (direct_wide_signal_aval.size()
        > std::numeric_limits<std::uint32_t>::max()) {
        throw std::length_error {
            "SimIR direct signal plane exceeds its native offset range"
        };
    }
    const auto wide_offset = static_cast<std::uint32_t>(
        direct_wide_signal_aval.size());
    direct_wide_signal_offsets.push_back(wide_offset);
    const auto words = signal.initial_value.aval_words().size();
    if (words > std::numeric_limits<std::uint32_t>::max()
            - direct_wide_signal_aval.size()) {
        throw std::length_error {
            "SimIR direct signal plane exceeds its native word range"
        };
    }
    if (!signal.initial_value.is_logic9()) {
        const auto aval = signal.initial_value.aval_words();
        const auto bval = signal.initial_value.bval_words();
        direct_wide_signal_aval.insert(
            direct_wide_signal_aval.end(),
            aval.begin(), aval.end());
        direct_wide_signal_bval.insert(
            direct_wide_signal_bval.end(),
            bval.begin(), bval.end());
    } else {
        const auto plane0 = signal.initial_value.logic9_plane_words(0U);
        const auto plane1 = signal.initial_value.logic9_plane_words(1U);
        const auto plane2 = signal.initial_value.logic9_plane_words(2U);
        const auto plane3 = signal.initial_value.logic9_plane_words(3U);
        direct_wide_signal_logic9_plane2.resize(wide_offset, 0U);
        direct_wide_signal_logic9_plane3.resize(wide_offset, 0U);
        direct_wide_signal_aval.insert(
            direct_wide_signal_aval.end(),
            plane0.begin(), plane0.end());
        direct_wide_signal_bval.insert(
            direct_wide_signal_bval.end(),
            plane1.begin(), plane1.end());
        direct_wide_signal_logic9_plane2.insert(
            direct_wide_signal_logic9_plane2.end(),
            plane2.begin(), plane2.end());
        direct_wide_signal_logic9_plane3.insert(
            direct_wide_signal_logic9_plane3.end(),
            plane3.begin(), plane3.end());
    }
    if (!signal.vhdl_scalar_runs.empty()) {
        vhdl_scalar_runs.emplace(id, signal.vhdl_scalar_runs);
    }
    if (!signal.vhdl_conversion_drivers.empty()) {
        vhdl_stamp_origins = true;
        for (const auto& driver : signal.vhdl_conversion_drivers) {
            for (const auto source : driver.sources) {
                auto& dependents = vhdl_conversion_dependents[source];
                // Signal ids only grow, so an earlier push of this id can
                // only be the last entry.
                if (dependents.empty() || dependents.back() != id) {
                    dependents.push_back(id);
                }
            }
        }
        vhdl_conversion_drivers.emplace(
            id, std::move(signal.vhdl_conversion_drivers));
    }
    // The drivers that start at another value than the signal's default,
    // the drivers of a formal port that shares its actual's storage (IEEE
    // 1076-2019 14.7.2, 6.5.2).
    for (auto& own : signal.vhdl_driver_initials) {
        vhdl_driver_initials.insert_or_assign(
            vhdl_driver_initial_key(id, own.process), std::move(own.value));
    }
    if (signal.vhdl_resolver) {
        vhdl_stamp_origins = true;
        // Each driver of a resolved VHDL signal starts at the signal's
        // initial value (IEEE 1076-2008 14.7.2), unless it is listed above.
        for (const auto source : signal.vhdl_resolver->sources) {
            vhdl_conversion_dependents[source].push_back(id);
        }
        vhdl_resolvers.emplace(id, std::move(*signal.vhdl_resolver));
        vhdl_driver_initial_values.emplace(id, signal.initial_value);
    }
    if (signal.sampled_property) {
        // A signal that samples an object's property (IEEE 1800-2023
        // 16.5.1; refresh_sampled_properties).
        sampled_properties.push_back({ id, std::move(*signal.sampled_property),
            signal.initial_value, signal.initial_value });
    }
    SignalHot hot {
        .initial_value = std::move(signal.initial_value),
        .resolution = signal.resolution,
        .value_kind = signal.value_kind,
        .systemverilog_scalar = signal.systemverilog_scalar,
        .event_variable = signal.event_variable,
        .has_implicit_driver = signal.implicit_driver.has_value(),
        .has_charge_strength = signal.charge_strength.has_value(),
    };
    SignalCold cold {
        .name = std::move(signal.name),
        .implicit_driver = std::move(signal.implicit_driver),
        .implicit_drive_strength = signal.implicit_drive_strength,
        .charge_strength = std::move(signal.charge_strength),
        .charge_decay = std::move(signal.charge_decay),
    };
    signals.push_back(std::move(hot));
    try {
        signal_cold.push_back(std::move(cold));
    } catch (...) {
        signals.pop_back();
        throw;
    }
    switch_endpoint_adjacency.emplace_back();
    switch_control_adjacency.emplace_back();
    invalidate_switch_components();
    event_identities.push_back(id);
    event_identity_members.emplace_back();
    if (signals.back().event_variable) {
        event_identity_members.back().push_back(id);
    }
    dynamic_fanout.emplace_back();
    event_states.emplace_back();
    signal_events.emplace_back();
    signal_event_scheduling_stamps.emplace_back();
    signal_transactions.emplace_back();
    signal_transaction_systemverilog.push_back(0U);
    signal_container_aliases.emplace_back();
    signal_container_element_aliases.emplace_back(std::nullopt);
    sampled_value_dependency_mask.push_back(0U);
    monitor_signal_watch_mask.push_back(0U);
    signal_value_revisions.push_back(1U);
    static_fanout_dirty = true;
    if (started) {
        // A signal added to the running simulation extends the tables that
        // start() sized; the others are bounds-checked or sized on use.
        if (static_kernel_owned_signal.size() == id) {
            static_kernel_owned_signal.push_back(static_kernel ? 1U : 0U);
        }
        if (native_signal_dependency_mask.size() == id) {
            native_signal_dependency_mask.push_back(0U);
        }
        if (module_path_destination_mask.size() == id) {
            module_path_destination_mask.push_back(0U);
        }
        if (requires_sampled_values && sampled_defaults.size() == id) {
            sampled_defaults.emplace_back();
            sampled_values.emplace_back();
        }
    }
    return id;
}

StringObjectId Interpreter::add_string_object(StringObject object)
{
    if (impl_->started || impl_->start_in_progress) {
        throw std::logic_error {
            "cannot add a SimIR string object after start"
        };
    }
    if (object.initial_value.size() > maximum_string_bytes) {
        throw std::length_error { "SimIR string object exceeds byte limit" };
    }
    (void)systemverilog_string_length(object.initial_value);
    const auto id = static_cast<StringObjectId>(impl_->string_objects.size());
    if (static_cast<std::size_t>(id)
        != impl_->string_objects.size()) {
        throw std::length_error { "too many SimIR string objects" };
    }
    impl_->string_objects.push_back(std::move(object));
    return id;
}

ContainerObjectId Interpreter::add_container_object(
    ContainerObject object)
{
    if (impl_->started || impl_->start_in_progress) {
        throw std::logic_error {
            "cannot add a SimIR container object after start"
        };
    }
    validate_container_value(object.initial_value);
    const auto id = static_cast<ContainerObjectId>(
        impl_->container_objects.size());
    if (static_cast<std::size_t>(id)
        != impl_->container_objects.size()) {
        throw std::length_error { "too many SimIR container objects" };
    }
    if (object.slice_alias) {
        const auto& alias = *object.slice_alias;
        if (alias.object >= id) {
            throw std::invalid_argument {
                "a SimIR container slice alias must reference an earlier object"
            };
        }
        const auto& source = impl_->container_objects[alias.object].initial_value.type;
        const auto& target = object.initial_value.type;
        const auto element_count =
            [](const std::int32_t left,
                const std::int32_t right) {
                return static_cast<std::uint64_t>(
                           left >= right
                               ? static_cast<std::int64_t>(left) - right
                               : static_cast<std::int64_t>(right) - left)
                    + 1U;
            };
        const auto source_low = std::min(source.index_left, source.index_right);
        const auto source_high = std::max(source.index_left, source.index_right);
        const bool direction_matches = alias.selected_left == alias.selected_right
            || (alias.selected_left >= alias.selected_right)
                == (source.index_left >= source.index_right);
        if (!source.fixed || !target.fixed
            || alias.selected_left < source_low
            || alias.selected_left > source_high
            || alias.selected_right < source_low
            || alias.selected_right > source_high
            || !direction_matches
            || element_count(
                   alias.selected_left,
                   alias.selected_right)
                != element_count(
                    target.index_left, target.index_right)
            || source.element_width != target.element_width
            || source.two_state != target.two_state
            || source.signed_elements != target.signed_elements) {
            throw std::invalid_argument {
                "invalid SimIR static-array slice alias"
            };
        }
    }
    const auto element_count = object.initial_value.elements.size();
    impl_->container_objects.push_back(std::move(object));
    impl_->container_value_reference_exposed.push_back(0U);
    impl_->container_value_reference_exposure_in_progress.push_back(0U);
    impl_->container_signal_aliases.push_back(std::nullopt);
    impl_->container_element_signal_aliases.emplace_back(element_count);
    impl_->container_alias_write_batches.emplace_back();
    impl_->container_aggregate_signal_aliases.push_back(std::nullopt);
    impl_->container_aggregate_current_revisions.push_back(1U);
    impl_->container_aggregate_stored_revisions.push_back(1U);
    impl_->container_materialized_revisions.push_back(std::nullopt);
    impl_->container_dynamic_fanout.emplace_back();
    return id;
}

std::optional<SignalId> Interpreter::container_bridge_signal(
    const ContainerObjectId object) const
{
    if (object >= impl_->container_signal_aliases.size()
        || !impl_->container_signal_aliases[object]) {
        return std::nullopt;
    }
    return impl_->container_signal_aliases[object]->signal;
}

void Interpreter::add_container_signal_alias(
    const ContainerSignalAlias alias)
{
    if (impl_->started) {
        throw std::logic_error {
            "cannot add a SimIR container signal alias after start"
        };
    }
    if (alias.object >= impl_->container_objects.size()
        || alias.signal >= impl_->signals.size()) {
        throw std::out_of_range {
            "SimIR container signal alias identifier is out of range"
        };
    }
    if (!alias.readable && !alias.writable) {
        throw std::invalid_argument {
            "a SimIR container signal alias must be readable or writable"
        };
    }
    if (impl_->container_signal_aliases[alias.object]
        || std::ranges::any_of(
            impl_->container_element_signal_aliases[alias.object],
            [](const auto& item) { return item.has_value(); })) {
        throw std::invalid_argument {
            "a SimIR container object has more than one signal alias"
        };
    }
    const auto& object = impl_->container_objects[alias.object];
    if (object.slice_alias) {
        throw std::invalid_argument {
            "a SimIR container slice cannot alias a packed signal"
        };
    }
    const auto width = container_signal_bridge_width(object.initial_value.type);
    if (!width
        || *width
            != impl_->signals[alias.signal].initial_value.width()) {
        throw std::invalid_argument {
            "a SimIR container signal alias has incompatible width or shape"
        };
    }
    auto& reverse_aliases = impl_->signal_container_aliases[alias.signal];
    reverse_aliases.reserve(reverse_aliases.size() + 1U);
    if (impl_->container_value_reference_exposed[alias.object]) {
        impl_->expose_signal_value_reference(alias.signal);
    }
    impl_->revoke_stable_writer_shadow_for_container_alias(alias.signal);
    impl_->container_signal_aliases[alias.object] = alias;
    ++impl_->exposed_container_revision;
    reverse_aliases.push_back(alias.object);
    impl_->refresh_direct_single_driver_route(alias.signal);
}

void Interpreter::add_container_element_signal_alias(
    const ContainerElementSignalAlias alias)
{
    if (impl_->started) {
        throw std::logic_error {
            "cannot add a SimIR container element alias after start"
        };
    }
    if (alias.object >= impl_->container_objects.size()
        || alias.signal >= impl_->signals.size()) {
        throw std::out_of_range {
            "SimIR container element alias identifier is out of range"
        };
    }
    if (!alias.readable && !alias.writable) {
        throw std::invalid_argument {
            "a SimIR container element alias must be readable or writable"
        };
    }
    const auto& object = impl_->container_objects[alias.object];
    const auto& type = object.initial_value.type;
    if (object.slice_alias || !type.fixed || type.dimensions.empty()
        || (type.element_kind != ContainerElementKind::Packed
            && type.element_kind != ContainerElementKind::Scalar)
        || alias.ordinal
            >= impl_->container_element_signal_aliases[alias.object].size()
        || impl_->container_signal_aliases[alias.object]
        || impl_->container_aggregate_signal_aliases[alias.object]
        || impl_->container_element_signal_aliases[alias.object][alias.ordinal]
        || impl_->signal_container_element_aliases[alias.signal]
        || impl_->signal_container_aggregate_aliases[alias.signal]
        || !impl_->signal_container_aliases[alias.signal].empty()
        || impl_->signals[alias.signal].initial_value.width()
            != type.element_width
        || impl_->signals[alias.signal].value_kind != ValueKind::logic4
        || impl_->signals[alias.signal].initial_value.is_logic9()) {
        throw std::invalid_argument {
            "a SimIR container element alias has incompatible shape or duplicates"
        };
    }
    if (impl_->container_value_reference_exposed[alias.object]) {
        impl_->expose_signal_value_reference(alias.signal);
    }
    impl_->revoke_stable_writer_shadow_for_container_alias(alias.signal);
    impl_->container_element_signal_aliases[alias.object][alias.ordinal] = alias;
    ++impl_->exposed_container_revision;
    impl_->signal_container_element_aliases[alias.signal]
        = std::pair { alias.object, static_cast<std::size_t>(alias.ordinal) };
    impl_->refresh_direct_single_driver_route(alias.signal);
}

void Interpreter::add_container_aggregate_signal_alias(
    const ContainerAggregateSignalAlias alias)
{
    if (impl_->started) {
        throw std::logic_error {
            "cannot add a SimIR aggregate signal alias after start"
        };
    }
    if (alias.object >= impl_->container_objects.size()
        || alias.signal >= impl_->signals.size()) {
        throw std::out_of_range {
            "SimIR aggregate signal alias identifier is out of range"
        };
    }
    if (!alias.readable) {
        throw std::invalid_argument {
            "a SimIR aggregate signal alias must be readable"
        };
    }
    const auto& object = impl_->container_objects[alias.object];
    const auto& type = object.initial_value.type;
    const auto& elements = impl_->container_element_signal_aliases[alias.object];
    const auto width = container_signal_bridge_width(type);
    if (object.slice_alias || !type.fixed || type.dimensions.empty()
        || type.element_kind != ContainerElementKind::Packed
        || type.element_width == 0U
        // The elements of an array of nets of a two-state user-defined
        // nettype (IEEE 1800-2023 6.6.7) are nets too.
        || (type.two_state
            && impl_->signals[alias.signal].resolution
                != ResolutionKind::user_function)
        || !width || *width != impl_->signals[alias.signal].initial_value.width()
        || impl_->signals[alias.signal].initial_value.is_logic9()
        || impl_->signals[alias.signal].value_kind != ValueKind::logic4
        || impl_->signals[alias.signal].resolution == ResolutionKind::none
        || impl_->container_signal_aliases[alias.object]
        || impl_->container_aggregate_signal_aliases[alias.object]
        || elements.size() != object.initial_value.elements.size()
        || std::ranges::any_of(elements, [](const auto& element) {
            return !element || !element->readable || !element->writable;
        })
        || impl_->signal_container_aggregate_aliases[alias.signal]
        || impl_->signal_container_element_aliases[alias.signal]
        || !impl_->signal_container_aliases[alias.signal].empty()) {
        throw std::invalid_argument {
            "a SimIR aggregate alias has incompatible shape or backing elements"
        };
    }
    for (const auto& element : elements) {
        const auto& signal = impl_->signals[element->signal];
        if (signal.initial_value.width() != type.element_width
            || signal.initial_value.is_logic9()
            || signal.value_kind != ValueKind::logic4
            || signal.resolution != impl_->signals[alias.signal].resolution) {
            throw std::invalid_argument {
                "a SimIR aggregate alias has incompatible element signals"
            };
        }
    }
    // Allocate both wide projections before publishing either alias direction.
    // A failed registration must leave the original signal route usable.
    PackedLogic4 current_projection { *width, Logic4::zero };
    PackedLogic4 stored_projection { *width, Logic4::zero };
    const auto element_width = object.initial_value.type.element_width;
    const auto count = elements.size();
    for (std::size_t ordinal = 0U; ordinal < count; ++ordinal) {
        const auto signal = elements[ordinal]->signal;
        const auto offset = (count - ordinal - 1U) * element_width;
        current_projection.insert_bits(
            impl_->signals[signal].initial_value, offset);
        stored_projection.insert_bits(impl_->driven_values[signal], offset);
    }
    if (impl_->container_value_reference_exposed[alias.object]) {
        impl_->expose_signal_value_reference(alias.signal);
    }
    impl_->revoke_stable_writer_shadow_for_container_alias(alias.signal);
    impl_->container_aggregate_signal_aliases[alias.object] = alias;
    ++impl_->exposed_container_revision;
    impl_->signal_container_aggregate_aliases[alias.signal] = alias.object;
    impl_->has_container_aggregate_aliases = true;
    impl_->aggregate_signal_current_projection[alias.signal].emplace(
        std::move(current_projection));
    impl_->aggregate_signal_stored_projection[alias.signal].emplace(
        std::move(stored_projection));
    impl_->aggregate_signal_current_projection_revisions[alias.signal]
        = impl_->container_aggregate_current_revisions[alias.object];
    impl_->aggregate_signal_stored_projection_revisions[alias.signal]
        = impl_->container_aggregate_stored_revisions[alias.object];
    impl_->refresh_direct_single_driver_route(alias.signal);
}

void Interpreter::Impl::require_writable_aggregate_signal(
    const SignalId signal_id) const
{
    if (signal_id >= signal_container_aggregate_aliases.size()
        || !signal_container_aggregate_aliases[signal_id]) {
        return;
    }
    const auto object = *signal_container_aggregate_aliases[signal_id];
    const auto& alias = container_aggregate_signal_aliases.at(object);
    if (alias && !alias->writable) {
        throw std::logic_error {
            "the aggregate signal alias is observation-only"
        };
    }
}

void Interpreter::Impl::promote_container_alias_authority(
    const SignalId signal_id)
{
    std::optional<ContainerObjectId> object;
    if (signal_id < signal_container_aggregate_aliases.size()
        && signal_container_aggregate_aliases[signal_id]) {
        object = *signal_container_aggregate_aliases[signal_id];
    } else if (signal_id < signal_container_element_aliases.size()
        && signal_container_element_aliases[signal_id]) {
        object = signal_container_element_aliases[signal_id]->first;
    }
    if (!object || *object >= container_aggregate_signal_aliases.size()
        || !container_aggregate_signal_aliases[*object]
        || retained_aggregate_authorities.contains(*object)) {
        return;
    }

    const auto proxy = container_aggregate_signal_aliases[*object]->signal;
    materialize_direct_signal(proxy);
    for (const auto& alias : container_element_signal_aliases.at(*object)) {
        materialize_direct_signal(alias->signal);
    }
    auto& current = *aggregate_signal_current_projection.at(proxy);
    const auto& container = get_container_object(*object).initial_value;
    const auto& aliases = container_element_signal_aliases.at(*object);
    const auto width = container.type.element_width;
    const auto count = aliases.size();
    for (std::size_t ordinal = 0U; ordinal < count; ++ordinal) {
        current.insert_bits(
            signals.at(aliases[ordinal]->signal).initial_value,
            (count - ordinal - 1U) * width);
    }
    aggregate_signal_current_projection_revisions[proxy]
        = container_aggregate_current_revisions[*object];
    auto& stored = *aggregate_signal_stored_projection.at(proxy);
    for (std::size_t ordinal = 0U; ordinal < count; ++ordinal) {
        stored.insert_bits(
            driven_values.at(aliases[ordinal]->signal),
            (count - ordinal - 1U) * width);
    }
    aggregate_signal_stored_projection_revisions[proxy]
        = container_aggregate_stored_revisions[*object];
    retained_aggregate_authorities.insert(*object);
}

void Interpreter::Impl::promote_all_container_alias_authorities()
{
    for (const auto& alias : container_aggregate_signal_aliases) {
        if (alias) {
            promote_container_alias_authority(alias->signal);
        }
    }
}

bool Interpreter::Impl::container_alias_authority_active(
    const ContainerObjectId object) const noexcept
{
    return retained_aggregate_authorities.contains(object);
}

void Interpreter::Impl::begin_container_alias_write_batch(
    const ContainerObjectId object,
    const bool has_driver,
    const bool phasewise_storage)
{
    auto& batch = container_alias_write_batches.at(object);
    if (has_bidirectional_switches || !module_paths.empty()
        || !module_timing_checks.empty()) {
        throw std::logic_error {
            "whole-container alias writes require a design without switch, "
            "module-path, or timing-check cascades"
        };
    }
    if (stored_signal_change_hook && !phasewise_storage) {
        throw std::logic_error {
            "whole-container writes with stored observers require an "
            "atomic family storage transition"
        };
    }
    if (has_driver && driver_change_hook) {
        throw std::logic_error {
            "whole-container driver writes cannot defer driver observers "
            "without a phasewise driver update"
        };
    }

    const auto& aliases = container_element_signal_aliases.at(object);
    std::vector<ContainerAliasLeafObserver> prepared;
    prepared.reserve(aliases.size());
    for (std::size_t ordinal = 0U; ordinal < aliases.size(); ++ordinal) {
        const auto& alias = aliases[ordinal];
        if (!alias || !alias->readable || !alias->writable
            || signals.at(alias->signal).event_variable) {
            throw std::logic_error {
                "whole-container alias writes require a complete, "
                "non-cascading element map"
            };
        }
        prepared.push_back({
            alias->signal, ordinal,
            signals.at(alias->signal).initial_value });
    }

    batch.frames.push_back({ false, false, std::move(prepared) });
}

ContainerAliasLeafObserver*
Interpreter::Impl::container_alias_leaf_observer(
    const SignalId signal_id) noexcept
{
    if (signal_id >= signal_container_element_aliases.size()
        || !signal_container_element_aliases[signal_id]) {
        return nullptr;
    }
    const auto [object, ordinal]
        = *signal_container_element_aliases[signal_id];
    if (object >= container_alias_write_batches.size()) {
        return nullptr;
    }
    auto& batch = container_alias_write_batches[object];
    if (batch.frames.empty()
        || ordinal >= batch.frames.back().leaves.size()) {
        return nullptr;
    }
    auto& leaf = batch.frames.back().leaves[ordinal];
    return leaf.signal == signal_id ? &leaf : nullptr;
}

std::vector<ContainerAliasLeafObserver>
Interpreter::Impl::take_container_alias_write_batch(
    const ContainerObjectId object,
    bool& changed)
{
    if (object >= container_alias_write_batches.size()) {
        changed = false;
        return { };
    }
    auto& batch = container_alias_write_batches[object];
    if (batch.frames.empty()) {
        changed = false;
        return { };
    }
    auto& frame = batch.frames.back();
    if (!frame.captured) {
        capture_container_alias_write_batch(object);
    }
    changed = frame.changed;
    auto leaves = std::move(frame.leaves);
    batch.frames.pop_back();
    return leaves;
}

void Interpreter::Impl::finish_container_alias_write_batch(
    const ContainerObjectId object,
    std::vector<ContainerAliasLeafObserver> leaves,
    const bool changed)
{
    std::exception_ptr callback_failure;
    const auto invoke_observer = [&callback_failure](auto&& observer) {
        try {
            observer();
        } catch (...) {
            if (!callback_failure) {
                callback_failure = std::current_exception();
            }
        }
    };
    for (const auto& leaf : leaves) {
        if (leaf.current_changed && signal_change_hook) {
            invoke_observer([&] {
                signal_change_hook(
                    leaf.signal, leaf.current, scheduler.now());
            });
        }
        if (leaf.scalar_changed && scalar_signal_change_hook) {
            invoke_observer([&] {
                const auto scalar = decode_systemverilog_scalar_payload(
                    leaf.current,
                    signals.at(leaf.signal).systemverilog_scalar);
                if (!scalar) {
                    throw std::logic_error {
                        "SimIR scalar alias published an invalid payload"
                    };
                }
                scalar_signal_change_hook(
                    leaf.signal, scalar.value, scheduler.now());
            });
        }
        if (leaf.element_changed && container_element_change_hook) {
            invoke_observer([&] {
                container_element_change_hook(
                    object, leaf.ordinal, leaf.current, scheduler.now());
            });
        }
    }
    if (changed && container_object_change_hook) {
        invoke_observer([&] {
            container_object_change_hook(object, scheduler.now());
        });
    }
    if (callback_failure) {
        std::rethrow_exception(callback_failure);
    }
}

void Interpreter::Impl::capture_container_alias_write_batch(
    const ContainerObjectId object)
{
    if (object >= container_alias_write_batches.size()) {
        return;
    }
    auto& batch = container_alias_write_batches[object];
    if (batch.frames.empty() || batch.frames.back().captured) {
        return;
    }
    auto& frame = batch.frames.back();
    for (auto& leaf : frame.leaves) {
        leaf.current = signals.at(leaf.signal).initial_value;
    }
    frame.captured = true;
}

void Interpreter::Impl::begin_aggregate_signal_batch(
    const SignalId signal_id,
    const SignalChangeOrigin origin)
{
    if (signal_id >= signal_container_aggregate_aliases.size()
        || !signal_container_aggregate_aliases[signal_id]) {
        return;
    }
    auto& batch = aggregate_signal_batches.at(signal_id);
    if (batch.depth == std::numeric_limits<std::uint32_t>::max()) {
        throw std::overflow_error {
            "aggregate signal update nesting exceeds its limit"
        };
    }
    if (batch.depth == 0U) {
        batch.previous.emplace(aggregate_signal_current_value(signal_id));
        batch.changed = false;
        batch.event_prepared = false;
        batch.stored_changed = false;
        batch.stored_observer_notified = false;
        batch.transaction_changed = false;
        batch.notify_fanout = false;
        batch.driver_changed = false;
        batch.driver.reset();
        batch.origin = origin;
    }
    ++batch.depth;
}

void Interpreter::Impl::finish_aggregate_signal_batch(
    const SignalId signal_id,
    const bool defer_object_hook)
{
    if (signal_id >= aggregate_signal_batches.size()) {
        return;
    }
    auto& batch = aggregate_signal_batches[signal_id];
    if (batch.depth == 0U) {
        return;
    }
    --batch.depth;
    if (batch.depth != 0U) {
        return;
    }

    const auto previous = std::move(batch.previous);
    const bool changed = batch.changed;
    const bool event_prepared = batch.event_prepared;
    const bool stored_changed = batch.stored_changed;
    const bool stored_observer_notified
        = batch.stored_observer_notified;
    const bool transaction_changed = batch.transaction_changed;
    const bool notify_fanout = batch.notify_fanout;
    const bool driver_changed = batch.driver_changed;
    const auto driver = batch.driver;
    const auto origin = batch.origin;
    batch = { };

    if (!previous) {
        return;
    }
    const auto object
        = *signal_container_aggregate_aliases.at(signal_id);
    const auto revision = container_aggregate_current_revisions.at(object);
    if (changed) {
        signal_last_values.at(signal_id) = *previous;
        aggregate_signal_last_changes.at(signal_id).reset();
        aggregate_signal_last_projection_revisions.at(signal_id) = revision;
        auto& value_revision = signal_value_revisions.at(signal_id);
        if (value_revision == std::numeric_limits<std::uint64_t>::max()) {
            value_revision = 1U;
            std::ranges::fill(
                container_materialized_revisions, std::nullopt);
        } else {
            ++value_revision;
        }
        note_signal_revision(signal_id);
    }
    if (transaction_changed) {
        note_signal_transaction(signal_id, notify_fanout, origin);
    }
    if (!defer_object_hook) {
        if (stored_changed && stored_signal_change_hook
            && !stored_observer_notified) {
            stored_signal_change_hook(signal_id, scheduler.now());
        }
        if (driver_changed && driver_change_hook && driver) {
            driver_change_hook(*driver, signal_id, scheduler.now());
        }
        if (changed) {
            publish_aggregate_signal_value_change(
                signal_id, notify_fanout, origin, nullptr,
                event_prepared);
        }
        if (stored_changed) {
            for (const auto process : container_dynamic_fanout.at(object)) {
                queue_next_delta(process, origin);
            }
            if (container_object_change_hook) {
                container_object_change_hook(object, scheduler.now());
            }
        }
        return;
    }
    std::exception_ptr callback_failure;
    const auto invoke_observer = [&callback_failure](auto&& observer) {
        try {
            observer();
        } catch (...) {
            if (!callback_failure) {
                callback_failure = std::current_exception();
            }
        }
    };
    if (stored_changed && stored_signal_change_hook
        && !stored_observer_notified) {
        invoke_observer([&] {
            stored_signal_change_hook(signal_id, scheduler.now());
        });
    }
    if (driver_changed && driver_change_hook && driver) {
        invoke_observer([&] {
            driver_change_hook(*driver, signal_id, scheduler.now());
        });
    }
    if (changed) {
        publish_aggregate_signal_value_change(
            signal_id, notify_fanout, origin, &callback_failure,
            event_prepared);
    }
    if (stored_changed) {
        for (const auto process : container_dynamic_fanout.at(object)) {
            queue_next_delta(process, origin);
        }
        const bool alias_write_batch_active
            = object < container_alias_write_batches.size()
            && !container_alias_write_batches[object].frames.empty();
        if (!defer_object_hook && !alias_write_batch_active
            && container_object_change_hook) {
            invoke_observer([&] {
                container_object_change_hook(object, scheduler.now());
            });
        }
    }
    if (callback_failure) {
        std::rethrow_exception(callback_failure);
    }
}

void Interpreter::Impl::note_aggregate_leaf_current_change(
    const SignalId signal_id)
{
    if (signal_id >= signal_container_element_aliases.size()
        || !signal_container_element_aliases[signal_id]) {
        return;
    }
    const auto object = signal_container_element_aliases[signal_id]->first;
    if (object >= container_aggregate_current_revisions.size()) {
        return;
    }
    if (object < container_aggregate_signal_aliases.size()
        && container_aggregate_signal_aliases[object]) {
        const auto proxy = container_aggregate_signal_aliases[object]->signal;
        auto& batch = aggregate_signal_batches[proxy];
        if (batch.depth != 0U) {
            batch.changed = true;
            auto& revision = container_aggregate_current_revisions[object];
            if (revision == std::numeric_limits<std::uint64_t>::max()) {
                revision = 1U;
                aggregate_signal_current_projection_revisions[proxy] = 0U;
            } else {
                ++revision;
            }
            aggregate_signal_current_projection_revisions[proxy]
                = container_alias_authority_active(object) ? revision : 0U;
            aggregate_signal_last_projection_revisions[proxy] = revision;
            if (container_alias_authority_active(object)) {
                const auto ordinal
                    = signal_container_element_aliases[signal_id]->second;
                const auto& container = get_container_object(object).initial_value;
                const auto count
                    = container_element_signal_aliases[object].size();
                aggregate_signal_current_projection[proxy]->insert_bits(
                    signals[signal_id].initial_value,
                    (count - ordinal - 1U)
                        * container.type.element_width);
            }
            return;
        }
        const auto ordinal
            = signal_container_element_aliases[signal_id]->second;
        if (proxy < aggregate_signal_last_changes.size()) {
            aggregate_signal_last_changes[proxy] = std::pair {
                ordinal, signal_last_values[signal_id]
            };
            aggregate_signal_last_projection_revisions[proxy] = 0U;
            if (proxy < signal_value_revisions.size()) {
                ++signal_value_revisions[proxy];
                note_signal_revision(proxy);
                if (signal_value_revisions[proxy] == 0U) {
                    signal_value_revisions[proxy] = 1U;
                }
            }
        }
    }
    auto& revision = container_aggregate_current_revisions[object];
    if (revision == std::numeric_limits<std::uint64_t>::max()) {
        revision = 1U;
        if (container_aggregate_signal_aliases[object]) {
            const auto proxy
                = container_aggregate_signal_aliases[object]->signal;
            aggregate_signal_current_projection_revisions[proxy] = 0U;
        }
    } else {
        ++revision;
    }
    if (container_aggregate_signal_aliases[object]
        && container_alias_authority_active(object)) {
        const auto proxy = container_aggregate_signal_aliases[object]->signal;
        const auto ordinal
            = signal_container_element_aliases[signal_id]->second;
        const auto& container = get_container_object(object).initial_value;
        const auto count = container_element_signal_aliases[object].size();
        aggregate_signal_current_projection[proxy]->insert_bits(
            signals[signal_id].initial_value,
            (count - ordinal - 1U) * container.type.element_width);
        aggregate_signal_current_projection_revisions[proxy] = revision;
    }
}

void Interpreter::Impl::note_aggregate_leaf_stored_change(
    const SignalId signal_id)
{
    if (signal_id >= signal_container_element_aliases.size()
        || !signal_container_element_aliases[signal_id]) {
        return;
    }
    const auto object = signal_container_element_aliases[signal_id]->first;
    if (object >= container_aggregate_stored_revisions.size()) {
        return;
    }
    auto& revision = container_aggregate_stored_revisions[object];
    if (revision == std::numeric_limits<std::uint64_t>::max()) {
        revision = 1U;
        if (container_aggregate_signal_aliases[object]) {
            const auto proxy
                = container_aggregate_signal_aliases[object]->signal;
            aggregate_signal_stored_projection_revisions[proxy] = 0U;
        }
    } else {
        ++revision;
    }
    if (container_aggregate_signal_aliases[object]
        && container_alias_authority_active(object)) {
        const auto proxy = container_aggregate_signal_aliases[object]->signal;
        const auto ordinal
            = signal_container_element_aliases[signal_id]->second;
        const auto& container = get_container_object(object).initial_value;
        const auto count = container_element_signal_aliases[object].size();
        aggregate_signal_stored_projection[proxy]->insert_bits(
            driven_values[signal_id],
            (count - ordinal - 1U) * container.type.element_width);
        aggregate_signal_stored_projection_revisions[proxy] = revision;
    }
}

const PackedLogic4& Interpreter::Impl::aggregate_signal_current_value(
    const SignalId signal_id)
{
    (void)get_signal(signal_id);
    const auto object
        = *signal_container_aggregate_aliases.at(signal_id);
    auto& projection = *aggregate_signal_current_projection.at(signal_id);
    const auto revision = container_aggregate_current_revisions.at(object);
    if (aggregate_signal_current_projection_revisions[signal_id]
        != revision) {
        const auto& value = get_container_object(object).initial_value;
        const auto& aliases = container_element_signal_aliases.at(object);
        const auto width = value.type.element_width;
        const auto count = value.elements.size();
        for (std::size_t ordinal = 0U; ordinal < count; ++ordinal) {
            const auto leaf = aliases[ordinal]->signal;
            projection.insert_bits(
                get_signal(leaf).initial_value,
                (count - ordinal - 1U) * width);
        }
        aggregate_signal_current_projection_revisions[signal_id]
            = revision;
    }
    return projection;
}

const PackedLogic4& Interpreter::Impl::aggregate_signal_last_value(
    const SignalId signal_id)
{
    const auto& batch = aggregate_signal_batches.at(signal_id);
    if (batch.depth != 0U && batch.previous) {
        return *batch.previous;
    }
    const auto object
        = *signal_container_aggregate_aliases.at(signal_id);
    const auto revision = container_aggregate_current_revisions.at(object);
    auto& projection = signal_last_values.at(signal_id);
    if (aggregate_signal_last_projection_revisions.at(signal_id)
        != revision) {
        projection = aggregate_signal_current_value(signal_id);
        const auto& change = aggregate_signal_last_changes.at(signal_id);
        if (change) {
            const auto& type = get_container_object(object).initial_value.type;
            const auto count = container_element_signal_aliases.at(object).size();
            projection.insert_bits(
                change->second,
                (count - change->first - 1U) * type.element_width);
        }
        aggregate_signal_last_projection_revisions[signal_id] = revision;
    }
    return projection;
}

const PackedLogic4& Interpreter::Impl::logical_signal_value(
    const SignalId signal_id)
{
    if (signal_id < signal_container_aggregate_aliases.size()
        && signal_container_aggregate_aliases[signal_id]) {
        return aggregate_signal_current_value(signal_id);
    }
    return get_signal(signal_id).initial_value;
}

const PackedLogic4& Interpreter::Impl::logical_signal_last_value(
    const SignalId signal_id)
{
    if (signal_id < signal_container_aggregate_aliases.size()
        && signal_container_aggregate_aliases[signal_id]) {
        return aggregate_signal_last_value(signal_id);
    }
    (void)get_signal(signal_id);
    return signal_last_values.at(signal_id);
}

void Interpreter::reserve_process_capacity(const std::size_t capacity)
{
    if (impl_->started || impl_->start_in_progress
        || !impl_->processes.empty()) {
        throw std::logic_error {
            "process capacity must be reserved before registration and start"
        };
    }
    impl_->processes.reserve_initial(capacity);
}

ProcessId Interpreter::add_process(Process process)
{
    if (impl_->start_in_progress) {
        throw std::logic_error {
            "cannot add a SimIR process during startup actions"
        };
    }
    if (impl_->validation_only) {
        throw std::logic_error(
            "cannot add an executable SimIR process to a validation-only interpreter");
    }
    return add_process_impl(process, &process);
}

SubprogramId Interpreter::add_subprogram(Process program)
{
    if (impl_->start_in_progress || impl_->started) {
        throw std::logic_error {
            "cannot add a SimIR subprogram program after start"
        };
    }
    if (impl_->subprograms.size()
        >= std::numeric_limits<SubprogramId>::max()) {
        throw std::length_error("too many SimIR subprogram programs");
    }
    // The program runs under the invoking process's identity: only its
    // code and register layout are its own.
    auto overlay = std::make_unique<ProcessProgramOverlay>();
    overlay->register_count = program.register_count;
    overlay->container_register_count = program.container_register_count;
    overlay->operations = std::move(program.operations);
    overlay->register_value_kinds = std::move(program.register_value_kinds);
    overlay->container_register_types
        = std::move(program.container_register_types);
    overlay->string_register_count = program.string_register_count;
    // Its window registers, and each register file's window index.
    if (!program.windows.empty()) {
        overlay->packed_windows.assign(program.register_count,
            ProcessProgramOverlay::no_window);
        overlay->string_windows.assign(program.string_register_count,
            ProcessProgramOverlay::no_window);
        overlay->container_windows.assign(program.container_register_count,
            ProcessProgramOverlay::no_window);
        for (std::size_t index { }; index < program.windows.size(); ++index) {
            const auto& window = program.windows[index];
            auto& windows = window.kind == SubprogramRegisterKind::packed
                ? overlay->packed_windows
                : window.kind == SubprogramRegisterKind::string
                ? overlay->string_windows
                : overlay->container_windows;
            if (window.reg >= windows.size()
                || windows[window.reg] != ProcessProgramOverlay::no_window) {
                throw std::invalid_argument {
                    "SimIR subprogram window names an invalid register"
                };
            }
            windows[window.reg] = static_cast<std::uint32_t>(index);
        }
        overlay->windows = std::move(program.windows);
    }
    const auto id = static_cast<SubprogramId>(impl_->subprograms.size());
    overlay->subprogram = id;
    // Its sampled reads need the histories a process's would (IEEE
    // 1800-2023 16.9.3: a value change function called from a task).
    impl_->record_sampled_dependencies(overlay->operations);
    impl_->subprograms.push_back(std::move(overlay));
    // Its debug tables stay for the frames it runs (DebugFrameProgram).
    program.operations = { };
    impl_->subprogram_tables.push_back(std::move(program));
    return id;
}

ProcessId Interpreter::validate_process(const Process& process)
{
    if (!impl_->validation_only && !impl_->processes.empty()) {
        throw std::logic_error(
            "cannot add a validation-only SimIR process after executable processes");
    }
    impl_->validation_only = true;
    return add_process_impl(process, nullptr);
}

ProcessId Interpreter::add_process_impl(
    const Process& process,
    Process* const owned_process)
{
    return impl_->add_process_program_impl(
        ProcessProgramView { process }, { }, owned_process, nullptr,
        owned_process != nullptr);
}

const Interpreter::Impl::OperationBodyKinds* Interpreter::Impl::body_kinds(
    const OperationList& operations, OperationBodyKinds& scratch)
{
    if (operations.empty()) {
        return nullptr;
    }
    using SampledRead = OperationBodyKinds::SampledReadSignals;
    const auto sampled = [](const Operation& operation,
                             const std::size_t instruction)
        -> std::optional<SampledRead> {
        const auto* read = operation_get_if<ReadSignal>(&operation);
        if (read == nullptr || read->kind == SignalReadKind::current) {
            return std::nullopt;
        }
        return SampledRead { instruction, read->signal.id(), runtime::simir::optional_signal_id(read->clock), runtime::simir::optional_signal_id(read->gate) };
    };
    const auto transaction_wait = [](const Operation& operation) {
        const auto* wait = operation_get_if<WaitOn>(&operation);
        return wait != nullptr
            && std::ranges::find(wait->edges, EdgeKind::transaction)
                != wait->edges.end();
    };
    const auto [entry, inserted]
        = operation_body_kinds.try_emplace(operations.body_identity());
    auto& shared = entry->second;
    if (inserted) {
        shared.body = operations;
        const auto* const body = operations.data();
        for (std::size_t index = 0U; index < operations.size(); ++index) {
            const auto& operation = body[index];
            ++shared.kind_counts[
                static_kernel_detail::operation_kind_ordinal(operation)];
            if (auto read = sampled(operation, index)) {
                shared.summary.sampled_reads.push_back(*read);
            } else if (transaction_wait(operation)) {
                ++shared.transaction_waits;
            }
        }
        for (std::size_t kind = 0U; kind < shared.kind_counts.size(); ++kind) {
            shared.summary.kinds.set(kind, shared.kind_counts[kind] != 0U);
        }
        shared.summary.sampled_read = !shared.summary.sampled_reads.empty();
        shared.summary.transaction_wait = shared.transaction_waits != 0U;
    }
    if (!operations.has_operation_overrides()) {
        return &shared.summary;
    }
    // The body's counts with each replaced operation exchanged for the
    // instance's override; sampled reads merged in program order.
    auto counts = shared.kind_counts;
    auto waits = shared.transaction_waits;
    const auto* const body = operations.data();
    scratch.sampled_reads.clear();
    auto read = shared.summary.sampled_reads.begin();
    const auto reads_end = shared.summary.sampled_reads.end();
    operations.visit_operation_override_positions(
        [&](const std::size_t position) {
            const auto& replaced = body[position];
            // A pending binding record's position reads as the body's
            // operation (its kind and waits are the body's); only a sampled
            // read's signals are renamed, here, so reading the summary never
            // applies the record (C4 run memory).
            const auto& own_operation = operations.unbound(position);
            const bool renamed = &own_operation == &replaced;
            --counts[static_kernel_detail::operation_kind_ordinal(replaced)];
            ++counts[static_kernel_detail::operation_kind_ordinal(own_operation)];
            waits -= transaction_wait(replaced) ? 1U : 0U;
            waits += transaction_wait(own_operation) ? 1U : 0U;
            for (; read != reads_end && read->instruction < position; ++read) {
                scratch.sampled_reads.push_back(*read);
            }
            if (read != reads_end && read->instruction == position) {
                ++read;
            }
            if (auto own = sampled(own_operation, position)) {
                if (renamed) {
                    own->signal = operations.bound_signal(own->signal);
                    if (own->clock) {
                        own->clock = operations.bound_signal(*own->clock);
                    }
                    if (own->gate) {
                        own->gate = operations.bound_signal(*own->gate);
                    }
                }
                scratch.sampled_reads.push_back(*own);
            }
        });
    scratch.sampled_reads.insert(scratch.sampled_reads.end(), read, reads_end);
    for (std::size_t kind = 0U; kind < counts.size(); ++kind) {
        scratch.kinds.set(kind, counts[kind] != 0U);
    }
    scratch.sampled_read = !scratch.sampled_reads.empty();
    scratch.transaction_wait = waits != 0U;
    return &scratch;
}

void Interpreter::Impl::observe_signal_transaction(const SignalId signal)
{
    if (signal >= signals.size()) {
        throw std::invalid_argument(
            "process transaction observation references invalid signal");
    }
    if (signal_transaction_observed[signal]) {
        return;
    }
    signal_transaction_observed[signal] = true;
    stable_single_writer_processes[signal]
        = std::numeric_limits<ProcessId>::max();
    ++signal_writer_revision;
    if (signal_writer_revision == 0U) {
        throw std::overflow_error {
            "SimIR signal-writer topology revision overflow"
        };
    }
}

void Interpreter::Impl::record_sampled_dependencies(
    const ProcessProgramView& process)
{
    record_sampled_dependencies(process.operations());
}

void Interpreter::Impl::record_sampled_dependencies(
    const OperationList& operations)
{
    const auto record_sampled_dependency = [&](const SignalId signal) {
        if (signal >= signals.size()
            || signal >= sampled_value_dependency_mask.size()) {
            sampled_value_dependencies_unknown = true;
            return;
        }
        sampled_value_dependency_mask[signal] = 1U;
    };
    // A shared body lists its sampled reads once; only the per-instance
    // signal remap is applied here.
    OperationBodyKinds scratch;
    const auto* const kinds = body_kinds(operations, scratch);
    if (kinds == nullptr) {
        return;
    }
    for (const auto& read : kinds->sampled_reads) {
        requires_sampled_values = true;
        record_sampled_dependency(operations.signal(read.signal));
        if (read.clock) {
            record_sampled_dependency(operations.signal(*read.clock));
        }
        if (read.gate) {
            record_sampled_dependency(operations.signal(*read.gate));
        }
    }
}

ProcessId Interpreter::Impl::add_process_program_impl(
    ProcessProgramView process,
    std::shared_ptr<const ProcessProgramTemplate> common_program,
    Process* const owned_process,
    ProcessInstanceProgram* const owned_instance,
    const bool executable,
    const ProcessProgramView* const registration)
{
    if (owned_process != nullptr && owned_instance != nullptr) {
        throw std::logic_error {
            "a SimIR process cannot have two registration owners"
        };
    }
    const auto register_value_kinds
        = process_layout_detail::ProcessLayoutAccess::view(
            process.register_value_kinds());
    const auto container_register_types
        = process_layout_detail::ProcessLayoutAccess::view(
            process.container_register_types());
    if (started && !late_process_registration) {
        throw std::logic_error("cannot add a SimIR process after start");
    }
    const auto id = static_cast<ProcessId>(processes.size());
    if (static_cast<std::size_t>(id) != processes.size()) {
        throw std::length_error("too many SimIR processes");
    }
    if (process.id() != id) {
        throw std::invalid_argument("SimIR process IDs must be dense and ordered");
    }
    const auto& signal_remap = process.operations().signal_remap();
    for (std::size_t index = 0U; index < signal_remap.size(); ++index) {
        const auto [canonical, actual] = signal_remap[index];
        if (actual >= signals.size()
            || (index != 0U
                && signal_remap[index - 1U].first >= canonical)) {
            throw std::invalid_argument {
                "SimIR process signal remap is invalid"
            };
        }
    }
    const auto valid_strength = [](const StrengthRank rank) {
        return static_cast<std::underlying_type_t<StrengthRank>>(rank)
            <= static_cast<std::underlying_type_t<StrengthRank>>(
                StrengthRank::supply);
    };
    if (!valid_strength(process.drive_strength().zero)
        || !valid_strength(process.drive_strength().one)) {
        throw std::invalid_argument { "invalid SimIR process drive strength" };
    }
    // Resolve aggregate-proxy driver regions before transaction observation,
    // writer counts, or driver tables can be mutated. The source Process keeps
    // its original proxy regions for artifacts and analysis.
    const auto outputs = expanded_driver_regions(process);
    // Allocate immutable scalar-source coverage before any observation or
    // writer-topology state changes. A failed preparation leaves registration
    // untouched and can retry the same dense process ID.
    using ScalarDriverRegions
        = std::shared_ptr<const std::vector<Process::DriverRegion>>;
    // Keyed by driver-group index; entries are appended in group order.
    std::vector<std::pair<std::size_t, ScalarDriverRegions>>
        scalar_driver_regions;
    const auto driver_group_end = [&](const std::size_t begin) {
        auto end = begin + 1U;
        while (end < outputs.size()
            && outputs[end].signal == outputs[begin].signal) {
            ++end;
        }
        return end;
    };
    std::size_t group_index = 0U;
    for (std::size_t begin = 0U, end = 0U; begin < outputs.size();
         begin = end, ++group_index) {
        end = driver_group_end(begin);
        const std::span<const Process::DriverRegion> regions {
            outputs.data() + begin, end - begin };
        const auto signal_id = outputs[begin].signal;
        const auto& signal = signals.at(signal_id);
        // A split inout formal (its resolver's driving_mirror): each scalar
        // subelement's driving value comes from the drivers of that
        // subelement only (IEEE 1076-2019 14.7.3.2), whatever the formal's
        // resolution (publish_vhdl_formal_driving_value).
        const auto split_resolver = vhdl_resolvers.find(signal_id);
        const bool split_formal = split_resolver != vhdl_resolvers.end()
            && split_resolver->second.driving_mirror.has_value();
        if (((signal.resolution == ResolutionKind::std_logic
                 && signal.value_kind == ValueKind::logic9)
                || split_formal)
            && !regions.empty()
            && std::ranges::none_of(regions, &Process::DriverRegion::whole)
            && std::ranges::none_of(regions,
                [&](const Process::DriverRegion& region) {
                    return region.offset == 0U
                        && region.width == signal.initial_value.width();
                })) {
            scalar_driver_regions.emplace_back(group_index,
                std::make_shared<std::vector<Process::DriverRegion>>(
                    regions.begin(), regions.end()));
        }
    }
    const bool has_switch_metadata = process.switch_source().has_value()
        || process.switch_target().has_value()
        || process.switch_control().has_value();
    const bool has_switch_region = process.switch_source_offset() != 0
        || process.switch_target_offset() != 0 || process.switch_width() != 0;
    const bool switch_connection = process.switch_bidirectional();
    if ((switch_connection
            && (!process.switch_source() || !process.switch_target()))
        || (has_switch_region && !has_switch_metadata)
        || (has_switch_metadata
            && (!process.switch_source() || !process.switch_target()
                || *process.switch_source() >= signals.size()
                || *process.switch_target() >= signals.size()
                || (process.switch_control()
                    && *process.switch_control() >= signals.size())))) {
        throw std::invalid_argument {
            "SimIR transmission connection has invalid endpoint metadata"
        };
    }
    if (has_switch_metadata) {
        const auto source_width = signals[*process.switch_source()]
                                      .initial_value.width();
        const auto target_width = signals[*process.switch_target()]
                                      .initial_value.width();
        const auto selected_width = process.switch_width();
        const bool invalid_selected_region = selected_width != 0
            && (process.switch_source_offset() > source_width
                || selected_width
                    > source_width - process.switch_source_offset()
                || process.switch_target_offset() > target_width
                || selected_width
                    > target_width - process.switch_target_offset());
        if (invalid_selected_region
            || (selected_width == 0
                && (process.switch_source_offset() != 0
                    || process.switch_target_offset() != 0
                    || (source_width != target_width
                        && source_width != 1 && target_width != 1)))
            || (process.switch_control()
                && signals[*process.switch_control()]
                        .initial_value.width()
                    != 1
                && signals[*process.switch_control()]
                        .initial_value.width()
                    != (selected_width == 0
                            ? std::max(source_width, target_width)
                            : selected_width))) {
            throw std::invalid_argument {
                "SimIR transmission connection has incompatible endpoint widths"
            };
        }
    }
    if (process.final() && process.initialize()) {
        throw std::invalid_argument(
            "a SimIR final process cannot initialize at time zero");
    }
    const bool package_static_initializer
        = process.startup_phase()
            == ProcessStartupPhase::package_static_initializer;
    const bool class_static_initializer
        = process.startup_phase()
            == ProcessStartupPhase::class_static_initializer;
    const bool startup_initializer
        = package_static_initializer || class_static_initializer;
    if (process.startup_phase() != ProcessStartupPhase::ordinary
        && process.startup_phase() != ProcessStartupPhase::after_procedures
        && process.startup_phase()
            != ProcessStartupPhase::declaration_initializer
        && !startup_initializer) {
        throw std::invalid_argument {
            "invalid SimIR process startup phase"
        };
    }
    if ((!startup_initializer && process.startup_order() != 0U)
        || (startup_initializer
            && (!process.initialize() || process.final()
                || process.scheduling_domain()
                    != ProcessSchedulingDomain::systemverilog
                || !process.static_sensitivity().empty()
                || process.operations().empty()
                || (package_static_initializer
                    && process.driver_regions().empty()
                    && process.startup_writable_string_object_ids().empty()
                    && process.startup_writable_container_object_ids().empty())
                || process.observed() || process.reactive()
                || process.postponed() || process.program_owner()
                || process.switch_source() || process.switch_target()
                || process.switch_control()
                || process.switch_bidirectional()))) {
        throw std::invalid_argument {
            "invalid SimIR package static initializer process metadata"
        };
    }
    const auto& string_write_closure
        = process.startup_writable_string_object_ids();
    const auto& container_write_closure
        = process.startup_writable_container_object_ids();
    const auto package_owner_id = process.startup_package_owner_id();
    if (!startup_initializer) {
        if (package_owner_id != 0U
            || !process.startup_writable_package_owner_ids().empty()
            || !string_write_closure.empty()
            || !container_write_closure.empty()) {
            throw std::invalid_argument {
                "ordinary SimIR process carries package startup object permissions"
            };
        }
    } else {
        const auto canonical_ids = [](const auto& values,
                                      const std::size_t limit) {
            std::optional<std::uint32_t> previous;
            for (const auto id : values) {
                if (id >= limit || (previous && id <= *previous)) {
                    return false;
                }
                previous = id;
            }
            return true;
        };
        // A package's initializer writes its own storage; class code also
        // that of the packages its class depends on, which it lists.
        if ((package_static_initializer && package_owner_id == 0U)
            || !canonical_startup_owner_ids(
                process.startup_writable_package_owner_ids())
            || !canonical_ids(string_write_closure, string_objects.size())
            || !canonical_ids(container_write_closure,
                container_objects.size())) {
            throw std::invalid_argument {
                "SimIR package startup object permissions are not canonical"
            };
        }
        std::vector<StringObjectId> operation_string_writes;
        std::vector<ContainerObjectId> operation_container_writes;
        for (const auto& operation : process.operations()) {
            if (const auto* string_write
                = operation_get_if<WriteStringObject>(&operation)) {
                operation_string_writes.push_back(string_write->object);
            } else if (const auto* container_write
                = operation_get_if<WriteContainerObject>(&operation)) {
                if (container_write->nonblocking
                    || container_write->transaction_signal) {
                    throw std::invalid_argument {
                        "SimIR package startup cannot defer a whole-container write"
                    };
                }
                operation_container_writes.push_back(container_write->object.id());
            } else if (const auto* element_write
                = operation_get_if<WriteContainerObjectElement>(
                    &operation)) {
                // At once, as a write of the whole object's new value.
                if (element_write->nonblocking
                    || element_write->transaction_signal) {
                    throw std::invalid_argument {
                        "SimIR package startup cannot defer a container element write"
                    };
                }
                operation_container_writes.push_back(element_write->object);
            }
        }
        const auto canonicalize_ids = [](auto& values) {
            std::ranges::sort(values);
            values.erase(std::unique(values.begin(), values.end()),
                values.end());
        };
        canonicalize_ids(operation_string_writes);
        canonicalize_ids(operation_container_writes);
        if (operation_string_writes != string_write_closure
            || operation_container_writes != container_write_closure) {
            throw std::invalid_argument {
                "SimIR package startup object permissions do not match process writes"
            };
        }
        const auto permitted_owner = [&](const std::uint32_t owner) {
            return startup_owner_writable(package_owner_id,
                process.startup_writable_package_owner_ids(), owner);
        };
        for (const auto object : string_write_closure) {
            if (!permitted_owner(string_objects[object].package_owner_id)) {
                throw std::invalid_argument {
                    "SimIR package startup string permission has a foreign owner"
                };
            }
        }
        for (const auto object : container_write_closure) {
            const auto& target = container_objects[object];
            if (!permitted_owner(target.package_owner_id)
                || target.slice_alias
                || container_has_signal_alias(object)) {
                throw std::invalid_argument {
                    "SimIR package startup container permission is not direct owned storage"
                };
            }
        }
    }
    const auto scheduling_regions = static_cast<unsigned>(process.observed())
        + static_cast<unsigned>(process.reactive())
        + static_cast<unsigned>(process.postponed());
    if (scheduling_regions > 1) {
        throw std::invalid_argument(
            "a SimIR process cannot occupy multiple scheduling regions");
    }
    if (!register_value_kinds.empty()
        && register_value_kinds.size()
            != process.register_count()) {
        throw std::invalid_argument(
            "SimIR register value-kind count does not match register_count");
    }
    const auto register_signal_selection = [&](
        const SignalId signal,
        const std::optional<SignalSelection>& selection) {
        if (selection) {
            this->register_signal_selection(signal, *selection);
        }
    };
    for (std::size_t sensitivity_index = 0;
         sensitivity_index < process.static_sensitivity().size();
         ++sensitivity_index) {
        const auto signal = process.static_sensitivity()[sensitivity_index];
        if (signal.signal >= signals.size()) {
            throw std::invalid_argument("process sensitivity references invalid signal");
        }
        const auto signal_width = signals[signal.signal].initial_value.width();
        if ((signal.width == 0U && signal.offset != 0U)
            || (signal.width != 0U
                && (signal.edge != EdgeKind::any
                    || signals[signal.signal].event_variable
                    || signal.offset >= signal_width
                    || signal.width > signal_width - signal.offset))) {
            throw std::invalid_argument("process sensitivity has an invalid range");
        }
        if (signal.edge != EdgeKind::any
            && signal.edge != EdgeKind::transaction
            && signal_width == 0U) {
            throw std::invalid_argument(
                "edge sensitivity requires a non-empty signal");
        }
        if (signal.edge == EdgeKind::transaction) {
            observe_signal_transaction(signal.signal);
        }
    }
    // Instances of one body share a kinds summary; a body without the
    // operations below skips each per-instruction scan.
    OperationBodyKinds process_scratch;
    OperationBodyKinds registration_scratch;
    const auto* const kinds = body_kinds(process.operations(), process_scratch);
    const auto has_kind = [&]<typename... Kinds>() {
        return kinds == nullptr
            || (kinds->kinds.test(static_kernel_detail::operation_kind_of<Kinds>)
                || ...);
    };
    // The operations whose registrations the process carries (see
    // add_process_program_impl's `registration`).
    const auto& registered = registration != nullptr ? *registration : process;
    const auto* const registered_kinds = registration != nullptr
        ? body_kinds(registered.operations(), registration_scratch) : kinds;
    const auto has_registered_kind = [&]<typename... Kinds>() {
        return registered_kinds == nullptr
            || (registered_kinds->kinds.test(
                    static_kernel_detail::operation_kind_of<Kinds>)
                || ...);
    };
    const bool scan_registration = registered_kinds == nullptr
        || registered_kinds->transaction_wait
        || has_registered_kind.template operator()<MailboxCreate, MailboxPut, MailboxGet,
            MailboxNum, DynamicEvent, SignalActive, SignalLastActive,
            SignalEvent, SignalLastValue, SignalLastEvent, SignalDriving,
            SignalDrivingValue, VitalTimingCheck, InvokeSubprogram>();
    // The selected signal queries of the programs the process invokes run
    // under its identity: registered here for the signals each invocation
    // binds (a contextual program's slot, REPLAN R3), once per program and
    // binding (which also ends a recursive call chain).
    std::set<std::pair<SubprogramId, std::vector<SignalId>>> invoked_registrations;
    const auto register_invoked = [&](const auto& self,
                                      const InvokeSubprogram& invoke,
                                      const std::span<const SignalId> caller,
                                      const bool from_process) -> void {
        if (invoke.callee >= subprograms.size()) {
            throw std::invalid_argument(
                "SimIR invoked subprogram program is not in the design");
        }
        const auto resolve_in = [](const std::span<const SignalId> binding,
                                   const SignalRef ref) -> SignalId {
            if (!ref.is_slot()) {
                return ref.id();
            }
            if (ref.slot_index().index >= binding.size()) {
                throw std::invalid_argument(
                    "SimIR signal slot without a binding in a subprogram program");
            }
            return binding[ref.slot_index().index];
        };
        std::vector<SignalId> binding;
        binding.reserve(invoke.signals.size());
        for (const auto ref : invoke.signals) {
            binding.push_back(from_process
                    ? registered.operations().signal(ref.id())
                    : resolve_in(caller, ref));
        }
        if (!invoked_registrations.emplace(invoke.callee, binding).second) {
            return;
        }
        const auto resolve = [&](const SignalRef ref) {
            return resolve_in(binding, ref);
        };
        for (const auto& operation : subprograms[invoke.callee]->operations) {
            if (const auto* event = operation_get_if<SignalEvent>(&operation)) {
                register_signal_selection(resolve(event->signal), event->selection);
            } else if (const auto* active
                = operation_get_if<SignalActive>(&operation)) {
                observe_signal_transaction(resolve(active->signal));
                register_signal_selection(resolve(active->signal),
                    active->selection);
            } else if (const auto* last_active
                = operation_get_if<SignalLastActive>(&operation)) {
                observe_signal_transaction(resolve(last_active->signal));
                register_signal_selection(resolve(last_active->signal),
                    last_active->selection);
            } else if (const auto* last_value
                = operation_get_if<SignalLastValue>(&operation)) {
                register_signal_selection(resolve(last_value->signal),
                    last_value->selection);
            } else if (const auto* last_event
                = operation_get_if<SignalLastEvent>(&operation)) {
                register_signal_selection(resolve(last_event->signal),
                    last_event->selection);
            } else if (const auto* driving
                = operation_get_if<SignalDriving>(&operation)) {
                register_signal_selection(resolve(driving->signal),
                    driving->selection);
            } else if (const auto* driving_value
                = operation_get_if<SignalDrivingValue>(&operation)) {
                register_signal_selection(resolve(driving_value->signal),
                    driving_value->selection);
            } else if (const auto* nested
                = operation_get_if<InvokeSubprogram>(&operation)) {
                self(self, *nested, binding, false);
            } else if (const auto* wait = operation_get_if<WaitOn>(&operation)) {
                for (std::size_t index = 0; index < wait->edges.size(); ++index) {
                    if (wait->edges[index] == EdgeKind::transaction) {
                        observe_signal_transaction(
                            resolve(wait->signals.at(index)));
                    }
                }
            }
        }
    };
    // Resolve only the signal operands here. Expanding a WaitOn copies its
    // edge vectors during registration, while OperationList::signal is
    // allocation-free and preserves per-instance signal identities.
    for (std::size_t instruction = 0U;
         scan_registration && instruction < registered.operations().size();
         ++instruction) {
        const auto& operation = registered.operations()[instruction];
        const auto valid_mailbox_kind = [](const MailboxElementKind kind) {
            return kind == MailboxElementKind::packed
                || kind == MailboxElementKind::string
                || kind == MailboxElementKind::container;
        };
        const auto valid_mailbox_shape = [&](
            const MailboxElementKind kind,
            const std::uint32_t width) {
            return valid_mailbox_kind(kind)
                && (kind == MailboxElementKind::packed
                    ? width != 0U
                    : width == 0U);
        };
        if (const auto* create = operation_get_if<MailboxCreate>(&operation)) {
            if ((!valid_mailbox_shape(
                     create->element_kind, create->element_width)
                    && !(create->element_kind == MailboxElementKind::dynamic
                        && create->element_width == 0U))
                || create->destination >= registered.register_count()
                || create->capacity >= registered.register_count()) {
                throw std::invalid_argument {
                    "SimIR MailboxCreate has invalid typed registers or shape"
                };
            }
        } else if (const auto* put = operation_get_if<MailboxPut>(&operation)) {
            if (!valid_mailbox_shape(put->element_kind, put->element_width)
                || put->receiver >= registered.register_count()
                || (put->result
                    && *put->result >= registered.register_count())
                || (put->element_kind == MailboxElementKind::packed
                    ? put->source >= registered.register_count()
                    : put->element_kind == MailboxElementKind::container
                    ? put->container_source
                        >= registered.container_register_count()
                    : put->string_source >= registered.string_register_count())) {
                throw std::invalid_argument {
                    "SimIR MailboxPut has invalid typed registers or shape"
                };
            }
        } else if (const auto* get = operation_get_if<MailboxGet>(&operation)) {
            if (!valid_mailbox_shape(get->element_kind, get->element_width)
                || get->receiver >= registered.register_count()
                || (get->result
                    && *get->result >= registered.register_count())
                || (get->element_kind == MailboxElementKind::packed
                    ? get->destination >= registered.register_count()
                    : get->element_kind == MailboxElementKind::container
                    ? get->container_destination
                        >= registered.container_register_count()
                    : get->string_destination
                        >= registered.string_register_count())) {
                throw std::invalid_argument {
                    "SimIR MailboxGet has invalid typed registers or shape"
                };
            }
        } else if (const auto* num = operation_get_if<MailboxNum>(&operation)) {
            if (num->receiver >= registered.register_count()
                || num->destination >= registered.register_count()) {
                throw std::invalid_argument {
                    "SimIR MailboxNum has an invalid register ID"
                };
            }
        } else if (const auto* event = operation_get_if<DynamicEvent>(&operation)) {
            if (event->receiver >= registered.register_count()
                || event->destination >= registered.register_count()) {
                throw std::invalid_argument {
                    "SimIR DynamicEvent has an invalid register ID"
                };
            }
        }
        if (const auto* active = operation_get_if<SignalActive>(&operation)) {
            const auto signal = registered.operations().signal(active->signal.id());
            observe_signal_transaction(signal);
            register_signal_selection(signal, active->selection);
        } else if (const auto* last_active
                   = operation_get_if<SignalLastActive>(&operation)) {
            const auto signal
                = registered.operations().signal(last_active->signal.id());
            observe_signal_transaction(signal);
            register_signal_selection(signal, last_active->selection);
        } else if (const auto* event
                   = operation_get_if<SignalEvent>(&operation)) {
            register_signal_selection(
                registered.operations().signal(event->signal.id()),
                event->selection);
        } else if (const auto* last_value
                   = operation_get_if<SignalLastValue>(&operation)) {
            register_signal_selection(
                registered.operations().signal(last_value->signal.id()),
                last_value->selection);
        } else if (const auto* last_event
                   = operation_get_if<SignalLastEvent>(&operation)) {
            register_signal_selection(
                registered.operations().signal(last_event->signal.id()),
                last_event->selection);
        } else if (const auto* driving
                   = operation_get_if<SignalDriving>(&operation)) {
            register_signal_selection(
                registered.operations().signal(driving->signal.id()),
                driving->selection);
        } else if (const auto* driving_value
                   = operation_get_if<SignalDrivingValue>(&operation)) {
            register_signal_selection(
                registered.operations().signal(driving_value->signal.id()),
                driving_value->selection);
        } else if (const auto* vital
                   = operation_get_if<VitalTimingCheck>(&operation)) {
            // The elements whose events a VITAL timing check reads.
            register_signal_selection(vital->test_signal.id(), vital->test_selection);
            if (vital->reference_signal) {
                register_signal_selection(
                    vital->reference_signal->id(), vital->reference_selection);
            }
            if (vital->trigger_signal) {
                register_signal_selection(
                    vital->trigger_signal->id(), vital->trigger_selection);
            }
        }
        if (const auto* invoke = operation_get_if<InvokeSubprogram>(&operation)) {
            register_invoked(register_invoked, *invoke, { }, true);
            continue;
        }
        const auto* wait = operation_get_if<WaitOn>(&operation);
        if (wait == nullptr) {
            continue;
        }
        for (std::size_t index = 0; index < wait->edges.size(); ++index) {
            if (wait->edges[index] == EdgeKind::transaction) {
                observe_signal_transaction(registered.operations().signal(
                    wait->signals.at(index).id()));
            }
        }
    }
    // Debug-local and container-register metadata come from the shared
    // template, so one validation covers every instance of it.
    const bool template_validated = common_program
        && validated_program_templates.contains(common_program);
    if (!template_validated) {
        std::set<std::string> local_names;
        for (const auto& local : process.debug_locals()) {
            if (local.name.empty()
                || local.register_id >= process.register_count()) {
                throw std::invalid_argument { "invalid SimIR debug-local metadata" };
            }
            if (local.systemverilog_scalar != SystemVerilogScalarKind::None) {
                const auto expected_width = local.systemverilog_scalar
                        == SystemVerilogScalarKind::ShortReal
                    ? 32U
                    : local.systemverilog_scalar == SystemVerilogScalarKind::Real
                        || local.systemverilog_scalar
                            == SystemVerilogScalarKind::Realtime
                        || local.systemverilog_scalar
                            == SystemVerilogScalarKind::Time
                        || local.systemverilog_scalar
                            == SystemVerilogScalarKind::Chandle
                    ? 64U
                    : 0U;
                if (local.width != expected_width
                    || local.value_kind != ValueKind::logic4) {
                    throw std::invalid_argument {
                        "invalid SimIR scalar debug-local metadata"
                    };
                }
            }
            if (!local_names.insert(local.name).second) {
                throw std::invalid_argument {
                    "duplicate SimIR debug-local name '" + local.name + "'"
                };
            }
        }
        for (const auto& slot : process.call_results()) {
            const auto count = slot.storage == DebugLocalStorage::string
                ? process.string_register_count()
                : slot.storage == DebugLocalStorage::container
                ? process.container_register_count()
                : process.register_count();
            if (slot.name.empty() || slot.register_id >= count) {
                throw std::invalid_argument {
                    "invalid SimIR call-result metadata"
                };
            }
        }
        for (const auto& slot : process.frame_locals()) {
            if (slot.name.empty() || slot.register_id >= process.register_count()) {
                throw std::invalid_argument {
                    "invalid SimIR frame-local metadata"
                };
            }
        }
        for (const auto& binding : process.call_frames().locals) {
            const auto count = binding.frame_table
                ? process.frame_locals().size()
                : binding.storage == FrameLocalStorage::string
                ? process.debug_string_locals().size()
                : binding.storage == FrameLocalStorage::container
                ? process.debug_container_locals().size()
                : process.debug_locals().size();
            if (binding.index >= count) {
                throw std::invalid_argument {
                    "invalid SimIR call-frame metadata"
                };
            }
        }
        std::set<std::string> string_local_names;
        for (const auto& local : process.debug_string_locals()) {
            if (local.name.empty()
                || local.register_id >= process.string_register_count()) {
                throw std::invalid_argument {
                    "invalid SimIR string debug-local metadata"
                };
            }
            if (!string_local_names.insert(local.name).second
                || local_names.contains(local.name)) {
                throw std::invalid_argument {
                    "duplicate SimIR debug-local name '" + local.name + "'"
                };
            }
        }
        if (container_register_types.size()
            != process.container_register_count()) {
            throw std::invalid_argument {
                "SimIR container register type count does not match register count"
            };
        }
        std::set<std::string> container_local_names;
        for (const auto& local : process.debug_container_locals()) {
            if (local.name.empty()
                || local.register_id >= process.container_register_count()
                || local.type != container_register_types.at(local.register_id)) {
                throw std::invalid_argument {
                    "invalid SimIR container debug-local metadata"
                };
            }
            if (!container_local_names.insert(local.name).second
                || local_names.contains(local.name)
                || string_local_names.contains(local.name)) {
                throw std::invalid_argument {
                    "duplicate SimIR debug-local name '" + local.name + "'"
                };
            }
        }
        if (common_program) {
            validated_program_templates.insert(common_program);
        }
    }
    if (!common_program) {
        common_program = process_program_templates.intern(process);
    }
    // A delayed continuous assignment or gate drives X until its first
    // delayed value matures (see register_driver).
    bool delayed_writer = false;
    if (registered_kinds != nullptr) {
        delayed_writer = has_registered_kind.template
            operator()<WriteInertial, WriteInertialSlice, WriteNetDelay>();
    }
    // A slotted WriteDelayed (a gate in a run with a foreign library) is
    // such a writer; the kind alone cannot tell it from a dynamic delay.
    if (!delayed_writer
        && (registered_kinds == nullptr
            || has_registered_kind.template operator()<WriteDelayed>())) {
        for (std::size_t instruction = 0;
             instruction < registered.operations().size() && !delayed_writer;
             ++instruction) {
            const auto& operation = registered.operations()[instruction];
            const auto* delayed = operation_get_if<WriteDelayed>(&operation);
            delayed_writer = operation_holds<WriteInertial>(operation)
                || operation_holds<WriteInertialSlice>(operation)
                || operation_holds<WriteNetDelay>(operation)
                || (delayed != nullptr && delayed->slotted);
        }
    }
    std::size_t scalar_cursor = 0U;
    group_index = 0U;
    for (std::size_t begin = 0U, end = 0U; begin < outputs.size();
         begin = end, ++group_index) {
        end = driver_group_end(begin);
        const auto signal = outputs[begin].signal;
        const std::span<const Process::DriverRegion> regions {
            outputs.data() + begin, end - begin };
        // A dormant region (a foreign architecture's placeholder driver,
        // IEEE 1076-2019 20.4.2) is no source of the signal until a program
        // creates the driver; add_host_driver registers it then.
        if (std::ranges::all_of(regions, &Process::DriverRegion::dormant)) {
            dormant_driver_regions.emplace(id, signal);
            continue;
        }
        if (!switch_connection && !startup_initializer) {
            auto& writer_count = signal_writer_counts[signal];
            if (writer_count != std::numeric_limits<std::uint32_t>::max()) {
                ++writer_count;
            }
            stable_single_writer_processes[signal]
                = writer_count == 1U
                    && !signal_transaction_observed[signal]
                    && !has_container_signal_alias(signal)
                ? id
                : std::numeric_limits<ProcessId>::max();
            ++signal_writer_revision;
            if (signal_writer_revision == 0U) {
                throw std::overflow_error {
                    "SimIR signal-writer topology revision overflow"
                };
            }
            const bool has_scalar_regions
                = scalar_cursor < scalar_driver_regions.size()
                && scalar_driver_regions[scalar_cursor].first == group_index;
            register_driver(id, signal, regions, process.drive_strength(),
                has_scalar_regions
                    ? scalar_driver_regions[scalar_cursor++].second
                    : ScalarDriverRegions { },
                delayed_writer,
                // A VHDL process: the generic domain also holds fsim's own
                // processes, which carry no language standard.
                process.scheduling_domain() == ProcessSchedulingDomain::generic
                    && !process.language_standard().empty());
        }
    }

    if (next_process_generation == 0) {
        throw std::overflow_error { "SimIR process generation overflow" };
    }
    const auto process_generation = next_process_generation++;
    if (process.program_owner()) {
        program_owners.insert(*process.program_owner());
    }
    if (kinds == nullptr || kinds->sampled_read) {
        record_sampled_dependencies(process);
    }
    if (has_switch_metadata && !switch_connection) {
        if (switch_source_readers.size() < signals.size()) {
            switch_source_readers.resize(signals.size());
        }
        switch_source_readers[*process.switch_source()].push_back(id);
    }
    if (switch_connection) {
        switch_endpoint_adjacency.resize(signals.size());
        switch_control_adjacency.resize(signals.size());
        const auto connection_index = switch_connections.size();
        switch_connections.push_back(Impl::SwitchConnection {
            .source = *process.switch_source(),
            .target = *process.switch_target(),
            .control = process.switch_control(),
            .source_offset = process.switch_source_offset(),
            .target_offset = process.switch_target_offset(),
            .width = process.switch_width(),
            .active_high = process.switch_active_high(),
            .resistive = process.switch_resistive()
        });
        switch_endpoint_adjacency[*process.switch_source()]
            .push_back(connection_index);
        if (*process.switch_target() != *process.switch_source()) {
            switch_endpoint_adjacency[*process.switch_target()]
                .push_back(connection_index);
        }
        if (process.switch_control()) {
            switch_control_adjacency[*process.switch_control()]
                .push_back(connection_index);
        }
        invalidate_switch_components();
        has_bidirectional_switches = true;
    }
    const bool initialize = process.initialize();
    const bool observed = process.observed();
    const bool reactive = process.reactive();
    const bool postponed = process.postponed();
    // The program is installed straight into a bare storage record; a full
    // ProcessColdState would only be constructed to be moved from.
    ProcessProgramStorage program_storage;
    program_storage.program_template = std::move(common_program);
    if (owned_instance != nullptr) {
        program_storage.instance_program
            = std::move(*owned_instance);
    } else {
        program_storage.instance_program = ProcessInstanceProgram {
            owned_process != nullptr
                ? std::move(*owned_process)
                : process.materialize()
        };
    }
    const ProcessProgramView program {
        *program_storage.program_template,
        program_storage.instance_program
    };
    std::optional<Impl::ConstantDriverStartupEntry> compact_shape;
    if (executable
        && !startup_initializer_phase(program.startup_phase())) {
        compact_shape
            = recognize_constant_driver_startup(id, program);
    }
    if (compact_shape
        && program.scheduling_domain()
            == ProcessSchedulingDomain::systemverilog
        && compact_shape->update_domain
            == SignalUpdateDomain::systemverilog_active
        && !compact_shape->projected) {
        const auto& operations = program.operations();
        const bool copied_constant = program.register_count() == 2U;
        const auto has_statement
            = operations.size() == (copied_constant ? 6U : 5U);
        const auto entry_operation = operations.expanded(0U);
        const auto entry_point = operation_get_if<DebugPoint>(
            &entry_operation);
        const auto statement_index = has_statement ? 1U : 0U;
        const auto statement_operation = has_statement
            ? std::optional<Operation> {
                  operations.expanded(statement_index)
              }
            : std::nullopt;
        const auto load_operation = operations.expanded(
            1U + statement_index);
        const auto* const load
            = operation_get_if<LoadConstant>(&load_operation);
        if (entry_point == nullptr || load == nullptr) {
            throw std::logic_error {
                "recognized startup write lost its entry or constant"
            };
        }

        auto bank = std::make_unique<ProcessStartupWriteBank>();
        bank->value = load->value;
        bank->entry_point = *entry_point;
        if (statement_operation) {
            const auto* const point
                = operation_get_if<DebugPoint>(&*statement_operation);
            if (point == nullptr) {
                throw std::logic_error {
                    "recognized startup write lost its statement point"
                };
            }
            bank->statement_point = *point;
        }
        if (copied_constant) {
            const auto copy_operation
                = operations.expanded(2U + statement_index);
            const auto* const copy
                = operation_get_if<CopyRegister>(&copy_operation);
            if (copy == nullptr) {
                throw std::logic_error {
                    "recognized startup write lost its constant copy"
                };
            }
            bank->constant_copy = *copy;
        }
        bank->signal = compact_shape->signal;
        bank->offset = compact_shape->offset;
        bank->slice = compact_shape->slice;
        bank->update_domain = compact_shape->update_domain;
        bank->operation_count = operations.size();
        const auto body_identity = operations.body_identity();
        auto body_cache = startup_write_body_caches.find(body_identity);
        if (body_cache == startup_write_body_caches.end()) {
            auto cache = std::make_shared<ProcessStartupWriteBodyCache>(
                operations);
            body_cache = startup_write_body_caches.emplace(
                body_identity, std::move(cache)).first;
        }
        bank->body_cache = body_cache->second;
        compact_shape->startup_write_bank = std::move(bank);
        program_storage.instance_program.operations
            = OperationList { };
    }
    const auto execution_phase = process_execution_phase(
        observed, reactive, postponed);
    if (compact_shape) {
        auto compact = std::move(*compact_shape);
        compact.generation = process_generation;
        compact.execution_phase = execution_phase;
        compact.status = initialize
            ? ProcessStatus::running
            : ProcessStatus::waiting;
        compact.static_trigger_mask = initialize
            ? Process::full_static_trigger_mask
            : 0U;
        compact.waiting_on_static = !initialize;
        if (compact.startup_write_bank != nullptr) {
            // The bank describes the operations: the template and the
            // instance's other fields wait in it until a caller needs the
            // program (Q-C4-7c).
            compact.startup_write_bank->program_template
                = std::move(program_storage.program_template);
            compact.startup_write_bank->instance = take_instance_head(
                std::move(program_storage.instance_program));
        } else {
            compact.program_storage = std::make_unique<ProcessProgramStorage>(
                std::move(program_storage));
        }
        processes.push_compact(std::move(compact));
        processes.random_state(id) = static_process_random_state(id);
    } else if (admitting_kernel_member && !initialize && !late_process_registration) {
        // A dormant static-kernel member: its record is made on first use
        // (ProcessTable::promote; Q-C4-7 s1).
        Impl::ProcessTable::KernelMemberEntry member;
        member.generation = process_generation;
        member.execution_phase = execution_phase;
        member.program_storage = std::make_unique<ProcessProgramStorage>(
            std::move(program_storage));
        processes.push_compact_member(id, std::move(member));
        processes.random_state(id) = static_process_random_state(id);
    } else {
        Impl::ProcessState state;
        state.generation = process_generation;
        state.id = id;
        state.has_callable_frame_push = kinds != nullptr
            ? has_kind.template operator()<CallableFramePush>()
            : std::ranges::any_of(std::as_const(program.operations()),
                  [](const Operation& operation) {
                      return operation_holds<CallableFramePush>(operation);
                  });
        state.cold().design_process = id;
        state.execution_phase = execution_phase;
        state.static_trigger_mask = initialize
            ? Process::full_static_trigger_mask
            : 0U;
        state.waiting_on_static = !initialize;
        state.status = initialize
            ? ProcessStatus::running
            : ProcessStatus::waiting;
        state.cold().local_program_storage
            = std::move(program_storage);
        processes.push_back(std::move(state));
        processes.random_state(id) = static_process_random_state(id);
    }
    static_fanout_dirty = true;
    // A member of the running static kernel is woken by the kernel: it has
    // no sensitivity cohort and is marked as install_static_kernel marks one.
    const bool kernel_owned = late_process_registration
        && late_process_kernel_member;
    if (kernel_owned) {
        if (fusion_dormant_process.size() <= id) {
            fusion_dormant_process.resize(
                static_cast<std::size_t>(id) + 1U, 0U);
        }
        fusion_dormant_process[id] = 1U;
        if (!processes.program_view(id).static_sensitivity().empty()) {
            if (static_kernel_event_driven_process.size() <= id) {
                static_kernel_event_driven_process.resize(
                    static_cast<std::size_t>(id) + 1U, 0U);
            }
            static_kernel_event_driven_process[id] = 1U;
        }
    }
    if (executable && !kernel_owned
        && !processes.program_view(id).static_sensitivity().empty()) {
        register_static_sensitivity_cohort(id);
    }
    return id;
}

void Interpreter::Impl::push_process_late(
    Process process, const bool kernel_member)
{
    if (!started || start_in_progress || validation_only) {
        throw std::logic_error {
            "a late SimIR process needs a started simulation"
        };
    }
    struct LateRegistrationGuard {
        Impl& impl;
        ~LateRegistrationGuard()
        {
            impl.late_process_registration = false;
            impl.late_process_kernel_member = false;
        }
    };
    // The copy starts at the net's value, so the process waits for the
    // net's next change instead of running once at start.
    process.initialize = false;
    late_process_registration = true;
    late_process_kernel_member = kernel_member;
    const LateRegistrationGuard guard { *this };
    (void)add_process_program_impl(
        ProcessProgramView { process }, { }, &process, nullptr, true);
    rebuild_static_fanout();
}

void Interpreter::Impl::rewrite_process_reads_late(const ProcessId id,
    Process rewritten, const SignalId net, const SignalId copy)
{
    if (!started || start_in_progress || id >= processes.size()
        || net >= signals.size() || copy >= signals.size()
        || processes.has_executor(id)
        || processes.is_compact_constant(id)) {
        throw std::logic_error {
            "a SimIR process cannot be rewritten in this state"
        };
    }
    constexpr auto no_cohort = std::numeric_limits<std::size_t>::max();
    auto& state = processes.promote_state(id);
    auto& cold = state.cold();
    // The static sensitivity leaves its cohort; the rewritten program's
    // joins one below. A suspended static wait keeps its trigger bits: the
    // sensitivity entries stay at their positions.
    if (id < static_sensitivity_cohort_by_process.size()
        && static_sensitivity_cohort_by_process[id] != no_cohort) {
        std::erase(
            static_sensitivity_cohorts[static_sensitivity_cohort_by_process[id]]
                .members,
            id);
        static_sensitivity_cohort_by_process[id] = no_cohort;
    }
    // A suspended event control on the net moves to the copy with the
    // triggers it has seen.
    std::vector<Sensitivity> dynamic_sensitivity;
    std::vector<bool> dynamic_triggered;
    bool dynamic_wait_all { };
    bool moves_dynamic_wait { };
    if (const auto* const wait = cold.dynamic_wait_state_if_present();
        wait != nullptr && state.waiting_on_signal
        && std::ranges::any_of(wait->dynamic_sensitivity,
            [&](const Sensitivity& sensitivity) {
                return sensitivity.signal == net;
            })) {
        moves_dynamic_wait = true;
        dynamic_sensitivity = wait->dynamic_sensitivity;
        dynamic_triggered = wait->dynamic_triggered;
        dynamic_wait_all = wait->dynamic_wait_all;
        remove_dynamic_wait_nonempty(state);
    }
    // The shared template holds the layout; the instance holds the reads.
    auto common = process_program_templates.intern(rewritten);
    cold.program_storage().public_program_facade.reset();
    cold.set_program(std::move(rewritten), std::move(common));
    cold.hosted_tier = nullptr;
    cold.hosted_tier_list = nullptr;
    cold.hosted_tier_body = nullptr;
    cold.hosted_tier_size = 0U;
    if (moves_dynamic_wait) {
        for (auto& sensitivity : dynamic_sensitivity) {
            if (sensitivity.signal == net) {
                sensitivity.signal = copy;
            }
        }
        auto& wait = cold.ensure_dynamic_wait_state();
        wait.dynamic_sensitivity = std::move(dynamic_sensitivity);
        wait.dynamic_triggered = std::move(dynamic_triggered);
        wait.dynamic_wait_all = dynamic_wait_all;
        state.waiting_on_signal = true;
        register_dynamic_wait_fanout(state);
    }
    register_static_sensitivity_cohort(id);
    static_fanout_dirty = true;
    rebuild_static_fanout();
}

std::uint32_t Interpreter::add_module_path(ModulePath path)
{
    if (impl_->started) {
        throw std::logic_error("cannot add a SimIR module path after start");
    }
    const auto id = static_cast<std::uint32_t>(impl_->module_paths.size());
    if (static_cast<std::size_t>(id) != impl_->module_paths.size()) {
        throw std::length_error("too many SimIR module paths");
    }
    if (path.id != id) {
        throw std::invalid_argument(
            "SimIR module-path IDs must be dense and ordered");
    }
    if (path.identity.empty()
        || std::ranges::any_of(
            impl_->module_paths,
            [&](const ModulePath& candidate) {
                return candidate.identity == path.identity;
            })
        || std::ranges::any_of(
            impl_->module_timing_checks,
            [&](const ModuleTimingCheck& candidate) {
                return candidate.identity == path.identity;
            })) {
        throw std::invalid_argument(
            "SimIR module-path identities must be nonempty and unique");
    }
    const auto valid_terminal = [&](const ModulePathTerminal& terminal) {
        if (terminal.signal >= impl_->signals.size() || terminal.width == 0) {
            return false;
        }
        const auto width = impl_->signals[terminal.signal].initial_value.width();
        return terminal.offset <= width
            && terminal.width <= width - terminal.offset;
    };
    if (path.sources.empty() || path.destinations.empty()
        || !std::ranges::all_of(path.sources, valid_terminal)
        || !std::ranges::all_of(path.destinations, valid_terminal)) {
        throw std::invalid_argument("invalid SimIR module-path terminals");
    }
    const bool valid_delay_count = path.delays.size() == 1
        || path.delays.size() == 2 || path.delays.size() == 3
        || path.delays.size() == 6 || path.delays.size() == 12;
    if (!valid_delay_count) {
        throw std::invalid_argument("invalid SimIR module-path delay count");
    }
    const auto valid_optional_delay_table = [](const auto& values) {
        return values.empty() || values.size() == 1U || values.size() == 2U
            || values.size() == 3U || values.size() == 6U
            || values.size() == 12U;
    };
    if (!valid_optional_delay_table(path.pulse_reject_delays)
        || !valid_optional_delay_table(path.pulse_error_delays)
        || !valid_optional_delay_table(path.retain_delays)
        || path.pulse_reject_delays.empty()
            != path.pulse_error_delays.empty()
        || path.pulse_reject_delays.size()
            != path.pulse_error_delays.size()
        || (!path.pulse_reject_delays.empty()
            && !std::ranges::equal(path.pulse_reject_delays,
                path.pulse_error_delays,
                [](const auto reject, const auto error) {
                    return reject <= error;
                }))) {
        throw std::invalid_argument("invalid SimIR module-path pulse tables");
    }
    if (!path.full
        && (path.sources.size() != path.destinations.size()
            || !std::ranges::equal(
                path.sources, path.destinations,
                [](const auto& source, const auto& destination) {
                    return source.width == destination.width;
                }))) {
        throw std::invalid_argument(
            "parallel SimIR module-path terminal widths do not match");
    }
    if (!std::ranges::all_of(
            path.drivers,
            [&](const ProcessId driver) {
                return driver < impl_->processes.size();
            })
        || !std::ranges::is_sorted(path.drivers)
        || std::ranges::adjacent_find(path.drivers)
            != path.drivers.end()) {
        throw std::invalid_argument("invalid SimIR module-path driver set");
    }
    if (path.source_edge > ModulePathEdge::edge
        || path.polarity > ModulePathPolarity::negative
        || path.pulse_style > ModulePathPulseStyle::ondetect
        || path.selection_group > path.id || (path.conditional && path.ifnone)
        || path.conditional == path.condition.empty()
        || path.pulse_reject_limit.has_value()
            != path.pulse_error_limit.has_value()
        || (path.pulse_reject_limit
            && *path.pulse_reject_limit > *path.pulse_error_limit)) {
        throw std::invalid_argument("invalid SimIR module-path enumeration");
    }
    validate_module_path_expression(path.condition, impl_->signals);
    validate_module_path_expression(path.data_source, impl_->signals);
    // The drivers of a path-delayed net start X on its unknown bits (see
    // add_signal).
    for (const auto driver : path.drivers) {
        for (const auto& destination : path.destinations) {
            const auto delayed
                = impl_->delayed_net_initial_values.find(destination.signal);
            if (delayed == impl_->delayed_net_initial_values.end()) {
                continue;
            }
            auto* record
                = impl_->driver_values.at(destination.signal).find(driver);
            if (record == nullptr) {
                continue;
            }
            for (auto bit = static_cast<std::size_t>(destination.offset);
                bit < static_cast<std::size_t>(destination.offset)
                        + destination.width
                && bit < record->value.width();
                ++bit) {
                if (delayed->second.get(bit) == Logic4::x) {
                    record->value.set(bit, Logic4::x);
                }
            }
            const auto resolved
                = impl_->resolved_driver_value(destination.signal);
            impl_->driven_values[destination.signal] = resolved;
            impl_->signals[destination.signal].initial_value = resolved;
        }
    }
    impl_->module_paths.push_back(std::move(path));
    return id;
}

std::uint32_t Interpreter::add_module_timing_check(
    ModuleTimingCheck check)
{
    if (impl_->started) {
        throw std::logic_error {
            "cannot add a SimIR module timing check after start"
        };
    }
    const auto id = static_cast<std::uint32_t>(
        impl_->module_timing_checks.size());
    if (static_cast<std::size_t>(id)
        != impl_->module_timing_checks.size()) {
        throw std::length_error { "too many SimIR module timing checks" };
    }
    const auto valid_event = [&](const ModuleTimingEvent& event) {
        return event.terminal.signal < impl_->signals.size()
            && event.terminal.width == 1
            && event.terminal.offset
            < impl_->signals[event.terminal.signal].initial_value.width()
            && event.edge <= ModulePathEdge::edge;
    };
    const bool identity_valid = !check.identity.empty()
        && std::ranges::none_of(
            impl_->module_timing_checks,
            [&](const ModuleTimingCheck& candidate) {
                return candidate.identity == check.identity;
            })
        && std::ranges::none_of(
            impl_->module_paths,
            [&](const ModulePath& candidate) {
                return candidate.identity == check.identity;
            });
    const auto valid_delayed_terminal = [&](const ModulePathTerminal& terminal) {
        return terminal.signal < impl_->signals.size()
            && terminal.width == 1
            && terminal.offset
            < impl_->signals[terminal.signal].initial_value.width();
    };
    const bool compound = check.kind == ModuleTimingCheckKind::setuphold
        || check.kind == ModuleTimingCheckKind::recrem
        || check.kind == ModuleTimingCheckKind::fullskew
        || check.kind == ModuleTimingCheckKind::nochange;
    const auto expected_limits = compound ? 2U : 1U;
    bool valid_compound_sum = !compound;
    if (check.limits.size() == 2) {
        const bool overflow = (check.limits[1] > 0
                                  && check.limits[0]
                                      > std::numeric_limits<std::int64_t>::max()
                                          - check.limits[1])
            || (check.limits[1] < 0
                && check.limits[0]
                    < std::numeric_limits<std::int64_t>::min()
                        - check.limits[1]);
        valid_compound_sum = !overflow
            && check.limits[0] + check.limits[1] > 0;
    }
    const bool controlled_reference = check.reference.edge != ModulePathEdge::none;
    if (check.id != id || !identity_valid
        || check.kind > ModuleTimingCheckKind::nochange
        || !valid_event(check.reference)
        || ((check.kind == ModuleTimingCheckKind::period
                || check.kind == ModuleTimingCheckKind::width)
            && !controlled_reference)
        || (check.kind != ModuleTimingCheckKind::period
            && check.kind != ModuleTimingCheckKind::width
            && (!check.data || !valid_event(*check.data)))
        || check.limits.size() != expected_limits
        || ((check.kind != ModuleTimingCheckKind::setuphold
                && check.kind != ModuleTimingCheckKind::recrem
                && check.kind != ModuleTimingCheckKind::nochange)
            && std::ranges::any_of(
                check.limits,
                [](const std::int64_t limit) { return limit < 0; }))
        || ((check.kind == ModuleTimingCheckKind::setuphold
                || check.kind == ModuleTimingCheckKind::recrem)
            && !valid_compound_sum)
        || (check.kind == ModuleTimingCheckKind::nochange
            && check.limits.size() == 2
            && check.limits[0] > check.limits[1])
        || (check.threshold.has_value()
            && check.kind != ModuleTimingCheckKind::width)
        || (check.notifier
            && (*check.notifier >= impl_->signals.size()
                || impl_->signals[*check.notifier].initial_value.width() != 1))
        || (check.delayed_reference
            && !valid_delayed_terminal(*check.delayed_reference))
        || (check.delayed_data
            && !valid_delayed_terminal(*check.delayed_data))) {
        throw std::invalid_argument { "invalid SimIR module timing check" };
    }
    validate_module_path_expression(check.reference.condition, impl_->signals);
    if (check.data) {
        validate_module_path_expression(check.data->condition, impl_->signals);
    }
    validate_module_path_expression(check.timestamp_condition, impl_->signals);
    validate_module_path_expression(check.timecheck_condition, impl_->signals);
    impl_->module_timing_checks.push_back(std::move(check));
    impl_->module_timing_check_states.emplace_back();
    return id;
}

void Interpreter::reannotate_module_timing(
    const std::span<const ModulePath> paths,
    const std::span<const ModuleTimingCheck> checks)
{
    if (impl_->started && !impl_->scheduler.at_safe_point()) {
        throw std::logic_error {
            "SimIR timing reannotation requires a scheduler safe point"
        };
    }
    if (paths.size() != impl_->module_paths.size()
        || checks.size() != impl_->module_timing_checks.size()) {
        throw std::invalid_argument {
            "SimIR timing reannotation changed timing topology"
        };
    }
    const auto valid_delay_table = [](const auto& values) {
        return values.size() == 1U || values.size() == 2U
            || values.size() == 3U || values.size() == 6U
            || values.size() == 12U;
    };
    const auto valid_optional_delay_table = [&](const auto& values) {
        return values.empty() || valid_delay_table(values);
    };
    const auto same_expression = [](const ModulePathExpression& left,
                                     const ModulePathExpression& right) {
        return left.root == right.root && left.nodes.size() == right.nodes.size()
            && std::ranges::equal(
                left.nodes,
                right.nodes,
                [](const ModulePathExpressionNode& left_node,
                    const ModulePathExpressionNode& right_node) {
                    return left_node.operation == right_node.operation
                        && left_node.operands == right_node.operands
                        && left_node.constant == right_node.constant
                        && left_node.terminal == right_node.terminal
                        && left_node.binary == right_node.binary
                        && left_node.logical == right_node.logical
                        && left_node.shift == right_node.shift
                        && left_node.reduction == right_node.reduction
                        && left_node.width == right_node.width
                        && left_node.is_signed == right_node.is_signed;
                });
    };
    for (std::size_t index = 0; index < paths.size(); ++index) {
        const auto& before = impl_->module_paths[index];
        const auto& after = paths[index];
        if (after.id != before.id || after.identity != before.identity
            || after.sources != before.sources
            || after.destinations != before.destinations
            || after.drivers != before.drivers || after.full != before.full
            || after.conditional != before.conditional
            || after.ifnone != before.ifnone
            || after.selection_group != before.selection_group
            || after.source_edge != before.source_edge
            || after.polarity != before.polarity
            || after.pulse_style != before.pulse_style
            || after.show_cancelled != before.show_cancelled
            || !same_expression(after.condition, before.condition)
            || !same_expression(after.data_source, before.data_source)
            || !valid_delay_table(after.delays)
            || !valid_optional_delay_table(after.pulse_reject_delays)
            || !valid_optional_delay_table(after.pulse_error_delays)
            || !valid_optional_delay_table(after.retain_delays)
            || after.pulse_reject_delays.empty()
                != after.pulse_error_delays.empty()
            || after.pulse_reject_delays.size()
                != after.pulse_error_delays.size()
            || (!after.pulse_reject_delays.empty()
                && !std::ranges::equal(
                    after.pulse_reject_delays,
                    after.pulse_error_delays,
                    [](const auto reject, const auto error) {
                        return reject <= error;
                    }))
            || after.pulse_reject_limit.has_value()
                != after.pulse_error_limit.has_value()
            || (after.pulse_reject_limit
                && *after.pulse_reject_limit > *after.pulse_error_limit)) {
            throw std::invalid_argument {
                "SimIR timing reannotation changed path topology"
            };
        }
    }
    for (std::size_t index = 0; index < checks.size(); ++index) {
        const auto& before = impl_->module_timing_checks[index];
        const auto& after = checks[index];
        if (after.id != before.id || after.identity != before.identity
            || after.kind != before.kind
            || after.reference.terminal != before.reference.terminal
            || after.reference.edge != before.reference.edge
            || after.reference.edge_descriptors
                != before.reference.edge_descriptors
            || !same_expression(
                after.reference.condition, before.reference.condition)
            || after.data.has_value() != before.data.has_value()
            || (after.data
                && (after.data->terminal != before.data->terminal
                    || after.data->edge != before.data->edge
                    || after.data->edge_descriptors
                        != before.data->edge_descriptors
                    || !same_expression(
                        after.data->condition, before.data->condition)))
            || after.notifier != before.notifier
            || after.delayed_reference != before.delayed_reference
            || after.delayed_data != before.delayed_data
            || after.event_based != before.event_based
            || after.remain_active != before.remain_active
            || !same_expression(
                after.timestamp_condition, before.timestamp_condition)
            || !same_expression(
                after.timecheck_condition, before.timecheck_condition)
            || after.limits.size() != before.limits.size()) {
            throw std::invalid_argument {
                "SimIR timing reannotation changed timing-check topology"
            };
        }
        const bool compound = after.kind == ModuleTimingCheckKind::setuphold
            || after.kind == ModuleTimingCheckKind::recrem
            || after.kind == ModuleTimingCheckKind::fullskew
            || after.kind == ModuleTimingCheckKind::nochange;
        bool valid_compound_sum = !compound;
        if (after.limits.size() == 2U) {
            const bool overflow = (after.limits[1] > 0
                                      && after.limits[0]
                                          > std::numeric_limits<
                                                std::int64_t>::max()
                                              - after.limits[1])
                || (after.limits[1] < 0
                    && after.limits[0]
                        < std::numeric_limits<std::int64_t>::min()
                            - after.limits[1]);
            valid_compound_sum = !overflow
                && after.limits[0] + after.limits[1] > 0;
        }
        if (((after.kind != ModuleTimingCheckKind::setuphold
                 && after.kind != ModuleTimingCheckKind::recrem
                 && after.kind != ModuleTimingCheckKind::nochange)
                && std::ranges::any_of(
                    after.limits,
                    [](const std::int64_t limit) { return limit < 0; }))
            || ((after.kind == ModuleTimingCheckKind::setuphold
                    || after.kind == ModuleTimingCheckKind::recrem)
                && !valid_compound_sum)
            || (after.kind == ModuleTimingCheckKind::nochange
                && after.limits[0] > after.limits[1])
            || (after.threshold.has_value()
                && after.kind != ModuleTimingCheckKind::width)) {
            throw std::invalid_argument {
                "SimIR timing reannotation has invalid timing-check values"
            };
        }
    }
    std::vector<ModulePath> replacement_paths(paths.begin(), paths.end());
    std::vector<ModuleTimingCheck> replacement_checks(
        checks.begin(), checks.end());
    impl_->module_paths.swap(replacement_paths);
    impl_->module_timing_checks.swap(replacement_checks);
}

std::vector<SimulationTick> Interpreter::module_path_delays(
    const std::uint32_t path) const
{
    if (path >= impl_->module_paths.size()) {
        throw std::out_of_range("SimIR module path does not exist");
    }
    return impl_->module_paths[path].delays;
}

bool Interpreter::set_module_path_timing(const std::uint32_t path,
    const std::span<const SimulationTick> delays,
    const std::span<const SimulationTick> reject,
    const std::span<const SimulationTick> error)
{
    if (path >= impl_->module_paths.size()) {
        throw std::out_of_range("SimIR module path does not exist");
    }
    if (impl_->started && !impl_->scheduler.at_safe_point()) {
        return false;
    }
    std::vector<ModulePath> replacement = impl_->module_paths;
    auto& changed = replacement[path];
    changed.delays.assign(delays.begin(), delays.end());
    if (!reject.empty() || !error.empty()) {
        changed.pulse_reject_delays.assign(reject.begin(), reject.end());
        changed.pulse_error_delays.assign(error.begin(), error.end());
        changed.pulse_reject_limit.reset();
        changed.pulse_error_limit.reset();
    }
    reannotate_module_timing(replacement, impl_->module_timing_checks);
    return true;
}

bool Interpreter::set_driver_delays(
    const ProcessId process, const TransitionDelays delays)
{
    // Only a driver with a slotted delayed write takes new delays. The
    // static kernel's host member runs the kernel stub on the scheduler; the
    // program it really runs (and the kernel executes natively) is its
    // startup program, as in process_program.
    const Process* const original = impl_->static_kernel
        ? impl_->static_kernel->startup_program(process) : nullptr;
    const auto program = original != nullptr
        ? ProcessProgramView { *original }
        : impl_->get_process(process).program();
    bool slotted = false;
    for (const auto& operation : std::as_const(program.operations())) {
        const auto* write = operation_get_if<WriteDelayed>(&operation);
        slotted = slotted || (write != nullptr && write->slotted);
    }
    if (!slotted) {
        return false;
    }
    impl_->driver_delay_overrides.insert_or_assign(process, delays);
    return true;
}

std::optional<TransitionDelays> Interpreter::driver_delays(
    const ProcessId process) const
{
    const auto found = impl_->driver_delay_overrides.find(process);
    return found == impl_->driver_delay_overrides.end()
        ? std::nullopt
        : std::optional<TransitionDelays> { found->second };
}

std::optional<std::size_t> Interpreter::Impl::net_delay_driver_width(
    const ProcessId process)
{
    // As in set_driver_delays: the static kernel's host member runs a stub,
    // so the program to inspect is the startup program.
    const Process* const original = static_kernel
        ? static_kernel->startup_program(process) : nullptr;
    const auto program = original != nullptr
        ? ProcessProgramView { *original }
        : get_process(process).program();
    // A gate split_gate_delay gave a delay slot writes WriteNetDelay now,
    // though its startup program still holds the delay-free output write.
    const bool split_gate = split_gate_drivers.contains(process);
    for (const auto& operation : std::as_const(program.operations())) {
        if (const auto* const write = operation_get_if<WriteNetDelay>(&operation)) {
            return driven_values[write->signal.id()].width();
        }
        if (!split_gate) {
            continue;
        }
        if (const auto* const update = operation_get_if<WriteUpdate>(&operation)) {
            return driven_values[update->signal.id()].width();
        }
        if (const auto* const slice
            = operation_get_if<WriteUpdateSlice>(&operation)) {
            return driven_values[slice->signal.id()].width();
        }
    }
    return std::nullopt;
}

bool Interpreter::set_net_delay_table(
    const ProcessId process, const NetDelayTable& table)
{
    if (!impl_->net_delay_driver_width(process)) {
        return false;
    }
    // The table is the driver's for all its bits: the ones an earlier
    // retime of some bits gave are replaced (IEEE 1364-2005 16.3).
    auto& overrides = impl_->net_delay_overrides;
    using Key = Impl::NetDelayOverrideKey;
    overrides.erase(overrides.lower_bound(Key { process, 0U, 0U }),
        overrides.upper_bound(Key { process,
            std::numeric_limits<std::uint32_t>::max(),
            std::numeric_limits<std::uint32_t>::max() }));
    overrides.insert_or_assign(Key { process, 0U, 0U }, table);
    return true;
}

bool Interpreter::set_net_delay_bits_table(const ProcessId process,
    const std::uint32_t offset, const std::uint32_t width,
    const NetDelayTable& table)
{
    const auto target = impl_->net_delay_driver_width(process);
    if (!target || width == 0U || offset > *target
        || width > *target - offset) {
        return false;
    }
    // Bits [offset, offset + width) take the table; a range that held some
    // of them keeps the rest (the ranges of one driver stay disjoint), and
    // the driver's table for all its bits stays the table of the others
    // (IEEE 1364-2005 16.3: a later annotation of some bits replaces the
    // earlier one for those bits only).
    auto& overrides = impl_->net_delay_overrides;
    using Key = Impl::NetDelayOverrideKey;
    const std::uint64_t end = std::uint64_t { offset } + width;
    std::vector<std::pair<Key, NetDelayTable>> kept;
    for (auto entry = overrides.upper_bound(Key { process, 0U, 0U });
         entry != overrides.end() && entry->first.process == process;) {
        const auto& key = entry->first;
        const std::uint64_t key_end = std::uint64_t { key.offset } + key.width;
        if (key_end <= offset || key.offset >= end) {
            ++entry;
            continue;
        }
        if (key.offset < offset) {
            kept.emplace_back(Key { process, key.offset, offset - key.offset },
                entry->second);
        }
        if (key_end > end) {
            kept.emplace_back(Key { process, static_cast<std::uint32_t>(end),
                                  static_cast<std::uint32_t>(key_end - end) },
                entry->second);
        }
        entry = overrides.erase(entry);
    }
    for (auto& [key, kept_table] : kept) {
        overrides.insert_or_assign(key, std::move(kept_table));
    }
    overrides.insert_or_assign(Key { process, offset, width }, table);
    return true;
}

std::optional<NetDelayTable> Interpreter::net_delay_table(
    const ProcessId process) const
{
    const auto found = impl_->net_delay_overrides.find(
        Impl::NetDelayOverrideKey { process, 0U, 0U });
    return found == impl_->net_delay_overrides.end()
        ? std::nullopt
        : std::optional<NetDelayTable> { found->second };
}

bool Interpreter::graft_net_delay(NetDelayGraft& graft, std::string& reason)
{
    const auto done = graft_net_delay_planned(graft, reason);
    // A reset's twin takes the same graft (replay_plan_onto); the ids the run
    // gave the added processes are kept with it.
    if (done && !impl_->replaying_plan) {
        Impl::PlanStep step;
        step.kind = Impl::PlanStep::Kind::graft_net_delay;
        step.after_start = true;
        step.graft = graft;
        impl_->plan_journal.push_back(std::move(step));
    }
    return done;
}

bool Interpreter::graft_net_delay_planned(
    NetDelayGraft& graft, std::string& reason)
{
    auto& impl = *impl_;
    if (!impl.started
        || !(impl.scheduler.at_safe_point() || impl.replaying_plan
            || impl.restoring_plan)
        || graft.signals.empty() || graft.processes.empty()) {
        reason = "the graft is empty or the run is not at a safe point";
        return false;
    }
    // The added processes follow the run's own processes, which include fork
    // children and foreign drivers the design does not have; the signals
    // must follow the run's signals as planned, since the added processes
    // name them.
    for (std::size_t index = 0U; index < graft.processes.size(); ++index) {
        graft.processes[index].id
            = static_cast<ProcessId>(impl.processes.size() + index);
    }
    // The copies were planned as the signals that follow the design's; a
    // run with more signals (created by a foreign interface) would make the
    // drivers write others.
    for (const auto& added : graft.processes) {
        for (const auto& region : added.driver_regions) {
            if (region.signal < impl.signals.size()) {
                reason = "the run has signals the elaborated design does not";
                return false;
            }
        }
    }
    // A bidirectional switch (tran, tranif; IEEE 1800-2023 28.8) is a
    // descriptor the host's switch network reads: it has no operations or
    // sensitivity, and a rewritten one only names the control's delayed copy
    // (28.16: the turn-on and turn-off delays are the control's). They are
    // retargeted after the copy exists; the rest of the graft is the same as
    // any other. Put back into `graft` on return, for the plan journal.
    std::vector<std::pair<ProcessId, Process>> switch_loads;
    for (auto load = graft.rewritten.begin(); load != graft.rewritten.end();) {
        bool descriptor { };
        if (load->first < impl.processes.size()) {
            const auto view = impl.processes.program_view(load->first);
            descriptor = view.switch_bidirectional()
                && view.switch_control().has_value();
        }
        if (descriptor) {
            switch_loads.push_back(std::move(*load));
            load = graft.rewritten.erase(load);
        } else {
            ++load;
        }
    }
    struct RestoreSwitchLoads {
        NetDelayGraft& graft;
        std::vector<std::pair<ProcessId, Process>>& loads;
        ~RestoreSwitchLoads()
        {
            for (auto& load : loads) {
                graft.rewritten.push_back(load);
            }
        }
    } restore_switch_loads { graft, switch_loads };
    // Each added driver starts as an elaboration-time split's driver is after
    // its first run: the net's current value on its own bits of the copy, z
    // on the others (set directly, so no resolution and no event).
    struct Seed {
        ProcessId process { };
        SignalId net { };
        std::vector<Process::DriverRegion> regions;
    };
    std::vector<Seed> seeds;
    for (const auto& added : graft.processes) {
        for (std::size_t index = 0U; index < added.operations.size(); ++index) {
            Operation scratch;
            if (const auto* const read = operation_get_if<ReadSignal>(
                    &added.operations.expanded_ref(index, scratch))) {
                seeds.push_back({ added.id, read->signal.id(), added.driver_regions });
                break;
            }
        }
    }
    const auto seed_drivers = [&] {
        std::set<SignalId> touched;
        for (const auto& each : seeds) {
            const auto net_value = impl.logical_signal_value(each.net);
            std::map<SignalId, PackedLogic4> driven;
            for (const auto& region : each.regions) {
                const auto width
                    = impl.get_signal(region.signal).initial_value.width();
                auto& value = driven.try_emplace(
                    region.signal, width, Logic4::z).first->second;
                const auto begin = region.whole ? 0U : region.offset;
                const auto end = region.whole
                    ? width
                    : std::min<std::size_t>(width,
                        static_cast<std::size_t>(region.offset) + region.width);
                for (std::size_t bit = begin;
                    bit < end && bit < net_value.width(); ++bit) {
                    value.set(bit, net_value.get(bit));
                }
            }
            for (auto& [signal, value] : driven) {
                impl.driver_slot(each.process, signal) = std::move(value);
                touched.insert(signal);
            }
        }
        // Registering the drivers resolved the copy from drivers that all
        // started at z, so it holds z; it holds what the drivers now give
        // (the net's value), set as register_driver sets it: no event.
        for (const auto signal : touched) {
            impl.refresh_direct_single_driver_route(signal);
            auto resolved = impl.resolved_driver_value(signal);
            impl.driven_values[signal] = resolved;
            impl.signals[signal].initial_value = resolved;
            impl.refresh_direct_signal_planes(signal);
            impl.signal_last_values[signal] = std::move(resolved);
        }
    };
    // A compiled run asks its kernel, which owns the run (the evaluator never
    // runs its members): it validates, then adds the signals and processes
    // through Impl::push_signal_late and push_process_late. A switch's
    // control is a host signal (the switch network is the host's), so its
    // copy and driver are the host's too, added as the evaluator adds them.
    if (impl.static_kernel && switch_loads.empty()) {
        ReplanRequest request;
        request.kind = ReplanRequest::Kind::graft_net_delay;
        request.graft = graft;
        auto result = impl.static_kernel->replan_at_safe_point(request);
        if (!result.done) {
            reason = std::move(result.reason);
            return false;
        }
        seed_drivers();
        return true;
    }
    // The evaluator engine: each added process reads one existing signal, the
    // net, and writes new ones, the copy.
    const auto first_signal = static_cast<SignalId>(impl.signals.size());
    const auto signal_count = impl.signals.size() + graft.signals.size();
    if (signal_count > std::numeric_limits<SignalId>::max()) {
        reason = "the copies exceed the signal id range";
        return false;
    }
    std::map<SignalId, SignalId> net_of_copy;
    for (const auto& added : graft.processes) {
        if (added.driver_regions.empty()) {
            reason = "an added process drives nothing";
            return false;
        }
        std::optional<SignalId> net;
        for (std::size_t index = 0U; index < added.operations.size();
            ++index) {
            Operation scratch;
            const auto& operation
                = added.operations.expanded_ref(index, scratch);
            if (const auto* const read = operation_get_if<ReadSignal>(&operation)) {
                if (read->signal.id() >= first_signal || (net && *net != read->signal.id())) {
                    reason = "an added process reads more than its net";
                    return false;
                }
                net = read->signal.id();
            }
        }
        if (!net) {
            reason = "an added process reads no net";
            return false;
        }
        for (const auto& region : added.driver_regions) {
            if (region.signal < first_signal || region.signal >= signal_count) {
                reason = "an added process drives a signal that is not a copy";
                return false;
            }
            const auto [found, inserted]
                = net_of_copy.try_emplace(region.signal, *net);
            if (!inserted && found->second != *net) {
                reason = "a copy has drivers of two nets";
                return false;
            }
        }
    }
    // The switch descriptors: the connection each one is in the switch
    // network, and the copy it reads the control from from now on.
    struct Retarget {
        std::size_t connection { };
        SignalId net { };
        SignalId copy { };
        ProcessId process { };
    };
    std::vector<Retarget> retargets;
    for (const auto& [id, rewritten] : switch_loads) {
        const auto view = impl.processes.program_view(id);
        const auto net = view.switch_control();
        const auto copy = rewritten.switch_control;
        if (!net || !copy || rewritten.switch_source != view.switch_source()
            || rewritten.switch_target != view.switch_target()
            || !net_of_copy.contains(*copy) || net_of_copy.at(*copy) != *net) {
            reason = "a switch is not retargeted to the delayed copy of its "
                     "control";
            return false;
        }
        std::optional<std::size_t> found;
        for (std::size_t index = 0U; index < impl.switch_connections.size();
            ++index) {
            const auto& connection = impl.switch_connections[index];
            if (connection.control == net
                && connection.source == *view.switch_source()
                && connection.target == *view.switch_target()
                && connection.source_offset == view.switch_source_offset()
                && connection.target_offset == view.switch_target_offset()
                && connection.width == view.switch_width()
                && connection.active_high == view.switch_active_high()
                && connection.resistive == view.switch_resistive()
                && std::ranges::none_of(retargets,
                    [&](const Retarget& done) {
                        return done.connection == index;
                    })) {
                found = index;
                break;
            }
        }
        if (!found) {
            reason = "a switch is not in the switch network";
            return false;
        }
        retargets.push_back({ *found, *net, *copy, id });
    }
    // The load processes: one (net, copy) pair each, the signals of their
    // reads and sensitivity renamed in place.
    struct Rewrite {
        ProcessId process { };
        SignalId net { };
        SignalId copy { };
    };
    std::vector<Rewrite> rewrites;
    for (const auto& [id, rewritten] : graft.rewritten) {
        if (id >= impl.processes.size() || impl.processes.has_executor(id)
            || impl.processes.is_compact_constant(id)) {
            reason = "a load process has an executor or is a constant driver";
            return false;
        }
        const auto& state = impl.processes.at(id);
        if (state.halted || state.status == ProcessStatus::running
            || state.status == ProcessStatus::finished
            || state.status == ProcessStatus::killed) {
            reason = "a load process is running, halted or done";
            return false;
        }
        const auto original = impl.processes.program_view(id);
        if (original.operations().size() != rewritten.operations.size()
            || original.static_sensitivity().size()
                != rewritten.static_sensitivity.size()) {
            reason = "a rewritten load process differs in shape from the "
                     "running one";
            return false;
        }
        std::optional<std::pair<SignalId, SignalId>> pair;
        const auto note = [&](const SignalId before, const SignalId after) {
            if (before == after) {
                return true;
            }
            if (!net_of_copy.contains(after)
                || net_of_copy.at(after) != before
                || (pair && *pair != std::pair { before, after })) {
                return false;
            }
            pair = std::pair { before, after };
            return true;
        };
        for (std::size_t index = 0U; index < original.static_sensitivity().size();
            ++index) {
            const auto& before = original.static_sensitivity()[index];
            const auto& after = rewritten.static_sensitivity[index];
            if (before.edge != after.edge || before.offset != after.offset
                || before.width != after.width
                || !note(before.signal, after.signal)) {
                reason = "a load process's sensitivity is not renamed to "
                         "one copy";
                return false;
            }
        }
        for (std::size_t index = 0U; index < original.operations().size();
            ++index) {
            Operation before_scratch;
            Operation after_scratch;
            const auto& before
                = original.operations().expanded_ref(index, before_scratch);
            const auto& after
                = rewritten.operations.expanded_ref(index, after_scratch);
            const auto* const read_before = operation_get_if<ReadSignal>(&before);
            const auto* const read_after = operation_get_if<ReadSignal>(&after);
            if ((read_before == nullptr) != (read_after == nullptr)) {
                reason = "a rewritten load process differs in its operations";
                return false;
            }
            if (read_before != nullptr
                && !note(read_before->signal.id(), read_after->signal.id())) {
                reason = "a load process's reads are not renamed to one copy";
                return false;
            }
        }
        if (!pair) {
            reason = "a load process reads no copy";
            return false;
        }
        rewrites.push_back({ id, pair->first, pair->second });
    }
    // Growth: the copy starts at the net's current value, then its drivers
    // and the load's rewritten reads follow.
    for (std::size_t index = 0U; index < graft.signals.size(); ++index) {
        auto& added = graft.signals[index];
        const auto net = net_of_copy.find(
            static_cast<SignalId>(first_signal + index));
        if (net != net_of_copy.end()) {
            const auto& value = impl.logical_signal_value(net->second);
            if (value.width() == added.initial_value.width()) {
                added.initial_value = value;
            }
        }
        // Copied, not moved: the graft is journaled for a reset's twin.
        const auto copy_id = impl.push_signal_late(added);
        // The host's driver writes the copy: the kernel does not own it.
        if (impl.static_kernel
            && copy_id < impl.static_kernel_owned_signal.size()) {
            impl.static_kernel_owned_signal[copy_id] = 0U;
        }
    }
    if (impl.static_kernel && !graft.signals.empty()) {
        impl.static_kernel->note_late_signals();
    }
    for (auto& added : graft.processes) {
        impl.push_process_late(added, false);
    }
    for (auto& [id, rewritten] : graft.rewritten) {
        const auto found = std::ranges::find(rewrites, id, &Rewrite::process);
        impl.rewrite_process_reads_late(id, rewritten, found->net, found->copy);
    }
    for (const auto& retarget : retargets) {
        auto& connection = impl.switch_connections[retarget.connection];
        std::erase(impl.switch_control_adjacency[retarget.net],
            retarget.connection);
        connection.control = retarget.copy;
        impl.switch_control_adjacency[retarget.copy].push_back(
            retarget.connection);
        for (const auto& [id, rewritten] : switch_loads) {
            if (id == retarget.process) {
                impl.rewrite_process_reads_late(
                    id, rewritten, retarget.net, retarget.copy);
            }
        }
        impl.invalidate_switch_components();
    }
    seed_drivers();
    reason.clear();
    return true;
}

bool Interpreter::split_gate_delay(
    const ProcessId process, Process rewritten, std::string& reason,
    const bool dry_run)
{
    auto& impl = *impl_;
    // A reset's twin takes the split the run made (replay_plan_onto): nothing
    // has run on it, so its safe-point test is waived as the graft's is.
    if (!dry_run && (!impl.started
            || !(impl.scheduler.at_safe_point() || impl.replaying_plan
                || impl.restoring_plan))) {
        reason = "the simulation is not at a safe point";
        return false;
    }
    // Kept for the twin of a reset: the program the driver runs from now on.
    std::optional<Process> journaled;
    if (!dry_run && !impl.replaying_plan) {
        journaled = rewritten;
    }
    // The kernel's executor is the host member's own (a kernel member may be
    // the host): the kernel decides whether the process is a member it can
    // re-plan, so only a process of the interpreter's own plan is refused for
    // an executor.
    const bool kernel_owned = impl.static_kernel != nullptr;
    if (process >= impl.processes.size()
        || (!kernel_owned && impl.processes.has_executor(process))
        || impl.processes.is_compact_constant(process)) {
        reason = "the gate's driver has an executor or is a constant driver";
        return false;
    }
    std::optional<SignalId> written;
    for (std::size_t index = 0U; index < rewritten.operations.size(); ++index) {
        Operation scratch;
        if (const auto* const delayed = operation_get_if<WriteNetDelay>(
                &rewritten.operations.expanded_ref(index, scratch))) {
            written = delayed->signal.id();
        }
    }
    if (!written || *written >= impl.signals.size()) {
        reason = "the rewritten driver has no delayed write";
        return false;
    }
    if (impl.static_kernel) {
        ReplanRequest request;
        request.kind = ReplanRequest::Kind::split_gate_delay;
        request.gate_process = process;
        request.gate_program = std::move(rewritten);
        request.gate_dry_run = dry_run;
        auto result = impl.static_kernel->replan_at_safe_point(request);
        if (!result.done) {
            reason = std::move(result.reason);
            return false;
        }
        if (dry_run) {
            reason.clear();
            return true;
        }
    } else {
        const auto original = impl.processes.program_view(process);
        if (original.operations().size() != rewritten.operations.size()) {
            reason = "the rewritten driver differs in shape from the running one";
            return false;
        }
        // A replay (a restore's or a reset twin's) rewrites the driver before
        // the saved state replaces its state, as the safe-point test above.
        const auto& state = impl.processes.at(process);
        const bool replay = impl.replaying_plan || impl.restoring_plan;
        if (!replay && (state.halted || state.status == ProcessStatus::running
            || state.status == ProcessStatus::finished
            || state.status == ProcessStatus::killed)) {
            reason = "the gate's driver is running, halted or done";
            return false;
        }
        if (dry_run) {
            reason.clear();
            return true;
        }
        // The sensitivity and the reads are unchanged: the signal pair names
        // no move of a wait.
        impl.rewrite_process_reads_late(
            process, std::move(rewritten), *written, *written);
    }
    impl.split_gate_drivers.insert(process);
    if (journaled) {
        Impl::PlanStep step;
        step.kind = Impl::PlanStep::Kind::split_gate_delay;
        step.after_start = true;
        step.gate_process = process;
        step.gate_program = std::move(journaled);
        impl.plan_journal.push_back(std::move(step));
    }
    reason.clear();
    return true;
}

bool Interpreter::set_module_timing_check_limits(
    const std::uint32_t check, const std::span<const std::int64_t> limits)
{
    if (check >= impl_->module_timing_checks.size()) {
        throw std::out_of_range("SimIR module timing check does not exist");
    }
    if (impl_->started && !impl_->scheduler.at_safe_point()) {
        return false;
    }
    // The replacement keeps the topology, so the reannotation validation
    // checks the new limits against the check's kind.
    std::vector<ModuleTimingCheck> replacement = impl_->module_timing_checks;
    replacement[check].limits.assign(limits.begin(), limits.end());
    reannotate_module_timing(impl_->module_paths, replacement);
    return true;
}

std::vector<std::int64_t> Interpreter::module_timing_check_limits(
    const std::uint32_t check) const
{
    if (check >= impl_->module_timing_checks.size()) {
        throw std::out_of_range("SimIR module timing check does not exist");
    }
    return impl_->module_timing_checks[check].limits;
}

void Interpreter::set_module_timing_violation_hook(
    std::function<void(std::uint32_t)> hook)
{
    impl_->timing_violation_hook = std::move(hook);
}

bool Interpreter::set_module_path_delays(
    const std::uint32_t path, const std::span<const SimulationTick> delays)
{
    if (path >= impl_->module_paths.size()) {
        throw std::out_of_range("SimIR module path does not exist");
    }
    if (impl_->started && !impl_->scheduler.at_safe_point()) {
        return false;
    }
    // The replacement keeps the topology, so the reannotation validation
    // checks the new table's length and the pulse limits against it.
    std::vector<ModulePath> replacement = impl_->module_paths;
    replacement[path].delays.assign(delays.begin(), delays.end());
    reannotate_module_timing(replacement, impl_->module_timing_checks);
    return true;
}

void Interpreter::reannotate_vital_timing(
    const std::span<const VitalTimingReannotation> annotations,
    const bool reset_timing_state)
{
    if (impl_->started && !impl_->scheduler.at_safe_point()) {
        throw std::logic_error {
            "SimIR VITAL reannotation requires a scheduler safe point"
        };
    }
    struct Replacement {
        struct Definition {
            InstructionIndex instruction { };
            RegisterId target { };
            SimulationTick value { };
        };

        Impl::ProcessState* process { };
        InstructionIndex instruction { };
        bool timing_check { };
        std::array<SimulationTick, 6> values { };
        std::size_t value_count { };
        std::vector<Definition> definitions;
    };
    std::vector<Replacement> replacements;
    replacements.reserve(annotations.size());
    std::set<std::pair<ProcessId, InstructionIndex>> calls;
    std::map<std::pair<ProcessId, InstructionIndex>,
        std::pair<RegisterId, SimulationTick>>
        definitions;
    for (const auto& annotation : annotations) {
        if (annotation.process >= impl_->processes.size()
            || impl_->processes.is_compact_constant(annotation.process)) {
            throw std::invalid_argument {
                "SimIR VITAL reannotation references a stale call"
            };
        }
        const auto program
            = impl_->processes.program_view(annotation.process);
        if (program.id() != annotation.process
            || annotation.instruction >= program.operations().size()) {
            throw std::invalid_argument {
                "SimIR VITAL reannotation references a stale call"
            };
        }
        if (!calls.emplace(annotation.process, annotation.instruction).second) {
            throw std::invalid_argument {
                "SimIR VITAL reannotation references a call more than once"
            };
        }
        auto& process = impl_->processes[annotation.process];
        const auto& process_operations
            = std::as_const(process.program().operations());
        const auto& operation
            = process_operations[annotation.instruction];
        if (annotation.timing_check) {
            if (annotation.value_count != 4U
                || operation_get_if<VitalTimingCheck>(&operation) == nullptr) {
                throw std::invalid_argument {
                    "SimIR VITAL reannotation changed timing-check topology"
                };
            }
        } else {
            const auto* delay = operation_get_if<VitalDelay>(&operation);
            const auto expected = delay == nullptr
                ? 0U
                : delay->shape == VitalDelayShape::single
                ? 1U
                : delay->shape == VitalDelayShape::delay01 ? 2U
                                                           : 6U;
            if (delay == nullptr || annotation.value_count != expected) {
                throw std::invalid_argument {
                    "SimIR VITAL reannotation changed delay topology"
                };
            }
        }
        Replacement replacement { &process, annotation.instruction,
            annotation.timing_check, annotation.values,
            annotation.value_count, { } };
        if (!annotation.timing_check) {
            const auto* delay = operation_get_if<VitalDelay>(&operation);
            std::unordered_map<RegisterId, InstructionIndex> retained;
            for (InstructionIndex index = 0; index < annotation.instruction;
                ++index) {
                if (const auto* load = operation_get_if<LoadConstant>(
                        &process_operations[index])) {
                    retained[load->destination] = index;
                } else if (const auto* extract = operation_get_if<Extract>(
                               &process_operations[index])) {
                    retained[extract->destination] = index;
                }
            }
            const auto plan = [&](const RegisterId target,
                                  const SimulationTick value) {
                const auto found = retained.find(target);
                if (found == retained.end()) {
                    throw std::invalid_argument {
                        "SimIR VITAL reannotation lost a static delay definition"
                    };
                }
                const auto key
                    = std::pair { annotation.process, found->second };
                const auto [planned, inserted]
                    = definitions.emplace(key, std::pair { target, value });
                if (!inserted
                    && (planned->second.first != target
                        || planned->second.second != value)) {
                    throw std::invalid_argument {
                        "SimIR VITAL reannotation has conflicting static delay values"
                    };
                }
                if (inserted) {
                    replacement.definitions.push_back(
                        { found->second, target, value });
                }
            };
            for (std::size_t index = 0; index < annotation.value_count;
                ++index) {
                plan(delay->default_delays[index], annotation.values[index]);
                for (const auto& path : delay->paths)
                    plan(path.delays[index], annotation.values[index]);
            }
        }
        replacements.push_back(std::move(replacement));
    }
    for (const auto& replacement : replacements) {
        auto& process_operations
            = replacement.process->cold().program_storage()
                  .instance_program.operations;
        auto& operation
            = process_operations[replacement.instruction];
        if (replacement.timing_check) {
            auto* check = operation_get_if<VitalTimingCheck>(&operation);
            // Nonnegative SDF ticks (checked when scheduled).
            for (std::size_t index = 0; index < 4U; ++index) {
                check->limits[index]
                    = static_cast<std::int64_t>(replacement.values[index]);
            }
            auto* const vital_state
                = replacement.process->cold().vital_state.get();
            if (reset_timing_state && vital_state != nullptr) {
                vital_state->timing.erase(replacement.instruction);
            }
            replacement.process->cold()
                .synchronize_public_program_operations();
            continue;
        }
        for (const auto& definition : replacement.definitions) {
            process_operations[definition.instruction]
                = LoadConstant { definition.target,
                      PackedLogic4::from_aval_bval(
                          64U, definition.value, 0U) };
        }
        replacement.process->cold()
            .synchronize_public_program_operations();
    }
}

void Interpreter::set_process_executor(
    const ProcessId process,
    std::unique_ptr<ProcessExecutor> executor)
{
    if (impl_->started || impl_->start_in_progress) {
        throw std::logic_error(
            "cannot install a SimIR process executor after start");
    }
    if (!executor) {
        throw std::invalid_argument("SimIR process executor cannot be null");
    }
    auto& state = impl_->get_process(process);
    if (state.executor) {
        throw std::logic_error(
            "a SimIR process executor is already installed");
    }
    impl_->advance_process_executor_generation(state);
    state.executor = std::move(executor);
}

void Interpreter::set_deferred_process_executor(
    const ProcessId process,
    std::function<bool()> ready,
    std::function<std::unique_ptr<ProcessExecutor>()> take)
{
    set_deferred_process_executor(
        process, std::move(ready), std::move(take), { });
}

void Interpreter::set_deferred_process_executor(
    const ProcessId process,
    std::function<bool()> ready,
    std::function<std::unique_ptr<ProcessExecutor>()> take,
    DeferredProcessExecutorContract contract)
{
    if (impl_->started) {
        throw std::logic_error(
            "cannot defer a SimIR process executor after start");
    }
    if (!ready || !take) {
        throw std::invalid_argument(
            "deferred SimIR process executor requires both callbacks");
    }
    auto& state = impl_->get_process(process);
    if (state.executor || state.cold().deferred_executor) {
        throw std::logic_error(
            "a SimIR process executor is already installed or deferred");
    }
    impl_->advance_process_executor_generation(state);
    state.cold().deferred_executor.emplace(
        Impl::ProcessState::DeferredExecutor {
            std::move(ready), std::move(take),
            std::move(contract), { } });
}

void Interpreter::materialize_ready_process_executors()
{
    if (impl_->started) {
        return;
    }
    // Compact constants have no deferred executor by construction; the table
    // range visits full execution-state records only.
    for (auto& process : impl_->processes) {
        if (!process.executor && process.cold().deferred_executor
            && Impl::can_install_deferred_executor(process)
            && impl_->deferred_executor_ready(process)) {
            impl_->install_deferred_executor(process);
        }
    }
}

std::optional<Interpreter::Impl::ConstantDriverStartupEntry>
Interpreter::Impl::recognize_constant_driver_startup(
    const ProcessId id, const ProcessProgramView& program) const
{
    // Registration classifies the candidate before publishing its ProcessId
    // into ProcessTable, so this is a pre-insertion identity check.
    if (id != processes.size()) {
        return std::nullopt;
    }
    const auto register_value_kinds
        = process_layout_detail::ProcessLayoutAccess::view(
            program.register_value_kinds());
    const auto& operations = program.operations();
    const bool copied_known_logic4_constant
        = program.register_count() == 2U
        && register_value_kinds.size() == 2U
        && register_value_kinds[0] == ValueKind::logic4
        && register_value_kinds[1] == ValueKind::logic4;
    const bool single_logic_constant
        = program.register_count() == 1U
        && register_value_kinds.size() == 1U
        && (register_value_kinds.front() == ValueKind::logic4
            || register_value_kinds.front() == ValueKind::logic9);
    const auto expected_without_statement
        = copied_known_logic4_constant ? 5U : 4U;
    const auto expected_with_statement
        = expected_without_statement + 1U;
    if (program.id() != id || !program.initialize() || program.final()
        || program.observed() || program.reactive() || program.postponed()
        || program.program_owner()
        || (program.scheduling_domain()
                != ProcessSchedulingDomain::systemverilog
            && program.scheduling_domain()
                != ProcessSchedulingDomain::generic)
        || !program.static_sensitivity().empty()
        || !program.static_trigger_regions().empty()
        || (!single_logic_constant
            && !copied_known_logic4_constant)
        || (copied_known_logic4_constant
            && program.scheduling_domain()
                != ProcessSchedulingDomain::systemverilog)
        || program.string_register_count() != 0U
        || program.container_register_count() != 0U
        || !program.debug_locals().empty()
        || !program.call_results().empty()
        || !program.debug_string_locals().empty()
        || !program.debug_container_locals().empty()
        || !program.container_register_types().empty()
        || program.switch_source() || program.switch_target()
        || program.switch_control()
        || program.switch_source_offset() != 0U
        || program.switch_target_offset() != 0U
        || program.switch_width() != 0U
        || program.switch_bidirectional()
        || program.switch_resistive()
        || (operations.size() != expected_without_statement
            && operations.size() != expected_with_statement)
        || program.driver_regions().size() != 1U) {
        return std::nullopt;
    }

    const auto statement_offset
        = operations.size() == expected_with_statement ? 1U : 0U;
    const auto entry_point_operation = operations.expanded(0U);
    const auto statement_operation = operations.expanded(statement_offset);
    const auto load_operation = operations.expanded(1U + statement_offset);
    const auto copy_operation = copied_known_logic4_constant
        ? std::optional<Operation> {
              operations.expanded(2U + statement_offset)
          }
        : std::nullopt;
    const auto write_index
        = 2U + statement_offset
        + static_cast<std::size_t>(copied_known_logic4_constant);
    const auto write_operation = operations.expanded(write_index);
    const auto halt_operation = operations.expanded(write_index + 1U);
    const auto* entry_point
        = operation_get_if<DebugPoint>(&entry_point_operation);
    const auto* statement_point = statement_offset != 0U
        ? operation_get_if<DebugPoint>(&statement_operation) : nullptr;
    const auto* load = operation_get_if<LoadConstant>(&load_operation);
    const auto* copy = copy_operation
        ? operation_get_if<CopyRegister>(&*copy_operation) : nullptr;
    const auto* halt = operation_get_if<Halt>(&halt_operation);
    if (entry_point == nullptr || load == nullptr || halt == nullptr
        || entry_point->kind != DebugPointKind::process_entry
        || (statement_offset != 0U
            && (statement_point == nullptr
                || statement_point->kind != DebugPointKind::statement))
        || load->destination != 0U || load->value.width() == 0U
        || (copied_known_logic4_constant
            && (copy == nullptr || copy->destination != 1U
                || copy->source != load->destination
                || load->value.is_logic9()
                || !std::ranges::all_of(
                    load->value.bval_words(),
                    [](const std::uint64_t word) { return word == 0U; })))
        || halt->program_exit) {
        return std::nullopt;
    }

    const auto* whole = operation_get_if<WriteUpdate>(&write_operation);
    const auto* slice = operation_get_if<WriteUpdateSlice>(&write_operation);
    const auto* projected
        = operation_get_if<WriteProjected>(&write_operation);
    const auto* projected_slice
        = operation_get_if<WriteProjectedSlice>(&write_operation);
    const bool systemverilog_process
        = program.scheduling_domain()
            == ProcessSchedulingDomain::systemverilog;
    if (systemverilog_process) {
        if ((whole == nullptr) == (slice == nullptr)
            || projected != nullptr || projected_slice != nullptr) {
            return std::nullopt;
        }
    } else if (whole != nullptr || slice != nullptr
        || (projected == nullptr && projected_slice == nullptr)) {
        return std::nullopt;
    }
    const bool projected_write
        = projected != nullptr || projected_slice != nullptr;
    const auto signal_id = (systemverilog_process
        ? (whole != nullptr ? whole->signal : slice->signal)
        : (projected != nullptr
                ? projected->signal : projected_slice->signal)).id();
    const auto source = systemverilog_process
        ? (whole != nullptr ? whole->source : slice->source)
        : (projected != nullptr
                ? projected->source : projected_slice->source);
    const auto domain = whole != nullptr ? whole->domain
        : slice != nullptr ? slice->domain : SignalUpdateDomain::generic;
    const auto written_register = copy != nullptr
        ? copy->destination : load->destination;
    if (source != written_register
        || written_register >= register_value_kinds.size()
        || (systemverilog_process
            && domain != SignalUpdateDomain::systemverilog_active)
        || signal_id >= signals.size()
        || signals[signal_id].value_kind
            != register_value_kinds[written_register]
        || signals[signal_id].systemverilog_scalar
            != SystemVerilogScalarKind::None) {
        return std::nullopt;
    }
    const auto projected_mode = projected != nullptr
        ? projected->mode
        : projected_slice != nullptr
        ? projected_slice->mode : ProjectedDelayMode::inertial;
    const auto projected_delay = projected != nullptr
        ? projected->delay
        : projected_slice != nullptr ? projected_slice->delay : 0U;
    const auto projected_rejection = projected != nullptr
        ? projected->rejection
        : projected_slice != nullptr ? projected_slice->rejection : 0U;
    if (projected_write
        && ((projected_mode != ProjectedDelayMode::transport
                && projected_mode != ProjectedDelayMode::inertial)
            || (projected_mode == ProjectedDelayMode::inertial
                && projected_rejection > projected_delay))) {
        return std::nullopt;
    }

    const auto target_width = signals[signal_id].initial_value.width();
    const auto& region = program.driver_regions().front();
    if (whole != nullptr || projected != nullptr) {
        if (load->value.width() != target_width
            || region.signal != signal_id || !region.whole
            || region.offset != 0U || region.width != 0U) {
            return std::nullopt;
        }
    } else {
        if (slice != nullptr
            && register_value_kinds.front() != ValueKind::logic4) {
            return std::nullopt;
        }
        const auto offset = slice != nullptr
            ? slice->offset : projected_slice->offset;
        if (offset > target_width
            || load->value.width() > target_width - offset
            || region.signal != signal_id || region.whole
            || region.offset != offset
            || region.width != load->value.width()) {
            return std::nullopt;
        }
    }

    ConstantDriverStartupEntry result;
    result.id = id;
    result.signal = signal_id;
    result.offset = slice != nullptr
        ? slice->offset
        : projected_slice != nullptr ? projected_slice->offset : 0U;
    result.slice = slice != nullptr || projected_slice != nullptr;
    result.projected = projected_write;
    result.update_domain = projected_write
        ? SignalUpdateDomain::generic : domain;
    if (projected_write) {
        result.projected_mode = projected_mode;
        result.projected_delay = projected_delay;
        result.projected_rejection = projected_rejection;
    }
    return result;
}

void Interpreter::start_for_restore()
{
    if (impl_->started) {
        return;
    }
    impl_->start_restoring = true;
    try {
        start();
    } catch (...) {
        impl_->start_restoring = false;
        throw;
    }
    impl_->start_restoring = false;
}

void Interpreter::set_start_of_simulation_hook(std::function<void()> hook)
{
    impl_->start_of_simulation_hook = std::move(hook);
}

void Interpreter::set_initialized_hook(std::function<void()> hook)
{
    impl_->initialized_hook = std::move(hook);
}

void Interpreter::start()
try {
    if (impl_->validation_only) {
        throw std::logic_error(
            "cannot start a validation-only SimIR interpreter");
    }
    if (impl_->started) {
        if (impl_->hold_time_zero && !impl_->start_in_progress) {
            // The held time-zero processes start now.
            impl_->hold_time_zero = false;
            if (impl_->static_kernel) {
                impl_->static_kernel->release_time_zero_hold();
            }
            queue_time_zero_processes(impl_->held_prearmed_static_waits);
            impl_->held_prearmed_static_waits.clear();
            if (impl_->static_kernel) {
                // The members the release started run in the kernel's next
                // activation.
                for (ProcessId id = 0U; id < impl_->processes.size(); ++id) {
                    if (impl_->static_kernel->is_host(id)) {
                        impl_->queue_at(id, impl_->scheduler.now(), true);
                    }
                }
            }
        }
        return;
    }
    if (impl_->start_in_progress) {
        throw std::logic_error {
            "SimIR interpreter startup cannot be reentered"
        };
    }
    if (impl_->package_static_startup_actions_entered) {
        throw std::logic_error {
            "SimIR startup cannot be retried after package startup actions ran"
        };
    }
    struct StartAttemptGuard {
        bool& active;
        ~StartAttemptGuard() { active = false; }
    };
    impl_->start_in_progress = true;
    const StartAttemptGuard start_attempt_guard { impl_->start_in_progress };
    // Aggregate registration validates complete proxy families; sparse
    // element-only alias maps remain supported. Promote retained aggregate
    // authority before any process can observe the simulation state.
    impl_->promote_all_container_alias_authorities();
    const auto selected_signal_count = static_cast<std::size_t>(
        std::ranges::count_if(
            impl_->signal_selection_histories,
            [](const auto& histories) { return !histories.empty(); }));
    if (selected_signal_count != 0U) {
        impl_->signal_selection_pending_transaction_signals.reserve(
            selected_signal_count);
    }
    impl_->rebuild_static_fanout();
    impl_->build_native_signal_dependency_masks();
    impl_->build_native_signal_publication_shape_certificate();
    impl_->build_direct_signal_read_capabilities();
    if (impl_->direct_signal_read_owner_token == 0U) {
        impl_->direct_signal_read_owner_token
            = allocate_direct_signal_read_owner_token();
    }
    // Complete sampled-history preallocation before start becomes committed,
    // so an allocation failure can be retried without a partially started run.
    impl_->prepare_systemverilog_update_pool();
    // The cold process sidecars now own every template reference. Drop the
    // startup interning buckets before entering the execution lifecycle.
    impl_->process_program_templates.clear();
    // Cohort and scheduler setup may retain references to individual state
    // fields. Publish initial records through their address-stable owner
    // before creating any such bindings.
    impl_->processes.freeze_initial_storage();
    struct PackageStartupAction {
        std::uint64_t order { };
        ProcessId process { std::numeric_limits<ProcessId>::max() };
    };
    std::vector<PackageStartupAction> package_startup_actions;
    package_startup_actions.reserve(impl_->processes.size());
    // A static kernel member's startup action is the kernel's: the kernel
    // lists its package static initializers (the host's own program is the
    // kernel's stub).
    const auto kernel_member = [&](const ProcessId id) {
        return impl_->static_kernel && id < impl_->fusion_dormant_process.size()
            && impl_->fusion_dormant_process[id] != 0U;
    };
    if (impl_->static_kernel) {
        for (const auto& member : impl_->static_kernel->startup_members()) {
            package_startup_actions.push_back({ member.order, member.process });
        }
    }
    for (ProcessId id = 0U; id < impl_->processes.size(); ++id) {
        if (kernel_member(id)) {
            continue;
        }
        const auto program = impl_->processes.program_view(id);
        if (startup_initializer_phase(program.startup_phase())) {
            if (impl_->processes.is_compact_constant(id)) {
                throw std::logic_error {
                    "package static initializer was compacted as a scheduled write"
                };
            }
            package_startup_actions.push_back({ program.startup_order(), id });
        }
    }
    std::ranges::sort(package_startup_actions, [](const auto& left,
                                                  const auto& right) {
        return left.order < right.order;
    });
    for (std::size_t index = 1U;
         index < package_startup_actions.size();
         ++index) {
        if (package_startup_actions[index - 1U].order
            == package_startup_actions[index].order) {
            throw std::logic_error {
                "package static startup action order is not unique"
            };
        }
    }
    if (!package_startup_actions.empty()) {
        impl_->package_static_startup_signal_processes.assign(
            impl_->signals.size(), std::numeric_limits<ProcessId>::max());
    }
    if (!package_startup_actions.empty() && impl_->scheduler.has_pending()) {
        throw std::logic_error {
            "package static initialization started with pending scheduler work"
        };
    }
    // A restore runs no package static initializer (they may print or call
    // out): the restored signal values and containers hold their results.
    if (impl_->start_restoring) {
        package_startup_actions.clear();
    }
    for (const auto& action : package_startup_actions) {
        if (impl_->scheduler.has_pending() || impl_->stopped_by_design) {
            throw std::logic_error {
                "package static initialization encountered deferred startup work"
            };
        }
        impl_->package_static_startup_actions_entered = true;
        impl_->package_static_initialization_active = true;
        const auto id = action.process;
        const auto program = impl_->processes.program_view(id);
        for (const auto& region : program.driver_regions()) {
            if (region.signal >= impl_->signals.size()) {
                impl_->package_static_initialization_active = false;
                throw std::logic_error {
                    "package static initializer has an invalid write signal"
                };
            }
            impl_->package_static_startup_signal_processes[
                region.signal] = id;
        }
        impl_->package_static_initialization_process = id;
        try {
            if (kernel_member(id)) {
                impl_->static_kernel->run_startup_member(id);
            } else if (impl_->static_kernel_hosts(id)) {
                // Hosted tier: the kernel runs the initializer (S25).
                impl_->static_kernel->execute_hosted_startup(id);
            } else {
                impl_->execute(id);
            }
        } catch (...) {
            impl_->package_static_initialization_active = false;
            impl_->package_static_initialization_process
                = std::numeric_limits<ProcessId>::max();
            throw;
        }
        impl_->package_static_initialization_process
            = std::numeric_limits<ProcessId>::max();
        impl_->package_static_initialization_active = false;
        if (!kernel_member(action.process)) {
            const auto& process = impl_->get_process(action.process);
            if (!process.halted || process.suspended
                || process.status != ProcessStatus::finished) {
                throw std::logic_error {
                    "package static initializer did not finish synchronously"
                };
            }
        }
        if (impl_->scheduler.has_pending() || impl_->stopped_by_design) {
            throw std::logic_error {
                "package static startup action created deferred work"
            };
        }
    }
    // A static variable's declaration initializer is static initialization
    // too: it runs before any initial or always procedure starts (IEEE
    // 1800-2023 6.8, 10.5), after the package variables, in process order.
    // The kernel runs its own (its members and hosted processes, in its
    // first activation). A restore runs none: the restored values hold
    // their results.
    // Their writes are initialization, no transaction and no event
    // (settle_declaration_initializer_write; owner 11-15).
    if (!impl_->start_restoring) {
        const auto previous = std::exchange(
            impl_->declaration_initialization_active, true);
        try {
            for (ProcessId id = 0; id < impl_->processes.size(); ++id) {
                if (kernel_member(id) || impl_->static_kernel_hosts(id)) {
                    continue;
                }
                const auto program = impl_->processes.program_view(id);
                if (program.startup_phase()
                        != ProcessStartupPhase::declaration_initializer
                    || !program.initialize() || program.final()) {
                    continue;
                }
                impl_->execute(id);
            }
        } catch (...) {
            impl_->declaration_initialization_active = previous;
            throw;
        }
        impl_->declaration_initialization_active = previous;
    }
    // Static initialization is complete: the start of simulation is the
    // beginning of the time-zero cycle (IEEE 1800-2023 38.36.3, 6.21, 10.5).
    if (!impl_->start_restoring && impl_->start_of_simulation_hook) {
        impl_->start_of_simulation_hook();
    }
    // Give the heap that elaboration, initialization and the start callbacks
    // freed back to the system now, and keep what the run frees for reuse: the
    // resident size then does not drop at an arbitrary point of the run, so a
    // foreign library that measures its own memory use sees a steady baseline.
    support::settle_heap_for_run();
    // The startup assignments above establish the simulation baseline. Build
    // active runtime inventories and sampled defaults only after that baseline
    // is final, before ordinary time-zero processes are prearmed or queued.
    // Reserve the static-cohort scratch before simulation can run a cohort.
    impl_->cohort_overflow_contexts.reserve(impl_->processes.size());
    impl_->cohort_overflow_entries.reserve(impl_->processes.size());
    if (impl_->requires_sampled_values) {
        if (impl_->sampled_value_dependency_mask.size()
            != impl_->signals.size()) {
            impl_->sampled_value_dependencies_unknown = true;
        }
        impl_->sampled_defaults.resize(impl_->signals.size());
        impl_->sampled_values.resize(impl_->signals.size());
        for (std::size_t signal = 0U;
             signal < impl_->signals.size();
             ++signal) {
            if (!impl_->sampled_value_dependencies_unknown
                && impl_->sampled_value_dependency_mask[signal] == 0U) {
                continue;
            }
            // Aggregate aliases keep authoritative current state in their
            // retained projection rather than the proxy Signal object.
            const auto& initial_value = impl_->logical_signal_value(
                static_cast<SignalId>(signal));
            impl_->sampled_defaults[signal]
                = initial_value;
            impl_->sampled_values[signal]
                = initial_value;
        }
        impl_->build_sampled_history_clock_index();
        impl_->refresh_sampled_value_words();
    }
    impl_->started = true;
    impl_->initialize_vhdl_resolutions();
    // Switch networks are solved when a member's drivers change; implicit
    // drivers such as supply nets never change, so solve every network once.
    impl_->refresh_switch_network();
    if (!impl_->start_restoring) {
        if (impl_->static_kernel) {
            impl_->static_kernel->publish_initialized_values();
        }
        if (impl_->initialized_hook) {
            impl_->initialized_hook();
        }
    }
    for (const auto& entry : impl_->startup_write_body_caches) {
        entry.second->release_registration_identity();
    }
    impl_->startup_write_body_caches.clear();
    impl_->operation_body_kinds.clear();
    if (impl_->native_process_count_profile_enabled) {
        impl_->native_process_resume_counts.assign(
            impl_->processes.size(), std::uint64_t { });
        impl_->native_process_single_resume_counts.assign(
            impl_->processes.size(), std::uint64_t { });
        impl_->native_process_single_static_wait_counts.assign(
            impl_->processes.size(), std::uint64_t { });
        impl_->native_process_cohort_resume_counts.assign(
            impl_->processes.size(), std::uint64_t { });
        impl_->native_process_cohort_static_wait_counts.assign(
            impl_->processes.size(), std::uint64_t { });
        impl_->native_process_word_fanout_ready_counts.assign(
            impl_->processes.size(), std::uint64_t { });
        impl_->native_process_static_trigger_counts.assign(
            impl_->processes.size(), { });
        impl_->native_process_single_wave_processes.clear();
        impl_->native_process_single_wave_offsets.clear();
        impl_->native_process_single_wave_identity.reset();
    }
    if (impl_->profile_static_cohorts_enabled) {
        std::vector<std::size_t> cohorts;
        for (std::size_t index = 0;
            index < impl_->static_sensitivity_cohorts.size(); ++index) {
            if (impl_->static_sensitivity_cohorts[index].members.size() > 1U) {
                cohorts.push_back(index);
            }
        }
        std::ranges::sort(cohorts, [&](const auto left, const auto right) {
            return impl_->static_sensitivity_cohorts[left].members.size()
                > impl_->static_sensitivity_cohorts[right].members.size();
        });
        std::size_t grouped_processes { };
        for (const auto cohort : cohorts) {
            grouped_processes += impl_->static_sensitivity_cohorts[cohort].members.size();
        }
        std::cerr << "fsim-profile: static-cohorts cohorts=" << cohorts.size()
                  << " processes=" << grouped_processes << '\n';
        for (const auto cohort : cohorts | std::views::take(20U)) {
            const auto& members
                = impl_->static_sensitivity_cohorts[cohort].members;
            const auto first = impl_->processes.program_view(members.front());
            std::cerr << "  size=" << members.size()
                      << " sensitivity=" << first.static_sensitivity().size()
                      << " first=" << first.name() << '\n';
        }
    }
    if (impl_->start_restoring) {
        // The tables a restore fills are built; the saved processes, waits
        // and pending events replace the time-zero arming below.
        return;
    }
    std::vector<bool> prearmed_static_waits(
        impl_->processes.size(), false);
    // Inert static kernel members are never initialized on the host.
    const auto inert = [&](const ProcessId id) {
        return impl_->static_kernel
            && id < impl_->fusion_dormant_process.size()
            && impl_->fusion_dormant_process[id] == 1U;
    };
    // The kernel's first activation runs its time-zero processes (and a VHDL
    // kernel's initialization, S25a): it is queued for the first delta like
    // every process's first run, whose changes the reference evaluator
    // reports in that delta (IEEE 1800-2023 4.5, 4.7; IEEE 1076-2019
    // 14.7.5.2), so start() itself counts no delta. Every static wait is
    // armed in start() before any of them runs. A reset's twin queues it
    // likewise (D.8), and under the debugger it runs where the debugger can
    // stop it (F-BF-K-T0DELTA: a kernel whose host stub has boundary inputs
    // ran it here, reporting time-zero changes in delta 0). Holding time
    // zero, the hold below queues it.
    for (ProcessId id = 0; id < impl_->processes.size(); ++id) {
        if (inert(id)) {
            continue;
        }
        const auto program = impl_->processes.program_view(id);
        if (program.startup_phase()
            != ProcessStartupPhase::ordinary) {
            continue;
        }
        if (!program.initialize() || program.final()
            || program.static_sensitivity().empty()
            || program.operations().empty()
            || !operation_holds<WaitSensitivity>(
                std::as_const(program.operations()).front())) {
            continue;
        }
        if (impl_->processes.is_compact_constant(id)) {
            continue;
        }
        if (impl_->static_kernel
            && id < impl_->fusion_dormant_process.size()
            && impl_->fusion_dormant_process[id] == 2U) {
            // The kernel's first activation is the initialization of the
            // design (IEEE 1076-2019 14.7.5.2), with the hosted VHDL
            // processes' initial runs: it is queued for the first delta
            // below like them, not run here. Run here, its rounds would
            // count start() as a delta and its threads would run one delta
            // ahead of the host's updates.
            continue;
        } else if (impl_->static_kernel_hosts(id)) {
            impl_->static_kernel->execute_hosted_startup(id);
        } else {
            impl_->execute(id);
        }
        prearmed_static_waits[id] = true;
    }
    if (impl_->hold_time_zero) {
        // The next start() queues the time-zero processes. The kernel's own
        // first activation is queued now: it initializes the kernel, arms
        // the service members and runs the hosted ones, and starts none of
        // the design's members (release_time_zero_hold).
        if (impl_->static_kernel) {
            for (ProcessId id = 0U; id < impl_->processes.size(); ++id) {
                if (impl_->static_kernel->is_host(id)
                    && !prearmed_static_waits[id]) {
                    impl_->queue_at(id, impl_->scheduler.now(), true);
                }
            }
        }
        impl_->held_prearmed_static_waits = std::move(prearmed_static_waits);
        return;
    }
    queue_time_zero_processes(prearmed_static_waits);
} catch (InterpreterError& error) {
    // The calls active in the failing process go with the error
    // (statement_source, F-K-V178).
    impl_->attach_call_sites(error);
    throw;
}

void Interpreter::start_holding_time_zero()
{
    if (impl_->started) {
        return;
    }
    impl_->hold_time_zero = true;
    if (impl_->static_kernel) {
        impl_->static_kernel->hold_time_zero();
    }
    start();
}

void Interpreter::queue_time_zero_processes(
    const std::vector<bool>& prearmed_static_waits)
{
    // Inert static kernel members are never initialized on the host.
    const auto inert = [&](const ProcessId id) {
        return impl_->static_kernel
            && id < impl_->fusion_dormant_process.size()
            && impl_->fusion_dormant_process[id] == 1U;
    };
    // A SystemVerilog process that waits only on time and reads a settling
    // signal starts one delta after the other processes, so time-zero
    // continuous assignments and event controls settle before it reads them
    // (the order within the active region is unspecified, IEEE 1800-2017
    // 4.7). The static kernel's threads follow the same rule.
    const auto late_start = systemverilog_late_starters(
        impl_->processes.size(), impl_->signals.size(),
        [&](const std::size_t id) {
            // The kernel's host runs the kernel stub; the rule reads the
            // program it was shaped from, as the planner does.
            if (impl_->static_kernel) {
                if (const auto* original = impl_->static_kernel->startup_program(
                        static_cast<ProcessId>(id))) {
                    return ProcessProgramView { *original };
                }
            }
            return impl_->processes.program_view(static_cast<ProcessId>(id));
        },
        [&](const std::size_t id) {
            return impl_->processes.is_compact_constant(
                static_cast<ProcessId>(id));
        },
        [&](const std::size_t id) { return inert(static_cast<ProcessId>(id)); },
        [&](const std::size_t signal) {
            return impl_->signals[signal].resolution != ResolutionKind::none;
        },
        [&](const std::size_t id) {
            return id < impl_->static_kernel_event_driven_process.size()
                && impl_->static_kernel_event_driven_process[id] != 0U;
        });
    const auto starts_late = [&](const ProcessId id) {
        return static_cast<bool>(late_start[id]);
    };
    const auto kernel_late = impl_->static_kernel
        ? impl_->static_kernel->first_late_process()
        : std::nullopt;
    for (const bool late : { false, true }) {
        // Processes of the after_procedures phase start once every other
        // ordinary process of time zero has been queued.
        for (const auto phase : { ProcessStartupPhase::ordinary,
                 ProcessStartupPhase::after_procedures }) {
            for (ProcessId id = 0; id < impl_->processes.size(); ++id) {
                if (late && phase == ProcessStartupPhase::ordinary
                    && kernel_late == std::optional { id }) {
                    // The kernel's late members start in its late activation
                    // (start_behavioral).
                    impl_->static_kernel->queue_late_start(id);
                }
                if (inert(id)) {
                    continue;
                }
                const auto program = impl_->processes.program_view(id);
                if (program.startup_phase() != phase) {
                    continue;
                }
                if (!program.initialize() || program.final()
                    || prearmed_static_waits[id]
                    || starts_late(id) != late) {
                    continue;
                }
                if (late) {
                    impl_->queue_next_delta(id);
                } else {
                    impl_->queue_at(id, impl_->scheduler.now(), true);
                }
            }
        }
    }
}

bool Interpreter::package_static_initialization_active() const noexcept
{
    return impl_->package_static_initialization_active;
}

RunResult Interpreter::run(std::optional<SimulationTick> until)
try {
    impl_->simulator_status.reset();
    start();
    auto ordinary = impl_->scheduler.run(until);
    if (ordinary.status == RunStatus::stopped) {
        // In a time step the kernel ran ahead, the delta that stopped.
        ordinary.delta = std::max(ordinary.delta, impl_->current_delta());
    }
    ordinary.simulator_status = impl_->simulator_status;
    const bool design_stop = ordinary.status == RunStatus::stopped
        && impl_->stopped_by_design;
    if (impl_->finals_ran
        || (ordinary.status != RunStatus::completed
            && !design_stop)) {
        return ordinary;
    }

    impl_->finals_ran = true;
    if (design_stop) {
        impl_->scheduler.discard_pending();
        impl_->scheduler.clear_stop();
    }
    if (impl_->static_kernel) {
        // Hosted final blocks are scheduled by the kernel (S25).
        impl_->static_kernel->run_finals(design_stop);
    }
    for (ProcessId id = 0; id < impl_->processes.size(); ++id) {
        // Static kernel members are never final blocks.
        if (impl_->static_kernel && id < impl_->fusion_dormant_process.size()
            && impl_->fusion_dormant_process[id] == 1U) {
            continue;
        }
        if (impl_->static_kernel_hosts(id)) {
            continue;
        }
        if (impl_->processes.program_view(id).final()) {
            impl_->queue_at(id, impl_->scheduler.now());
        }
    }
    if (!impl_->scheduler.has_pending()) {
        if (design_stop) {
            impl_->scheduler.request_stop();
        }
        return ordinary;
    }

    const auto final_result = impl_->scheduler.run();
    ordinary.time = final_result.time;
    ordinary.delta = final_result.delta;
    ordinary.callbacks_executed += final_result.callbacks_executed;
    if (design_stop) {
        ordinary.status = RunStatus::stopped;
        impl_->scheduler.request_stop();
    } else {
        ordinary.status = final_result.status;
    }
    return ordinary;
} catch (InterpreterError& error) {
    // The calls active in the failing process go with the error
    // (statement_source, F-K-V178).
    impl_->attach_call_sites(error);
    throw;
}

RunResult Interpreter::run_host_activation()
try {
    if (!impl_->finals_ran) {
        return impl_->scheduler.run(impl_->scheduler.now());
    }
    // A final activation: the stop a $finish or $stop left is lifted for it
    // and requested again after it.
    const bool stopped = impl_->scheduler.stop_requested();
    impl_->scheduler.clear_stop();
    auto result = impl_->scheduler.run(impl_->scheduler.now());
    if (stopped) {
        impl_->scheduler.request_stop();
    }
    return result;
} catch (InterpreterError& error) {
    // The calls active in the failing process go with the error
    // (statement_source, F-K-V178).
    impl_->attach_call_sites(error);
    throw;
}

RunResult Interpreter::finish()
try {
    start();
    RunResult result {
        RunStatus::stopped,
        impl_->scheduler.now(),
        impl_->current_delta(),
        0,
        std::nullopt,
    };
    if (impl_->finals_ran) {
        impl_->scheduler.request_stop();
        return result;
    }

    impl_->finals_ran = true;
    impl_->scheduler.discard_pending();
    impl_->scheduler.clear_stop();
    if (impl_->static_kernel) {
        impl_->static_kernel->run_finals(true);
    }
    for (ProcessId id = 0; id < impl_->processes.size(); ++id) {
        if (impl_->static_kernel_hosts(id)) {
            continue;
        }
        if (impl_->processes.program_view(id).final()) {
            impl_->queue_at(id, impl_->scheduler.now());
        }
    }
    if (impl_->scheduler.has_pending()) {
        const auto final_result = impl_->scheduler.run();
        result.time = final_result.time;
        result.delta = final_result.delta;
        result.callbacks_executed = final_result.callbacks_executed;
    }
    result.status = RunStatus::stopped;
    impl_->scheduler.request_stop();
    return result;
} catch (InterpreterError& error) {
    // The calls active in the failing process go with the error
    // (statement_source, F-K-V178).
    impl_->attach_call_sites(error);
    throw;
}

void Interpreter::deposit_signal(SignalId signal, PackedLogic4 value,
    const ProcessSchedulingDomain origin_domain)
{
    note_external_signal_write(signal);
    if (!impl_->started) {
        impl_->vhdl_deposited_before_start.insert(signal);
    }
    const auto delayed_before = foreign_net_delay_before(signal);
    const auto width = value.width();
    // A net joined by bidirectional switches takes its value from the whole
    // network, so a deposit there persists as an external driver that the
    // network resolves through to every endpoint (IEEE 1800-2017 38.34).
    if (impl_->switch_network_member(signal)
        && impl_->driven_values[signal].width() == value.width()) {
        impl_->external_driver_slot(signal)
            = impl_->normalize_signal_value(signal, std::move(value));
        impl_->mark_switch_network_dirty(signal);
        impl_->refresh_switch_network();
    } else {
        impl_->commit(signal, std::move(value),
            SignalChangeOrigin { origin_domain, SchedulerPhase::active });
        if (impl_->static_kernel && impl_->started
            && origin_domain == ProcessSchedulingDomain::generic) {
            impl_->static_kernel->host_deposit(signal);
        }
    }
    // A write no source of a group-mode SDF load made reaches its copies
    // after their delay.
    foreign_net_delay_after(
        signal, ForeignNetDelayKind::deposit, delayed_before, 0U, width);
}

void Interpreter::deposit_current_value(
    const SignalId signal, PackedLogic4 value)
{
    note_external_signal_write(signal);
    auto& impl = *impl_;
    impl.require_writable_aggregate_signal(signal);
    if (signal < impl.signal_container_aggregate_aliases.size()
        && impl.signal_container_aggregate_aliases[signal]) {
        // VHPI names VHDL objects only; a SystemVerilog aggregate has no
        // VHDL current value.
        throw std::logic_error {
            "a VHDL current-value deposit names a SystemVerilog aggregate"
        };
    }
    if (impl.driven_values[signal].width() != value.width()) {
        throw std::invalid_argument(
            "VHDL current-value deposit width mismatch (signal "
            + std::to_string(signal) + ")");
    }
    value = impl.normalize_signal_value(signal, std::move(value));
    if (!impl.started) {
        impl.vhdl_values_before_initialization.try_emplace(
            signal, impl.logical_signal_value(signal));
    }
    // An effective-value forced signal keeps its forced value (22.5.2).
    impl.publish_settled(signal, impl.apply_force(signal, std::move(value)));
}

void Interpreter::schedule_host_driver_waveform(const ProcessId process,
    const SignalId signal, const std::vector<ProjectedWaveformValue>& elements,
    const std::optional<std::size_t> offset, const SimulationTick rejection,
    const ProjectedDelayMode mode)
{
    if (process >= impl_->processes.size()) {
        throw std::out_of_range("invalid SimIR process ID");
    }
    note_external_signal_write(signal);
    impl_->schedule_projected_waveform(
        process, signal, elements, offset, rejection, mode, true);
}

std::vector<DriverTransaction> Interpreter::driver_transactions(
    const ProcessId process, const SignalId signal, const std::size_t offset,
    const std::size_t width) const
{
    std::vector<DriverTransaction> result;
    if (process >= impl_->processes.size() || width == 0U) {
        return result;
    }
    const auto current = driver_value(process, signal);
    if (offset + width > current.width()) {
        return result;
    }
    // The pending transactions of a scalar of the range: the host driver's
    // and those of the v4 kernel's projected output waveform of a signal it
    // owns (StaticKernel::projected_pending), in time order.
    const auto kernel_bits = impl_->static_kernel
        ? impl_->static_kernel->projected_pending(process, signal)
        : std::vector<std::vector<StaticKernelProjectedPending>> { };
    // Each pending transaction of a scalar: its time, its value and whether
    // it is a null transaction (a guarded driver's disconnection).
    struct Pending {
        SimulationTick time { };
        Logic9 value { Logic9::x };
        bool null { };
    };
    const auto pending_of = [&](const std::size_t bit) {
        std::vector<Pending> pending;
        const auto found = impl_->projected_drivers.find(
            Impl::ProjectedDriverKey { process, signal,
                static_cast<std::uint32_t>(offset + bit) });
        if (found != impl_->projected_drivers.end()) {
            for (const auto& transaction : found->second.transactions) {
                pending.push_back({ transaction.time, transaction.value,
                    transaction.null != 0U });
            }
        }
        if (offset + bit < kernel_bits.size()) {
            for (const auto& transaction : kernel_bits[offset + bit]) {
                pending.push_back(
                    { transaction.time, transaction.value, transaction.null });
            }
        }
        return pending;
    };
    // The times of the pending transactions of the range's scalars, and the
    // null transactions of the driver (a disconnection of a guarded signal).
    std::set<SimulationTick> times;
    std::set<SimulationTick> nulls;
    for (std::size_t bit = 0U; bit < width; ++bit) {
        for (const auto& transaction : pending_of(bit)) {
            times.insert(transaction.time);
            if (transaction.null) {
                nulls.insert(transaction.time);
            }
        }
    }
    if (const auto found = impl_->vhdl_pending_disconnects.find(
            std::pair { signal, process });
        found != impl_->vhdl_pending_disconnects.end()) {
        nulls.insert(found->second.begin(), found->second.end());
        times.insert(found->second.begin(), found->second.end());
    }
    for (const auto time : times) {
        DriverTransaction transaction;
        transaction.time = time;
        transaction.null = nulls.contains(time);
        PackedLogic4 value = current;
        if (offset != 0U || width != current.width()) {
            value = PackedLogic4(width, Logic4::zero);
            if (current.is_logic9()) {
                for (std::size_t bit = 0U; bit < width; ++bit) {
                    value.set_logic9(bit, current.get_logic9(offset + bit));
                }
            } else {
                for (std::size_t bit = 0U; bit < width; ++bit) {
                    value.set(bit, current.get(offset + bit));
                }
            }
        }
        for (std::size_t bit = 0U; bit < width; ++bit) {
            // The latest transaction of the bit at or before this time.
            std::optional<Logic9> latest;
            for (const auto& pending : pending_of(bit)) {
                if (pending.time <= time) {
                    latest = pending.null ? std::nullopt
                                          : std::optional { pending.value };
                }
            }
            if (!latest) {
                continue;
            }
            if (value.is_logic9()) {
                value.set_logic9(bit, *latest);
            } else {
                value.set(bit, to_logic4(*latest));
            }
        }
        transaction.value = std::move(value);
        result.push_back(std::move(transaction));
    }
    return result;
}

bool Interpreter::disconnect_host_driver(const ProcessId process,
    const SignalId signal, const SimulationTick delay)
{
    if (process >= impl_->processes.size()) {
        throw std::out_of_range("invalid SimIR process ID");
    }
    if (!impl_->vhdl_resolvers.contains(signal)) {
        return false;
    }
    note_external_signal_write(signal);
    impl_->schedule_vhdl_disconnect(process, signal, delay);
    return true;
}

void Interpreter::force_host_driver(const ProcessId process,
    const SignalId signal, PackedLogic4 value, const std::size_t offset,
    const bool propagate)
{
    if (process >= impl_->processes.size()) {
        throw std::out_of_range("invalid SimIR process ID");
    }
    note_external_signal_write(signal);
    if (propagate) {
        impl_->force_slice_from_process(
            process, signal, std::move(value), offset, true, false, true);
    } else {
        impl_->force_driver_slice(process, signal, std::move(value), offset);
    }
}

void Interpreter::deposit_host_driver(const ProcessId process,
    const SignalId signal, PackedLogic4 value, const std::size_t offset)
{
    if (process >= impl_->processes.size()) {
        throw std::out_of_range("invalid SimIR process ID");
    }
    note_external_signal_write(signal);
    // A deposit into a forced driver has no effect (IEEE 1076-2019 22.5.4).
    if (signal < impl_->forced_driver_masks.size()
        && impl_->forced_driver_masks[signal]) {
        const auto mask = impl_->forced_driver_masks[signal]->find(process);
        if (mask != impl_->forced_driver_masks[signal]->end()) {
            const auto& current = impl_->driver_slot(process, signal);
            for (std::size_t bit = 0U; bit < value.width(); ++bit) {
                if (mask->second.get(offset + bit) == Logic4::one) {
                    value.set(bit, current.get(offset + bit));
                }
            }
        }
    }
    impl_->commit_driver_slice(process, signal, std::move(value), offset);
}

void Interpreter::release_host_driver(const ProcessId process,
    const SignalId signal, const std::size_t offset, const std::size_t width)
{
    if (process >= impl_->processes.size()) {
        throw std::out_of_range("invalid SimIR process ID");
    }
    note_external_signal_write(signal);
    impl_->release_driver_slice(process, signal, offset, width);
}

void Interpreter::add_host_driver(const ProcessId process, const SignalId signal)
{
    if (process >= impl_->processes.size()) {
        throw std::out_of_range("invalid SimIR process ID");
    }
    (void)impl_->get_signal(signal);
    auto& impl = *impl_;
    // A dormant region of the placeholder (the foreign architecture's driver
    // of this signal before a program created it, IEEE 1076-2019 20.4.2,
    // 23.6): the first created driver that reuses the placeholder makes it a
    // source, registered as a driver of the design is at start, so the
    // signal resolves with it from now on (14.7.3.2). Its value is the
    // driver default until its first transaction (14.7.2).
    if (const auto dormant = impl.dormant_driver_regions.find({ process, signal });
        dormant != impl.dormant_driver_regions.end()) {
        impl.dormant_driver_regions.erase(dormant);
        const auto program = impl.processes.program_view(process);
        std::vector<Process::DriverRegion> regions;
        for (const auto& region : program.driver_regions()) {
            if (region.signal == signal) {
                regions.push_back(region);
            }
        }
        auto& writer_count = impl.signal_writer_counts[signal];
        if (writer_count != std::numeric_limits<std::uint32_t>::max()) {
            ++writer_count;
        }
        // The writer topology changed after registration: no stable single
        // writer.
        impl.stable_single_writer_processes[signal]
            = std::numeric_limits<ProcessId>::max();
        ++impl.signal_writer_revision;
        if (impl.signal_writer_revision == 0U) {
            throw std::overflow_error {
                "SimIR signal-writer topology revision overflow"
            };
        }
        if (impl.started) {
            impl.prepare_signal_observation(signal);
        }
        impl.register_driver(process, signal, regions, program.drive_strength(),
            { }, false,
            program.scheduling_domain() == ProcessSchedulingDomain::generic
                && !program.language_standard().empty());
        // A user resolution function now takes the placeholder as a source
        // (its run-time-count program served the smaller count).
        if (impl.started && impl.vhdl_resolvers.contains(signal)) {
            impl.queue_vhdl_conversion(signal);
        } else if (impl.started) {
            // Any other resolved signal takes the new source in the cycle's
            // update phase: the driver's default is its first transaction
            // (14.7.2), a zero-delay one staged for the regions it drives.
            const PackedLogic4 initial = impl.driver_slot(process, signal);
            for (const auto& region : regions) {
                if (region.whole) {
                    impl.stage_update(process, signal, initial);
                } else {
                    impl.stage_update_slice(process, signal,
                        initial.extract_bits(region.offset, region.width),
                        region.offset);
                }
            }
        }
    }
    const auto resolver = impl.vhdl_resolvers.find(signal);
    const auto created = impl.vhdl_created_drivers.find(signal);
    const std::size_t created_count
        = created != impl.vhdl_created_drivers.end()
        ? created->second.size()
        : std::size_t { };
    const bool joins = resolver != impl.vhdl_resolvers.end()
        && !resolver->second.drivers.empty()
        && std::ranges::find(resolver->second.drivers, process)
            == resolver->second.drivers.end()
        && (created_count == 0U
            || std::ranges::find(created->second, process)
                == created->second.end());
    if (joins) {
        // A user resolution function takes the created driver as a further
        // source, with the program elaboration built for that count, or its
        // run-time-count program (IEEE 1076-2019 23.6, 14.7.3.2).
        const auto total = resolver->second.drivers.size() + created_count + 1U;
        if ((total >= resolver->second.variants.size()
                || resolver->second.variants[total].process
                    == std::numeric_limits<ProcessId>::max())
            && resolver->second.dynamic_variant() == nullptr) {
            throw std::length_error { "too many drivers created for a "
                                      "signal with a resolution function" };
        }
    }
    // A reset's twin makes the same driver (replay_foreign_structure_onto):
    // the model a reset returns to has every driver the run has, each back
    // at its initial contents (IEEE 1076-2019 20.9 c).
    if (!impl.replaying_plan) {
        Impl::PlanStep step;
        step.kind = Impl::PlanStep::Kind::foreign_driver;
        step.after_start = impl.started;
        step.foreign_owner = process;
        step.signals.push_back(signal);
        impl.plan_journal.push_back(std::move(step));
    }
    (void)impl.driver_slot(process, signal);
    if (!joins) {
        return;
    }
    impl.vhdl_created_drivers[signal].push_back(process);
    if (impl.started) {
        // The new source holds the driver default until its first
        // transaction (IEEE 1076-2019 14.7.2); the signal resolves again.
        impl.queue_vhdl_conversion(signal);
    }
}

ProcessId Interpreter::add_foreign_driver_owner(const ProcessId model)
{
    auto& impl = *impl_;
    if (model >= impl.processes.size()) {
        throw std::out_of_range("invalid SimIR process ID");
    }
    const auto id = static_cast<ProcessId>(impl.processes.size());
    if (static_cast<std::size_t>(id) != impl.processes.size()) {
        throw std::length_error { "too many dynamic SimIR processes" };
    }
    if (impl.next_process_generation == 0) {
        throw std::overflow_error { "SimIR process generation overflow" };
    }
    auto& source = impl.processes.promote_state(model);
    // As a fork child joins the table at run time: the owner shares the
    // placeholder's program and waits for nothing, so it never runs.
    Impl::ProcessState owner;
    owner.generation = impl.next_process_generation++;
    owner.id = id;
    owner.cold().inherit_driver_owner_program(source.cold(), model, id);
    owner.cold().design_process = source.cold().design_process;
    owner.execution_phase = source.execution_phase;
    owner.static_trigger_mask = 0U;
    owner.status = ProcessStatus::waiting;
    impl.processes.push_back(std::move(owner));
    impl.processes.random_state(id) = impl.static_process_random_state(id);
    impl.static_kernel_adopt_fork_child(model, id);
    // A reset's twin makes the same owner with the same id
    // (replay_foreign_structure_onto; IEEE 1076-2019 20.9).
    if (!impl.replaying_plan) {
        Impl::PlanStep step;
        step.kind = Impl::PlanStep::Kind::foreign_driver_owner;
        step.after_start = impl.started;
        step.foreign_model = model;
        step.foreign_owner = id;
        impl.plan_journal.push_back(std::move(step));
    }
    return id;
}

void Interpreter::deposit_scalar_signal(
    const SignalId signal,
    const SystemVerilogScalarValue value)
{
    const auto& stored = impl_->get_signal(signal);
    if (stored.systemverilog_scalar != value.kind) {
        throw std::invalid_argument { "SimIR scalar signal kind mismatch" };
    }
    const auto encoded = encode_systemverilog_scalar_payload(value);
    if (!encoded) {
        throw std::invalid_argument { "invalid SimIR scalar signal value" };
    }
    deposit_signal(signal, encoded.value);
}

void Interpreter::force_signal(SignalId signal, PackedLogic4 value,
    const ProcessSchedulingDomain origin_domain)
{
    if (impl_->package_static_initialization_active) {
        throw std::logic_error {
            "package static startup cannot force a signal"
        };
    }
    const auto width = impl_->get_signal(signal).initial_value.width();
    if (width != value.width()) {
        throw std::invalid_argument("SimIR signal force width mismatch");
    }
    note_external_signal_write(signal);
    const auto delayed_before = foreign_net_delay_before(signal);
    impl_->force_slice(signal, std::move(value), 0,
        SignalChangeOrigin { origin_domain, SchedulerPhase::active });
    foreign_net_delay_after(
        signal, ForeignNetDelayKind::force, delayed_before, 0U, width);
}

void Interpreter::force_scalar_signal(
    const SignalId signal,
    const SystemVerilogScalarValue value)
{
    const auto& stored = impl_->get_signal(signal);
    if (stored.systemverilog_scalar != value.kind) {
        throw std::invalid_argument { "SimIR scalar signal kind mismatch" };
    }
    const auto encoded = encode_systemverilog_scalar_payload(value);
    if (!encoded) {
        throw std::invalid_argument { "invalid SimIR scalar signal value" };
    }
    force_signal(signal, encoded.value);
}

void Interpreter::release_signal(SignalId signal,
    const ProcessSchedulingDomain origin_domain)
{
    if (impl_->package_static_initialization_active) {
        throw std::logic_error {
            "package static startup cannot release a signal force"
        };
    }
    const auto width = impl_->get_signal(signal).initial_value.width();
    note_external_signal_write(signal);
    const auto delayed_before = foreign_net_delay_before(signal);
    impl_->release_slice(signal, 0, width,
        SignalChangeOrigin { origin_domain, SchedulerPhase::active });
    foreign_net_delay_after(
        signal, ForeignNetDelayKind::release, delayed_before, 0U, width);
}

void Interpreter::assign_signal(SignalId signal, PackedLogic4 value,
    const ProcessSchedulingDomain origin_domain)
{
    if (impl_->package_static_initialization_active) {
        throw std::logic_error {
            "package static startup cannot assign a signal"
        };
    }
    const auto width = impl_->get_signal(signal).initial_value.width();
    if (width != value.width()) {
        throw std::invalid_argument("SimIR signal assign width mismatch");
    }
    note_external_signal_write(signal);
    impl_->assign_slice(signal, std::move(value), 0,
        SignalChangeOrigin { origin_domain, SchedulerPhase::active });
}

void Interpreter::deassign_signal(SignalId signal,
    const ProcessSchedulingDomain origin_domain)
{
    if (impl_->package_static_initialization_active) {
        throw std::logic_error {
            "package static startup cannot deassign a signal"
        };
    }
    const auto width = impl_->get_signal(signal).initial_value.width();
    note_external_signal_write(signal);
    impl_->deassign_slice(signal, 0, width,
        SignalChangeOrigin { origin_domain, SchedulerPhase::active });
    // The assigned value stays as the stored one (IEEE 1364-2005 9.3.1). The
    // visible value need not change, so no host commit imports it: a
    // kernel-owned register's slot, which kept the procedural writes the
    // assign hid, takes it here.
    impl_->import_static_kernel_write(signal,
        SignalChangeOrigin { origin_domain, SchedulerPhase::active });
}

void Interpreter::force_signal_slice(
    const SignalId signal,
    PackedLogic4 value,
    const std::size_t offset)
{
    if (impl_->package_static_initialization_active) {
        throw std::logic_error {
            "package static startup cannot force a signal slice"
        };
    }
    note_external_signal_write(signal);
    const auto delayed_before = foreign_net_delay_before(signal);
    const auto width = value.width();
    impl_->force_slice(signal, std::move(value), offset);
    foreign_net_delay_after(
        signal, ForeignNetDelayKind::force, delayed_before, offset, width);
}

void Interpreter::release_signal_slice(
    const SignalId signal,
    const std::size_t offset,
    const std::size_t width)
{
    if (impl_->package_static_initialization_active) {
        throw std::logic_error {
            "package static startup cannot release a signal slice force"
        };
    }
    note_external_signal_write(signal);
    const auto delayed_before = foreign_net_delay_before(signal);
    impl_->release_slice(signal, offset, width);
    foreign_net_delay_after(
        signal, ForeignNetDelayKind::release, delayed_before, offset, width);
}

bool Interpreter::signal_is_forced(const SignalId signal) const
{
    (void)impl_->get_signal(signal);
    // A force (IEEE 1364-2005 9.3.2) only; bits held by a procedural
    // continuous assign alone are not forced (9.3.1).
    return impl_->signal_override_query(signal, Impl::OverrideKind::forced);
}

bool Interpreter::signal_is_assigned(const SignalId signal) const
{
    (void)impl_->get_signal(signal);
    return impl_->signal_override_query(signal, Impl::OverrideKind::assigned);
}

bool Interpreter::signal_has_override(const SignalId signal) const
{
    (void)impl_->get_signal(signal);
    return impl_->signal_override_query(signal, Impl::OverrideKind::any);
}

void Interpreter::schedule_signal_at(SignalId signal, PackedLogic4 value,
    SimulationTick time, StableOrder order)
{
    if (impl_->package_static_initialization_active) {
        throw std::logic_error {
            "package static startup cannot schedule a signal write"
        };
    }
    impl_->require_writable_aggregate_signal(signal);
    // Validate eagerly so a malformed drive does not fail much later.
    if (impl_->get_signal(signal).initial_value.width() != value.width()) {
        throw std::invalid_argument(
            "SimIR signal assignment width mismatch (signal "
            + std::to_string(signal) + " has width "
            + std::to_string(impl_->get_signal(signal).initial_value.width())
            + ", value has width " + std::to_string(value.width()) + ")");
    }
    note_external_signal_write(signal);
    // A closure of the embedding program: a run-state save refuses while it
    // is pending (FSIM-SAVE-0004).
    impl_->scheduler.schedule_at(
        time, SchedulerPhase::update, order,
        host_closure_task("Interpreter::schedule_signal_at",
            [state = impl_.get(), signal, value = std::move(value)](
                Scheduler&) mutable {
                state->stage_update(signal, std::move(value));
            }));
}

void Interpreter::schedule_scalar_signal_at(
    const SignalId signal,
    const SystemVerilogScalarValue value,
    const SimulationTick time,
    const StableOrder order)
{
    const auto& stored = impl_->get_signal(signal);
    if (stored.systemverilog_scalar != value.kind) {
        throw std::invalid_argument { "SimIR scalar signal kind mismatch" };
    }
    const auto encoded = encode_systemverilog_scalar_payload(value);
    if (!encoded) {
        throw std::invalid_argument { "invalid SimIR scalar signal value" };
    }
    schedule_signal_at(signal, encoded.value, time, order);
}

void Interpreter::schedule_signal_after(SignalId signal, PackedLogic4 value,
    SimulationTick delay,
    StableOrder order)
{
    if (impl_->package_static_initialization_active) {
        throw std::logic_error {
            "package static startup cannot schedule a signal write"
        };
    }
    if (delay > std::numeric_limits<SimulationTick>::max() - impl_->scheduler.now()) {
        throw std::overflow_error("simulation time overflow scheduling signal");
    }
    schedule_signal_at(signal, std::move(value), impl_->scheduler.now() + delay,
        order);
}

void Interpreter::schedule_scalar_signal_after(
    const SignalId signal,
    const SystemVerilogScalarValue value,
    const SimulationTick delay,
    const StableOrder order)
{
    if (delay
        > std::numeric_limits<SimulationTick>::max()
            - impl_->scheduler.now()) {
        throw std::overflow_error { "simulation time overflow scheduling signal" };
    }
    schedule_scalar_signal_at(
        signal, value, impl_->scheduler.now() + delay, order);
}

const PackedLogic4& Interpreter::signal_value(SignalId signal) const
{
    impl_->expose_signal_value_reference(signal);
    (void)impl_->get_signal(signal);
    if (signal < impl_->signal_container_aggregate_aliases.size()
        && impl_->signal_container_aggregate_aliases[signal]) {
        return impl_->aggregate_signal_current_value(signal);
    }
    return impl_->get_signal(signal).initial_value;
}

PackedLogic4 Interpreter::signal_value_snapshot(const SignalId signal) const
{
    impl_->prepare_signal_observation(signal);
    if (signal < impl_->signal_container_aggregate_aliases.size()
        && impl_->signal_container_aggregate_aliases[signal]) {
        return impl_->aggregate_signal_current_value(signal);
    }
    return impl_->get_signal(signal).initial_value;
}

const PackedLogic4& Interpreter::stored_signal_value(
    const SignalId signal) const
{
    impl_->expose_signal_value_reference(signal);
    (void)impl_->get_signal(signal);
    if (signal < impl_->signal_container_aggregate_aliases.size()
        && impl_->signal_container_aggregate_aliases[signal]) {
        const auto object
            = *impl_->signal_container_aggregate_aliases[signal];
        auto& projection
            = *impl_->aggregate_signal_stored_projection.at(signal);
        const auto revision
            = impl_->container_aggregate_stored_revisions.at(object);
        if (impl_->aggregate_signal_stored_projection_revisions[signal]
            != revision) {
            const auto& value
                = impl_->get_container_object(object).initial_value;
            const auto& aliases
                = impl_->container_element_signal_aliases.at(object);
            const auto width = value.type.element_width;
            const auto count = value.elements.size();
            for (std::size_t ordinal = 0U; ordinal < count; ++ordinal) {
                const auto leaf = aliases[ordinal]->signal;
                projection.insert_bits(
                    impl_->driven_values.at(leaf),
                    (count - ordinal - 1U) * width);
            }
            impl_->aggregate_signal_stored_projection_revisions[signal]
                = revision;
        }
        return projection;
    }
    return impl_->driven_values.at(signal);
}

PackedLogic4 Interpreter::stored_signal_value_snapshot(
    const SignalId signal) const
{
    impl_->prepare_signal_observation(signal);
    if (signal < impl_->signal_container_aggregate_aliases.size()
        && impl_->signal_container_aggregate_aliases[signal]) {
        const auto object
            = *impl_->signal_container_aggregate_aliases[signal];
        auto& projection
            = *impl_->aggregate_signal_stored_projection.at(signal);
        const auto revision
            = impl_->container_aggregate_stored_revisions.at(object);
        if (impl_->aggregate_signal_stored_projection_revisions[signal]
            != revision) {
            const auto& value
                = impl_->get_container_object(object).initial_value;
            const auto& aliases
                = impl_->container_element_signal_aliases.at(object);
            const auto width = value.type.element_width;
            const auto count = value.elements.size();
            for (std::size_t ordinal = 0U; ordinal < count; ++ordinal) {
                const auto leaf = aliases[ordinal]->signal;
                projection.insert_bits(
                    impl_->driven_values.at(leaf),
                    (count - ordinal - 1U) * width);
            }
            impl_->aggregate_signal_stored_projection_revisions[signal]
                = revision;
        }
        return projection;
    }
    return impl_->driven_values.at(signal);
}

SystemVerilogScalarValue Interpreter::scalar_signal_value(
    const SignalId signal) const
{
    impl_->prepare_signal_observation(signal);
    const auto& stored = impl_->get_signal(signal);
    const auto decoded = decode_systemverilog_scalar_payload(
        stored.initial_value, stored.systemverilog_scalar);
    if (!decoded) {
        throw std::logic_error { "SimIR signal is not a valid scalar value" };
    }
    return decoded.value;
}

std::vector<SystemVerilogScalarSignalSnapshot>
Interpreter::scalar_signal_snapshots() const
{
    std::vector<SystemVerilogScalarSignalSnapshot> result;
    for (std::size_t index = 0; index < impl_->signals.size(); ++index) {
        const auto signal = static_cast<SignalId>(index);
        const auto& stored = impl_->signals[index];
        if (stored.systemverilog_scalar == SystemVerilogScalarKind::None) {
            continue;
        }
        // A time variable is a 4-state integral (IEEE 1800-2023 6.11.1):
        // while it holds x or z bits it has no scalar value, and its bits
        // are read with signal_value.
        impl_->prepare_signal_observation(signal);
        const auto decoded = decode_systemverilog_scalar_payload(
            impl_->get_signal(signal).initial_value,
            stored.systemverilog_scalar);
        if (decoded.error == SystemVerilogScalarError::UnknownValue
            && stored.systemverilog_scalar == SystemVerilogScalarKind::Time) {
            continue;
        }
        if (!decoded) {
            throw std::logic_error {
                "SimIR signal is not a valid scalar value"
            };
        }
        result.push_back({ signal,
            impl_->get_signal_cold(signal).name,
            decoded.value });
    }
    return result;
}

const std::string& Interpreter::string_object_value(
    const StringObjectId object) const
{
    return impl_->string_object_storage(object);
}

void Interpreter::Impl::initialize_package_static_string_object(
    const StringObjectId object_id,
    const std::string_view value,
    const std::optional<ProcessId> process)
{
    const bool in_range = object_id < string_objects.size();
    require_package_static_write("string", in_range,
        in_range ? string_objects[object_id].package_owner_id : 0U,
        object_id, process, false);
    if (value.size() > maximum_string_bytes) {
        throw std::length_error {
            "SimIR string object exceeds byte limit"
        };
    }
    (void)systemverilog_string_length(value);
    string_objects[object_id].initial_value = value;
}

void Interpreter::deposit_string_object(
    const StringObjectId object,
    const std::string_view value)
{
    if (impl_->package_static_initialization_active) {
        impl_->initialize_package_static_string_object(object, value);
        return;
    }
    if (value.size() > maximum_string_bytes) {
        throw std::length_error {
            "SimIR string object exceeds byte limit"
        };
    }
    (void)systemverilog_string_length(value);
    auto& storage = impl_->string_object_storage(object);
    if (storage == value) {
        return;
    }
    storage = value;
    // Its waiters wait on its change signal (IEEE 1800-2023 38.34). A
    // kernel-owned change signal's value is the kernel's: the host's stored
    // copy is not kept, so toggling it would write the same value again.
    if (const auto signal = impl_->string_objects[object].change_signal) {
        auto toggled = kernel_signal_value(*signal).value_or(
            impl_->get_signal(*signal).initial_value);
        toggled.set(0U,
            toggled.get(0U) == Logic4::one ? Logic4::zero : Logic4::one);
        if (!impl_->deposit_kernel_owned(*signal, toggled)) {
            impl_->commit(*signal, std::move(toggled));
        }
    }
}

const ContainerValue& Interpreter::container_object_value(
    const ContainerObjectId object) const
{
    impl_->expose_container_value_reference(object);
    impl_->observe_static_kernel_container(object);
    return impl_->read_container_object_value(object);
}

ContainerValue Interpreter::container_object_value_snapshot(
    const ContainerObjectId object) const
{
    impl_->prepare_container_value_observation(object);
    impl_->observe_static_kernel_container(object);
    return impl_->read_container_object_value(object);
}

Interpreter::ContainerElementSnapshot
Interpreter::container_object_element_snapshot(
    const ContainerObjectId object, const std::size_t ordinal) const
{
    impl_->prepare_container_value_observation(object);
    ContainerElementSnapshot result;
    if (impl_->static_kernel) {
        if (auto element = impl_->static_kernel->owned_container_element(
                object, ordinal)) {
            result.packed = std::move(*element);
            return result;
        }
    }
    // A container the kernel holds in the signals that bridge it reads
    // from them; the host's copy may be stale.
    const auto element = [&](const ContainerValue& value) {
        if (value.type.element_kind == ContainerElementKind::String) {
            result.text = container_string_element(value, ordinal);
        } else {
            result.packed = container_packed_element(value, ordinal);
        }
    };
    // A flat fixed array one signal bridges whole: the element's bits of
    // that signal.
    if (const auto* const alias = impl_->flat_container_signal_bridge(object)) {
        const auto kernel = kernel_signal_value(alias->signal);
        const auto& packed = kernel ? *kernel
                                    : impl_->get_signal(alias->signal).initial_value;
        const auto& target = impl_->get_container_object(object);
        const auto element_width = target.initial_value.type.element_width;
        if (!packed.is_logic9()
            && packed.width()
                == element_width * target.initial_value.elements.size()
            && ordinal < target.initial_value.elements.size()) {
            result.packed = packed.extract_bits(
                packed.width() - (ordinal + 1U) * element_width, element_width);
            return result;
        }
    }
    if (const auto kernel = kernel_container_object_value(object)) {
        element(*kernel);
        return result;
    }
    impl_->observe_static_kernel_container(object);
    element(impl_->read_container_object_value(object));
    return result;
}

void Interpreter::deposit_container_object(
    const ContainerObjectId object,
    ContainerValue value)
{
    if (impl_->package_static_initialization_active) {
        impl_->initialize_package_static_container_object(object, value);
        return;
    }
    // A foreign write of the signals that hold the elements, as
    // deposit_signal's: the v4 kernel takes it into the signals' slots and
    // wakes their readers (IEEE 1800-2023 38.34).
    const auto signals = impl_->started
        ? impl_->container_alias_signals(object) : std::vector<SignalId> { };
    for (const auto signal : signals) {
        note_external_signal_write(signal);
    }
    // A kernel dynamic object takes the value first: the host write reads
    // the kernel's value back into the host copy (read_owned_container_object).
    if (impl_->static_kernel) {
        (void)impl_->static_kernel->write_owned_container_object(object, value);
    }
    impl_->write_container_object_value(object, value);
    impl_->deposit_static_kernel_container(object);
    if (impl_->static_kernel) {
        for (const auto signal : signals) {
            impl_->static_kernel->host_deposit(signal);
        }
    }
}

const ContainerSignalAlias* Interpreter::Impl::flat_container_signal_bridge(
    const ContainerObjectId object) const
{
    if (object >= container_signal_aliases.size()
        || !container_signal_aliases[object]
        || !container_signal_aliases[object]->writable) {
        return nullptr;
    }
    const auto& target = get_container_object(object);
    const auto& type = target.initial_value.type;
    if (target.slice_alias
        || (object < container_aggregate_signal_aliases.size()
            && container_aggregate_signal_aliases[object])
        || std::ranges::any_of(container_element_signal_aliases.at(object),
            [](const auto& element) { return element.has_value(); })
        || container_value_reference_exposed[object] != 0U
        || !exposed_container_value_references.empty()
        || !type.fixed || type.sparse || type.associative
        || (type.element_kind != ContainerElementKind::Packed
            && type.element_kind != ContainerElementKind::Scalar)
        || !target.initial_value.nested_elements.empty()
        || target.initial_value.elements.size()
            != container_element_count(target.initial_value)) {
        return nullptr;
    }
    return &*container_signal_aliases[object];
}

void Interpreter::deposit_container_object_element(
    const ContainerObjectId object,
    const std::size_t ordinal,
    PackedLogic4 value)
{
    if (impl_->package_static_initialization_active) {
        const auto& target = impl_->get_container_object(object);
        if (ordinal >= container_element_count(target.initial_value)
            || value.width() != target.initial_value.type.element_width
            || value.is_logic9()
            || (target.initial_value.type.two_state && has_unknown(value))) {
            throw std::invalid_argument {
                "SimIR container element deposit type or ordinal mismatch"
            };
        }
        auto replacement = target.initial_value;
        set_container_packed_element(replacement, ordinal, std::move(value));
        impl_->initialize_package_static_container_object(
            object, replacement);
        return;
    }
    auto& target = impl_->get_container_object(object);
    if (ordinal >= container_element_count(target.initial_value)
        || value.width() != target.initial_value.type.element_width
        || value.is_logic9()
        || (target.initial_value.type.two_state && has_unknown(value))) {
        throw std::invalid_argument {
            "SimIR container element deposit type or ordinal mismatch"
        };
    }
    const auto& aliases = impl_->container_element_signal_aliases.at(object);
    if (ordinal < aliases.size() && aliases[ordinal]) {
        const auto& alias = *aliases[ordinal];
        if (!alias.writable) {
            throw std::invalid_argument {
                "SimIR container element is not writable through its signal alias"
            };
        }
        if (impl_->started) {
            note_external_signal_write(alias.signal);
        }
        impl_->commit(alias.signal, std::move(value));
        if (impl_->static_kernel && impl_->started) {
            impl_->static_kernel->host_deposit(alias.signal);
        }
        return;
    }
    if (std::ranges::any_of(
            aliases,
            [](const auto& alias) { return alias.has_value(); })) {
        const bool changed = target.initial_value.elements[ordinal] != value;
        impl_->invalidate_container_aggregate_extract(object);
        target.initial_value.elements[ordinal] = std::move(value);
        if (changed) {
            if (impl_->container_value_reference_exposed[object] != 0U) {
                impl_->synchronize_container_value_references_from_object(
                    object);
            }
            const auto waiters = impl_->container_dynamic_fanout.at(object);
            for (const auto process : waiters) {
                impl_->queue_next_delta(process);
            }
            if (impl_->container_object_change_hook) {
                impl_->container_object_change_hook(object, impl_->scheduler.now());
            }
        }
        return;
    }
    // A container that only its own storage holds (no signal bridges it and
    // no reference to its value is out) takes the element alone.
    if (!target.slice_alias
        && !(object < impl_->container_signal_aliases.size()
            && impl_->container_signal_aliases[object])
        && !(object < impl_->container_aggregate_signal_aliases.size()
            && impl_->container_aggregate_signal_aliases[object])
        && impl_->container_value_reference_exposed[object] == 0U
        && impl_->exposed_container_value_references.empty()) {
        auto current = impl_->static_kernel
            ? impl_->static_kernel->owned_container_element(object, ordinal)
            : std::nullopt;
        const bool owned = current.has_value();
        if (!owned) {
            current = container_packed_element(target.initial_value, ordinal);
        }
        if (*current == value) {
            return;
        }
        impl_->invalidate_container_aggregate_extract(object);
        if (owned) {
            (void)impl_->static_kernel->write_owned_container_element(
                object, ordinal, value);
        }
        set_container_packed_element(
            target.initial_value, ordinal, std::move(value));
        impl_->publish_container_object_change(
            object, { });
        return;
    }
    // A flat fixed array one signal bridges whole takes the element's bits
    // of that signal, the same foreign write of the signal as a
    // whole-container deposit makes.
    if (const auto* const alias = impl_->flat_container_signal_bridge(object)) {
        const auto& type = target.initial_value.type;
        auto packed = [&] {
            if (auto kernel = kernel_signal_value(alias->signal)) {
                return std::move(*kernel);
            }
            return impl_->get_signal(alias->signal).initial_value;
        }();
        const auto element_width = type.element_width;
        if (!packed.is_logic9()
            && packed.width() == element_width * target.initial_value.elements.size()) {
            const auto offset = packed.width() - (ordinal + 1U) * element_width;
            if (packed.extract_bits(offset, element_width) == value) {
                return;
            }
            packed.insert_bits(value, offset);
            const auto signal = alias->signal;
            if (impl_->started) {
                note_external_signal_write(signal);
            }
            impl_->invalidate_container_aggregate_extract(object);
            target.initial_value.elements[ordinal] = std::move(value);
            if (!impl_->deposit_kernel_owned(signal, packed)) {
                impl_->commit(signal, std::move(packed));
            }
            impl_->container_materialized_revisions[object].reset();
            if (impl_->static_kernel && impl_->started) {
                impl_->static_kernel->host_deposit(signal);
            }
            return;
        }
    }
    // Otherwise the whole container takes the write, through the signals
    // that bridge it as any foreign write of the container; the kernel's
    // value of those signals is current, the host's copy may not be.
    auto replacement = [&] {
        if (auto kernel = kernel_container_object_value(object)) {
            return std::move(*kernel);
        }
        impl_->prepare_container_value_observation(object);
        impl_->observe_static_kernel_container(object);
        return impl_->read_container_object_value(object);
    }();
    if (container_packed_element(replacement, ordinal) == value) {
        return;
    }
    set_container_packed_element(replacement, ordinal, std::move(value));
    deposit_container_object(object, std::move(replacement));
}

PackedLogic4 Interpreter::driver_value(
    const ProcessId process,
    const SignalId signal) const
{
    if (process >= impl_->processes.size()) {
        throw std::out_of_range("invalid SimIR process ID");
    }
    if (impl_->static_kernel && impl_->started) {
        if (auto value = impl_->static_kernel->driver_value(process, signal)) {
            return std::move(*value);
        }
    }
    // A driver of a signal the v4 kernel owns holds its value in the kernel
    // until an observation barrier commits it (S19).
    impl_->prepare_signal_observation(signal);
    if (signal < impl_->signal_container_aggregate_aliases.size()
        && impl_->signal_container_aggregate_aliases[signal]) {
        const auto object = *impl_->signal_container_aggregate_aliases[signal];
        const auto& type = impl_->get_container_object(object).initial_value.type;
        const auto& aliases = impl_->container_element_signal_aliases.at(object);
        const auto count = aliases.size();
        const auto width = type.element_width;
        auto projection = PackedLogic4(
            impl_->get_signal(signal).initial_value.width(), Logic4::z);
        auto found_driver = false;
        for (std::size_t ordinal = 0U; ordinal < count; ++ordinal) {
            const auto leaf = aliases[ordinal]->signal;
            const DriverRecord* record { };
            record = impl_->driver_values.at(leaf).find(process);
            if (record == nullptr) {
                continue;
            }
            projection.insert_bits(
                record->value, (count - ordinal - 1U) * width);
            found_driver = true;
        }
        if (!found_driver) {
            throw std::out_of_range(
                "process has no driver slot for SimIR aggregate signal");
        }
        return projection;
    }
    return impl_->underlying_driver_value(process, signal);
}

bool Interpreter::driver_disconnected(const ProcessId process,
    const SignalId signal, const std::uint32_t offset,
    const std::uint32_t width) const
{
    if (width == 0U) {
        return false;
    }
    if (impl_->static_kernel && impl_->started) {
        if (const auto off = impl_->static_kernel->driver_disconnected(
                process, signal, offset, width)) {
            return *off;
        }
    }
    // The elements a null transaction disconnected, by signal and process
    // (vhdl_null_elements), or a whole driver (vhdl_disconnected_drivers).
    if (impl_->vhdl_disconnected_drivers.contains({ signal, process })) {
        return true;
    }
    const auto drivers = impl_->vhdl_null_elements.find(signal);
    if (drivers == impl_->vhdl_null_elements.end()) {
        return false;
    }
    const auto elements = drivers->second.find(process);
    if (elements == drivers->second.end()
        || elements->second.size() < std::size_t { offset } + width) {
        return false;
    }
    return std::all_of(elements->second.begin() + offset,
        elements->second.begin() + offset + width,
        [](const std::uint8_t element) { return element != 0U; });
}

ProcessId Interpreter::design_process(const ProcessId process) const
{
    return impl_->design_process_of(process);
}

ProcessId Interpreter::Impl::design_process_of(const ProcessId process)
{
    // A fork child of a kernel thread (its output names it).
    if (static_kernel) {
        if (const auto design = static_kernel->child_design_process(process)) {
            return *design;
        }
    }
    if (processes.is_compact_constant(process)) {
        return process;
    }
    return get_process(process).cold().design_process;
}

std::optional<SignalId> Interpreter::nettype_resolution_signal(
    const ProcessId process) const
{
    for (const auto& [signal, resolver] : impl_->vhdl_resolvers) {
        if (resolver.systemverilog_nettype
            && (resolver.process == process
                || std::ranges::any_of(resolver.variants,
                    [&](const VhdlResolverVariant& variant) {
                        return variant.process == process;
                    }))) {
            return signal;
        }
    }
    return std::nullopt;
}

const Process& Interpreter::subprogram_program(const SubprogramId program) const
{
    if (program >= impl_->subprogram_tables.size()) {
        throw std::out_of_range { "invalid SimIR subprogram program" };
    }
    return impl_->subprogram_tables[program];
}

const OperationList& Interpreter::subprogram_operations(
    const SubprogramId program) const
{
    if (program >= impl_->subprograms.size() || !impl_->subprograms[program]) {
        throw std::out_of_range { "invalid SimIR subprogram program" };
    }
    return impl_->subprograms[program]->operations;
}

std::size_t Interpreter::subprogram_program_count() const noexcept
{
    return impl_->subprogram_tables.size();
}

const Process& Interpreter::process_program(const ProcessId process) const
{
    // A host member runs the kernel stub on the scheduler; the debugger
    // and the VPI's compiletf scan (IEEE 1800-2023 38.36.2) see the program
    // the member really runs.
    if (impl_->static_kernel) {
        if (const auto* original
            = impl_->static_kernel->startup_program(process)) {
            return *original;
        }
    }
    return impl_->processes.public_program(process);
}

const Process& Interpreter::sensitive_process_program(const ProcessId process)
{
    if (impl_->static_kernel) {
        if (const auto* restored
            = impl_->static_kernel->sensitive_program(process)) {
            return *restored;
        }
    }
    return process_program(process);
}

InstructionIndex Interpreter::process_instruction(
    const ProcessId process) const
{
    if (const auto* compact = impl_->processes.compact_constant(process)) {
        return compact->pc;
    }
    return impl_->get_process(process).pc;
}

void Interpreter::track_process_interpreter_operations(
    const ProcessId process)
{
    if (auto* compact = impl_->processes.compact_constant(process)) {
        compact->track_interpreter_operations = true;
        return;
    }
    impl_->get_process(process).cold().track_interpreter_operations = true;
}

std::uint64_t Interpreter::process_interpreter_operations(
    const ProcessId process) const
{
    if (const auto* compact = impl_->processes.compact_constant(process)) {
        return compact->interpreter_operations;
    }
    return impl_->get_process(process).cold().interpreter_operations;
}

ProcessId Interpreter::dynamic_process_root(const ProcessId process) const
{
    return impl_->dynamic_root_of(process);
}

ProcessId Interpreter::Impl::dynamic_root_of(const ProcessId process)
{
    if (static_kernel) {
        if (const auto root = static_kernel->child_dynamic_root(process)) {
            return *root;
        }
    }
    auto root = process;
    while (true) {
        if (processes.is_compact_constant(root)) {
            return root;
        }
        const auto parent = get_process(root).cold().fork_parent;
        if (!parent) {
            return root;
        }
        if (!get_process(*parent).cold().fork_parent) {
            return root;
        }
        root = *parent;
    }
}

void Interpreter::kill_dynamic_processes(
    const std::span<const ProcessId> design_processes)
{
    impl_->kill_dynamic_processes(design_processes);
    if (impl_->static_kernel) {
        impl_->static_kernel->kill_member_children(design_processes);
    }
}

std::vector<Interpreter::SvaObligation> Interpreter::finish_sva_monitors()
{
    std::vector<SvaObligation> result;
    for (auto& [key, monitor] : impl_->sva_monitors) {
        const auto finished = monitor->finish();
        if (std::getenv("FSIM_SVA_TRACE") != nullptr) {
            std::cerr << "fsim sva: finish process " << key.first
                      << " site " << key.second << " failures "
                      << finished.failures << " holds " << finished.holds
                      << '\n';
        }
        if (finished.failures != 0U || finished.holds != 0U) {
            result.push_back({ key.first, finished.failures, finished.holds,
                finished.failure_starts, finished.hold_starts });
        }
    }
    return result;
}

void Interpreter::kill_sva_monitors(
    const std::span<const ProcessId> design_processes)
{
    for (auto& [key, monitor] : impl_->sva_monitors) {
        if (std::ranges::find(design_processes, key.first)
            != design_processes.end()) {
            monitor->kill();
        }
    }
}

void Interpreter::set_sva_action_filter(SvaActionFilter filter)
{
    impl_->sva_action_filter = std::move(filter);
    refresh_sva_actions();
}

void Interpreter::refresh_sva_actions()
{
    if (!impl_->sva_action_filter) {
        return;
    }
    // The map is keyed by the owning process, as for kill_sva_monitors.
    for (auto& [key, monitor] : impl_->sva_monitors) {
        if (monitor) {
            monitor->set_actions_off(impl_->sva_action_filter(key.first));
        }
    }
}

bool Interpreter::kill_sva_attempt(
    const std::span<const ProcessId> design_processes,
    const std::int64_t start_time)
{
    bool killed = false;
    for (auto& [key, monitor] : impl_->sva_monitors) {
        if (std::ranges::find(design_processes, key.first)
            != design_processes.end()) {
            killed = monitor->kill_attempt(start_time) != 0U || killed;
        }
    }
    return killed;
}

namespace {

// The monitor of the process that popped an outcome last: each pop stamps
// its block with Impl::sva_pop_serial (h_pop_serial), on both engines.
template <typename Monitors>
[[nodiscard]] const sva::Monitor* sva_last_popped(const Monitors& monitors,
    const ProcessId design_process)
{
    // The map is ordered by (process, site): only this process's monitors.
    const sva::Monitor* last = nullptr;
    for (auto position = monitors.lower_bound(
             typename Monitors::key_type { design_process, 0U });
         position != monitors.end() && position->first.first == design_process;
         ++position) {
        const auto& monitor = position->second;
        if (monitor && monitor->last_outcome_serial() != 0
            && (last == nullptr
                || monitor->last_outcome_serial() > last->last_outcome_serial())) {
            last = monitor.get();
        }
    }
    return last;
}

} // namespace

std::optional<std::int64_t> Interpreter::sva_outcome_start(
    const ProcessId design_process) const
{
    const auto* const monitor = sva_last_popped(impl_->sva_monitors, design_process);
    return monitor == nullptr
        ? std::nullopt
        : std::optional<std::int64_t> { monitor->last_outcome_start() };
}

std::optional<std::pair<std::uint32_t, std::uint32_t>>
Interpreter::sva_outcome_fail(const ProcessId design_process) const
{
    const auto* const monitor = sva_last_popped(impl_->sva_monitors, design_process);
    if (monitor == nullptr) {
        return std::nullopt;
    }
    const auto fail = monitor->last_outcome_fail();
    if (fail.line == 0U) {
        return std::nullopt;
    }
    return std::pair { fail.line, fail.column };
}

void Interpreter::Impl::run_host_request(const ProcessId process,
    const HostRequest& request,
    const std::array<std::optional<std::int64_t>,
        host_request_argument_limit>& arguments,
    const SimulationTick time, const std::uint64_t delta)
{
    if (request.inert && !assertion_starts_bound) {
        // An unbound attempt-start report (HostRequest::inert).
        return;
    }
    if (const auto* const outcome = std::get_if<SvaOutcomeRequest>(&request.request);
        outcome != nullptr && outcome->outcome == support::SvaOutcome::registration) {
        // A monitor's registration is static: the host reads it from the
        // program before the run (Simulation::Impl::register_concurrent_assertions).
        return;
    }
    if (!host_request_hook) {
        throw std::runtime_error { "the host request service is unavailable" };
    }
    HostRequestEvent event;
    event.process = process;
    event.design_process = design_process_of(process);
    event.dynamic_root = dynamic_root_of(process);
    event.request = &request;
    event.arguments = arguments;
    event.time = time;
    event.delta = delta;
    const auto* const outcome = std::get_if<SvaOutcomeRequest>(&request.request);
    const bool row = (outcome != nullptr
                         && outcome->outcome != support::SvaOutcome::registration)
        || std::holds_alternative<SvaPendingRequest>(request.request);
    if (!row) {
        drain_host_request_rows();
        prepare_callback_observation();
        host_request_hook(event);
        return;
    }
    if (outcome != nullptr) {
        // The attempt the monitor popped last, read now: a later pop in the
        // region replaces it (39.4.2 attemptStartTime).
        if (const auto* const popped
            = sva_last_popped(sva_monitors, event.design_process)) {
            event.attempt_start = popped->last_outcome_start();
            if (outcome->outcome == support::SvaOutcome::failure) {
                const auto fail = popped->last_outcome_fail();
                if (fail.line != 0U) {
                    event.fail = std::pair { fail.line, fail.column };
                }
            }
        }
    }
    // The static kernel's rows made before this one come first.
    take_kernel_host_request_rows();
    host_request_rows.push_back(event);
    ensure_host_request_drain();
}

void Interpreter::Impl::drain_host_request_rows()
{
    if (host_request_draining) {
        return;
    }
    take_kernel_host_request_rows();
    if (host_request_rows.empty()) {
        return;
    }
    prepare_callback_observation();
    host_request_draining = true;
    // A row delivered may lead to more (output of the host, a killed
    // attempt's processes); those follow in order.
    try {
        for (std::size_t index = 0; index < host_request_rows.size();
             ++index) {
            const auto event = host_request_rows[index];
            host_request_hook(event);
            // Rows the static kernel made while the host ran (a killed
            // attempt's processes) follow.
            take_kernel_host_request_rows();
        }
    } catch (...) {
        take_kernel_host_request_rows();
        host_request_rows.clear();
        host_request_draining = false;
        throw;
    }
    host_request_rows.clear();
    host_request_draining = false;
}

void Interpreter::drain_host_requests()
{
    impl_->drain_host_request_rows();
}

void Interpreter::set_host_request_hook(HostRequestHook hook)
{
    impl_->host_request_hook = std::move(hook);
}

void Interpreter::set_sva_attempt_hook(SvaAttemptHook hook)
{
    impl_->sva_attempt_hook = std::move(hook);
}

void Interpreter::set_sva_disabled_hook(SvaDisabledHook hook)
{
    impl_->sva_disabled_hook = std::move(hook);
}

void Interpreter::bind_assertion_start_reports() noexcept
{
    impl_->assertion_starts_bound = true;
    ++impl_->kernel_environment_revision;
}

void Interpreter::set_sva_step_hook(SvaStepHook hook)
{
    impl_->sva_step_hook = std::move(hook);
}

bool Interpreter::set_sva_step(
    const std::span<const ProcessId> design_processes,
    const std::int64_t start_time, const bool enable)
{
    // The stepping mode of an attempt cannot change once it has started
    // (IEEE 1800-2023 39.5.2): a monitor that refuses the request leaves
    // every monitor and the pending list unchanged.
    for (auto& [key, monitor] : impl_->sva_monitors) {
        if (std::ranges::find(design_processes, key.first)
                != design_processes.end()
            && !monitor->request_step(start_time, enable)) {
            return false;
        }
    }
    for (const auto process : design_processes) {
        auto& starts = impl_->sva_step_requests[process];
        const auto found = std::ranges::find(starts, start_time);
        if (enable && found == starts.end()) {
            starts.push_back(start_time);
        } else if (!enable && found != starts.end()) {
            starts.erase(found);
        }
    }
    return true;
}

void Interpreter::set_sva_instance_hook(SvaInstanceHook hook)
{
    impl_->sva_instance_hook = std::move(hook);
}

std::size_t Interpreter::set_sva_instance_watch(
    const std::span<const ProcessId> design_processes, const bool sequence,
    const std::uint32_t line, const std::uint32_t column, const bool watched)
{
    std::size_t found = 0U;
    for (auto& [key, monitor] : impl_->sva_monitors) {
        if (std::ranges::find(design_processes, key.first)
            != design_processes.end()) {
            found += monitor->watch_instances(sequence, line, column, watched);
        }
    }
    const Impl::SvaInstanceWatch watch { sequence, line, column };
    for (const auto process : design_processes) {
        auto& watches = impl_->sva_instance_watches[process];
        const auto at = std::ranges::find(watches, watch);
        if (watched && at == watches.end()) {
            watches.push_back(watch);
        } else if (!watched && at != watches.end()) {
            watches.erase(at);
        }
    }
    return found;
}

namespace {

// The program view whose debug tables a frame indexes (DebugFrameProgram):
// the process's own, or a shared subprogram program's (gate BF P1).
[[nodiscard]] ProcessProgramView debug_frame_tables(
    const auto& impl, const ProcessProgramView own,
    const DebugFrameProgram& frame)
{
    if (!frame.subprogram) {
        return own;
    }
    if (*frame.subprogram >= impl.subprogram_tables.size()) {
        throw std::out_of_range { "invalid SimIR subprogram program" };
    }
    return ProcessProgramView { impl.subprogram_tables[*frame.subprogram] };
}

// The registers of the frame's activation: the process's current frame for
// the innermost one, else the frame its invocation set aside
// (ProcessColdState::subprogram_activations, newest last; entry d holds the
// registers of depth d). The process's own program is depth 0, so its
// registers are found there too while it runs an invoked program.
[[nodiscard]] auto& debug_frame_registers(
    auto& impl, auto& state, const DebugFrameProgram& frame)
{
    auto& activations = state.cold().subprogram_activations;
    if (frame.activation_depth < activations.size()) {
        auto& held = activations[frame.activation_depth].frame;
        if (!held) {
            throw std::logic_error { "SimIR debug frame has no registers" };
        }
        return *held;
    }
    if (frame.activation_depth == activations.size()) {
        return impl.ensure_process_frame(state);
    }
    throw std::logic_error { "SimIR debug frame's activation has returned" };
}

// A container register of the frame's activation, as
// Impl::read_container_register reads the current frame's.
[[nodiscard]] ContainerValue debug_frame_container(auto& impl, auto& state,
    const DebugFrameProgram& frame, const ContainerRegisterId id)
{
    auto& registers = debug_frame_registers(impl, state, frame);
    if (id >= registers.container_registers.size()
        || !registers.container_registers[id]) {
        throw std::logic_error { "invalid SimIR container register ID" };
    }
    return *registers.container_registers[id];
}

// A frame of a shared program the kernel or an alternate executor runs is
// read in the kernel half of F-BF-P1B0-FULLCTEST (owner order 12-06).
// The saved registers of newer activations of an inlined callable
// (ProcessColdState::callable_frames) belong to the activation running now:
// an older activation's are not at hand.
void require_running_activation(const auto& state,
    const DebugFrameProgram& frame, const std::size_t newer_activations)
{
    if (newer_activations != 0U
        && frame.activation_depth
            != state.cold().subprogram_activations.size()) {
        throw std::logic_error {
            "the saved frames of an invoking activation cannot be read"
        };
    }
}

void require_reference_frame(const DebugFrameProgram& frame, const bool other)
{
    if (other && frame.subprogram) {
        throw std::logic_error {
            "a shared subprogram frame outside the reference interpreter "
            "cannot be read"
        };
    }
}

// Whether `frame` is one an invocation set aside (an invoking activation's,
// ProcessColdState::subprogram_activations), not the running one's.
[[nodiscard]] bool frame_held_aside(
    auto& impl, const ProcessId process, const DebugFrameProgram& frame)
{
    return frame.activation_depth
        < impl.get_process(process).cold().subprogram_activations.size();
}

// The kind of a register of a frame's program (a shared program's, or the
// process's own), as Impl::register_value_kind gives the running one's.
[[nodiscard]] ValueKind debug_frame_register_kind(auto& impl,
    const ProcessId process, const DebugFrameProgram& frame,
    const RegisterId id)
{
    const auto own = impl.processes.program_view(process);
    if (!frame.subprogram) {
        return process_layout_detail::ProcessLayoutAccess::copy_at_or(
            own.register_value_kinds(), id, ValueKind::logic4);
    }
    if (*frame.subprogram >= impl.subprograms.size()) {
        throw std::out_of_range { "invalid SimIR subprogram program" };
    }
    return process_layout_detail::ProcessLayoutAccess::copy_at_or(
        ProcessProgramView { own, *impl.subprograms[*frame.subprogram] }
            .register_value_kinds(),
        id, ValueKind::logic4);
}

} // namespace

PackedLogic4 Interpreter::read_call_result(const ProcessId process,
    const std::size_t slot, const DebugFrameProgram& frame) const
{
    return read_local_register(
        process, slot, 0U, LocalTable::call_result, frame);
}

PackedLogic4 Interpreter::read_frame_local(const ProcessId process,
    const std::size_t local_index, const std::size_t newer_activations,
    const DebugFrameProgram& frame) const
{
    return read_local_register(
        process, local_index, newer_activations, LocalTable::frame, frame);
}

PackedLogic4 Interpreter::read_debug_local(
    const ProcessId process,
    const std::size_t local_index,
    const std::size_t newer_activations,
    const DebugFrameProgram& frame) const
{
    return read_local_register(
        process, local_index, newer_activations, LocalTable::debug, frame);
}

PackedLogic4 Interpreter::read_local_register(
    const ProcessId process,
    const std::size_t local_index,
    const std::size_t newer_activations,
    const LocalTable table,
    const DebugFrameProgram& frame) const
{
    // A kernel thread member, or a fork child of one, owns its registers.
    const auto kernel_owner = impl_->static_kernel
        ? impl_->static_kernel->debug_owner(process) : std::nullopt;
    const bool kernel_member = kernel_owner.has_value();
    const auto* const kernel_original = kernel_member
        ? impl_->static_kernel->debug_program(*kernel_owner) : nullptr;
    const auto program = debug_frame_tables(*impl_, kernel_original != nullptr
            ? ProcessProgramView { *kernel_original }
            : impl_->processes.program_view(kernel_owner.value_or(process)),
        frame);
    const auto& locals = table == LocalTable::call_result
        ? program.call_results()
        : table == LocalTable::frame ? program.frame_locals()
                                     : program.debug_locals();
    if (local_index >= locals.size()) {
        throw std::out_of_range { "invalid SimIR debug-local index" };
    }
    const auto& local = locals[local_index];
    if (kernel_member) {
        return impl_->static_kernel->debug_register(*kernel_owner,
            local.register_id, local.width, newer_activations,
            table == LocalTable::call_result
                && is_system_call_value_slot(local),
            frame);
    }
    auto& state = impl_->get_process(process);
    require_running_activation(state, frame, newer_activations);
    if (newer_activations != 0U) {
        // Entering an automatic callable again saves the registers of the
        // activation it shadows (push_callable_frame), newest last, as the
        // kernel's CallableFramePush does.
        const auto& frames = state.cold().callable_frames;
        auto remaining = newer_activations;
        for (auto held = frames.rbegin(); held != frames.rend(); ++held) {
            const auto saved = std::ranges::find(held->packed_ids,
                local.register_id);
            if (saved == held->packed_ids.end() || --remaining != 0U) {
                continue;
            }
            const auto& outer = held->packed[static_cast<std::size_t>(
                saved - held->packed_ids.begin())];
            if (outer.width() != local.width) {
                throw std::logic_error {
                    "SimIR debug local has not been initialized"
                };
            }
            return outer;
        }
        throw std::logic_error { "SimIR debug local has no outer activation" };
    }
    require_reference_frame(frame, state.executor != nullptr);
    if (state.executor) {
        return state.executor->read_register(
            local.register_id, local.width);
    }
    const auto& value = debug_frame_registers(*impl_, state, frame)
                            .registers.at(local.register_id);
    if (value.width() != local.width) {
        throw std::logic_error { "SimIR debug local has not been initialized" };
    }
    return value;
}

void Interpreter::write_debug_local(const ProcessId process,
    const std::size_t local_index, const PackedLogic4& value,
    const std::size_t newer_activations, const DebugFrameProgram& frame)
{
    const auto kernel_owner = impl_->static_kernel
        ? impl_->static_kernel->debug_owner(process) : std::nullopt;
    const auto* const kernel_original = kernel_owner
        ? impl_->static_kernel->debug_program(*kernel_owner) : nullptr;
    // A shared program's frame indexes that program's tables (gate BF P1).
    const auto program = debug_frame_tables(*impl_, kernel_original != nullptr
            ? ProcessProgramView { *kernel_original }
            : impl_->processes.program_view(kernel_owner.value_or(process)),
        frame);
    if (local_index >= program.debug_locals().size()) {
        throw std::out_of_range { "invalid SimIR debug-local index" };
    }
    const auto& local = program.debug_locals()[local_index];
    if (value.width() != local.width) {
        throw std::invalid_argument { "invalid SimIR debug-local payload" };
    }
    const auto owner = kernel_owner.value_or(process);
    if (!kernel_owner && frame_held_aside(*impl_, process, frame)) {
        // A variable of an invoking activation (the frame of a callable
        // that called the running one, IEEE 1800-2023 37.43) is in the
        // registers its invocation set aside, which it gets back when the
        // invoked program returns.
        auto& state = impl_->get_process(process);
        require_running_activation(state, frame, newer_activations);
        auto& held = debug_frame_registers(*impl_, state, frame);
        held.registers.at(local.register_id) = Impl::coerce_value_kind(value,
            debug_frame_register_kind(*impl_, process, frame, local.register_id));
        return;
    }
    if (newer_activations != 0U) {
        // The variable of an outer activation of a recursive callable
        // (IEEE 1076-2019 22.5.2) is in the registers the newer activation
        // saved on entry (push_callable_frame, CallableFramePush), which the
        // activation gets back when that call returns.
        if (kernel_owner) {
            require_reference_frame(frame, true);
            impl_->static_kernel->debug_write_saved_register(*kernel_owner,
                local.register_id, value, newer_activations);
            return;
        }
        auto& frames = impl_->get_process(process).cold().callable_frames;
        auto remaining = newer_activations;
        for (auto held = frames.rbegin(); held != frames.rend(); ++held) {
            const auto saved = std::ranges::find(held->packed_ids, local.register_id);
            if (saved == held->packed_ids.end() || --remaining != 0U) {
                continue;
            }
            held->packed[static_cast<std::size_t>(saved - held->packed_ids.begin())]
                = value;
            return;
        }
        throw std::logic_error { "SimIR debug local has no outer activation" };
    }
    // Forces and watches name a process's own variables (force_debug_local,
    // watch_debug_local), not a shared program's.
    if (!impl_->debug_local_hooks.empty() && !frame.subprogram) {
        // A deposit leaves the forced bits as they are (IEEE 1076-2019
        // 22.5.2) and is a change a watcher sees (21.3.2.2).
        auto deposited = value;
        (void)impl_->apply_debug_local_forces(
            owner, local.register_id, deposited);
        if (kernel_owner) {
            impl_->static_kernel->debug_write_register(
                *kernel_owner, local.register_id, deposited);
        } else {
            impl_->write_process_register(impl_->get_process(process),
                local.register_id, deposited);
        }
        impl_->report_debug_local_value(owner, local.register_id, deposited);
        return;
    }
    if (kernel_owner) {
        impl_->static_kernel->debug_write_register(
            *kernel_owner, local.register_id, value, frame);
        return;
    }
    auto& state = impl_->get_process(process);
    impl_->write_process_register(state, local.register_id, value);
}

namespace {

// The register of a debug local and the process that holds it (a kernel
// member's process on v4), as write_debug_local finds them.
struct DebugLocalTarget {
    ProcessId owner { };
    RegisterId reg { };
    std::size_t width { };
};

template <typename ImplT>
DebugLocalTarget debug_local_target(const ImplT& impl,
    const ProcessId process, const std::size_t local_index)
{
    const auto kernel_owner = impl.static_kernel
        ? impl.static_kernel->debug_owner(process) : std::nullopt;
    const auto* const kernel_original = kernel_owner
        ? impl.static_kernel->debug_program(*kernel_owner) : nullptr;
    const auto program = kernel_original != nullptr
        ? ProcessProgramView { *kernel_original }
        : impl.processes.program_view(kernel_owner.value_or(process));
    if (local_index >= program.debug_locals().size()) {
        throw std::out_of_range { "invalid SimIR debug-local index" };
    }
    const auto& local = program.debug_locals()[local_index];
    return { kernel_owner.value_or(process), local.register_id, local.width };
}

// The register's value, written without the hooks.
template <typename ImplT>
void write_debug_local_register(ImplT& impl,
    const DebugLocalTarget& target, const PackedLogic4& value)
{
    if (impl.static_kernel && impl.static_kernel->debug_owner(target.owner)) {
        impl.static_kernel->debug_write_register(
            target.owner, target.reg, value);
        return;
    }
    impl.write_process_register(
        impl.get_process(target.owner), target.reg, value);
}

template <typename ImplT>
void refresh_debug_local_hooked(ImplT& impl)
{
    // Empty while nothing is hooked: the evaluator tests only that.
    impl.debug_local_hooked.clear();
    for (const auto& hook : impl.debug_local_hooks) {
        if (impl.debug_local_hooked.size() <= hook.owner) {
            impl.debug_local_hooked.resize(hook.owner + 1U, 0U);
        }
        impl.debug_local_hooked[hook.owner] = 1U;
    }
    if (impl.static_kernel) {
        impl.static_kernel->debug_local_hooks_changed();
    }
}

template <typename ImplT>
auto& debug_local_hook(ImplT& impl,
    const DebugLocalTarget& target, const ProcessId process,
    const std::size_t local_index)
{
    for (auto& hook : impl.debug_local_hooks) {
        if (hook.owner == target.owner && hook.reg == target.reg) {
            return hook;
        }
    }
    auto& hook = impl.debug_local_hooks.emplace_back();
    hook.owner = target.owner;
    hook.reg = target.reg;
    hook.process = process;
    hook.local = local_index;
    hook.forced = PackedLogic4(target.width, Logic4::x);
    refresh_debug_local_hooked(impl);
    return impl.debug_local_hooks.back();
}

template <typename ImplT>
void drop_idle_debug_local_hooks(ImplT& impl)
{
    const auto erased = std::erase_if(impl.debug_local_hooks,
        [](const auto& hook) {
            return hook.forced_ranges.empty() && hook.watchers == 0U;
        });
    if (erased != 0U) {
        refresh_debug_local_hooked(impl);
    }
}

// Removes [offset, offset + width) from a list of bit ranges.
void subtract_range(std::vector<std::pair<std::size_t, std::size_t>>& ranges,
    const std::size_t offset, const std::size_t width)
{
    std::vector<std::pair<std::size_t, std::size_t>> kept;
    const auto end = offset + width;
    for (const auto& [low, count] : ranges) {
        const auto high = low + count;
        if (high <= offset || end <= low) {
            kept.emplace_back(low, count);
            continue;
        }
        if (low < offset) {
            kept.emplace_back(low, offset - low);
        }
        if (end < high) {
            kept.emplace_back(end, high - end);
        }
    }
    ranges = std::move(kept);
}

} // namespace

bool Interpreter::Impl::apply_debug_local_forces(const ProcessId owner,
    const RegisterId reg, PackedLogic4& value)
{
    bool changed = false;
    for (const auto& hook : debug_local_hooks) {
        if (hook.owner != owner || hook.reg != reg
            || hook.forced_ranges.empty()
            || value.width() != hook.forced.width()) {
            continue;
        }
        for (const auto& [offset, width] : hook.forced_ranges) {
            auto bits = hook.forced.extract_bits(offset, width);
            if (value.extract_bits(offset, width) != bits) {
                value.insert_bits(bits, offset);
                changed = true;
            }
        }
    }
    return changed;
}

void Interpreter::Impl::report_debug_local_value(const ProcessId owner,
    const RegisterId reg, const PackedLogic4& value)
{
    for (std::size_t index = 0U; index < debug_local_hooks.size(); ++index) {
        auto& hook = debug_local_hooks[index];
        if (hook.owner != owner || hook.reg != reg || hook.watchers == 0U
            || (hook.seen && *hook.seen == value)) {
            continue;
        }
        hook.seen = value;
        if (debug_local_change_hook) {
            // The hook may add or drop entries: report by value.
            const auto process = hook.process;
            const auto local = hook.local;
            debug_local_change_hook(process, local);
        }
    }
}

void Interpreter::force_debug_local(const ProcessId process,
    const std::size_t local_index, const PackedLogic4& value,
    const std::size_t offset, const std::size_t width)
{
    const auto target = debug_local_target(*impl_, process, local_index);
    if (value.width() != target.width || offset > target.width
        || width > target.width - offset || width == 0U) {
        throw std::invalid_argument { "invalid SimIR debug-local force" };
    }
    auto current = read_debug_local(process, local_index);
    auto& hook = debug_local_hook(*impl_, target, process, local_index);
    // A variable that is forced is updated with the value (IEEE 1076-2019
    // 22.5.2); a later force of the same bits replaces it.
    hook.forced.insert_bits(value.extract_bits(offset, width), offset);
    subtract_range(hook.forced_ranges, offset, width);
    hook.forced_ranges.emplace_back(offset, width);
    current.insert_bits(value.extract_bits(offset, width), offset);
    write_debug_local_register(*impl_, target, current);
    impl_->report_debug_local_value(target.owner, target.reg, current);
}

void Interpreter::release_debug_local(const ProcessId process,
    const std::size_t local_index, const std::size_t offset,
    const std::size_t width)
{
    const auto target = debug_local_target(*impl_, process, local_index);
    for (auto& hook : impl_->debug_local_hooks) {
        if (hook.owner == target.owner && hook.reg == target.reg) {
            subtract_range(hook.forced_ranges, offset, width);
        }
    }
    drop_idle_debug_local_hooks(*impl_);
}

bool Interpreter::debug_local_forced(const ProcessId process,
    const std::size_t local_index, const std::size_t offset,
    const std::size_t width) const
{
    const auto target = debug_local_target(*impl_, process, local_index);
    for (const auto& hook : impl_->debug_local_hooks) {
        if (hook.owner != target.owner || hook.reg != target.reg) {
            continue;
        }
        for (const auto& [low, count] : hook.forced_ranges) {
            if (low < offset + width && offset < low + count) {
                return true;
            }
        }
    }
    return false;
}

void Interpreter::watch_debug_local(const ProcessId process,
    const std::size_t local_index, const bool watched)
{
    const auto target = debug_local_target(*impl_, process, local_index);
    if (watched) {
        auto& hook = debug_local_hook(*impl_, target, process, local_index);
        if (hook.watchers++ == 0U) {
            try {
                hook.seen = read_debug_local(process, local_index);
            } catch (const std::logic_error&) {
                hook.seen.reset();
            }
        }
        return;
    }
    // Each watch is released once: the changes are reported until the last
    // one ends.
    for (auto& hook : impl_->debug_local_hooks) {
        if (hook.owner == target.owner && hook.reg == target.reg
            && hook.watchers != 0U && --hook.watchers == 0U) {
            hook.seen.reset();
        }
    }
    drop_idle_debug_local_hooks(*impl_);
}

SystemVerilogScalarValue Interpreter::read_debug_scalar_local(
    const ProcessId process,
    const std::size_t local_index,
    const DebugFrameProgram& frame) const
{
    const auto kernel_owner = impl_->static_kernel
        ? impl_->static_kernel->debug_owner(process) : std::nullopt;
    const auto* const kernel_original = kernel_owner
        ? impl_->static_kernel->debug_program(*kernel_owner) : nullptr;
    const auto program = debug_frame_tables(*impl_, kernel_original != nullptr
            ? ProcessProgramView { *kernel_original }
            : impl_->processes.program_view(kernel_owner.value_or(process)),
        frame);
    if (local_index >= program.debug_locals().size()) {
        throw std::out_of_range { "invalid SimIR debug-local index" };
    }
    const auto& local = program.debug_locals()[local_index];
    if (local.systemverilog_scalar == SystemVerilogScalarKind::None) {
        throw std::logic_error { "SimIR debug local is not a scalar value" };
    }
    const auto packed = read_debug_local(process, local_index, 0U, frame);
    const auto decoded = decode_systemverilog_scalar_payload(
        packed, local.systemverilog_scalar);
    if (!decoded) {
        throw std::logic_error { "SimIR scalar debug local is not initialized" };
    }
    return decoded.value;
}

void Interpreter::write_debug_scalar_local(
    const ProcessId process,
    const std::size_t local_index,
    const SystemVerilogScalarValue value)
{
    const auto kernel_owner = impl_->static_kernel
        ? impl_->static_kernel->debug_owner(process) : std::nullopt;
    const auto* const kernel_original = kernel_owner
        ? impl_->static_kernel->debug_program(*kernel_owner) : nullptr;
    const auto program = kernel_original != nullptr
        ? ProcessProgramView { *kernel_original }
        : impl_->processes.program_view(kernel_owner.value_or(process));
    if (local_index >= program.debug_locals().size()) {
        throw std::out_of_range { "invalid SimIR debug-local index" };
    }
    const auto& local = program.debug_locals()[local_index];
    if (value.kind != local.systemverilog_scalar) {
        throw std::invalid_argument { "SimIR scalar debug-local kind mismatch" };
    }
    const auto encoded = encode_systemverilog_scalar_payload(value);
    if (!encoded || encoded.value.width() != local.width) {
        throw std::invalid_argument { "invalid SimIR scalar debug-local payload" };
    }
    if (kernel_owner) {
        impl_->static_kernel->debug_write_register(
            *kernel_owner, local.register_id, encoded.value);
        return;
    }
    auto& state = impl_->get_process(process);
    impl_->write_process_register(state, local.register_id, encoded.value);
}

std::string Interpreter::read_debug_string_local(
    const ProcessId process,
    const std::size_t local_index,
    const std::size_t newer_activations,
    const DebugFrameProgram& frame) const
{
    // A kernel thread member, or a fork child of one, owns its registers.
    const auto kernel_owner = impl_->static_kernel
        ? impl_->static_kernel->debug_owner(process) : std::nullopt;
    const bool kernel_member = kernel_owner.has_value();
    const auto* const kernel_original = kernel_member
        ? impl_->static_kernel->debug_program(*kernel_owner) : nullptr;
    const auto program = debug_frame_tables(*impl_, kernel_original != nullptr
            ? ProcessProgramView { *kernel_original }
            : impl_->processes.program_view(kernel_owner.value_or(process)),
        frame);
    if (local_index >= program.debug_string_locals().size()) {
        throw std::out_of_range { "invalid SimIR string debug-local index" };
    }
    const auto& local = program.debug_string_locals()[local_index];
    if (kernel_member) {
        return impl_->static_kernel->debug_string_register(
            *kernel_owner, local.register_id, newer_activations, frame);
    }
    auto& state = impl_->get_process(process);
    require_running_activation(state, frame, newer_activations);
    if (newer_activations != 0U) {
        // Entering an automatic callable again saves the strings of the
        // activation it shadows (push_callable_frame), newest last.
        auto remaining = newer_activations;
        const auto& frames = state.cold().callable_frames;
        for (auto held = frames.rbegin(); held != frames.rend(); ++held) {
            const auto saved = std::ranges::find(
                held->string_ids, local.register_id);
            if (saved == held->string_ids.end() || --remaining != 0U) {
                continue;
            }
            return held->strings[static_cast<std::size_t>(
                saved - held->string_ids.begin())];
        }
        throw std::logic_error { "SimIR debug string local has no outer activation" };
    }
    require_reference_frame(frame, state.executor != nullptr);
    if (state.executor) {
        return state.executor->read_string_register(local.register_id);
    }
    return debug_frame_registers(*impl_, state, frame).string_registers.at(
        local.register_id);
}

void Interpreter::write_debug_string_local(const ProcessId process,
    const std::size_t local_index, const std::string_view value,
    const std::size_t newer_activations, const DebugFrameProgram& frame)
{
    const auto kernel_owner = impl_->static_kernel
        ? impl_->static_kernel->debug_owner(process) : std::nullopt;
    const auto* const kernel_original = kernel_owner
        ? impl_->static_kernel->debug_program(*kernel_owner) : nullptr;
    const auto program = debug_frame_tables(*impl_, kernel_original != nullptr
            ? ProcessProgramView { *kernel_original }
            : impl_->processes.program_view(kernel_owner.value_or(process)),
        frame);
    if (local_index >= program.debug_string_locals().size()) {
        throw std::out_of_range { "invalid SimIR string debug-local index" };
    }
    const auto& local = program.debug_string_locals()[local_index];
    if (kernel_owner) {
        impl_->static_kernel->debug_write_string_register(
            *kernel_owner, local.register_id, value, newer_activations, frame);
        return;
    }
    auto& state = impl_->get_process(process);
    if (frame_held_aside(*impl_, process, frame)) {
        // An invoking activation's string (write_debug_local).
        require_running_activation(state, frame, newer_activations);
        (void)systemverilog_string_length(value);
        debug_frame_registers(*impl_, state, frame)
            .string_registers.at(local.register_id) = std::string { value };
        return;
    }
    if (newer_activations != 0U) {
        auto remaining = newer_activations;
        auto& frames = state.cold().callable_frames;
        for (auto held = frames.rbegin(); held != frames.rend(); ++held) {
            const auto saved = std::ranges::find(
                held->string_ids, local.register_id);
            if (saved == held->string_ids.end() || --remaining != 0U) {
                continue;
            }
            held->strings[static_cast<std::size_t>(
                saved - held->string_ids.begin())] = std::string { value };
            return;
        }
        throw std::logic_error { "SimIR debug string local has no outer activation" };
    }
    if (state.executor) {
        state.executor->write_string_register(local.register_id, value);
        return;
    }
    impl_->ensure_process_frame(state).string_registers.at(local.register_id)
        = std::string { value };
}

void Interpreter::write_debug_container_local(const ProcessId process,
    const std::size_t local_index, const ContainerValue& value,
    const DebugFrameProgram& frame)
{
    const auto kernel_owner = impl_->static_kernel
        ? impl_->static_kernel->debug_owner(process) : std::nullopt;
    const auto* const kernel_original = kernel_owner
        ? impl_->static_kernel->debug_program(*kernel_owner) : nullptr;
    const auto program = debug_frame_tables(*impl_, kernel_original != nullptr
            ? ProcessProgramView { *kernel_original }
            : impl_->processes.program_view(kernel_owner.value_or(process)),
        frame);
    if (local_index >= program.debug_container_locals().size()) {
        throw std::out_of_range {
            "invalid SimIR container debug-local index"
        };
    }
    const auto& local = program.debug_container_locals()[local_index];
    if (!(value.type == local.type)) {
        throw std::invalid_argument { "SimIR container debug-local type" };
    }
    if (kernel_owner) {
        impl_->static_kernel->debug_write_container_register(
            *kernel_owner, local.register_id, value, frame);
        return;
    }
    auto& state = impl_->get_process(process);
    if (frame_held_aside(*impl_, process, frame)) {
        // An invoking activation's container (write_debug_local).
        auto& held = debug_frame_registers(*impl_, state, frame);
        if (local.register_id >= held.container_registers.size()) {
            throw std::logic_error { "invalid SimIR container register ID" };
        }
        held.container_registers[local.register_id]
            = std::make_shared<ContainerValue>(value);
        return;
    }
    if (state.executor) {
        state.executor->write_container_register(local.register_id, value);
        return;
    }
    (void)impl_->ensure_process_frame(state);
    impl_->set_container_register_storage(
        state, local.register_id, std::make_shared<ContainerValue>(value));
}

std::string Interpreter::read_call_result_string(const ProcessId process,
    const std::size_t slot, const DebugFrameProgram& frame) const
{
    const auto kernel_owner = impl_->static_kernel
        ? impl_->static_kernel->debug_owner(process) : std::nullopt;
    const auto* const kernel_original = kernel_owner
        ? impl_->static_kernel->debug_program(*kernel_owner) : nullptr;
    const auto program = debug_frame_tables(*impl_, kernel_original != nullptr
            ? ProcessProgramView { *kernel_original }
            : impl_->processes.program_view(kernel_owner.value_or(process)),
        frame);
    if (slot >= program.call_results().size()
        || program.call_results()[slot].storage != DebugLocalStorage::string) {
        throw std::out_of_range { "invalid SimIR string call-result slot" };
    }
    const auto reg = program.call_results()[slot].register_id;
    if (kernel_owner) {
        return impl_->static_kernel->debug_string_register(
            *kernel_owner, reg, 0U, frame);
    }
    auto& state = impl_->get_process(process);
    require_reference_frame(frame, state.executor != nullptr);
    if (state.executor) {
        return state.executor->read_string_register(reg);
    }
    return debug_frame_registers(*impl_, state, frame).string_registers.at(reg);
}

ContainerValue Interpreter::read_call_result_container(const ProcessId process,
    const std::size_t slot, const DebugFrameProgram& frame) const
{
    const auto kernel_owner = impl_->static_kernel
        ? impl_->static_kernel->debug_owner(process) : std::nullopt;
    const auto* const kernel_original = kernel_owner
        ? impl_->static_kernel->debug_program(*kernel_owner) : nullptr;
    const auto program = debug_frame_tables(*impl_, kernel_original != nullptr
            ? ProcessProgramView { *kernel_original }
            : impl_->processes.program_view(kernel_owner.value_or(process)),
        frame);
    if (slot >= program.call_results().size()
        || program.call_results()[slot].storage
            != DebugLocalStorage::container) {
        throw std::out_of_range { "invalid SimIR container call-result slot" };
    }
    const auto reg = program.call_results()[slot].register_id;
    if (kernel_owner) {
        return impl_->static_kernel->debug_container_register(
            *kernel_owner, reg, frame);
    }
    auto& state = impl_->get_process(process);
    require_reference_frame(frame, state.executor != nullptr);
    if (state.executor) {
        return state.executor->read_container_register(reg);
    }
    return debug_frame_container(*impl_, state, frame, reg);
}

ContainerValue Interpreter::read_debug_container_local(
    const ProcessId process,
    const std::size_t local_index,
    const DebugFrameProgram& frame) const
{
    // A kernel thread member, or a fork child of one, owns its registers.
    const auto kernel_owner = impl_->static_kernel
        ? impl_->static_kernel->debug_owner(process) : std::nullopt;
    const bool kernel_member = kernel_owner.has_value();
    const auto* const kernel_original = kernel_member
        ? impl_->static_kernel->debug_program(*kernel_owner) : nullptr;
    const auto program = debug_frame_tables(*impl_, kernel_original != nullptr
            ? ProcessProgramView { *kernel_original }
            : impl_->processes.program_view(kernel_owner.value_or(process)),
        frame);
    if (local_index >= program.debug_container_locals().size()) {
        throw std::out_of_range {
            "invalid SimIR container debug-local index"
        };
    }
    const auto& local = program.debug_container_locals()[local_index];
    if (kernel_member) {
        return impl_->static_kernel->debug_container_register(
            *kernel_owner, local.register_id, frame);
    }
    auto& state = impl_->get_process(process);
    require_reference_frame(frame, state.executor != nullptr);
    if (state.executor) {
        return state.executor->read_container_register(local.register_id);
    }
    return debug_frame_container(*impl_, state, frame, local.register_id);
}

bool Interpreter::stopped_by_design() const noexcept
{
    return impl_->stopped_by_design;
}

bool Interpreter::paused_in_final() const noexcept
{
    return impl_->paused_in_final;
}

Scheduler& Interpreter::scheduler() noexcept { return impl_->scheduler; }
const Scheduler& Interpreter::scheduler() const noexcept
{
    return impl_->scheduler;
}

void Interpreter::set_signal_change_hook(SignalChangeHook hook)
{
    impl_->signal_change_hook = std::move(hook);
}

std::optional<ProcessId> Interpreter::signal_change_writer() const noexcept
{
    return impl_->signal_change_writer;
}

void Interpreter::publish_static_kernel_outputs()
{
    if (impl_->static_kernel) {
        impl_->static_kernel->publish_pending_outputs();
    }
}

void Interpreter::set_native_signal_observation_required_hook(
    NativeSignalObservationRequiredHook hook)
{
    impl_->native_signal_observation_required_hook = std::move(hook);
}

void Interpreter::set_native_signal_observation_any_hook(
    NativeSignalObservationAnyHook hook)
{
    impl_->native_signal_observation_any_hook = std::move(hook);
}

void Interpreter::set_stored_signal_change_hook(StoredSignalChangeHook hook)
{
    impl_->stored_signal_change_hook = std::move(hook);
}

void Interpreter::set_driver_change_hook(DriverChangeHook hook)
{
    impl_->driver_change_hook = std::move(hook);
}

void Interpreter::set_event_trigger_hook(EventTriggerHook hook)
{
    impl_->event_trigger_hook = std::move(hook);
}

void Interpreter::set_force_statement_hook(ForceStatementHook hook)
{
    impl_->force_statement_hook = std::move(hook);
}

void Interpreter::set_signal_transaction_hook(SignalTransactionHook hook)
{
    impl_->signal_transaction_hook = std::move(hook);
}

void Interpreter::set_driver_transaction_hook(DriverTransactionHook hook)
{
    impl_->driver_transaction_hook = std::move(hook);
}

void Interpreter::set_debug_local_change_hook(DebugLocalChangeHook hook)
{
    impl_->debug_local_change_hook = std::move(hook);
}

void Interpreter::set_container_object_change_hook(
    ContainerObjectChangeHook hook)
{
    impl_->container_object_change_hook = std::move(hook);
}

void Interpreter::set_container_element_change_hook(
    ContainerElementChangeHook hook)
{
    impl_->container_element_change_hook = std::move(hook);
}

void Interpreter::set_scalar_signal_change_hook(
    ScalarSignalChangeHook hook)
{
    impl_->scalar_signal_change_hook = std::move(hook);
}

void Interpreter::set_execution_point_hook(ExecutionPointHook hook)
{
    impl_->execution_point_hook = std::move(hook);
}

void Interpreter::set_output_hook(OutputHook hook)
{
    impl_->output_hook = std::move(hook);
}

void Interpreter::set_trusted_text_output_hook(OutputHook hook)
{
    impl_->output_hook.set_trusted_text_hook(std::move(hook));
}

void Interpreter::prepare_output_callback_observation()
{
    impl_->prepare_callback_observation();
}

void Interpreter::set_report_hook(ReportHook hook)
{
    impl_->report_hook = std::move(hook);
}

void Interpreter::set_fork_spawn_filter(
    ForkSpawnFilter filter, const bool observes_signals)
{
    std::shared_ptr<const ForkSpawnFilter> prepared;
    if (filter) {
        prepared = std::make_shared<ForkSpawnFilter>(std::move(filter));
    }
    impl_->fork_spawn_filter = std::move(prepared);
    impl_->fork_spawn_filter_observes = observes_signals;
    ++impl_->kernel_environment_revision;
}

} // namespace fsim::runtime::simir
