// SPDX-License-Identifier: Apache-2.0
#include "fsim/semantic/compiled_design_specialization.hpp"

#include <algorithm>
#include <cctype>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <set>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace fsim::semantic {
namespace {


std::string append_path(
    const std::string_view parent, const std::string_view component)
{
    if (parent.empty()) {
        return std::string { component };
    }
    if (component.empty()) {
        return std::string { parent };
    }
    return std::string { parent } + "." + std::string { component };
}

std::string indexed_component(
    const vhdl::GenerateRegion& region, const std::int64_t value)
{
    return region.label + "[" + std::to_string(value) + "]";
}

SpecializedVhdlGenerateResult failure(
    std::string code, std::string message, const SourceSpanId source)
{
    SpecializedVhdlGenerateResult result;
    result.diagnostic_code = std::move(code);
    result.error = std::move(message);
    result.error_source = source;
    return result;
}

class VhdlGenerateSpecializer final {
public:
    explicit VhdlGenerateSpecializer(const SpecializedHirUnit& unit)
        : unit_ { unit }
    {
    }

    [[nodiscard]] SpecializedVhdlGenerateResult run()
    {
        if (unit_.language() != Language::vhdl) {
            return failure("FSIM-ELAB-HIR-001",
                "VHDL generate occurrence specialization requires a "
                "VHDL HIR unit",
                { });
        }
        const auto selected = unit_.design().find_unit(unit_.unit());
        if (!selected || selected->vhdl == nullptr) {
            return failure("FSIM-ELAB-HIR-001",
                "selected specialization has no VHDL HIR unit", { });
        }
        for (const auto& region : selected->vhdl->generates) {
            if (!specialize(region, std::string_view { },
                    std::span<const SpecializedHirNamedIdentity> { })) {
                return std::move(result_);
            }
        }
        return std::move(result_);
    }

private:
    [[nodiscard]] SpecializedHirUnit working_unit(
        const std::span<const SpecializedHirNamedIdentity> identities) const
    {
        return unit_.with_hierarchy_identities(identities);
    }

    [[nodiscard]] std::optional<std::int64_t> evaluate(
        const ExpressionId expression,
        const std::span<const SpecializedHirNamedIdentity> identities) const
    {
        // A STD_ULOGIC selector or choice compares by its position (IEEE
        // 1076-2019 11.8, 16.7): all nine values, not only '0' and '1'.
        const auto unit = working_unit(identities);
        if (const auto position
            = unit.evaluate_vhdl_position(expression, nullptr)) {
            return position;
        }
        return unit.evaluate_integral_expression(expression);
    }

    [[nodiscard]] std::optional<SpecializedHirVhdlPackedValue>
    evaluate_packed(const ExpressionId expression,
        const std::span<const SpecializedHirNamedIdentity> identities) const
    {
        const auto value = working_unit(identities)
                               .evaluate_vhdl_constant_expression(expression);
        const auto* packed = value
            ? std::get_if<SpecializedHirVhdlPackedValue>(&*value)
            : nullptr;
        return packed != nullptr ? std::optional { *packed } : std::nullopt;
    }

    [[nodiscard]] std::optional<std::string> evaluate_text(
        const ExpressionId expression,
        const std::span<const SpecializedHirNamedIdentity> identities) const
    {
        return working_unit(identities).evaluate_string_expression(
            expression);
    }

    // The position of a character or enumeration literal; a character
    // literal of no user enumeration type is a CHARACTER (IEEE 1076-2019
    // 16.3).
    [[nodiscard]] std::optional<std::int64_t> literal_position(
        const ExpressionId expression_id) const
    {
        const auto expression = unit_.find_expression(expression_id);
        if (!expression || expression->vhdl == nullptr) {
            return std::nullopt;
        }
        const auto& source = *expression->vhdl;
        const auto selected = source.referenced_name
            ? source.referenced_name->selected
            : std::nullopt;
        if (selected) {
            const auto literals
                = unit_.vhdl_enumeration_literals_declared_by(*selected);
            if (!literals.empty()) {
                return static_cast<std::int64_t>(
                    literals.front().type->enumeration_literals
                        [literals.front().position]
                            .ordinal);
            }
        }
        if (source.kind == vhdl::ExpressionKind::logic_literal
            && source.text.size() == 3U && source.text.front() == '\''
            && source.text.back() == '\'') {
            return static_cast<unsigned char>(source.text[1]);
        }
        return std::nullopt;
    }

