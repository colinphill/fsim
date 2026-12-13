// SPDX-License-Identifier: Apache-2.0
#include "hierarchy_builder_internal.hpp"
#include "fsim/runtime/simir_shared_body_scan.hpp"
#include "fsim/support/parallel_for.hpp"
#include "fsim/runtime/logic.hpp"
#include "fsim/semantic/compiled_design_resolver.hpp"
#include "fsim/semantic/lookup_verify.hpp"
#include "fsim/support/phase_profile.hpp"
#include "fsim/support/trace.hpp"
#include "fsim/support/systemverilog_builtin_type.hpp"
#include "fsim/support/vhdl_identifier.hpp"
#include "../runtime/simir_process_program.hpp"
#include "elaboration_targets.hpp"
#include "elaborator_internal.hpp"
#include "fsim/elaboration/elaborator.hpp"
#include "fsim/frontend/design_core.hpp"
#include "fsim/frontend/source.hpp"
#include "fsim/frontend/systemverilog_scalars.hpp"
#include "fsim/runtime/file_operations.hpp"
#include "fsim/runtime/packed_value.hpp"
#include "fsim/runtime/scheduler.hpp"
#include "fsim/runtime/simir.hpp"
#include "fsim/runtime/simir_container_value.hpp"
#include "fsim/runtime/simir_ids.hpp"
#include "fsim/runtime/simir_shared_vector.hpp"
#include "fsim/semantic/compiled_design.hpp"
#include "fsim/semantic/model.hpp"
#include "fsim/semantic/systemverilog_hir.hpp"
#include "fsim/semantic/vhdl_hir.hpp"
#include "scoped_bindings.hpp"

#include <cstdio>
#include <algorithm>
#include <cctype>
#include <cstdlib>
#include <exception>
#include <limits>
#include <iostream>
#include <iterator>
#include <map>
#include <optional>
#include <ranges>
#include <type_traits>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <cstdint>
#include <functional>
#include <string>
#include <string_view>
#include <vector>

