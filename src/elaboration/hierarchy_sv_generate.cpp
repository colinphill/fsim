// SPDX-License-Identifier: Apache-2.0
#include "specialization_cache.hpp"
#include "hierarchy_sv_constant_evaluator.hpp"
#include "hierarchy_sv_generate_internal.hpp"
#include "hierarchy_sv_parameters_internal.hpp"
#include "hierarchy_sv_type_layout_internal.hpp"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <string>
#include <unordered_set>
#include <utility>

namespace fsim::elaboration::hierarchy_sv_generate_detail {
namespace {

    std::string generated_path(
        const std::string_view parent,
        const std::string_view local)
    {
        if (parent.empty()) {
            return std::string { local };
        }
        if (local.empty()) {
            return std::string { parent };
        }
        return std::string { parent } + "." + std::string { local };
    }

}

CollectionResult collect_occurrences(
    const semantic::sv::Unit& unit,
    const std::string_view parent_path,
    const semantic::SpecializedHirUnit& specialization)
{
    CollectionResult result;
    const auto fail = [&](
                          std::string code,
                          std::string message,
                          const semantic::SourceSpanId source) {
        result.diagnostic = Diagnostic {
            std::move(code), std::move(message), source
        };
    };
    const auto generate_subtree_selected = [&](const auto& self,
                                               const semantic::sv::GenerateRegion& generate,
                                               const semantic::SpecializedHirUnit& selected_specialization) -> bool {
        const auto selected = selected_specialization.selected_generates();
        if (std::ranges::find(selected, generate.declaration)
            != selected.end()) {
            return true;
        }
        return std::ranges::any_of(generate.nested,
            [&](const auto& nested) {
                return self(self, nested, selected_specialization);
            });
    };
    const auto collect_generate_occurrences = [&](const auto& self,
                                                  const semantic::sv::GenerateRegion& generate,
                                                  const std::string& current_path,
                                                  const semantic::SpecializedHirUnit& parent_specialization,
                                                  const std::optional<std::size_t> parent_index,
                                                  const std::string_view shared_label)
        -> bool {
        using Kind = semantic::sv::GenerateKind;
        // A failure points at the generate construct when it has a span.
        const auto generate_source = generate.source.valid()
            ? generate.source : unit.source;
        if (generate.kind == Kind::iterative) {
            if (std::ranges::any_of(
                    parent_specialization.specialization()
                        .hierarchy_identities,
                    [&](const auto& hierarchy_identity) {
                        return hierarchy_identity.name == generate.iterator;
                    })) {
                fail(
                    "FSIM-ELAB-GEN-007",
                    "nested loop-generate variable '"
                        + generate.iterator
                        + "' shadows an enclosing hierarchy identity",
                    generate_source);
                return false;
            }
            if (generate.iterator.empty() || !generate.initial
                || !generate.condition || !generate.iteration) {
                fail(
                    "FSIM-ELAB-GEN-002",
                    "compiled loop-generate has incomplete iteration "
                    "metadata",
                    generate_source);
                return false;
            }
            const auto initial
                = parent_specialization.evaluate_integral_expression(
                    *generate.initial);
            if (!initial) {
                fail(
                    "FSIM-ELAB-GEN-002",
                    "cannot evaluate compiled loop-generate initial "
                    "value",
                    generate_source);
                return false;
            }
            std::int64_t value = *initial;
            std::unordered_set<std::int64_t> visited;
            constexpr std::size_t maximum_iterations = 1'000'000U;
            for (std::size_t count = 0U;; ++count) {
                auto identities = parent_specialization
                                      .specialization()
                                      .hierarchy_identities;
                identities.push_back(
                    { generate.iterator, std::to_string(value) });
                auto occurrence_specialization
                    = derive_occurrence_specialization(
                        parent_specialization, identities);
                const auto condition = occurrence_specialization
                                           .evaluate_integral_expression(
                                               *generate.condition);
                if (!condition) {
                    fail(
                        "FSIM-ELAB-GEN-003",
                        "cannot evaluate compiled loop-generate "
                        "condition",
                        generate_source);
                    return false;
                }
                if (*condition == 0) {
                    break;
                }
                if (!visited.insert(value).second) {
                    fail(
                        "FSIM-ELAB-GEN-014",
                        "compiled loop-generate revisits genvar value '"
                            + std::to_string(value) + "'",
                        generate_source);
                    return false;
                }
                if (count == maximum_iterations) {
                    fail(
                        "FSIM-ELAB-GEN-004",
                        "compiled loop-generate exceeds the bounded "
                        "1,000,000-iteration elaboration limit",
                        generate_source);
                    return false;
                }
                const auto local_path = generate.label + "["
                    + std::to_string(value) + "]";
                const auto occurrence_path
                    = generated_path(current_path, local_path);
                auto shared = std::make_shared<const semantic::SpecializedHirUnit>(
                    std::move(occurrence_specialization));
                result.occurrences.push_back({ &generate, occurrence_path, shared,
                    static_cast<std::int64_t>(value), current_path,
                    parent_index, generate.label, true });
                const auto iteration_index = result.occurrences.size() - 1U;
                for (const auto& nested : generate.nested) {
                    if (!self(self, nested, occurrence_path, *shared,
                            iteration_index, std::string_view { })) {
                        return false;
                    }
                }
                const auto next = shared->evaluate_integral_expression(
                    *generate.iteration);
                if (!next) {
                    fail(
                        "FSIM-ELAB-GEN-005",
                        "cannot evaluate compiled loop-generate "
                        "iteration",
                        generate_source);
                    return false;
                }
                if (*next == value) {
                    fail(
                        "FSIM-ELAB-GEN-006",
                        "compiled loop-generate iteration does not "
                        "advance",
                        generate_source);
                    return false;
                }
                value = *next;
            }
            return true;
        }

        if (generate.kind == Kind::conditional) {
            const auto constant = generate.condition
                ? parent_specialization
                      .evaluate_systemverilog_condition_truth(
                          *generate.condition)
                : std::nullopt;
            if (!constant) {
                fail(
                    "FSIM-ELAB-GEN-001",
                    "cannot evaluate compiled conditional-generate "
                    "condition as an elaboration-time constant",
                    generate.source);
                return false;
            }
        }

        // `case (type(x))`: every choice is a type operator, and choices may
        // not repeat a type (IEEE 1800-2017 6.23, 27.5).
        const auto type_selector = generate.kind == Kind::selection
                && generate.condition
            ? parent_specialization.systemverilog_type_identity(
                  *generate.condition)
            : std::nullopt;
        if (type_selector) {
            std::unordered_set<std::string> type_choices;
            for (const auto& alternative : generate.alternatives) {
                if (alternative.is_default) {
                    continue;
                }
                for (const auto& choice : alternative.choices) {
                    const auto type = choice.right
                        ? std::optional<std::string> { }
                        : parent_specialization.systemverilog_type_identity(
                              choice.left);
                    if (!type) {
                        fail(
                            "FSIM-ELAB-GEN-009",
                            "cannot evaluate compiled case-generate "
                            "choice as an elaboration-time constant",
                            choice.source);
                        return false;
                    }
                    if (!type_choices.insert(*type).second) {
                        fail(
                            "FSIM-ELAB-GEN-010",
                            "compiled case-generate choices overlap",
                            choice.source);
                        return false;
                    }
                }
            }
        } else if (generate.kind == Kind::selection) {
            const auto selector_integral = generate.condition
                ? parent_specialization.evaluate_integral_expression(
                      *generate.condition)
                : std::nullopt;
            const auto selector_bits
                = generate.condition && !selector_integral
                ? parent_specialization
                      .evaluate_systemverilog_bits_expression(
                          *generate.condition)
                : std::nullopt;
            const auto selector_string
                = generate.condition && !selector_integral
                    && !selector_bits
                ? parent_specialization.evaluate_string_expression(
                      *generate.condition)
                : std::nullopt;
            if (!selector_integral && !selector_bits
                && !selector_string) {
                fail(
                    "FSIM-ELAB-GEN-008",
                    "cannot evaluate compiled case-generate selector as "
                    "an elaboration-time constant",
                    generate.source);
                return false;
            }

            std::vector<std::pair<std::int64_t, std::int64_t>>
                integral_choices;
            std::unordered_set<std::string> bit_choices;
            std::unordered_set<std::string> string_choices;
            for (const auto& alternative : generate.alternatives) {
                if (alternative.is_default) {
                    continue;
                }
                for (const auto& choice : alternative.choices) {
                    const auto left_integral
                        = parent_specialization
                              .evaluate_integral_expression(choice.left);
                    const auto left_bits = !left_integral
                        ? parent_specialization
                              .evaluate_systemverilog_bits_expression(
                                  choice.left)
                        : std::nullopt;
                    const auto left_string = !left_integral && !left_bits
                        ? parent_specialization
                              .evaluate_string_expression(choice.left)
                        : std::nullopt;
                    const auto right_integral = choice.right
                        ? parent_specialization
                              .evaluate_integral_expression(*choice.right)
                        : left_integral;
                    const auto right_bits
                        = choice.right && !right_integral
                        ? parent_specialization
                              .evaluate_systemverilog_bits_expression(
                                  *choice.right)
                        : left_bits;
                    const auto right_string
                        = choice.right && !right_integral && !right_bits
                        ? parent_specialization
                              .evaluate_string_expression(*choice.right)
                        : left_string;
                    const bool integral_range
                        = left_integral && right_integral;
                    const bool bit_value = !choice.right && left_bits;
                    const bool string_value
                        = !choice.right && left_string;
                    if (!integral_range && !bit_value && !string_value) {
                        fail(
                            "FSIM-ELAB-GEN-009",
                            "cannot evaluate compiled case-generate "
                            "choice as an elaboration-time constant",
                            choice.source);
                        return false;
                    }
                    bool overlaps { };
                    if (integral_range) {
                        const auto low = std::min(
                            *left_integral, *right_integral);
                        const auto high = std::max(
                            *left_integral, *right_integral);
                        overlaps = std::ranges::any_of(
                            integral_choices,
                            [&](const auto& previous) {
                                return low <= previous.second
                                    && previous.first <= high;
                            });
                        integral_choices.emplace_back(low, high);
                    } else if (bit_value) {
                        overlaps
                            = !bit_choices.insert(*left_bits).second;
                    } else {
                        overlaps
                            = !string_choices.insert(*left_string).second;
                    }
                    if (overlaps) {
                        fail(
                            "FSIM-ELAB-GEN-010",
                            "compiled case-generate choices overlap",
                            choice.source);
                        return false;
                    }
                }
            }
        }

        const auto selected = parent_specialization.selected_generates();
        const bool active = std::ranges::find(
                                selected, generate.declaration)
            != selected.end();
        auto nested_parent = current_path;
        auto nested_parent_index = parent_index;
        if (active) {
            // The selected region's label is always its own hierarchy
            // name. alternative_label names the sibling else branch and is
            // only used while selecting that nested region. An unnamed
            // `else` or case item that only holds a directly nested
            // generate construct adds no scope (IEEE 1800-2017 27.5).
            const bool transparent
                = (generate.label.ends_with(".else")
                      || generate.label.ends_with(".alternative"))
                && generate.declarations.empty()
                && generate.instances.empty()
                && generate.processes.empty()
                && generate.concurrent_statements.empty();
            nested_parent = generated_path(
                current_path, transparent ? "" : generate.label);
            // An `else` region named like its `if` region has no label of
            // its own (it shares the `if` region's scope) but the same name
            // (27.5; gate BE 46-BE).
            // A region with no name segment (a bare `generate` region,
            // IEEE 1800-2023 27.3) adds no scope either.
            auto occurrence_name = transparent ? std::string { }
                : generate.label.empty() ? std::string { shared_label }
                                         : generate.label;
            const bool adds_scope = !occurrence_name.empty();
            result.occurrences.push_back({ &generate, nested_parent,
                std::make_shared<const semantic::SpecializedHirUnit>(
                    parent_specialization),
                0, current_path, parent_index,
                std::move(occurrence_name), adds_scope });
            nested_parent_index = result.occurrences.size() - 1U;
        }
        for (const auto& nested : generate.nested) {
            const bool same_alternative
                = nested.alternative_discriminator
                == generate.alternative_discriminator;
            if (!(active && same_alternative)
                && !generate_subtree_selected(
                    generate_subtree_selected, nested,
                    parent_specialization)) {
                continue;
            }
            // An `else` region named like its `if` region shares its scope
            // and its name (IEEE 1800-2017 27.5).
            const bool shares_name = !active && nested.label.empty()
                && nested.scope == generate.scope;
            const auto child_parent = shares_name
                ? generated_path(current_path, generate.label)
                : nested_parent;
            if (!self(self, nested, child_parent,
                    parent_specialization, nested_parent_index,
                    shares_name ? std::string_view { generate.label }
                                : std::string_view { })) {
                return false;
            }
        }
        return true;
    };

    for (const auto& generate : unit.generates) {
        if (!collect_generate_occurrences(
                collect_generate_occurrences, generate,
                std::string { parent_path }, specialization, std::nullopt,
                std::string_view { })) {
            return result;
        }
    }
    return result;
}

ValidationResult validate_generated_constant(
    const Occurrence& occurrence,
    const semantic::DeclarationId declaration_id)
{
    const auto fail = [](
                          std::string code,
                          std::string message,
                          const semantic::SourceSpanId source) {
        return ValidationResult {
            Diagnostic {
                std::move(code), std::move(message), source }
        };
    };

    const auto declaration = occurrence.specialization->find_declaration(
        declaration_id);
    if (!declaration || declaration->systemverilog == nullptr) {
        return fail(
            "FSIM-ELAB-HIR-001",
            "generated declaration in '" + occurrence.path
                + "' has no SystemVerilog HIR record",
            occurrence.region->source);
    }

    const auto& record = *declaration->systemverilog;
    using Form = semantic::sv::DeclarationForm;
    if ((record.form != Form::parameter
            && record.form != Form::local_parameter)
        || !record.initializer) {
        return { };
    }

    const auto description = "generated parameter '" + record.name + "'";
    if (hierarchy_sv_parameters_detail::
            compiled_systemverilog_string_declaration(
                *occurrence.specialization, record)) {
        if (occurrence.specialization->evaluate_string_declaration(
                declaration_id)) {
            return { };
        }
        return fail(
            "FSIM-ELAB-GEN-011",
            "cannot evaluate " + description
                + " in its declaration-order environment",
            record.source);
    }

    if (record.type) {
        const auto width
            = hierarchy_sv_type_layout_detail::
                systemverilog_declaration_width(
                    *occurrence.specialization, record);
        if (!width
            || *width
                > static_cast<std::size_t>(
                    hir_systemverilog_maximum_constant_width)) {
            return fail(
                "FSIM-ELAB-GEN-012",
                description
                    + " exceeds the configured constant materialization "
                      "width",
                record.source);
        }
    }

    const auto scalar_applicable
        = (record.type
              && hir_systemverilog_declared_scalar_kind(
                      *occurrence.specialization, *record.type, record.scope)
                  != frontend::SystemVerilogScalarKind::None)
        || hir_systemverilog_scalar_expression_applicable(
            *occurrence.specialization, *record.initializer);
    std::string error;
    if (scalar_applicable) {
        if (evaluate_hir_systemverilog_declaration_value(
                *occurrence.specialization, declaration_id, error)) {
            return { };
        }
        return fail(
            "FSIM-ELAB-GEN-011",
            "cannot evaluate " + description + ": " + error,
            record.source);
    }

    auto constant = evaluate_hir_systemverilog_constant(
        *occurrence.specialization, *record.initializer, error);
    if (!constant) {
        return fail(
            "FSIM-ELAB-GEN-011",
            "cannot evaluate " + description + ": " + error,
            record.source);
    }
    if (record.type
        && hir_systemverilog_explicit_integral_type(*record.type)
        && !convert_hir_systemverilog_constant(
            std::move(*constant), *record.type, error,
            occurrence.specialization.get())) {
        return fail(
            "FSIM-ELAB-GEN-012",
            description + " cannot be converted: " + error,
            record.source);
    }

    return { };
}

} // namespace fsim::elaboration::hierarchy_sv_generate_detail