    // Whether the expression names `name` anywhere within it.
    [[nodiscard]] bool mentions(
        const ExpressionId expression_id, const std::string_view name) const
    {
        const auto expression = unit_.find_expression(expression_id);
        if (!expression || expression->vhdl == nullptr) {
            return true;
        }
        const auto& source = *expression->vhdl;
        return (source.kind == vhdl::ExpressionKind::name
                   && support::equal_ignoring_ascii_case(source.text, name))
            || std::ranges::any_of(source.operands,
                [&](const ExpressionId operand) {
                    return mentions(operand, name);
                });
    }

    // The limit and direction of a loop-generate whose condition compares
    // the parameter with a bound independent of it and whose iteration
    // steps the parameter by one, as a `for` generate parameter is built.
    [[nodiscard]] std::optional<std::pair<std::int64_t, bool>>
    stepped_range_limit(const vhdl::GenerateRegion& region,
        const std::span<const SpecializedHirNamedIdentity> identities) const
    {
        const auto condition = unit_.find_expression(*region.condition);
        const auto iteration = unit_.find_expression(*region.iteration);
        if (!condition || condition->vhdl == nullptr || !iteration
            || iteration->vhdl == nullptr) {
            return std::nullopt;
        }
        const auto& compare = *condition->vhdl;
        const auto& step = *iteration->vhdl;
        const bool descending = compare.text == ">=";
        const auto is_parameter = [&](const ExpressionId operand) {
            const auto expression = unit_.find_expression(operand);
            return expression && expression->vhdl != nullptr
                && expression->vhdl->kind == vhdl::ExpressionKind::name
                && support::equal_ignoring_ascii_case(
                    expression->vhdl->text, region.iterator);
        };
        const auto is_one = [&](const ExpressionId operand) {
            const auto expression = unit_.find_expression(operand);
            return expression && expression->vhdl != nullptr
                && expression->vhdl->kind
                    == vhdl::ExpressionKind::integer_literal
                && expression->vhdl->text == "1";
        };
        if (compare.kind != vhdl::ExpressionKind::binary
            || (compare.text != "<=" && compare.text != ">=")
            || compare.operands.size() != 2U
            || !is_parameter(compare.operands[0])
            || mentions(compare.operands[1], region.iterator)
            || step.kind != vhdl::ExpressionKind::binary
            || step.text != (descending ? "-" : "+")
            || step.operands.size() != 2U || !is_parameter(step.operands[0])
            || !is_one(step.operands[1])) {
            return std::nullopt;
        }
        const auto limit = evaluate(compare.operands[1], identities);
        if (!limit) {
            return std::nullopt;
        }
        return std::pair { *limit, descending };
    }

    [[nodiscard]] bool reject(
        std::string code, std::string message, const SourceSpanId source)
    {
        result_.diagnostic_code = std::move(code);
        result_.error = std::move(message);
        result_.error_source = source;
        return false;
    }

    // The first literal in an expression that analysis marked as fitting
    // several overloads (IEEE 1076-2019 12.5): it has no type, so no value.
    [[nodiscard]] std::optional<SourceSpanId> ambiguous_literal(
        const ExpressionId id) const
    {
        const auto expression = unit_.find_expression(id);
        if (!expression || expression->vhdl == nullptr) {
            return std::nullopt;
        }
        const auto& source = *expression->vhdl;
        if ((source.kind == vhdl::ExpressionKind::logic_literal
                || source.kind == vhdl::ExpressionKind::string_literal)
            && source.ambiguous_literal) {
            return source.source;
        }
        for (const auto operand : source.operands) {
            if (const auto found = ambiguous_literal(operand)) {
                return found;
            }
        }
        return std::nullopt;
    }

