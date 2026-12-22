// SPDX-License-Identifier: Apache-2.0
#include "vhdl_generate_selection.hpp"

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

// Which arm of an if or case generate statement is elaborated.
class VhdlGenerateArmSelector final {
public:
    explicit VhdlGenerateArmSelector(const SpecializedHirUnit& unit)
        : unit_ { unit }
    {
    }

    [[nodiscard]] VhdlGenerateArm select(
        const vhdl::GenerateRegion& region) const
    {
        return region.kind == vhdl::GenerateKind::selection
            ? select_alternative(region)
            : select_branch(region);
    }

private:
    [[nodiscard]] std::optional<std::int64_t> evaluate(
        const ExpressionId expression) const
    {
        // A STD_ULOGIC selector or choice compares by its position (IEEE
        // 1076-2019 11.8, 16.7): all nine values, not only '0' and '1'.
        if (const auto position
            = unit_.evaluate_vhdl_position(expression, nullptr)) {
            return position;
        }
        return unit_.evaluate_integral_expression(expression);
    }

    [[nodiscard]] std::optional<SpecializedHirVhdlPackedValue>
    evaluate_packed(const ExpressionId expression) const
    {
        const auto value
            = unit_.evaluate_vhdl_constant_expression(expression);
        const auto* packed = value
            ? std::get_if<SpecializedHirVhdlPackedValue>(&*value)
            : nullptr;
        return packed != nullptr ? std::optional { *packed } : std::nullopt;
    }

    [[nodiscard]] std::optional<std::string> evaluate_text(
        const ExpressionId expression) const
    {
        return unit_.evaluate_string_expression(expression);
    }

