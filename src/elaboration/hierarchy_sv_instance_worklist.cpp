// SPDX-License-Identifier: Apache-2.0
#include "elaboration_targets.hpp"
#include "hierarchy_builder_internal.hpp"

#include <algorithm>
#include <string>
#include <string_view>
#include <utility>

namespace fsim::elaboration {

HierarchyBuilder::CompiledSystemVerilogBindCollectionResult
HierarchyBuilder::collect_compiled_systemverilog_bound_instances(
    const semantic::sv::Unit& unit,
    const std::string& path)
{
    CompiledSystemVerilogBindCollectionResult result;
    const auto library_name = [](const semantic::sv::Unit& value) {
        return value.library.empty()
            ? std::string_view { "work" }
            : std::string_view { value.library };
    };
    const auto selectable = [](const semantic::sv::Unit& value) {
        return value.kind == semantic::sv::UnitKind::module
            && !value.external;
    };

    auto logical_path = path;
    if (active_compiled_systemverilog_configuration_ != nullptr
        && active_compiled_systemverilog_configuration_->configuration
        && !active_compiled_systemverilog_configuration_
            ->configuration->designs.empty()) {
        logical_path
            = active_compiled_systemverilog_configuration_cell_;
        if (path.size()
                > active_compiled_systemverilog_configuration_root_.size()
            && path.starts_with(
                active_compiled_systemverilog_configuration_root_)) {
            logical_path += path.substr(
                active_compiled_systemverilog_configuration_root_.size());
        }
    }
    // BD2 E1 R2c: a bind can match only if its target spelling is `path`,
    // `logical_path` or the unit's name (see the checks below), so only
    // those binds are visited, in stack order, with the old tests.
    std::vector<std::size_t> bind_positions;
    for (const auto spelling : { std::string_view { path },
             std::string_view { logical_path }, std::string_view { unit.name } }) {
        if (const auto* const positions
            = active_compiled_systemverilog_binds_.positions_with_spelling(
                spelling);
            positions != nullptr) {
            bind_positions.insert(
                bind_positions.end(), positions->begin(), positions->end());
        }
    }
    std::ranges::sort(bind_positions);
    bind_positions.erase(
        std::unique(bind_positions.begin(), bind_positions.end()),
        bind_positions.end());
    if (semantic::detail::verify_lookup_shadow()) {
        // BD2 E2 shadow (verify only): the 2ca63ec8 walk over every active
        // bind. A bind whose target spelling is none of path, logical_path or
        // the unit's name is skipped by the old tests (instance_target and
        // scope_target are both false), so the binds the old loop went on to
        // process are exactly those with such a spelling.
        std::vector<std::size_t> old_positions;
        for (std::size_t position { };
             position < active_compiled_systemverilog_binds_.size();
             ++position) {
            const auto& active_bind
                = active_compiled_systemverilog_binds_[position];
            if (active_bind.directive == nullptr) {
                continue;
            }
            const std::string_view spelling {
                active_bind.directive->target.spelling
            };
            if (spelling == path || spelling == logical_path
                || spelling == unit.name) {
                old_positions.push_back(position);
            }
        }
        if (old_positions != bind_positions) {
            semantic::detail::lookup_shadow_mismatch(
                "hierarchy_sv_instance_worklist.cpp:collect_compiled_"
                "systemverilog_bound_instances: active binds by target "
                "spelling");
        }
    }
    for (const auto bind_position : bind_positions) {
        const auto& active_bind = active_compiled_systemverilog_binds_[bind_position];
        if (active_bind.directive == nullptr) {
            continue;
        }
        const auto& bind = *active_bind.directive;
        const bool instance_target = bind.target.spelling == path
            || bind.target.spelling == logical_path;
        auto scope_target = bind.target.spelling == unit.name;
        const bool systemverilog_2023_bind
            = active_bind.owner != nullptr
            && active_bind.owner->standard == "2023";
        if (!instance_target && scope_target
            && systemverilog_2023_bind) {
            auto selected_library = std::string {
                library_name(*active_bind.owner)
            };
            auto selected_cell = bind.target.spelling;
            const auto* configuration
                = active_compiled_systemverilog_configuration_;
            if (configuration != nullptr
                && configuration->configuration
                && !configuration->configuration->designs.empty()) {
                const auto& declaration
                    = *configuration->configuration;
                const semantic::sv::ConfigurationRule* selected_rule
                    = nullptr;
                for (const auto& rule : declaration.rules) {
                    if (rule.kind
                        != semantic::sv::ConfigurationRuleKind::cell) {
                        continue;
                    }
                    const auto separator = rule.selector.rfind('.');
                    const auto rule_library
                        = separator == std::string::npos
                        ? std::string_view { }
                        : std::string_view { rule.selector }.substr(
                              0U, separator);
                    const auto rule_cell
                        = separator == std::string::npos
                        ? std::string_view { rule.selector }
                        : std::string_view { rule.selector }.substr(
                              separator + 1U);
                    if (rule_cell == bind.target.spelling
                        && (rule_library.empty()
                            || rule_library == selected_library)) {
                        selected_rule = &rule;
                        break;
                    }
                }
                const auto select_from_liblist
                    = [&](const auto& libraries) {
                          for (const auto& library : libraries) {
                              const auto selected
                                  = elaboration_detail::
                                      find_exact_systemverilog_cell(
                                          *compiled_, library,
                                          bind.target.spelling);
                              if (selected.unit && !selected.ambiguous) {
                                  selected_library = library;
                                  selected_cell = bind.target.spelling;
                                  return;
                              }
                          }
                          if (!libraries.empty()) {
                              selected_library = libraries.front();
                              selected_cell = bind.target.spelling;
                          }
                      };
                if (selected_rule != nullptr
                    && selected_rule->selection
                        == semantic::sv::ConfigurationSelectionKind::use) {
                    selected_library
                        = selected_rule->use_library.empty()
                        ? std::string { library_name(*configuration) }
                        : selected_rule->use_library;
                    selected_cell = selected_rule->use_cell;
                    if (selected_rule->use_configuration) {
                        auto selected_configuration
                            = selected_rule->target
                            ? compiled_->find_unit(*selected_rule->target)
                            : std::optional<
                                  semantic::CompiledUnitView> { };
                        if (selected_configuration
                            && selected_configuration->systemverilog
                                != nullptr
                            && selected_configuration->systemverilog
                                ->configuration
                            && selected_configuration->systemverilog
                                    ->configuration->designs.size()
                                == 1U) {
                            const auto& design
                                = selected_configuration->systemverilog
                                      ->configuration->designs.front();
                            selected_library = design.library.empty()
                                ? std::string {
                                      library_name(
                                          *selected_configuration
                                              ->systemverilog)
                                  }
                                : design.library;
                            selected_cell = design.cell;
                        }
                    }
                } else if (selected_rule != nullptr) {
                    select_from_liblist(selected_rule->liblist);
                } else {
                    select_from_liblist(declaration.default_liblist);
                }
            }
            scope_target = selectable(unit)
                && library_name(unit) == selected_library
                && unit.name == selected_cell;
        }
        if (!instance_target && !scope_target) {
            continue;
        }
        for (const auto bound_instance : bind.instances) {
            const auto instance = compiled_->find_instance(bound_instance);
            if (!instance || instance->systemverilog == nullptr) {
                result.diagnostic = CompiledSystemVerilogBindDiagnostic {
                    "FSIM-ELAB-HIR-001",
                    "compiled bind directive contains no "
                    "SystemVerilog instance record",
                    bind.source,
                };
                return result;
            }
            result.instances.push_back({ *instance, systemverilog_2023_bind });
        }
    }
    return result;
}

std::vector<std::int64_t> HierarchyBuilder::compiled_instance_array_indices(
    const semantic::sv::Instance& instance,
    const semantic::SpecializedHirUnit& specialization)
{
    if (!instance.array_indices.empty()
        || !instance.array_left || !instance.array_right) {
        return instance.array_indices;
    }
    const auto left = specialization.evaluate_integral_expression(
        *instance.array_left);
    const auto right = specialization.evaluate_integral_expression(
        *instance.array_right);
    if (!left || !right
        || (*left > *right ? *left - *right : *right - *left)
            >= std::int64_t { 1 } << 20) {
        auto span = compiled_source_span(*compiled_, instance.source);
        report("FSIM-SV-SEM-120",
            "instance-array bounds of '" + instance.name
                + "' must be constant integers",
            std::move(span));
        return { };
    }
    std::vector<std::int64_t> indices;
    for (auto index = *left;; index += *left >= *right ? -1 : 1) {
        indices.push_back(index);
        if (index == *right) {
            break;
        }
    }
    return indices;
}

std::vector<std::vector<std::int64_t>>
HierarchyBuilder::compiled_instance_outer_indices(
    const semantic::sv::Instance& instance,
    const semantic::SpecializedHirUnit& specialization)
{
    // Every combination of a multidimensional array's leading indices,
    // outermost first (IEEE 1800-2017 23.3.2).
    std::vector<std::vector<std::int64_t>> combinations { { } };
    for (const auto& [left_id, right_id] : instance.outer_array_ranges) {
        const auto left = specialization.evaluate_integral_expression(left_id);
        const auto right
            = specialization.evaluate_integral_expression(right_id);
        if (!left || !right
            || (*left > *right ? *left - *right : *right - *left)
                >= std::int64_t { 1 } << 16) {
            report("FSIM-SV-SEM-120",
                "instance-array bounds of '" + instance.name
                    + "' must be constant integers",
                compiled_source_span(*compiled_, instance.source));
            return { { } };
        }
        std::vector<std::vector<std::int64_t>> expanded;
        for (const auto& prefix : combinations) {
            for (auto index = *left;; index += *left >= *right ? -1 : 1) {
                auto combination = prefix;
                combination.push_back(index);
                expanded.push_back(std::move(combination));
                if (index == *right) {
                    break;
                }
            }
        }
        combinations = std::move(expanded);
    }
    return combinations;
}

HierarchyBuilder::CompiledSystemVerilogInstanceWorklistResult
HierarchyBuilder::collect_compiled_systemverilog_instance_materializations(
    const semantic::sv::Unit& unit,
    const SystemVerilogHirMaterialization& root_materialization,
    const std::vector<hierarchy_sv_generate_detail::Occurrence>&
        generate_occurrences,
    const std::vector<SystemVerilogHirMaterialization>&
        generated_materializations,
    const std::string& path)
{
    CompiledSystemVerilogInstanceWorklistResult result;
    const auto& specialization = *root_materialization.specialization;
    const auto append_instance = [&](
                                     const semantic::InstanceId id,
                                     const semantic::SpecializedHirUnit& working_specialization,
                                     const SignalMap& working_signals,
                                     const ReadOnlySignalSet& working_read_only_signals,
                                     const StringMap& working_strings,
                                     const ReadOnlyStringSet& working_read_only_strings,
                                     const ContainerMap& working_containers,
                                     const ReadOnlyContainerSet& working_read_only_containers,
                                     const std::string_view working_path,
                                     const bool generated,
                                     const bool bound) {
        if (const auto instance
            = working_specialization.find_instance(id)) {
            auto type_owner_contexts
                = root_materialization.type_owner_contexts;
            type_owner_contexts.push_back(&working_specialization);
            const auto array_indices = instance->systemverilog != nullptr
                ? compiled_instance_array_indices(
                      *instance->systemverilog, working_specialization)
                : std::vector<std::int64_t> { };
            const auto outer_combinations = instance->systemverilog != nullptr
                ? compiled_instance_outer_indices(
                      *instance->systemverilog, working_specialization)
                : std::vector<std::vector<std::int64_t>> { { } };
            if (!array_indices.empty()) {
                for (const auto& outer : outer_combinations) {
                for (const auto index : array_indices) {
                    result.instances.push_back({
                        *instance,
                        &working_specialization,
                        &working_signals,
                        &working_read_only_signals,
                        &working_strings,
                        &working_read_only_strings,
                        &working_containers,
                        &working_read_only_containers,
                        working_path,
                        generated,
                        bound,
                        false,
                        index,
                        outer,
                        type_owner_contexts,
                    });
                }
                }
            } else {
                result.instances.push_back({
                    *instance,
                    &working_specialization,
                    &working_signals,
                    &working_read_only_signals,
                    &working_strings,
                    &working_read_only_strings,
                    &working_containers,
                    &working_read_only_containers,
                    working_path,
                    generated,
                    bound,
                    false,
                    std::nullopt,
                    { },
                    type_owner_contexts,
                });
            }
        }
    };
    for (const auto instance : unit.instances) {
        append_instance(
            instance,
            specialization,
            root_materialization.signals,
            root_materialization.read_only_signals,
            root_materialization.string_objects,
            root_materialization.read_only_strings,
            root_materialization.container_objects,
            root_materialization.read_only_containers,
            path,
            false,
            false);
    }
    for (std::size_t index = 0U;
        index < generate_occurrences.size(); ++index) {
        const auto& occurrence = generate_occurrences[index];
        const auto& materialization = generated_materializations[index];
        for (const auto instance : occurrence.region->instances) {
            append_instance(
                instance,
                *occurrence.specialization,
                materialization.signals,
                materialization.read_only_signals,
                materialization.string_objects,
                materialization.read_only_strings,
                materialization.container_objects,
                materialization.read_only_containers,
                occurrence.path,
                true,
                false);
        }
    }
    auto bound_instances
        = collect_compiled_systemverilog_bound_instances(unit, path);
    if (bound_instances.diagnostic) {
        result.diagnostic = std::move(bound_instances.diagnostic);
        return result;
    }
    for (const auto& bound : bound_instances.instances) {
        auto type_owner_contexts
            = root_materialization.type_owner_contexts;
        type_owner_contexts.push_back(&specialization);
        // A bound instance array has one occurrence per element (23.11).
        const auto array_indices = bound.instance.systemverilog != nullptr
            ? compiled_instance_array_indices(
                  *bound.instance.systemverilog, specialization)
            : std::vector<std::int64_t> { };
        std::vector<std::optional<std::int64_t>> occurrences;
        if (array_indices.empty()) {
            occurrences.emplace_back();
        }
        for (const auto index : array_indices) {
            occurrences.emplace_back(index);
        }
        for (const auto& occurrence : occurrences) {
            result.instances.push_back({
                bound.instance,
                &specialization,
                &root_materialization.signals,
                &root_materialization.read_only_signals,
                &root_materialization.string_objects,
                &root_materialization.read_only_strings,
                &root_materialization.container_objects,
                &root_materialization.read_only_containers,
                path,
                false,
                true,
                bound.systemverilog_2023_bound,
                occurrence,
                { },
                type_owner_contexts,
            });
        }
    }
    return result;
}

} // namespace fsim::elaboration