    void append_occurrence(const vhdl::GenerateRegion& region,
        std::string relative_path,
        const std::optional<std::int64_t> iteration,
        const std::span<const SpecializedHirNamedIdentity> identities)
    {
        SpecializedVhdlGenerateOccurrence occurrence;
        occurrence.region = &region;
        occurrence.relative_path = std::move(relative_path);
        occurrence.iteration = iteration;
        occurrence.hierarchy_identities.assign(
            identities.begin(), identities.end());
        result_.occurrences.push_back(std::move(occurrence));
    }

    [[nodiscard]] bool specialize_children(
        const std::span<const vhdl::GenerateRegion> children,
        const std::string_view parent_path,
        const std::span<const SpecializedHirNamedIdentity> identities,
        const vhdl::GenerateRegion* excluded = nullptr)
    {
        for (const auto& child : children) {
            if (&child != excluded
                && !specialize(child, parent_path, identities)) {
                return false;
            }
        }
        return true;
    }

    [[nodiscard]] const vhdl::GenerateRegion* else_region(
        const vhdl::GenerateRegion& region) const
    {
        const auto found = std::ranges::find(
            region.nested, true, &vhdl::GenerateRegion::else_branch);
        return found == region.nested.end() ? nullptr : &*found;
    }

    [[nodiscard]] const vhdl::GenerateRegion* alternative_region(
        const vhdl::GenerateRegion& region,
        const vhdl::GenerateRegion::Alternative& alternative) const
    {
        const auto label_of = [&](const vhdl::GenerateRegion::Alternative&
                                      candidate) {
            return candidate.label.empty()
                ? region.label + ".alternative"
                : candidate.label;
        };
        const auto label = label_of(alternative);
        // Unlabeled alternatives share a label; the n-th of them is the
        // n-th nested region with it.
        std::size_t occurrence { };
        for (const auto& candidate : region.alternatives) {
            if (&candidate == &alternative) {
                break;
            }
            if (support::equal_ignoring_ascii_case(
                    label_of(candidate), label)) {
                ++occurrence;
            }
        }
        for (const auto& candidate : region.nested) {
            if (support::equal_ignoring_ascii_case(candidate.label, label)
                && occurrence-- == 0U) {
                return &candidate;
            }
        }
        return nullptr;
    }

