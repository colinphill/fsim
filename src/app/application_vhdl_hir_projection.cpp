// SPDX-License-Identifier: Apache-2.0
#include "application_vhdl_hir_internal.hpp"
#include "application_internal.hpp"
#include "fsim/frontend/design_core.hpp"
#include "fsim/frontend/source.hpp"
#include "fsim/frontend/systemverilog_scalars.hpp"
#include "fsim/semantic/model.hpp"
#include "fsim/semantic/vhdl_hir.hpp"
#include "fsim/support/vhdl_identifier.hpp"

#include <algorithm>
#include <charconv>
#include <string>
#include <string_view>
#include <cstddef>
#include <cstdint>
#include <iterator>
#include <optional>
#include <stdexcept>
#include <system_error>
#include <unordered_set>
#include <utility>
#include <vector>

namespace fsim::app::application_detail {

namespace {

// BD2 E2 shadow (verify only): the positions of `table` (in order) whose
// record satisfies `match`, by a whole-table pass like the 2ca63ec8 loops.
template <typename Table, typename Match>
[[nodiscard]] std::vector<std::uint32_t> shadow_matching_positions(
    const Table& table, Match&& match)
{
    std::vector<std::uint32_t> positions;
    for (std::size_t position { }; position < table.size(); ++position) {
        if (match(table[position])) {
            positions.push_back(static_cast<std::uint32_t>(position));
        }
    }
    return positions;
}

// The positions a local lookup map lists, restricted to the records that
// satisfy `match` (the part of the old predicate that the index key does not
// carry).
template <typename Table, typename Match>
[[nodiscard]] std::vector<std::uint32_t> shadow_filtered_positions(
    const Table& table, const std::vector<std::uint32_t>& listed,
    Match&& match)
{
    std::vector<std::uint32_t> positions;
    for (const auto position : listed) {
        if (match(table[position])) {
            positions.push_back(position);
        }
    }
    return positions;
}

// BD2 E2 shadow (verify only): the stored VHDL type with `id`, by the
// 2ca63ec8 find_if over the HIR type table, against the Hir's find_type.
void shadow_check_hir_type(const vh::Hir& hir,
    const vh::TypeDefinition* const result, const semantic::TypeId id)
{
    if (!semantic::detail::verify_lookup_shadow()) {
        return;
    }
    const auto old_found = std::ranges::find_if(hir.types(),
        [&](const vh::TypeDefinition& candidate) {
            return candidate.id == id;
        });
    const auto* const old_result
        = old_found == hir.types().end() ? nullptr : &*old_found;
    if (old_result != result) {
        semantic::detail::lookup_shadow_mismatch(
            "application_vhdl_hir_projection.cpp:subtype: stored type by id");
    }
}

void shadow_expect_positions(const std::vector<std::uint32_t>& old_positions,
    const std::vector<std::uint32_t>& indexed_positions, const char* site)
{
    if (old_positions != indexed_positions) {
        semantic::detail::lookup_shadow_mismatch(site);
    }
}

} // namespace

std::optional<std::int64_t> VhdlHirBuilder::static_integer(
    const frontend::Expression& expression)
{
    if (expression.kind == frontend::ExpressionKind::Unary
        && expression.operands.size() == 1U
        && (expression.text == "+" || expression.text == "-")) {
        const auto operand = static_integer(expression.operands.front());
        if (!operand) {
            return std::nullopt;
        }
        return expression.text == "-" ? -*operand : *operand;
    }
    if (expression.kind != frontend::ExpressionKind::IntegerLiteral) {
        return std::nullopt;
    }
    std::string spelling;
    spelling.reserve(expression.text.size());
    std::ranges::copy_if(expression.text, std::back_inserter(spelling),
        [](const char character) { return character != '_'; });
    std::int64_t value { };
    const auto [end, error] = std::from_chars(
        spelling.data(), spelling.data() + spelling.size(), value);
    if (error != std::errc { } || end != spelling.data() + spelling.size()) {
        return std::nullopt;
    }
    return value;
}

[[nodiscard]] semantic::SourceSpanId VhdlHirBuilder::source(
    const frontend::SourceSpan& span)
{
    return intern_semantic_span(model_, span);
}

[[nodiscard]] semantic::OriginId VhdlHirBuilder::origin(
    const semantic::SourceSpanId span,
    const semantic::OriginId parent,
    const std::string_view detail)
{
    return model_.add_origin(
        semantic::OriginKind::parsed, span, parent, std::string { detail });
}

[[nodiscard]] semantic::UnitId VhdlHirBuilder::scope_unit(
    const semantic::ScopeId scope) const
{
    return model_.scopes()[scope.value()].unit;
}

[[nodiscard]] vh::Name VhdlHirBuilder::name(
    const std::string_view spelling,
    const frontend::SourceSpan& span,
    const semantic::ScopeId scope)
{
    vh::Name result;
    result.spelling = std::string { spelling };
    result.canonical = support::canonical_vhdl_spelling(std::string { spelling });
    result.source = source(span);
    // BD2 E1 R2: the declarations of this scope with this canonical name,
    // in table order, from the local (scope, name) map.
    catch_up_hir_declarations();
    if (semantic::detail::verify_lookup_shadow()) {
        // BD2 E2 shadow (verify only): the 2ca63ec8 loop over every
        // declaration of the HIR so far.
        shadow_expect_positions(
            shadow_matching_positions(hir_.declarations(),
                [&](const vh::Declaration& declaration) {
                    return declaration.scope == scope
                        && support::canonical_vhdl_spelling(declaration.name)
                            == result.canonical;
                }),
            positions_or_empty(lookups_.hir_declarations_by_scope_name,
                LookupKey { scope.value(), 0U, result.canonical }),
            "application_vhdl_hir_projection.cpp:VhdlHirBuilder::name: "
            "declarations of the scope by name");
    }
    for (const auto position : positions_or_empty(
             lookups_.hir_declarations_by_scope_name,
             LookupKey { scope.value(), 0U, result.canonical })) {
        result.overloads.push_back(hir_.declarations()[position].id);
    }
    if (result.overloads.size() == 1) {
        result.selected = result.overloads.front();
    }
    return result;
}

void VhdlHirBuilder::catch_up_model_types() const
{
    const auto& types = model_.types();
    if (lookups_.model_types > types.size()) {
        lookups_.model_types = 0U;
        lookups_.model_types_by_name.clear();
        lookups_.model_types_by_scope_name.clear();
        lookups_.model_types_by_source_name.clear();
    }
    for (auto position = lookups_.model_types; position < types.size();
        ++position) {
        const auto& type = types[position];
        const auto canonical = support::canonical_vhdl_spelling(type.name);
        const auto index = static_cast<std::uint32_t>(position);
        lookups_.model_types_by_name[canonical].push_back(index);
        lookups_.model_types_by_scope_name[LookupKey {
                                               type.scope.value(), 0U, canonical }]
            .push_back(index);
        lookups_.model_types_by_source_name[LookupKey {
                                                type.source.value(), 0U, canonical }]
            .push_back(index);
    }
    lookups_.model_types = types.size();
}

void VhdlHirBuilder::catch_up_model_units() const
{
    const auto& units = model_.units();
    if (lookups_.model_units > units.size()) {
        lookups_.model_units = 0U;
        lookups_.model_units_by_name.clear();
    }
    for (auto position = lookups_.model_units; position < units.size();
        ++position) {
        lookups_.model_units_by_name[support::canonical_vhdl_spelling(
                                         units[position].name)]
            .push_back(static_cast<std::uint32_t>(position));
    }
    lookups_.model_units = units.size();
}

void VhdlHirBuilder::catch_up_model_instances() const
{
    const auto& instances = model_.instances();
    if (lookups_.model_instances > instances.size()) {
        lookups_.model_instances = 0U;
        lookups_.model_instance_by_key.clear();
    }
    for (auto position = lookups_.model_instances;
        position < instances.size(); ++position) {
        const auto& instance = instances[position];
        lookups_.model_instance_by_key.try_emplace(
            LookupKey { instance.scope.value(), instance.source.value(),
                instance.name },
            instance.id);
    }
    lookups_.model_instances = instances.size();
}

void VhdlHirBuilder::catch_up_hir_units() const
{
    const auto& units = hir_.units();
    if (lookups_.hir_units > units.size()) {
        lookups_.hir_units = 0U;
        lookups_.hir_units_by_name.clear();
        lookups_.hir_units_by_lower_name.clear();
    }
    for (auto position = lookups_.hir_units; position < units.size();
        ++position) {
        const auto index = static_cast<std::uint32_t>(position);
        lookups_.hir_units_by_name[support::canonical_vhdl_spelling(
                                       units[position].name)]
            .push_back(index);
        lookups_.hir_units_by_lower_name[support::ascii_lower(
                                             units[position].name)]
            .push_back(index);
    }
    lookups_.hir_units = units.size();
}

void VhdlHirBuilder::catch_up_hir_declarations() const
{
    const auto& declarations = hir_.declarations();
    if (lookups_.hir_declarations > declarations.size()) {
        lookups_.hir_declarations = 0U;
        lookups_.hir_declarations_by_name.clear();
        lookups_.hir_declarations_by_scope_name.clear();
    }
    for (auto position = lookups_.hir_declarations;
        position < declarations.size(); ++position) {
        const auto& declaration = declarations[position];
        const auto canonical
            = support::canonical_vhdl_spelling(declaration.name);
        const auto index = static_cast<std::uint32_t>(position);
        lookups_.hir_declarations_by_name[canonical].push_back(index);
        lookups_.hir_declarations_by_scope_name[LookupKey {
                                                    declaration.scope.value(),
                                                    0U, canonical }]
            .push_back(index);
    }
    lookups_.hir_declarations = declarations.size();
}

void VhdlHirBuilder::catch_up_hir_types() const
{
    const auto& types = hir_.types();
    if (lookups_.hir_types > types.size()) {
        lookups_.hir_types = 0U;
        lookups_.hir_types_by_name.clear();
    }
    for (auto position = lookups_.hir_types; position < types.size();
        ++position) {
        lookups_.hir_types_by_name[support::canonical_vhdl_spelling(
                                       types[position].name)]
            .push_back(static_cast<std::uint32_t>(position));
    }
    lookups_.hir_types = types.size();
}

[[nodiscard]] std::optional<semantic::ExpressionId> VhdlHirBuilder::expression(
    const frontend::Expression& value,
    const semantic::ScopeId scope,
    const semantic::OriginId parent)
{
    if (value.kind == frontend::ExpressionKind::Invalid) {
        return std::nullopt;
    }
    const auto span = source(value.span);
    const auto expression_origin = origin(span, parent, "VHDL expression");
    const auto id = model_.add_expression_identity(
        scope, span, expression_origin);
    vh::Expression output;
    output.id = id;
    output.scope = scope;
    output.kind = expression_kind(value);
    output.text = value.text;
    // The parser keeps a range's or slice's reserved word, lowered, as the
    // node's text (5.2.1, 8.5); the HIR stores the direction it means.
    if (value.kind == frontend::ExpressionKind::Binary
        || value.kind == frontend::ExpressionKind::Slice) {
        output.range_direction
            = vh::range_direction_of_reserved_word(value.text);
    }
    output.source = span;
    output.origin = expression_origin;
    output.nominal_type = value.nominal_type;
    output.builtin_nominal = value.builtin_nominal;
    output.user_attribute_value = value.vhdl_user_attribute_value;
    if (value.kind == frontend::ExpressionKind::Call
        && value.marker == support::ExpressionMarker::vhdl_external
        && value.operands.size() == 2U
        && value.operands[1].call_result_width != 0U) {
        output.external_width = static_cast<std::uint32_t>(
            value.operands[1].call_result_width);
        output.external_domain = static_cast<std::uint8_t>(
            value.operands[1].call_result_domain);
    }
    output.decoded_string = value.decoded_string;
    if (!value.vhdl_not_a_name
        && (value.kind == frontend::ExpressionKind::Identifier
            || value.kind == frontend::ExpressionKind::LogicLiteral
            || value.kind == frontend::ExpressionKind::Call
            || value.kind == frontend::ExpressionKind::Unary
            || value.kind == frontend::ExpressionKind::Binary)) {
        // A qualified expression T'(e) names its type mark T (9.3.5).
        auto spelling
            = value.marker == support::ExpressionMarker::vhdl_qualified
            ? value.marker_argument
            : value.text;
        if (value.selected_operator_prefix) {
            spelling = *value.selected_operator_prefix + "." + value.text;
        }
        output.referenced_name = name(spelling, value.span, scope);
        if (value.vhdl_selected_name_spelling) {
            output.referenced_name->spelling
                = *value.vhdl_selected_name_spelling;
        }
    }
    output.operator_symbol_call = value.vhdl_operator_symbol_call;
    output.marker = value.marker;
    output.marker_argument = value.marker_argument;
    output.argument_names = value.call_argument_names;
    for (const auto& operand : value.operands) {
        if (const auto operand_id = expression(
                operand, scope, expression_origin)) {
            output.operands.push_back(*operand_id);
        }
    }
    if (value.kind == frontend::ExpressionKind::Aggregate) {
        for (std::size_t index = 0; index < output.operands.size(); ++index) {
            vh::AggregateAssociation association;
            association.value = output.operands[index];
            association.source = index < value.operands.size()
                ? source(value.operands[index].span)
                : span;
            if (index < value.aggregate_choices.size()) {
                association.choice_spelling = value.aggregate_choices[index];
            }
            association.choice_marker
                = frontend::aggregate_choice_marker(value, index);
            if (index < value.aggregate_choice_expressions.size()) {
                for (const auto& choice :
                    value.aggregate_choice_expressions[index]) {
                    if (const auto choice_id = expression(
                            choice, scope, expression_origin)) {
                        association.choices.push_back(*choice_id);
                    }
                }
            }
            output.associations.push_back(std::move(association));
        }
    }
    hir_.mutable_expressions().push_back(std::move(output));
    return id;
}

[[nodiscard]] vh::ExpressionKind VhdlHirBuilder::expression_kind(
    const frontend::Expression& expression) const noexcept
{
    switch (expression.kind) {
    case frontend::ExpressionKind::Invalid:
        return vh::ExpressionKind::invalid;
    case frontend::ExpressionKind::Identifier:
        return vh::ExpressionKind::name;
    case frontend::ExpressionKind::IntegerLiteral:
        return expression.systemverilog_scalar_kind
                == frontend::SystemVerilogScalarKind::Real
            ? vh::ExpressionKind::real_literal
            : vh::ExpressionKind::integer_literal;
    case frontend::ExpressionKind::BooleanLiteral:
        return vh::ExpressionKind::boolean_literal;
    case frontend::ExpressionKind::LogicLiteral:
        return vh::ExpressionKind::logic_literal;
    case frontend::ExpressionKind::StringLiteral:
        return vh::ExpressionKind::string_literal;
    case frontend::ExpressionKind::Unary:
        return vh::ExpressionKind::unary;
    case frontend::ExpressionKind::Update:
        return vh::ExpressionKind::update;
    case frontend::ExpressionKind::Binary:
        return vh::ExpressionKind::binary;
    case frontend::ExpressionKind::Call:
        return vh::ExpressionKind::call;
    case frontend::ExpressionKind::Index:
        return vh::ExpressionKind::index;
    case frontend::ExpressionKind::Slice:
        return vh::ExpressionKind::slice;
    case frontend::ExpressionKind::Aggregate:
        return vh::ExpressionKind::aggregate;
    case frontend::ExpressionKind::Concatenation:
        return vh::ExpressionKind::concatenation;
    case frontend::ExpressionKind::Replication:
        return vh::ExpressionKind::replication;
    case frontend::ExpressionKind::DefaultChoice:
        return vh::ExpressionKind::default_choice;
    case frontend::ExpressionKind::Conditional:
        return vh::ExpressionKind::conditional;
    // A SystemVerilog case pattern (12.6) is no VHDL expression.
    case frontend::ExpressionKind::Pattern:
        return vh::ExpressionKind::invalid;
    }
    return vh::ExpressionKind::invalid;
}

[[nodiscard]] vh::DelayValue VhdlHirBuilder::delay_value(
    const std::uint64_t magnitude,
    const std::uint64_t divisor,
    const std::string& unit,
    const std::optional<frontend::Expression>& input_expression,
    const frontend::SourceSpan& span,
    const semantic::ScopeId scope,
    const semantic::OriginId parent)
{
    return {
        magnitude,
        divisor,
        unit,
        input_expression
            ? expression(*input_expression, scope, parent)
            : std::nullopt,
        source(span)
    };
}

[[nodiscard]] vh::Delay VhdlHirBuilder::delay(
    const frontend::Delay& input,
    const semantic::ScopeId scope,
    const semantic::OriginId parent)
{
    vh::Delay output;
    output.primary = delay_value(
        input.magnitude,
        input.divisor,
        input.unit,
        input.expression,
        input.span,
        scope,
        parent);
    const auto alternative =
        [&](const std::optional<frontend::DelayAlternative>& value)
        -> std::optional<vh::DelayValue> {
        if (!value) {
            return std::nullopt;
        }
        return delay_value(
            value->magnitude,
            value->divisor,
            value->unit,
            value->expression,
            value->span,
            scope,
            parent);
    };
    output.minimum = alternative(input.minimum);
    output.typical = alternative(input.typical);
    output.maximum = alternative(input.maximum);
    for (const auto& additional : input.additional_values) {
        output.additional.push_back(delay(additional, scope, parent));
    }
    return output;
}

[[nodiscard]] vh::DisconnectionSpecification
VhdlHirBuilder::disconnection_specification(
    const frontend::VhdlDisconnectionSpecification& input,
    const semantic::ScopeId scope,
    const semantic::OriginId parent)
{
    const auto specification_source = source(input.span);
    const auto specification_origin = origin(
        specification_source,
        parent,
        "VHDL disconnection specification");
    vh::DisconnectionSpecification output;
    if (input.all) {
        output.selection = vh::DisconnectionSelection::all;
    } else if (input.others) {
        output.selection = vh::DisconnectionSelection::others;
    }
    for (const auto& signal : input.signals) {
        output.signals.push_back(name(signal, input.span, scope));
    }
    output.type_mark = name(input.type_mark, input.span, scope);
    output.delay = delay(
        input.delay, scope, specification_origin);
    output.source = specification_source;
    output.origin = specification_origin;
    return output;
}

void VhdlHirBuilder::add_disconnection_specifications(
    const std::vector<frontend::VhdlDisconnectionSpecification>& inputs,
    const semantic::ScopeId scope,
    const semantic::OriginId parent,
    std::vector<vh::DisconnectionSpecification>& output)
{
    for (const auto& input : inputs) {
        output.push_back(disconnection_specification(
            input, scope, parent));
    }
}

[[nodiscard]] semantic::TypeId VhdlHirBuilder::find_type(
    const semantic::ScopeId scope,
    const std::string_view name_value,
    const std::optional<semantic::SourceSpanId> exact_source,
    bool* const ambiguous)
    const noexcept
{
    if (ambiguous != nullptr) {
        *ambiguous = false;
    }
    const auto canonical = support::canonical_vhdl_spelling(
        std::string { name_value });
    const auto separator = name_value.find_last_of(".:");
    const auto simple = separator == std::string_view::npos
        ? name_value
        : name_value.substr(separator + 1U);
    const auto simple_canonical = support::canonical_vhdl_spelling(
        std::string { simple });

    // ensure_type passes an exact declaration span while assigning a fresh
    // identity. Resolve that identity before ordinary visible-name fallbacks:
    // a same-named package type is visible in a package body, but must not
    // steal the ID for a nested declaration that shadows it.
    catch_up_model_types();
    if (exact_source) {
        if (semantic::detail::verify_lookup_shadow()) {
            // BD2 E2 shadow (verify only): the 2ca63ec8 loop over every
            // model type.
            shadow_expect_positions(
                shadow_matching_positions(model_.types(),
                    [&](const semantic::Type& type) {
                        return type.source == *exact_source
                            && support::canonical_vhdl_spelling(type.name)
                                == simple_canonical;
                    }),
                positions_or_empty(lookups_.model_types_by_source_name,
                    LookupKey { exact_source->value(), 0U, simple_canonical }),
                "application_vhdl_hir_projection.cpp:find_type: types of the "
                "exact source by name");
        }
        // A package instance's expansion (4.9) copies its template's
        // declarations with the template's source spans; when the template
        // package is in the same design, one span and name then denote a
        // declaration of each unit. The declaration's own region decides, as
        // find_value's (scope, span, name) key does.
        const auto& candidates = positions_or_empty(
            lookups_.model_types_by_source_name,
            LookupKey { exact_source->value(), 0U, simple_canonical });
        const auto select = [&](const bool in_scope_only,
                                bool& several) -> semantic::TypeId {
            semantic::TypeId selected;
            several = false;
            for (const auto position : candidates) {
                const auto& type = model_.types()[position];
                if (in_scope_only && type.scope != scope) {
                    continue;
                }
                if (selected.valid() && selected != type.id) {
                    several = true;
                    return { };
                }
                selected = type.id;
            }
            return selected;
        };
        bool several { };
        const auto selected = select(false, several);
        if (!several) {
            return selected;
        }
        const auto scoped = select(true, several);
        if (several || !scoped.valid()) {
            if (ambiguous != nullptr) {
                *ambiguous = true;
            }
            return { };
        }
        return scoped;
    }

    auto visible_scope = std::optional<semantic::ScopeId> { scope };
    while (visible_scope) {
        // First type of the scope with this name, in table order.
        if (semantic::detail::verify_lookup_shadow()) {
            // BD2 E2 shadow (verify only): the 2ca63ec8 loop over every
            // model type.
            shadow_expect_positions(
                shadow_matching_positions(model_.types(),
                    [&](const semantic::Type& type) {
                        return type.scope == *visible_scope
                            && support::canonical_vhdl_spelling(type.name)
                                == canonical;
                    }),
                positions_or_empty(lookups_.model_types_by_scope_name,
                    LookupKey { visible_scope->value(), 0U, canonical }),
                "application_vhdl_hir_projection.cpp:find_type: types of the "
                "visible scope by name");
        }
        if (const auto& scoped = positions_or_empty(
                lookups_.model_types_by_scope_name,
                LookupKey { visible_scope->value(), 0U, canonical });
            !scoped.empty()) {
            return model_.types()[scoped.front()].id;
        }
        if (!visible_scope->valid()
            || visible_scope->value() >= model_.scopes().size()) {
            break;
        }
        visible_scope = model_.scopes()[visible_scope->value()].parent;
    }

    const auto current_library = support::canonical_vhdl_spelling(
        current_unit_ == nullptr || current_unit_->library.empty()
            ? std::string { "work" }
            : current_unit_->library);

    // An architecture sees the declarations of its entity, and a package
    // body sees the declarations of its package specification.  Those units
    // have separate semantic scopes, so a lexical parent walk alone cannot
    // preserve the already-resolved identity of interface type formals.
    if (current_unit_ != nullptr
        && !current_unit_->primary_name.empty()
        && separator == std::string_view::npos) {
        semantic::TypeId selected;
        const auto primary_name = support::canonical_vhdl_spelling(
            current_unit_->primary_name);
        catch_up_model_units();
        if (semantic::detail::verify_lookup_shadow()) {
            // BD2 E2 shadow (verify only): the 2ca63ec8 loop over every
            // model unit, the units the body below accepts, and for each the
            // types of its scope by name.
            const auto accepts = [&](const semantic::Unit& unit) {
                const auto unit_library = support::canonical_vhdl_spelling(
                    unit.library.empty()
                        ? std::string { "work" }
                        : unit.library);
                const auto matching_kind
                    = current_unit_->kind == vh::UnitKind::architecture
                    ? unit.kind == semantic::UnitKind::vhdl_entity
                    : current_unit_->kind == vh::UnitKind::package
                    ? unit.kind == semantic::UnitKind::vhdl_package
                        && unit.secondary_name.empty()
                    : false;
                return matching_kind && unit_library == current_library
                    && support::canonical_vhdl_spelling(unit.name)
                        == primary_name;
            };
            const auto old_units
                = shadow_matching_positions(model_.units(), accepts);
            shadow_expect_positions(old_units,
                shadow_filtered_positions(model_.units(),
                    positions_or_empty(lookups_.model_units_by_name,
                        primary_name),
                    accepts),
                "application_vhdl_hir_projection.cpp:find_type: entity or "
                "package sibling units");
            for (const auto old_unit : old_units) {
                const auto scope_value = model_.units()[old_unit].scope;
                shadow_expect_positions(
                    shadow_matching_positions(model_.types(),
                        [&](const semantic::Type& type) {
                            return type.scope == scope_value
                                && support::canonical_vhdl_spelling(type.name)
                                    == canonical;
                        }),
                    positions_or_empty(lookups_.model_types_by_scope_name,
                        LookupKey { scope_value.value(), 0U, canonical }),
                    "application_vhdl_hir_projection.cpp:find_type: types of "
                    "the sibling unit scope by name");
            }
        }
        for (const auto unit_position : positions_or_empty(
                 lookups_.model_units_by_name, primary_name)) {
            const auto& unit = model_.units()[unit_position];
            const auto unit_library = support::canonical_vhdl_spelling(
                unit.library.empty()
                    ? std::string { "work" }
                    : unit.library);
            const auto matching_kind
                = current_unit_->kind == vh::UnitKind::architecture
                ? unit.kind == semantic::UnitKind::vhdl_entity
                : current_unit_->kind == vh::UnitKind::package
                ? unit.kind == semantic::UnitKind::vhdl_package
                    && unit.secondary_name.empty()
                : false;
            if (!matching_kind || unit_library != current_library
                || support::canonical_vhdl_spelling(unit.name)
                    != primary_name) {
                continue;
            }
            for (const auto type_position : positions_or_empty(
                     lookups_.model_types_by_scope_name,
                     LookupKey { unit.scope.value(), 0U, canonical })) {
                const auto& type = model_.types()[type_position];
                if (selected.valid() && selected != type.id) {
                    if (ambiguous != nullptr) {
                        *ambiguous = true;
                    }
                    return { };
                }
                selected = type.id;
            }
        }
        if (selected.valid()) {
            return selected;
        }
    }

    const auto package_type = [&](const std::string_view library_name,
                                  const std::string_view package_name,
                                  bool* const package_ambiguous = nullptr) {
        semantic::TypeId selected;
        catch_up_model_units();
        if (semantic::detail::verify_lookup_shadow()) {
            // BD2 E2 shadow (verify only): the 2ca63ec8 loop over every
            // model unit, the units the body below accepts, and for each the
            // types of its scope by name.
            const auto accepts = [&](const semantic::Unit& unit) {
                const auto unit_library = support::canonical_vhdl_spelling(
                    unit.library.empty()
                        ? std::string { "work" }
                        : unit.library);
                return unit.language == semantic::Language::vhdl
                    && unit.kind == semantic::UnitKind::vhdl_package
                    && unit.secondary_name.empty()
                    && unit_library == library_name
                    && support::canonical_vhdl_spelling(unit.name)
                        == package_name;
            };
            const auto old_units
                = shadow_matching_positions(model_.units(), accepts);
            shadow_expect_positions(old_units,
                shadow_filtered_positions(model_.units(),
                    positions_or_empty(lookups_.model_units_by_name,
                        std::string { package_name }),
                    accepts),
                "application_vhdl_hir_projection.cpp:find_type: package "
                "units by name");
            for (const auto old_unit : old_units) {
                const auto scope_value = model_.units()[old_unit].scope;
                shadow_expect_positions(
                    shadow_matching_positions(model_.types(),
                        [&](const semantic::Type& type) {
                            return type.scope == scope_value
                                && support::canonical_vhdl_spelling(type.name)
                                    == simple_canonical;
                        }),
                    positions_or_empty(lookups_.model_types_by_scope_name,
                        LookupKey { scope_value.value(), 0U,
                            simple_canonical }),
                    "application_vhdl_hir_projection.cpp:find_type: types of "
                    "the package scope by name");
            }
        }
        for (const auto unit_position : positions_or_empty(
                 lookups_.model_units_by_name, std::string { package_name })) {
            const auto& unit = model_.units()[unit_position];
            const auto unit_library = support::canonical_vhdl_spelling(
                unit.library.empty()
                    ? std::string { "work" }
                    : unit.library);
            if (unit.language != semantic::Language::vhdl
                || unit.kind != semantic::UnitKind::vhdl_package
                || !unit.secondary_name.empty() || unit_library != library_name
                || support::canonical_vhdl_spelling(unit.name)
                    != package_name) {
                continue;
            }
            for (const auto type_position : positions_or_empty(
                     lookups_.model_types_by_scope_name,
                     LookupKey { unit.scope.value(), 0U, simple_canonical })) {
                const auto& type = model_.types()[type_position];
                if (selected.valid() && selected != type.id) {
                    if (package_ambiguous != nullptr) {
                        *package_ambiguous = true;
                    }
                    return semantic::TypeId { };
                }
                selected = type.id;
            }
        }
        return selected;
    };

    // A resolved VHDL frontend type retains the declaration identity as
    // `<source>:<offset>:<name>`.  That identity is stronger than lexical
    // visibility and remains stable when a package type is copied into a use
    // clause consumer.  Resolve it directly from semantic source metadata so
    // the compiled HIR does not defer an already-resolved type name to
    // elaboration.
    if (separator != std::string_view::npos
        && name_value[separator] == ':' && separator != 0U) {
        const auto offset_separator = name_value.find_last_of(
            ':', separator - 1U);
        if (offset_separator != std::string_view::npos) {
            if (offset_separator + 1U >= separator) {
                return { };
            }
            const auto source_name = name_value.substr(
                0U, offset_separator);
            const auto offset_spelling = name_value.substr(
                offset_separator + 1U,
                separator - offset_separator - 1U);
            std::uint64_t offset { };
            const auto parsed = std::from_chars(
                offset_spelling.data(),
                offset_spelling.data() + offset_spelling.size(),
                offset);
            if (parsed.ec != std::errc { }
                || parsed.ptr
                    != offset_spelling.data() + offset_spelling.size()) {
                return { };
            }
            if (semantic::detail::verify_lookup_shadow()) {
                // BD2 E2 shadow (verify only): the 2ca63ec8 loop over every
                // model type, those named `simple_canonical`.
                shadow_expect_positions(
                    shadow_matching_positions(model_.types(),
                        [&](const semantic::Type& type) {
                            return support::canonical_vhdl_spelling(type.name)
                                == simple_canonical;
                        }),
                    positions_or_empty(lookups_.model_types_by_name,
                        simple_canonical),
                    "application_vhdl_hir_projection.cpp:find_type: types by "
                    "name for a source identity");
            }
            semantic::TypeId selected;
            for (const auto type_position : positions_or_empty(
                     lookups_.model_types_by_name, simple_canonical)) {
                const auto& type = model_.types()[type_position];
                if (!type.source.valid()
                    || type.source.value()
                        >= model_.source_spans().size()) {
                    continue;
                }
                const auto& span
                    = model_.source_spans()[type.source.value()];
                if (span.logical_name != source_name
                    || span.begin.offset != offset) {
                    continue;
                }
                if (selected.valid() && selected != type.id) {
                    if (ambiguous != nullptr) {
                        *ambiguous = true;
                    }
                    return { };
                }
                selected = type.id;
            }
            // Do not reinterpret a stale source identity as a selected name.
            // Missing and ambiguous identities are both rejected here.
            return selected;
        }
    }
    // A frontend type may retain only its simple spelling after resolution
    // through a use clause.  The unit under construction is not yet present
    // in hir_, so resolve its converted context against the complete semantic
    // unit table.  Reject ambiguous imports rather than making the result
    // depend on HIR projection order.
    if (current_unit_ != nullptr
        && separator == std::string_view::npos) {
        semantic::TypeId selected;
        bool context_lookup_failed { };
        const auto mark_ambiguous = [&] {
            context_lookup_failed = true;
            if (ambiguous != nullptr) {
                *ambiguous = true;
            }
        };
        const auto append_use_clause = [&](const vh::ContextItem& item,
                                           const std::string_view owner_library) {
            if (item.kind != vh::ContextKind::use_clause) {
                return;
            }
            for (const auto& imported : item.selected_names) {
                const auto imported_name = support::canonical_vhdl_spelling(
                    imported.canonical.empty()
                        ? imported.spelling
                        : imported.canonical);
                const auto first_dot = imported_name.find('.');
                const auto second_dot = first_dot == std::string::npos
                    ? std::string::npos
                    : imported_name.find('.', first_dot + 1U);
                if (first_dot == std::string::npos
                    || second_dot == std::string::npos) {
                    continue;
                }
                const auto member = imported_name.substr(second_dot + 1U);
                if (member != "all" && member != simple_canonical) {
                    continue;
                }
                auto library = imported_name.substr(0U, first_dot);
                if (library == "work") {
                    library = owner_library;
                }
                const auto package = imported_name.substr(
                    first_dot + 1U, second_dot - first_dot - 1U);
                bool package_ambiguous { };
                const auto imported_type = package_type(
                    library, package, &package_ambiguous);
                if (package_ambiguous) {
                    mark_ambiguous();
                    return;
                }
                if (!imported_type.valid()) {
                    continue;
                }
                if (selected.valid() && selected != imported_type) {
                    mark_ambiguous();
                    return;
                }
                selected = imported_type;
            }
        };
        std::vector<semantic::UnitId> visited_contexts;
        std::vector<semantic::UnitId> active_contexts;
        const auto visit_context = [&](const auto& self,
                                       const vh::Unit& context_owner) -> void {
            if (context_lookup_failed) {
                return;
            }
            if (std::ranges::find(active_contexts, context_owner.id)
                != active_contexts.end()) {
                mark_ambiguous();
                return;
            }
            if (std::ranges::find(visited_contexts, context_owner.id)
                != visited_contexts.end()) {
                return;
            }
            active_contexts.push_back(context_owner.id);
            const auto owner_library = support::canonical_vhdl_spelling(
                context_owner.library.empty()
                    ? std::string { "work" }
                    : context_owner.library);
            for (const auto& item : context_owner.context) {
                if (item.kind == vh::ContextKind::use_clause) {
                    append_use_clause(item, owner_library);
                    if (context_lookup_failed) {
                        return;
                    }
                    continue;
                }
                if (item.kind != vh::ContextKind::context_reference) {
                    continue;
                }
                for (const auto& reference : item.selected_names) {
                    const auto reference_name
                        = support::canonical_vhdl_spelling(
                            reference.canonical.empty() ? reference.spelling
                                                        : reference.canonical);
                    const auto parts
                        = support::split_vhdl_selected_name(reference_name);
                    if (parts.empty()) {
                        mark_ambiguous();
                        return;
                    }
                    const auto simple_name = parts.back();
                    const auto library = parts.size() >= 2U
                        ? parts[parts.size() - 2U]
                        : std::string_view { owner_library };
                    const auto expected_library = library == "work"
                        ? owner_library
                        : std::string { library };
                    const vh::Unit* referenced_context { };
                    // BD2 E1 R2: the units whose name equals the written
                    // name ignoring ASCII case (a superset of
                    // unit_name_matches), then the old predicate.
                    catch_up_hir_units();
                    if (semantic::detail::verify_lookup_shadow()) {
                        // BD2 E2 shadow (verify only): the 2ca63ec8 loop over
                        // every HIR unit, the units the body below accepts.
                        const auto accepts = [&](const vh::Unit& candidate) {
                            const auto candidate_library
                                = support::canonical_vhdl_spelling(
                                    candidate.library.empty()
                                        ? std::string { "work" }
                                        : candidate.library);
                            return candidate.kind == vh::UnitKind::context
                                && candidate_library == expected_library
                                && vh::unit_name_matches(
                                    candidate, simple_name);
                        };
                        shadow_expect_positions(
                            shadow_matching_positions(hir_.units(), accepts),
                            shadow_filtered_positions(hir_.units(),
                                positions_or_empty(
                                    lookups_.hir_units_by_lower_name,
                                    support::ascii_lower(
                                        support::decode_vhdl_identifier(
                                            simple_name))),
                                accepts),
                            "application_vhdl_hir_projection.cpp:find_type: "
                            "context units by name");
                    }
                    for (const auto candidate_position : positions_or_empty(
                             lookups_.hir_units_by_lower_name,
                             support::ascii_lower(
                                 support::decode_vhdl_identifier(
                                     simple_name)))) {
                        const auto& candidate
                            = hir_.units()[candidate_position];
                        const auto candidate_library
                            = support::canonical_vhdl_spelling(
                                candidate.library.empty()
                                    ? std::string { "work" }
                                    : candidate.library);
                        if (candidate.kind != vh::UnitKind::context
                            || candidate_library != expected_library
                            || !vh::unit_name_matches(
                                candidate, simple_name)) {
                            continue;
                        }
                        if (referenced_context != nullptr
                            && referenced_context->id != candidate.id) {
                            mark_ambiguous();
                            return;
                        }
                        referenced_context = &candidate;
                    }
                    if (referenced_context == nullptr) {
                        // Do not let a missing or unresolved context reference
                        // fall through to a compiler-owned Standard identity.
                        mark_ambiguous();
                        return;
                    }
                    self(self, *referenced_context);
                    if (context_lookup_failed) {
                        return;
                    }
                }
            }
            active_contexts.pop_back();
            visited_contexts.push_back(context_owner.id);
        };
        visit_context(visit_context, *current_unit_);
        if (!context_lookup_failed && current_unit_ != nullptr
            && !current_unit_->primary_name.empty()) {
            // A secondary unit inherits the context clause of its primary
            // unit. The executable-HIR resolver already follows that rule;
            // type identity must use the same visible context before applying
            // a compiler-owned Standard fallback.
            const bool architecture
                = current_unit_->kind == vh::UnitKind::architecture;
            const bool package_body
                = current_unit_->kind == vh::UnitKind::package;
            if (architecture || package_body) {
                const auto primary_kind = architecture
                    ? vh::UnitKind::entity
                    : vh::UnitKind::package;
                const auto primary_name = support::canonical_vhdl_spelling(
                    current_unit_->primary_name);
                const auto primary_library = support::canonical_vhdl_spelling(
                    current_unit_->library.empty()
                        ? std::string { "work" }
                        : current_unit_->library);
                const vh::Unit* primary_unit { };
                catch_up_hir_units();
                if (semantic::detail::verify_lookup_shadow()) {
                    // BD2 E2 shadow (verify only): the 2ca63ec8 loop over
                    // every HIR unit, the units the body below accepts.
                    const auto accepts = [&](const vh::Unit& candidate) {
                        const auto candidate_library
                            = support::canonical_vhdl_spelling(
                                candidate.library.empty()
                                    ? std::string { "work" }
                                    : candidate.library);
                        return !(candidate.kind != primary_kind
                            || (package_body
                                && !candidate.primary_name.empty())
                            || candidate_library != primary_library
                            || support::canonical_vhdl_spelling(candidate.name)
                                != primary_name);
                    };
                    shadow_expect_positions(
                        shadow_matching_positions(hir_.units(), accepts),
                        shadow_filtered_positions(hir_.units(),
                            positions_or_empty(lookups_.hir_units_by_name,
                                primary_name),
                            accepts),
                        "application_vhdl_hir_projection.cpp:find_type: "
                        "primary units by name");
                }
                for (const auto candidate_position : positions_or_empty(
                         lookups_.hir_units_by_name, primary_name)) {
                    const auto& candidate = hir_.units()[candidate_position];
                    const auto candidate_library
                        = support::canonical_vhdl_spelling(
                            candidate.library.empty() ? std::string { "work" }
                                                      : candidate.library);
                    if (candidate.kind != primary_kind
                        || (package_body
                            && !candidate.primary_name.empty())
                        || candidate_library != primary_library
                        || support::canonical_vhdl_spelling(candidate.name)
                            != primary_name) {
                        continue;
                    }
                    if (primary_unit != nullptr
                        && primary_unit->id != candidate.id) {
                        mark_ambiguous();
                        break;
                    }
                    primary_unit = &candidate;
                }
                if (!context_lookup_failed && primary_unit == nullptr) {
                    // A mapped primary may not be available during source
                    // projection. Without its inherited context, selecting a
                    // same-spelled Standard identity would be unsound.
                    mark_ambiguous();
                } else if (!context_lookup_failed) {
                    visit_context(visit_context, *primary_unit);
                }
            }
        }
        if (context_lookup_failed) {
            return { };
        }
        if (selected.valid()) {
            return selected;
        }
    }

    if (separator != std::string_view::npos) {
        const auto selected_name = support::canonical_vhdl_spelling(
            std::string { name_value });
        const auto first_dot = selected_name.find('.');
        const auto last_dot = selected_name.rfind('.');
        if (last_dot != std::string::npos) {
            auto library = current_library;
            std::size_t package_begin { };
            if (first_dot != last_dot) {
                library = selected_name.substr(0U, first_dot);
                if (library == "work") {
                    library = current_library;
                }
                package_begin = first_dot + 1U;
            }
            const auto package = selected_name.substr(
                package_begin, last_dot - package_begin);
            if (const auto selected = package_type(library, package);
                selected.valid()) {
                return selected;
            }
        }
        auto qualifier = name_value.substr(0U, separator);
        if (const auto nested = qualifier.find_last_of(".:");
            nested != std::string_view::npos) {
            qualifier = qualifier.substr(nested + 1U);
        }
        const auto qualifier_canonical = support::canonical_vhdl_spelling(
            std::string { qualifier });

        // A locally instantiated generic package exports the declarations of
        // its template under the instance name.  The frontend has already
        // resolved the selected name, but the retained type spelling names
        // the instance (for example `service.exported_type`) rather than the
        // template unit.  Preserve that resolved identity in HIR instead of
        // deferring it to hierarchy validation.
        visible_scope = scope;
        while (visible_scope) {
            semantic::TypeId selected;
            // BD2 E1 R2: the declarations named like the qualifier (table
            // order), then the old predicate unchanged.
            catch_up_hir_declarations();
            catch_up_model_units();
            if (semantic::detail::verify_lookup_shadow()) {
                // BD2 E2 shadow (verify only): the 2ca63ec8 loop over every
                // HIR declaration, those named like the qualifier (the
                // body's `continue` on the name), and for each the any_of over
                // every model unit of the associated-primary test.
                const auto old_declarations = shadow_matching_positions(
                    hir_.declarations(),
                    [&](const vh::Declaration& declaration) {
                        return support::canonical_vhdl_spelling(
                                   declaration.name)
                            == qualifier_canonical;
                    });
                shadow_expect_positions(old_declarations,
                    positions_or_empty(lookups_.hir_declarations_by_name,
                        qualifier_canonical),
                    "application_vhdl_hir_projection.cpp:find_type: "
                    "declarations named like the qualifier");
                for (const auto old_position : old_declarations) {
                    const auto& old_declaration
                        = hir_.declarations()[old_position];
                    const auto old_scope_valid
                        = old_declaration.scope.valid()
                        && old_declaration.scope.value()
                            < model_.scopes().size();
                    const auto old_unit_id = old_scope_valid
                        ? model_.scopes()[old_declaration.scope.value()].unit
                        : semantic::UnitId { };
                    const auto old_visible
                        = current_unit_ != nullptr
                        && !current_unit_->primary_name.empty()
                        && current_unit_->scope.valid()
                        && current_unit_->scope.value()
                            < model_.scopes().size()
                        && old_unit_id.valid()
                        && std::ranges::any_of(
                            model_.units(),
                            [&](const semantic::Unit& unit) {
                                const auto library
                                    = support::canonical_vhdl_spelling(
                                        unit.library.empty()
                                            ? std::string { "work" }
                                            : unit.library);
                                return unit.id == old_unit_id
                                    && unit.language
                                        == semantic::Language::vhdl
                                    && library == current_library
                                    && support::canonical_vhdl_spelling(
                                           unit.name)
                                        == support::canonical_vhdl_spelling(
                                            current_unit_->primary_name)
                                    && ((current_unit_->kind
                                                == vh::UnitKind::architecture
                                            && unit.kind
                                                == semantic::UnitKind::
                                                    vhdl_entity)
                                        || (current_unit_->kind
                                                == vh::UnitKind::package
                                            && unit.kind
                                                == semantic::UnitKind::
                                                    vhdl_package
                                            && unit.secondary_name.empty()));
                            });
                    const auto* const unit_record = old_unit_id.valid()
                        ? semantic::find_by_id(model_.units(), old_unit_id)
                        : nullptr;
                    const auto indexed_visible
                        = current_unit_ != nullptr
                        && !current_unit_->primary_name.empty()
                        && current_unit_->scope.valid()
                        && current_unit_->scope.value()
                            < model_.scopes().size()
                        && unit_record != nullptr
                        && [&] {
                            const auto& unit = *unit_record;
                            const auto library
                                = support::canonical_vhdl_spelling(
                                    unit.library.empty()
                                        ? std::string { "work" }
                                        : unit.library);
                            return unit.id == old_unit_id
                                && unit.language == semantic::Language::vhdl
                                && library == current_library
                                && support::canonical_vhdl_spelling(unit.name)
                                    == support::canonical_vhdl_spelling(
                                        current_unit_->primary_name)
                                && ((current_unit_->kind
                                            == vh::UnitKind::architecture
                                        && unit.kind
                                            == semantic::UnitKind::
                                                vhdl_entity)
                                    || (current_unit_->kind
                                            == vh::UnitKind::package
                                        && unit.kind
                                            == semantic::UnitKind::
                                                vhdl_package
                                        && unit.secondary_name.empty()));
                        }();
                    if (old_visible != indexed_visible) {
                        semantic::detail::lookup_shadow_mismatch(
                            "application_vhdl_hir_projection.cpp:find_type: "
                            "declaration unit visible from the associated "
                            "primary");
                    }
                }
            }
            for (const auto declaration_position : positions_or_empty(
                     lookups_.hir_declarations_by_name, qualifier_canonical)) {
                const auto& declaration
                    = hir_.declarations()[declaration_position];
                const auto declaration_scope_valid
                    = declaration.scope.valid()
                    && declaration.scope.value()
                        < model_.scopes().size();
                const auto declaration_unit
                    = declaration_scope_valid
                    ? model_.scopes()[declaration.scope.value()].unit
                    : semantic::UnitId { };
                const auto visible_from_associated_primary
                    = current_unit_ != nullptr
                    && !current_unit_->primary_name.empty()
                    && current_unit_->scope.valid()
                    && current_unit_->scope.value() < model_.scopes().size()
                    && declaration_unit.valid()
                    && [&] {
                        // The unit table is dense: the unit with the id.
                        const auto* found = semantic::find_by_id(
                            model_.units(), declaration_unit);
                        if (found == nullptr) {
                            return false;
                        }
                        const auto& unit = *found;
                        const auto library
                            = support::canonical_vhdl_spelling(
                                unit.library.empty()
                                    ? std::string { "work" }
                                    : unit.library);
                        return unit.id == declaration_unit
                            && unit.language == semantic::Language::vhdl
                            && library == current_library
                            && support::canonical_vhdl_spelling(unit.name)
                                == support::canonical_vhdl_spelling(
                                    current_unit_->primary_name)
                            && ((current_unit_->kind
                                        == vh::UnitKind::architecture
                                    && unit.kind
                                        == semantic::UnitKind::vhdl_entity)
                                || (current_unit_->kind
                                        == vh::UnitKind::package
                                    && unit.kind
                                        == semantic::UnitKind::vhdl_package
                                    && unit.secondary_name.empty()));
                    }();
                if ((declaration.scope != *visible_scope
                        && !visible_from_associated_primary)
                    || (declaration.form
                            != vh::DeclarationForm::package_instance
                        && declaration.form
                            != vh::DeclarationForm::generic_package)
                    || support::canonical_vhdl_spelling(declaration.name)
                        != qualifier_canonical
                    || !declaration.package) {
                    continue;
                }
                auto template_name = declaration.package->template_name
                        .canonical.empty()
                    ? std::string_view {
                        declaration.package->template_name.spelling }
                    : std::string_view {
                        declaration.package->template_name.canonical };
                auto template_library = current_library;
                if (const auto template_separator
                        = template_name.find_last_of(".:");
                    template_separator != std::string_view::npos) {
                    template_library
                        = support::canonical_vhdl_spelling(std::string {
                            template_name.substr(0U, template_separator) });
                    if (template_library == "work") {
                        template_library = current_library;
                    }
                    template_name.remove_prefix(template_separator + 1U);
                }
                const auto candidate = package_type(template_library,
                    support::canonical_vhdl_spelling(
                        std::string { template_name }));
                if (!candidate.valid()) {
                    continue;
                }
                if (selected.valid() && selected != candidate) {
                    if (ambiguous != nullptr) {
                        *ambiguous = true;
                    }
                    return { };
                }
                selected = candidate;
            }
            if (selected.valid()) {
                return selected;
            }
            if (!visible_scope->valid()
                || visible_scope->value() >= model_.scopes().size()) {
                break;
            }
            visible_scope = model_.scopes()[visible_scope->value()].parent;
        }

        semantic::TypeId selected;
        catch_up_model_units();
        if (semantic::detail::verify_lookup_shadow()) {
            // BD2 E2 shadow (verify only): the 2ca63ec8 loop over every
            // model unit, the units the body below accepts, and for each the
            // types of its scope by name.
            const auto accepts = [&](const semantic::Unit& unit) {
                return unit.language == semantic::Language::vhdl
                    && unit.kind == semantic::UnitKind::vhdl_package
                    && unit.secondary_name.empty()
                    && support::canonical_vhdl_spelling(unit.name)
                        == qualifier_canonical;
            };
            const auto old_units
                = shadow_matching_positions(model_.units(), accepts);
            shadow_expect_positions(old_units,
                shadow_filtered_positions(model_.units(),
                    positions_or_empty(lookups_.model_units_by_name,
                        qualifier_canonical),
                    accepts),
                "application_vhdl_hir_projection.cpp:find_type: qualifier "
                "package units");
            for (const auto old_unit : old_units) {
                const auto scope_value = model_.units()[old_unit].scope;
                shadow_expect_positions(
                    shadow_matching_positions(model_.types(),
                        [&](const semantic::Type& type) {
                            return type.scope == scope_value
                                && support::canonical_vhdl_spelling(type.name)
                                    == simple_canonical;
                        }),
                    positions_or_empty(lookups_.model_types_by_scope_name,
                        LookupKey { scope_value.value(), 0U,
                            simple_canonical }),
                    "application_vhdl_hir_projection.cpp:find_type: types of "
                    "the qualifier package scope by name");
            }
        }
        for (const auto unit_position : positions_or_empty(
                 lookups_.model_units_by_name, qualifier_canonical)) {
            const auto& unit = model_.units()[unit_position];
            if (unit.language != semantic::Language::vhdl
                || unit.kind != semantic::UnitKind::vhdl_package
                || !unit.secondary_name.empty()
                || support::canonical_vhdl_spelling(unit.name)
                != qualifier_canonical) {
                continue;
            }
            for (const auto type_position : positions_or_empty(
                     lookups_.model_types_by_scope_name,
                     LookupKey { unit.scope.value(), 0U, simple_canonical })) {
                const auto& type = model_.types()[type_position];
                if (selected.valid() && selected != type.id) {
                    if (ambiguous != nullptr) {
                        *ambiguous = true;
                    }
                    return { };
                }
                selected = type.id;
            }
        }
        if (selected.valid()) {
            return selected;
        }
    }
    return { };
}

[[nodiscard]] semantic::ValueId VhdlHirBuilder::find_value(
    const semantic::ScopeId scope,
    const std::string_view name_value,
    const semantic::SourceSpanId exact_source) const noexcept
{
    const auto key = ValueLookupKey { scope, exact_source,
        support::canonical_vhdl_spelling(std::string { name_value }) };
    const auto found = values_by_lookup_key_.find(key);
    return found == values_by_lookup_key_.end() ? semantic::ValueId { }
                                                 : found->second;
}

[[nodiscard]] semantic::TypeReference VhdlHirBuilder::type_reference(
    const frontend::Type& type,
    const frontend::SourceSpan& fallback,
    const semantic::ScopeId scope)
{
    const auto& type_span = type.named_type.empty()
        ? fallback
        : type.named_type_span;
    const auto spelling = !type.vhdl_type_declaration.empty()
        ? type.vhdl_type_declaration
        : (!type.named_type.empty() ? type.named_type : type.spelling);
    // A predefined type the tool supplies is not a declaration visible here.
    auto target = type.builtin_declaration ? semantic::TypeId { }
                                           : find_type(scope, spelling);
    // An expanded name such as `work.pkg.t` (IEEE 1076-2008 8.3) denotes
    // `t` without making it directly visible: resolve the selected spelling.
    if (!target.valid() && !type.named_type.empty()
        && type.named_type != spelling) {
        if (const auto selected = find_type(scope, type.named_type);
            selected.valid()) {
            return { selected, source(type_span), type.named_type };
        }
    }
    if (!target.valid() && !type.nominal_type.empty()
        && !type.builtin_nominal) {
        target = find_type(scope, type.nominal_type);
    }
    return { target, source(type_span), spelling, type.builtin_declaration };
}

[[nodiscard]] vh::RangeConstraint VhdlHirBuilder::concrete_range(
    const frontend::IntegerRange& range,
    const vh::RangeKind kind,
    const semantic::SourceSpanId span) const
{
    const bool null = range.descending
        ? range.left < range.right
        : range.left > range.right;
    return {
        kind, range.left, range.right, std::nullopt, std::nullopt,
        range.descending, null, span
    };
}

[[nodiscard]] vh::RangeConstraint VhdlHirBuilder::concrete_range(
    const frontend::EnumerationRange& range,
    const semantic::SourceSpanId span) const
{
    const bool null = range.descending
        ? range.left < range.right
        : range.left > range.right;
    return {
        vh::RangeKind::enumeration,
        range.left,
        range.right,
        std::nullopt,
        std::nullopt,
        range.descending,
        null,
        span
    };
}

namespace {
[[nodiscard]] std::optional<vh::PredefinedAttribute>
predefined_subtype_attribute(
    const frontend::VhdlPredefinedSubtypeAttribute attribute)
{
    switch (attribute) {
    case frontend::VhdlPredefinedSubtypeAttribute::Index:
        return vh::PredefinedAttribute::index;
    case frontend::VhdlPredefinedSubtypeAttribute::DesignatedSubtype:
        return vh::PredefinedAttribute::designated_subtype;
    case frontend::VhdlPredefinedSubtypeAttribute::Element:
        return vh::PredefinedAttribute::element;
    case frontend::VhdlPredefinedSubtypeAttribute::None:
        break;
    }
    return std::nullopt;
}
} // namespace

[[nodiscard]] vh::AliasSignature VhdlHirBuilder::signature(
    const frontend::VhdlAliasSignature& input,
    const frontend::SourceSpan& fallback,
    const semantic::ScopeId scope,
    const semantic::OriginId parent)
{
    vh::AliasSignature result;
    for (const auto& parameter : input.parameters) {
        result.parameters.push_back(
            subtype(parameter, fallback, scope, parent));
    }
    if (input.result) {
        result.result = subtype(*input.result, fallback, scope, parent);
    }
    return result;
}

[[nodiscard]] vh::SubtypeIndication VhdlHirBuilder::subtype(
    const frontend::Type& type,
    const frontend::SourceSpan& fallback,
    const semantic::ScopeId scope,
    const semantic::OriginId parent)
{
    auto result = subtype_indication(type, fallback, scope, parent);
    if (!type.vhdl_written_type_mark.empty()) {
        vh::Name written;
        written.spelling = type.vhdl_written_type_mark;
        written.canonical
            = support::canonical_vhdl_spelling(type.vhdl_written_type_mark);
        written.source = source(type.vhdl_written_type_mark_span);
        result.written_type_mark = std::move(written);
    }
    return result;
}

[[nodiscard]] vh::SubtypeIndication VhdlHirBuilder::subtype_indication(
    const frontend::Type& type,
    const frontend::SourceSpan& fallback,
    const semantic::ScopeId scope,
    const semantic::OriginId parent)
{
    if (!type.vhdl_object_subtype.empty()) {
        // `obj'subtype` is the subtype of an earlier visible object (IEEE
        // 1076-2008 16.2.2). An unconstrained array object, such as a
        // subprogram formal, takes its index ranges from `obj'range`.
        const auto canonical
            = support::canonical_vhdl_spelling(type.vhdl_object_subtype);
        const auto find_object = [&](const std::string_view name)
            -> const vh::Declaration* {
            // BD2 E2 shadow (verify only): the 2ca63ec8 loops (the last
            // declaration with a subtype per scope step, then the unique port
            // or generic constant of that name).
            const auto shadow_check = [&](const vh::Declaration* result) {
                if (!semantic::detail::verify_lookup_shadow()) {
                    return;
                }
                const vh::Declaration* old_found = nullptr;
                auto old_scope = std::optional<semantic::ScopeId> { scope };
                while (old_scope && old_found == nullptr) {
                    const auto& declarations = hir_.declarations();
                    for (auto candidate = declarations.rbegin();
                        candidate != declarations.rend(); ++candidate) {
                        if (candidate->scope == *old_scope
                            && candidate->subtype
                            && support::canonical_vhdl_spelling(
                                   candidate->name)
                                == name) {
                            old_found = &*candidate;
                            break;
                        }
                    }
                    if (!old_scope->valid()
                        || old_scope->value() >= model_.scopes().size()) {
                        break;
                    }
                    old_scope = model_.scopes()[old_scope->value()].parent;
                }
                bool old_ambiguous = false;
                if (old_found == nullptr) {
                    for (const auto& candidate : hir_.declarations()) {
                        if ((candidate.form == vh::DeclarationForm::port
                                || candidate.form
                                    == vh::DeclarationForm::generic_constant)
                            && candidate.subtype
                            && support::canonical_vhdl_spelling(candidate.name)
                                == name) {
                            if (old_found != nullptr) {
                                old_ambiguous = true;
                                break;
                            }
                            old_found = &candidate;
                        }
                    }
                }
                if (old_ambiguous) {
                    old_found = nullptr;
                }
                if (old_found != result) {
                    semantic::detail::lookup_shadow_mismatch(
                        "application_vhdl_hir_projection.cpp:subtype: object "
                        "of the 'subtype indication by name");
                }
            };
            const vh::Declaration* found = nullptr;
            auto visible_scope = std::optional<semantic::ScopeId> { scope };
            // BD2 E1 R2: the (scope, name) declarations, last first.
            catch_up_hir_declarations();
            while (visible_scope && found == nullptr) {
                const auto& declarations = hir_.declarations();
                const auto& scoped = positions_or_empty(
                    lookups_.hir_declarations_by_scope_name,
                    LookupKey { visible_scope->value(), 0U,
                        std::string { name } });
                for (auto position = scoped.rbegin();
                    position != scoped.rend(); ++position) {
                    const auto& candidate = declarations[*position];
                    if (candidate.subtype) {
                        found = &candidate;
                        break;
                    }
                }
                if (!visible_scope->valid()
                    || visible_scope->value() >= model_.scopes().size()) {
                    break;
                }
                visible_scope = model_.scopes()[visible_scope->value()].parent;
            }
            if (found == nullptr) {
                // An architecture sees its entity's ports and generics,
                // which live in the entity's scope.
                for (const auto position : positions_or_empty(
                         lookups_.hir_declarations_by_name,
                         std::string { name })) {
                    const auto& candidate = hir_.declarations()[position];
                    if ((candidate.form == vh::DeclarationForm::port
                            || candidate.form
                                == vh::DeclarationForm::generic_constant)
                        && candidate.subtype) {
                        if (found != nullptr) {
                            shadow_check(nullptr);
                            return nullptr;
                        }
                        found = &candidate;
                    }
                }
            }
            shadow_check(found);
            return found;
        };
        const vh::Declaration* object = find_object(canonical);
        // A selected name `obj.f` denotes an element of a record object; its
        // subtype is the element's, with the object's element constraints
        // for that element (IEEE 1076-2008 6.4.2.1, 8.3).
        std::optional<vh::Declaration> selected_element;
        if (object == nullptr) {
            const auto dot = canonical.find('.');
            const auto* root = dot == std::string::npos || dot == 0U
                ? nullptr
                : find_object(std::string_view { canonical }.substr(0U, dot));
            if (root != nullptr
                && root->form != vh::DeclarationForm::type
                && root->form != vh::DeclarationForm::subtype) {
                auto current = *root->subtype;
                auto remaining = std::string_view { canonical }.substr(dot + 1U);
                bool resolved = true;
                while (resolved && !remaining.empty()) {
                    const auto next = remaining.find('.');
                    const auto member = remaining.substr(0U, next);
                    remaining = next == std::string_view::npos
                        ? std::string_view { }
                        : remaining.substr(next + 1U);
                    resolved = false;
                    auto type_id = current.type_mark.target;
                    std::unordered_set<std::uint32_t> visited;
                    while (type_id.valid()
                        && visited.insert(type_id.value()).second) {
                        const auto* definition = hir_.find_type(type_id);
                        shadow_check_hir_type(hir_, definition, type_id);
                        if (definition == nullptr) {
                            break;
                        }
                        if (definition->form != vh::TypeForm::record) {
                            type_id = definition->base.type_mark.target;
                            continue;
                        }
                        const auto element = std::ranges::find_if(
                            definition->record_elements,
                            [&](const vh::RecordElement& candidate) {
                                return support::canonical_vhdl_spelling(
                                           candidate.name)
                                    == member;
                            });
                        if (element == definition->record_elements.end()) {
                            break;
                        }
                        auto element_subtype = element->subtype;
                        for (const auto& constraint :
                            current.element_constraints) {
                            if (constraint.path.empty()
                                || support::canonical_vhdl_spelling(
                                       constraint.path.front())
                                    != member) {
                                continue;
                            }
                            if (constraint.path.size() == 1U) {
                                element_subtype.constraints
                                    = constraint.constraints;
                                element_subtype.unconstrained = false;
                            } else {
                                auto nested = constraint;
                                nested.path.erase(nested.path.begin());
                                element_subtype.element_constraints.push_back(
                                    std::move(nested));
                            }
                        }
                        current = std::move(element_subtype);
                        resolved = true;
                        break;
                    }
                }
                if (resolved) {
                    selected_element = *root;
                    selected_element->subtype = std::move(current);
                    object = &*selected_element;
                }
            }
        }
        // `T'element` or `T'index` of a type mark resolves by type below;
        // only an object prefix takes the object's subtype here.
        const auto attribute_of_object = type.vhdl_predefined_subtype_attribute
            != frontend::VhdlPredefinedSubtypeAttribute::None;
        if (attribute_of_object && object != nullptr
            && (object->form == vh::DeclarationForm::type
                || object->form == vh::DeclarationForm::subtype
                || object->form == vh::DeclarationForm::generic_type
                || object->form == vh::DeclarationForm::alias)) {
            object = nullptr;
        }
        if (object != nullptr) {
            auto result = *object->subtype;
            const auto has_index_constraint = std::ranges::any_of(
                result.constraints, [](const vh::RangeConstraint& range) {
                    return range.kind == vh::RangeKind::array_index;
                });
            std::size_t dimensions { };
            const vh::TypeDefinition* object_array { };
            auto type_id = result.type_mark.target;
            std::unordered_set<std::uint32_t> visited;
            while (type_id.valid() && visited.insert(type_id.value()).second) {
                const auto* definition = hir_.find_type(type_id);
                shadow_check_hir_type(hir_, definition, type_id);
                if (definition == nullptr) {
                    break;
                }
                if (definition->form == vh::TypeForm::array) {
                    object_array = definition;
                    if (std::ranges::all_of(definition->array_dimensions,
                            [](const vh::ArrayDimension& dimension) {
                                return !dimension.constraint;
                            })) {
                        dimensions = definition->array_dimensions.size();
                    }
                    break;
                }
                if (std::ranges::any_of(definition->base.constraints,
                        [](const vh::RangeConstraint& range) {
                            return range.kind == vh::RangeKind::array_index;
                        })) {
                    break;
                }
                type_id = definition->base.type_mark.target;
            }
            const bool compiler_owned_standard_array
                = result.builtin_type
                    == vh::BuiltinTypeIdentity::std_standard_string
                || result.builtin_type
                    == vh::BuiltinTypeIdentity::std_standard_bit_vector
                || result.builtin_type
                    == vh::BuiltinTypeIdentity::std_standard_boolean_vector
                || result.builtin_type
                    == vh::BuiltinTypeIdentity::std_standard_integer_vector
                || result.builtin_type
                    == vh::BuiltinTypeIdentity::std_standard_real_vector
                || result.builtin_type
                    == vh::BuiltinTypeIdentity::std_standard_time_vector;
            if (!type_id.valid()
                && (result.unconstrained || compiler_owned_standard_array)) {
                dimensions = 1U;
            }
            // An object of a generic array type (`type A is array (type is
            // (<>)) of type is private`, IEEE 1076-2019 6.5.3) takes one
            // index range per index of the generic type; the instance binds
            // the type and these ranges then follow the actual.
            if (dimensions == 0U && object_array == nullptr
                && result.type_mark.target.valid()) {
                // BD2 E1 R2: the generic type declarations of this model type
                // (registered where declared_type is set); the first in
                // table order that satisfies the old predicate.
                const vh::Declaration* first_match { };
                if (const auto registered
                    = lookups_.generic_types_by_declared_type.find(
                        result.type_mark.target.value());
                    registered != lookups_.generic_types_by_declared_type.end()) {
                    for (const auto registered_id : registered->second) {
                        const auto* candidate
                            = hir_.find_declaration(registered_id);
                        if (candidate != nullptr
                            && candidate->form
                                == vh::DeclarationForm::generic_type
                            && candidate->declared_type
                            && *candidate->declared_type
                                == result.type_mark.target
                            && candidate->subtype
                            && candidate->subtype->unspecified_class
                                == vh::UnspecifiedTypeClass::array
                            && (first_match == nullptr
                                || candidate < first_match)) {
                            first_match = candidate;
                        }
                    }
                }
                if (semantic::detail::verify_lookup_shadow()) {
                    // BD2 E2 shadow (verify only): the 2ca63ec8 loop over
                    // every HIR declaration, the first generic array type
                    // declared for this model type.
                    const vh::Declaration* old_match { };
                    for (const auto& candidate : hir_.declarations()) {
                        if (candidate.form == vh::DeclarationForm::generic_type
                            && candidate.declared_type
                            && *candidate.declared_type
                                == result.type_mark.target
                            && candidate.subtype
                            && candidate.subtype->unspecified_class
                                == vh::UnspecifiedTypeClass::array) {
                            old_match = &candidate;
                            break;
                        }
                    }
                    if (old_match != first_match) {
                        semantic::detail::lookup_shadow_mismatch(
                            "application_vhdl_hir_projection.cpp:subtype: "
                            "generic array type of a model type");
                    }
                }
                if (first_match != nullptr) {
                    dimensions
                        = first_match->subtype->unspecified_array_index_count;
                }
            }
            if (!has_index_constraint && dimensions != 0U) {
                const auto span = type.named_type_span.source_name.empty()
                    ? fallback
                    : type.named_type_span;
                const frontend::Expression prefix {
                    frontend::ExpressionKind::Identifier,
                    type.vhdl_object_subtype, { }, span };
                for (std::size_t dimension = 1U; dimension <= dimensions;
                    ++dimension) {
                    std::vector<frontend::Expression> operands { prefix };
                    if (dimensions > 1U) {
                        operands.push_back(frontend::Expression {
                            frontend::ExpressionKind::IntegerLiteral,
                            std::to_string(dimension), { }, span });
                    }
                    frontend::DiscreteRangeExpression range {
                        frontend::Expression { frontend::ExpressionKind::Call,
                            "'left", operands, span },
                        frontend::Expression { frontend::ExpressionKind::Call,
                            "'right", operands, span },
                        span,
                        true,
                    };
                    range.direction_from_bounds = true;
                    result.constraints.push_back(expression_range(
                        range, vh::RangeKind::array_index, scope, parent));
                }
                result.unconstrained = false;
                result.executable_width.reset();
            }
            // A record object's unconstrained array elements take their
            // index ranges from the object's elements (`obj.e'range`).
            const auto find_definition = [&](const semantic::TypeId id)
                -> const vh::TypeDefinition* {
                const auto* const found = hir_.find_type(id);
                shadow_check_hir_type(hir_, found, id);
                return found;
            };
            // The index ranges an unconstrained array subtype leaves open
            // (none for a constrained or non-array subtype).
            const auto open_dimensions
                = [&](const vh::SubtypeIndication& subtype) -> std::size_t {
                const vh::TypeDefinition* array { };
                std::unordered_set<std::uint32_t> element_visited;
                for (auto id = subtype.type_mark.target;
                    id.valid() && element_visited.insert(id.value()).second;) {
                    const auto* definition = find_definition(id);
                    if (definition == nullptr
                        || std::ranges::any_of(definition->base.constraints,
                            [](const vh::RangeConstraint& range) {
                                return range.kind
                                    == vh::RangeKind::array_index;
                            })) {
                        break;
                    }
                    if (definition->form == vh::TypeForm::array) {
                        array = definition;
                        break;
                    }
                    id = definition->base.type_mark.target;
                }
                if (std::ranges::any_of(subtype.constraints,
                        [](const vh::RangeConstraint& range) {
                            return range.kind == vh::RangeKind::array_index;
                        })) {
                    return 0U;
                }
                if (array != nullptr) {
                    return std::ranges::all_of(array->array_dimensions,
                               [](const vh::ArrayDimension& dimension) {
                                   return !dimension.constraint;
                               })
                        ? array->array_dimensions.size()
                        : 0U;
                }
                return subtype.unconstrained
                        && subtype.builtin_type
                            != vh::BuiltinTypeIdentity::none
                    ? 1U
                    : 0U;
            };
            const auto range_constraints = [&](const frontend::Expression& prefix,
                const std::size_t count) {
                std::vector<vh::RangeConstraint> ranges;
                for (std::size_t dimension = 1U; dimension <= count;
                    ++dimension) {
                    std::vector<frontend::Expression> operands { prefix };
                    if (count > 1U) {
                        operands.push_back(frontend::Expression {
                            frontend::ExpressionKind::IntegerLiteral,
                            std::to_string(dimension), { }, prefix.span });
                    }
                    frontend::DiscreteRangeExpression range {
                        frontend::Expression {
                            frontend::ExpressionKind::Call, "'left",
                            operands, prefix.span },
                        frontend::Expression {
                            frontend::ExpressionKind::Call, "'right",
                            operands, prefix.span },
                        prefix.span,
                        true,
                    };
                    range.direction_from_bounds = true;
                    ranges.push_back(expression_range(
                        range, vh::RangeKind::array_index, scope, parent));
                }
                return ranges;
            };
            // An array object's unconstrained elements take their index
            // ranges from `obj'element` (IEEE 1076-2008 5.3.2.2).
            if (object_array != nullptr && object_array->element_subtype
                && std::ranges::none_of(result.element_constraints,
                    [](const vh::ElementConstraint& existing) {
                        return existing.path.size() == 1U
                            && existing.path.front().empty();
                    })) {
                if (const auto count
                    = open_dimensions(*object_array->element_subtype);
                    count != 0U) {
                    const auto span = type.named_type_span.source_name.empty()
                        ? fallback
                        : type.named_type_span;
                    const frontend::Expression element {
                        frontend::ExpressionKind::Call, "'element",
                        { frontend::Expression {
                            frontend::ExpressionKind::Identifier,
                            type.vhdl_object_subtype, { }, span } },
                        span };
                    vh::ElementConstraint constraint;
                    constraint.path.emplace_back();
                    constraint.constraints = range_constraints(element, count);
                    result.element_constraints.push_back(
                        std::move(constraint));
                }
                // Record elements take their unconstrained array elements'
                // index ranges from `obj'element.e` (IEEE 1076-2008
                // 5.3.2.2, 5.3.3.1).
                const vh::TypeDefinition* element_record { };
                std::unordered_set<std::uint32_t> element_visited;
                for (auto id = object_array->element_subtype->type_mark.target;
                    id.valid() && element_visited.insert(id.value()).second;) {
                    const auto* definition = find_definition(id);
                    if (definition == nullptr) {
                        break;
                    }
                    if (definition->form == vh::TypeForm::record) {
                        element_record = definition;
                        break;
                    }
                    id = definition->base.type_mark.target;
                }
                const auto span = type.named_type_span.source_name.empty()
                    ? fallback
                    : type.named_type_span;
                for (const auto& member : element_record != nullptr
                         ? element_record->record_elements
                         : std::vector<vh::RecordElement> { }) {
                    const auto name
                        = support::canonical_vhdl_spelling(member.name);
                    const auto constrained = [&](const auto& constraints,
                                                 const bool through_element) {
                        return std::ranges::any_of(constraints,
                            [&](const vh::ElementConstraint& existing) {
                                const auto offset = through_element ? 1U : 0U;
                                return existing.path.size() > offset
                                    && (!through_element
                                        || existing.path.front().empty())
                                    && support::canonical_vhdl_spelling(
                                           existing.path[offset])
                                        == name;
                            });
                    };
                    if (constrained(result.element_constraints, true)
                        || constrained(object_array->element_subtype
                                           ->element_constraints,
                            false)) {
                        continue;
                    }
                    const auto member_dimensions
                        = open_dimensions(member.subtype);
                    if (member_dimensions == 0U) {
                        continue;
                    }
                    const auto prefix = frontend::marked_expression(
                        support::ExpressionMarker::vhdl_member, name,
                        { frontend::Expression {
                            frontend::ExpressionKind::Call, "'element",
                            { frontend::Expression {
                                frontend::ExpressionKind::Identifier,
                                type.vhdl_object_subtype, { }, span } },
                            span } },
                        span);
                    vh::ElementConstraint constraint;
                    constraint.path = { std::string { }, member.name };
                    constraint.constraints
                        = range_constraints(prefix, member_dimensions);
                    result.element_constraints.push_back(
                        std::move(constraint));
                }
            }
            const vh::TypeDefinition* record { };
            visited.clear();
            auto record_root = result.type_mark.target;
            // A type made visible by a use clause is resolved by name after
            // projection; a uniquely named record type still supplies its
            // elements here.
            if (!record_root.valid() && !result.type_mark.spelling.empty()) {
                const auto mark = support::canonical_vhdl_spelling(
                    result.type_mark.spelling.substr(
                        result.type_mark.spelling.find_last_of('.') + 1U));
                const vh::TypeDefinition* named { };
                bool unique = true;
                // BD2 E1 R2: the types with this name (local name map); a
                // second one makes the name ambiguous.
                catch_up_hir_types();
                const auto& named_types = positions_or_empty(
                    lookups_.hir_types_by_name, mark);
                unique = named_types.size() <= 1U;
                if (!named_types.empty()) {
                    named = &hir_.types()[named_types.back()];
                }
                if (semantic::detail::verify_lookup_shadow()) {
                    // BD2 E2 shadow (verify only): the 2ca63ec8 loop over
                    // every HIR type: it stopped at the second type of the
                    // name (not unique), else kept the only one.
                    bool old_unique = true;
                    const vh::TypeDefinition* old_named { };
                    for (const auto& candidate : hir_.types()) {
                        if (support::canonical_vhdl_spelling(candidate.name)
                            != mark) {
                            continue;
                        }
                        old_unique = old_named == nullptr;
                        old_named = &candidate;
                        if (!old_unique) {
                            break;
                        }
                    }
                    // Only a unique name (or none) is read afterwards.
                    if (old_unique != unique
                        || (old_unique && old_named != named)) {
                        semantic::detail::lookup_shadow_mismatch(
                            "application_vhdl_hir_projection.cpp:subtype: "
                            "record type of the mark by name");
                    }
                }
                if (unique && named != nullptr
                    && named->form == vh::TypeForm::record) {
                    record_root = named->id;
                }
            }
            for (auto id = record_root;
                id.valid() && visited.insert(id.value()).second;) {
                const auto* definition = find_definition(id);
                if (definition == nullptr) {
                    break;
                }
                if (definition->form == vh::TypeForm::record) {
                    record = definition;
                    break;
                }
                id = definition->base.type_mark.target;
            }
            if (record != nullptr) {
                const auto span = type.named_type_span.source_name.empty()
                    ? fallback
                    : type.named_type_span;
                for (const auto& element : record->record_elements) {
                    if (std::ranges::any_of(element.subtype.constraints,
                            [](const vh::RangeConstraint& range) {
                                return range.kind
                                    == vh::RangeKind::array_index;
                            })
                        || std::ranges::any_of(result.element_constraints,
                            [&](const vh::ElementConstraint& existing) {
                                return !existing.path.empty()
                                    && existing.path.front() == element.name;
                            })) {
                        continue;
                    }
                    const auto element_dimensions
                        = open_dimensions(element.subtype);
                    if (element_dimensions == 0U) {
                        continue;
                    }
                    const frontend::Expression prefix {
                        frontend::ExpressionKind::Identifier,
                        type.vhdl_object_subtype + "." + element.name, { },
                        span };
                    vh::ElementConstraint constraint;
                    constraint.path.push_back(element.name);
                    constraint.constraints
                        = range_constraints(prefix, element_dimensions);
                    result.element_constraints.push_back(
                        std::move(constraint));
                }
            }
            if (attribute_of_object) {
                result.predefined_attribute = predefined_subtype_attribute(
                    type.vhdl_predefined_subtype_attribute);
                if (type.vhdl_predefined_subtype_attribute_dimension) {
                    result.predefined_attribute_dimension = expression(
                        *type.vhdl_predefined_subtype_attribute_dimension,
                        scope, parent);
                }
            }
            return result;
        }
    }
    vh::SubtypeIndication result;
    result.type_mark = type_reference(type, fallback, scope);
    if (!result.type_mark.target.valid() && current_unit_ != nullptr) {
        const auto& spelling = !type.vhdl_type_declaration.empty()
            ? type.vhdl_type_declaration
            : (!type.named_type.empty() ? type.named_type : type.spelling);
        bool ambiguous_source_type { };
        const auto source_type = [&](const std::string_view candidate) {
            bool candidate_ambiguous { };
            const auto found = find_type(
                scope, candidate, std::nullopt, &candidate_ambiguous);
            ambiguous_source_type
                = ambiguous_source_type || candidate_ambiguous;
            return found;
        };
        auto resolved = type.builtin_declaration
            ? semantic::TypeId { } : source_type(spelling);
        if (!resolved.valid() && !type.nominal_type.empty()
            && !type.builtin_nominal) {
            resolved = source_type(type.nominal_type);
        }
        if (!resolved.valid() && !ambiguous_source_type) {
            result.builtin_type
                = semantic::vhdl::standard_array_builtin_type_identity(
                    result.type_mark.spelling,
                    current_unit_->predefined_environment);
        }
    }
    switch (type.domain) {
    case frontend::ValueDomain::Bit2:
        result.domain = vh::ValueDomain::bit2;
        break;
    case frontend::ValueDomain::Logic4:
        result.domain = vh::ValueDomain::logic4;
        break;
    case frontend::ValueDomain::Logic9:
        result.domain = vh::ValueDomain::logic9;
        break;
    case frontend::ValueDomain::Boolean:
        result.domain = vh::ValueDomain::boolean;
        break;
    case frontend::ValueDomain::Integer:
        result.domain = vh::ValueDomain::integer;
        break;
    case frontend::ValueDomain::String:
        result.domain = vh::ValueDomain::string;
        break;
    case frontend::ValueDomain::Unknown:
        result.domain = vh::ValueDomain::unknown;
        break;
    }
    // User-defined VHDL enumerations are represented by their ordinal in
    // executable storage.  The frontend deliberately leaves their scalar
    // domain nominal (Unknown), so make that two-state representation
    // explicit in HIR while the enumeration identity remains carried by the
    // type mark and TypeDefinition.
    if (result.domain == vh::ValueDomain::unknown
        && !type.enumeration_literals.empty()) {
        result.domain = vh::ValueDomain::bit2;
    }
    result.executable_width = type.width();
    result.predefined_attribute = predefined_subtype_attribute(
        type.vhdl_predefined_subtype_attribute);
    if (type.vhdl_predefined_subtype_attribute_dimension) {
        result.predefined_attribute_dimension = expression(
            *type.vhdl_predefined_subtype_attribute_dimension,
            scope,
            parent);
    }
    if (!type.vhdl_resolution_function.empty()) {
        // An element resolution `(f)` names `f`; its spelling keeps the
        // parentheses that select the element level (IEEE 1076-2008 6.3).
        auto designator = std::string_view { type.vhdl_resolution_function };
        while (designator.size() > 2U && designator.front() == '('
            && designator.back() == ')') {
            designator = designator.substr(1U, designator.size() - 2U);
        }
        result.resolution_function = name(
            std::string { designator }, fallback, scope);
        result.resolution_function.spelling = type.vhdl_resolution_function;
    }
    result.signed_value = type.is_signed;
    result.unconstrained = type.vhdl_array
        && type.vhdl_array->unconstrained;
    result.integer_storage_width = type.vhdl_integer_storage_width;
    if (type.vhdl_unspecified) {
        const auto unspecified_class = [](
                                           const frontend::VhdlUnspecifiedTypeClass input) {
            using Frontend = frontend::VhdlUnspecifiedTypeClass;
            switch (input) {
            case Frontend::Private:
                return vh::UnspecifiedTypeClass::private_type;
            case Frontend::Scalar:
                return vh::UnspecifiedTypeClass::scalar;
            case Frontend::Discrete:
                return vh::UnspecifiedTypeClass::discrete;
            case Frontend::Integer:
                return vh::UnspecifiedTypeClass::integer;
            case Frontend::Physical:
                return vh::UnspecifiedTypeClass::physical;
            case Frontend::Floating:
                return vh::UnspecifiedTypeClass::floating;
            case Frontend::Array:
                return vh::UnspecifiedTypeClass::array;
            case Frontend::Access:
                return vh::UnspecifiedTypeClass::access;
            case Frontend::File:
                return vh::UnspecifiedTypeClass::file;
            case Frontend::None:
                return vh::UnspecifiedTypeClass::none;
            }
            return vh::UnspecifiedTypeClass::none;
        };
        result.unspecified_class = unspecified_class(
            type.vhdl_unspecified->type_class);
        result.unspecified_array_index_count = type.vhdl_unspecified->array_index_count;
        result.unspecified_inference_identity = type.vhdl_unspecified->inference_identity;
        for (const auto& component :
            type.vhdl_unspecified->component_types) {
            result.unspecified_component_classes.push_back(
                component.vhdl_unspecified
                    ? unspecified_class(
                          component.vhdl_unspecified->type_class)
                    : vh::UnspecifiedTypeClass::none);
            result.unspecified_component_type_marks.push_back(
                component.spelling);
        }
    }
    if (type.integer_range) {
        result.constraints.push_back(concrete_range(
            *type.integer_range, vh::RangeKind::integer, source(fallback)));
    } else if (type.integer_range_expression) {
        result.constraints.push_back(expression_range(
            *type.integer_range_expression,
            vh::RangeKind::integer,
            scope,
            parent));
    } else if (type.enumeration_range) {
        result.constraints.push_back(
            concrete_range(*type.enumeration_range, source(fallback)));
    } else if (type.enumeration_range_expression) {
        result.constraints.push_back(expression_range(
            *type.enumeration_range_expression,
            vh::RangeKind::enumeration,
            scope,
            parent));
    } else if (type.discrete_range_expression) {
        result.constraints.push_back(expression_range(
            *type.discrete_range_expression,
            vh::RangeKind::discrete,
            scope,
            parent));
    } else if (type.vhdl_array_constraints.empty()
        && type.packed_aggregate == frontend::PackedAggregateKind::None
        && type.packed_range_expression) {
        const auto& packed = *type.packed_range_expression;
        const auto descending = packed.descending.value_or(
            type.packed_range
                ? type.packed_range->descending
                : true);
        result.constraints.push_back(expression_range(
            frontend::DiscreteRangeExpression {
                packed.left,
                packed.right,
                packed.span,
                descending,
            },
            vh::RangeKind::array_index,
            scope,
            parent));
    } else if (type.vhdl_array_constraints.empty()
        && type.packed_aggregate == frontend::PackedAggregateKind::None
        && type.packed_range
        // REAL's 64-bit packed range and an enumeration's ordinal width
        // (SEVERITY_LEVEL's two bits) are representations, not indices.
        && type.systemverilog_scalar != frontend::SystemVerilogScalarKind::Real
        && type.enumeration_literals.empty()) {
        result.constraints.push_back(concrete_range(
            frontend::IntegerRange {
                type.packed_range->left,
                type.packed_range->right,
                type.packed_range->descending,
            },
            vh::RangeKind::array_index,
            source(fallback)));
    }
    for (const auto& constraint : type.vhdl_array_constraints) {
        result.constraints.push_back(expression_range(
            constraint, vh::RangeKind::array_index, scope, parent));
    }
    for (const auto& element : type.vhdl_element_constraints) {
        vh::ElementConstraint projected;
        projected.path = element.path;
        for (const auto& range : element.ranges) {
            projected.constraints.push_back(expression_range(
                range, vh::RangeKind::array_index, scope, parent));
        }
        result.element_constraints.push_back(std::move(projected));
        // The frontend's flat width counts only the outer index range.
        result.executable_width.reset();
    }
    if (!result.unconstrained && result.constraints.empty()) {
        auto mark = support::canonical_vhdl_spelling(result.type_mark.spelling);
        if (const auto separator = mark.find_last_of(".:");
            separator != std::string::npos) {
            mark.erase(0U, separator + 1U);
        }
        const auto identity = result.builtin_type;
        const bool standard_array_identity
            = identity
                    >= vh::BuiltinTypeIdentity::std_standard_string
            && identity
                    <= vh::BuiltinTypeIdentity::std_standard_time_vector;
        result.unconstrained = standard_array_identity
            || identity
                == vh::BuiltinTypeIdentity::
                    ieee_std_logic_1164_std_logic_vector
            || identity
                == vh::BuiltinTypeIdentity::
                    ieee_std_logic_1164_std_ulogic_vector
            || mark == "signed" || mark == "unsigned";
    }
    return result;
}

[[nodiscard]] semantic::DeclarationId VhdlHirBuilder::add_declaration_record(
    const semantic::ScopeId scope,
    const vh::DeclarationForm form,
    const semantic::DeclarationKind common_kind,
    const std::string_view declaration_name,
    const frontend::SourceSpan& frontend_span,
    const semantic::OriginId parent)
{
    const auto span = source(frontend_span);
    const auto declaration_origin = origin(span, parent, declaration_name);
    const auto id = model_.add_declaration(
        scope,
        common_kind,
        std::string { declaration_name },
        span,
        declaration_origin);
    vh::Declaration declaration_record;
    declaration_record.id = id;
    declaration_record.scope = scope;
    declaration_record.form = form;
    declaration_record.name = declaration_name;
    if (const auto spelled
        = unit_spellings_.find(std::string { declaration_name });
        spelled != unit_spellings_.end()) {
        declaration_record.spelling = spelled->second;
    }
    declaration_record.source = span;
    declaration_record.origin = declaration_origin;
    hir_.mutable_declarations().push_back(std::move(declaration_record));
    return id;
}

[[nodiscard]] vh::Declaration& VhdlHirBuilder::declaration(
    const semantic::DeclarationId id)
{
    // BD2 E1 R2: the indexed find (first record with the id), then the
    // same record through the mutable table.
    const auto* found = hir_.find_declaration(id);
    if (semantic::detail::verify_lookup_shadow()) {
        // BD2 E2 shadow (verify only): the 2ca63ec8 find_if over the
        // declaration table by id.
        const auto old_found = std::ranges::find_if(hir_.declarations(),
            [&](const vh::Declaration& candidate) {
                return candidate.id == id;
            });
        const auto* const old_result
            = old_found == hir_.declarations().end() ? nullptr : &*old_found;
        if (old_result != found) {
            semantic::detail::lookup_shadow_mismatch(
                "application_vhdl_hir_projection.cpp:declaration: "
                "declaration by id");
        }
    }
    if (found == nullptr) {
        throw std::logic_error { "missing VHDL HIR declaration" };
    }
    const auto position = static_cast<std::size_t>(
        found - hir_.declarations().data());
    return hir_.mutable_declarations()[position];
}

[[nodiscard]] semantic::TypeId VhdlHirBuilder::ensure_type(
    const std::string_view type_name,
    const semantic::ScopeId scope,
    const semantic::TypeKind kind,
    const vh::SubtypeIndication& base,
    const semantic::SourceSpanId span,
    const semantic::OriginId declaration_origin)
{
    auto id = find_type(scope, type_name, span);
    if (!id.valid()) {
        id = model_.add_type(
            scope,
            kind,
            std::string { type_name },
            base.type_mark,
            span,
            declaration_origin);
    }
    return id;
}

[[nodiscard]] semantic::ValueId VhdlHirBuilder::ensure_value(
    const std::string_view value_name,
    const semantic::ScopeId scope,
    const semantic::ValueKind kind,
    const vh::SubtypeIndication& value_type,
    const semantic::SourceSpanId span,
    const semantic::OriginId declaration_origin)
{
    auto id = find_value(scope, value_name, span);
    if (!id.valid()) {
        id = model_.add_value(
            scope,
            kind,
            std::string { value_name },
            value_type.type_mark,
            span,
            declaration_origin);
        values_by_lookup_key_.try_emplace(
            ValueLookupKey { scope, span,
                support::canonical_vhdl_spelling(std::string { value_name }) },
            id);
    }
    return id;
}

[[nodiscard]] vh::TypeForm VhdlHirBuilder::type_form(
    const frontend::TypeDeclarationKind kind) const noexcept
{
    switch (kind) {
    case frontend::TypeDeclarationKind::VhdlEnumeration:
        return vh::TypeForm::enumeration;
    case frontend::TypeDeclarationKind::VhdlArray:
        return vh::TypeForm::array;
    case frontend::TypeDeclarationKind::VhdlAccess:
        return vh::TypeForm::access;
    case frontend::TypeDeclarationKind::VhdlFile:
        return vh::TypeForm::file;
    case frontend::TypeDeclarationKind::VhdlProtected:
        return vh::TypeForm::protected_type;
    case frontend::TypeDeclarationKind::VhdlProtectedBody:
        return vh::TypeForm::protected_body;
    case frontend::TypeDeclarationKind::VhdlPhysical:
        return vh::TypeForm::physical;
    case frontend::TypeDeclarationKind::VhdlRecord:
        return vh::TypeForm::record;
    case frontend::TypeDeclarationKind::VhdlSubtype:
        return vh::TypeForm::subtype;
    case frontend::TypeDeclarationKind::Alias:
        return vh::TypeForm::alias;
    default:
        return vh::TypeForm::unresolved;
    }
}

} // namespace fsim::app::application_detail
