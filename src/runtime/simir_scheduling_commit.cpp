// SPDX-License-Identifier: Apache-2.0

#include "simir_events.hpp"
#include "simir_internal.hpp"
#include "fsim/runtime/simir_interpreter.hpp"
#include "fsim/runtime/logic.hpp"
#include "fsim/runtime/packed_value.hpp"
#include "fsim/runtime/scheduler.hpp"
#include "fsim/runtime/simir.hpp"
#include "fsim/runtime/simir_container_value.hpp"
#include "fsim/runtime/simir_ids.hpp"
#include "fsim/runtime/systemverilog_scalar.hpp"
#include "fsim/runtime/vhdl_resolution_error.hpp"
#include "simir_driver_table.hpp"

#include <charconv>
#include <algorithm>
#include <array>
#include <limits>
#include <optional>
#include <cstddef>
#include <cstdint>
#include <deque>
#include <map>
#include <memory>
#include <span>
#include <stdexcept>
#include <string>
#include <string_view>
#include <system_error>
#include <tuple>
#include <type_traits>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>
#include "simir_static_kernel_state.hpp"
#include <bit>

namespace fsim::runtime::simir {
namespace {

[[nodiscard]] std::uint64_t word_mask(const std::size_t width) noexcept
{
    return width == 64U
        ? ~std::uint64_t { 0 }
        : (std::uint64_t { 1 } << width) - 1U;
}

void update_force_mask(
    PackedLogic4& mask,
    const std::size_t offset,
    const std::size_t width,
    const bool forced)
{
    if (mask.is_logic9()) {
        for (std::size_t bit = 0; bit < width; ++bit) {
            mask.set(offset + bit, forced ? Logic4::one : Logic4::zero);
        }
        return;
    }
    auto updated = std::size_t { 0 };
    while (updated < width) {
        const auto chunk_width = std::min<std::size_t>(
            64U, width - updated);
        const auto source = runtime::Logic4Word {
            chunk_width,
            forced ? word_mask(chunk_width) : std::uint64_t { 0 },
            0
        };
        mask.insert_word(source, offset + updated);
        updated += chunk_width;
    }
}

[[nodiscard]] bool has_forced_bits(const PackedLogic4& mask)
{
    if (!mask.is_logic9()) {
        const auto aval = mask.aval_words();
        const auto bval = mask.bval_words();
        for (std::size_t index = 0; index < aval.size(); ++index) {
            if ((aval[index] & ~bval[index]) != 0U) {
                return true;
            }
        }
        return false;
    }
    for (std::size_t bit = 0; bit < mask.width(); ++bit) {
        if (mask.get(bit) == Logic4::one) {
            return true;
        }
    }
    return false;
}

void insert_force_value(
    PackedLogic4& target,
    const PackedLogic4& value,
    const std::size_t offset)
{
    if (!target.is_logic9() && !value.is_logic9()
        && value.width() > 0U && value.width() <= 64U) {
        target.insert_word(value.unchecked_low_word(), offset);
        return;
    }
    target = insert_value(std::move(target), value, offset);
}

} // namespace

bool Interpreter::Impl::settle_declaration_initializer_write(
    const ProcessId process, const SignalId signal_id,
    const PackedLogic4& value, const std::optional<std::size_t> offset)
{
    if (signal_id >= signals.size() || signal_id >= driven_values.size()) {
        return false;
    }
    const auto& signal = signals[signal_id];
    if (signal.event_variable || signal.has_implicit_driver
        || signal.has_charge_strength) {
        return false;
    }
    const auto width = signal.initial_value.width();
    if (offset
        && (*offset > width || value.width() > width - *offset)) {
        return false;
    }
    if (signal_id < signal_container_aggregate_aliases.size()
        && signal_container_aggregate_aliases[signal_id]) {
        // An aggregate's initializer settles each element signal of its
        // container; the aggregate's value is their projection.
        const auto object = *signal_container_aggregate_aliases[signal_id];
        const auto& aliases = container_element_signal_aliases.at(object);
        auto replacement = read_container_object_value(object);
        if (aliases.empty() || aliases.size() != replacement.elements.size()
            || !std::ranges::all_of(aliases, [&](const auto& alias) {
                   return alias && alias->writable && alias->readable
                       && alias->signal < signals.size()
                       && !(alias->signal < signal_container_aggregate_aliases.size()
                           && signal_container_aggregate_aliases[alias->signal])
                       && !signals[alias->signal].event_variable
                       && !signals[alias->signal].has_implicit_driver
                       && !signals[alias->signal].has_charge_strength
                       && signals[alias->signal].resolution
                           != ResolutionKind::user_function;
               })) {
            return false;
        }
        auto whole = normalize_signal_value(signal_id,
            offset ? insert_value(logical_signal_value(signal_id), value, *offset)
                   : value);
        unpack_container_signal_value(replacement, whole);
        for (std::size_t ordinal = 0U; ordinal < aliases.size(); ++ordinal) {
            if (!settle_declaration_initializer_write(process,
                    aliases[ordinal]->signal, replacement.elements[ordinal],
                    std::nullopt)) {
                throw std::logic_error {
                    "aggregate initializer element did not settle"
                };
            }
        }
        invalidate_container_aggregate_extract(object);
        return true;
    }
    if (signal.resolution == ResolutionKind::none) {
        auto& driven = driven_values[signal_id];
        auto whole = normalize_signal_value(signal_id,
            offset ? insert_value(driven, value, *offset) : value);
        driven = whole;
        // A force keeps its forced bits; the driven value lies beneath
        // (IEEE 1800-2023 10.6.2).
        publish_settled(signal_id, apply_force(signal_id, std::move(whole)));
        return true;
    }
    if (signal.resolution == ResolutionKind::user_function) {
        // A resolution function's signal (a VHDL resolved signal or a
        // user-defined nettype, whose time-zero resolution is an update,
        // IEEE 1800-2023 6.7.3) is never a SystemVerilog variable's own
        // storage; its writes commit as usual.
        return false;
    }
    // The initializer is the process's initial driving value; the signal's
    // initial value is the resolution of its drivers' initial values, with
    // no transaction (IEEE 1076-2019 14.7.3.4, 14.7.5.2 c)).
    set_driver(process, signal_id,
        offset ? insert_value(driver_slot(process, signal_id), value, *offset)
               : value);
    auto resolved = resolved_driver_value(signal_id);
    driven_values[signal_id] = resolved;
    publish_settled(signal_id, apply_force(signal_id, std::move(resolved)));
    return true;
}

void Interpreter::Impl::initialize_package_static_signal(
    const SignalId signal_id,
    PackedLogic4 value)
{
    if (!package_static_initialization_active) {
        throw std::logic_error {
            "package static signal initialization is outside its startup phase"
        };
    }
    if (started || scheduler.has_pending()
        || signal_id >= signals.size()
        || signal_id >= driven_values.size()
        || signal_id >= signal_last_values.size()
        || signal_id >= signal_value_revisions.size()) {
        throw std::logic_error {
            "package static signal initialization is outside the startup baseline"
        };
    }
    const bool process_write_allowed
        = package_static_initialization_process
                != std::numeric_limits<ProcessId>::max()
        && signal_id < package_static_startup_signal_processes.size()
        && package_static_startup_signal_processes[signal_id]
            == package_static_initialization_process;
    if (!process_write_allowed) {
        throw std::logic_error {
            "package static startup action wrote outside its package write closure"
        };
    }
    const auto& signal = signals[signal_id];
    if (signal.resolution != ResolutionKind::none
        || !(signal.systemverilog_scalar == SystemVerilogScalarKind::None
            || frontend::is_real_scalar_kind(signal.systemverilog_scalar))
        || signal.event_variable || signal.has_implicit_driver
        || signal.has_charge_strength
        || (has_container_signal_alias(signal_id)
            && is_aggregate_signal_proxy(signal_id))
        || delayed_net_initial_values.contains(signal_id)
        || vhdl_resolvers.contains(signal_id)
        || (signal_id < forced_values.size() && forced_values[signal_id])
        || (signal_id < forced_masks.size() && forced_masks[signal_id])
        || (signal_id < forced_driver_values.size()
            && forced_driver_values[signal_id])
        || (signal_id < forced_driver_masks.size()
            && forced_driver_masks[signal_id])
        || (signal_id < external_driver_values.size()
            && external_driver_values[signal_id])
        || (signal_id < signal_events.size() && signal_events[signal_id])
        || (signal_id < signal_transactions.size()
            && signal_transactions[signal_id])) {
        throw std::logic_error {
            "package static initializer wrote an unsupported signal shape"
        };
    }
    if (driven_values[signal_id].width() == 0U
        || driven_values[signal_id].width() != value.width()) {
        throw std::invalid_argument {
            "package static initializer signal assignment width mismatch"
        };
    }
    value = normalize_signal_value(signal_id, std::move(value));
    const bool changed = signals[signal_id].initial_value != value
        || driven_values[signal_id] != value;
    driven_values[signal_id] = value;
    signals[signal_id].initial_value = value;
    signal_last_values[signal_id] = value;
    refresh_direct_signal_planes(signal_id);
    if (value.is_logic9()) {
        if (value.width() <= 64U) {
            const auto word = value.logic9_low_word();
            direct_signal_last_logic9_plane0.at(signal_id)
                = word.planes[0];
            direct_signal_last_logic9_plane1.at(signal_id)
                = word.planes[1];
            direct_signal_last_logic9_plane2.at(signal_id)
                = word.planes[2];
            direct_signal_last_logic9_plane3.at(signal_id)
                = word.planes[3];
        }
    } else if (value.width() <= 64U) {
        const auto word = value.unchecked_low_word();
        direct_signal_last_aval.at(signal_id) = word.aval;
        direct_signal_last_bval.at(signal_id) = word.bval;
    }
    if (signal_id < signal_selection_histories.size()) {
        for (auto& history : signal_selection_histories[signal_id]) {
            history.last_value = value.extract_bits(
                history.selection.offset, history.selection.width);
            history.last_event.reset();
            history.last_transaction.reset();
            history.transaction_pending = false;
        }
    }
    if (signal_id < signal_selection_transaction_region_pending.size()) {
        signal_selection_transaction_region_pending[signal_id] = 0U;
    }
    if (signal_id < signal_selection_transaction_pending_listed.size()) {
        signal_selection_transaction_pending_listed[signal_id] = 0U;
    }
    if (signal_id < direct_signal_materialization_pending.size()) {
        direct_signal_materialization_pending[signal_id] = 0U;
    }
    if (changed) {
        ++signal_value_revisions[signal_id];
        note_signal_revision(signal_id);
        if (signal_value_revisions[signal_id] == 0U) {
            signal_value_revisions[signal_id] = 1U;
            std::ranges::fill(
                container_materialized_revisions, std::nullopt);
        }
    }
}

void Interpreter::Impl::commit(
    const SignalId signal_id,
    PackedLogic4 value,
    const SignalChangeOrigin origin)
{
    if (package_static_initialization_active) {
        initialize_package_static_signal(signal_id, std::move(value));
        return;
    }
    require_writable_aggregate_signal(signal_id);
    if (signal_id < signal_container_aggregate_aliases.size()
        && signal_container_aggregate_aliases[signal_id]) {
        const auto object
            = *signal_container_aggregate_aliases[signal_id];
        auto replacement = read_container_object_value(object);
        if (replacement.type.element_kind
                != ContainerElementKind::Packed
            || replacement.type.dimensions.empty()
            || replacement.type.element_width == 0U) {
            throw std::logic_error {
                "aggregate signal has no packed element projection"
            };
        }
        auto normalized = normalize_signal_value(
            signal_id, std::move(value));
        unpack_container_signal_value(replacement, normalized);
        write_container_object_value(
            object, replacement, std::nullopt, origin);
        return;
    }
    const auto& signal = get_signal(signal_id);
    if (driven_values[signal_id].width() != value.width()) {
        throw std::invalid_argument(
            "SimIR signal assignment width mismatch (signal "
            + std::to_string(signal_id) + " has width "
            + std::to_string(driven_values[signal_id].width())
            + ", value has width " + std::to_string(value.width()) + ")");
    }
    value = normalize_signal_value(
        signal_id, std::move(value));
    if (signal.event_variable) {
        const auto identity = event_identities.at(signal_id);
        if (!identity) {
            return;
        }
        const auto old_value = signals[signal_id].initial_value;
        const auto& members = event_identity_members.at(*identity);
        for (const auto member : members) {
            const bool stored_changed = driven_values[member] != value;
            driven_values[member] = value;
            if (stored_changed && stored_signal_change_hook) {
                stored_signal_change_hook(member, scheduler.now());
            }
            publish_normalized(
                member, apply_force(member, value), false, origin);
            mark_switch_network_dirty(member);
            note_event_trigger(member);
        }
        auto transition = StaticTransitionMatches { };
        if (old_value.width() == 1U && value.width() == 1U) {
            transition = decode_static_transition(
                old_value.get(0), value.get(0));
        }
        for (const auto member : members) {
            for (const auto& sensitivity : static_fanout_for(member)) {
                auto& process = get_process(sensitivity.process);
                process.static_trigger_mask
                    |= sensitivity.static_trigger_mask;
                if (!process.waiting_on_static) {
                    continue;
                }
                if (sensitivity.edge != EdgeKind::any
                    && sensitivity.edge != EdgeKind::transaction
                    && (old_value.width() != 1U
                        || !transition.matches(sensitivity.edge))) {
                    continue;
                }
                queue_static_next_delta(sensitivity.process, origin);
            }
        }
        const auto dynamic = dynamic_fanout.at(*identity);
        for (const auto sensitivity : dynamic) {
            auto& process = get_process(sensitivity.process);
            if (dynamic_wait_satisfied(
                    process, *identity, sensitivity)) {
                mark_dynamic_event_resume(process);
                queue_next_delta(sensitivity.process, origin);
            }
        }
        refresh_switch_network();
        return;
    }
    const bool stored_changed = driven_values[signal_id] != value;
    driven_values[signal_id] = value;
    if (stored_changed) {
        note_aggregate_leaf_stored_change(signal_id);
    }
    if (stored_changed && stored_signal_change_hook) {
        stored_signal_change_hook(signal_id, scheduler.now());
    }
    publish_normalized(
        signal_id, apply_force(signal_id, std::move(value)), true, origin);
    if (stored_changed) {
        publish_container_signal_aliases(signal_id, origin);
    }
    mark_switch_network_dirty(signal_id);
    refresh_switch_network();
}
void Interpreter::Impl::commit_direct_single_driver(
    const SignalId signal_id,
    PackedLogic4 value)
{
    require_writable_aggregate_signal(signal_id);
    // This path is selected only for a prevalidated native write to an
    // unforced, strength-free SystemVerilog net with one driver. The generic
    // resolved-net path would normalize the value, resolve the sole driver,
    // apply an absent force, and probe an absent switch network before doing
    // the same publication. Recheck the route at commit time because a force
    // or external deposit may have invalidated it after the write was staged.
    if (direct_single_driver_record(signal_id) == nullptr) {
        commit_resolved(signal_id, std::move(value));
        return;
    }
    const bool stored_changed = driven_values[signal_id] != value;
    driven_values[signal_id] = value;
    if (stored_changed) {
        note_aggregate_leaf_stored_change(signal_id);
    }
    if (stored_changed && stored_signal_change_hook) {
        stored_signal_change_hook(signal_id, scheduler.now());
    }
    publish_normalized(signal_id, std::move(value));
    if (stored_changed) {
        publish_container_signal_aliases(signal_id);
    }
    mark_switch_network_dirty(signal_id);
    refresh_switch_network();
}

void Interpreter::Impl::publish_container_signal_aliases(
    const SignalId signal_id,
    const SignalChangeOrigin origin,
    const bool stored_changed)
{
    for (const auto object : signal_container_aliases.at(signal_id)) {
        for (const auto process : container_dynamic_fanout.at(object)) {
            queue_next_delta(process, origin);
        }
        if (container_object_change_hook) {
            container_object_change_hook(object, scheduler.now());
        }
    }
    if (const auto& alias = signal_container_element_aliases.at(signal_id);
        alias) {
        const auto [object, ordinal] = *alias;
        auto batch_active = false;
        if (object < container_aggregate_signal_aliases.size()
            && container_aggregate_signal_aliases[object]) {
            const auto proxy
                = container_aggregate_signal_aliases[object]->signal;
            auto& batch = aggregate_signal_batches[proxy];
            batch_active = batch.depth != 0U;
            if (batch_active && stored_changed) {
                batch.stored_changed = true;
                batch.origin = origin;
            }
        }
        if (!batch_active) {
            for (const auto process : container_dynamic_fanout.at(object)) {
                queue_next_delta(process, origin);
            }
        }
        if (auto* observer = container_alias_leaf_observer(signal_id)) {
            observer->element_changed = true;
            container_alias_write_batches[object].frames.back().changed = true;
        } else if (container_element_change_hook) {
            container_element_change_hook(
                object, ordinal, get_signal(signal_id).initial_value,
                scheduler.now());
        }
        const bool alias_write_batch_active
            = object < container_alias_write_batches.size()
            && !container_alias_write_batches[object].frames.empty();
        if (!batch_active && !alias_write_batch_active
            && container_object_change_hook) {
            container_object_change_hook(object, scheduler.now());
        }
        if (stored_changed && !batch_active
            && object < container_aggregate_signal_aliases.size()
            && container_aggregate_signal_aliases[object]
            && stored_signal_change_hook) {
            stored_signal_change_hook(
                container_aggregate_signal_aliases[object]->signal,
                scheduler.now());
        }
    }
}

void Interpreter::Impl::publish_aggregate_leaf_driver_change(
    const ProcessId process,
    const SignalId signal_id)
{
    if (!driver_change_hook
        || signal_id >= signal_container_element_aliases.size()
        || !signal_container_element_aliases[signal_id]) {
        return;
    }
    const auto object
        = signal_container_element_aliases[signal_id]->first;
    if (object >= container_aggregate_signal_aliases.size()
        || !container_aggregate_signal_aliases[object]) {
        return;
    }
    const auto proxy = container_aggregate_signal_aliases[object]->signal;
    auto& batch = aggregate_signal_batches[proxy];
    if (batch.depth != 0U) {
        batch.driver_changed = true;
        batch.driver = process;
        return;
    }
    driver_change_hook(
        process, container_aggregate_signal_aliases[object]->signal,
        scheduler.now());
}

void Interpreter::Impl::invalidate_switch_components()
{
    switch_components_built = false;
    switch_components.clear();
    switch_component_by_signal.clear();
    switch_component_by_connection.clear();
    dirty_switch_components.clear();
}

void Interpreter::Impl::build_switch_components()
{
    if (switch_components_built) {
        return;
    }
    switch_components.clear();
    switch_component_by_signal.assign(
        signals.size(), no_switch_component);
    switch_component_by_connection.assign(
        switch_connections.size(), no_switch_component);
    dirty_switch_components.clear();
    if (switch_connections.empty()) {
        switch_components_built = true;
        return;
    }

    std::vector<std::size_t> parents(signals.size());
    std::vector<std::uint8_t> ranks(signals.size(), 0U);
    for (std::size_t index = 0U; index < parents.size(); ++index) {
        parents[index] = index;
    }
    const auto find_root = [&parents](std::size_t signal) {
        while (parents[signal] != signal) {
            parents[signal] = parents[parents[signal]];
            signal = parents[signal];
        }
        return signal;
    };
    for (const auto& connection : switch_connections) {
        auto source = find_root(connection.source);
        auto target = find_root(connection.target);
        if (source == target) {
            continue;
        }
        if (ranks[source] < ranks[target]) {
            std::swap(source, target);
        }
        parents[target] = source;
        if (ranks[source] == ranks[target]) {
            ++ranks[source];
        }
    }

    std::vector<std::size_t> component_by_root(
        signals.size(), no_switch_component);
    for (SignalId signal = 0U; signal < signals.size(); ++signal) {
        if (signal >= switch_endpoint_adjacency.size()
            || switch_endpoint_adjacency[signal].empty()) {
            continue;
        }
        const auto root = find_root(signal);
        auto& component = component_by_root[root];
        if (component == no_switch_component) {
            component = switch_components.size();
            switch_components.emplace_back();
        }
        switch_component_by_signal[signal] = component;
        switch_components[component].signals.push_back(signal);
    }
    for (std::size_t index = 0U;
        index < switch_connections.size(); ++index) {
        const auto signal = switch_connections[index].source;
        const auto component = switch_component_by_signal[signal];
        if (component == no_switch_component) {
            continue;
        }
        switch_component_by_connection[index] = component;
    }
    for (std::size_t index = 0U;
        index < switch_components.size(); ++index) {
        switch_components[index].dirty = true;
        dirty_switch_components.push_back(index);
    }
    switch_components_built = true;
}

void Interpreter::Impl::mark_switch_network_dirty(
    const SignalId signal_id,
    const bool non_switch_update)
{
    if (!has_bidirectional_switches
        || signal_id >= switch_endpoint_adjacency.size()) {
        return;
    }
    build_switch_components();
    const auto mark_component = [&](const std::size_t component) {
        if (component == no_switch_component
            || component >= switch_components.size()) {
            return;
        }
        auto& state = switch_components[component];
        if (!state.dirty) {
            state.dirty = true;
            dirty_switch_components.push_back(component);
        }
        state.has_non_switch_update
            = state.has_non_switch_update || non_switch_update;
    };
    mark_component(switch_component_by_signal[signal_id]);
    if (signal_id < switch_control_adjacency.size()) {
        for (const auto connection : switch_control_adjacency[signal_id]) {
            if (connection < switch_component_by_connection.size()) {
                mark_component(
                    switch_component_by_connection[connection]);
            }
        }
    }
}

void Interpreter::Impl::refresh_switch_network()
{
    if (!has_bidirectional_switches || switch_refreshing) {
        return;
    }
    build_switch_components();
    if (dirty_switch_components.empty()) {
        return;
    }

    std::vector<SignalId> endpoints;
    for (const auto component : dirty_switch_components) {
        for (const auto signal : switch_components[component].signals) {
            endpoints.push_back(signal);
        }
    }
    std::ranges::sort(endpoints);
    endpoints.erase(
        std::unique(endpoints.begin(), endpoints.end()), endpoints.end());
    std::vector<std::pair<SignalId, PackedLogic4>> values;
    values.reserve(endpoints.size());
    for (const auto signal : endpoints) {
        values.emplace_back(signal, resolved_driver_value(signal));
    }

    const auto refreshing_components
        = std::move(dirty_switch_components);
    dirty_switch_components.clear();
    for (const auto component : refreshing_components) {
        switch_components[component].dirty = false;
        switch_components[component].has_non_switch_update = false;
    }
    switch_refreshing = true;
    try {
        for (auto& [signal, value] : values) {
            const bool stored_changed = driven_values[signal] != value;
            driven_values[signal] = value;
            if (stored_changed) {
                note_aggregate_leaf_stored_change(signal);
            }
            if (stored_changed && stored_signal_change_hook) {
                stored_signal_change_hook(signal, scheduler.now());
            }
            publish(signal, apply_force(signal, std::move(value)));
            if (stored_changed) {
                publish_container_signal_aliases(signal);
            }
        }
    } catch (...) {
        switch_refreshing = false;
        for (const auto component : refreshing_components) {
            auto& state = switch_components[component];
            if (!state.dirty) {
                state.dirty = true;
                dirty_switch_components.push_back(component);
            }
        }
        throw;
    }
    switch_refreshing = false;
}

PackedLogic4 Interpreter::Impl::apply_force(
    const SignalId signal_id,
    PackedLogic4 value) const
{
    if (!forced_values[signal_id]) {
        return value;
    }
    const auto& forced = *forced_values[signal_id];
    const auto& mask = *forced_masks[signal_id];
    if (!value.is_logic9() && !forced.is_logic9() && !mask.is_logic9()
        && value.width() > 0U && value.width() <= 64U
        && forced.width() == value.width()
        && mask.width() == value.width()) {
        const auto mask_word = mask.unchecked_low_word();
        value.assign_word(runtime::apply_force_word(
            value.unchecked_low_word(), forced.unchecked_low_word(),
            mask_word.aval & ~mask_word.bval));
        return value;
    }
    for (std::size_t bit = 0; bit < value.width(); ++bit) {
        if (mask.get(bit) != Logic4::one) {
            continue;
        }
        if (value.is_logic9()) {
            value.set_logic9(bit, forced.get_logic9(bit));
        } else {
            value.set(bit, forced.get(bit));
        }
    }
    return value;
}

void Interpreter::Impl::update_container_alias_force(
    const ContainerObjectId object,
    const PackedLogic4* value,
    const std::size_t offset,
    const std::size_t width)
{
    const auto& aliases = container_element_signal_aliases.at(object);
    const auto element_width
        = get_container_object(object).initial_value.type.element_width;
    std::vector<ContainerAliasForceUpdate> updates(aliases.size());
    std::vector<PackedLogic4> current;
    current.reserve(aliases.size());
    const auto end = offset + width;
    bool any_update { };

    for (std::size_t ordinal = 0U; ordinal < aliases.size(); ++ordinal) {
        const auto signal = aliases[ordinal]->signal;
        materialize_direct_signal(signal);
        const auto base = (aliases.size() - ordinal - 1U) * element_width;
        const auto begin = std::max(offset, base);
        const auto finish = std::min(end, base + element_width);
        if (begin >= finish || (value == nullptr && !forced_values[signal])) {
            current.push_back(signals[signal].initial_value);
            continue;
        }

        auto& update = updates[ordinal];
        update.active = true;
        any_update = true;
        update.value = std::make_unique<PackedLogic4>(
            forced_values[signal]
                ? *forced_values[signal] : driven_values[signal]);
        update.mask = forced_masks[signal]
            ? std::make_unique<PackedLogic4>(*forced_masks[signal])
            : std::make_unique<PackedLogic4>(element_width, Logic4::zero);
        if (value != nullptr) {
            auto fragment = coerce_value_kind(
                value->extract_bits(begin - offset, finish - begin),
                signals[signal].value_kind);
            insert_force_value(*update.value, fragment, begin - base);
        }
        update_force_mask(
            *update.mask, begin - base, finish - begin, value != nullptr);
        if (value == nullptr && !has_forced_bits(*update.mask)) {
            update.value.reset();
            update.mask.reset();
        }

        auto effective = driven_values[signal];
        if (update.mask) {
            for (std::size_t bit = 0U; bit < effective.width(); ++bit) {
                if (update.mask->get(bit) == Logic4::one) {
                    effective.set(bit, update.value->get(bit));
                }
            }
        }
        current.push_back(std::move(effective));
    }
    if (!any_update) {
        return;
    }
    // No force mask has changed yet. The shared publication path stages all
    // current values and projections before installing these masks together.
    publish_container_alias_family(object, current, { }, updates);
}

bool Interpreter::Impl::record_port_force_layer(
    const SignalId signal_id,
    const PackedLogic4& value,
    const std::size_t offset,
    const bool port_segment)
{
    auto& layers = port_force_layers[signal_id];
    const auto width = value.width();
    const auto end = offset + width;
    const auto overlaps = [&](const PortForceLayer& layer) {
        return layer.offset < end && offset < layer.offset + layer.value.width();
    };
    if (layers.empty() && port_segment && forced_values[signal_id]) {
        // A force already on the net came from the net's own name.
        const auto& mask = *forced_masks[signal_id];
        bool forced = false;
        for (auto bit = offset; bit < end && !forced; ++bit) {
            forced = mask.get(bit) == Logic4::one;
        }
        if (forced) {
            layers.push_back(PortForceLayer { false, offset,
                forced_values[signal_id]->extract_bits(offset, width) });
        }
    }
    std::erase_if(layers, [&](const PortForceLayer& layer) {
        return layer.port_segment == port_segment && layer.offset == offset
            && layer.value.width() == width;
    });
    layers.push_back(PortForceLayer { port_segment, offset, value });
    return port_segment
        && std::ranges::any_of(layers, [&](const PortForceLayer& layer) {
               return !layer.port_segment && overlaps(layer);
           });
}

bool Interpreter::Impl::release_port_force_layer(
    const SignalId signal_id,
    const std::size_t offset,
    const std::size_t width,
    const bool port_segment,
    const SignalChangeOrigin origin)
{
    const auto found = port_force_layers.find(signal_id);
    if (found == port_force_layers.end()) {
        return false;
    }
    auto& layers = found->second;
    const auto end = offset + width;
    std::erase_if(layers, [&](const PortForceLayer& layer) {
        return layer.port_segment == port_segment && layer.offset >= offset
            && layer.offset + layer.value.width() <= end;
    });
    if (port_segment) {
        // A force by the net's own name stays on top of the released one.
        const bool hidden = std::ranges::any_of(
            layers, [&](const PortForceLayer& layer) {
                return !layer.port_segment && layer.offset < end
                    && offset < layer.offset + layer.value.width();
            });
        if (layers.empty()) {
            port_force_layers.erase(found);
        }
        return hidden;
    }
    // Releasing the net's own force leaves the net at the value forced
    // through the hierarchical reference, if one covers the range.
    std::optional<PackedLogic4> inner;
    for (const auto& layer : layers) {
        if (layer.port_segment && layer.offset <= offset
            && layer.offset + layer.value.width() >= end) {
            inner = layer.value.extract_bits(offset - layer.offset, width);
        }
    }
    if (layers.empty()) {
        port_force_layers.erase(found);
    }
    if (!inner) {
        return false;
    }
    force_slice(signal_id, std::move(*inner), offset, origin, true);
    return true;
}

void Interpreter::Impl::force_slice(
    const SignalId signal_id,
    PackedLogic4 value,
    const std::size_t offset,
    const SignalChangeOrigin origin,
    const bool port_segment)
{
    if (package_static_initialization_active) {
        throw std::logic_error {
            "package static startup cannot force a signal slice"
        };
    }
    require_writable_aggregate_signal(signal_id);
    const auto& signal = get_signal(signal_id);
    if (signal.systemverilog_scalar != SystemVerilogScalarKind::None
        && (offset != 0 || value.width() != signal.initial_value.width())) {
        throw std::invalid_argument {
            "SimIR scalar signals do not support partial force"
        };
    }
    if (offset > signal.initial_value.width()
        || value.width() > signal.initial_value.width() - offset) {
        throw std::invalid_argument("SimIR signal force slice is out of range");
    }
    if (signal_id < signal_container_aggregate_aliases.size()
        && signal_container_aggregate_aliases[signal_id]) {
        const auto object
            = *signal_container_aggregate_aliases[signal_id];
        if (can_stage_container_alias_deposit(object)) {
            update_container_alias_force(object, &value, offset, value.width());
            return;
        }
        const auto& aliases = container_element_signal_aliases.at(object);
        const auto element_width
            = get_container_object(object).initial_value.type.element_width;
        const auto end = offset + value.width();
        begin_aggregate_signal_batch(signal_id);
        try {
            for (std::size_t ordinal = 0U;
                ordinal < aliases.size(); ++ordinal) {
                const auto& alias = *aliases[ordinal];
                const auto base = (aliases.size() - ordinal - 1U)
                    * element_width;
                const auto leaf_end = base + element_width;
                const auto begin = std::max(offset, base);
                const auto finish = std::min(end, leaf_end);
                if (begin >= finish) {
                    continue;
                }
                force_slice(
                    alias.signal,
                    value.extract_bits(begin - offset, finish - begin),
                    begin - base, origin);
            }
        } catch (...) {
            finish_aggregate_signal_batch(signal_id);
            throw;
        }
        finish_aggregate_signal_batch(signal_id);
        return;
    }
    if ((port_segment || port_force_layers.contains(signal_id))
        && record_port_force_layer(signal_id, value, offset, port_segment)) {
        return;
    }
    value = coerce_value_kind(std::move(value), signal.value_kind);
    if (const auto layer = assign_layers.find(signal_id);
        layer != assign_layers.end()) {
        // A force over a procedural assign wins; its release reveals the
        // assigned value again while the assign is active (IEEE 1364-2005
        // 9.3.2).
        auto& assigned = layer->second;
        if (!assigned.force_value) {
            assigned.force_value
                = std::make_unique<PackedLogic4>(driven_values[signal_id]);
            assigned.force_mask = std::make_unique<PackedLogic4>(
                signal.initial_value.width(), Logic4::zero);
        }
        insert_force_value(*assigned.force_value, value, offset);
        update_force_mask(*assigned.force_mask, offset, value.width(), true);
        compose_assign_force(signal_id, assigned);
        publish_override_change(signal_id, origin);
        return;
    }
    if (!forced_values[signal_id]) {
        forced_values[signal_id]
            = std::make_unique<PackedLogic4>(driven_values[signal_id]);
        forced_masks[signal_id] = std::make_unique<PackedLogic4>(
            signal.initial_value.width(), Logic4::zero);
    }
    insert_force_value(*forced_values[signal_id], value, offset);
    update_force_mask(*forced_masks[signal_id], offset, value.width(), true);
    publish_override_change(signal_id, origin);
}

void Interpreter::Impl::publish_override_change(
    const SignalId signal_id,
    const SignalChangeOrigin origin)
{
    const auto& signal = get_signal(signal_id);
    refresh_direct_single_driver_route(signal_id);
    auto effective = apply_force(signal_id, driven_values[signal_id]);
    const bool current_changed = signal.initial_value != effective;
    publish_normalized(signal_id,
        normalize_signal_value(signal_id, std::move(effective)), true,
        origin);
    if (current_changed && signal_container_element_aliases[signal_id]) {
        // Force changes the logical element without changing its stored driver.
        publish_container_signal_aliases(signal_id, { }, false);
    }
    mark_switch_network_dirty(signal_id);
    refresh_switch_network();
    // A kernel-owned signal's slot follows the layer: its readers see the
    // forced or assigned value and a kernel write is hidden under it.
    static_kernel_override_changed(signal_id, origin);
}

bool Interpreter::Impl::signal_override_query(
    const SignalId signal, const OverrideKind kind) const
{
    // The assign layer's bits live in forced_values beside the force's
    // (compose_assign_force); only the layer record tells them apart.
    const auto present = [&](const SignalId id) {
        if (!forced_values[id]) {
            return false;
        }
        if (kind == OverrideKind::any) {
            return true;
        }
        const auto layer = assign_layers.find(id);
        if (layer == assign_layers.end()) {
            return kind == OverrideKind::forced;
        }
        if (kind == OverrideKind::assigned) {
            return true;
        }
        return layer->second.force_mask
            && has_forced_bits(*layer->second.force_mask);
    };
    if (signal < signal_container_aggregate_aliases.size()
        && signal_container_aggregate_aliases[signal]) {
        const auto object = *signal_container_aggregate_aliases[signal];
        const auto& aliases = container_element_signal_aliases.at(object);
        return std::ranges::any_of(aliases, [&](const auto& alias) {
            return alias && present(alias->signal);
        });
    }
    return present(signal);
}

void Interpreter::Impl::compose_assign_force(
    const SignalId signal_id,
    const AssignLayer& layer)
{
    // Forcing, assigning or releasing writes values a ranged commit's
    // record does not describe (commit_slice_in_place).
    ranged_signal_commits.erase(signal_id);
    auto value = layer.value;
    auto mask = layer.mask;
    if (layer.force_mask) {
        for (std::size_t bit = 0; bit < mask.width(); ++bit) {
            if (layer.force_mask->get(bit) != Logic4::one) {
                continue;
            }
            if (value.is_logic9()) {
                value.set_logic9(bit, layer.force_value->get_logic9(bit));
            } else {
                value.set(bit, layer.force_value->get(bit));
            }
            mask.set(bit, Logic4::one);
        }
    }
    if (!has_forced_bits(mask)) {
        forced_values[signal_id].reset();
        forced_masks[signal_id].reset();
        return;
    }
    forced_values[signal_id] = std::make_unique<PackedLogic4>(std::move(value));
    forced_masks[signal_id] = std::make_unique<PackedLogic4>(std::move(mask));
}

void Interpreter::Impl::assign_slice(
    const SignalId signal_id,
    PackedLogic4 value,
    const std::size_t offset,
    const SignalChangeOrigin origin)
{
    if (package_static_initialization_active) {
        throw std::logic_error {
            "package static startup cannot assign a signal slice"
        };
    }
    require_writable_aggregate_signal(signal_id);
    const auto& signal = get_signal(signal_id);
    if (signal.systemverilog_scalar != SystemVerilogScalarKind::None
        || (signal_id < signal_container_aggregate_aliases.size()
            && signal_container_aggregate_aliases[signal_id])) {
        throw std::invalid_argument {
            "a procedural assign needs a plain register signal"
        };
    }
    if (offset > signal.initial_value.width()
        || value.width() > signal.initial_value.width() - offset) {
        throw std::invalid_argument("SimIR signal assign slice is out of range");
    }
    value = coerce_value_kind(std::move(value), signal.value_kind);
    auto [position, created] = assign_layers.try_emplace(signal_id);
    auto& layer = position->second;
    if (created) {
        layer.value = driven_values[signal_id];
        layer.mask = PackedLogic4(signal.initial_value.width(), Logic4::zero);
        if (forced_values[signal_id]) {
            // A force already on the signal stays above the new assign.
            layer.force_value
                = std::make_unique<PackedLogic4>(*forced_values[signal_id]);
            layer.force_mask
                = std::make_unique<PackedLogic4>(*forced_masks[signal_id]);
        }
    }
    insert_force_value(layer.value, value, offset);
    update_force_mask(layer.mask, offset, value.width(), true);
    compose_assign_force(signal_id, layer);
    publish_override_change(signal_id, origin);
}

void Interpreter::Impl::deassign_slice(
    const SignalId signal_id,
    const std::size_t offset,
    const std::size_t width,
    const SignalChangeOrigin origin)
{
    // Forcing, assigning or releasing writes values a ranged commit's
    // record does not describe (commit_slice_in_place).
    ranged_signal_commits.erase(signal_id);
    if (package_static_initialization_active) {
        throw std::logic_error {
            "package static startup cannot deassign a signal slice"
        };
    }
    const auto& signal = get_signal(signal_id);
    if (offset > signal.initial_value.width()
        || width > signal.initial_value.width() - offset) {
        throw std::invalid_argument(
            "SimIR signal deassign slice is out of range");
    }
    const auto position = assign_layers.find(signal_id);
    if (position == assign_layers.end()) {
        return;
    }
    auto& layer = position->second;
    // The register keeps the assigned value until its next procedural
    // assignment (IEEE 1364-2005 9.3.1).
    for (std::size_t bit = offset; bit < offset + width; ++bit) {
        if (layer.mask.get(bit) != Logic4::one) {
            continue;
        }
        if (driven_values[signal_id].is_logic9()) {
            driven_values[signal_id].set_logic9(
                bit, layer.value.get_logic9(bit));
        } else {
            driven_values[signal_id].set(bit, layer.value.get(bit));
        }
    }
    update_force_mask(layer.mask, offset, width, false);
    if (has_forced_bits(layer.mask)) {
        compose_assign_force(signal_id, layer);
    } else {
        // No assigned bit is left: the force alone, if any, is the override.
        forced_values[signal_id] = std::move(layer.force_value);
        forced_masks[signal_id] = std::move(layer.force_mask);
        assign_layers.erase(position);
    }
    publish_override_change(signal_id, origin);
}

void Interpreter::Impl::release_slice(
    const SignalId signal_id,
    const std::size_t offset,
    const std::size_t width,
    const SignalChangeOrigin origin,
    const bool port_segment)
{
    // Forcing, assigning or releasing writes values a ranged commit's
    // record does not describe (commit_slice_in_place).
    ranged_signal_commits.erase(signal_id);
    if (package_static_initialization_active) {
        throw std::logic_error {
            "package static startup cannot release a signal slice force"
        };
    }
    require_writable_aggregate_signal(signal_id);
    const auto& signal = get_signal(signal_id);
    if (signal.systemverilog_scalar != SystemVerilogScalarKind::None
        && (offset != 0 || width != signal.initial_value.width())) {
        throw std::invalid_argument {
            "SimIR scalar signals do not support partial release"
        };
    }
    if (offset > signal.initial_value.width()
        || width > signal.initial_value.width() - offset) {
        throw std::invalid_argument("SimIR signal release slice is out of range");
    }
    if (signal_id < signal_container_aggregate_aliases.size()
        && signal_container_aggregate_aliases[signal_id]) {
        const auto object
            = *signal_container_aggregate_aliases[signal_id];
        if (can_stage_container_alias_deposit(object)) {
            update_container_alias_force(object, nullptr, offset, width);
            return;
        }
        const auto& aliases = container_element_signal_aliases.at(object);
        const auto element_width
            = get_container_object(object).initial_value.type.element_width;
        const auto end = offset + width;
        begin_aggregate_signal_batch(signal_id);
        try {
            for (std::size_t ordinal = 0U;
                ordinal < aliases.size(); ++ordinal) {
                const auto& alias = *aliases[ordinal];
                const auto base = (aliases.size() - ordinal - 1U)
                    * element_width;
                const auto leaf_end = base + element_width;
                const auto begin = std::max(offset, base);
                const auto finish = std::min(end, leaf_end);
                if (begin >= finish) {
                    continue;
                }
                release_slice(alias.signal, begin - base, finish - begin,
                    origin);
            }
        } catch (...) {
            finish_aggregate_signal_batch(signal_id);
            throw;
        }
        finish_aggregate_signal_batch(signal_id);
        return;
    }
    if ((port_segment || port_force_layers.contains(signal_id))
        && release_port_force_layer(
            signal_id, offset, width, port_segment, origin)) {
        return;
    }
    if (const auto layer = assign_layers.find(signal_id);
        layer != assign_layers.end()) {
        auto& assigned = layer->second;
        if (assigned.force_mask) {
            update_force_mask(*assigned.force_mask, offset, width, false);
            if (!has_forced_bits(*assigned.force_mask)) {
                assigned.force_value.reset();
                assigned.force_mask.reset();
            }
        }
        compose_assign_force(signal_id, assigned);
        publish_override_change(signal_id, origin);
        return;
    }
    if (!forced_values[signal_id]) {
        return;
    }
    update_force_mask(*forced_masks[signal_id], offset, width, false);
    const bool any_forced = has_forced_bits(*forced_masks[signal_id]);
    if (!any_forced) {
        forced_values[signal_id].reset();
        forced_masks[signal_id].reset();
    }
    // A released net takes the value of its drivers at once (IEEE 1800-2023
    // 10.6.2), not a value deposited before the force; a net the v4 kernel
    // owns gets it from its drivers' members (rerun_kernel_drivers).
    const auto resolution = signal.resolution;
    if ((resolution == ResolutionKind::sv_wire
            || resolution == ResolutionKind::sv_wand
            || resolution == ResolutionKind::sv_wor)
        && (!driver_values.at(signal_id).empty()
            || external_driver_values.at(signal_id))
        && (signal_id >= static_kernel_owned_signal.size()
            || static_kernel_owned_signal[signal_id] == 0U)) {
        const auto resolved = resolved_driver_value(signal_id);
        auto& stored = driven_values[signal_id];
        if (resolved.width() == stored.width()) {
            auto kept = stored;
            for (auto bit = offset; bit < offset + width; ++bit) {
                if (kept.is_logic9() && resolved.is_logic9()) {
                    kept.set_logic9(bit, resolved.get_logic9(bit));
                } else {
                    kept.set(bit, resolved.get(bit));
                }
            }
            if (kept != stored) {
                stored = std::move(kept);
                note_aggregate_leaf_stored_change(signal_id);
            }
        }
    }
    // A released net of a user-defined nettype returns to its resolved
    // value (IEEE 1800-2023 6.6.7).
    if (resolution == ResolutionKind::user_function) {
        if (const auto resolver = vhdl_resolvers.find(signal_id);
            resolver != vhdl_resolvers.end()
            && resolver->second.systemverilog_nettype) {
            const auto found = vhdl_resolved_values.find(signal_id);
            const auto& resolved = found != vhdl_resolved_values.end()
                ? found->second
                : signal.initial_value;
            auto& stored = driven_values[signal_id];
            if (resolved.width() == stored.width()) {
                auto kept = stored;
                for (auto bit = offset; bit < offset + width; ++bit) {
                    kept.set(bit, resolved.get(bit));
                }
                if (kept != stored) {
                    stored = std::move(kept);
                    note_aggregate_leaf_stored_change(signal_id);
                }
            }
        }
    }
    publish_override_change(signal_id, origin);
}

PackedLogic4 Interpreter::Impl::apply_driver_force(
    const SignalId signal_id,
    const ProcessId process,
    PackedLogic4 value,
    const ForcedDriverMapView* const override_maps) const
{
    const auto* const values = override_maps == nullptr
        ? forced_driver_values.at(signal_id).get()
        : override_maps->values;
    if (values == nullptr) {
        if (override_maps != nullptr && override_maps->masks != nullptr) {
            throw std::logic_error {
                "driver force masks have no prepared value map"
            };
        }
        return value;
    }
    const auto* const masks = override_maps == nullptr
        ? forced_driver_masks.at(signal_id).get()
        : override_maps->masks;
    if (masks == nullptr) {
        throw std::logic_error { "forced drivers have no force-mask map" };
    }
    const auto forced = values->find(process);
    if (forced == values->end()) {
        return value;
    }
    const auto mask = masks->find(process);
    if (mask == masks->end()) {
        throw std::logic_error { "forced driver has no force mask" };
    }
    if (!value.is_logic9() && !forced->second.is_logic9()
        && !mask->second.is_logic9()
        && value.width() > 0U && value.width() <= 64U
        && forced->second.width() == value.width()
        && mask->second.width() == value.width()) {
        const auto mask_word = mask->second.unchecked_low_word();
        value.assign_word(runtime::apply_force_word(
            value.unchecked_low_word(), forced->second.unchecked_low_word(),
            mask_word.aval & ~mask_word.bval));
        return value;
    }
    for (std::size_t bit = 0; bit < value.width(); ++bit) {
        if (mask->second.get(bit) != Logic4::one) {
            continue;
        }
        if (value.is_logic9()) {
            value.set_logic9(bit, forced->second.get_logic9(bit));
        } else {
            value.set(bit, forced->second.get(bit));
        }
    }
    return value;
}

Logic4 Interpreter::Impl::driver_force_logic4_at(
    const SignalId signal_id,
    const ProcessId process,
    const PackedLogic4& value,
    const std::size_t bit) const
{
    const auto& values = forced_driver_values.at(signal_id);
    if (!values) {
        return value.get(bit);
    }
    const auto forced = values->find(process);
    if (forced == values->end()) {
        return value.get(bit);
    }
    const auto& masks = forced_driver_masks.at(signal_id);
    const auto mask = masks->find(process);
    if (mask == masks->end()) {
        throw std::logic_error { "forced driver has no force mask" };
    }
    return mask->second.get(bit) == Logic4::one
        ? forced->second.get(bit)
        : value.get(bit);
}

void Interpreter::Impl::force_driver_slice(
    const ProcessId process,
    const SignalId signal_id,
    PackedLogic4 value,
    const std::size_t offset,
    const bool whole_signal)
{
    if (package_static_initialization_active) {
        throw std::logic_error {
            "package static startup cannot force a driver signal slice"
        };
    }
    require_writable_aggregate_signal(signal_id);
    const auto& signal = get_signal(signal_id);
    if (offset > signal.initial_value.width()
        || value.width() > signal.initial_value.width() - offset) {
        throw std::invalid_argument {
            "SimIR driver force slice is out of range"
        };
    }
    if (signal_id < signal_container_aggregate_aliases.size()
        && signal_container_aggregate_aliases[signal_id]) {
        const auto object
            = *signal_container_aggregate_aliases[signal_id];
        if (!whole_signal
            && update_container_alias_driver_force(
                object, process, &value, offset, value.width())) {
            return;
        }
        const auto& aliases = container_element_signal_aliases.at(object);
        const auto element_width
            = get_container_object(object).initial_value.type.element_width;
        const auto end = offset + value.width();
        begin_aggregate_signal_batch(
            signal_id, capture_signal_change_origin(process));
        try {
            for (std::size_t ordinal = 0U;
                ordinal < aliases.size(); ++ordinal) {
                const auto& alias = *aliases[ordinal];
                const auto base = (aliases.size() - ordinal - 1U)
                    * element_width;
                const auto leaf_end = base + element_width;
                const auto begin = std::max(offset, base);
                const auto finish = std::min(end, leaf_end);
                if (begin >= finish) {
                    continue;
                }
                force_driver_slice(
                    process, alias.signal,
                    value.extract_bits(begin - offset, finish - begin),
                    begin - base, whole_signal);
            }
        } catch (...) {
            finish_aggregate_signal_batch(signal_id);
            throw;
        }
        finish_aggregate_signal_batch(signal_id);
        return;
    }
    // (A signal with no source has only its own value, which a release
    // returns to.)
    if (signal.resolution == ResolutionKind::none
        || (driver_values.at(signal_id).empty()
            && !external_driver_values.at(signal_id))) {
        force_slice(signal_id, std::move(value), offset);
        return;
    }
    value = coerce_value_kind(std::move(value), signal.value_kind);
    auto& forced = forced_driver_values.at(signal_id);
    auto& masks = forced_driver_masks.at(signal_id);
    if (!forced) {
        forced = std::make_unique<ForcedDriverMap>();
        masks = std::make_unique<ForcedDriverMap>();
    }
    // `force out` forces the driving value of the signal, whatever its
    // drivers are (IEEE 1076-2019 14.7.3.2 b), and adds no driver (10.5.2.1
    // NOTE 1).
    const auto* const driver = whole_signal
        ? nullptr : driver_values.at(signal_id).find(process);
    const auto owner = driver != nullptr ? process : signal_driving_force;
    auto [forced_entry, inserted] = forced->try_emplace(
        owner, driver != nullptr ? driver->value : driven_values[signal_id]);
    if (inserted) {
        masks->emplace(
            owner,
            PackedLogic4 { signal.initial_value.width(), Logic4::zero });
    }
    insert_force_value(forced_entry->second, value, offset);
    auto& mask = masks->at(owner);
    update_force_mask(mask, offset, value.width(), true);
    refresh_direct_single_driver_route(signal_id);
    auto resolved = resolved_driver_value(signal_id);
    const bool stored_changed = driven_values[signal_id] != resolved;
    driven_values[signal_id] = resolved;
    if (stored_changed) {
        note_aggregate_leaf_stored_change(signal_id);
    }
    publish(signal_id, apply_force(signal_id, std::move(resolved)));
    if (stored_changed) {
        publish_container_signal_aliases(signal_id);
    }
    mark_switch_network_dirty(signal_id);
    refresh_switch_network();
}

void Interpreter::Impl::release_driver_slice(
    const ProcessId process,
    const SignalId signal_id,
    const std::size_t offset,
    const std::size_t width)
{
    if (package_static_initialization_active) {
        throw std::logic_error {
            "package static startup cannot release a driver signal "
            "slice force"
        };
    }
    require_writable_aggregate_signal(signal_id);
    const auto& signal = get_signal(signal_id);
    if (offset > signal.initial_value.width()
        || width > signal.initial_value.width() - offset) {
        throw std::invalid_argument {
            "SimIR driver release slice is out of range"
        };
    }
    if (signal_id < signal_container_aggregate_aliases.size()
        && signal_container_aggregate_aliases[signal_id]) {
        const auto object
            = *signal_container_aggregate_aliases[signal_id];
        if (update_container_alias_driver_force(
                object, process, nullptr, offset, width)) {
            return;
        }
        const auto& aliases = container_element_signal_aliases.at(object);
        const auto element_width
            = get_container_object(object).initial_value.type.element_width;
        const auto end = offset + width;
        begin_aggregate_signal_batch(
            signal_id, capture_signal_change_origin(process));
        try {
            for (std::size_t ordinal = 0U;
                ordinal < aliases.size(); ++ordinal) {
                const auto& alias = *aliases[ordinal];
                const auto base = (aliases.size() - ordinal - 1U)
                    * element_width;
                const auto leaf_end = base + element_width;
                const auto begin = std::max(offset, base);
                const auto finish = std::min(end, leaf_end);
                if (begin >= finish) {
                    continue;
                }
                release_driver_slice(
                    process, alias.signal, begin - base, finish - begin);
            }
        } catch (...) {
            finish_aggregate_signal_batch(signal_id);
            throw;
        }
        finish_aggregate_signal_batch(signal_id);
        return;
    }
    if (signal.resolution == ResolutionKind::none
        || (driver_values.at(signal_id).empty()
            && !external_driver_values.at(signal_id))) {
        release_slice(signal_id, offset, width);
        return;
    }
    auto& forced = forced_driver_values.at(signal_id);
    auto& masks = forced_driver_masks.at(signal_id);
    if (!forced) {
        return;
    }
    bool released { };
    for (const auto owner : { process, signal_driving_force }) {
        const auto forced_entry = forced->find(owner);
        const auto mask_entry = masks->find(owner);
        if (forced_entry == forced->end() || mask_entry == masks->end()) {
            continue;
        }
        released = true;
        update_force_mask(mask_entry->second, offset, width, false);
        if (!has_forced_bits(mask_entry->second)) {
            forced->erase(forced_entry);
            masks->erase(mask_entry);
        }
    }
    if (!released) {
        return;
    }
    if (forced->empty()) {
        forced.reset();
        masks.reset();
    }
    refresh_direct_single_driver_route(signal_id);
    auto resolved = resolved_driver_value(signal_id);
    const bool stored_changed = driven_values[signal_id] != resolved;
    driven_values[signal_id] = resolved;
    if (stored_changed) {
        note_aggregate_leaf_stored_change(signal_id);
    }
    publish(signal_id, apply_force(signal_id, std::move(resolved)));
    if (stored_changed) {
        publish_container_signal_aliases(signal_id);
    }
    mark_switch_network_dirty(signal_id);
    refresh_switch_network();
}

void Interpreter::Impl::force_slice_from_process(const ProcessId process,
    const SignalId signal_id, PackedLogic4 value, const std::size_t offset,
    const bool driving_value, const bool port_segment,
    const bool one_driver)
{
    const auto apply = [this, process, signal_id, driving_value, one_driver](
                           PackedLogic4 forced, const std::size_t at) {
        if (driving_value) {
            force_driver_slice(process, signal_id, std::move(forced), at,
                !one_driver
                    && processes.scheduling_domain(process)
                        != ProcessSchedulingDomain::systemverilog);
        } else {
            force_slice(signal_id, std::move(forced), at);
        }
    };
    const auto forced_width = value.width();
    if (processes.scheduling_domain(process)
        == ProcessSchedulingDomain::systemverilog) {
        const auto delayed_before = net_delay_force_before
            ? net_delay_force_before(signal_id) : std::nullopt;
        if (driving_value) {
            apply(std::move(value), offset);
        } else {
            force_slice(signal_id, std::move(value), offset,
                capture_signal_change_origin(process), port_segment);
        }
        if (delayed_before) {
            net_delay_force_after(signal_id, ForeignNetDelayKind::force,
                delayed_before, offset, forced_width);
        }
        if (force_statement_hook) {
            force_statement_hook(
                process, signal_id, offset, forced_width, false);
        }
        return;
    }
    // A VHDL force only schedules; the drivers take it in this cycle's
    // update (IEEE 1076-2019 10.5.2.1, 14.7.5.3 c).
    const auto width = get_signal(signal_id).initial_value.width();
    if (offset > width || forced_width > width - offset) {
        throw std::invalid_argument { "SimIR force slice is out of range" };
    }
    if (force_statement_hook) {
        force_statement_hook(process, signal_id, offset, forced_width, false);
    }
    scheduler.schedule(SchedulerPhase::update, process,
        [apply, offset, value = std::move(value)](Scheduler&) mutable {
            apply(std::move(value), offset);
        });
}

void Interpreter::Impl::release_slice_from_process(const ProcessId process,
    const SignalId signal_id, const std::size_t offset,
    const std::size_t width, const bool driving_value,
    const bool port_segment)
{
    const auto apply = [this, process, signal_id, offset, width,
                           driving_value] {
        if (driving_value) {
            release_driver_slice(process, signal_id, offset, width);
        } else {
            release_slice(signal_id, offset, width);
        }
    };
    if (processes.scheduling_domain(process)
        == ProcessSchedulingDomain::systemverilog) {
        const auto delayed_before = net_delay_force_before
            ? net_delay_force_before(signal_id) : std::nullopt;
        if (driving_value) {
            apply();
        } else {
            release_slice(signal_id, offset, width,
                capture_signal_change_origin(process), port_segment);
        }
        if (delayed_before) {
            net_delay_force_after(signal_id, ForeignNetDelayKind::release,
                delayed_before, offset, width);
        }
        if (force_statement_hook) {
            force_statement_hook(process, signal_id, offset, width, true);
        }
        return;
    }
    const auto signal_width = get_signal(signal_id).initial_value.width();
    if (offset > signal_width || width > signal_width - offset) {
        throw std::invalid_argument { "SimIR release slice is out of range" };
    }
    if (force_statement_hook) {
        force_statement_hook(process, signal_id, offset, width, true);
    }
    scheduler.schedule(SchedulerPhase::update, process,
        [apply](Scheduler&) { apply(); });
}

bool Interpreter::Impl::update_container_alias_driver_force(
    const ContainerObjectId object,
    const ProcessId process,
    const PackedLogic4* value,
    const std::size_t offset,
    const std::size_t width)
{
    if (!can_stage_container_alias_deposit(object)
        || process >= processes.size()
        || has_bidirectional_switches) {
        return false;
    }

    const auto& container = get_container_object(object).initial_value;
    const auto& type = container.type;
    const auto& aliases = container_element_signal_aliases.at(object);
    const auto proxy_signal
        = container_aggregate_signal_aliases.at(object)->signal;
    const auto proxy_width = static_cast<std::size_t>(
        get_signal(proxy_signal).initial_value.width());
    if (!type.fixed || type.dimensions.empty()
        || type.element_kind != ContainerElementKind::Packed
        || type.element_width == 0U || aliases.empty()
        || aliases.size() != container.elements.size()
        || offset > proxy_width
        || width > proxy_width - offset) {
        return false;
    }

    const auto& program = processes.program_view(process);
    if (program.switch_source() || program.switch_bidirectional()
        || program.switch_target()) {
        return false;
    }

    const auto end = offset + width;
    const auto element_width = static_cast<std::size_t>(type.element_width);
    if (proxy_width % element_width != 0U
        || proxy_width / element_width != aliases.size()) {
        return false;
    }

    // Decide admission for the entire family before allocating replacements or
    // changing any driver-force state. Resolution reuses the ordinary packed
    // resolver with a view of the prepared force maps. Implicit, charge, owned,
    // and switch-connected drivers remain on the conservative fallback.
    std::vector<std::uint8_t> selected(aliases.size());
    for (std::size_t ordinal = 0U; ordinal < aliases.size(); ++ordinal) {
        const auto& alias = *aliases[ordinal];
        const auto signal_id = alias.signal;
        const auto base = (aliases.size() - ordinal - 1U) * element_width;
        const auto begin = std::max(offset, base);
        const auto finish = std::min(end, base + element_width);
        const auto& signal = get_signal(signal_id);
        const auto& records = driver_values.at(signal_id);
        if (signal.resolution != ResolutionKind::sv_wire
            || signal.value_kind != ValueKind::logic4
            || signal.initial_value.width() != type.element_width
            || signal.has_implicit_driver || signal.has_charge_strength) {
            return false;
        }
        const auto& external = external_driver_values.at(signal_id);
        if (external
            && (external->is_logic9()
                || external->width() != signal.initial_value.width())) {
            return false;
        }
        bool compatible_records = true;
        records.for_each_in_process_order(
            [&](const DriverRecord& record) {
                compatible_records = compatible_records
                    && !record.value.is_logic9()
                    && record.value.width() == signal.initial_value.width();
            });
        if (!compatible_records) {
            return false;
        }
        if (begin >= finish) {
            continue;
        }
        const auto* owner_record = records.find(process);
        if (owner_record == nullptr) {
            return false;
        }
        const auto has_values = static_cast<bool>(
            forced_driver_values.at(signal_id));
        const auto has_masks = static_cast<bool>(
            forced_driver_masks.at(signal_id));
        if (has_values != has_masks) {
            return false;
        }
        if (has_values
            && forced_driver_values.at(signal_id)->contains(process)
                != forced_driver_masks.at(signal_id)->contains(process)) {
            return false;
        }
        if (value != nullptr
            || (has_values
                && forced_driver_values.at(signal_id)->contains(process))) {
            selected[ordinal] = 1U;
        }
    }

    std::vector<ContainerAliasDriverForceUpdate> updates(aliases.size());
    std::vector<PackedLogic4> resolved_values;
    resolved_values.reserve(aliases.size());
    for (const auto& alias : aliases) {
        resolved_values.push_back(driven_values.at(alias->signal));
    }

    bool any_update { };
    for (std::size_t ordinal = 0U; ordinal < aliases.size(); ++ordinal) {
        if (selected[ordinal] == 0U) {
            continue;
        }
        const auto signal_id = aliases[ordinal]->signal;
        const auto base = (aliases.size() - ordinal - 1U) * element_width;
        const auto begin = std::max(offset, base);
        const auto finish = std::min(end, base + element_width);
        const auto local_offset = begin - base;
        const auto local_width = finish - begin;
        const auto& records = driver_values.at(signal_id);
        const auto* owner_record = records.find(process);
        if (owner_record == nullptr) {
            return false;
        }

        auto& update = updates[ordinal];
        const auto& old_values = forced_driver_values.at(signal_id);
        const auto& old_masks = forced_driver_masks.at(signal_id);
        if (old_values) {
            update.values = std::make_unique<ForcedDriverMap>(*old_values);
            update.masks = std::make_unique<ForcedDriverMap>(*old_masks);
        } else if (value != nullptr) {
            update.values = std::make_unique<ForcedDriverMap>();
            update.masks = std::make_unique<ForcedDriverMap>();
        }

        if (value != nullptr) {
            auto forced = update.values->find(process);
            if (forced == update.values->end()) {
                update.values->emplace(process, owner_record->value);
                forced = update.values->find(process);
                update.masks->emplace(
                    process,
                    PackedLogic4 {
                        get_signal(signal_id).initial_value.width(),
                        Logic4::zero
                    });
            }
            const auto mask = update.masks->find(process);
            if (mask == update.masks->end()) {
                return false;
            }
            auto fragment = coerce_value_kind(
                value->extract_bits(begin - offset, local_width),
                ValueKind::logic4);
            insert_force_value(forced->second, fragment, local_offset);
            update_force_mask(
                mask->second, local_offset, local_width, true);
        } else {
            auto forced = update.values->find(process);
            auto mask = update.masks->find(process);
            if (forced == update.values->end()
                || mask == update.masks->end()) {
                continue;
            }
            update_force_mask(
                mask->second, local_offset, local_width, false);
            if (!has_forced_bits(mask->second)) {
                update.values->erase(forced);
                update.masks->erase(mask);
                if (update.values->empty()) {
                    update.values.reset();
                    update.masks.reset();
                }
            }
        }

        update.active = true;
        any_update = true;

        const auto override_maps = ForcedDriverMapView {
            update.values.get(), update.masks.get()
        };
        resolved_values[ordinal] = resolved_local_driver_value(
            signal_id, &override_maps);
        update.effective_current = apply_force(
            signal_id, resolved_values[ordinal]);
    }

    if (!any_update) {
        return true;
    }
    publish_container_alias_family(
        object, resolved_values, capture_signal_change_origin(process), { },
        selected, updates);
    return true;
}

[[nodiscard]] PackedLogic4 Interpreter::Impl::initial_driver_value(
    const SignalId signal_id, const std::optional<ProcessId> process) const
{
    const auto& signal = get_signal(signal_id);
    if (process && !vhdl_driver_initials.empty()) {
        if (const auto own = vhdl_driver_initials.find(
                vhdl_driver_initial_key(signal_id, *process));
            own != vhdl_driver_initials.end()) {
            return coerce_value_kind(own->second, signal.value_kind);
        }
    }
    if (signal.resolution == ResolutionKind::user_function) {
        if (const auto declared = vhdl_driver_initial_values.find(signal_id);
            declared != vhdl_driver_initial_values.end()) {
            return declared->second;
        }
    }
    if (signal.value_kind == ValueKind::logic9) {
        // Each driver starts at the signal's default value (IEEE 1076-2008
        // 14.7.5.2).
        if (signal.initial_value.is_logic9()) {
            return signal.initial_value;
        }
        auto result = PackedLogic4 {
            signal.initial_value.width(), Logic4::x
        };
        result.fill(Logic9::u);
        return result;
    }
    const auto initial = signal.resolution == ResolutionKind::sv_wire
            || signal.resolution == ResolutionKind::sv_wand
            || signal.resolution == ResolutionKind::sv_wor
        ? Logic4::z
        : signal.resolution == ResolutionKind::vhdl_user_or
        ? Logic4::zero
        : signal.resolution == ResolutionKind::vhdl_user_and
        ? Logic4::one
        : Logic4::x;
    return PackedLogic4 { signal.initial_value.width(), initial };
}

PackedLogic4 Interpreter::Impl::run_vhdl_resolver(const SignalId signal_id)
{
    const auto& resolver = vhdl_resolvers.at(signal_id);
    const auto& signal = get_signal(signal_id);
    const auto width = signal.initial_value.width();
    // Disconnected drivers of a guarded signal do not take part (IEEE
    // 1076-2008 14.7.3.2).
    // A dormant driver (a foreign architecture's placeholder before a
    // program created the driver, 20.4.2) is no source either (14.7.3.1).
    // A source whose subelements are all determined by the null transaction
    // is no source; it is an error if only some are (14.7.3.2).
    const auto nulls = vhdl_null_elements.find(signal_id);
    const auto disconnected = [&](const ProcessId driver) {
        if (vhdl_disconnected_drivers.contains({ signal_id, driver })) {
            return true;
        }
        if (nulls == vhdl_null_elements.end()) {
            return false;
        }
        const auto found = nulls->second.find(driver);
        if (found == nulls->second.end()) {
            return false;
        }
        const auto count = static_cast<std::size_t>(std::ranges::count_if(
            found->second, [](const std::uint8_t kind) { return kind != 0U; }));
        if (count != 0U && count != found->second.size()) {
            throw VhdlPartialNullSourceError(get_signal_cold(signal_id).name);
        }
        return count != 0U;
    };
    std::vector<ProcessId> connected;
    connected.reserve(resolver.drivers.size());
    for (const auto driver : resolver.drivers) {
        if (!disconnected(driver)
            && (dormant_driver_regions.empty()
                || !dormant_driver_regions.contains({ driver, signal_id }))) {
            connected.push_back(driver);
        }
    }
    // The drivers a foreign architecture created follow the declared ones.
    if (!vhdl_created_drivers.empty()) {
        if (const auto created = vhdl_created_drivers.find(signal_id);
            created != vhdl_created_drivers.end()) {
            for (const auto driver : created->second) {
                if (!disconnected(driver)) {
                    connected.push_back(driver);
                }
            }
        }
    }
    const auto count = connected.size();
    auto program_process = resolver.process;
    auto program_input = resolver.input;
    auto program_output = resolver.output;
    bool dynamic_count { };
    if (count != resolver.drivers.size()) {
        // A register keeps its value while every driver is disconnected,
        // and a signal with no source (its drivers dormant) its default;
        // only a bus calls the function with a null array (14.7.3.2),
        // whose result elaboration evaluated (null_value).
        if (count == 0U && resolver.guarded_kind == 1U && resolver.null_value) {
            return coerce_value_kind(*resolver.null_value, signal.value_kind);
        }
        if (count == 0U
            && (resolver.guarded_kind != 1U
                || (!resolver.variants.empty()
                    && resolver.variants.front().process
                        == std::numeric_limits<ProcessId>::max()))) {
            const auto found = vhdl_resolved_values.find(signal_id);
            return found != vhdl_resolved_values.end()
                ? found->second
                : signal.initial_value;
        }
        const auto* variant = count < resolver.variants.size()
            && resolver.variants[count].process
                != std::numeric_limits<ProcessId>::max()
            ? &resolver.variants[count]
            : nullptr;
        if (variant == nullptr) {
            // More created drivers than the fixed programs serve: the last
            // program takes the count at run time (VhdlResolverVariant).
            variant = resolver.dynamic_variant();
        }
        // The program at the dynamic entry takes the count whichever way it
        // was chosen: a count equal to its index selects it directly.
        dynamic_count = variant != nullptr
            && variant == resolver.dynamic_variant();
        if (variant == nullptr) {
            throw std::invalid_argument {
                "VHDL resolved signal has no resolver for its connected "
                "drivers"
            };
        }
        program_process = variant->process;
        program_input = variant->input;
        program_output = variant->output;
    }
    PackedLogic4 driving { width * count, Logic4::x };
    if (signal.value_kind == ValueKind::logic9) {
        driving.fill(Logic9::u);
    }
    auto& values = driver_values.at(signal_id);
    for (std::size_t index = 0U; index < count; ++index) {
        // The leftmost element of the driving-value array is the first
        // driver, held in the most significant position.
        const auto* record = values.find(connected[index]);
        const auto& value = record != nullptr
            ? record->value
            : vhdl_driver_initial_values.at(signal_id);
        driving.insert_bits(value, (count - 1U - index) * width);
    }
    if (static_kernel && static_kernel->resolver_member(program_process)) {
        // The program is a kernel member (StaticKernel::run_resolver).
        return coerce_value_kind(
            static_kernel->run_resolver(program_process,
                count != 0U ? std::optional { std::move(driving) } : std::nullopt,
                program_input, program_output,
                dynamic_count
                    ? std::optional { PackedLogic4::from_aval_bval(
                          64U, count, 0U) }
                    : std::nullopt),
            signal.value_kind);
    }
    auto& process = get_process(program_process);
    if (count != 0U) {
        get_register(process, program_input) = std::move(driving);
    }
    if (dynamic_count) {
        // The register after the input holds the driver count.
        get_register(process, program_input + 1U)
            = PackedLogic4::from_aval_bval(64U, count, 0U);
    }
    // Each resolution is one complete pass of the program, which halts.
    process.pc = 0U;
    process.halted = false;
    execute(program_process);
    return coerce_value_kind(
        get_register(process, program_output), signal.value_kind);
}

void Interpreter::Impl::schedule_vhdl_disconnect(
    const ProcessId process, const SignalId signal,
    const SimulationTick delay)
{
    if (!vhdl_resolvers.contains(signal)) {
        return;
    }
    if (delay > std::numeric_limits<SimulationTick>::max() - scheduler.now()) {
        throw std::overflow_error(
            "simulation time overflow while scheduling a disconnection");
    }
    // The null transaction replaces this driver's later transactions
    // (10.5.2.2).
    const auto time = scheduler.now() + delay;
    const auto width = driven_values[signal].width();
    for (std::size_t bit = 0; bit < width; ++bit) {
        const auto driver = projected_drivers.find(ProjectedDriverKey {
            process, signal, static_cast<std::uint32_t>(bit) });
        if (driver == projected_drivers.end()) {
            continue;
        }
        auto& transactions = driver->second.transactions;
        const auto first = std::lower_bound(transactions.begin(),
            transactions.end(), time,
            [](const ProjectedTransaction& transaction,
                const SimulationTick candidate) {
                return transaction.time < candidate;
            });
        for (auto transaction = first; transaction != transactions.end();
            ++transaction) {
            scheduler.cancel(transaction->handle);
        }
        transactions.erase(first, transactions.end());
    }
    if (delay > std::numeric_limits<SimulationTick>::max() - scheduler.now()) {
        throw std::overflow_error(
            "simulation time overflow while scheduling event");
    }
    // The null transaction deletes the driver's later null transactions too.
    auto& nulls = vhdl_pending_disconnects[std::pair { signal, process }];
    std::erase_if(nulls, [&](const SimulationTick pending) { return pending >= time; });
    nulls.push_back(time);
    scheduler.schedule_internal_at(scheduler.now() + delay,
        SchedulerPhase::update, process,
        events::make<events::DriverDisconnect>(
            events::DriverDisconnect::Payload { this, process, signal }));
}

void Interpreter::Impl::apply_vhdl_null_transaction(const ProcessId process,
    const SignalId signal, const std::size_t offset, const std::size_t width,
    const std::uint8_t kind)
{
    const auto signal_width = driven_values[signal].width();
    if (width == 0U || offset > signal_width || width > signal_width - offset) {
        throw std::invalid_argument(
            "null transaction range is outside its target signal");
    }
    if (vhdl_resolvers.contains(signal)) {
        // A guarded signal whose resolution function is the design's own
        // (6.4.2.3): the null transaction makes the elements of the driver
        // null, and a driver whose elements are all null is no source
        // (14.7.3.2) until a value transaction reconnects it; a source
        // with only some elements null is an error, found when the signal
        // is resolved. The update commit resolves it again after this
        // cycle's transactions (DriverDisconnect).
        auto& elements = vhdl_null_elements[signal][process];
        auto changed = elements.empty();
        elements.resize(signal_width, 0U);
        for (std::size_t index = offset; index < offset + width; ++index) {
            changed = changed || elements[index] != kind;
            elements[index] = kind;
        }
        if (std::ranges::all_of(elements,
                [](const std::uint8_t element) { return element != 0U; })) {
            changed = vhdl_disconnected_drivers.insert({ signal, process }).second
                || changed;
        }
        if (changed) {
            queue_vhdl_conversion(signal);
        }
        return;
    }
    if (get_signal(signal).value_kind != ValueKind::logic9) {
        return;
    }
    auto& drivers = vhdl_null_elements[signal];
    const bool first = drivers.empty();
    auto& elements = drivers[process];
    elements.resize(signal_width, 0U);
    std::fill_n(elements.begin() + static_cast<std::ptrdiff_t>(offset), width,
        kind);
    if (first) {
        // The signal is no longer its sole driver's value
        // (resolved_guarded_driver_value).
        refresh_direct_single_driver_route(signal);
    }
    // The signal is resolved again in this update phase, without the
    // element (14.7.3.2): the driver's value is staged as it is.
    stage_update_slice(process, signal,
        driver_slot(process, signal).extract_bits(offset, width), offset);
}

void Interpreter::Impl::reconnect_vhdl_null_elements(const ProcessId process,
    const SignalId signal, const std::size_t offset, const std::size_t width)
{
    if (vhdl_null_elements.empty()) {
        return;
    }
    const auto found = vhdl_null_elements.find(signal);
    if (found == vhdl_null_elements.end()) {
        return;
    }
    const auto driver = found->second.find(process);
    if (driver == found->second.end()) {
        return;
    }
    auto& elements = driver->second;
    for (std::size_t bit = offset; bit < offset + width && bit < elements.size();
         ++bit) {
        elements[bit] = 0U;
    }
    if (!vhdl_disconnected_drivers.empty() && vhdl_resolvers.contains(signal)) {
        // A source with an element reconnected is no longer wholly null.
        vhdl_disconnected_drivers.erase({ signal, process });
    }
    if (std::ranges::all_of(elements,
            [](const std::uint8_t kind) { return kind == 0U; })) {
        found->second.erase(driver);
        if (found->second.empty()) {
            vhdl_null_kept.erase(signal);
            vhdl_null_elements.erase(found);
        }
    }
}

void Interpreter::Impl::publish_vhdl_null_elements(const ProcessId process,
    const SignalId signal, std::vector<std::uint8_t> kinds,
    const PackedLogic4& kept)
{
    const bool none = std::ranges::all_of(kinds,
        [](const std::uint8_t kind) { return kind == 0U; });
    auto found = vhdl_null_elements.find(signal);
    if (vhdl_resolvers.contains(signal)) {
        // The kernel's null elements of a source of a signal with a
        // resolution function of the design's own (apply_vhdl_null_transaction):
        // the host resolves it again when they change.
        const auto previous = found != vhdl_null_elements.end()
                && found->second.contains(process)
            ? found->second.at(process)
            : std::vector<std::uint8_t> { };
        const bool wholly = !none && !kinds.empty()
            && std::ranges::all_of(kinds,
                [](const std::uint8_t kind) { return kind != 0U; });
        bool changed = (none ? std::vector<std::uint8_t> { } : kinds) != previous;
        if (wholly) {
            changed = vhdl_disconnected_drivers.insert({ signal, process }).second
                || changed;
        } else {
            changed = vhdl_disconnected_drivers.erase({ signal, process }) != 0U
                || changed;
        }
        if (none) {
            if (found != vhdl_null_elements.end()) {
                found->second.erase(process);
                if (found->second.empty()) {
                    vhdl_null_elements.erase(found);
                }
            }
        } else {
            vhdl_null_elements[signal].insert_or_assign(process, std::move(kinds));
        }
        if (changed) {
            queue_vhdl_conversion(signal);
        }
        return;
    }
    if (none) {
        if (found == vhdl_null_elements.end()) {
            return;
        }
        found->second.erase(process);
        if (found->second.empty()) {
            vhdl_null_kept.erase(signal);
            vhdl_null_elements.erase(found);
        } else {
            vhdl_null_kept.insert_or_assign(signal, kept);
        }
        return;
    }
    const bool first = found == vhdl_null_elements.end();
    vhdl_null_elements[signal].insert_or_assign(process, std::move(kinds));
    vhdl_null_kept.insert_or_assign(signal, kept);
    if (first) {
        refresh_direct_single_driver_route(signal);
    }
}

PackedLogic4 Interpreter::Impl::resolved_guarded_driver_value(
    const SignalId signal_id,
    const std::map<ProcessId, std::vector<std::uint8_t>>& nulls,
    const ForcedDriverMapView* const override_maps) const
{
    // The std_logic resolution of each element's connected sources (IEEE
    // 1076-2019 14.7.3.2): an element whose driver a null transaction
    // disconnected is no source. An element with no connected source is
    // 'Z' if a bus driver of it is disconnected (std_logic_1164's resolved
    // of a null array) and otherwise keeps its value (a register's, or one
    // no process drives); its unforced stored value, as for the elements of
    // scalar driver regions.
    const auto& values = driver_values.at(signal_id);
    struct Source {
        const DriverRecord* record { };
        PackedLogic4 value;
        const std::vector<std::uint8_t>* nulls { };
    };
    std::vector<Source> sources;
    sources.reserve(values.size());
    values.for_each_in_process_order([&](const DriverRecord& record) {
        const auto found = nulls.find(record.process);
        sources.push_back({ &record,
            apply_driver_force(
                signal_id, record.process, record.value, override_maps),
            found != nulls.end() ? &found->second : nullptr });
    });
    const auto& external = external_driver_values.at(signal_id);
    // A kernel-owned signal keeps the kernel's value (vhdl_null_kept).
    const auto kept = vhdl_null_kept.find(signal_id);
    auto result = kept != vhdl_null_kept.end()
            && kept->second.width() == driven_values.at(signal_id).width()
        ? kept->second
        : driven_values.at(signal_id);
    for (std::size_t bit = 0U; bit < result.width(); ++bit) {
        bool has_source { };
        bool bus_null { };
        auto resolved = Logic9::z;
        const auto add = [&](const Logic9 value) {
            resolved = has_source ? runtime::resolve(resolved, value) : value;
            has_source = true;
        };
        for (const auto& source : sources) {
            if (source.record->scalar_regions
                && std::ranges::none_of(*source.record->scalar_regions,
                    [bit](const Process::DriverRegion& region) {
                        return bit >= region.offset
                            && bit - region.offset < region.width;
                    })) {
                continue;
            }
            if (source.nulls != nullptr && bit < source.nulls->size()
                && (*source.nulls)[bit] != 0U) {
                bus_null = bus_null || (*source.nulls)[bit] == 1U;
                continue;
            }
            add(source.value.get_logic9(bit));
        }
        if (external) {
            add(external->get_logic9(bit));
        }
        if (has_source) {
            result.set_logic9(bit, resolved);
        } else if (bus_null) {
            result.set_logic9(bit, Logic9::z);
        }
    }
    return result;
}

bool Interpreter::Impl::run_vhdl_conversion_drivers(
    const SignalId signal_id, const bool initializing)
{
    const auto found = vhdl_conversion_drivers.find(signal_id);
    if (found == vhdl_conversion_drivers.end()) {
        return false;
    }
    const bool resolver = vhdl_resolvers.contains(signal_id);
    const auto& signal = get_signal(signal_id);
    for (const auto& driver : found->second) {
        // One pass of the program: a kernel member's
        // (StaticKernel::run_resolver), or the reference's.
        const auto output = [&] {
            if (static_kernel && static_kernel->resolver_member(driver.program)) {
                return static_kernel->run_resolver(
                    driver.program, std::nullopt, driver.output, driver.output);
            }
            auto& process = get_process(driver.program);
            process.pc = 0U;
            process.halted = false;
            execute(driver.program);
            return get_register(process, driver.output);
        }();
        if (driver.offset) {
            auto part = output;
            if (initializing && signal.resolution != ResolutionKind::none) {
                // A subelement source of a resolved signal starts at its
                // program's value; the signal's initial value resolves its
                // sources (IEEE 1076-2008 14.7.3.2, 14.7.5.2).
                auto& slot = driver_slot(driver.stub, signal_id);
                slot = insert_value(slot, part, *driver.offset);
                continue;
            }
            // A subelement driver of an unresolved signal: its initial
            // value is part of the signal's (IEEE 1076-2008 14.7.5.2).
            if (initializing) {
                auto& slot = driver_slot(driver.stub, signal_id);
                auto whole = signals[signal_id].initial_value;
                slot = whole;
                // A STD_ULOGIC part keeps its nine values (IEEE 1076-2008
                // 16.7): 'H' is no '1' in the signal's initial value.
                const bool nine = signal.value_kind == ValueKind::logic9;
                for (std::size_t bit { }; bit < part.width()
                    && *driver.offset + bit < whole.width(); ++bit) {
                    if (nine) {
                        slot.set_logic9(*driver.offset + bit, part.get_logic9(bit));
                        whole.set_logic9(*driver.offset + bit, part.get_logic9(bit));
                    } else {
                        slot.set(*driver.offset + bit, part.get(bit));
                        whole.set(*driver.offset + bit, part.get(bit));
                    }
                }
                if (signal_id < driven_values.size()) {
                    driven_values[signal_id] = whole;
                }
                signals[signal_id].initial_value = std::move(whole);
                settle_last_value(signal_id, signals[signal_id].initial_value);
                refresh_direct_signal_planes(signal_id);
            } else {
                commit_driver_slice(
                    driver.stub, signal_id, std::move(part), *driver.offset);
            }
            continue;
        }
        auto value = coerce_value_kind(output, signal.value_kind);
        if (initializing || resolver) {
            // The resolver, or the initial resolution, reads the driver.
            driver_slot(driver.stub, signal_id) = std::move(value);
        } else {
            commit_driver(driver.stub, signal_id, std::move(value));
        }
    }
    return true;
}

bool Interpreter::Impl::publish_vhdl_formal_driving_value(
    const SignalId signal_id, const bool initializing)
{
    const auto found = vhdl_resolvers.find(signal_id);
    if (found == vhdl_resolvers.end() || !found->second.driving_mirror) {
        return false;
    }
    const auto mirror = *found->second.driving_mirror;
    // The formal's driving value is its driver's (IEEE 1076-2008 14.7.3.2);
    // with no driver, the formal's default (6.5.2).
    std::vector<const DriverRecord*> connected;
    driver_values.at(signal_id).for_each_in_process_order(
        [&](const DriverRecord& record) {
            if (!vhdl_disconnected_drivers.contains(
                    { signal_id, record.process })) {
                connected.push_back(&record);
            }
        });
    const bool whole_sole_driver = connected.size() == 1U
        && !connected.front()->scalar_regions;
    auto driving = whole_sole_driver
        ? connected.front()->value
        : vhdl_driver_initial_values.at(signal_id);
    // A formal whose subtype has a resolution function (driving_resolver):
    // its driving value is the function over its drivers, applied even to
    // one (IEEE 1076-2019 14.7.3.2); the first driver is the leftmost
    // element of the array.
    bool by_function { };
    if (const auto& resolver = found->second;
        resolver.guarded_kind != 0U && resolver.driving_resolver
        && !resolver.driving_drivers.empty()) {
        // A guarded formal (IEEE 1076-2019 6.4.2.3): a driver whose elements
        // the null transaction made all null is no source and one with only
        // some is an error (14.7.3.2); the function runs over the others,
        // with none a bus has the function's result for a null array and a
        // register keeps its value.
        const auto nulls = vhdl_null_elements.find(signal_id);
        std::vector<ProcessId> live;
        for (const auto driver : resolver.driving_drivers) {
            bool off = vhdl_disconnected_drivers.contains({ signal_id, driver });
            if (!off && nulls != vhdl_null_elements.end()) {
                if (const auto element = nulls->second.find(driver);
                    element != nulls->second.end()) {
                    const auto count = static_cast<std::size_t>(std::ranges::count_if(
                        element->second,
                        [](const std::uint8_t kind) { return kind != 0U; }));
                    if (count != 0U && count != element->second.size()) {
                        throw VhdlPartialNullSourceError(
                            get_signal_cold(signal_id).name);
                    }
                    off = count != 0U;
                }
            }
            if (!off) {
                live.push_back(driver);
            }
        }
        if (live.empty()) {
            if (resolver.guarded_kind == 1U && resolver.null_value) {
                driving = coerce_value_kind(
                    *resolver.null_value, get_signal(mirror).value_kind);
            } else if (!initializing && mirror < driven_values.size()) {
                driving = driven_values[mirror];
            }
        } else {
            const auto width = get_signal(signal_id).initial_value.width();
            const auto count = live.size();
            PackedLogic4 values { width * count, Logic4::x };
            if (get_signal(signal_id).value_kind == ValueKind::logic9) {
                values.fill(Logic9::u);
            }
            const auto& records = driver_values.at(signal_id);
            for (std::size_t index = 0U; index < count; ++index) {
                const auto* record = records.find(live[index]);
                values.insert_bits(record != nullptr
                        ? record->value
                        : vhdl_driver_initial_values.at(signal_id),
                    (count - 1U - index) * width);
            }
            if (count != resolver.driving_drivers.size()
                && (count >= resolver.variants.size()
                    || resolver.variants[count].process
                        == std::numeric_limits<ProcessId>::max())) {
                throw std::invalid_argument {
                    "VHDL resolved signal has no resolver for its connected "
                    "drivers"
                };
            }
            const auto& program = count == resolver.driving_drivers.size()
                ? *resolver.driving_resolver
                : resolver.variants[count];
            if (static_kernel && static_kernel->resolver_member(program.process)) {
                driving = static_kernel->run_resolver(program.process,
                    std::move(values), program.input, program.output,
                    std::nullopt);
            } else {
                auto& process = get_process(program.process);
                get_register(process, program.input) = std::move(values);
                process.pc = 0U;
                process.halted = false;
                execute(program.process);
                driving = get_register(process, program.output);
            }
        }
        by_function = true;
    } else if (resolver.driving_resolver && !resolver.driving_drivers.empty()
        && std::ranges::none_of(resolver.driving_drivers,
            [&](const ProcessId driver) {
                return vhdl_disconnected_drivers.contains({ signal_id, driver });
            })) {
        const auto width = get_signal(signal_id).initial_value.width();
        const auto count = resolver.driving_drivers.size();
        PackedLogic4 values { width * count, Logic4::x };
        if (get_signal(signal_id).value_kind == ValueKind::logic9) {
            values.fill(Logic9::u);
        }
        const auto& records = driver_values.at(signal_id);
        for (std::size_t index = 0U; index < count; ++index) {
            const auto* record = records.find(resolver.driving_drivers[index]);
            values.insert_bits(record != nullptr
                    ? record->value
                    : vhdl_driver_initial_values.at(signal_id),
                (count - 1U - index) * width);
        }
        const auto& program = *resolver.driving_resolver;
        if (static_kernel && static_kernel->resolver_member(program.process)) {
            driving = static_kernel->run_resolver(program.process,
                std::move(values), program.input, program.output,
                std::nullopt);
        } else {
            auto& process = get_process(program.process);
            get_register(process, program.input) = std::move(values);
            process.pc = 0U;
            process.halted = false;
            execute(program.process);
            driving = get_register(process, program.output);
        }
        by_function = true;
    }
    // Several drivers need a resolved type; a resolution function has its
    // own program, so these resolve as STD_LOGIC, per scalar subelement of
    // the drivers that drive it. A subelement without a driver keeps the
    // default (14.7.3.2).
    if (!by_function && !whole_sole_driver && !connected.empty()) {
        const bool logic9 = driving.is_logic9();
        for (std::size_t bit { }; bit < driving.width(); ++bit) {
            bool has_source { };
            auto resolved = Logic9::z;
            for (const auto* const record : connected) {
                if (record->value.width() != driving.width()
                    || (record->scalar_regions
                        && std::ranges::none_of(*record->scalar_regions,
                            [bit](const Process::DriverRegion& region) {
                                return bit >= region.offset
                                    && bit - region.offset < region.width;
                            }))) {
                    continue;
                }
                if (!logic9) {
                    driving.set(bit, record->value.get(bit));
                    continue;
                }
                const auto bit_value = record->value.get_logic9(bit);
                resolved = has_source
                    ? runtime::resolve(resolved, bit_value)
                    : bit_value;
                has_source = true;
            }
            if (has_source) {
                driving.set_logic9(bit, resolved);
            }
        }
    }
    auto value = normalize_signal_value(mirror,
        coerce_value_kind(std::move(driving), get_signal(mirror).value_kind));
    if (initializing) {
        if (mirror < driven_values.size()) {
            driven_values[mirror] = value;
        }
        signals[mirror].initial_value = std::move(value);
        settle_last_value(mirror, signals[mirror].initial_value);
        refresh_direct_signal_planes(mirror);
        return true;
    }
    if (mirror < driven_values.size() && driven_values[mirror] == value) {
        return false;
    }
    commit(mirror, std::move(value));
    return true;
}

void Interpreter::Impl::queue_vhdl_conversion(const SignalId target)
{
    // A net of a user-defined nettype the static kernel owns resolves
    // there (StaticKernel::queue_nettype_resolution): the drivers it
    // publishes come with the resolution it published, the host's copy.
    if (target < static_kernel_owned_signal.size()
        && static_kernel_owned_signal[target] != 0U) {
        if (const auto found = vhdl_resolvers.find(target);
            found != vhdl_resolvers.end()
            && found->second.systemverilog_nettype) {
            if (static_kernel) {
                // As drain_vhdl_resolutions commits: the resolution is the
                // value a release returns to, a force keeps the effective
                // one (IEEE 1800-2023 10.6.2).
                auto value = static_kernel->published_nettype_value(target);
                if (value) {
                    vhdl_resolved_values.insert_or_assign(target, *value);
                    commit(target, apply_force(target, std::move(*value)));
                }
            }
            return;
        }
    }
    if (!pending_vhdl_resolution_set.insert(target).second) {
        return;
    }
    pending_vhdl_resolutions.push_back(target);
    if (started && !running_vhdl_resolvers && !update_commit_running) {
        schedule_update_commit();
    }
}

void Interpreter::Impl::drain_vhdl_resolutions()
{
    if (running_vhdl_resolvers || pending_vhdl_resolutions.empty()) {
        return;
    }
    running_vhdl_resolvers = true;
    struct Reset {
        bool& running;
        ~Reset() { running = false; }
    } reset { running_vhdl_resolvers };
    // The signals commit in one defined order (IEEE 1076-2019 14.7.3): a
    // signal that is converted from or resolved over others follows them
    // (its rank, one more than its sources'), and signals of one rank follow
    // in declaration order, whichever order they were queued in.
    std::unordered_map<SignalId, std::uint32_t> ranks;
    std::unordered_set<SignalId> active;
    const auto rank = [&](const auto& self, const SignalId signal) -> std::uint32_t {
        if (const auto known = ranks.find(signal); known != ranks.end()) {
            return known->second;
        }
        if (!active.insert(signal).second) {
            return 0U;
        }
        std::uint32_t result { };
        if (const auto found = vhdl_resolvers.find(signal);
            found != vhdl_resolvers.end()) {
            for (const auto source : found->second.sources) {
                result = std::max(result, self(self, source) + 1U);
            }
        }
        if (const auto found = vhdl_conversion_drivers.find(signal);
            found != vhdl_conversion_drivers.end()) {
            for (const auto& driver : found->second) {
                for (const auto source : driver.sources) {
                    result = std::max(result, self(self, source) + 1U);
                }
            }
        }
        active.erase(signal);
        ranks.emplace(signal, result);
        return result;
    };
    if (pending_vhdl_resolutions.size() > 1U && !vhdl_conversion_dependents.empty()) {
        std::ranges::stable_sort(pending_vhdl_resolutions,
            [&](const SignalId left, const SignalId right) {
                const auto left_rank = rank(rank, left);
                const auto right_rank = rank(rank, right);
                if (left_rank != right_rank) {
                    return left_rank < right_rank;
                }
                return left < right;
            });
    }
    // An inout formal's driving value depends only on its own drivers: it
    // is published first, so the actual it is a source of resolves with it
    // in this cycle (IEEE 1076-2019 14.7.3.2, NOTE 1), not one later.
    // A formal that is the actual of another (a nested port) has the inner
    // one's driving value as a source, a conversion driver the runtime
    // assigns first, so the formals are published until none changes.
    for (bool changed = true; changed;) {
        changed = false;
        // The inner formal first: its driving value is a source of the one
        // it is the actual of, so each is computed once, with final sources.
        std::vector<SignalId> formals;
        for (const auto signal_id : pending_vhdl_resolutions) {
            if (const auto resolver = vhdl_resolvers.find(signal_id);
                resolver != vhdl_resolvers.end()
                && resolver->second.driving_mirror) {
                formals.push_back(signal_id);
            }
        }
        std::ranges::stable_sort(formals,
            [&](const SignalId left, const SignalId right) {
                return rank(rank, left) > rank(rank, right);
            });
        for (const auto signal_id : formals) {
            run_vhdl_conversion_drivers(signal_id, false);
            changed = publish_vhdl_formal_driving_value(signal_id, false)
                || changed;
        }
    }
    for (std::size_t index = 0U; index < pending_vhdl_resolutions.size();
        ++index) {
        const auto signal_id = pending_vhdl_resolutions[index];
        if (run_vhdl_conversion_drivers(signal_id, false)
            && !vhdl_resolvers.contains(signal_id)) {
            continue;
        }
        // An inout formal converted both ways: its driving value reaches the
        // actual, whose new value comes back as the formal's effective value
        // in the same cycle, so the formal may be resolved again.
        if (const auto resolver = vhdl_resolvers.find(signal_id);
            resolver != vhdl_resolvers.end()
            && resolver->second.driving_mirror) {
            pending_vhdl_resolution_set.erase(signal_id);
            publish_vhdl_formal_driving_value(signal_id, false);
        }
        vhdl_resolver_read_systemverilog_change = false;
        auto value = run_vhdl_resolver(signal_id);
        if (vhdl_resolver_read_systemverilog_change) {
            vhdl_next_cycle_resolutions.push_back(signal_id);
        }
        vhdl_resolved_values.insert_or_assign(signal_id, value);
        value = apply_driver_force(
            signal_id, signal_driving_force, std::move(value));
        commit(signal_id, apply_force(signal_id, std::move(value)));
    }
    pending_vhdl_resolutions.clear();
    pending_vhdl_resolution_set.clear();
    schedule_next_cycle_vhdl_resolutions();
}

void Interpreter::Impl::schedule_next_cycle_vhdl_resolutions()
{
    // A SystemVerilog change this update phase counted as current is past in
    // the next cycle: S'STABLE and S'QUIET read it again there (IEEE
    // 1076-2019 14.7.4), when no update of S starts their programs.
    if (vhdl_next_cycle_resolutions.empty()) {
        return;
    }
    scheduler.schedule_internal_next_delta(SchedulerPhase::update,
        std::numeric_limits<StableOrder>::max(),
        events::make<events::VhdlNextCycleResolutions>(
            events::VhdlNextCycleResolutions::Payload { this }));
}

void Interpreter::Impl::initialize_vhdl_resolutions()
{
    // Step c) of 14.7.5.2 sets the driving and current value of each signal
    // from its drivers: a vhpiDeposit made before it (a
    // vhpiCbStartOfInitialization callback) leaves no value behind (owner
    // decision 11-14). The resolved signals below take their resolution.
    for (auto& [signal_id, before] : vhdl_values_before_initialization) {
        signals[signal_id].initial_value = std::move(before);
        settle_last_value(signal_id, signals[signal_id].initial_value);
        refresh_direct_signal_planes(signal_id);
        ++signal_value_revisions[signal_id];
    }
    vhdl_values_before_initialization.clear();
    // A resolved signal's initial value is its resolution function applied
    // to the drivers' initial values (IEEE 1076-2008 14.7.3.4); it is not an
    // event.
    running_vhdl_resolvers = true;
    struct Reset {
        bool& running;
        ~Reset() { running = false; }
    } reset { running_vhdl_resolvers };
    const auto publish = [&](const SignalId signal_id, PackedLogic4 value) {
        vhdl_resolved_values.insert_or_assign(signal_id, value);
        if (signal_id < driven_values.size()) {
            driven_values[signal_id] = value;
        }
        signals[signal_id].initial_value = std::move(value);
        settle_last_value(signal_id, signals[signal_id].initial_value);
        refresh_direct_signal_planes(signal_id);
    };
    std::vector<SignalId> converted;
    // An inout formal's driving value starts at its drivers' initial values
    // (IEEE 1076-2008 14.7.3.4). A conversion driver of the formal (the
    // composed route of a formal associated with it, an inner formal's
    // driving value) is one of them, its program over its sources' initial
    // values, so it runs first; a chain of formals repeats until it settles.
    std::vector<SignalId> mirrored;
    for (const auto& [signal_id, resolver] : vhdl_resolvers) {
        if (resolver.driving_mirror) {
            mirrored.push_back(signal_id);
        }
    }
    std::ranges::sort(mirrored);
    for (std::size_t pass { }; pass <= mirrored.size(); ++pass) {
        bool changed { };
        for (const auto signal_id : mirrored) {
            const auto mirror = *vhdl_resolvers.at(signal_id).driving_mirror;
            const auto before = signals[mirror].initial_value;
            run_vhdl_conversion_drivers(signal_id, true);
            publish_vhdl_formal_driving_value(signal_id, true);
            changed = changed || signals[mirror].initial_value != before;
        }
        if (!changed) {
            break;
        }
    }
    // A conversion driver starts at its program's result over its sources'
    // initial values; a signal without a resolver program resolves its
    // drivers natively.
    for (const auto& [signal_id, drivers] : vhdl_conversion_drivers) {
        run_vhdl_conversion_drivers(signal_id, true);
        if (!vhdl_resolvers.contains(signal_id)
            && (get_signal(signal_id).resolution != ResolutionKind::none
                || !std::ranges::any_of(drivers, [](const auto& driver) {
                       return driver.offset.has_value();
                   }))) {
            publish(signal_id, resolved_driver_value(signal_id));
        }
    }
    std::vector<SignalId> nettype_nets;
    for (const auto& [signal_id, resolver] : vhdl_resolvers) {
        // A net of a user-defined nettype holds its data type's default;
        // its function's guaranteed time-zero call is an update of the net
        // like any other (IEEE 1800-2023 6.7.3), queued below.
        if (resolver.systemverilog_nettype) {
            // The kernel resolves the nets it owns itself
            // (StaticKernel::initialize).
            if (signal_id >= static_kernel_owned_signal.size()
                || static_kernel_owned_signal[signal_id] == 0U) {
                nettype_nets.push_back(signal_id);
            }
            continue;
        }
        if (vhdl_deposited_before_start.contains(signal_id)) {
            vhdl_resolved_values.insert_or_assign(
                signal_id, logical_signal_value(signal_id));
            continue;
        }
        publish(signal_id, run_vhdl_resolver(signal_id));
        if (!resolver.sources.empty()) {
            converted.push_back(signal_id);
        }
    }
    vhdl_deposited_before_start.clear();
    // A conversion may read another converted signal (nested port
    // associations); repeat them until the chain's initial values settle.
    for (std::size_t pass { }; pass < converted.size(); ++pass) {
        bool changed { };
        for (const auto signal_id : converted) {
            auto value = run_vhdl_resolver(signal_id);
            if (value == vhdl_resolved_values.at(signal_id)) {
                continue;
            }
            changed = true;
            publish(signal_id, std::move(value));
        }
        if (!changed) {
            break;
        }
    }
    pending_vhdl_resolutions.clear();
    pending_vhdl_resolution_set.clear();
    // The time-zero updates of nettype nets, in signal order. A restore
    // starts past them: the saved values hold their results.
    std::ranges::sort(nettype_nets);
    reset.running = false;
    if (start_restoring) {
        return;
    }
    for (const auto signal_id : nettype_nets) {
        queue_vhdl_conversion(signal_id);
    }
}

PackedLogic4& Interpreter::Impl::driver_slot(
    const ProcessId process,
    const SignalId signal_id)
{
    auto& values = driver_values.at(signal_id);
    if (auto* record = values.find(process)) {
        return record->value;
    }
    if (started) {
        // Adding an unregistered owner changes the writer topology. Make the
        // signal's hidden state public before DriverTable insertion can
        // change its record storage.
        prepare_signal_observation(signal_id);
    }
    const bool inserted = values.insert_if_absent(DriverRecord {
        process,
        initial_driver_value(signal_id, process),
        processes.program_view(process).drive_strength()
    });
    if (inserted) {
        refresh_direct_single_driver_route(signal_id);
    }
    auto* record = values.find(process);
    if (record == nullptr) {
        throw std::logic_error {
            "driver slot insertion did not retain its SimIR process"
        };
    }
    return record->value;
}

void Interpreter::Impl::refresh_direct_single_driver_route(
    const SignalId signal_id)
{
    materialize_direct_signal(signal_id);
    auto& route = direct_single_driver_routes.at(signal_id);
    route = { };
    direct_single_driver_processes.at(signal_id)
        = std::numeric_limits<ProcessId>::max();
    const auto& signal = get_signal(signal_id);
    auto& values = driver_values.at(signal_id);
    // A nine-value SystemVerilog net (on a VHDL inout) maps a sole 'H' to 1.
    const bool identity_single_driver_resolution
        = (signal.resolution == ResolutionKind::sv_wire
              && signal.value_kind != ValueKind::logic9)
        || signal.resolution == ResolutionKind::std_logic;
    const bool switch_adjacency_unknown = has_bidirectional_switches
        && (signal_id >= switch_endpoint_adjacency.size()
            || signal_id >= switch_control_adjacency.size());
    const bool switch_connected = has_bidirectional_switches
        && !switch_adjacency_unknown
        && (!switch_endpoint_adjacency[signal_id].empty()
            || !switch_control_adjacency[signal_id].empty());
    if (has_container_signal_alias(signal_id)
        || switch_adjacency_unknown || switch_connected
        || !identity_single_driver_resolution
        || values.size() != 1U
        || signal.has_implicit_driver
        || signal.has_charge_strength
        || external_driver_values.at(signal_id)
        || forced_values.at(signal_id)
        || forced_driver_values.at(signal_id)
        || vhdl_null_elements.contains(signal_id)) {
        return;
    }
    const auto* record = values.sole();
    if (record == nullptr || record->strength != DriveStrength { }
        || record->scalar_regions) {
        return;
    }
    route.process = record->process;
    route.active = true;
    direct_single_driver_processes[signal_id] = record->process;
}

[[nodiscard]] PackedLogic4 Interpreter::Impl::resolved_local_driver_value(
    const SignalId signal_id,
    const ForcedDriverMapView* const override_maps) const
{
    if (get_signal(signal_id).resolution
        == ResolutionKind::user_function) {
        // The resolver program runs after the update's driver commits; until
        // then the signal keeps its last resolved value.
        if (!running_vhdl_resolvers
            && pending_vhdl_resolution_set.insert(signal_id).second) {
            pending_vhdl_resolutions.push_back(signal_id);
        }
        const auto found = vhdl_resolved_values.find(signal_id);
        return found != vhdl_resolved_values.end()
            ? found->second
            : get_signal(signal_id).initial_value;
    }
    const auto& values = driver_values.at(signal_id);
    if (values.empty()
        && !external_driver_values.at(signal_id)) {
        return get_signal(signal_id).initial_value;
    }
    const auto& signal = get_signal(signal_id);
    if (!vhdl_null_elements.empty()
        && signal.resolution == ResolutionKind::std_logic
        && signal.value_kind == ValueKind::logic9) {
        if (const auto nulls = vhdl_null_elements.find(signal_id);
            nulls != vhdl_null_elements.end()) {
            return resolved_guarded_driver_value(
                signal_id, nulls->second, override_maps);
        }
    }
    // A nine-value SystemVerilog net (on a VHDL inout) maps a sole 'H' to 1.
    const bool identity_single_driver_resolution
        = (signal.resolution == ResolutionKind::sv_wire
              && signal.value_kind != ValueKind::logic9)
        || signal.resolution == ResolutionKind::std_logic;
    const auto* sole_record = values.sole();
    if (identity_single_driver_resolution
        && sole_record != nullptr && !sole_record->scalar_regions
        && !external_driver_values.at(signal_id)
        && !signal.has_implicit_driver
        && !signal.has_charge_strength
        && sole_record->strength == DriveStrength { }) {
        return apply_driver_force(
            signal_id, sole_record->process, sole_record->value,
            override_maps);
    }
    const auto resolution = signal.resolution;
    const auto try_resolve_narrow_logic4 =
        [&](const bool require_default_strength)
        -> std::optional<PackedLogic4> {
        const auto width = signal.initial_value.width();
        if (signal.value_kind != ValueKind::logic4
            || width == 0U || width > 64U) {
            return std::nullopt;
        }
        auto accumulator = runtime::Logic4ResolutionAccumulator { width };
        bool incompatible_driver { };
        values.for_each_in_process_order(
            [&](const DriverRecord& record) {
                if (incompatible_driver) {
                    return;
                }
                if (record.value.is_logic9()
                    || record.value.width() != width
                    || (require_default_strength
                        && record.strength != DriveStrength { })) {
                    incompatible_driver = true;
                    return;
                }
                const auto effective = apply_driver_force(
                    signal_id, record.process, record.value,
                    override_maps);
                if (effective.is_logic9() || effective.width() != width) {
                    incompatible_driver = true;
                    return;
                }
                accumulator.add(effective.unchecked_low_word());
            });
        if (incompatible_driver) {
            return std::nullopt;
        }
        if (external_driver_values.at(signal_id)) {
            const auto& external = *external_driver_values.at(signal_id);
            if (external.is_logic9() || external.width() != width) {
                return std::nullopt;
            }
            accumulator.add(external.unchecked_low_word());
        }
        const auto resolved = accumulator.result();
        return PackedLogic4::from_aval_bval(
            width, resolved.aval, resolved.bval);
    };
    if (resolution == ResolutionKind::sv_wire
        && !signal.has_implicit_driver && !signal.has_charge_strength) {
        if (auto resolved = try_resolve_narrow_logic4(true)) {
            return std::move(*resolved);
        }
    } else if (resolution == ResolutionKind::none
        || resolution == ResolutionKind::std_logic) {
        if (auto resolved = try_resolve_narrow_logic4(false)) {
            return std::move(*resolved);
        }
    }
    struct DriverContribution {
        const PackedLogic4* value { };
        DriveStrength strength;
        const DriverRecord* record { };
    };
    std::vector<PackedLogic4> drivers;
    std::vector<DriverContribution> strength_drivers;
    drivers.reserve(
        values.size()
        + (external_driver_values.at(signal_id) ? 1U : 0U));
    strength_drivers.reserve(
        values.size() + (external_driver_values.at(signal_id) ? 1U : 0U));
    values.for_each_in_process_order([&](const DriverRecord& record) {
        drivers.push_back(apply_driver_force(
            signal_id, record.process, record.value, override_maps));
        strength_drivers.push_back({ &drivers.back(), record.strength, &record });
    });
    if (external_driver_values.at(signal_id)) {
        drivers.push_back(
            *external_driver_values.at(signal_id));
        strength_drivers.push_back(
            { &*external_driver_values.at(signal_id), { } });
    }
    if (resolution == ResolutionKind::std_logic
        && signal.value_kind == ValueKind::logic9
        && std::ranges::any_of(strength_drivers,
            [](const DriverContribution& driver) {
                return driver.record != nullptr && driver.record->scalar_regions;
            })) {
        // Scalar subelements without a source retain their unforced stored
        // value. Reading current here could persist a temporary signal force.
        auto result = driven_values.at(signal_id);
        for (std::size_t bit = 0U; bit < result.width(); ++bit) {
            bool has_source { };
            auto resolved = Logic9::z;
            for (const auto& driver : strength_drivers) {
                if (driver.record != nullptr && driver.record->scalar_regions
                    && std::ranges::none_of(*driver.record->scalar_regions,
                        [bit](const Process::DriverRegion& region) {
                            return bit >= region.offset
                                && bit - region.offset < region.width;
                        })) {
                    continue;
                }
                const auto value = driver.value->get_logic9(bit);
                // std_logic_1164 retains every state, including '-', for
                // one source. Only actual overlapping sources are resolved.
                resolved = has_source ? runtime::resolve(resolved, value) : value;
                has_source = true;
            }
            if (has_source) {
                result.set_logic9(bit, resolved);
            }
        }
        return result;
    }
    if (resolution == ResolutionKind::sv_wire) {
        const auto equal_strength_logic4 = !signal.has_implicit_driver
            && !signal.has_charge_strength
            && std::ranges::all_of(
                strength_drivers,
                [](const DriverContribution& driver) {
                    return driver.strength == DriveStrength { }
                        && !driver.value->is_logic9();
                });
        if (equal_strength_logic4) {
            return runtime::resolve(
                std::span<const PackedLogic4> { drivers });
        }
        const auto& cold = get_signal_cold(signal_id);
        auto result = PackedLogic4 {
            signal.initial_value.width(), Logic4::z
        };
        for (std::size_t bit = 0; bit < result.width(); ++bit) {
            // Known-valued and unknown contributions are kept apart: an
            // unknown value of unequal strengths stays unknown unless a
            // known value is stronger than all of it (IEEE 1800-2017 28.12).
            SwitchBitStrength solved {
                DriveStrength { StrengthRank::highz, StrengthRank::highz },
                DriveStrength { StrengthRank::highz, StrengthRank::highz },
                false,
            };
            const auto include = [&](const Logic4 logic,
                                     const StrengthRank zero,
                                     const StrengthRank one) {
                if (logic == Logic4::zero || logic == Logic4::x) {
                    solved.total.zero = std::max(solved.total.zero, zero);
                }
                if (logic == Logic4::one || logic == Logic4::x) {
                    solved.total.one = std::max(solved.total.one, one);
                }
                if (logic == Logic4::zero) {
                    solved.definite.zero
                        = std::max(solved.definite.zero, zero);
                } else if (logic == Logic4::one) {
                    solved.definite.one = std::max(solved.definite.one, one);
                } else if (logic == Logic4::x) {
                    solved.ambiguous = true;
                }
            };
            if (cold.implicit_driver) {
                include(*cold.implicit_driver,
                    cold.implicit_drive_strength.zero,
                    cold.implicit_drive_strength.one);
            }
            if (cold.charge_strength
                && charge_values.at(signal_id)) {
                include(charge_values.at(signal_id)->get(bit),
                    *cold.charge_strength, *cold.charge_strength);
            }
            for (const auto& driver : strength_drivers) {
                // A VHDL driver's 'L', 'H' and 'W' are weak on the net, so a
                // pull-up resolves as it does in std_logic whichever language
                // declares the net (the fsim logic mapping in
                // docs/cross-language-semantics.md).
                if (driver.value->is_logic9()) {
                    const auto logic9 = driver.value->get_logic9(bit);
                    if (logic9 == Logic9::l || logic9 == Logic9::h
                        || logic9 == Logic9::w) {
                        include(logic9 == Logic9::l ? Logic4::zero
                                : logic9 == Logic9::h ? Logic4::one
                                                      : Logic4::x,
                            StrengthRank::weak, StrengthRank::weak);
                        continue;
                    }
                }
                include(driver.value->get(bit),
                    driver.strength.zero, driver.strength.one);
            }
            result.set(bit, solved.value());
        }
        return result;
    }
    if (resolution == ResolutionKind::sv_wand
        || resolution == ResolutionKind::sv_wor) {
        const bool bitwise_and = resolution == ResolutionKind::sv_wand;
        auto result = PackedLogic4 {
            signal.initial_value.width(), Logic4::z
        };
        for (std::size_t bit = 0; bit < result.width(); ++bit) {
            auto value = bitwise_and ? Logic4::one : Logic4::zero;
            bool driven = false;
            for (const auto& driver : strength_drivers) {
                auto candidate = driver.value->get(bit);
                if (candidate == Logic4::zero
                    && driver.strength.zero == StrengthRank::highz) {
                    candidate = Logic4::z;
                } else if (candidate == Logic4::one
                    && driver.strength.one == StrengthRank::highz) {
                    candidate = Logic4::z;
                } else if (candidate == Logic4::x) {
                    const auto zero = static_cast<
                        std::underlying_type_t<StrengthRank>>(
                        driver.strength.zero);
                    const auto one = static_cast<
                        std::underlying_type_t<StrengthRank>>(
                        driver.strength.one);
                    candidate = zero > one
                        ? Logic4::zero
                        : one > zero ? Logic4::one
                                     : Logic4::x;
                }
                if (candidate == Logic4::z) {
                    continue;
                }
                driven = true;
                value = bitwise_and
                    ? runtime::logic_and(value, candidate)
                    : runtime::logic_or(value, candidate);
            }
            result.set(bit, driven ? value : Logic4::z);
        }
        return result;
    }
    if (resolution
            != ResolutionKind::vhdl_user_or
        && resolution
            != ResolutionKind::vhdl_user_and) {
        return runtime::resolve(
            std::span<const PackedLogic4> { drivers });
    }
    const bool bitwise_and = signal.resolution
        == ResolutionKind::vhdl_user_and;
    auto result = drivers.front();
    for (auto driver_index = std::size_t { 1 };
        driver_index < drivers.size(); ++driver_index) {
        const auto& driver = drivers[driver_index];
        for (std::size_t bit = 0; bit < result.width(); ++bit) {
            if (signal.value_kind == ValueKind::logic9) {
                result.set_logic9(
                    bit,
                    bitwise_and
                        ? runtime::logic_and(
                              result.get_logic9(bit),
                              driver.get_logic9(bit))
                        : runtime::logic_or(
                              result.get_logic9(bit),
                              driver.get_logic9(bit)));
                continue;
            }
            const auto current = result.get(bit);
            const auto value = driver.get(bit);
            result.set(
                bit,
                bitwise_and
                    ? runtime::logic_and(current, value)
                    : runtime::logic_or(current, value));
        }
    }
    return result;
}

bool Interpreter::Impl::switch_network_member(
    const SignalId signal_id) const
{
    return has_bidirectional_switches
        && get_signal(signal_id).resolution == ResolutionKind::sv_wire
        && signal_id < switch_endpoint_adjacency.size()
        && !switch_endpoint_adjacency[signal_id].empty();
}

PackedLogic4 Interpreter::Impl::resolved_driver_value(
    const SignalId signal_id) const
{
    if (!switch_network_member(signal_id)) {
        auto local = resolved_local_driver_value(signal_id);
        if (forced_driver_values.at(signal_id) == nullptr) {
            return local;
        }
        return apply_driver_force(
            signal_id, signal_driving_force, std::move(local));
    }
    auto result = PackedLogic4 {
        get_signal(signal_id).initial_value.width(), Logic4::z
    };
    for (std::size_t target_bit = 0;
        target_bit < result.width(); ++target_bit) {
        result.set(target_bit,
            switch_network_bit_strength(signal_id, target_bit).value());
    }
    return result;
}

Interpreter::Impl::SwitchBitStrength
Interpreter::Impl::switch_network_bit_strength(
    const SignalId signal_id, const std::size_t target_bit) const
{
    const auto reduce = [](StrengthRank rank, std::uint8_t count) {
        while (count-- != 0) {
            switch (rank) {
            case StrengthRank::supply:
            case StrengthRank::strong:
                rank = StrengthRank::pull;
                break;
            case StrengthRank::pull:
                rank = StrengthRank::weak;
                break;
            case StrengthRank::large:
            case StrengthRank::weak:
                rank = StrengthRank::medium;
                break;
            case StrengthRank::medium:
            case StrengthRank::small:
                rank = StrengthRank::small;
                break;
            case StrengthRank::highz:
                break;
            }
        }
        return rank;
    };
    struct Node {
        SignalId signal { };
        std::size_t bit { };
        std::uint8_t resistance { };
        bool uncertain { };
        bool crossed { };
    };
    {
        std::deque<Node> pending {
            { signal_id, target_bit, 0, false, false } };
        std::map<std::tuple<SignalId, std::size_t, bool>, std::uint8_t> visited;
        auto zero = StrengthRank::highz;
        auto one = StrengthRank::highz;
        auto definite_zero = StrengthRank::highz;
        auto definite_one = StrengthRank::highz;
        bool ambiguous { };
        while (!pending.empty()) {
            const auto node = pending.front();
            pending.pop_front();
            const auto key = std::tuple { node.signal, node.bit, node.uncertain };
            if (const auto found = visited.find(key);
                found != visited.end() && found->second <= node.resistance) {
                continue;
            }
            visited.insert_or_assign(key, node.resistance);
            const auto local = resolved_local_driver_value(node.signal);
            auto logic = local.get(node.bit);
            auto strength = resolved_signal_strength(node.signal);
            // A forced bit drives the network with its forced value in
            // place of its own drivers, and so does a forced driving value.
            if (const auto& masks = forced_driver_masks[node.signal]; masks) {
                if (const auto mask = masks->find(signal_driving_force);
                    mask != masks->end() && node.bit < mask->second.width()
                    && mask->second.get(node.bit) == Logic4::one) {
                    logic = driver_force_logic4_at(node.signal,
                        signal_driving_force, local, node.bit);
                    strength = DriveStrength {
                        StrengthRank::strong, StrengthRank::strong };
                }
            }
            if (forced_values[node.signal]
                && node.bit < forced_masks[node.signal]->width()
                && forced_masks[node.signal]->get(node.bit) == Logic4::one) {
                logic = forced_values[node.signal]->get(node.bit);
                strength = DriveStrength {
                    StrengthRank::strong, StrengthRank::strong };
            }
            strength.zero = reduce(strength.zero, node.resistance);
            strength.one = reduce(strength.one, node.resistance);
            // A tran passes strength unchanged except that supply becomes
            // strong (IEEE 1800-2017 28.13).
            if (node.crossed) {
                strength.zero = std::min(strength.zero, StrengthRank::strong);
                strength.one = std::min(strength.one, StrengthRank::strong);
            }
            // Through a switch whose control is unknown, a value may or may
            // not arrive: a 0 becomes L and a 1 becomes H, ranges that reach
            // down to high impedance (IEEE 1800-2017 28.12.2).
            if (node.uncertain && logic != Logic4::z) {
                if (logic == Logic4::zero) {
                    strength.one = StrengthRank::highz;
                } else if (logic == Logic4::one) {
                    strength.zero = StrengthRank::highz;
                }
                logic = Logic4::x;
            }
            if (logic == Logic4::zero || logic == Logic4::x) {
                zero = std::max(zero, strength.zero);
            }
            if (logic == Logic4::one || logic == Logic4::x) {
                one = std::max(one, strength.one);
            }
            if (logic == Logic4::zero) {
                definite_zero = std::max(definite_zero, strength.zero);
            } else if (logic == Logic4::one) {
                definite_one = std::max(definite_one, strength.one);
            } else if (logic == Logic4::x) {
                ambiguous = true;
            }
            for (const auto connection_index
                : switch_endpoint_adjacency[node.signal]) {
                const auto& edge = switch_connections[connection_index];
                SignalId other { };
                std::vector<std::pair<std::size_t, std::size_t>>
                    selected_bits;
                if (edge.width != 0) {
                    const auto width = static_cast<std::size_t>(
                        edge.width);
                    const auto source_offset = static_cast<std::size_t>(
                        edge.source_offset);
                    const auto target_offset = static_cast<std::size_t>(
                        edge.target_offset);
                    if (edge.source == node.signal
                        && node.bit >= source_offset
                        && node.bit - source_offset < width) {
                        const auto lane = node.bit - source_offset;
                        other = edge.target;
                        selected_bits.emplace_back(
                            target_offset + lane, lane);
                    }
                    if (edge.target == node.signal
                        && node.bit >= target_offset
                        && node.bit - target_offset < width) {
                        const auto lane = node.bit - target_offset;
                        other = edge.source;
                        selected_bits.emplace_back(
                            source_offset + lane, lane);
                    }
                    if (selected_bits.empty())
                        continue;
                } else if (edge.source == node.signal) {
                    other = edge.target;
                } else if (edge.target == node.signal) {
                    other = edge.source;
                } else {
                    continue;
                }
                const auto other_width = get_signal(other).initial_value.width();
                const auto next_resistance = static_cast<std::uint8_t>(
                    std::min<unsigned>(
                        8, node.resistance + (edge.resistive ? 1 : 0)));
                const auto enqueue = [&](const std::size_t other_bit,
                                         const std::size_t selected_lane) {
                    auto uncertain = node.uncertain;
                    if (edge.control) {
                        const auto& control_signal = get_signal(*edge.control);
                        const auto control_width = control_signal.initial_value.width();
                        const auto lane = edge.width == 0
                            ? std::max(node.bit, other_bit)
                            : selected_lane;
                        const auto control_bit = control_width == 1 ? 0 : lane;
                        if (control_bit >= control_width)
                            return;
                        const auto control = control_signal.initial_value.get(control_bit);
                        const auto active = edge.active_high
                            ? Logic4::one
                            : Logic4::zero;
                        if (control == Logic4::zero || control == Logic4::one) {
                            if (control != active)
                                return;
                        } else {
                            uncertain = true;
                        }
                    }
                    pending.push_back({ other, other_bit, next_resistance,
                        uncertain, !edge.resistive });
                };
                if (!selected_bits.empty()) {
                    for (const auto& [other_bit, lane] : selected_bits) {
                        enqueue(other_bit, lane);
                    }
                } else if (local.width() == 1 && other_width > 1) {
                    for (std::size_t bit = 0; bit < other_width; ++bit) {
                        enqueue(bit, bit);
                    }
                } else if (other_width == 1 || node.bit < other_width) {
                    enqueue(
                        other_width == 1 ? 0 : node.bit,
                        std::max(node.bit, other_width == 1 ? 0 : node.bit));
                }
            }
        }
        return SwitchBitStrength {
            DriveStrength { zero, one },
            DriveStrength { definite_zero, definite_one },
            ambiguous,
        };
    }
}

std::string Interpreter::Impl::signal_strength_text(
    const SignalId signal_id, const std::uint32_t offset,
    const std::uint32_t count) const
{
    constexpr std::array<std::string_view, 8> names {
        "Hi", "Sm", "Me", "We", "La", "Pu", "St", "Su"
    };
    const auto& signal = get_signal(signal_id);
    const auto& value = signal.initial_value;
    const auto width = value.width();
    const bool network = switch_network_member(signal_id);
    const bool driven = signal.resolution != ResolutionKind::none;
    const auto empty = DriveStrength { StrengthRank::highz, StrengthRank::highz };
    std::vector<SwitchBitStrength> solved(width,
        SwitchBitStrength { empty, empty, false });
    const auto include = [&](const PackedLogic4& contribution,
                             const DriveStrength strength) {
        for (std::size_t bit = 0;
            bit < width && bit < contribution.width(); ++bit) {
            const auto logic = contribution.get(bit);
            auto& total = solved[bit];
            if (logic == Logic4::zero || logic == Logic4::x) {
                total.total.zero = std::max(total.total.zero, strength.zero);
            }
            if (logic == Logic4::one || logic == Logic4::x) {
                total.total.one = std::max(total.total.one, strength.one);
            }
            if (logic == Logic4::zero) {
                total.definite.zero
                    = std::max(total.definite.zero, strength.zero);
            } else if (logic == Logic4::one) {
                total.definite.one
                    = std::max(total.definite.one, strength.one);
            } else if (logic == Logic4::x) {
                total.ambiguous = true;
            }
        }
    };
    if (network) {
        for (std::size_t bit = 0; bit < width; ++bit) {
            solved[bit] = switch_network_bit_strength(signal_id, bit);
        }
    } else if (driven) {
        const auto& cold = get_signal_cold(signal_id);
        if (cold.implicit_driver) {
            include(PackedLogic4 { width, *cold.implicit_driver },
                cold.implicit_drive_strength);
        }
        if (cold.charge_strength && charge_values.at(signal_id)) {
            include(*charge_values.at(signal_id),
                DriveStrength { *cold.charge_strength,
                    *cold.charge_strength });
        }
        driver_values.at(signal_id).for_each_in_process_order(
            [&](const DriverRecord& record) {
                include(apply_driver_force(
                            signal_id, record.process, record.value),
                    record.strength);
            });
        if (external_driver_values.at(signal_id)) {
            include(*external_driver_values.at(signal_id), DriveStrength { });
        }
    }
    const auto name = [&](const StrengthRank rank) {
        return std::string { names.at(static_cast<std::size_t>(rank)) };
    };
    const auto digit = [](const StrengthRank rank) {
        return static_cast<char>('0' + static_cast<unsigned>(rank));
    };
    std::string text;
    const auto first = count == 0U
        ? std::size_t { }
        : std::min<std::size_t>(offset, width);
    const auto last = count == 0U
        ? width
        : std::min<std::size_t>(width,
              static_cast<std::size_t>(offset) + count);
    for (std::size_t index = last; index-- > first;) {
        if (!text.empty()) {
            text += '_';
        }
        const auto logic = value.get(index);
        auto bit = solved[index];
        // A variable, or a net whose value no driver explains (a force),
        // holds its value at strong strength.
        if (logic == Logic4::zero && bit.definite.zero == StrengthRank::highz) {
            bit.total.zero = bit.definite.zero = StrengthRank::strong;
        } else if (logic == Logic4::one
            && bit.definite.one == StrengthRank::highz) {
            bit.total.one = bit.definite.one = StrengthRank::strong;
        } else if (logic == Logic4::x && bit.total.zero == StrengthRank::highz
            && bit.total.one == StrengthRank::highz) {
            bit.total.zero = bit.total.one = StrengthRank::strong;
        }
        const auto known = [&](const StrengthRank total,
                               const StrengthRank definite,
                               const char value_char) {
            if (total == definite) {
                text += name(total);
            } else {
                text += digit(total);
                text += digit(definite);
            }
            text += value_char;
        };
        if (logic == Logic4::z) {
            text += "HiZ";
        } else if (logic == Logic4::zero) {
            known(bit.total.zero, bit.definite.zero, '0');
        } else if (logic == Logic4::one) {
            known(bit.total.one, bit.definite.one, '1');
        } else if (bit.total.zero == bit.total.one) {
            text += name(bit.total.zero) + "X";
        } else if (bit.total.one == StrengthRank::highz) {
            text += name(bit.total.zero) + "L";
        } else if (bit.total.zero == StrengthRank::highz) {
            text += name(bit.total.one) + "H";
        } else {
            text += digit(bit.total.zero);
            text += digit(bit.total.one);
            text += 'X';
        }
    }
    return text;
}

PackedLogic4& Interpreter::Impl::external_driver_slot(
    const SignalId signal_id)
{
    auto& value = external_driver_values.at(signal_id);
    if (!value) {
        auto replacement = std::make_unique<PackedLogic4>(
            initial_driver_value(signal_id));
        value = std::move(replacement);
    }
    return *value;
}

DriveStrength Interpreter::Impl::resolved_signal_strength(
    const SignalId signal_id) const
{
    const auto& signal = get_signal(signal_id);
    auto result = DriveStrength { StrengthRank::highz, StrengthRank::highz };
    const auto include = [&](const Logic4 logic, const DriveStrength strength) {
        if (logic == Logic4::zero || logic == Logic4::x) {
            result.zero = std::max(result.zero, strength.zero);
        }
        if (logic == Logic4::one || logic == Logic4::x) {
            result.one = std::max(result.one, strength.one);
        }
    };
    if (signal.resolution == ResolutionKind::none) {
        const auto& value = driven_values.at(signal_id);
        for (std::size_t bit = 0; bit < value.width(); ++bit) {
            include(value.get(bit), DriveStrength { });
        }
        return result;
    }
    const auto& cold = get_signal_cold(signal_id);
    if (cold.implicit_driver) {
        include(*cold.implicit_driver, cold.implicit_drive_strength);
    }
    if (cold.charge_strength && charge_values.at(signal_id)) {
        const auto strength = DriveStrength {
            *cold.charge_strength, *cold.charge_strength
        };
        const auto& value = *charge_values.at(signal_id);
        for (std::size_t bit = 0; bit < value.width(); ++bit) {
            include(value.get(bit), strength);
        }
    }
    driver_values.at(signal_id).for_each_in_process_order(
        [&](const DriverRecord& record) {
            const auto effective = apply_driver_force(
                signal_id, record.process, record.value);
            for (std::size_t bit = 0; bit < effective.width(); ++bit) {
                include(effective.get(bit), record.strength);
            }
        });
    if (external_driver_values.at(signal_id)) {
        const auto& value = *external_driver_values.at(signal_id);
        for (std::size_t bit = 0; bit < value.width(); ++bit) {
            include(value.get(bit), { });
        }
    }
    return result;
}

DriveStrength Interpreter::signal_strength(const SignalId signal) const
{
    return impl_->resolved_signal_strength(signal);
}

bool Interpreter::Impl::switch_process(const ProcessId process) const
{
    return process < processes.size()
        && processes.program_view(process).switch_bidirectional();
}

void Interpreter::Impl::reset_switch_drivers(
    const std::size_t component)
{
    if (component >= switch_components.size()) {
        return;
    }
    for (const auto signal : switch_components[component].signals) {
        driver_values[signal].for_each_in_process_order(
            [&](DriverRecord& record) {
                if (switch_process(record.process)) {
                    record.value = initial_driver_value(signal, record.process);
                }
            });
    }
}

void Interpreter::Impl::register_driver(
    const ProcessId process,
    const SignalId signal_id,
    const std::span<const Process::DriverRegion> regions,
    const DriveStrength strength,
    std::shared_ptr<const std::vector<Process::DriverRegion>> scalar_regions,
    const bool delayed_writer,
    const bool vhdl_writer)
{
    const auto& signal = get_signal(signal_id);
    for (const auto& region : regions) {
        if (region.signal != signal_id
            || (!region.whole
                && (region.width == 0
                    || region.offset > signal.initial_value.width()
                    || region.width
                        > signal.initial_value.width() - region.offset))) {
            throw std::invalid_argument(
                "SimIR driver region is outside its signal");
        }
    }
    if (signal.resolution == ResolutionKind::none) {
        return;
    }
    auto initial = initial_driver_value(signal_id, process);
    // A VHDL driver of a SystemVerilog net (a net on a VHDL out or inout
    // port) starts at the port's default (IEEE 1076-2019 14.7.2), which the
    // net holds as its initial value; its SystemVerilog drivers start at z
    // also when the net keeps nine values.
    if ((signal.resolution == ResolutionKind::sv_wire
            || signal.resolution == ResolutionKind::sv_wand
            || signal.resolution == ResolutionKind::sv_wor)
        && signal.initial_value.width() == initial.width()) {
        if (vhdl_writer) {
            const auto elaborated
                = elaborated_net_initial_values.find(signal_id);
            const auto& value = elaborated != elaborated_net_initial_values.end()
                ? elaborated->second
                : signal.initial_value;
            if (regions.empty()
                || std::ranges::any_of(regions, &Process::DriverRegion::whole)) {
                initial = value;
            } else {
                // A driver of some elements is z on the others.
                initial = PackedLogic4 { initial.width(), Logic4::z };
                if (value.is_logic9()) {
                    initial.fill(Logic9::z);
                }
                for (const auto& region : regions) {
                    initial = insert_value(std::move(initial),
                        extract_value(value, region.offset, region.width),
                        region.offset);
                }
            }
        } else if (signal.value_kind == ValueKind::logic9) {
            initial = PackedLogic4 { initial.width(), Logic4::z };
            initial.fill(Logic9::z);
        }
    }
    if (signal.resolution == ResolutionKind::std_logic
        && !regions.empty()
        && std::ranges::none_of(
            regions, &Process::DriverRegion::whole)) {
        auto selected = PackedLogic4 {
            initial.width(), Logic4::z
        };
        if (signal.value_kind == ValueKind::logic9) {
            selected.fill(Logic9::z);
        }
        for (const auto& region : regions) {
            selected = insert_value(
                std::move(selected),
                extract_value(initial, region.offset, region.width),
                region.offset);
        }
        initial = std::move(selected);
    }
    if (const auto delayed = delayed_net_initial_values.find(signal_id);
        delayed != delayed_net_initial_values.end() && delayed_writer) {
        // The unknown bits this driver covers start X (see add_signal).
        for (const auto& region : regions) {
            const auto first = region.whole ? std::size_t { } : region.offset;
            const auto last = region.whole ? initial.width()
                                           : region.offset + region.width;
            for (auto bit = first; bit < last && bit < initial.width();
                ++bit) {
                if (delayed->second.get(bit) == Logic4::x) {
                    initial.set(bit, Logic4::x);
                }
            }
        }
    }
    const std::array changed_signals { signal_id };
    auto container_reference_refresh
        = prepare_container_value_reference_refresh(changed_signals);
    auto& values = driver_values.at(signal_id);
    const bool adds_driver_owner = values.find(process) == nullptr;
    if (!adds_driver_owner) {
        return;
    }
    const bool inserted = values.insert_if_absent(DriverRecord {
        process, std::move(initial), strength, std::move(scalar_regions)
    });
    if (!inserted) {
        return;
    }
    refresh_direct_single_driver_route(signal_id);
    auto resolved = resolved_driver_value(signal_id);
    const bool stored_changed = driven_values[signal_id] != resolved;
    const bool current_changed
        = signals[signal_id].initial_value != resolved;
    if (current_changed && !vhdl_writer
        && (signal.resolution == ResolutionKind::sv_wire
            || signal.resolution == ResolutionKind::sv_wand
            || signal.resolution == ResolutionKind::sv_wor)) {
        // Until the first change the net holds its elaborated value: the
        // defaults of the VHDL ports that drive it.
        elaborated_net_initial_values.try_emplace(
            signal_id, signals[signal_id].initial_value);
    }
    driven_values[signal_id] = resolved;
    signals[signal_id].initial_value = resolved;
    if (stored_changed) {
        note_aggregate_leaf_stored_change(signal_id);
    }
    if (current_changed) {
        note_aggregate_leaf_current_change(signal_id);
    }
    refresh_direct_signal_planes(signal_id);
    signal_last_values[signal_id] = std::move(resolved);
    ActiveContainerReferenceRefresh active_refresh;
    begin_container_value_reference_refresh(
        active_refresh, changed_signals, container_reference_refresh);
    synchronize_container_value_references(
        changed_signals, container_reference_refresh);
    end_container_value_reference_refresh(active_refresh);
}

void Interpreter::Impl::set_driver(
    const ProcessId process,
    const SignalId signal_id,
    PackedLogic4 value)
{
    require_writable_aggregate_signal(signal_id);
    const auto& signal = get_signal(signal_id);
    if (signal.initial_value.width() != value.width()) {
        throw std::invalid_argument(
            "SimIR driver assignment width mismatch");
    }
    // A transaction that is not null reconnects a disconnected guarded
    // driver (IEEE 1076-2019 14.7.2, 14.7.3.2), whichever commit path of
    // the update phase assigns it.
    if (!vhdl_disconnected_drivers.empty()) {
        vhdl_disconnected_drivers.erase({ signal_id, process });
    }
    value = normalize_signal_value(
        signal_id, std::move(value));
    const bool driver_already_registered
        = driver_values.at(signal_id).find(process) != nullptr;
    std::optional<DriveStrength> switch_strength;
    if (const auto source = processes.program_view(process).switch_source()) {
        auto strength = resolved_signal_strength(*source);
        if (processes.program_view(process).switch_resistive()) {
            const auto reduce = [](const StrengthRank rank) {
                switch (rank) {
                case StrengthRank::supply:
                case StrengthRank::strong:
                    return StrengthRank::pull;
                case StrengthRank::pull:
                    return StrengthRank::weak;
                case StrengthRank::large:
                case StrengthRank::weak:
                    return StrengthRank::medium;
                case StrengthRank::medium:
                case StrengthRank::small:
                    return StrengthRank::small;
                case StrengthRank::highz:
                    return StrengthRank::highz;
                }
                return StrengthRank::highz;
            };
            strength = DriveStrength {
                reduce(strength.zero), reduce(strength.one)
            };
        }
        switch_strength = strength;
    }
    auto& slot = driver_slot(process, signal_id);
    if (switch_strength && driver_already_registered) {
        auto* record = driver_values.at(signal_id).find(process);
        if (record != nullptr && record->strength != *switch_strength) {
            record->strength = *switch_strength;
            refresh_direct_single_driver_route(signal_id);
        }
    }
    if (slot == value) {
        report_driver_transaction(process, signal_id);
        return;
    }
    slot = std::move(value);
    if (driver_change_hook) {
        driver_change_hook(process, signal_id, scheduler.now());
        publish_aggregate_leaf_driver_change(process, signal_id);
    }
    report_driver_transaction(process, signal_id);
    wake_switch_source_readers(signal_id, process);
}

void Interpreter::Impl::wake_switch_source_readers(
    const SignalId signal, const ProcessId writer)
{
    if (signal >= switch_source_readers.size()) {
        return;
    }
    for (const auto reader : switch_source_readers[signal]) {
        if (reader != writer
            && !(static_kernel && static_kernel->wake_switch_reader(reader))) {
            queue_next_delta(reader);
        }
    }
}

void Interpreter::Impl::commit_driver(
    const ProcessId process,
    const SignalId signal_id,
    PackedLogic4 value,
    const std::optional<SignalChangeOrigin> origin,
    const bool route_path)
{
    // The change is this driver's write (a nonblocking update, a staged or
    // kernel-published write of the process).
    const SignalChangeWriterScope writer_scope { *this, process };
    if (package_static_initialization_active) {
        initialize_package_static_signal(signal_id, std::move(value));
        return;
    }
    if (declaration_initialization_active
        && settle_declaration_initializer_write(
            process, signal_id, value, std::nullopt)) {
        return;
    }
    require_writable_aggregate_signal(signal_id);
    // A value reconnects a disconnected guarded driver.
    if (!vhdl_disconnected_drivers.empty()) {
        vhdl_disconnected_drivers.erase({ signal_id, process });
    }
    const auto change_origin = origin.value_or(
        capture_signal_change_origin(process));
    if (route_path && route_module_path_update(
            process, signal_id, value, std::nullopt,
            nullptr, 0, change_origin)) {
        return;
    }
    if (signal_id < signal_container_aggregate_aliases.size()
        && signal_container_aggregate_aliases[signal_id]) {
        const auto object
            = *signal_container_aggregate_aliases[signal_id];
        auto replacement = read_container_object_value(object);
        auto normalized = normalize_signal_value(
            signal_id, std::move(value));
        unpack_container_signal_value(replacement, normalized);
        write_container_object_value(
            object, replacement, process, change_origin);
        return;
    }
    if (get_signal(signal_id).resolution
        == ResolutionKind::none) {
        commit(signal_id, std::move(value), change_origin);
        report_driver_transaction(process, signal_id);
        return;
    }
    set_driver(process, signal_id, std::move(value));
    if (get_signal(signal_id).resolution == ResolutionKind::user_function) {
        // The driver's change schedules an update of the net, whose
        // resolution function runs when it matures (IEEE 1800-2023 6.6.7;
        // drain_vhdl_resolutions).
        queue_vhdl_conversion(signal_id);
        return;
    }
    commit_resolved(
        signal_id, resolved_driver_value(signal_id), change_origin);
}

void Interpreter::Impl::commit_resolved(
    const SignalId signal_id,
    PackedLogic4 value,
    const SignalChangeOrigin origin)
{
    require_writable_aggregate_signal(signal_id);
    const auto& signal = get_signal(signal_id);
    auto& handle = charge_decay_handles.at(signal_id);
    if (!signal.has_charge_strength) {
        commit(signal_id, std::move(value), origin);
        return;
    }
    const auto& cold = get_signal_cold(signal_id);

    const auto actively_driven = [&](const std::size_t bit) {
        if (cold.implicit_driver
            && *cold.implicit_driver != Logic4::z) {
            return true;
        }
        const auto contributes = [&](const Logic4 logic,
                                     const DriveStrength strength) {
            if (logic == Logic4::zero) {
                return strength.zero != StrengthRank::highz;
            }
            if (logic == Logic4::one) {
                return strength.one != StrengthRank::highz;
            }
            return logic == Logic4::x
                && (strength.zero != StrengthRank::highz
                    || strength.one != StrengthRank::highz);
        };
        bool active_driver { };
        driver_values.at(signal_id).for_each_in_process_order(
            [&](const DriverRecord& record) {
                if (!active_driver && contributes(
                        driver_force_logic4_at(
                            signal_id, record.process, record.value, bit),
                        record.strength)) {
                    active_driver = true;
                }
            });
        if (active_driver) {
            return true;
        }
        return external_driver_values.at(signal_id)
            && contributes(
                external_driver_values.at(signal_id)->get(bit), { });
    };
    bool any_released = false;
    auto& charge = *charge_values.at(signal_id);
    for (std::size_t bit = 0; bit < value.width(); ++bit) {
        if (actively_driven(bit)) {
            charge.set(bit, value.get(bit));
        } else {
            any_released = true;
        }
    }
    if (handle) {
        scheduler.cancel(*handle);
        handle.reset();
    }
    if (!any_released || cold.charge_decay == 0) {
        if (cold.charge_decay == 0) {
            for (std::size_t bit = 0; bit < charge.width(); ++bit) {
                if (!actively_driven(bit))
                    charge.set(bit, Logic4::z);
            }
            value = resolved_driver_value(signal_id);
        }
        commit(signal_id, std::move(value), origin);
        return;
    }

    commit(signal_id, std::move(value), origin);
    if (!cold.charge_decay) {
        return;
    }
    // A registered event (#128): one pending decay per net.
    const Scheduler::Task decay { events::make<events::ChargeDecay>(
        events::ChargeDecay::Payload { this, signal_id,
            origin.process_domain, origin.phase }) };
    if (origin.process_domain
        == ProcessSchedulingDomain::systemverilog) {
        handle = scheduler.schedule_systemverilog_after_cancelable(
            *cold.charge_decay, SchedulerPhase::active, signal_id, decay);
    } else {
        handle = scheduler.schedule_after_cancelable(
            *cold.charge_decay, SchedulerPhase::update, signal_id, decay);
    }
}

[[nodiscard]] PackedLogic4 Interpreter::Impl::underlying_driver_value(
    const ProcessId process,
    const SignalId signal_id) const
{
    if (get_signal(signal_id).resolution
        == ResolutionKind::none) {
        return driven_values.at(signal_id);
    }
    const auto& values = driver_values.at(signal_id);
    const auto* record = values.find(process);
    if (record == nullptr) {
        throw std::out_of_range(
            "process has no driver slot for SimIR signal");
    }
    return record->value;
}

[[nodiscard]] PackedLogic4 Interpreter::Impl::current_driver_value(
    const ProcessId process,
    const SignalId signal_id) const
{
    auto value = underlying_driver_value(process, signal_id);
    if (get_signal(signal_id).resolution == ResolutionKind::none) {
        return apply_force(signal_id, std::move(value));
    }
    return apply_driver_force(signal_id, process, std::move(value));
}

void Interpreter::Impl::commit_slice(
    const SignalId signal_id,
    PackedLogic4 value,
    const std::size_t offset,
    const SignalChangeOrigin origin)
{
    if (package_static_initialization_active) {
        if (signal_id >= driven_values.size()
            || offset > driven_values[signal_id].width()
            || value.width() > driven_values[signal_id].width() - offset) {
            throw std::invalid_argument {
                "package static initializer slice is outside its signal"
            };
        }
        auto updated = insert_value(
            driven_values[signal_id], value, offset);
        initialize_package_static_signal(signal_id, std::move(updated));
        return;
    }
    require_writable_aggregate_signal(signal_id);
    if (get_signal(signal_id).systemverilog_scalar
        != SystemVerilogScalarKind::None) {
        throw std::invalid_argument {
            "SimIR scalar signals do not support partial assignment"
        };
    }
    if (commit_slice_in_place(signal_id, value, offset, origin)) {
        return;
    }
    auto updated = insert_value(
        driven_values[signal_id], value, offset);
    stage_selected_signal_transaction(signal_id, offset, value.width());
    commit(signal_id, std::move(updated), origin);
    note_whole_signal_commit(signal_id);
}

bool Interpreter::Impl::ranged_commit_eligible(const SignalId signal_id) const
{
    const auto& signal = signals[signal_id];
    return !signal.event_variable
        && !(signal_id < signal_container_aggregate_aliases.size()
            && signal_container_aggregate_aliases[signal_id])
        && !forced_values[signal_id]
        && driven_values[signal_id].owned_plane_serial() != 0U
        && signal.initial_value.owned_plane_serial() != 0U
        && signal_last_values[signal_id].owned_plane_serial() != 0U
        && signal.initial_value.width() == driven_values[signal_id].width()
        && signal_last_values[signal_id].width()
            == driven_values[signal_id].width()
        && signal.initial_value.is_logic9()
            == driven_values[signal_id].is_logic9()
        && signal_last_values[signal_id].is_logic9()
            == driven_values[signal_id].is_logic9();
}

void Interpreter::Impl::note_whole_signal_commit(const SignalId signal_id)
{
    // A whole commit publishes the driven value: the current value equals
    // it, and the last value is the one before, which may differ anywhere.
    // commit() publishes a copy of the driven value: one storage, unless
    // the current value was already equal and kept.
    if (!ranged_commit_eligible(signal_id)
        || (signals[signal_id].initial_value.owned_plane_serial()
                != driven_values[signal_id].owned_plane_serial()
            && signals[signal_id].initial_value
                != driven_values[signal_id])) {
        ranged_signal_commits.erase(signal_id);
        return;
    }
    ranged_signal_commits.insert_or_assign(signal_id,
        RangedSignalCommit {
            driven_values[signal_id].owned_plane_serial(),
            signals[signal_id].initial_value.owned_plane_serial(),
            signal_last_values[signal_id].owned_plane_serial(),
            0U,
            driven_values[signal_id].width(),
        });
}

bool Interpreter::Impl::commit_slice_in_place(
    const SignalId signal_id,
    PackedLogic4& value,
    const std::size_t offset,
    const SignalChangeOrigin origin)
{
    const auto found = ranged_signal_commits.find(signal_id);
    if (found == ranged_signal_commits.end()) {
        return false;
    }
    auto& driven = driven_values[signal_id];
    auto& signal = signals[signal_id];
    auto& current = signal.initial_value;
    auto& last = signal_last_values[signal_id];
    const auto recorded = found->second;
    if (!ranged_commit_eligible(signal_id)
        || recorded.driven_serial != driven.owned_plane_serial()
        || recorded.current_serial != current.owned_plane_serial()
        || recorded.last_serial != last.owned_plane_serial()
        || value.width() == 0U || offset > driven.width()
        || value.width() > driven.width() - offset) {
        ranged_signal_commits.erase(found);
        return false;
    }
    value = coerce_value_kind(std::move(value), signal.value_kind);
    if (value.is_logic9() != driven.is_logic9()) {
        ranged_signal_commits.erase(found);
        return false;
    }
    // As commit() does with the whole value: the driven value takes the
    // slice; unforced, the current value is the driven one (both were
    // equal), published with its transaction and, when it changed, its
    // event (the last value is the current one before it).
    stage_selected_signal_transaction(signal_id, offset, value.width());
    const auto width = value.width();
    const bool stored_changed = driven.extract_bits(offset, width) != value;
    if (stored_changed) {
        driven.insert_bits(value, offset);
        note_aggregate_leaf_stored_change(signal_id);
        if (stored_signal_change_hook) {
            stored_signal_change_hook(signal_id, scheduler.now());
        }
    }
    {
        const std::array<SignalId, 1U> changed_signals { signal_id };
        auto reference_refresh
            = prepare_container_value_reference_refresh(changed_signals);
        ActiveContainerReferenceRefresh active_refresh;
        begin_container_value_reference_refresh(
            active_refresh, changed_signals, reference_refresh);
        const auto finish_refresh
            = [this](ActiveContainerReferenceRefresh* frame) noexcept {
                  end_container_value_reference_refresh(*frame);
              };
        const std::unique_ptr<ActiveContainerReferenceRefresh,
            decltype(finish_refresh)> refresh_scope(
            &active_refresh, finish_refresh);
        note_signal_transaction(signal_id, true, origin);
        if (current.extract_bits(offset, width) == value) {
            synchronize_container_value_references(
                changed_signals, reference_refresh);
        } else {
            // The last value equals the current one outside the recorded
            // bits: those make it the current value before this event.
            last.insert_bits(
                current.extract_bits(recorded.offset, recorded.width),
                recorded.offset);
            current.insert_bits(value, offset);
            ranged_signal_commits.insert_or_assign(signal_id,
                RangedSignalCommit {
                    driven.owned_plane_serial(),
                    current.owned_plane_serial(),
                    last.owned_plane_serial(),
                    offset,
                    width,
                });
            const auto first_word = offset / 64U;
            refresh_direct_signal_plane_words(signal_id, first_word,
                (offset + width - 1U) / 64U - first_word + 1U);
            synchronize_container_value_references(
                changed_signals, reference_refresh);
            publish_value_change(signal_id, true, origin);
        }
    }
    if (const auto again = ranged_signal_commits.find(signal_id);
        again != ranged_signal_commits.end()) {
        // An unchanged current value keeps the recorded bits; the driven
        // value's storage may have been detached by its write.
        again->second.driven_serial = driven.owned_plane_serial();
    }
    if (stored_changed) {
        publish_container_signal_aliases(signal_id, origin);
    }
    mark_switch_network_dirty(signal_id);
    refresh_switch_network();
    return true;
}

void Interpreter::Impl::commit_driver_slice(
    const ProcessId process,
    const SignalId signal_id,
    PackedLogic4 value,
    const std::size_t offset,
    const std::optional<SignalChangeOrigin> origin,
    const bool route_path)
{
    const SignalChangeWriterScope writer_scope { *this, process };
    if (package_static_initialization_active) {
        if (signal_id >= driven_values.size()
            || offset > driven_values[signal_id].width()
            || value.width() > driven_values[signal_id].width() - offset) {
            throw std::invalid_argument {
                "package static initializer slice is outside its signal"
            };
        }
        auto updated = insert_value(
            driven_values[signal_id], value, offset);
        initialize_package_static_signal(signal_id, std::move(updated));
        return;
    }
    if (declaration_initialization_active
        && settle_declaration_initializer_write(
            process, signal_id, value, offset)) {
        return;
    }
    if (!vhdl_disconnected_drivers.empty()) {
        vhdl_disconnected_drivers.erase({ signal_id, process });
    }
    require_writable_aggregate_signal(signal_id);
    const auto change_origin = origin.value_or(
        capture_signal_change_origin(process));
    if (route_path && route_module_path_update(
            process, signal_id, value, offset,
            nullptr, 0, change_origin)) {
        return;
    }
    if (signal_id < signal_container_aggregate_aliases.size()
        && signal_container_aggregate_aliases[signal_id]) {
        const auto object
            = *signal_container_aggregate_aliases[signal_id];
        const auto& aliases = container_element_signal_aliases.at(object);
        const auto element_width
            = get_container_object(object).initial_value.type.element_width;
        if (offset > get_signal(signal_id).initial_value.width()
            || value.width()
                > get_signal(signal_id).initial_value.width() - offset) {
            throw std::invalid_argument {
                "SimIR driver slice is outside its aggregate signal"
            };
        }
        stage_selected_signal_transaction(
            signal_id, offset, value.width(), process);
        const auto end = offset + value.width();
        const auto& container = get_container_object(object).initial_value;
        const auto& type = container.type;
        const auto proxy_width
            = static_cast<std::size_t>(get_signal(signal_id).initial_value.width());
        const auto& program = processes.program_view(process);
        const bool supported_family_shape
            = type.fixed && !type.dimensions.empty()
            && type.element_kind == ContainerElementKind::Packed
            && type.element_width != 0U && !aliases.empty()
            && aliases.size() == container.elements.size()
            && proxy_width % type.element_width == 0U
            && proxy_width / type.element_width == aliases.size()
            && std::ranges::all_of(aliases, [&](const auto& alias) {
                   return alias && alias->readable && alias->writable
                       && alias->signal < signals.size()
                       && signals[alias->signal].initial_value.width()
                           == type.element_width;
               });
        if (supported_family_shape
            && can_stage_container_alias_deposit(object)
            && !program.switch_source() && !program.switch_bidirectional()
            && !program.switch_target()) {
            std::vector<std::uint8_t> selected_leaves(aliases.size());
            std::vector<PackedLogic4> leaf_values;
            leaf_values.reserve(aliases.size());
            for (const auto& alias : aliases) {
                leaf_values.push_back(driven_values.at(alias->signal));
            }

            for (std::size_t ordinal = 0U;
                ordinal < aliases.size(); ++ordinal) {
                const auto& alias = *aliases[ordinal];
                const auto base = (aliases.size() - ordinal - 1U)
                    * static_cast<std::size_t>(type.element_width);
                const auto leaf_end
                    = base + static_cast<std::size_t>(type.element_width);
                const auto begin = std::max(offset, base);
                const auto finish = std::min(end, leaf_end);
                if (begin >= finish) {
                    continue;
                }

                auto driver_value = initial_driver_value(alias.signal, process);
                if (const auto* record
                    = driver_values.at(alias.signal).find(process)) {
                    driver_value = record->value;
                }
                auto fragment
                    = value.extract_bits(begin - offset, finish - begin);
                leaf_values[ordinal] = insert_value(
                    std::move(driver_value), fragment, begin - base);
                selected_leaves[ordinal] = 1U;
            }

            if (std::ranges::any_of(
                    selected_leaves, [](const std::uint8_t selected) {
                        return selected != 0U;
                    })) {
                auto prepared = prepare_container_alias_driver_family(
                    object, process, leaf_values, change_origin,
                    selected_leaves);
                begin_container_alias_driver_family(prepared);
                install_container_alias_driver_family(prepared);
                notify_container_alias_driver_family_raw(prepared);
                finish_container_alias_driver_family_raw(prepared);
                finalize_container_alias_driver_family(prepared);
                return;
            }
        }

        begin_aggregate_signal_batch(signal_id, change_origin);
        try {
            for (std::size_t ordinal = 0U;
                ordinal < aliases.size(); ++ordinal) {
                const auto& alias = *aliases[ordinal];
                const auto base = (aliases.size() - ordinal - 1U)
                    * element_width;
                const auto leaf_end = base + element_width;
                const auto begin = std::max(offset, base);
                const auto finish = std::min(end, leaf_end);
                if (begin >= finish) {
                    continue;
                }
                commit_driver_slice(
                    process, alias.signal,
                    value.extract_bits(begin - offset, finish - begin),
                    begin - base, change_origin, false);
            }
        } catch (...) {
            finish_aggregate_signal_batch(signal_id);
            throw;
        }
        finish_aggregate_signal_batch(signal_id);
        return;
    }
    if (get_signal(signal_id).resolution
        == ResolutionKind::none) {
        const auto width = static_cast<std::uint32_t>(value.width());
        commit_slice(
            signal_id, std::move(value), offset, change_origin);
        report_driver_transaction(process, signal_id,
            static_cast<std::uint32_t>(offset), width);
        return;
    }
    if (offset > get_signal(signal_id).initial_value.width()
        || value.width()
            > get_signal(signal_id).initial_value.width() - offset) {
        throw std::invalid_argument {
            "SimIR driver slice is outside its signal"
        };
    }
    stage_selected_signal_transaction(
        signal_id, offset, value.width(), process);
    const auto updated = insert_value(
        driver_slot(process, signal_id),
        value,
        offset);
    commit_driver(
        process, signal_id, std::move(updated), change_origin, false);
}

} // namespace fsim::runtime::simir