    [[nodiscard]] std::optional<bool> choice_matches(
        const vhdl::GenerateRegion::Choice& choice,
        const std::int64_t selector,
        const std::span<const SpecializedHirNamedIdentity> identities,
        const std::optional<TypeId> selector_type,
        std::optional<std::pair<std::int64_t, std::int64_t>>*
            interval = nullptr) const
    {
        const auto choice_value = [&](const ExpressionId expression) {
            const auto candidate = unit_.find_expression(expression);
            std::optional<DeclarationId> choice_declaration;
            if (candidate && candidate->vhdl != nullptr
                && candidate->vhdl->referenced_name) {
                choice_declaration
                    = candidate->vhdl->referenced_name->selected;
            }
            if (!choice_declaration && selector_type && candidate
                && candidate->vhdl != nullptr
                && candidate->vhdl->kind
                    == vhdl::ExpressionKind::name) {
                bool ambiguous { };
                const auto consider = [&](const vhdl::Declaration& value) {
                    if (!support::equal_ignoring_ascii_case(
                            value.name, candidate->vhdl->text)) {
                        return;
                    }
                    if (choice_declaration
                        && *choice_declaration != value.id) {
                        ambiguous = true;
                        return;
                    }
                    choice_declaration = value.id;
                };
                const auto shadow_initial_choice = choice_declaration;
                const bool shadow_initial_ambiguous = ambiguous;
                // BD2 E1 R1c: the design's declarations spelled like the
                // choice ignoring case (hub index, table order).
                for (const auto value_id :
                    unit_.design().vhdl_declarations_named_ignoring_case(
                        candidate->vhdl->text)) {
                    if (const auto* value
                        = unit_.design().vhdl_hir.find_declaration(value_id)) {
                        consider(*value);
                    }
                }
                if (semantic::detail::verify_lookup_shadow()) {
                    // BD2 E2 shadow (verify only): the 2ca63ec8 loop over
                    // the design's declarations, from the same start state.
                    const auto new_choice = choice_declaration;
                    const bool new_ambiguous = ambiguous;
                    choice_declaration = shadow_initial_choice;
                    ambiguous = shadow_initial_ambiguous;
                    for (const auto& value :
                        unit_.design().vhdl_hir.declarations()) {
                        consider(value);
                    }
                    if (choice_declaration != new_choice
                        || ambiguous != new_ambiguous) {
                        semantic::detail::lookup_shadow_mismatch(
                            "compiled_design_specialization_vhdl_generate.cpp:"
                            "choice_matches: declarations named like the "
                            "choice");
                    }
                    choice_declaration = new_choice;
                    ambiguous = new_ambiguous;
                }
                // The specialization's own declarations (its overlay, one
                // unit's worth, not design-sized).
                for (const auto& value : unit_.vhdl_declarations()) {
                    consider(value);
                }
                if (ambiguous) {
                    return std::optional<std::int64_t> { };
                }
            }
            if (selector_type && choice_declaration) {
                const auto declaration = unit_.find_declaration(
                    *choice_declaration);
                if (declaration && declaration->vhdl != nullptr
                    && declaration->vhdl->subtype
                    && declaration->vhdl->subtype->type_mark.target.valid()
                    && declaration->vhdl->subtype->type_mark.target
                        != *selector_type) {
                    return std::optional<std::int64_t> { };
                }
            }
            if (const auto value = evaluate(expression, identities)) {
                return value;
            }
            if (!selector_type) {
                return std::optional<std::int64_t> { };
            }
            if (!candidate || candidate->vhdl == nullptr
                || (candidate->vhdl->kind
                        != vhdl::ExpressionKind::name
                    && candidate->vhdl->kind
                        != vhdl::ExpressionKind::logic_literal)) {
                return std::optional<std::int64_t> { };
            }
            const auto spelling
                = std::string_view { candidate->vhdl->text };
            const auto matches = [&](const std::string_view literal) {
                return spelling.starts_with('\'')
                    ? spelling == literal
                    : support::equal_ignoring_ascii_case(spelling, literal);
            };
            std::set<TypeId> visiting;
            const auto resolve = [&](const auto& self,
                                     const TypeId type_id)
                -> std::optional<std::int64_t> {
                if (!type_id.valid()
                    || !visiting.insert(type_id).second) {
                    return std::nullopt;
                }
                const auto type = unit_.find_type(type_id);
                if (!type || type->vhdl == nullptr) {
                    return std::nullopt;
                }
                const auto literal = std::ranges::find_if(
                    type->vhdl->enumeration_literals,
                    [&](const vhdl::EnumerationLiteral& value) {
                        return matches(value.spelling);
                    });
                if (literal
                    != type->vhdl->enumeration_literals.end()) {
                    return static_cast<std::int64_t>(literal->ordinal);
                }
                return type->vhdl->base.type_mark.target.valid()
                    ? self(self, type->vhdl->base.type_mark.target)
                    : std::nullopt;
            };
            return resolve(resolve, *selector_type);
        };
        const auto left = choice_value(choice.left);
        if (!left) {
            return std::nullopt;
        }
        auto right = left;
        if (choice.right) {
            right = choice_value(*choice.right);
            if (!right) {
                return std::nullopt;
            }
            const bool empty = choice.descending
                ? *left < *right
                : *left > *right;
            if (empty) {
                return false;
            }
        }
        const auto low = std::min(*left, *right);
        const auto high = std::max(*left, *right);
        if (interval != nullptr) {
            *interval = std::pair { low, high };
        }
        return low <= selector && selector <= high;
    }