    [[nodiscard]] static VhdlGenerateArm failed(
        std::string code, std::string message, const SourceSpanId source)
    {
        return { nullptr, std::move(code), std::move(message), source };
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

    // The body of an alternative of a case-generate (IEEE 1076-2008
    // 11.8): the HIR keeps one nested region per alternative, in the
    // alternatives' order, after any other nested region; the alternative's
    // position selects it (never its label's spelling).
    [[nodiscard]] static const vhdl::GenerateRegion* alternative_region(
        const vhdl::GenerateRegion& region,
        const vhdl::GenerateRegion::Alternative& alternative)
    {
        const auto position = static_cast<std::size_t>(
            &alternative - region.alternatives.data());
        if (position >= region.alternatives.size()
            || region.nested.size() < region.alternatives.size()) {
            return nullptr;
        }
        return &region.nested[region.nested.size()
            - region.alternatives.size() + position];
    }

    [[nodiscard]] std::optional<bool> choice_matches(
        const vhdl::GenerateRegion::Choice& choice,
        const std::int64_t selector,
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
            bool overload_chosen { };
            // An enumeration literal is overloadable (IEEE 1076-2008
            // 5.2.2.1): of the declarations analysis stored for the
            // choice's name, the one of the selector's type (10.9, 11.8).
            if (!choice_declaration && selector_type && candidate
                && candidate->vhdl != nullptr
                && candidate->vhdl->referenced_name) {
                for (const auto overload :
                    candidate->vhdl->referenced_name->overloads) {
                    const auto declaration = unit_.find_declaration(overload);
                    if (!declaration || declaration->vhdl == nullptr
                        || !declaration->vhdl->subtype
                        || declaration->vhdl->subtype->type_mark.target
                            != *selector_type) {
                        continue;
                    }
                    if (choice_declaration) {
                        return std::optional<std::int64_t> { };
                    }
                    choice_declaration = overload;
                    overload_chosen = true;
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
            if (overload_chosen) {
                // The overload of the selector's type: its position.
                const auto literals = unit_.vhdl_enumeration_literals_declared_by(
                    *choice_declaration);
                if (!literals.empty()) {
                    return std::optional<std::int64_t> {
                        static_cast<std::int64_t>(
                            literals.front().type->enumeration_literals
                                [literals.front().position]
                                    .ordinal)
                    };
                }
            }
            return evaluate(expression);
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

    // The condition of an if generate statement: the implicit `??` of a
    // STD_ULOGIC or BIT condition (9.2.9, 11.8).
    [[nodiscard]] VhdlGenerateArm select_branch(
        const vhdl::GenerateRegion& region) const
    {
        if (!region.condition) {
            return failed("FSIM-ELAB-GEN-001",
                "compiled VHDL conditional-generate has no condition",
                region.source);
        }
        const auto condition
            = unit_.evaluate_vhdl_condition(*region.condition);
        if (!condition) {
            if (const auto ambiguous = ambiguous_literal(*region.condition)) {
                return failed("FSIM-ELAB-VHENUM-004",
                    "a literal in the conditional-generate condition is "
                    "ambiguous: it fits more than one overload of the "
                    "call",
                    *ambiguous);
            }
            return failed("FSIM-ELAB-GEN-001",
                "cannot evaluate compiled VHDL conditional-generate "
                "condition",
                region.source);
        }
        return { *condition != 0 ? &region : vhdl_else_generate(region),
            { }, { }, { } };
    }

    [[nodiscard]] VhdlGenerateArm select_alternative(
        const vhdl::GenerateRegion& region) const
    {
        if (!region.condition) {
            return failed("FSIM-ELAB-GEN-001",
                "compiled VHDL selection-generate has no selector",
                region.source);
        }
        const auto selector = evaluate(*region.condition);
        if (!selector) {
            if (const auto packed
                = evaluate_packed(*region.condition)) {
                return select_array_alternative(region, packed->bits,
                    [&](const ExpressionId choice)
                        -> std::optional<std::string> {
                        const auto value = evaluate_packed(choice);
                        return value ? std::optional { value->bits }
                                     : std::nullopt;
                    });
            }
            if (const auto text = evaluate_text(*region.condition)) {
                return select_array_alternative(
                    region, *text, [&](const ExpressionId choice) {
                        return evaluate_text(choice);
                    });
            }
            return failed("FSIM-ELAB-GEN-001",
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
                    choice, *selector, selector_type,
                    &interval);
                if (!matches) {
                    return failed("FSIM-ELAB-GEN-009",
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
                    return failed("FSIM-ELAB-GEN-010",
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
            return { };
        }
        const auto* nested = alternative_region(region, *selected);
        if (nested == nullptr) {
            return failed("FSIM-ELAB-GEN-001",
                "compiled VHDL selection-generate has no retained body "
                "for alternative '" + selected->label + "'",
                selected->source);
        }
        return { nested, { }, { }, { } };
    }

    // A one-dimensional character-array selector (IEEE 1076-2008 11.8,
    // 10.9): each choice is a value of the same length, and the matching
    // alternative is the one whose choice equals the selector element by
    // element.
    template <class ChoiceValue>
    [[nodiscard]] VhdlGenerateArm select_array_alternative(
        const vhdl::GenerateRegion& region,
        const std::string_view selector, const ChoiceValue& choice_value) const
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
                    return failed("FSIM-ELAB-GEN-009",
                        "cannot evaluate compiled VHDL "
                        "selection-generate choice",
                        choice.source);
                }
                if (!seen.insert(*value).second) {
                    return failed("FSIM-ELAB-GEN-010",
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
            return { };
        }
        const auto* nested = alternative_region(region, *selected);
        if (nested == nullptr) {
            return failed("FSIM-ELAB-GEN-001",
                "compiled VHDL selection-generate has no retained body "
                "for alternative '" + selected->label + "'",
                selected->source);
        }
        return { nested, { }, { }, { } };
    }

    const SpecializedHirUnit& unit_;
};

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

    [[nodiscard]] bool reject(
        std::string code, std::string message, const SourceSpanId source)
    {
        result_.diagnostic_code = std::move(code);
        result_.error = std::move(message);
        result_.error_source = source;
        return false;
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
        occurrence.parent = current_parent_;
        result_.occurrences.push_back(std::move(occurrence));
    }

    [[nodiscard]] bool specialize_children(
        const std::span<const vhdl::GenerateRegion> children,
        const std::string_view parent_path,
        const std::span<const SpecializedHirNamedIdentity> identities,
        const vhdl::GenerateRegion* excluded = nullptr)
    {
        // The children of the occurrence appended last (every caller
        // appends the occurrence whose body they specialize just before).
        const auto saved_parent = current_parent_;
        current_parent_ = result_.occurrences.empty()
            ? std::nullopt
            : std::optional { result_.occurrences.size() - 1U };
        bool specialized = true;
        for (const auto& child : children) {
            if (&child != excluded
                && !specialize(child, parent_path, identities)) {
                specialized = false;
                break;
            }
        }
        current_parent_ = saved_parent;
        return specialized;
    }

    [[nodiscard]] bool specialize_iterative(
        const vhdl::GenerateRegion& region,
        const std::string_view parent_path,
        const std::span<const SpecializedHirNamedIdentity> identities)
    {
        if (region.iterator.empty() || !region.initial
            || !region.condition) {
            return reject("FSIM-ELAB-GEN-002",
                "compiled VHDL loop-generate has an incomplete iteration "
                "record",
                region.source);
        }
        // A nested generate's parameter may have the name of an enclosing
        // one, which it hides (IEEE 1076-2008 12.3, 11.8): each value binds
        // the parameter's declaration.
        if (!region.parameter) {
            return reject("FSIM-ELAB-GEN-002",
                "compiled VHDL loop-generate has an incomplete iteration "
                "record",
                region.source);
        }
        // The generate parameter takes each value of the discrete range in
        // the range's direction (IEEE 1076-2019 11.8): the parser records
        // the range as its left bound (`initial`) and the relation `i <=
        // right` or `i >= right` (`condition`, whose stored operator symbol
        // is the direction). The range is evaluated once, before the
        // generate is elaborated, and the values step by one position
        // (5.2.2.1); a bound of character or enumeration literals is the
        // literal's position.
        const auto condition_expression
            = unit_.find_expression(*region.condition);
        using Op = support::VhdlOperator;
        if (!condition_expression || condition_expression->vhdl == nullptr
            || condition_expression->vhdl->kind
                != vhdl::ExpressionKind::binary
            || condition_expression->vhdl->operands.size() != 2U
            || (condition_expression->vhdl->operator_symbol != Op::le
                && condition_expression->vhdl->operator_symbol != Op::ge)) {
            return reject("FSIM-ELAB-GEN-003",
                "cannot evaluate compiled VHDL loop-generate "
                "condition",
                region.source);
        }
        const bool descending
            = condition_expression->vhdl->operator_symbol == Op::ge;
        const auto bound = [&](const ExpressionId expression) {
            auto value = evaluate(expression, identities);
            if (!value) {
                value = literal_position(expression);
            }
            return value;
        };
        const auto initial = bound(*region.initial);
        if (!initial) {
            return reject("FSIM-ELAB-GEN-002",
                "cannot evaluate compiled VHDL loop-generate initial "
                "value",
                region.source);
        }
        const auto limit = bound(condition_expression->vhdl->operands[1]);
        if (!limit) {
            return reject("FSIM-ELAB-GEN-003",
                "cannot evaluate compiled VHDL loop-generate "
                "condition",
                region.source);
        }
        for (auto value = *initial;
             descending ? value >= *limit : value <= *limit;) {
            auto iteration_identities = std::vector<
                SpecializedHirNamedIdentity> {
                identities.begin(), identities.end()
            };
            iteration_identities.push_back(
                { region.iterator, std::to_string(value), region.parameter });
            const auto relative_path = append_path(
                parent_path, indexed_component(region, value));
            append_occurrence(region, relative_path, value,
                iteration_identities);
            if (!specialize_children(region.nested, relative_path,
                    iteration_identities)) {
                return false;
            }
            if (value == *limit) {
                break;
            }
            value = descending ? value - 1 : value + 1;
        }
        return true;
    }

    [[nodiscard]] bool specialize(
        const vhdl::GenerateRegion& region,
        const std::string_view parent_path,
        const std::span<const SpecializedHirNamedIdentity> identities)
    {
        if (region.kind == vhdl::GenerateKind::iterative) {
            return specialize_iterative(region, parent_path, identities);
        }
        if (region.kind == vhdl::GenerateKind::selection
            || region.kind == vhdl::GenerateKind::conditional) {
            const auto arm = select_vhdl_generate_arm(
                working_unit(identities), region);
            if (!arm.code.empty()) {
                return reject(arm.code, arm.message, arm.source);
            }
            if (arm.body != &region) {
                return arm.body == nullptr
                    || specialize(*arm.body, parent_path, identities);
            }
            const auto relative_path = append_path(
                parent_path, region.label);
            append_occurrence(
                region, relative_path, std::nullopt, identities);
            return specialize_children(region.nested, relative_path,
                identities, vhdl_else_generate(region));
        }

        const auto relative_path = append_path(parent_path, region.label);
        append_occurrence(region, relative_path, std::nullopt, identities);
        return specialize_children(
            region.nested, relative_path, identities);
    }

    const SpecializedHirUnit& unit_;
    SpecializedVhdlGenerateResult result_;
    std::optional<std::size_t> current_parent_;
};

} // namespace

const vhdl::GenerateRegion* vhdl_else_generate(
    const vhdl::GenerateRegion& region)
{
    const auto found = std::ranges::find(
        region.nested, true, &vhdl::GenerateRegion::else_branch);
    return found == region.nested.end() ? nullptr : &*found;
}

VhdlGenerateArm select_vhdl_generate_arm(
    const SpecializedHirUnit& unit, const vhdl::GenerateRegion& region)
{
    return VhdlGenerateArmSelector { unit }.select(region);
}

bool SpecializedHirUnit::vhdl_scope_elaborated(ScopeId scope) const noexcept
{
    // The nearest region a generate statement decided answers.
    const auto& scopes = design_->semantics.scopes();
    for (auto remaining = scopes.size();
         remaining > 0U && scope.valid() && scope.value() < scopes.size(); --remaining) {
        if (const auto found = vhdl_generate_scopes_.find(scope.value());
            found != vhdl_generate_scopes_.end()) {
            return found->second;
        }
        const auto& parent = scopes[scope.value()].parent;
        if (!parent) {
            break;
        }
        scope = *parent;
    }
    return true;
}

std::span<const ExpressionId>
SpecializedHirUnit::vhdl_generate_expressions() const noexcept
{
    return vhdl_generate_decided_;
}

SpecializedVhdlGenerateResult specialize_vhdl_generate_occurrences(
    const SpecializedHirUnit& unit)
{
    return VhdlGenerateSpecializer { unit }.run();
}

} // namespace fsim::semantic