namespace fsim::elaboration {
using namespace runtime::simir;
using namespace elaboration_detail;

namespace {

const semantic::sv::Declaration* compiled_systemverilog_declaration(
    const semantic::CompiledDesign& compiled,
    const semantic::DeclarationId id)
{
    const auto found = compiled.find_declaration(id);
    return found && found->systemverilog != nullptr
        ? found->systemverilog
        : nullptr;
}

const semantic::sv::TypeDefinition* compiled_systemverilog_type(
    const semantic::CompiledDesign& compiled,
    const semantic::TypeId id)
{
    const auto found = compiled.find_type(id);
    return found && found->systemverilog != nullptr
        ? found->systemverilog
        : nullptr;
}

} // namespace

HierarchyBuilder::ElementNetRewriteCensus
HierarchyBuilder::rewrite_eligible_element_net_families()
{
    ElementNetRewriteCensus census;

    struct ElementNetFamily {
        ContainerObjectId object { };
        SignalId proxy { };
        std::uint32_t element_width { };
        std::uint32_t element_count { };
        std::int32_t declared_left { };
        std::int32_t declared_right { };
        std::size_t dimension_count { };
        bool readable { };
        bool writable { };
        std::vector<std::string> leaf_names;
        std::vector<std::string> leaf_suffixes;
        std::vector<PackedLogic4> initial_elements;
        std::vector<SignalId> leaves;
    };

    // Reuse declaration indexes once. Besides avoiding repeated full scans,
    // this lets every candidate fail before any signal or alias is appended.
    std::unordered_map<ContainerObjectId, const ContainerSignalAlias*>
        alias_by_object;
    std::unordered_set<ContainerObjectId> duplicate_alias_objects;
    std::unordered_map<SignalId, ContainerObjectId> first_object_by_signal;
    std::unordered_set<SignalId> duplicate_alias_signals;
    for (const auto& alias : design_.container_signal_aliases_) {
        if (!alias_by_object.emplace(alias.object, &alias).second) {
            duplicate_alias_objects.insert(alias.object);
        }
        const auto [signal_position, signal_inserted]
            = first_object_by_signal.emplace(alias.signal, alias.object);
        if (!signal_inserted && signal_position->second != alias.object) {
            duplicate_alias_signals.insert(alias.signal);
        }
    }
    std::unordered_set<ContainerObjectId> already_aggregated_objects;
    for (const auto& alias : design_.container_aggregate_signal_aliases_) {
        already_aggregated_objects.insert(alias.object);
    }
    std::unordered_set<ContainerObjectId> existing_element_objects;
    for (const auto& alias : design_.container_element_signal_aliases_) {
        existing_element_objects.insert(alias.object);
    }
    std::unordered_map<SignalId, std::vector<std::string>> names_by_signal;
    names_by_signal.reserve(design_.signal_by_name_.size());
    for (const auto& [name, signal] : design_.signal_by_name_) {
        names_by_signal[signal].push_back(name);
    }
    for (auto& [signal, names] : names_by_signal) {
        (void)signal;
        std::ranges::sort(names);
    }

    // Terminal-level switch and timing objects need their original signal
    // identity. Exclude only the families they actually mention.
    std::unordered_set<SignalId> unsupported_terminal_signals;
    for (std::size_t process_index = 0U;
        process_index < design_.process_count(); ++process_index) {
        const auto process = design_.process_view(process_index);
        if (process.switch_source()) {
            unsupported_terminal_signals.insert(*process.switch_source());
        }
        if (process.switch_target()) {
            unsupported_terminal_signals.insert(*process.switch_target());
        }
        if (process.switch_control()) {
            unsupported_terminal_signals.insert(*process.switch_control());
        }
    }
    const auto record_path_terminals = [&](
        const ModulePathExpression& expression) {
        for (const auto& node : expression.nodes) {
            if (node.operation == ModulePathExpressionOperator::terminal) {
                unsupported_terminal_signals.insert(node.terminal.signal);
            }
        }
    };
    for (const auto& path : design_.verilog_specify_paths_) {
        for (const auto& terminal : path.sources) {
            unsupported_terminal_signals.insert(terminal.signal);
        }
        for (const auto& terminal : path.destinations) {
            unsupported_terminal_signals.insert(terminal.signal);
        }
        record_path_terminals(path.condition_program);
        record_path_terminals(path.data_source_program);
    }
    for (const auto& check : design_.verilog_timing_checks_) {
        unsupported_terminal_signals.insert(check.reference.terminal.signal);
        if (check.data) {
            unsupported_terminal_signals.insert(check.data->terminal.signal);
        }
        if (check.notifier) {
            unsupported_terminal_signals.insert(*check.notifier);
        }
        if (check.delayed_reference) {
            unsupported_terminal_signals.insert(
                check.delayed_reference->signal);
        }
        if (check.delayed_data) {
            unsupported_terminal_signals.insert(check.delayed_data->signal);
        }
        for (const auto& node : check.reference.condition.nodes) {
            if (node.operation == ModulePathExpressionOperator::terminal) {
                unsupported_terminal_signals.insert(node.terminal.signal);
            }
        }
        if (check.data) {
            for (const auto& node : check.data->condition.nodes) {
                if (node.operation
                    == ModulePathExpressionOperator::terminal) {
                    unsupported_terminal_signals.insert(node.terminal.signal);
                }
            }
        }
    }

    std::vector<ElementNetFamily> families;
    families.reserve(design_.container_object_info_.size());
    std::unordered_set<std::string> planned_leaf_names;
    for (const auto& object_info : design_.container_object_info_) {
        const auto object_id = object_info.id;
        if (object_id >= design_.container_objects_.size()
            || object_info.is_port || object_info.slice_alias
            || duplicate_alias_objects.contains(object_id)
            || already_aggregated_objects.contains(object_id)
            || existing_element_objects.contains(object_id)) {
            continue;
        }

        const auto& type = object_info.type;
        // An array of nets of a user-defined nettype (6.6.7) may have a
        // two-state element type.
        const auto nettype_alias = alias_by_object.find(object_id);
        const bool nettype_array = nettype_alias != alias_by_object.end()
            && systemverilog_function_resolvers_.contains(
                nettype_alias->second->signal);
        if (!type.fixed || type.queue || type.associative
            || type.string_indices || (type.two_state && !nettype_array)
            || type.element_kind != ContainerElementKind::Packed
            || type.element_width == 0U
            || type.scalar_kind != frontend::SystemVerilogScalarKind::None
            || type.dimensions.empty()
            || !type.element_types.empty()
            || !type.element_nominal_type.empty()
            || type.element_nominal_type_id) {
            continue;
        }

        const auto alias_position = alias_by_object.find(object_id);
        if (alias_position == alias_by_object.end()) {
            continue;
        }
        const auto& alias = *alias_position->second;
        if (!alias.readable || !alias.writable) {
            continue;
        }

        std::uint64_t count64 = 1U;
        bool count_overflow { };
        for (const auto& [left, right] : type.dimensions) {
            const auto extent = static_cast<std::uint64_t>(
                left >= right
                    ? static_cast<std::int64_t>(left) - right
                    : static_cast<std::int64_t>(right) - left) + 1U;
            if (extent > std::numeric_limits<std::uint32_t>::max()
                || count64 > std::numeric_limits<std::uint32_t>::max()
                    / extent) {
                count_overflow = true;
                break;
            }
            count64 *= extent;
        }
        if (count_overflow) {
            continue;
        }
        const auto total_width64 = count64 * type.element_width;
        if (total_width64 > std::numeric_limits<std::uint32_t>::max()
            || total_width64
                > maximum_container_storage_bytes * 8U) {
            continue;
        }

        const auto& object = design_.container_objects_[object_id];
        if (object.slice_alias || object.initial_value.type != type
            || object.initial_value.elements.size() != count64
            || !object.initial_value.string_elements.empty()
            || !object.initial_value.nested_elements.empty()) {
            continue;
        }
        const auto proxy = alias.signal;
        if (proxy >= design_.signal_info_.size()
            || proxy >= design_.signals_.size()
            || duplicate_alias_signals.contains(proxy)) {
            continue;
        }
        const auto& proxy_info = design_.signal_info_[proxy];
        const auto& proxy_signal = design_.signals_[proxy];
        if ((proxy_info.systemverilog_net_kind
                    != support::SystemVerilogNetKind::wire
                && proxy_info.systemverilog_net_kind
                    != support::SystemVerilogNetKind::tri
                && !nettype_array)
            || (proxy_info.source_domain != frontend::ValueDomain::Logic4
                && !(nettype_array
                    && proxy_info.source_domain
                        == frontend::ValueDomain::Bit2))
            || proxy_info.is_port
            || proxy_info.vhdl_array != nullptr
            || proxy_info.vhdl_access != nullptr
            || proxy_info.vhdl_physical != nullptr
            || !proxy_info.vhdl_mode_view_bindings.empty()
            || proxy_info.width != total_width64
            || proxy_signal.initial_value.width() != total_width64
            || proxy_signal.initial_value.is_logic9()
            || proxy_signal.value_kind != ValueKind::logic4
            || proxy_signal.charge_strength
            || proxy_signal.charge_decay
            || proxy_signal.implicit_driver) {
            continue;
        }
        record_lowering_census(census.shape_qualified_families);
        record_lowering_census(
            census.shape_qualified_leaves,
            static_cast<std::size_t>(count64));
        if (unsupported_terminal_signals.contains(proxy)) {
            record_lowering_census(
                census.terminal_fallback_families);
            record_lowering_census(
                census.terminal_fallback_leaves,
                static_cast<std::size_t>(count64));
            continue;
        }
        if (resolver_by_signal_.contains(proxy)) {
            record_lowering_census(
                census.resolver_fallback_families);
            continue;
        }

        ElementNetFamily family;
        family.object = object_id;
        family.proxy = proxy;
        family.element_width = type.element_width;
        family.element_count = static_cast<std::uint32_t>(count64);
        family.declared_left = type.dimensions.front().first;
        family.declared_right = type.dimensions.front().second;
        family.dimension_count = type.dimensions.size();
        family.readable = alias.readable;
        family.writable = alias.writable;
        family.leaf_names.reserve(family.element_count);
        family.leaf_suffixes.reserve(family.element_count);
        family.initial_elements.reserve(family.element_count);

        bool valid_initial_cache_shape = true;
        bool invalid_initial_cache_shape = false;
        bool ordinal_out_of_range = false;
        bool name_collision = false;
        std::unordered_set<std::string> local_leaf_names;
        std::vector<std::string> newly_planned_leaf_names;
        const auto add_leaf_name = [&](std::string leaf_name) {
            if (!local_leaf_names.insert(leaf_name).second) {
                return;
            }
            if (const auto existing
                = design_.signal_by_name_.find(leaf_name);
                existing != design_.signal_by_name_.end()
                && existing->second != proxy) {
                name_collision = true;
            }
            if (planned_leaf_names.insert(leaf_name).second) {
                newly_planned_leaf_names.push_back(std::move(leaf_name));
            } else {
                name_collision = true;
            }
        };
        for (std::uint32_t ordinal = 0U;
            ordinal < family.element_count;
            ++ordinal) {
            // ContainerValue uses row-major declared order: the last
            // unpacked dimension varies fastest, regardless of direction.
            auto remaining = static_cast<std::uint64_t>(ordinal);
            auto stride = count64;
            std::string suffix;
            for (const auto& [left, right] : type.dimensions) {
                const auto extent = static_cast<std::uint64_t>(
                    left >= right
                        ? static_cast<std::int64_t>(left) - right
                        : static_cast<std::int64_t>(right) - left) + 1U;
                stride /= extent;
                const auto position = remaining / stride;
                remaining %= stride;
                const auto source_index = static_cast<std::int64_t>(left)
                    + (left >= right
                            ? -static_cast<std::int64_t>(position)
                            : static_cast<std::int64_t>(position));
                if (source_index < std::numeric_limits<std::int32_t>::min()
                    || source_index > std::numeric_limits<std::int32_t>::max()) {
                    valid_initial_cache_shape = false;
                    ordinal_out_of_range = true;
                    break;
                }
                suffix += "[" + std::to_string(source_index) + "]";
            }
            if (!valid_initial_cache_shape) {
                break;
            }

            const auto offset
                = (static_cast<std::size_t>(family.element_count)
                    - static_cast<std::size_t>(ordinal) - 1U)
                * static_cast<std::size_t>(family.element_width);
            const auto& cached_element
                = object.initial_value.elements[ordinal];
            if (cached_element.width() != family.element_width
                || cached_element.is_logic9()) {
                valid_initial_cache_shape = false;
                invalid_initial_cache_shape = true;
                break;
            }
            // The readable aggregate proxy is authoritative for current leaf
            // values. Its container cache can still hold default X values
            // while an undriven wire proxy begins at Z.
            auto initial = proxy_signal.initial_value.extract_bits(
                offset, family.element_width);

            const auto canonical_name = object_info.name + suffix;
            const auto names = names_by_signal.find(proxy);
            add_leaf_name(canonical_name);
            if (names != names_by_signal.end()) {
                for (const auto& public_name : names->second) {
                    add_leaf_name(public_name + suffix);
                }
            }
            family.leaf_names.push_back(canonical_name);
            family.leaf_suffixes.push_back(std::move(suffix));
            family.initial_elements.push_back(std::move(initial));
        }
        if (!valid_initial_cache_shape || name_collision) {
            if (invalid_initial_cache_shape) {
                record_lowering_census(
                    census.invalid_initial_cache_shape_fallback_families);
            }
            if (ordinal_out_of_range) {
                record_lowering_census(
                    census.ordinal_range_fallback_families);
            }
            if (name_collision) {
                record_lowering_census(
                    census.name_collision_fallback_families);
            }
            for (const auto& name : newly_planned_leaf_names) {
                planned_leaf_names.erase(name);
            }
            continue;
        }
        families.push_back(std::move(family));
        record_lowering_census(census.candidate_families);
        record_lowering_census(
            census.candidate_leaves, families.back().element_count);
    }

    if (families.empty()) {
        return census;
    }

    // VHDL projected writes carry transaction semantics that still target the
    // original aggregate signal. Until aggregate projection publication is
    // certified against physical element aliases, keep only the referenced
    // proxy family on its retained representation. Inspect expanded operation
    // bindings so shared process templates are checked against their actual
    // signal IDs rather than their canonical body IDs. Do this only after a
    // candidate family exists so ordinary designs pay no process-scan cost.
    std::unordered_set<SignalId> candidate_proxies;
    candidate_proxies.reserve(families.size());
    for (const auto& family : families) {
        candidate_proxies.insert(family.proxy);
    }
    std::unordered_set<SignalId> projected_write_signals;
    SharedBodyOperationScan projected_writes { [](const Operation& shared) {
        return operation_holds<WriteProjected>(shared)
            || operation_holds<WriteProjectedWaveform>(shared)
            || operation_holds<WriteProjectedSlice>(shared)
            || operation_holds<WriteProjectedWaveformSlice>(shared)
            || operation_holds<WriteProjectedDynamicSlice>(shared)
            || operation_holds<WriteProjectedWaveformDynamicSlice>(shared);
    } };
    for (std::size_t process_index = 0U;
        process_index < design_.process_count(); ++process_index) {
        const auto process = design_.process_view(process_index);
        projected_writes.visit(process.operations(),
            [&](std::size_t, const Operation& operation) {
            visit_operation(
                [&](const auto& value) {
                    using Type = std::decay_t<decltype(value)>;
                    if constexpr (
                        std::is_same_v<Type, WriteProjected>
                        || std::is_same_v<Type, WriteProjectedWaveform>
                        || std::is_same_v<Type, WriteProjectedSlice>
                        || std::is_same_v<
                            Type, WriteProjectedWaveformSlice>
                        || std::is_same_v<
                            Type, WriteProjectedDynamicSlice>
                        || std::is_same_v<
                            Type, WriteProjectedWaveformDynamicSlice>) {
                        if (candidate_proxies.contains(value.signal.id())) {
                            projected_write_signals.insert(value.signal.id());
                            record_lowering_census(
                                census.projected_write_operations);
                        }
                    }
                },
                operation);
        });
    }
    std::erase_if(
        families,
        [&](const ElementNetFamily& family) {
            if (!projected_write_signals.contains(family.proxy)) {
                return false;
            }
            record_lowering_census(
                census.projected_fallback_families);
            record_lowering_census(
                census.projected_fallback_leaves,
                family.element_count);
            return true;
        });
    if (lowering_census_enabled_) {
        census.eligible_families = families.size();
        for (const auto& family : families) {
            census.eligible_leaves += family.element_count;
        }
    }
    if (families.empty()) {
        return census;
    }

    const auto signal_capacity = static_cast<std::uint64_t>(
        std::numeric_limits<SignalId>::max());
    std::uint64_t required_signal_count { };
    for (const auto& family : families) {
        required_signal_count += family.element_count;
    }
    if (static_cast<std::uint64_t>(design_.signals_.size())
            + required_signal_count
        > signal_capacity) {
        if (lowering_census_enabled_) {
            census.capacity_fallback_families = families.size();
            for (const auto& family : families) {
                census.capacity_fallback_leaves += family.element_count;
            }
        }
        return census;
    }

    for (auto& family : families) {
        family.leaves.reserve(family.element_count);
        const auto proxy_info = design_.signal_info_[family.proxy];
        const auto proxy_signal = design_.signals_[family.proxy];
        const auto names = names_by_signal.find(family.proxy);
        for (std::uint32_t ordinal = 0U;
            ordinal < family.element_count;
            ++ordinal) {
            const auto leaf_id = static_cast<SignalId>(
                design_.signals_.size());
            const auto& suffix = family.leaf_suffixes[ordinal];
            const auto& leaf_name = family.leaf_names[ordinal];
            auto leaf_info = proxy_info;
            leaf_info.id = leaf_id;
            leaf_info.name = leaf_name;
            leaf_info.width = family.element_width;
            leaf_info.is_port = false;
            leaf_info.direction = frontend::PortDirection::Unknown;
            auto leaf_signal = proxy_signal;
            leaf_signal.name = leaf_name;
            leaf_signal.initial_value = family.initial_elements[ordinal];
            // Hierarchy validation replaces this staging value with the
            // declared net type's real resolution kind before design freeze.
            leaf_signal.resolution = ResolutionKind::none;
            ElaboratedDesign::record_owner(design_.signal_owners_,
                design_.signal_info_.size(), ElaboratedDesign::owner_of(design_.signal_owners_, family.proxy)); // gate BE H5
            design_.signal_info_.push_back(std::move(leaf_info));
            design_.signals_.push_back(std::move(leaf_signal));
            family.leaves.push_back(leaf_id);
            // Each element of an array of nets of a user-defined nettype
            // is a net of that nettype, resolved on its own (IEEE 1800-2023
            // 6.6.7).
            if (const auto pending
                = systemverilog_function_resolvers_.find(family.proxy);
                pending != systemverilog_function_resolvers_.end()) {
                auto element = pending->second;
                element.array = false;
                systemverilog_function_resolvers_.insert_or_assign(
                    leaf_id, std::move(element));
            }
            design_.container_element_signal_aliases_.push_back(
                ContainerElementSignalAlias {
                    family.object,
                    ordinal,
                    leaf_id,
                    family.readable,
                    family.writable,
                });

            design_.signal_by_name_.insert_or_assign(leaf_name, leaf_id);
            if (names != names_by_signal.end()) {
                for (const auto& public_name : names->second) {
                    // An element of another name of the array is a name of
                    // the same kind: root-relative, or owned as that name
                    // is (gate BE H5).
                    const auto element_name = public_name + suffix;
                    design_.signal_by_name_.insert_or_assign(
                        element_name, leaf_id);
                    if (design_.root_relative_alias_paths_.contains(
                            public_name)) {
                        design_.root_relative_alias_paths_.insert(
                            element_name);
                    }
                    if (const auto owner = design_.alias_owners_.find(
                            public_name);
                        owner != design_.alias_owners_.end()) {
                        design_.alias_owners_.insert_or_assign(
                            element_name, owner->second);
                    }
                }
            }
        }
        // The array itself is no net of the nettype: its elements are. It
        // is their aggregate view, of their resolution.
        if (systemverilog_function_resolvers_.erase(family.proxy) != 0U) {
            systemverilog_nettype_array_proxies_.insert(family.proxy);
        }
    }

    std::unordered_map<SignalId, std::size_t> family_by_proxy;
    family_by_proxy.reserve(families.size());
    std::unordered_map<ContainerObjectId, std::size_t> family_by_object;
    family_by_object.reserve(families.size());
    std::unordered_set<ContainerObjectId> family_objects;
    family_objects.reserve(families.size());
    for (std::size_t index = 0U; index < families.size(); ++index) {
        const auto& family = families[index];
        family_by_proxy.emplace(family.proxy, index);
        family_by_object.emplace(family.object, index);
        family_objects.insert(family.object);
        design_.container_aggregate_signal_aliases_.push_back(
            ContainerAggregateSignalAlias {
                family.object,
                family.proxy,
                family.readable,
                family.writable,
            });
    }
    std::erase_if(
        design_.container_signal_aliases_,
        [&](const ContainerSignalAlias& alias) {
            return family_objects.contains(alias.object);
        });
    design_.invalidate_container_alias_indexes();
    if (lowering_census_enabled_) {
        census.physical_families = families.size();
        census.physical_leaves = static_cast<std::size_t>(
            required_signal_count);
    }

    const auto map_leaf_interval = [&](const SignalId proxy,
                                       const std::uint32_t offset,
                                       const std::uint32_t width)
        -> std::optional<std::pair<SignalId, std::uint32_t>> {
        const auto family_index = family_by_proxy.find(proxy);
        if (family_index == family_by_proxy.end() || width == 0U) {
            return std::nullopt;
        }
        const auto& family = families[family_index->second];
        const auto end = static_cast<std::uint64_t>(offset) + width;
        const auto total_width
            = static_cast<std::uint64_t>(family.element_width)
            * family.element_count;
        if (end > total_width) {
            return std::nullopt;
        }
        const auto first_lane = offset / family.element_width;
        const auto last_lane = static_cast<std::uint32_t>(
            (end - 1U) / family.element_width);
        if (first_lane != last_lane
            || first_lane >= family.element_count) {
            return std::nullopt;
        }
        const auto ordinal = family.element_count - first_lane - 1U;
        return std::pair {
            family.leaves[ordinal],
            offset % family.element_width,
        };
    };

    if (lowering_census_enabled_) {
        for (std::size_t process_index = 0U;
            process_index < design_.process_count(); ++process_index) {
            const auto process = design_.process_view(process_index);
            for (const auto& sensitivity : process.static_sensitivity()) {
                if (!family_by_proxy.contains(sensitivity.signal)) {
                    continue;
                }
                ++census.proxy_sensitivity_entries;
                if (!map_leaf_interval(
                        sensitivity.signal,
                        sensitivity.offset,
                        sensitivity.width)) {
                    ++census.sensitivity_range_fallbacks;
                }
            }
        }
    }

    const auto register_use_is_known = [](
        const Operation& operation,
        const RegisterId register_id) {
        bool known = false;
        bool used = false;
        visit_operation(
            [&](const auto& value) {
                using Type = std::decay_t<decltype(value)>;
                if constexpr (std::is_same_v<Type, LoadConstant>
                    || std::is_same_v<Type, ReadSignal>
                    || std::is_same_v<Type, ReadSimulationTime>
                    || std::is_same_v<Type, SignalEvent>
                    || std::is_same_v<Type, SignalLastValue>
                    || std::is_same_v<Type, SignalLastEvent>
                    || std::is_same_v<Type, SignalActive>
                    || std::is_same_v<Type, SignalLastActive>
                    || std::is_same_v<Type, SignalDriving>
                    || std::is_same_v<Type, SignalDrivingValue>
                    || std::is_same_v<Type, EventTriggered>) {
                    known = true;
                    used = value.destination == register_id;
                } else if constexpr (
                    std::is_same_v<Type, EventArrayElement>) {
                    known = true;
                    used = value.index == register_id
                        || (value.destination
                            && *value.destination == register_id);
                } else if constexpr (std::is_same_v<Type, Extract>) {
                    known = true;
                    used = value.source == register_id
                        || value.destination == register_id;
                } else if constexpr (
                    std::is_same_v<Type, CopyRegister>
                    || std::is_same_v<Type, ConvertToTwoState>
                    || std::is_same_v<Type, UnaryNot>
                    || std::is_same_v<Type, LogicalNot>
                    || std::is_same_v<Type, Reduction>
                    || std::is_same_v<Type, CountOnes>
                    || std::is_same_v<Type, CountBits>
                    || std::is_same_v<Type, DynamicExtract>
                    || std::is_same_v<Type, DynamicPartSelect>
                    || std::is_same_v<Type, IntegerUnary>) {
                    known = true;
                    used = value.source == register_id
                        || value.destination == register_id;
                    if constexpr (
                        std::is_same_v<Type, DynamicExtract>) {
                        used = used
                            || value.selection.index == register_id;
                    } else if constexpr (
                        std::is_same_v<Type, DynamicPartSelect>) {
                        used = used || value.base == register_id;
                    }
                } else if constexpr (
                    std::is_same_v<Type, Shift>) {
                    known = true;
                    used = value.value == register_id
                        || value.amount == register_id
                        || value.destination == register_id;
                } else if constexpr (
                    std::is_same_v<Type, LogicalBinary>
                    || std::is_same_v<Type, Binary>
                    || std::is_same_v<Type, IntegerBinary>) {
                    known = true;
                    used = value.lhs == register_id
                        || value.rhs == register_id
                        || value.destination == register_id;
                } else if constexpr (
                    std::is_same_v<Type, ConditionalSelect>) {
                    known = true;
                    used = value.condition == register_id
                        || value.when_true == register_id
                        || value.when_false == register_id
                        || value.destination == register_id;
                } else if constexpr (
                    std::is_same_v<Type, Concatenate>) {
                    known = true;
                    used = value.destination == register_id
                        || std::ranges::find(
                            value.operands, register_id)
                            != value.operands.end();
                } else if constexpr (std::is_same_v<Type, Insert>) {
                    known = true;
                    used = value.target == register_id
                        || value.source == register_id
                        || value.destination == register_id;
                } else if constexpr (
                    std::is_same_v<Type, DynamicInsert>
                    || std::is_same_v<Type, DynamicPartInsert>) {
                    known = true;
                    used = value.target == register_id
                        || value.source == register_id
                        || value.destination == register_id;
                    if constexpr (std::is_same_v<Type, DynamicInsert>) {
                        used = used
                            || value.selection.index == register_id;
                    } else {
                        used = used || value.selection.base == register_id;
                    }
                } else if constexpr (
                    std::is_same_v<Type, WriteBlocking>
                    || std::is_same_v<Type, WriteUpdate>
                    || std::is_same_v<Type, WriteAfter>
                    || std::is_same_v<Type, WriteInertial>
                    || std::is_same_v<Type, WriteDelayed>
                    || std::is_same_v<Type, WriteProjected>
                    || std::is_same_v<Type, WriteBlockingSlice>
                    || std::is_same_v<Type, WriteUpdateSlice>
                    || std::is_same_v<Type, WriteAfterSlice>
                    || std::is_same_v<Type, WriteInertialSlice>
                    || std::is_same_v<Type, WriteNetDelay>
                    || std::is_same_v<Type, WriteProjectedSlice>
                    || std::is_same_v<Type, WriteBlockingDynamicSlice>
                    || std::is_same_v<Type, WriteUpdateDynamicSlice>
                    || std::is_same_v<Type, WriteAfterDynamicSlice>
                    || std::is_same_v<Type,
                        WriteBlockingDynamicPartSlice>
                    || std::is_same_v<Type, WriteUpdateDynamicPartSlice>
                    || std::is_same_v<Type, WriteAfterDynamicPartSlice>
                    || std::is_same_v<Type, WriteInertialDynamicSlice>
                    || std::is_same_v<Type,
                        WriteInertialDynamicPartSlice>
                    || std::is_same_v<Type, WriteProjectedDynamicSlice>) {
                    known = true;
                    used = value.source == register_id;
                    if constexpr (std::is_same_v<Type, WriteDelayed>) {
                        used = used || value.delay.source == register_id
                            || (value.fall
                                && value.fall->source == register_id)
                            || (value.turnoff
                                && value.turnoff->source == register_id);
                    }
                    if constexpr (
                        std::is_same_v<Type, WriteBlockingDynamicSlice>
                        || std::is_same_v<Type, WriteUpdateDynamicSlice>
                        || std::is_same_v<Type, WriteAfterDynamicSlice>
                        || std::is_same_v<Type, WriteInertialDynamicSlice>
                        || std::is_same_v<Type, WriteProjectedDynamicSlice>) {
                        used = used || value.selection.index == register_id;
                    } else if constexpr (
                        std::is_same_v<Type,
                            WriteBlockingDynamicPartSlice>
                        || std::is_same_v<Type,
                            WriteUpdateDynamicPartSlice>
                        || std::is_same_v<Type,
                            WriteAfterDynamicPartSlice>
                        || std::is_same_v<Type,
                            WriteInertialDynamicPartSlice>) {
                        used = used || value.selection.base == register_id;
                    }
                } else if constexpr (
                    std::is_same_v<Type, WriteContainerObjectElement>) {
                    known = true;
                    used = value.index == register_id
                        || value.source == register_id;
                    if (value.dynamic_part) {
                        used = used
                            || value.dynamic_part->base == register_id;
                    }
                    used = used
                        || std::ranges::any_of(value.levels,
                            [&](const auto& level) {
                                return level.index == register_id;
                            });
                } else if constexpr (std::is_same_v<Type, WaitFor>) {
                    known = true;
                    used = value.source && *value.source == register_id;
                } else if constexpr (std::is_same_v<Type, Assert>) {
                    known = true;
                    used = value.condition == register_id;
                } else if constexpr (
                    std::is_same_v<Type, Branch>) {
                    known = true;
                    used = value.condition == register_id;
                } else if constexpr (
                    std::is_same_v<Type, WaitOn>) {
                    known = true;
                    used = (value.timeout_result
                               && *value.timeout_result == register_id)
                        || (value.timeout_source
                            && *value.timeout_source == register_id);
                } else if constexpr (
                    std::is_same_v<Type, WaitOrder>) {
                    known = true;
                    used = value.result == register_id;
                } else if constexpr (
                    std::is_same_v<Type, Pause>
                    || std::is_same_v<Type, Stop>) {
                    known = true;
                    used = value.status
                        && *value.status == register_id;
                } else if constexpr (
                    std::is_same_v<Type, Jump>
                    || std::is_same_v<Type, Halt>
                    || std::is_same_v<Type, DebugPoint>
                    || std::is_same_v<Type, WaitSensitivity>
                    || std::is_same_v<Type, WaitForever>
                    || std::is_same_v<Type, WaitRegion>
                    || std::is_same_v<Type, WaitPla>) {
                    known = true;
                }
            },
            operation);
        return known && !used;
    };

    const auto width_effects_are_known = [&](const Operation& operation) {
        if (register_use_is_known(
                operation, std::numeric_limits<RegisterId>::max())) {
            return true;
        }
        bool known = false;
        visit_operation(
            [&](const auto& value) {
                using Type = std::decay_t<decltype(value)>;
                if constexpr (
                    std::is_same_v<Type, StochasticQueueOperation>
                    || std::is_same_v<Type, PlaEvaluate>
                    || std::is_same_v<Type, VhdlAssertApi>
                    || std::is_same_v<Type, RandomDistribution>
                    || std::is_same_v<Type, ScopeRandomize>
                    || std::is_same_v<Type, Call>
                    || std::is_same_v<Type, Return>
                    || std::is_same_v<Type, TraverseContainer>
                    || std::is_same_v<Type, FileOpen>
                    || std::is_same_v<Type, FileClose>
                    || std::is_same_v<Type, FileReadLine>
                    || std::is_same_v<Type, FileErrorStatus>
                    || std::is_same_v<Type, FileScan>
                    || std::is_same_v<Type, FileBinaryRead>
                    || std::is_same_v<Type, ClassMethodCall>
                    || std::is_same_v<Type, ClassStaticMethodCall>) {
                    known = true;
                }
            },
            operation);
        return known;
    };

    const auto exact_register_widths = [&](
        const Process& process,
        const std::vector<Operation>& operations) {
        struct WidthState {
            std::optional<std::uint32_t> width;
            bool invalid { };
        };
        struct CopyRule {
            RegisterId destination { };
            RegisterId source { };
        };
        std::vector<WidthState> states(process.register_count);
        std::vector<CopyRule> copy_rules;
        bool has_out_of_range_register_definition = false;
        bool has_unsupported_width_operation = false;
        const auto invalidate = [&](const RegisterId id) {
            if (id < states.size()) {
                states[id].invalid = true;
            } else {
                has_out_of_range_register_definition = true;
            }
        };
        const auto offer = [&](const RegisterId id,
                               const std::uint32_t width) {
            if (id >= states.size()) {
                has_out_of_range_register_definition = true;
                return;
            }
            auto& state = states[id];
            if (width == 0U) {
                state.invalid = true;
                return;
            }
            if (state.width && *state.width != width) {
                state.invalid = true;
            } else {
                state.width = width;
            }
        };
        const auto account_call_stack = [&](const CallStack& stack) {
            if (stack.capacity == 0U) {
                return;
            }
            offer(stack.pointer, 32U);
            const auto begin = static_cast<std::uint64_t>(stack.entries);
            const auto end = begin + stack.capacity;
            if (begin >= states.size() || end > states.size()) {
                has_out_of_range_register_definition = true;
                return;
            }
            for (auto entry = begin; entry < end; ++entry) {
                offer(static_cast<RegisterId>(entry), 32U);
            }
        };
        const auto invalidate_class_packed_actuals = [&](
            const auto& actuals, const auto& kinds) {
            for (std::size_t index = 0U;
                index < actuals.size();
                ++index) {
                if (kinds.empty() || index >= kinds.size()
                    || kinds[index] == 0U) {
                    invalidate(actuals[index]);
                }
            }
        };

        for (const auto& operation : operations) {
            if (!width_effects_are_known(operation)) {
                has_unsupported_width_operation = true;
            }
            visit_operation(
                [&](const auto& value) {
                    using Type = std::decay_t<decltype(value)>;
                    if constexpr (std::is_same_v<Type, LoadConstant>) {
                        if (value.value.width()
                            <= std::numeric_limits<std::uint32_t>::max()) {
                            offer(value.destination,
                                static_cast<std::uint32_t>(
                                    value.value.width()));
                        } else {
                            invalidate(value.destination);
                        }
                    } else if constexpr (
                        std::is_same_v<Type, ReadSignal>) {
                        if (value.signal.id() < design_.signal_info_.size()
                            && design_.signal_info_[value.signal.id()].width
                                <= std::numeric_limits<std::uint32_t>::max()) {
                            offer(value.destination,
                                static_cast<std::uint32_t>(
                                    design_.signal_info_[value.signal.id()].width));
                        } else {
                            invalidate(value.destination);
                        }
                    } else if constexpr (std::is_same_v<Type, Extract>) {
                        offer(value.destination, value.width);
                    } else if constexpr (
                        std::is_same_v<Type, CopyRegister>
                        || std::is_same_v<Type, ConvertToTwoState>
                        || std::is_same_v<Type, UnaryNot>) {
                        copy_rules.push_back(
                            { value.destination, value.source });
                    } else if constexpr (
                        std::is_same_v<Type, DynamicExtract>) {
                        offer(value.destination, 1U);
                    } else if constexpr (
                        std::is_same_v<Type, DynamicPartSelect>) {
                        offer(value.destination, value.width);
                    } else if constexpr (
                        std::is_same_v<Type, ReadSimulationTime>) {
                        offer(value.destination, 64U);
                    } else if constexpr (std::is_same_v<Type, SignalEvent>
                        || std::is_same_v<Type, SignalActive>
                        || std::is_same_v<Type, SignalDriving>
                        || std::is_same_v<Type, EventTriggered>) {
                        offer(value.destination, 1U);
                    } else if constexpr (
                        std::is_same_v<Type, EventArrayElement>) {
                        if (value.destination) {
                            offer(*value.destination, 1U);
                        }
                    } else if constexpr (
                        std::is_same_v<Type, SignalLastEvent>
                        || std::is_same_v<Type, SignalLastActive>) {
                        offer(value.destination, 64U);
                    } else if constexpr (
                        std::is_same_v<Type, SignalLastValue>
                        || std::is_same_v<Type, SignalDrivingValue>) {
                        if (value.signal.id() < design_.signal_info_.size()
                            && design_.signal_info_[value.signal.id()].width
                                <= std::numeric_limits<std::uint32_t>::max()) {
                            offer(value.destination,
                                static_cast<std::uint32_t>(
                                    design_.signal_info_[value.signal.id()].width));
                        } else {
                            invalidate(value.destination);
                        }
                    } else if constexpr (
                        std::is_same_v<Type, LogicalNot>
                        || std::is_same_v<Type, LogicalBinary>
                        || std::is_same_v<Type, Reduction>) {
                        offer(value.destination, 1U);
                    } else if constexpr (std::is_same_v<Type, Binary>) {
                        // Mirrors binary_value: comparisons produce one bit;
                        // bitwise and add/subtract results take the common
                        // operand width. Other arithmetic stays unknown.
                        switch (value.operation) {
                        case BinaryOperator::equal:
                        case BinaryOperator::case_equal:
                        case BinaryOperator::casez_equal:
                        case BinaryOperator::casex_equal:
                        case BinaryOperator::wildcard_equal:
                        case BinaryOperator::not_equal:
                        case BinaryOperator::less_unsigned:
                        case BinaryOperator::less_equal_unsigned:
                        case BinaryOperator::greater_unsigned:
                        case BinaryOperator::greater_equal_unsigned:
                        case BinaryOperator::less_signed:
                        case BinaryOperator::less_equal_signed:
                        case BinaryOperator::greater_signed:
                        case BinaryOperator::greater_equal_signed:
                        case BinaryOperator::vhdl_match_equal:
                            offer(value.destination, 1U);
                            break;
                        case BinaryOperator::bit_and:
                        case BinaryOperator::bit_or:
                        case BinaryOperator::bit_xor:
                        case BinaryOperator::add_unsigned:
                        case BinaryOperator::subtract_unsigned:
                        case BinaryOperator::add_signed:
                        case BinaryOperator::subtract_signed:
                            copy_rules.push_back(
                                { value.destination, value.lhs });
                            copy_rules.push_back(
                                { value.destination, value.rhs });
                            break;
                        default:
                            invalidate(value.destination);
                            break;
                        }
                    } else if constexpr (
                        std::is_same_v<Type, ConditionalSelect>) {
                        // conditional_value requires equal arm widths and
                        // returns that width.
                        copy_rules.push_back(
                            { value.destination, value.when_true });
                        copy_rules.push_back(
                            { value.destination, value.when_false });
                    } else if constexpr (std::is_same_v<Type, Shift>) {
                        // shift_value returns the shifted value's width.
                        copy_rules.push_back(
                            { value.destination, value.value });
                    } else if constexpr (
                        std::is_same_v<Type, CountOnes>
                        || std::is_same_v<Type, CountBits>) {
                        offer(value.destination, 32U);
                    } else if constexpr (
                        std::is_same_v<Type, Concatenate>) {
                        offer(value.destination, value.width);
                    } else if constexpr (std::is_same_v<Type, WaitOrder>) {
                        offer(value.result, 1U);
                    } else if constexpr (std::is_same_v<Type, WaitOn>) {
                        if (value.timeout_result) {
                            offer(*value.timeout_result, 1U);
                        }
                    } else if constexpr (
                        std::is_same_v<Type, StochasticQueueOperation>) {
                        offer(value.status, 32U);
                        if (value.kind != StochasticQueueKind::initialize) {
                            // A missing queue writes every present optional
                            // output before dispatching the kind-specific
                            // path. For add, job/information are read on
                            // success but become 32-bit defs on a miss.
                            if (value.job_id) {
                                offer(*value.job_id, 32U);
                            }
                            if (value.information_id) {
                                offer(*value.information_id, 32U);
                            }
                            if (value.statistic_value) {
                                offer(*value.statistic_value, 32U);
                            }
                            if (value.result) {
                                offer(*value.result, 32U);
                            }
                        }
                    } else if constexpr (std::is_same_v<Type, PlaEvaluate>) {
                        offer(value.output, value.output_width);
                    } else if constexpr (
                        std::is_same_v<Type, VhdlAssertApi>) {
                        if (value.destination) {
                            if (value.kind == VhdlAssertApiKind::get_count) {
                                offer(*value.destination, 64U);
                            } else if (
                                value.kind
                                == VhdlAssertApiKind::get_read_severity) {
                                offer(*value.destination, 2U);
                            } else if (
                                value.kind == VhdlAssertApiKind::is_failed
                                || value.kind
                                    == VhdlAssertApiKind::get_enable) {
                                offer(*value.destination, 1U);
                            } else {
                                invalidate(*value.destination);
                            }
                        }
                        if (value.valid) {
                            if (value.kind == VhdlAssertApiKind::set_format) {
                                offer(*value.valid, 1U);
                            } else {
                                invalidate(*value.valid);
                            }
                        }
                    } else if constexpr (
                        std::is_same_v<Type, RandomDistribution>) {
                        offer(value.destination, 32U);
                        offer(value.seed, 32U);
                    } else if constexpr (
                        std::is_same_v<Type, ScopeRandomize>) {
                        offer(value.destination, 32U);
                        for (const auto& target : value.targets) {
                            offer(target.target, target.width);
                        }
                    } else if constexpr (
                        std::is_same_v<Type, Call>
                        || std::is_same_v<Type, Return>) {
                        account_call_stack(value.stack);
                    } else if constexpr (
                        std::is_same_v<Type, TraverseContainer>) {
                        offer(value.destination, 32U);
                        if (!value.string_index) {
                            invalidate(value.index);
                        }
                    } else if constexpr (std::is_same_v<Type, FileOpen>) {
                        offer(value.destination, 32U);
                        if (value.status) {
                            offer(*value.status, 2U);
                        }
                    } else if constexpr (std::is_same_v<Type, FileClose>) {
                        if (value.clear_handle) {
                            offer(value.handle, 32U);
                        }
                    } else if constexpr (
                        std::is_same_v<Type, FileReadLine>) {
                        offer(value.destination, 32U);
                        if (value.target_kind
                            == FileTextTargetKind::packed_register) {
                            offer(value.target, value.target_width);
                        }
                    } else if constexpr (
                        std::is_same_v<Type, FileErrorStatus>) {
                        offer(value.destination, 32U);
                        if (value.target_kind
                            == FileTextTargetKind::packed_register) {
                            offer(value.target, value.target_width);
                        }
                    } else if constexpr (std::is_same_v<Type, FileScan>) {
                        offer(value.destination, 32U);
                        if (value.success) {
                            offer(*value.success, 1U);
                        }
                        for (const auto& conversion : value.conversions) {
                            if (conversion.target.kind
                                == InputScanTargetKind::packed_register) {
                                offer(
                                    conversion.target.id,
                                    conversion.target.width);
                            }
                        }
                    } else if constexpr (
                        std::is_same_v<Type, FileBinaryRead>) {
                        offer(value.destination, 32U);
                        if (value.target_kind
                            == FileBinaryTargetKind::packed_register) {
                            offer(value.target, value.width);
                        }
                    } else if constexpr (
                        std::is_same_v<Type, ClassMethodCall>) {
                        invalidate(value.destination);
                        invalidate_class_packed_actuals(
                            value.actuals, value.actual_kinds);
                    } else if constexpr (
                        std::is_same_v<Type, ClassStaticMethodCall>) {
                        invalidate(value.destination);
                        invalidate_class_packed_actuals(
                            value.actuals, value.actual_kinds);
                    } else {
                        if constexpr (requires { value.destination; }) {
                            using Destination
                                = std::remove_cvref_t<
                                    decltype(value.destination)>;
                            if constexpr (std::is_same_v<
                                              Destination, RegisterId>) {
                                invalidate(value.destination);
                            } else if constexpr (std::is_same_v<
                                                     Destination,
                                                     std::optional<RegisterId>>) {
                                if (value.destination) {
                                    invalidate(*value.destination);
                                }
                            }
                        }
                        if constexpr (requires { value.result; }) {
                            using Result
                                = std::remove_cvref_t<decltype(value.result)>;
                            if constexpr (std::is_same_v<
                                              Result, RegisterId>) {
                                invalidate(value.result);
                            } else if constexpr (std::is_same_v<
                                                     Result,
                                                     std::optional<RegisterId>>) {
                                if (value.result) {
                                    invalidate(*value.result);
                                }
                            }
                        }
                        if constexpr (requires { value.timeout_result; }) {
                            if (value.timeout_result) {
                                invalidate(*value.timeout_result);
                            }
                        }
                    }
                },
                operation);
        }

        for (std::size_t pass = 0U; pass < states.size(); ++pass) {
            bool changed = false;
            for (const auto& rule : copy_rules) {
                if (rule.destination >= states.size()) {
                    has_out_of_range_register_definition = true;
                    continue;
                }
                auto& destination = states[rule.destination];
                if (rule.source >= states.size()) {
                    if (!destination.invalid) {
                        destination.invalid = true;
                        changed = true;
                    }
                    continue;
                }
                const auto& source = states[rule.source];
                if (source.invalid) {
                    if (!destination.invalid) {
                        destination.invalid = true;
                        changed = true;
                    }
                    continue;
                }
                if (!source.width) {
                    continue;
                }
                if (!destination.width) {
                    if (destination.invalid) {
                        continue;
                    }
                    destination.width = source.width;
                    changed = true;
                } else if (*destination.width != *source.width
                    && !destination.invalid) {
                    destination.invalid = true;
                    changed = true;
                }
            }
            if (!changed) {
                break;
            }
        }
        for (std::size_t pass = 0U; pass < states.size(); ++pass) {
            bool changed = false;
            for (const auto& rule : copy_rules) {
                if (rule.destination >= states.size()) {
                    has_out_of_range_register_definition = true;
                    continue;
                }
                const bool source_invalid
                    = rule.source >= states.size()
                    || states[rule.source].invalid
                    || !states[rule.source].width;
                auto& destination = states[rule.destination];
                if (source_invalid && !destination.invalid) {
                    destination.invalid = true;
                    changed = true;
                }
            }
            if (!changed) {
                break;
            }
        }
        std::vector<std::optional<std::uint32_t>> result(states.size());
        if (has_unsupported_width_operation) {
            return result;
        }
        for (std::size_t index = 0U; index < states.size(); ++index) {
            if (!has_out_of_range_register_definition
                && !states[index].invalid) {
                result[index] = states[index].width;
            }
        }
        return result;
    };

    std::vector<bool> family_has_leaf_write;
    if (lowering_census_enabled_) {
        family_has_leaf_write.resize(families.size(), false);
    }

    // The operations that name a signal or write a container element.
    SharedBodyOperationScan candidate_operations { [](const Operation& shared) {
        return visit_operation([](const auto& value) {
            using Type = std::decay_t<decltype(value)>;
            if constexpr (requires { value.signal; }) {
                if constexpr (::fsim::runtime::simir::is_signal_field_v<std::remove_cvref_t<decltype(value.signal)>>) {
                    return true;
                }
            }
            return std::is_same_v<Type, WriteContainerObjectElement>;
        }, shared);
    } };
    // Which processes name a family: scanned on the --jobs threads (the
    // rewrites below change only the rewritten process's own record).
    const auto process_count = design_.process_count();
    std::vector<std::uint8_t> candidate_process(process_count, 0U);
    std::vector worker_candidate_operations(
        support::parallel_workers(process_count), candidate_operations);
    support::parallel_for(process_count,
        [&](const std::size_t worker, const std::size_t process_index) {
        const auto process_view = design_.process_view(process_index);
        const auto& process_operations = process_view.operations();
        bool has_candidate_operation = false;
        worker_candidate_operations[worker].visit_stored(process_operations,
            [&](std::size_t, const Operation& operation) {
            if (has_candidate_operation) {
                return;
            }
            visit_operation(
                [&](const auto& value) {
                    using Type = std::decay_t<decltype(value)>;
                    if constexpr (requires { value.signal; }) {
                        using Signal = std::remove_cvref_t<
                            decltype(value.signal)>;
                        if constexpr (::fsim::runtime::simir::is_signal_field_v<Signal>) {
                            const auto signal = process_operations.signal(
                                ::fsim::runtime::simir::signal_field_id(value.signal));
                            has_candidate_operation
                                = has_candidate_operation
                                || family_by_proxy.contains(signal);
                        }
                    }
                    if constexpr (std::is_same_v<
                                      Type,
                                      WriteContainerObjectElement>) {
                        has_candidate_operation
                            = has_candidate_operation
                            || family_by_object.contains(value.object);
                    }
                },
                operation);
        });
        if (!has_candidate_operation) {
            has_candidate_operation = std::ranges::any_of(
                process_view.static_sensitivity(),
                [&](const Sensitivity& sensitivity) {
                    return family_by_proxy.contains(sensitivity.signal)
                        && sensitivity.width != 0U;
                });
        }
        candidate_process[process_index] = has_candidate_operation ? 1U : 0U;
    });
    for (std::size_t process_index = 0U; process_index < process_count;
         ++process_index) {
        if (candidate_process[process_index] == 0U) {
            continue;
        }
        const auto process_view = design_.process_view(process_index);

        auto process = process_view.materialize();

        // Keep each sensitivity slot in place: static-trigger region masks
        // address this vector by index. Whole-array and cross-element ranges
        // remain on the proxy; an exact interval wholly inside one element
        // can follow that element's physical signal.
        for (auto& sensitivity : process.static_sensitivity) {
            const auto mapped = map_leaf_interval(
                sensitivity.signal, sensitivity.offset, sensitivity.width);
            if (mapped) {
                sensitivity.signal = mapped->first;
                sensitivity.offset = mapped->second;
                record_lowering_census(
                    census.leaf_sensitivity_rewrites);
            }
        }

        std::vector<Operation> operations;
        operations.reserve(process.operations.size());
        for (std::size_t index = 0U;
            index < process.operations.size();
            ++index) {
            operations.push_back(process.operations.expanded(index));
        }
        const auto register_widths
            = exact_register_widths(process, operations);
        const auto register_value_kinds
            = runtime::simir::process_layout_detail::ProcessLayoutAccess::view(
                process.register_value_kinds);
        const auto register_is_logic4 = [&](const RegisterId id) {
            return id < register_value_kinds.size()
                && register_value_kinds[id] == ValueKind::logic4;
        };
        std::vector<bool> operation_changed(operations.size(), false);
        bool may_write_from_observed_or_postponed = process.observed
            || process.postponed || process.final;

        // A constant immediately before an element write is sufficient only
        // when every control-flow entry to that write passes through it.
        // SimIR calls, fork entries, and block exits can otherwise jump over
        // the apparent definition while preserving the operation positions.
        std::vector<bool> has_direct_entry(operations.size(), false);
        const auto mark_direct_entry = [&](const std::size_t target) {
            if (target < has_direct_entry.size()) {
                has_direct_entry[target] = true;
            }
        };
        for (const auto& operation : operations) {
            visit_operation(
                [&](const auto& value) {
                    using Type = std::decay_t<decltype(value)>;
                    if constexpr (std::is_same_v<Type, Jump>) {
                        mark_direct_entry(value.target);
                    } else if constexpr (std::is_same_v<Type, Call>) {
                        mark_direct_entry(value.target);
                        mark_direct_entry(value.return_target);
                    } else if constexpr (std::is_same_v<Type, Branch>) {
                        mark_direct_entry(value.when_true);
                        mark_direct_entry(value.when_false);
                    } else if constexpr (std::is_same_v<Type, Fork>) {
                        for (const auto branch : value.branches) {
                            mark_direct_entry(branch);
                        }
                    } else if constexpr (
                        std::is_same_v<Type, DisableBlock>) {
                        mark_direct_entry(value.end);
                    } else if constexpr (
                        std::is_same_v<Type, WaitRegion>) {
                        may_write_from_observed_or_postponed
                            = may_write_from_observed_or_postponed
                            || value.phase == runtime::SchedulerPhase::observed
                            || value.phase == runtime::SchedulerPhase::postponed;
                    }
                },
                operation);
        }

        for (std::size_t index = 0U;
            index < operations.size();
            ++index) {
            auto* read = operation_get_if<ReadSignal>(&operations[index]);
            if (read == nullptr
                || !family_by_proxy.contains(read->signal.id())) {
                continue;
            }
            record_lowering_census(census.proxy_read_operations);

            if (index + 1U >= operations.size()) {
                record_lowering_census(
                    census.read_no_extract_fallbacks);
                continue;
            }
            auto* extract
                = operation_get_if<Extract>(&operations[index + 1U]);
            if (extract == nullptr || extract->source != read->destination) {
                record_lowering_census(
                    census.read_no_extract_fallbacks);
                continue;
            }
            if (read->kind != SignalReadKind::current
                || read->clock || read->gate
                || extract->destination == read->destination) {
                record_lowering_census(
                    census.read_context_or_use_fallbacks);
                continue;
            }
            if (read->signal.id() >= design_.signal_info_.size()
                || read->destination >= register_widths.size()
                || !register_is_logic4(read->destination)
                || !register_widths[read->destination]
                || *register_widths[read->destination]
                    != design_.signal_info_[read->signal.id()].width) {
                record_lowering_census(census.read_width_fallbacks);
                continue;
            }
            if (has_direct_entry[index + 1U]
                || std::ranges::any_of(
                    process.debug_locals,
                    [&](const DebugLocal& local) {
                        return local.register_id == read->destination;
                    })) {
                record_lowering_census(
                    census.read_context_or_use_fallbacks);
                continue;
            }

            bool has_only_known_uses = true;
            for (std::size_t other = 0U;
                other < operations.size();
                ++other) {
                if (other == index || other == index + 1U) {
                    continue;
                }
                if (!register_use_is_known(
                        operations[other], read->destination)) {
                    has_only_known_uses = false;
                    break;
                }
            }
            if (!has_only_known_uses) {
                record_lowering_census(
                    census.read_context_or_use_fallbacks);
                continue;
            }

            if (const auto mapped = map_leaf_interval(
                    read->signal.id(), extract->offset, extract->width)) {
                read->signal = SignalRef::direct(mapped->first);
                extract->offset = mapped->second;
                operation_changed[index] = true;
                operation_changed[index + 1U] = true;
                record_lowering_census(census.leaf_read_rewrites);
            } else {
                record_lowering_census(census.read_range_fallbacks);
            }
        }

        auto remapped_regions = process.driver_regions;
        bool region_changed = false;
        for (std::size_t index = 0U;
            index < operations.size();
            ++index) {
            auto* write
                = operation_get_if<WriteContainerObjectElement>(
                    &operations[index]);
            if (write == nullptr) {
                continue;
            }
            const auto family_position
                = family_by_object.find(write->object);
            if (family_position == family_by_object.end()) {
                continue;
            }
            record_lowering_census(
                census.proxy_element_write_operations);
            // Retain checked container execution for multidimensional
            // element writes. Their linear indices may be computed from
            // several registers even when the source indices are constants.
            if (write->linear_index || write->dynamic_part
                || families[family_position->second].dimension_count != 1U) {
                record_lowering_census(
                    census.element_write_dynamic_fallbacks);
                continue;
            }
            if (write->transaction_signal) {
                record_lowering_census(
                    census.element_write_transaction_fallbacks);
                continue;
            }
            const auto* index_literal = index == 0U
                ? nullptr
                : operation_get_if<LoadConstant>(
                    &operations[index - 1U]);
            if (index_literal == nullptr
                || index_literal->destination != write->index) {
                record_lowering_census(
                    census.element_write_index_fallbacks);
                continue;
            }
            if (has_direct_entry[index]
                || (!write->nonblocking
                    && may_write_from_observed_or_postponed)) {
                record_lowering_census(
                    census.element_write_context_fallbacks);
                continue;
            }
            if (write->source >= register_widths.size()
                || !register_is_logic4(write->source)
                || !register_widths[write->source]) {
                record_lowering_census(
                    census.element_write_width_fallbacks);
                continue;
            }
            const auto& family = families[family_position->second];
            if (*register_widths[write->source] != family.element_width) {
                record_lowering_census(
                    census.element_write_width_fallbacks);
                continue;
            }

            std::optional<std::int64_t> logical_index;
            if (write->signed_index) {
                if (const auto value
                    = index_literal->value.known_signed_value()) {
                    logical_index = *value;
                }
            } else {
                if (const auto value
                    = index_literal->value.known_unsigned_value();
                    value
                    && *value
                        <= static_cast<std::uint64_t>(
                            std::numeric_limits<std::int32_t>::max())) {
                    logical_index = static_cast<std::int64_t>(*value);
                }
            }
            if (!logical_index) {
                record_lowering_census(
                    census.element_write_index_fallbacks);
                continue;
            }
            const auto low = std::min(
                static_cast<std::int64_t>(family.declared_left),
                static_cast<std::int64_t>(family.declared_right));
            const auto high = std::max(
                static_cast<std::int64_t>(family.declared_left),
                static_cast<std::int64_t>(family.declared_right));
            if (*logical_index < low || *logical_index > high) {
                record_lowering_census(
                    census.element_write_index_fallbacks);
                continue;
            }
            const auto ordinal = family.declared_left
                    >= family.declared_right
                ? static_cast<std::int64_t>(family.declared_left)
                    - *logical_index
                : *logical_index
                    - static_cast<std::int64_t>(family.declared_left);
            if (ordinal < 0
                || static_cast<std::uint64_t>(ordinal)
                    >= family.element_count) {
                record_lowering_census(
                    census.element_write_index_fallbacks);
                continue;
            }
            const auto leaf = family.leaves[
                static_cast<std::size_t>(ordinal)];
            if (write->nonblocking) {
                const auto domain
                    = process.scheduling_domain
                        == ProcessSchedulingDomain::systemverilog
                    ? SignalUpdateDomain::systemverilog_nba
                    : SignalUpdateDomain::generic;
                operations[index] = WriteUpdate {
                    SignalRef::direct(leaf), write->source, domain
                };
            } else {
                operations[index] = WriteBlocking {
                    SignalRef::direct(leaf), write->source
                };
            }
            operation_changed[index] = true;
            record_lowering_census(
                census.leaf_element_write_rewrites);
            if (lowering_census_enabled_) {
                family_has_leaf_write[family_position->second] = true;
            }
            if (std::ranges::none_of(
                    remapped_regions,
                    [&](const Process::DriverRegion& region) {
                        return region.signal == leaf
                            && region.offset == 0U
                            && region.width == 0U
                            && region.whole;
                    })) {
                remapped_regions.push_back(Process::DriverRegion {
                    leaf, 0U, 0U, true
                });
                region_changed = true;
            }
        }

        std::size_t region_cursor { };
        const auto consume_region = [&](const SignalId signal,
                                        const std::uint32_t offset)
            -> std::optional<std::size_t> {
            while (region_cursor < remapped_regions.size()) {
                const auto& region = remapped_regions[region_cursor];
                if (!region.whole
                    && region.signal == signal
                    && region.offset == offset) {
                    return region_cursor++;
                }
                ++region_cursor;
            }
            return std::nullopt;
        };
        for (std::size_t index = 0U;
            index < operations.size();
            ++index) {
            auto remap_static_slice = [&](auto& value,
                                          const bool eligible) {
                const auto family_position
                    = family_by_proxy.find(value.signal.id());
                const auto region_index
                    = consume_region(value.signal.id(), value.offset);
                if (!eligible
                    || family_position == family_by_proxy.end()) {
                    return;
                }
                record_lowering_census(
                    census.proxy_slice_write_operations);
                if (!region_index) {
                    record_lowering_census(
                        census.slice_write_region_fallbacks);
                    return;
                }
                const auto& region = remapped_regions[*region_index];
                if (region.width == 0U
                    || value.source >= register_widths.size()
                    || !register_widths[value.source]
                    || *register_widths[value.source] != region.width) {
                    record_lowering_census(
                        census.slice_write_width_fallbacks);
                    return;
                }
                const auto mapped = map_leaf_interval(
                    value.signal.id(), value.offset, region.width);
                if (!mapped) {
                    record_lowering_census(
                        census.slice_write_range_fallbacks);
                    return;
                }
                value.signal = SignalRef::direct(mapped->first);
                value.offset = mapped->second;
                remapped_regions[*region_index].signal = mapped->first;
                remapped_regions[*region_index].offset = mapped->second;
                operation_changed[index] = true;
                region_changed = true;
                record_lowering_census(
                    census.leaf_slice_write_rewrites);
                if (lowering_census_enabled_) {
                    family_has_leaf_write[family_position->second] = true;
                }
            };

            visit_operation(
                [&](auto& value) {
                    using Type = std::decay_t<decltype(value)>;
                    if constexpr (std::is_same_v<Type, WriteBlockingSlice>
                        || std::is_same_v<Type, WriteUpdateSlice>
                        || std::is_same_v<Type, WriteAfterSlice>
                        || std::is_same_v<Type, WriteInertialSlice>) {
                        remap_static_slice(value, true);
                    } else if constexpr (
                        std::is_same_v<Type, WriteProjectedSlice>) {
                        remap_static_slice(value, false);
                    } else if constexpr (std::is_same_v<
                                             Type,
                                             WriteProjectedWaveformSlice>) {
                        // Projected VHDL writes keep their aggregate route,
                        // but consume the corresponding region so later
                        // ordinary slices still match the right owner.
                        (void)consume_region(value.signal.id(), value.offset);
                    }
                },
                operations[index]);
        }

        for (std::size_t index = 0U;
            index < operation_changed.size();
            ++index) {
            if (operation_changed[index]) {
                process.operations.replace(
                    index, std::move(operations[index]));
            }
        }
        if (region_changed) {
            process.driver_regions = std::move(remapped_regions);
        }
        design_.replace_process_record(process_index, std::move(process));
    }
    if (lowering_census_enabled_) {
        for (const bool has_leaf_write : family_has_leaf_write) {
            if (has_leaf_write) {
                ++census.physical_families_with_leaf_writes;
            } else {
                ++census.physical_alias_only_families;
            }
        }
    }
    return census;
}
void HierarchyBuilder::finish()
{
    if (lowering_census_enabled_) {
        std::cerr << "fsim-profile: concurrent-process-template"
                  << " occurrences="
                  << vhdl_concurrent_template_occurrences_
                  << " misses=" << concurrent_template_misses_
                  << " hits=" << concurrent_template_hits_
                  << " iteration_hits="
                  << concurrent_template_iteration_hits_
                  << " rejected=" << concurrent_template_rejections_
                  << " lowerer_calls="
                  << vhdl_concurrent_template_occurrences_
                      - concurrent_template_hits_
                  << " lowered_cpu_ns="
                  << concurrent_template_lower_cpu_ns_
                  << '\n';
        static constexpr std::array<std::string_view,
            static_cast<std::size_t>(TemplateCensusReason::count)>
            reason_names {
                "lookup_no_entry", "lookup_none",
                "lookup_invocation_identity", "lookup_exact_overlay",
                "lookup_scalar_actuals", "lookup_key_other", "lookup_formals",
                "lookup_replay", "lookup_advance_invocation",
                "store_not_lowered", "store_diagnostics",
                "store_generated_processes", "store_instance_path",
                "store_string_registers", "store_startup_container_objects",
                "store_trigger_regions", "store_invocation_identity",
                "store_process_shape", "store_formals",
                "store_formals_operation",
                "store_instance_subprogram_invocation",
            };
        for (std::size_t kind = 0U; kind < 2U; ++kind) {
            for (std::size_t reason = 0U; reason < reason_names.size();
                 ++reason) {
                const auto count = template_reason_counts_[kind][reason];
                if (count != 0U) {
                    std::cerr << "fsim-profile: vhdl-template-reason "
                              << (kind != 0U ? "process:" : "concurrent:")
                              << reason_names[reason] << ' ' << count
                              << '\n';
                }
            }
        }
        static constexpr std::array<std::string_view,
            static_cast<std::size_t>(OverlayDifference::count)>
            difference_names {
                "unit", "scope", "language", "hierarchy_identities",
                "residual_expressions", "dependent_generates", "actual_count",
                "actual_declaration", "actual_identity", "actual_binding",
                "actual_expression", "actual_source", "actual_value",
                "actual_type", "actual_other", "none",
            };
        for (std::size_t kind = 0U; kind < 2U; ++kind) {
            for (std::size_t field = 0U; field < difference_names.size();
                 ++field) {
                const auto count = template_overlay_differences_[kind][field];
                if (count != 0U) {
                    std::cerr << "fsim-profile: vhdl-template-overlay-diff "
                              << (kind != 0U ? "process:" : "concurrent:")
                              << difference_names[field] << ' ' << count
                              << '\n';
                }
            }
        }
        for (const auto& [key, entry] : template_refused_operations_) {
            std::cerr << "fsim-profile: vhdl-template-refused-operation "
                      << (std::get<0>(key) ? "process:" : "concurrent:")
                      << entry.first << ' ' << entry.second << '\n';
        }
        std::cerr << "fsim-profile: vhdl-process-template"
                  << " occurrences=" << vhdl_process_template_occurrences_
                  << " lowerer_calls=" << vhdl_process_lower_requests_
                  << " hits=" << vhdl_process_template_hits_
                  << " misses=" << vhdl_process_template_misses_
                  << " rejected=" << vhdl_process_template_rejections_
                  << " lowered_cpu_ns=" << vhdl_process_template_lower_cpu_ns_
                  << '\n';
        std::cerr << "fsim-profile: vhdl-class-template"
                  << " lowerings=" << vhdl_class_lowerings_
                  << " replays=" << vhdl_class_replays_
                  << " refusals=" << vhdl_class_refusals_
                  << " unverified=" << vhdl_class_unverified_ << '\n';
        // (Not a template census line: verify mode alone counts here.)
        std::cerr << "fsim-profile: vhdl-replay-oracle"
                  << " verified=" << vhdl_replay_verified_
                  << " unverified=" << vhdl_replay_unverified_ << '\n';
        std::cerr << "fsim-profile: systemverilog-concurrent-process-template"
                  << " occurrences="
                  << systemverilog_concurrent_occurrences_
                  << " top_occurrences="
                  << systemverilog_concurrent_occurrences_
                      - systemverilog_generated_concurrent_occurrences_
                  << " generated_occurrences="
                  << systemverilog_generated_concurrent_occurrences_
                  << " misses="
                  << systemverilog_concurrent_template_misses_
                  << " hits=" << systemverilog_concurrent_template_hits_
                  << " rejected="
                  << systemverilog_concurrent_template_rejections_
                  << " lowered="
                  << systemverilog_concurrent_templates_lowered_
                  << " replayed="
                  << systemverilog_concurrent_templates_replayed_
                  << " top_replayed="
                  << systemverilog_concurrent_templates_replayed_
                      - systemverilog_generated_concurrent_replays_
                  << " generated_replayed="
                  << systemverilog_generated_concurrent_replays_
                  << " lowerer_calls="
                  << systemverilog_concurrent_occurrences_
                      - systemverilog_concurrent_templates_replayed_
                  << " top_lowerer_calls="
                  << systemverilog_concurrent_occurrences_
                      - systemverilog_generated_concurrent_occurrences_
                      - (systemverilog_concurrent_templates_replayed_
                          - systemverilog_generated_concurrent_replays_)
                  << " generated_lowerer_calls="
                  << systemverilog_generated_concurrent_occurrences_
                      - systemverilog_generated_concurrent_replays_
                  << '\n';
        std::cerr << "fsim-profile: systemverilog-generated-process-template"
                  << " occurrences="
                  << systemverilog_generated_process_occurrences_
                  << " lowerer_calls="
                  << systemverilog_generated_process_lower_requests_
                  << " cached_programs="
                  << systemverilog_generated_process_templates_lowered_
                  << " replays="
                  << systemverilog_generated_process_template_replays_
                  << " rejected="
                  << systemverilog_generated_process_template_rejections_
                  << '\n';
        std::cerr << "fsim-profile: systemverilog-ordinary-process-template"
                  << " occurrences="
                  << systemverilog_ordinary_process_template_occurrences_
                  << " lowerer_calls="
                  << systemverilog_ordinary_process_template_lower_requests_
                  << " cached_programs="
                  << systemverilog_ordinary_process_templates_lowered_
                  << " replays="
                  << systemverilog_ordinary_process_template_replays_
                  << " rejected="
                  << systemverilog_ordinary_process_template_rejections_
                  << '\n';
        std::cerr << "fsim-profile: hir-process-lowering-census"
                  << " uncached_vhdl_process_occurrences="
                  << vhdl_process_lower_requests_
                  << " uncached_vhdl_generated_process_occurrences="
                  << vhdl_generated_process_lower_requests_
                  << " vhdl_lowerer_generated_processes="
                  << vhdl_lowerer_generated_processes_
                  << " uncached_systemverilog_process_occurrences="
                  << systemverilog_process_lower_requests_
                  << " uncached_systemverilog_generated_process_occurrences="
                  << systemverilog_generated_process_lower_requests_
                  << " systemverilog_clocking_process_occurrences="
                  << systemverilog_clocking_process_occurrences_
                  << " systemverilog_lowerer_generated_processes="
                  << systemverilog_lowerer_generated_processes_
                  << " uncached_vhdl_port_input_actual_occurrences="
                  << vhdl_port_input_actual_occurrences_
                  << " uncached_vhdl_port_output_actual_occurrences="
                  << vhdl_port_output_actual_occurrences_
                  << " uncached_vhdl_generated_concurrent_occurrences="
                  << vhdl_generated_concurrent_occurrences_
                  << '\n';
    }
    std::optional<support::ScopedPhaseProfile> element_net_phase;
    element_net_phase.emplace("elaboration_element_nets");
    const auto element_net_census
        = rewrite_eligible_element_net_families();
    element_net_phase.reset();
    if (lowering_census_enabled_) {
        std::cerr << "fsim-profile: element-net-family-census"
                  << " shape_families="
                  << element_net_census.shape_qualified_families
                  << " shape_leaves="
                  << element_net_census.shape_qualified_leaves
                  << " invalid_initial_cache_shape_fallback_families="
                  << element_net_census
                         .invalid_initial_cache_shape_fallback_families
                  << " resolver_fallback_families="
                  << element_net_census.resolver_fallback_families
                  << " ordinal_range_fallback_families="
                  << element_net_census.ordinal_range_fallback_families
                  << " name_collision_fallback_families="
                  << element_net_census.name_collision_fallback_families
                  << " candidates="
                  << element_net_census.candidate_families
                  << " candidate_leaves="
                  << element_net_census.candidate_leaves
                  << " terminal_fallback_families="
                  << element_net_census.terminal_fallback_families
                  << " terminal_fallback_leaves="
                  << element_net_census.terminal_fallback_leaves
                  << " projected_write_operations="
                  << element_net_census.projected_write_operations
                  << " projected_fallback_families="
                  << element_net_census.projected_fallback_families
                  << " projected_fallback_leaves="
                  << element_net_census.projected_fallback_leaves
                  << " eligible_families="
                  << element_net_census.eligible_families
                  << " eligible_leaves="
                  << element_net_census.eligible_leaves
                  << " capacity_fallback_families="
                  << element_net_census.capacity_fallback_families
                  << " capacity_fallback_leaves="
                  << element_net_census.capacity_fallback_leaves
                  << " physical_families="
                  << element_net_census.physical_families
                  << " physical_leaves="
                  << element_net_census.physical_leaves
                  << " families_with_leaf_writes="
                  << element_net_census.physical_families_with_leaf_writes
                  << " alias_only_families="
                  << element_net_census.physical_alias_only_families
                  << '\n';
        std::cerr << "fsim-profile: element-net-read-census"
                  << " proxy_reads="
                  << element_net_census.proxy_read_operations
                  << " leaf_read_rewrites="
                  << element_net_census.leaf_read_rewrites
                  << " no_extract_fallbacks="
                  << element_net_census.read_no_extract_fallbacks
                  << " width_fallbacks="
                  << element_net_census.read_width_fallbacks
                  << " context_or_use_fallbacks="
                  << element_net_census.read_context_or_use_fallbacks
                  << " range_fallbacks="
                  << element_net_census.read_range_fallbacks
                  << " proxy_sensitivities="
                  << element_net_census.proxy_sensitivity_entries
                  << " sensitivity_rewrites="
                  << element_net_census.leaf_sensitivity_rewrites
                  << " sensitivity_range_fallbacks="
                  << element_net_census.sensitivity_range_fallbacks
                  << '\n';
        std::cerr << "fsim-profile: element-net-write-census"
                  << " proxy_element_writes="
                  << element_net_census.proxy_element_write_operations
                  << " leaf_element_write_rewrites="
                  << element_net_census.leaf_element_write_rewrites
                  << " dynamic_fallbacks="
                  << element_net_census.element_write_dynamic_fallbacks
                  << " transaction_fallbacks="
                  << element_net_census.element_write_transaction_fallbacks
                  << " index_fallbacks="
                  << element_net_census.element_write_index_fallbacks
                  << " width_fallbacks="
                  << element_net_census.element_write_width_fallbacks
                  << " context_fallbacks="
                  << element_net_census.element_write_context_fallbacks
                  << " proxy_slice_writes="
                  << element_net_census.proxy_slice_write_operations
                  << " leaf_slice_write_rewrites="
                  << element_net_census.leaf_slice_write_rewrites
                  << " slice_region_fallbacks="
                  << element_net_census.slice_write_region_fallbacks
                  << " slice_width_fallbacks="
                  << element_net_census.slice_write_width_fallbacks
                  << " slice_range_fallbacks="
                  << element_net_census.slice_write_range_fallbacks
                  << '\n';
    }
    if (!materialize_compiled_systemverilog_package_initializers()) {
        return;
    }
    std::optional<support::ScopedPhaseProfile> closing_phase;
    closing_phase.emplace("elaboration_routes_drivers");
    {
        const support::ScopedPhaseProfile routes_phase {
            "elaboration_output_routes" };
        compose_vhdl_output_routes();
    }
    schedule_program_assertion_nets();
    {
        const support::ScopedPhaseProfile drivers_phase {
            "elaboration_validate_drivers" };
        validate_process_drivers();
    }
    {
        const support::ScopedPhaseProfile constant_phase {
            "elaboration_constant_nets" };
        initialize_constant_driven_nets();
    }
    closing_phase.reset();
    // A multi-bit VHDL scalar's projected transactions are marked as one
    // value (IEEE 1076-2008 10.5.2.2).
    for (std::size_t index = 0U; index < design_.signal_info_.size()
         && index < design_.signals_.size(); ++index) {
        const auto& info = design_.signal_info_[index];
        const bool vhdl_scalar = info.vhdl_array == nullptr
            && info.packed_members.empty() && info.width > 1U
            && info.width <= std::numeric_limits<std::uint32_t>::max()
            && (info.vhdl_physical != nullptr || info.integer_range
                || !info.enumeration_literals.empty()
                // A net, of a built-in or user-defined net type, keeps the type's
                // name in systemverilog_net_type; empty means a variable.
                || (info.source_domain == frontend::ValueDomain::Integer
                    && info.systemverilog_net_type.empty()
                    && info.systemverilog_scalar
                        == frontend::SystemVerilogScalarKind::None));
        if (vhdl_scalar) {
            design_.signals_[index].vhdl_scalar_width
                = static_cast<std::uint32_t>(info.width);
        }
    }
    // Each static process and static initializer is seeded with the next
    // value of its design element's initialization random number generator
    // (IEEE 1800-2023 18.14.1): its rank among the element's procedures,
    // continuous assignments (Annex P) and static initializers in
    // declaration order, so adding one after the others leaves theirs. A
    // process no source declares ranks after the declared ones.
    {
        const auto count = design_.process_count();
        std::vector<std::uint64_t> ordinals(
            count, runtime::simir::unranked_random_ordinal);
        std::vector<std::uint8_t> ranked(count, 0U);
        struct Rank {
            std::uint64_t order { };
            ProcessId process { };
        };
        const auto assign = [&](std::vector<Rank>& ranks) {
            std::ranges::sort(ranks, [](const Rank& left, const Rank& right) {
                return left.order != right.order ? left.order < right.order
                                                 : left.process < right.process;
            });
            for (std::size_t rank = 0U; rank < ranks.size(); ++rank) {
                ordinals[ranks[rank].process] = rank;
            }
        };
        constexpr auto undeclared = std::numeric_limits<std::uint64_t>::max();
        std::unordered_map<ProcessId, std::uint64_t> orders;
        for (const auto& specialization : design_.specializations_) {
            orders.clear();
            for (const auto& [process, semantic_process] :
                specialization.semantic_processes) {
                const auto source = compiled_->find_process(semantic_process);
                if (source && source->systemverilog != nullptr
                    && source->systemverilog->source_order != 0U) {
                    orders.emplace(process, source->systemverilog->source_order);
                }
            }
            std::vector<Rank> ranks;
            for (const auto process : specialization.processes) {
                if (process >= count || ranked[process] != 0U) {
                    continue;
                }
                ranked[process] = 1U;
                const auto declared = orders.find(process);
                const auto concurrent = concurrent_source_orders_.find(process);
                ranks.push_back({ declared != orders.end() ? declared->second
                        : concurrent != concurrent_source_orders_.end()
                        ? concurrent->second
                        : undeclared,
                    process });
            }
            assign(ranks);
        }
        // A package's static initializers, and a class's, rank in the
        // startup order of the package that holds them.
        std::map<std::uint32_t, std::vector<Rank>> packages;
        for (ProcessId process = 0U; process < count; ++process) {
            if (ranked[process] != 0U) {
                continue;
            }
            const auto view = design_.process_view(process);
            if (runtime::simir::startup_initializer_phase(view.startup_phase())) {
                packages[view.startup_package_owner_id()].push_back(
                    { view.startup_order(), process });
            }
        }
        for (auto& [owner, ranks] : packages) {
            assign(ranks);
        }
        design_.process_random_ordinals_ = std::move(ordinals);
    }
    design_.finalize_process_rows();
    std::stable_sort(
        design_.systemc_objects_.begin(),
        design_.systemc_objects_.end(),
        [](const SystemCNamedObjectInfo& left,
            const SystemCNamedObjectInfo& right) {
            return left.native_handle < right.native_handle;
        });
    for (const auto* binding : binding_order_) {
        if (!used_bindings_.contains(binding)) {
            report(
                "FSIM-ELAB-BIND-011",
                "binding instance path '" + binding->instance
                    + "' was not found in the elaborated hierarchy",
                { });
        }
    }
    for (const auto& [path, instance] : systemc_instances_) {
        (void)instance;
        if (!used_systemc_instances_.contains(path)) {
            report(
                "FSIM-ELAB-BIND-033",
                "constructed SystemC instance path '" + path
                    + "' was not reached from the elaborated hierarchy",
                { });
        }
    }
    // Root-global predeclaration and authoritative root instantiation both
    // specialize the same unit now that no prepared AST root is retained.
    // Preserve the first diagnostic (including constant-function $error
    // failures) while coalescing the identical second report.
    std::vector<Diagnostic> unique_diagnostics;
    unique_diagnostics.reserve(diagnostics_.size());
    // BD2 E1 R2: retained diagnostics by (code, message), each bucket
    // holding the positions in `unique_diagnostics`; the span is compared
    // within the bucket.
    std::unordered_map<std::string, std::vector<std::size_t>> retained_by_text;
    for (auto& diagnostic : diagnostics_) {
        auto text_key = diagnostic.code;
        text_key += '\0';
        text_key += diagnostic.message;
        auto& bucket = retained_by_text[text_key];
        const auto duplicate = std::ranges::any_of(
            bucket, [&](const std::size_t position) {
                const auto& retained = unique_diagnostics[position];
                return retained.code == diagnostic.code
                    && retained.message == diagnostic.message
                    && retained.span == diagnostic.span;
            });
        if (!duplicate) {
            bucket.push_back(unique_diagnostics.size());
            unique_diagnostics.push_back(std::move(diagnostic));
        }
    }
    diagnostics_ = std::move(unique_diagnostics);
    const support::ScopedPhaseProfile freeze_phase {
        "elaboration_freeze_inventory" };
    design_.freeze_hierarchy_paths();
    if (diagnostics_.empty()) {
        try {
            const support::ScopedPhaseProfile inventory_phase {
                "elaboration_driver_inventory" };
            design_.finalize_signal_driver_inventory();
        } catch (const std::exception& error) {
            report("FSIM-ELAB-DRIVER-001",
                "could not construct immutable signal-driver inventory: "
                    + std::string { error.what() },
                { });
        }
    }
    // The lowered-body cache's indexes, the shared-program keys and the
    // signal shapes serve the lowering alone; the design does not keep
    // them (REPLAN R8).
    design_.lowered_body_cache_.reset();
    // (Fresh containers: `= { }` would keep a vector's capacity.)
    decltype(design_.subprogram_keys_) { }.swap(design_.subprogram_keys_);
    decltype(design_.signal_shapes_) { }.swap(design_.signal_shapes_);
    decltype(design_.signal_shape_ids_) { }.swap(design_.signal_shape_ids_);
}

ResolutionKind HierarchyBuilder::native_resolution(
    const SignalInfo& signal)
{
    // The built-in net type (IEEE 1800-2023 6.7); a VHDL or SystemC type
    // name that spells the same word is not a net type.
    using NetKind = support::SystemVerilogNetKind;
    const auto net_type = signal.systemverilog_net_kind;
    // A VHDL signal of IEEE.STD_LOGIC_1164 STD_LOGIC or STD_LOGIC_VECTOR
    // (or a subtype of one) resolves by RESOLVED (IEEE 1076-2019 16.7), as
    // its creation recorded from the type's native identity.
    if (signal.vhdl_std_logic_resolved) {
        return ResolutionKind::std_logic;
    }
    // A record whose elements are all resolved STD_LOGIC values resolves
    // element by element (IEEE 1076-2008 14.7.3.2).
    if (!signal.packed_members.empty()
        && std::ranges::all_of(signal.packed_members,
            [](const PackedMemberMetadata& member) {
                return member.domain == frontend::ValueDomain::Logic9
                    && member.vhdl_std_logic_resolved;
            })) {
        return ResolutionKind::std_logic;
    }
    // IEEE 1800-2017 6.7.2: a real net is unresolved; only a user nettype
    // can resolve several drivers of a real value.
    if (signal.systemverilog_scalar
        != frontend::SystemVerilogScalarKind::None) {
        return ResolutionKind::none;
    }
    if (net_type == NetKind::wire
        || net_type == NetKind::tri
        || net_type == NetKind::tri0
        || net_type == NetKind::tri1
        || net_type == NetKind::trireg
        || net_type == NetKind::supply0
        || net_type == NetKind::supply1) {
        return ResolutionKind::sv_wire;
    }
    if (net_type == NetKind::wand
        || net_type == NetKind::triand) {
        return ResolutionKind::sv_wand;
    }
    if (net_type == NetKind::wor
        || net_type == NetKind::trior) {
        return ResolutionKind::sv_wor;
    }
    // A nonempty name can also be an unresolved user nettype or an
    // accidentally retained variable spelling. Only the explicit built-in
    // net kinds above have native wire resolution; user nettypes are handled
    // by explicit_resolution() after their resolver has been linked.
    return ResolutionKind::none;
}

std::optional<ResolutionKind>
HierarchyBuilder::explicit_resolution(
    const SignalId signal)
{
    // A net of a user-defined nettype resolves with the nettype's function
    // or, without one, not at all (IEEE 1800-2023 6.6.7).
    if (systemverilog_function_resolvers_.contains(signal)
        || systemverilog_nettype_array_proxies_.contains(signal)) {
        return ResolutionKind::user_function;
    }
    if (systemverilog_unresolved_nettype_nets_.contains(signal)) {
        return ResolutionKind::none;
    }
    const auto found = resolver_by_signal_.find(signal);
    if (found == resolver_by_signal_.end()) {
        return std::nullopt;
    }
    if (found->second.record_resolution) {
        return ResolutionKind::user_function;
    }
    if (const auto native = found->second.native) {
        switch (*native) {
        case project::BindingResolver::std_logic:
            return ResolutionKind::std_logic;
        case project::BindingResolver::sv_wire:
            return ResolutionKind::sv_wire;
        }
    }
    const auto& designator = found->second.designator;
    if (const auto user = vhdl_resolution_kinds_.find(designator);
        user != vhdl_resolution_kinds_.end()) {
        return user->second;
    }
    report(
        "FSIM-ELAB-BIND-050",
        "unknown resolver '" + designator
            + "'; expected \"std_logic\" or \"sv_wire\"",
        { });
    return ResolutionKind::none;
}

void HierarchyBuilder::register_systemverilog_resolution_functions(
    const semantic::sv::Unit& unit)
{
    if (compiled_ == nullptr) {
        return;
    }
    const auto first_registration
        = systemverilog_resolution_unit_registrations_.insert(unit.id.value())
              .second;
    if (!first_registration) {
        return;
    }
    // Each nettype's function is found once, whether or not a net uses it.
    const semantic::CompiledDesignResolver resolver { *compiled_, unit.id };
    for (const auto declaration_id : unit.declarations) {
        const auto* declaration = compiled_systemverilog_declaration(
            *compiled_, declaration_id);
        if (declaration != nullptr
            && declaration->form
                == semantic::sv::DeclarationForm::nettype_declaration
            && declaration->declared_type) {
            static_cast<void>(systemverilog_nettype_function(
                *declaration->declared_type, resolver));
        }
    }
}

HierarchyBuilder::SystemVerilogNettypeFunction
HierarchyBuilder::systemverilog_nettype_function(
    const semantic::TypeId nettype,
    const semantic::CompiledDesignResolver& resolver)
{
    if (const auto found = systemverilog_nettype_functions_.find(
            nettype.value());
        found != systemverilog_nettype_functions_.end()) {
        return found->second;
    }
    SystemVerilogNettypeFunction result;
    std::vector<semantic::TypeId> visited;
    auto current = nettype;
    while (current.valid()
        && std::ranges::find(visited, current) == visited.end()) {
        visited.push_back(current);
        const auto* type = compiled_systemverilog_type(*compiled_, current);
        const auto* declaration = type != nullptr
            ? compiled_systemverilog_declaration(
                  *compiled_, type->declaration)
            : nullptr;
        if (declaration == nullptr
            || declaration->form
                != semantic::sv::DeclarationForm::nettype_declaration) {
            break;
        }
        result.nettype = type;
        if (type->resolution_function.empty()) {
            // `nettype A B;` names nettype A, with its function, B (6.6.7).
            current = type->base.target.target;
            if (!current.valid() && type->base.named) {
                if (const auto effective
                    = resolver.effective_systemverilog_type(
                        type->base, declaration->scope)) {
                    current = effective->target.target;
                }
            }
            continue;
        }
        const semantic::CompiledDeclarationPredicate executable_function
            = [](const semantic::CompiledDeclarationView& candidate) {
                  return candidate.systemverilog != nullptr
                      && candidate.systemverilog->form
                          == semantic::sv::DeclarationForm::function
                      && !candidate.systemverilog->statements.empty();
              };
        // The function analysis selected for the nettype's `with` name
        // (6.6.7; gate BE H6). A scoped name (`with C::f`, `with $unit::f`)
        // resolves by its identifiers (gate BE R5).
        const auto function_name = type->resolution_function_name
            ? compiled_->find_expression(*type->resolution_function_name)
            : std::nullopt;
        const auto function_path
            = function_name && function_name->systemverilog != nullptr
            ? semantic::sv::expression_path(*function_name->systemverilog)
            : support::scoped_name(type->resolution_function);
        const auto by_text = [&] {
            return resolver.resolve_systemverilog(
                function_path, declaration->scope,
                executable_function, false);
        };
        semantic::CompiledDeclarationResolution resolution;
        if (function_path.scoped()) {
            resolution = by_text();
        } else {
            if (function_name && function_name->systemverilog != nullptr
                && function_name->systemverilog->referenced_name
                && function_name->systemverilog->referenced_name->selected) {
                const auto selected = *function_name->systemverilog
                                           ->referenced_name->selected;
                if (const auto view = compiled_->find_declaration(selected);
                    view && executable_function(*view)) {
                    resolution.candidates.push_back(selected);
                }
            }
            if (semantic::lookup_verify_enabled()
                && by_text().candidates != resolution.candidates) {
                std::fprintf(stderr,
                    "nettype resolution function: '%s' keyed %zu\n",
                    type->resolution_function.c_str(),
                    resolution.candidates.size());
                semantic::lookup_mismatch("nettype resolution function");
            }
        }
        if (resolution.candidates.size() == 1U) {
            result.function = resolution.candidates.front();
            break;
        }
        // `with C::f`: a static function of class C or of a class it
        // extends (IEEE 1800-2023 6.6.7, 8.23).
        if (resolution.candidates.empty() && function_path.scoped()) {
            const auto* owner = resolver.resolve_systemverilog_class(
                function_path.qualifier(), declaration->scope, false).unique();
            const std::string_view member { function_path.last() };
            std::vector<std::string_view> visited_classes;
            while (owner != nullptr && !result.function
                && std::ranges::find(visited_classes,
                       owner->canonical_identity)
                    == visited_classes.end()) {
                visited_classes.push_back(owner->canonical_identity);
                for (const auto& method : owner->methods) {
                    if (method.name == member && method.static_method
                        && method.kind == semantic::sv::ClassMethodKind::function
                        && method.defined) {
                        result.function = method.declaration;
                        break;
                    }
                }
                const auto* next = owner;
                owner = nullptr;
                if (next->base) {
                    // BD2 E1 R2: the first class with this identity.
                    if (const auto holders
                        = compiled_->systemverilog_classes_with_identity(
                            next->base->declaration_identity);
                        !holders.empty()) {
                        owner = &compiled_->systemverilog_hir
                                     .classes()[holders.front()];
                    }
                }
            }
            if (result.function) {
                break;
            }
        }
        result.error = true;
        report(resolution.candidates.empty() ? "FSIM-ELAB-SVNETTYPE-001"
                                             : "FSIM-ELAB-SVNETTYPE-002",
            "SystemVerilog nettype resolution function '"
                + type->resolution_function
                + (resolution.candidates.empty()
                        ? "' is not visible with an executable body"
                        : "' is ambiguous"),
            compiled_source_span(*compiled_, type->source));
        break;
    }
    systemverilog_nettype_functions_.emplace(nettype.value(), result);
    return result;
}

void HierarchyBuilder::set_resolution(
    const SignalId signal,
    const ResolutionKind resolution)
{
    design_.signal_info_.at(signal).resolution = resolution;
    design_.signals_.at(signal).resolution = resolution;
}

void HierarchyBuilder::schedule_program_assertion_nets()
{
    // A program's continuous assignments are scheduled in the Reactive
    // region (IEEE 1800-2023 24.3.1), but its concurrent assertions have
    // the scheduling of design code: the disable condition is read with
    // the current values of the Observed region in which an attempt starts
    // (16.12), and the asynchronous abort conditions change with the
    // design (16.12.14). The continuous assignment that keeps an
    // assertion's hidden disable or abort net (SvaOperation::disable_signal,
    // abort_signal) therefore runs in the Active region, as it does in a
    // module.
    std::unordered_set<SignalId> nets;
    const auto count = design_.process_count();
    for (std::size_t index = 0U; index < count; ++index) {
        const auto process = design_.process_view(index);
        if (!process.program_owner()) {
            continue;
        }
        for (const auto& operation : process.operations()) {
            const auto* const sva = operation_get_if<SvaOperation>(&operation);
            if (sva == nullptr) {
                continue;
            }
            if (sva->disable_signal) {
                nets.insert(sva->disable_signal->id());
            }
            if (sva->abort_signal) {
                nets.insert(sva->abort_signal->id());
            }
        }
    }
    if (nets.empty()) {
        return;
    }
    for (std::size_t index = 0U; index < count; ++index) {
        const auto view = design_.process_view(index);
        const auto& regions = view.driver_regions();
        if (!view.reactive() || !view.program_owner() || regions.empty()
            || !std::ranges::all_of(regions,
                [&](const Process::DriverRegion& region) {
                    return nets.contains(region.signal);
                })) {
            continue;
        }
        auto process = view.materialize();
        process.reactive = false;
        design_.rebuild_process_record(index, std::move(process));
    }
}

void HierarchyBuilder::validate_process_drivers()
{
    using DriverRegion = Process::DriverRegion;
    struct ProcessDriver {
        std::vector<DriverRegion> regions;
        bool continuous { };
        bool event_controlled { };
        bool vhdl { };
    };
    // Processes record their unit's standard; the VHDL revisions do not
    // overlap the Verilog and SystemVerilog ones.
    const auto vhdl_language_standard = [](const std::string_view standard) {
        return standard == "1987" || standard == "1993"
            || standard == "2000" || standard == "2002"
            || standard == "2008" || standard == "2019";
    };
    std::unordered_map<ContainerObjectId, std::vector<SignalId>>
        writable_container_signals;
    std::unordered_map<SignalId, bool> variable_container_signals;
    for (const auto& alias : design_.container_signal_aliases_) {
        if (alias.writable) {
            writable_container_signals[alias.object].push_back(alias.signal);
            // A net, of a built-in or user-defined net type, keeps the type's
            // name in systemverilog_net_type; empty means a variable.
            if (alias.signal < design_.signal_info_.size()
                && design_.signal_info_[alias.signal]
                       .systemverilog_net_type.empty()) {
                variable_container_signals.insert_or_assign(
                    alias.signal, true);
            }
        }
    }
    for (const auto& alias : design_.container_element_signal_aliases_) {
        if (alias.writable) {
            writable_container_signals[alias.object].push_back(alias.signal);
            // A net, of a built-in or user-defined net type, keeps the type's
            // name in systemverilog_net_type; empty means a variable.
            if (alias.signal < design_.signal_info_.size()
                && design_.signal_info_[alias.signal]
                       .systemverilog_net_type.empty()) {
                variable_container_signals.insert_or_assign(
                    alias.signal, true);
            }
        }
    }
    for (const auto& alias : design_.container_aggregate_signal_aliases_) {
        if (alias.writable) {
            writable_container_signals[alias.object].push_back(alias.signal);
            // A net, of a built-in or user-defined net type, keeps the type's
            // name in systemverilog_net_type; empty means a variable.
            if (alias.signal < design_.signal_info_.size()
                && design_.signal_info_[alias.signal]
                       .systemverilog_net_type.empty()) {
                variable_container_signals.insert_or_assign(
                    alias.signal, true);
            }
        }
    }
    // Signals that hold a whole fixed array, elements packed leftmost
    // first.
    std::unordered_map<ContainerObjectId, std::vector<SignalId>>
        writable_aggregate_signals;
    for (const auto& alias : design_.container_signal_aliases_) {
        if (alias.writable) {
            writable_aggregate_signals[alias.object].push_back(alias.signal);
        }
    }
    for (const auto& alias : design_.container_aggregate_signal_aliases_) {
        if (alias.writable) {
            writable_aggregate_signals[alias.object].push_back(alias.signal);
        }
    }
    std::map<std::pair<ContainerObjectId, std::uint32_t>,
        std::vector<SignalId>>
        writable_element_signals;
    for (const auto& alias : design_.container_element_signal_aliases_) {
        if (alias.writable) {
            writable_element_signals[{ alias.object, alias.ordinal }]
                .push_back(alias.signal);
        }
    }
    const auto regions_overlap = [](
                                     const DriverRegion& left,
                                     const DriverRegion& right) {
        if (left.whole || right.whole) {
            return true;
        }
        const auto left_end = static_cast<std::uint64_t>(left.offset)
            + left.width;
        const auto right_end = static_cast<std::uint64_t>(right.offset)
            + right.width;
        return left.offset < right_end && right.offset < left_end;
    };
    const auto process_leaf = [](const ProcessProgramView& process) {
        const auto& name = process.name();
        return std::string_view { name }.substr(
            name.find_last_of('.') + 1U);
    };
    const auto is_continuous_process = [&](const ProcessProgramView& process) {
        const auto leaf = process_leaf(process);
        return leaf.starts_with("concurrent_");
    };
    SharedBodyOperationScan container_writes { [](const Operation& operation) {
        return operation_holds<WriteContainerObject>(operation)
            || operation_holds<WriteContainerObjectElement>(operation)
            || operation_holds<WriteContainerObjectString>(operation)
            || operation_holds<ReadContainerObject>(operation)
            || operation_holds<ContainerElementWrite>(operation);
    } };
    SharedBodyOperationScan register_constants { [](const Operation& operation) {
        return operation_holds<LoadConstant>(operation)
            || operation_holds<CopyRegister>(operation);
    } };
    std::unordered_set<SignalId> continuous_signals;
    for (std::size_t process_index = 0U;
        process_index < design_.process_count(); ++process_index) {
        const auto process = design_.process_view(process_index);
        if (process.startup_phase()
                == ProcessStartupPhase::declaration_initializer
            || !is_continuous_process(process)) {
            continue;
        }
        for (const auto& region : process.driver_regions()) {
            continuous_signals.insert(region.signal);
        }
        container_writes.visit_stored(process.operations(),
            [&](std::size_t, const Operation& operation) {
            visit_operation(
                [&](const auto& value) {
                    using OperationType
                        = std::decay_t<decltype(value)>;
                    if constexpr (
                        std::is_same_v<
                            OperationType, WriteContainerObject>
                        || std::is_same_v<
                            OperationType, WriteContainerObjectElement>
                        || std::is_same_v<
                            OperationType, WriteContainerObjectString>) {
                        const auto object = direct_object(value.object);
                        const auto aliases = object
                            ? writable_container_signals.find(*object)
                            : writable_container_signals.end();
                        if (aliases != writable_container_signals.end()) {
                            continuous_signals.insert(
                                aliases->second.begin(),
                                aliases->second.end());
                        }
                    }
                },
                operation);
        });
    }
    // Each process's drivers, in signal order, computed on the --jobs
    // threads from state this pass only reads; they are recorded in process
    // order below.
    const auto process_count = design_.process_count();
    std::vector<std::vector<std::pair<SignalId, ProcessDriver>>>
        drivers_by_process(process_count);
    const auto workers = support::parallel_workers(process_count);
    std::vector worker_container_writes(workers, container_writes);
    std::vector worker_register_constants(workers, register_constants);
    support::parallel_for(process_count,
        [&](const std::size_t worker, const std::size_t process_index) {
        const auto process = design_.process_view(process_index);
        if (process.startup_phase()
            == ProcessStartupPhase::declaration_initializer) {
            return;
        }
        std::map<SignalId, std::vector<DriverRegion>> process_outputs;
        // A write through a virtual interface handle drives the member of
        // whichever instance the handle names at run time (IEEE 1800-2017
        // 25.9); it is not a static driver of every candidate.
        const auto virtual_writes
            = design_.virtual_interface_write_counts_.find(process.name());
        std::unordered_map<SignalId, std::size_t> discounted;
        for (const auto& region : process.driver_regions()) {
            if (virtual_writes
                    != design_.virtual_interface_write_counts_.end()
                && region.whole) {
                const auto count = virtual_writes->second.find(region.signal);
                if (count != virtual_writes->second.end()
                    && discounted[region.signal] < count->second) {
                    ++discounted[region.signal];
                    continue;
                }
            }
            process_outputs[region.signal].push_back(region);
        }
        // Registers that hold a constant in this process: a write through
        // one names a single element, its own longest static prefix (IEEE
        // 1800-2017 6.5, 11.5.3).
        std::unordered_map<RegisterId, std::optional<PackedLogic4>>
            constant_registers;
        worker_register_constants[worker].visit_stored(process.operations(),
            [&](std::size_t, const Operation& operation) {
            const auto record = [&](const RegisterId destination,
                                    std::optional<PackedLogic4> value) {
                const auto [entry, inserted] = constant_registers.try_emplace(
                    destination, std::move(value));
                if (!inserted) {
                    entry->second.reset();
                }
            };
            if (const auto* load = operation_get_if<LoadConstant>(&operation)) {
                record(load->destination, load->value);
            } else if (const auto* copy
                = operation_get_if<CopyRegister>(&operation)) {
                const auto source = constant_registers.find(copy->source);
                record(copy->destination,
                    source != constant_registers.end() ? source->second
                                                       : std::nullopt);
            }
        });
        const auto constant_element = [&](const WriteContainerObjectElement&
                                              write)
            -> std::optional<std::uint32_t> {
            const auto found = constant_registers.find(write.index);
            if (found == constant_registers.end() || !found->second
                || !write.members.empty()
                || write.object >= design_.container_objects_.size()) {
                return std::nullopt;
            }
            const auto& type
                = design_.container_objects_[write.object].initial_value.type;
            if (!type.fixed || type.aggregate_value) {
                return std::nullopt;
            }
            std::optional<std::int64_t> index;
            if (write.signed_index) {
                index = found->second->known_signed_value();
            } else if (const auto value
                = found->second->known_unsigned_value();
                value
                && *value <= static_cast<std::uint64_t>(
                    std::numeric_limits<std::int64_t>::max())) {
                index = static_cast<std::int64_t>(*value);
            }
            if (!index) {
                return std::nullopt;
            }
            const auto ordinal = write.linear_index
                ? *index
                : !type.dimensions.empty() && type.dimensions.size() != 1U
                ? std::optional<std::int64_t> { }
                : type.index_left <= type.index_right
                ? *index - type.index_left
                : type.index_left - *index;
            if (!ordinal || *ordinal < 0
                || *ordinal > std::numeric_limits<std::uint32_t>::max()) {
                return std::nullopt;
            }
            return static_cast<std::uint32_t>(*ordinal);
        };
        const auto record_container_object_write =
            [&](const ContainerObjectId object,
                const std::optional<std::uint32_t> element = std::nullopt) {
                if (element) {
                    // The element's own alias is claimed whole.
                    const auto found
                        = writable_element_signals.find({ object, *element });
                    if (found != writable_element_signals.end()) {
                        for (const auto signal : found->second) {
                            if (variable_container_signals.contains(signal)
                                && !continuous_signals.contains(signal)) {
                                continue;
                            }
                            auto& regions = process_outputs[signal];
                            if (std::ranges::none_of(regions,
                                    [](const DriverRegion& region) {
                                        return region.whole;
                                    })) {
                                regions.push_back(DriverRegion {
                                    signal, 0U, 0U, true });
                            }
                        }
                    }
                    // In an aggregate alias the element is its own bit
                    // range, leftmost element most significant, as a
                    // continuous assignment to it drives that range: the
                    // element is the longest static prefix of both
                    // (IEEE 1800-2023 6.5).
                    const auto aggregates
                        = writable_aggregate_signals.find(object);
                    if (aggregates == writable_aggregate_signals.end()) {
                        // An element of an array of nettype nets is a net
                        // of its own (IEEE 1800-2023 6.6.7): its writer
                        // drives that element's bit range of the array's
                        // bridge, leftmost element most significant.
                        const auto bridges
                            = writable_container_signals.find(object);
                        if (bridges == writable_container_signals.end()) {
                            return;
                        }
                        const auto& type = design_.container_objects_[object]
                                               .initial_value.type;
                        std::uint64_t count = 1U;
                        for (const auto& [left, right] : type.dimensions) {
                            count *= static_cast<std::uint64_t>(left <= right
                                    ? static_cast<std::int64_t>(right) - left
                                    : static_cast<std::int64_t>(left) - right)
                                + 1U;
                        }
                        for (const auto signal : bridges->second) {
                            const auto pending
                                = systemverilog_function_resolvers_.find(signal);
                            if (pending == systemverilog_function_resolvers_.end()
                                || !pending->second.array
                                || signal >= design_.signals_.size()) {
                                continue;
                            }
                            const auto width = static_cast<std::uint64_t>(
                                design_.signals_[signal].initial_value.width());
                            if (count == 0U || *element >= count
                                || width % count != 0U) {
                                continue;
                            }
                            const auto element_width = width / count;
                            process_outputs[signal].push_back(DriverRegion {
                                signal,
                                static_cast<std::uint32_t>(
                                    (count - 1U - *element) * element_width),
                                static_cast<std::uint32_t>(element_width),
                                false });
                        }
                        return;
                    }
                    const auto& type
                        = design_.container_objects_[object]
                              .initial_value.type;
                    const auto count = static_cast<std::uint64_t>(
                        type.index_left <= type.index_right
                            ? static_cast<std::int64_t>(type.index_right)
                                - type.index_left
                            : static_cast<std::int64_t>(type.index_left)
                                - type.index_right) + 1U;
                    for (const auto signal : aggregates->second) {
                        if (signal >= design_.signals_.size()
                            || (variable_container_signals.contains(signal)
                                && !continuous_signals.contains(signal))) {
                            continue;
                        }
                        const auto width = static_cast<std::uint64_t>(
                            design_.signals_[signal].initial_value.width());
                        if (count == 0U || *element >= count
                            || width % count != 0U) {
                            continue;
                        }
                        const auto element_width = width / count;
                        process_outputs[signal].push_back(DriverRegion {
                            signal,
                            static_cast<std::uint32_t>(
                                (count - 1U - *element) * element_width),
                            static_cast<std::uint32_t>(element_width),
                            false });
                    }
                    return;
                }
                const auto aliases = writable_container_signals.find(object);
                if (aliases == writable_container_signals.end()) {
                    return;
                }
                // Members of an unpacked structure are separate longest
                // static prefixes (IEEE 1800-2017 6.5); a whole-object claim
                // cannot tell member drivers apart. A net of a user-defined
                // nettype is atomic: each continuous assignment drives all
                // of it (IEEE 1800-2023 6.6.7).
                const auto nettype_net = [&](const SignalId signal) {
                    return systemverilog_function_resolvers_.contains(signal)
                        || systemverilog_unresolved_nettype_nets_.contains(
                            signal);
                };
                if (object < design_.container_objects_.size()
                    && design_.container_objects_[object]
                           .initial_value.type.aggregate_value
                    && std::ranges::none_of(aliases->second, nettype_net)) {
                    return;
                }
                for (const auto signal : aliases->second) {
                    if (variable_container_signals.contains(signal)
                        && !continuous_signals.contains(signal)) {
                        // Procedural-only variable arrays retain their legacy
                        // multiple-writer semantics. Audit the conservative
                        // whole-array claim only when a continuous process
                        // also drives the corresponding signal.
                        continue;
                    }
                    auto& regions = process_outputs[signal];
                    if (std::ranges::none_of(
                            regions,
                            [](const DriverRegion& region) {
                                return region.whole;
                            })) {
                        regions.push_back(DriverRegion {
                            signal, 0U, 0U, true });
                    }
                }
            };
        // A write of one element of an unpacked-structure array is the
        // array read, that element set and the array written back; for an
        // array of nettype nets it drives that element's net alone (IEEE
        // 1800-2023 6.6.7, 6.5): the registers read from an array, and the
        // one element (by constant index) each had set, if only one.
        struct ElementUpdate {
            ContainerObjectId object { };
            std::optional<std::uint32_t> ordinal;
            bool set { };
            bool single { true };
        };
        std::unordered_map<ContainerRegisterId, ElementUpdate> element_updates;
        const auto nettype_array_object = [&](const ContainerObjectId object) {
            const auto bridges = writable_container_signals.find(object);
            return bridges != writable_container_signals.end()
                && std::ranges::any_of(bridges->second,
                    [&](const SignalId signal) {
                        const auto pending
                            = systemverilog_function_resolvers_.find(signal);
                        return pending != systemverilog_function_resolvers_.end()
                            && pending->second.array;
                    });
        };
        worker_container_writes[worker].visit_stored(process.operations(),
            [&](std::size_t, const Operation& operation) {
            visit_operation(
                [&](const auto& value) {
                    using OperationType
                        = std::decay_t<decltype(value)>;
                    if constexpr (
                        std::is_same_v<OperationType, ReadContainerObject>) {
                        if (const auto object = direct_object(value.object);
                            object && nettype_array_object(*object)) {
                            element_updates.insert_or_assign(value.destination,
                                ElementUpdate {
                                    *object, std::nullopt, false, true });
                        } else {
                            element_updates.erase(value.destination);
                        }
                    } else if constexpr (
                        std::is_same_v<OperationType, ContainerElementWrite>) {
                        const auto found = element_updates.find(value.target);
                        if (found == element_updates.end()) {
                            return;
                        }
                        auto& update = found->second;
                        const auto& type = design_.container_objects_
                                               [update.object].initial_value.type;
                        const auto constant = constant_registers.find(value.index);
                        std::optional<std::int64_t> index;
                        if (constant != constant_registers.end()
                            && constant->second && !value.string_index) {
                            index = value.signed_index
                                ? constant->second->known_signed_value()
                                : std::nullopt;
                            if (!value.signed_index) {
                                if (const auto known
                                    = constant->second->known_unsigned_value();
                                    known
                                    && *known <= static_cast<std::uint64_t>(
                                        std::numeric_limits<std::int64_t>::max())) {
                                    index = static_cast<std::int64_t>(*known);
                                }
                            }
                        }
                        const auto ordinal = !index ? std::optional<std::int64_t> { }
                            : value.linear_index ? index
                            : type.dimensions.size() != 1U
                            ? std::optional<std::int64_t> { }
                            : type.index_left <= type.index_right
                            ? *index - type.index_left
                            : type.index_left - *index;
                        const auto element = ordinal && *ordinal >= 0
                                && *ordinal <= std::numeric_limits<std::uint32_t>::max()
                            ? std::optional { static_cast<std::uint32_t>(*ordinal) }
                            : std::nullopt;
                        if (!element || (update.set && update.ordinal != element)) {
                            update.single = false;
                        }
                        update.ordinal = element;
                        update.set = true;
                    } else if constexpr (
                        std::is_same_v<OperationType, WriteContainerObject>) {
                        const auto found = element_updates.find(value.source);
                        if (found != element_updates.end()
                            && direct_object(value.object)
                                == found->second.object
                            && found->second.set && found->second.single
                            && found->second.ordinal) {
                            record_container_object_write(
                                found->second.object, found->second.ordinal);
                        } else if (const auto object
                            = direct_object(value.object)) {
                            record_container_object_write(*object);
                        }
                    } else if constexpr (
                        std::is_same_v<
                            OperationType, WriteContainerObjectElement>) {
                        record_container_object_write(
                            value.object, constant_element(value));
                    } else if constexpr (
                        std::is_same_v<
                            OperationType, WriteContainerObjectString>) {
                        record_container_object_write(value.object);
                    }
                },
                operation);
        });
        auto& recorded = drivers_by_process[process_index];
        recorded.reserve(process_outputs.size());
        for (auto& [signal, regions] : process_outputs) {
            const bool continuous = is_continuous_process(process);
            const bool event_controlled
                = !process.static_sensitivity().empty();
            recorded.emplace_back(signal, ProcessDriver {
                std::move(regions), continuous, event_controlled,
                vhdl_language_standard(process.language_standard()) });
        }
    });
    std::unordered_map<SignalId, std::vector<ProcessDriver>> drivers;
    std::unordered_map<SignalId, std::vector<ProcessId>> driver_processes;
    for (std::size_t process_index = 0U; process_index < process_count;
         ++process_index) {
        for (auto& [signal, driver] : drivers_by_process[process_index]) {
            drivers[signal].push_back(std::move(driver));
            driver_processes[signal].push_back(
                static_cast<ProcessId>(process_index));
        }
    }
    for (SignalId signal = 0;
        signal < design_.signal_info_.size();
        ++signal) {
        if (vhdl_unprotected_shared_signals_.contains(signal)) {
            // Shared variables have one immediately updated storage value,
            // even when their VHDL element type is ordinarily resolved.
            set_resolution(signal, ResolutionKind::none);
            continue;
        }
        // An inout formal converted both ways resolves its effective value
        // from its actual through its resolver program (IEEE 1076-2008
        // 14.7.3.3), whatever its type.
        if (const auto& resolver = design_.signals_[signal].vhdl_resolver;
            resolver && resolver->driving_mirror) {
            set_resolution(signal, ResolutionKind::user_function);
            continue;
        }
        const auto selected = explicit_resolution(signal);
        set_resolution(
            signal,
            selected.value_or(
                native_resolution(
                    design_.signal_info_.at(signal))));
    }
    // An inout formal that no process inside the instance drives has its
    // default as its driving value (IEEE 1076-2008 14.7.3.2), so its output
    // adapter contributes that value once instead of following the effective
    // value the input adapter copies back from the actual.
    for (const auto& adapters : vhdl_inout_adapters_) {
        const auto found = driver_processes.find(adapters.formal);
        if (found != driver_processes.end()
            && std::ranges::any_of(found->second,
                [&](const ProcessId process) {
                    return process != adapters.input;
                })) {
            continue;
        }
        // The input adapter copies the actual's effective value; it is not
        // a source of the formal, so nothing is resolved (14.7.3.3).
        set_resolution(adapters.formal, ResolutionKind::none);
        vhdl_function_resolvers_.erase(adapters.formal);
        resolver_by_signal_.erase(adapters.formal);
        auto process = design_.process_view(adapters.output).materialize();
        if (process.static_sensitivity.empty()) {
            continue;
        }
        process.static_sensitivity.clear();
        for (std::size_t index { }; index < process.operations.size();
            ++index) {
            if (runtime::simir::operation_holds<WaitSensitivity>(
                    process.operations.expanded(index))) {
                process.operations.replace(index, WaitForever { });
            }
        }
        design_.replace_process_record(adapters.output, std::move(process));
    }
    // The instance each process belongs to (SpecializationInfo::processes)
    // and, through the instances' parents, whether it lies inside the
    // instance of a formal port that shares its actual's storage: by the
    // elaborated instances, never by their names.
    constexpr auto no_specialization
        = std::numeric_limits<SpecializationId>::max();
    std::vector<SpecializationId> process_specialization;
    if (!vhdl_port_sources_.empty()) {
        process_specialization.assign(design_.process_count(), no_specialization);
        for (const auto& specialization : design_.specializations_) {
            for (const auto process : specialization.processes) {
                if (process < process_specialization.size()) {
                    process_specialization[process] = specialization.id;
                }
            }
        }
    }
    // `inner` is `outer` or an instance below it.
    const auto within = [&](SpecializationId inner, const SpecializationId outer) {
        while (inner != outer) {
            if (inner >= vhdl_specialization_parents_.size()
                || vhdl_specialization_parents_[inner] == no_specialization) {
                return false;
            }
            inner = vhdl_specialization_parents_[inner];
        }
        return true;
    };
    const auto process_within = [&](const ProcessId process,
                                    const VhdlPortSource& port) {
        return port.specialization != no_specialization
            && process < process_specialization.size()
            && process_specialization[process] != no_specialization
            && within(process_specialization[process], port.specialization);
    };
    // A SystemVerilog net a VHDL port drives (an instance under a
    // SystemVerilog parent) has the port as a source too, seen through the
    // net's four states (`U` reads as x).
    const auto port_resolved = [](const ResolutionKind resolution) {
        return resolution == ResolutionKind::std_logic
            || resolution == ResolutionKind::sv_wire;
    };
    // A net on a VHDL inout keeps nine values only for its resolution: with
    // one process of the port's instance driving every bit and no other
    // source, the net's value is that driver's value through the logic
    // mapping, which a four-state net applies on the write ('H' is 1), so
    // the net goes back to four states and the kernel can own it.
    for (const auto signal : vhdl_inout_nine_value_nets_) {
        auto& net = design_.signals_[signal];
        const auto ports = vhdl_port_sources_.find(signal);
        const auto writers = driver_processes.find(signal);
        if (net.value_kind != runtime::simir::ValueKind::logic9
            || ports == vhdl_port_sources_.end() || ports->second.size() != 1U
            || writers == driver_processes.end()
            || writers->second.size() != 1U
            || !net.vhdl_conversion_drivers.empty()) {
            continue;
        }
        const auto view = design_.process_view(writers->second.front());
        if (!process_within(writers->second.front(), ports->second.front())
            || std::ranges::none_of(view.driver_regions(),
                [&](const runtime::simir::Process::DriverRegion& region) {
                    return region.signal == signal
                        && (region.whole || region.width == 0U
                            || (region.offset == 0U
                                && region.width
                                    == net.initial_value.width()));
                })) {
            continue;
        }
        net.value_kind = runtime::simir::ValueKind::logic4;
        net.initial_value = runtime::collapse_to_logic4(net.initial_value);
        design_.signal_info_[signal].source_domain
            = frontend::ValueDomain::Logic4;
    }
    // A port is a source of its actual (IEEE 1076-2008 14.7.3.2): a scalar
    // subelement of an out or inout port that no source inside its instance
    // drives has the port's default as its driving value (6.5.2, NOTE 3 of
    // 14.7.3.2). A constant driver contributes that value.
    std::unordered_map<ProcessId, const VhdlPortSource*> port_default_drivers;
    for (const auto& [signal, ports] : vhdl_port_sources_) {
        const auto& state = design_.signals_.at(signal);
        if (!port_resolved(state.resolution)
            || state.vhdl_resolver
            || !state.vhdl_conversion_drivers.empty()
            || !design_.signal_info_[signal].vhdl_mode_view_bindings.empty()) {
            continue;
        }
        const auto width = state.initial_value.width();
        const auto found = driver_processes.find(signal);
        std::vector<ProcessId> added;
        for (const auto& port : ports) {
            std::vector<bool> covered(width);
            const auto cover = [&](const std::size_t offset,
                                   const std::size_t count) {
                for (std::size_t bit = offset;
                    bit < std::min(width, offset + count); ++bit) {
                    covered[bit] = true;
                }
            };
            if (found != driver_processes.end()) {
                for (const auto process : found->second) {
                    if (!process_within(process, port)) {
                        continue;
                    }
                    const auto view = design_.process_view(process);
                    for (const auto& region : view.driver_regions()) {
                        if (region.signal != signal) {
                            continue;
                        }
                        if (region.whole || region.width == 0U) {
                            cover(0U, width);
                        } else {
                            cover(region.offset, region.width);
                        }
                    }
                }
            }
            // A nested instance's port is a source inside this one.
            if (std::ranges::any_of(ports, [&](const VhdlPortSource& other) {
                    return &other != &port
                        && other.specialization != no_specialization
                        && port.specialization != no_specialization
                        && other.specialization != port.specialization
                        && within(other.specialization, port.specialization);
                })) {
                cover(0U, width);
            }
            if (std::ranges::all_of(covered, std::identity { })) {
                continue;
            }
            auto value = port.initial && port.initial->width() == width
                ? *port.initial
                : PackedLogic4(width, Logic4::x);
            if (!port.initial || port.initial->width() != width) {
                value.fill(runtime::Logic9::u);
            }
            if (state.resolution == ResolutionKind::sv_wire) {
                value = runtime::collapse_to_logic4(value);
                if (state.value_kind == runtime::simir::ValueKind::logic9) {
                    value = value.promoted_to_logic9();
                }
            }
            Process driver;
            driver.id = static_cast<ProcessId>(design_.process_count());
            driver.name = port.instance + ".$port_default_driver_"
                + std::to_string(driver.id);
            driver.origin = support::GeneratedObjectOrigin::port_default_driver;
            if (found != driver_processes.end() && !found->second.empty()) {
                driver.language_standard = design_.process_view(
                    found->second.front()).language_standard();
            }
            for (std::size_t bit { }; bit < width;) {
                if (covered[bit]) {
                    ++bit;
                    continue;
                }
                auto end = bit;
                while (end < width && !covered[end]) {
                    ++end;
                }
                const auto reg = static_cast<RegisterId>(
                    driver.register_count++);
                driver.register_value_kinds.push_back(value_kind(
                    design_.signal_info_[signal].source_domain));
                driver.operations.emplace_back(LoadConstant {
                    reg, value.extract_bits(bit, end - bit) });
                driver.operations.emplace_back(WriteUpdateSlice {
                    SignalRef::direct(signal), reg, static_cast<std::uint32_t>(bit) });
                driver.driver_regions.push_back(Process::DriverRegion {
                    signal, static_cast<std::uint32_t>(bit),
                    static_cast<std::uint32_t>(end - bit), false });
                bit = end;
            }
            driver.operations.emplace_back(Halt { });
            added.push_back(driver.id);
            port_default_drivers.emplace(driver.id, &port);
            design_.append_process_record(std::move(driver), port.occurrence);
        }
        auto& processes = driver_processes[signal];
        processes.insert(processes.end(), added.begin(), added.end());
    }
    // Each driver starts at the default of its own signal (IEEE 1076-2019
    // 14.7.2): a driver inside the instance of a formal port that shares
    // its actual's storage is a driver of the formal, which starts at the
    // port's default (6.5.2), the innermost port's where ports nest; the
    // actual's other drivers start at its default. Only the drivers whose
    // value differs from the signal's are listed. A resolved signal then
    // starts at the resolution of its drivers' initial values (14.7.3.2,
    // 14.7.5.2): elaboration resolves a std_logic one; the runtime runs a
    // resolution function over the drivers (initialize_vhdl_resolutions).
    for (const auto& [signal, ports] : vhdl_port_sources_) {
        auto& state = design_.signals_.at(signal);
        const auto resolution = state.resolution;
        if (!port_resolved(resolution)
            && resolution != ResolutionKind::user_function) {
            continue;
        }
        const auto declared = state.initial_value;
        const auto width = declared.width();
        const auto fits = [&](const VhdlPortSource& port) {
            return port.initial && port.initial->width() == width;
        };
        // The port of each instance; two ports of one instance on this
        // actual leave its drivers undecided (nullptr): they keep the
        // signal's default.
        std::unordered_map<SpecializationId, const VhdlPortSource*> port_of;
        for (const auto& port : ports) {
            if (port.specialization == no_specialization) {
                continue;
            }
            const auto [entry, inserted]
                = port_of.try_emplace(port.specialization, &port);
            if (!inserted) {
                entry->second = nullptr;
            }
        }
        // The innermost port a driver lies inside (its instance's, or the
        // port a default driver stands for), or none. Every port on the way
        // out has a source inside it, so its default is no source of its
        // own (14.7.3.2).
        std::unordered_set<const VhdlPortSource*> driven_ports;
        const auto port_of_driver
            = [&](const ProcessId process) -> const VhdlPortSource* {
            const VhdlPortSource* innermost = nullptr;
            auto at = no_specialization;
            if (const auto found = port_default_drivers.find(process);
                found != port_default_drivers.end()) {
                innermost = found->second;
                driven_ports.insert(innermost);
                at = innermost->specialization < vhdl_specialization_parents_.size()
                    ? vhdl_specialization_parents_[innermost->specialization]
                    : no_specialization;
            } else if (process < process_specialization.size()) {
                at = process_specialization[process];
            }
            bool first = innermost == nullptr;
            while (at != no_specialization) {
                if (const auto found = port_of.find(at); found != port_of.end()) {
                    if (first) {
                        innermost = found->second;
                        first = false;
                    }
                    if (found->second != nullptr) {
                        driven_ports.insert(found->second);
                    }
                }
                at = at < vhdl_specialization_parents_.size()
                    ? vhdl_specialization_parents_[at]
                    : no_specialization;
            }
            return innermost;
        };
        std::unordered_set<ProcessId> conversion_stubs;
        for (const auto& driver : state.vhdl_conversion_drivers) {
            conversion_stubs.insert(driver.stub);
        }
        std::vector<PackedLogic4> starts;
        // The drivers that start at the signal's own default.
        std::vector<ProcessId> declared_drivers;
        bool own_driver { };
        if (const auto found = driver_processes.find(signal);
            found != driver_processes.end()) {
            for (const auto process : found->second) {
                // A conversion driver starts at its program's value, which
                // the runtime resolves with the others.
                if (conversion_stubs.contains(process)) {
                    continue;
                }
                const auto* const port = port_of_driver(process);
                if (port == nullptr || !fits(*port)) {
                    own_driver = own_driver || port == nullptr;
                    starts.push_back(declared);
                    declared_drivers.push_back(process);
                    continue;
                }
                auto value = *port->initial;
                if (state.value_kind == runtime::simir::ValueKind::logic9
                    && !value.is_logic9()) {
                    value = value.promoted_to_logic9();
                }
                starts.push_back(value);
                if (resolution != ResolutionKind::sv_wire && value != declared) {
                    state.vhdl_driver_initials.push_back(
                        runtime::simir::VhdlDriverInitialValue { process, value });
                }
            }
        }
        if (!port_resolved(resolution)) {
            continue;
        }
        // A SystemVerilog net's drivers keep their own starts (the runtime
        // gives a VHDL writer the net's initial value): the net resolves
        // its ports' defaults with its own default when a process outside
        // the ports drives it.
        if (resolution == ResolutionKind::sv_wire) {
            starts.clear();
            if (own_driver) {
                starts.push_back(declared);
            }
            for (const auto& port : ports) {
                if (fits(port)) {
                    starts.push_back(*port.initial);
                }
            }
        } else {
            // A port no process inside drives (and that no default driver
            // stands for) is still a source at its default.
            for (const auto& port : ports) {
                if (fits(port) && !driven_ports.contains(&port)) {
                    starts.push_back(*port.initial);
                }
            }
        }
        if (starts.empty()) {
            continue;
        }
        auto resolved = starts.front();
        for (std::size_t index = 1U; index < starts.size(); ++index) {
            for (std::size_t bit { }; bit < width; ++bit) {
                resolved.set_logic9(bit,
                    runtime::resolve(resolved.get_logic9(bit),
                        starts[index].get_logic9(bit)));
            }
        }
        // The signal now starts at the resolved value; a driver that starts
        // at the signal's own default is listed when that differs from it.
        if (resolution != ResolutionKind::sv_wire && resolved != declared) {
            for (const auto process : declared_drivers) {
                state.vhdl_driver_initials.push_back(
                    runtime::simir::VhdlDriverInitialValue { process, declared });
            }
        }
        auto& initial = state.initial_value;
        initial = resolution == ResolutionKind::sv_wire
            ? runtime::collapse_to_logic4(resolved)
            : std::move(resolved);
        // A net on a VHDL inout keeps nine values (see
        // connect_compiled_boundary_port) but holds only mapped four-state
        // ones.
        if (state.value_kind == runtime::simir::ValueKind::logic9
            && !initial.is_logic9()) {
            initial = initial.promoted_to_logic9();
        }
    }
    lower_compiled_vhdl_resolvers(driver_processes);
    // The regions each driver of an array of nettype nets drives, in the
    // order of driver_processes (the added boundary drivers drive all).
    std::unordered_map<SignalId, std::vector<std::vector<DriverRegion>>>
        nettype_array_regions;
    for (const auto& [signal, pending] : systemverilog_function_resolvers_) {
        if (!pending.array) {
            continue;
        }
        auto& regions = nettype_array_regions[signal];
        if (const auto found = drivers.find(signal); found != drivers.end()) {
            for (const auto& driver : found->second) {
                regions.push_back(driver.regions);
            }
        }
    }
    lower_compiled_systemverilog_resolvers(
        driver_processes, nettype_array_regions);
    for (const auto& [signal, process_drivers] : drivers) {
        const auto& info = design_.signal_info_.at(signal);
        const auto boundary_drivers = boundary_driver_paths_.find(signal);
        if (process_drivers.size() <= 1
            || (boundary_drivers != boundary_driver_paths_.end()
                && boundary_drivers->second.size() > 1U)
            || vhdl_unprotected_shared_signals_.contains(signal)
            || static_callable_signals_.contains(signal)
            // SVNETTYPE-006 (lower_compiled_systemverilog_resolvers).
            || systemverilog_unresolved_nettype_nets_.contains(signal)
            // A class method's static local is shared by every caller
            // (IEEE 1800-2017 6.21).
            || info.origin == support::GeneratedObjectOrigin::class_static_local
            || info.resolution != ResolutionKind::none
            || ((info.systemverilog_builtin
                        == support::SystemVerilogBuiltinType::reg
                    || info.systemverilog_builtin
                        == support::SystemVerilogBuiltinType::integer)
                && !variable_container_signals.contains(signal)
                // A VHDL INTEGER signal is an unresolved signal, not a
                // Verilog variable.
                && std::ranges::none_of(process_drivers,
                    [](const auto& driver) { return driver.vhdl; }))
            // A change notifier of a string, container or automatic
            // variable is toggled by every process that changes it.
            || info.origin == support::GeneratedObjectOrigin::local_event) {
            continue;
        }
        bool overlap = false;
        for (std::size_t left = 0;
            left < process_drivers.size() && !overlap; ++left) {
            for (std::size_t right = left + 1;
                right < process_drivers.size() && !overlap; ++right) {
                overlap = std::ranges::any_of(
                    process_drivers[left].regions,
                    [&](const auto& left_region) {
                        return std::ranges::any_of(
                            process_drivers[right].regions,
                            [&](const auto& right_region) {
                                return regions_overlap(
                                    left_region, right_region);
                            });
                    });
            }
        }
        // Drivers of disjoint parts are legal: SystemVerilog checks the
        // longest static prefixes (IEEE 1800-2017 6.5) and each VHDL scalar
        // subelement has its own driver (IEEE 1076-2008 14.7.2).
        if (!overlap) {
            continue;
        }
        if (process_drivers.size() == 2
            && process_drivers.front().event_controlled
                != process_drivers.back().event_controlled
            && !process_drivers.front().continuous
            && !process_drivers.back().continuous) {
            continue;
        }
        // A SystemVerilog variable may be written by any number of
        // procedural statements in different processes (IEEE 1800-2017
        // 6.5); only continuous assignments conflict with other drivers.
        if (std::ranges::none_of(process_drivers, [](const auto& driver) {
                return driver.continuous || driver.vhdl;
            })) {
            continue;
        }
        // A VHDL signal with several sources that is not resolved (IEEE
        // 1076-2008 6.4.2.3); a SystemVerilog variable with a continuous
        // assignment and another driver (IEEE 1800-2017 6.5).
        report(
            "FSIM-ELAB-DRV-001",
            std::ranges::any_of(process_drivers,
                [](const auto& driver) { return driver.vhdl; })
                ? "unresolved signal '" + info.name
                    + "' has multiple sources (IEEE 1076-2008 6.4.2.3)"
                : "unresolved variable '" + info.name
                    + "' has multiple process drivers",
            // The object with several sources, where it is declared.
            info.declaration_span);
    }
}

HierarchyBuilder::BindingLookup HierarchyBuilder::binding_for(
    const std::string& path, const BindingPartLanguage language)
{
    if (bindings_.empty()) {
        return { };
    }
    const auto key = support::binding_path_key(path);
    if (!binding_key_prefixes_.contains(key)) {
        return { };
    }
    if (!binding_path_parts_.contains(path)) {
        // The parts after the nearest recorded instance path above are
        // declared in the unit holding this instance statement (its block,
        // generate and instance labels); with none above, the top unit's
        // name is that unit's too. Every instance path above whose folded
        // key is a binding key prefix was recorded before (an instance is
        // bound before its unit's instances are).
        const auto parts = support::split_binding_path(path);
        BindingPathParts recorded { 0U, language };
        for (auto index = parts.size(); index-- > 1U;) {
            const auto start = static_cast<std::size_t>(
                parts[index].data() - path.data());
            if (binding_path_parts_.contains(path.substr(0U, start - 1U))) {
                recorded.start = start;
                break;
            }
        }
        binding_path_parts_.emplace(path, recorded);
    }
    const auto found = bindings_.find(key);
    if (found == bindings_.end()) {
        return { };
    }
    // The candidates are the case variants of this path only (one folded
    // key), so filtering them is no scan of the bindings.
    std::vector<const Binding*> naming;
    for (const auto* const binding : found->second) {
        if (binding_names_path(*binding, path)) {
            naming.push_back(binding);
        }
    }
    if (naming.empty()) {
        return { };
    }
    for (const auto* const binding : naming) {
        used_bindings_.insert(binding);
    }
    if (support::trace_enabled(support::TraceChannel::elab_binding)) {
        std::string names;
        for (const auto* const binding : naming) {
            names += (names.empty() ? "'" : ", '") + binding->instance + "'";
        }
        support::trace(support::TraceChannel::elab_binding,
            "instance path '" + path + "' is named by "
                + std::to_string(naming.size()) + " project binding"
                + (naming.size() == 1U ? " " : "s ") + names
                + (naming.size() == 1U ? std::string { }
                                       : std::string { " (duplicate: none applies)" }));
    }
    if (naming.size() == 1U) {
        return { naming.front(), false };
    }
    if (duplicate_bound_paths_.insert(path).second) {
        std::string spellings;
        for (std::size_t index { }; index < naming.size(); ++index) {
            spellings += index == 0U ? ""
                : index + 1U == naming.size() ? " and "
                                              : ", ";
            spellings += "'" + naming[index]->instance + "'";
        }
        report(
            "FSIM-ELAB-BIND-010",
            "duplicate binding for instance '" + path + "': the bindings "
                + spellings + (naming.size() == 2U ? " both" : " all")
                + " name it",
            { });
    }
    return { nullptr, true };
}

bool HierarchyBuilder::binding_names_path(
    const Binding& binding, const std::string& path) const
{
    const auto written = support::split_binding_path(binding.instance);
    const auto elaborated = support::split_binding_path(path);
    if (written.size() != elaborated.size()) {
        return false;
    }
    for (std::size_t index { }; index < written.size(); ++index) {
        if (written[index] == elaborated[index]) {
            continue;
        }
        // The language of the unit declaring this part: the recorded
        // instance path whose own parts begin at or before it.
        const auto offset = static_cast<std::size_t>(
            elaborated[index].data() - path.data());
        auto holder = binding_path_parts_.find(path);
        while (holder != binding_path_parts_.end() && offset < holder->second.start) {
            holder = binding_path_parts_.find(path.substr(0U, holder->second.start - 1U));
        }
        if (holder == binding_path_parts_.end()
            || !support::binding_path_part_names(written[index], elaborated[index],
                holder->second.language == BindingPartLanguage::vhdl)) {
            return false;
        }
    }
    return true;
}

std::optional<UnitResolutionCandidate>
HierarchyBuilder::compiled_instance_target(
    const std::string_view parent_library,
    const std::string_view name,
    const std::string& path,
    const frontend::SourceSpan source,
    const Binding* const binding,
    std::optional<semantic::CompiledUnitView> linked_target,
    const bool linked_target_authoritative)
{
    if (compiled_ == nullptr) {
        return std::nullopt;
    }
    // elab-binding: the unit the instance binds to, and why.
    const auto trace_target = [&](const std::string& outcome) {
        if (!support::trace_enabled(support::TraceChannel::elab_binding)) {
            return;
        }
        support::trace(support::TraceChannel::elab_binding,
            support::TraceLocation { source.source_name.str(),
                source.begin.line, source.begin.column },
            "instance '" + path + "' naming unit '" + std::string { name }
                + "': " + outcome);
    };
    if (binding != nullptr && binding->target) {
        const auto target = parse_target(*binding->target);
        if (!target) {
            trace_target("the project binding target '" + *binding->target
                + "' is malformed (FSIM-ELAB-BIND-013)");
            report(
                "FSIM-ELAB-BIND-013",
                "malformed binding target '" + *binding->target + "'",
                source);
            return std::nullopt;
        }
        if (target->language == "systemc") {
            trace_target("bound to SystemC target '" + *binding->target
                + "' by the project binding '" + binding->instance + "'");
            return UnitResolutionCandidate {
                binding->target, *binding->target, std::nullopt, nullptr };
        }
        if (target->language == "vhdl" && !target->architecture) {
            trace_target("the project binding target '" + *binding->target
                + "' names no architecture (FSIM-ELAB-BIND-016)");
            report(
                "FSIM-ELAB-BIND-016",
                "an explicit VHDL binding target must name an "
                "architecture, for example vhdl:work.entity(rtl)",
                source);
            return std::nullopt;
        }
        auto selected = choose_bound_unit(*compiled_, *target);
        if (!selected) {
            trace_target("the project binding target '" + *binding->target
                + "' was not found (FSIM-ELAB-BIND-015)");
            report(
                "FSIM-ELAB-BIND-015",
                "binding target '" + *binding->target
                    + "' was not found",
                source);
            return std::nullopt;
        }
        UnitResolutionCandidate result;
        result.identity = unit_identity(*selected);
        trace_target("bound to '" + result.identity + "' by the project binding '"
            + binding->instance + "' -> '" + *binding->target + "'");
        result.compiled_unit = std::move(selected);
        return result;
    }
    const bool linked_systemverilog_unit = linked_target
        && linked_target->systemverilog != nullptr
        && linked_target->vhdl == nullptr
        && (linked_target->systemverilog->kind
                == semantic::sv::UnitKind::module
            || linked_target->systemverilog->kind
                == semantic::sv::UnitKind::interface
            || linked_target->systemverilog->kind
                == semantic::sv::UnitKind::program)
        && !linked_target->systemverilog->external;
    const bool linked_vhdl_unit = linked_target
        && linked_target->vhdl != nullptr
        && linked_target->systemverilog == nullptr
        && linked_target->vhdl->kind
            == semantic::vhdl::UnitKind::architecture;
    if (linked_target_authoritative
        && (linked_systemverilog_unit || linked_vhdl_unit)) {
        UnitResolutionCandidate result;
        result.identity = unit_identity(*linked_target);
        trace_target("bound to '" + result.identity
            + "', the target analysis linked (authoritative)");
        result.compiled_unit = std::move(linked_target);
        return result;
    }

    const auto scope = effective_search_scope(
        parent_library, search_libraries_);
    std::vector<UnitResolutionCandidate> candidates;
    std::vector<std::string> unavailable_libraries;
    for (std::size_t index = 0U; index < scope.size(); ++index) {
        const auto& library = scope[index];
        if (!has_logical_library(
                *compiled_, systemc_candidates_, systemc_libraries_,
                library)) {
            if (index != 0U) {
                unavailable_libraries.push_back(library);
            }
            continue;
        }
        auto resolved = resolve_unit_candidates(
            *compiled_, library, name);
        candidates.insert(
            candidates.end(),
            std::make_move_iterator(resolved.begin()),
            std::make_move_iterator(resolved.end()));
        for (const auto& factory : systemc_candidates_) {
            if (factory.library == library && factory.name == name) {
                candidates.push_back({
                    factory.target,
                    "systemc:" + factory.library + "." + factory.name,
                    std::nullopt,
                    nullptr,
                });
            }
        }
        // The library of the cell containing the instance is searched
        // first (IEEE 1800-2023 33.4.1.5); a cell found there is bound.
        if (index == 0U && !candidates.empty()) {
            break;
        }
    }
    std::stable_sort(
        candidates.begin(), candidates.end(),
        [](const auto& left, const auto& right) {
            return left.identity < right.identity;
        });
    std::string formatted_scope;
    for (const auto& entry : scope) {
        if (!formatted_scope.empty()) {
            formatted_scope += ", ";
        }
        formatted_scope += entry;
    }
    if (!unavailable_libraries.empty()) {
        std::string unavailable;
        for (const auto& entry : unavailable_libraries) {
            if (!unavailable.empty()) {
                unavailable += ", ";
            }
            unavailable += entry;
        }
        trace_target("the search scope [" + formatted_scope
            + "] names unavailable libraries [" + unavailable + "] (FSIM-ELAB-BIND-059)");
        report(
            "FSIM-ELAB-BIND-059",
            "instance '" + path
                + "' queried unavailable logical library/libraries ["
                + unavailable + "] while resolving unit '"
                + std::string { name } + "' in search scope ["
                + formatted_scope + "]",
            source);
        return std::nullopt;
    }
    if (candidates.empty()) {
        trace_target("no candidate in search scope [" + formatted_scope
            + "] (FSIM-ELAB-BIND-012)");
        report(
            "FSIM-ELAB-BIND-012",
            "instance '" + path + "' names unit '"
                + std::string { name }
                + "', which was not found across VHDL, Verilog, "
                  "SystemVerilog, or SystemC in search scope ["
                + formatted_scope + "]; candidates: <none>",
            source);
        return std::nullopt;
    }
    if (candidates.size() != 1U) {
        trace_target(std::to_string(candidates.size()) + " candidates in search scope ["
            + formatted_scope + "]: " + format_resolution_candidates(candidates)
            + " (FSIM-ELAB-BIND-017)");
        report(
            "FSIM-ELAB-BIND-017",
            "instance '" + path + "' names ambiguous unit '"
                + std::string { name } + "' in search scope ["
                + formatted_scope + "]; candidates: "
                + format_resolution_candidates(candidates),
            source);
        return std::nullopt;
    }
    trace_target("bound to '" + candidates.front().identity
        + "', the one candidate in search scope [" + formatted_scope + "]"
        + (linked_target ? " (analysis linked a target, not authoritatively)"
                         : std::string { }));
    return candidates.front();
}

} // namespace fsim::elaboration