    [[nodiscard]] bool specialize_iterative(
        const vhdl::GenerateRegion& region,
        const std::string_view parent_path,
        const std::span<const SpecializedHirNamedIdentity> identities)
    {
        if (region.iterator.empty() || !region.initial
            || !region.condition || !region.iteration) {
            return reject("FSIM-ELAB-GEN-002",
                "compiled VHDL loop-generate has an incomplete iteration "
                "record",
                region.source);
        }
        if (std::ranges::any_of(identities, [&](const auto& identity) {
                return support::equal_ignoring_ascii_case(
                    identity.name, region.iterator);
            })) {
            return reject("FSIM-ELAB-GEN-007",
                "nested loop-generate variable '" + region.iterator
                    + "' shadows an enclosing hierarchy identity",
                region.source);
        }
        auto initial = evaluate(*region.initial, identities);
        // A range bounded by character or enumeration literals iterates
        // their positions (IEEE 1076-2019 5.2.2.1, 11.8).
        std::optional<std::int64_t> literal_limit;
        bool literal_descending { };
        if (!initial) {
            const auto condition_expression
                = unit_.find_expression(*region.condition);
            if (condition_expression && condition_expression->vhdl != nullptr
                && condition_expression->vhdl->operands.size() == 2U) {
                initial = literal_position(*region.initial);
                literal_limit = literal_position(
                    condition_expression->vhdl->operands[1]);
                literal_descending = condition_expression->vhdl->text == ">=";
            }
            if (!initial || !literal_limit) {
                initial.reset();
                literal_limit.reset();
            }
        }
        if (!initial) {
            return reject("FSIM-ELAB-GEN-002",
                "cannot evaluate compiled VHDL loop-generate initial "
                "value",
                region.source);
        }
        // The range is evaluated once, before the generate is elaborated
        // (IEEE 1076-2019 11.8), and its values step by one.
        if (!literal_limit) {
            if (const auto limit = stepped_range_limit(region, identities)) {
                literal_limit = limit->first;
                literal_descending = limit->second;
            }
        }

        auto value = *initial;
        std::set<std::int64_t> visited_values;
        while (true) {
            auto iteration_identities = std::vector<
                SpecializedHirNamedIdentity> {
                identities.begin(), identities.end()
            };
            iteration_identities.push_back(
                { region.iterator, std::to_string(value) });
            const auto condition = literal_limit
                ? std::optional<std::int64_t> { literal_descending
                          ? value >= *literal_limit
                          : value <= *literal_limit }
                : evaluate(*region.condition, iteration_identities);
            if (!condition) {
                return reject("FSIM-ELAB-GEN-003",
                    "cannot evaluate compiled VHDL loop-generate "
                    "condition",
                    region.source);
            }
            if (*condition == 0) {
                return true;
            }
            if (!literal_limit && !visited_values.insert(value).second) {
                return reject("FSIM-ELAB-GEN-014",
                    "compiled VHDL loop-generate revisits genvar value '"
                        + std::to_string(value) + "'",
                    region.source);
            }

            const auto relative_path = append_path(
                parent_path, indexed_component(region, value));
            append_occurrence(region, relative_path, value,
                iteration_identities);
            if (!specialize_children(region.nested, relative_path,
                    iteration_identities)) {
                return false;
            }
            if (literal_limit && value == *literal_limit) {
                return true;
            }
            const auto next = literal_limit
                ? std::optional<std::int64_t> {
                      literal_descending ? value - 1 : value + 1 }
                : evaluate(*region.iteration, iteration_identities);
            if (!next) {
                return reject("FSIM-ELAB-GEN-005",
                    "cannot evaluate compiled VHDL loop-generate "
                    "iteration",
                    region.source);
            }
            if (*next == value) {
                return reject("FSIM-ELAB-GEN-006",
                    "compiled VHDL loop-generate iteration does not "
                    "advance",
                    region.source);
            }
            value = *next;
        }
    }

    [[nodiscard]] bool specialize_selection(
        const vhdl::GenerateRegion& region,
        const std::string_view parent_path,
        const std::span<const SpecializedHirNamedIdentity> identities)
    {
        if (!region.condition) {
            return reject("FSIM-ELAB-GEN-001",
                "compiled VHDL selection-generate has no selector",
                region.source);
        }
        const auto selector = evaluate(*region.condition, identities);
        if (!selector) {
            if (const auto packed = evaluate_packed(
                    *region.condition, identities)) {
                return specialize_array_selection(region, parent_path,
                    identities, packed->bits,
                    [&](const ExpressionId choice)
                        -> std::optional<std::string> {
                        const auto value = evaluate_packed(choice, identities);
                        return value ? std::optional { value->bits }
                                     : std::nullopt;
                    });
            }
            if (const auto text = evaluate_text(
                    *region.condition, identities)) {
                return specialize_array_selection(region, parent_path,
                    identities, *text, [&](const ExpressionId choice) {
                        return evaluate_text(choice, identities);
                    });
            }
            return reject("FSIM-ELAB-GEN-001",
                "cannot evaluate compiled VHDL selection-generate "
                "selector",
                region.source);
        }
        const auto selector_type = [&]() -> std::optional<TypeId> {
            const auto expression = unit_.find_expression(
                *region.condition);
            if (!expression || expression->vhdl == nullptr
                || !expression->vhdl->referenced_name) {
                return std::nullopt;
            }
            const auto declaration_id
                = expression->vhdl->referenced_name->selected;
            if (!declaration_id) {
                return std::nullopt;
            }
            const auto declaration = unit_.find_declaration(
                *declaration_id);
            if (!declaration || declaration->vhdl == nullptr
                || !declaration->vhdl->subtype
                || !declaration->vhdl->subtype->type_mark.target.valid()) {
                return std::nullopt;
            }
            return declaration->vhdl->subtype->type_mark.target;
        }();
        const vhdl::GenerateRegion::Alternative* selected = nullptr;
        const vhdl::GenerateRegion::Alternative* fallback = nullptr;
        std::vector<std::pair<std::int64_t, std::int64_t>> intervals;
        for (const auto& alternative : region.alternatives) {
            if (alternative.is_default) {
                fallback = &alternative;
                continue;
            }
            for (const auto& choice : alternative.choices) {
                std::optional<std::pair<std::int64_t, std::int64_t>>
                    interval;
                const auto matches = choice_matches(
                    choice, *selector, identities, selector_type,
                    &interval);
                if (!matches) {
                    return reject("FSIM-ELAB-GEN-009",
                        "cannot evaluate compiled VHDL "
                        "selection-generate choice",
                        choice.source);
                }
                if (interval
                    && std::ranges::any_of(
                        intervals, [&](const auto& existing) {
                            return interval->first <= existing.second
                                && existing.first <= interval->second;
                        })) {
                    return reject("FSIM-ELAB-GEN-010",
                        "compiled VHDL selection-generate choices "
                        "overlap",
                        choice.source);
                }
                if (interval) {
                    intervals.push_back(*interval);
                }
                if (*matches) {
                    selected = &alternative;
                }
            }
        }
        selected = selected != nullptr ? selected : fallback;
        if (selected == nullptr) {
            return true;
        }
        const auto* nested = alternative_region(region, *selected);
        if (nested == nullptr) {
            return reject("FSIM-ELAB-GEN-001",
                "compiled VHDL selection-generate has no retained body "
                "for alternative '" + selected->label + "'",
                selected->source);
        }
        return specialize(*nested, parent_path, identities);
    }

    // A one-dimensional character-array selector (IEEE 1076-2008 11.8,
    // 10.9): each choice is a value of the same length, and the matching
    // alternative is the one whose choice equals the selector element by
    // element.
    template <class ChoiceValue>
    [[nodiscard]] bool specialize_array_selection(
        const vhdl::GenerateRegion& region,
        const std::string_view parent_path,
        const std::span<const SpecializedHirNamedIdentity> identities,
        const std::string_view selector, const ChoiceValue& choice_value)
    {
        const vhdl::GenerateRegion::Alternative* selected = nullptr;
        const vhdl::GenerateRegion::Alternative* fallback = nullptr;
        std::set<std::string> seen;
        for (const auto& alternative : region.alternatives) {
            if (alternative.is_default) {
                fallback = &alternative;
                continue;
            }
            for (const auto& choice : alternative.choices) {
                const auto value = choice.right
                    ? std::nullopt
                    : choice_value(choice.left);
                if (!value || value->size() != selector.size()) {
                    return reject("FSIM-ELAB-GEN-009",
                        "cannot evaluate compiled VHDL "
                        "selection-generate choice",
                        choice.source);
                }
                if (!seen.insert(*value).second) {
                    return reject("FSIM-ELAB-GEN-010",
                        "compiled VHDL selection-generate choices "
                        "overlap",
                        choice.source);
                }
                if (*value == selector) {
                    selected = &alternative;
                }
            }
        }
        selected = selected != nullptr ? selected : fallback;
        if (selected == nullptr) {
            return true;
        }
        const auto* nested = alternative_region(region, *selected);
        if (nested == nullptr) {
            return reject("FSIM-ELAB-GEN-001",
                "compiled VHDL selection-generate has no retained body "
                "for alternative '" + selected->label + "'",
                selected->source);
        }
        return specialize(*nested, parent_path, identities);
    }

    [[nodiscard]] bool specialize(
        const vhdl::GenerateRegion& region,
        const std::string_view parent_path,
        const std::span<const SpecializedHirNamedIdentity> identities)
    {
        if (region.kind == vhdl::GenerateKind::iterative) {
            return specialize_iterative(region, parent_path, identities);
        }
        if (region.kind == vhdl::GenerateKind::selection) {
            return specialize_selection(region, parent_path, identities);
        }
        if (region.kind == vhdl::GenerateKind::conditional) {
            if (!region.condition) {
                return reject("FSIM-ELAB-GEN-001",
                    "compiled VHDL conditional-generate has no condition",
                    region.source);
            }
            const auto condition = evaluate(*region.condition, identities);
            if (!condition) {
                if (const auto ambiguous = ambiguous_literal(*region.condition)) {
                    return reject("FSIM-ELAB-VHENUM-004",
                        "a literal in the conditional-generate condition is "
                        "ambiguous: it fits more than one overload of the "
                        "call",
                        *ambiguous);
                }
                return reject("FSIM-ELAB-GEN-001",
                    "cannot evaluate compiled VHDL conditional-generate "
                    "condition",
                    region.source);
            }
            const auto* alternative = else_region(region);
            if (*condition == 0) {
                return alternative == nullptr
                    || specialize(*alternative, parent_path, identities);
            }
            const auto relative_path = append_path(
                parent_path, region.label);
            append_occurrence(
                region, relative_path, std::nullopt, identities);
            return specialize_children(region.nested, relative_path,
                identities, alternative);
        }

        const auto relative_path = append_path(parent_path, region.label);
        append_occurrence(region, relative_path, std::nullopt, identities);
        return specialize_children(
            region.nested, relative_path, identities);
    }

    const SpecializedHirUnit& unit_;
    SpecializedVhdlGenerateResult result_;
};

} // namespace

SpecializedVhdlGenerateResult specialize_vhdl_generate_occurrences(
    const SpecializedHirUnit& unit)
{
    return VhdlGenerateSpecializer { unit }.run();
}

} // namespace fsim::semantic
