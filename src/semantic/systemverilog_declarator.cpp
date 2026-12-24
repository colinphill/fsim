// SPDX-License-Identifier: Apache-2.0
#include "systemverilog_declarator.hpp"

#include "fsim/semantic/compiled_design.hpp"
#include "fsim/semantic/compiled_design_specialization.hpp"

#include <cstdint>
#include <functional>
#include <map>
#include <optional>
#include <utility>
#include <vector>

namespace fsim::semantic {

std::function<const sv::TypeDefinition*(TypeId)> type_definitions_of(
    const CompiledDesign& design, const SpecializedHirUnit* const effective)
{
    return [&design, effective](const TypeId id) -> const sv::TypeDefinition* {
        const auto own = effective != nullptr ? effective->find_type(id)
                                              : std::nullopt;
        const auto type = own ? own : design.find_type(id);
        return type ? type->systemverilog : nullptr;
    };
}

std::function<const sv::TypeDefinition*(TypeId)> type_definitions_of(
    const std::map<TypeId, const sv::TypeDefinition*>& types)
{
    return [&types](const TypeId id) -> const sv::TypeDefinition* {
        const auto found = types.find(id);
        return found == types.end() ? nullptr : found->second;
    };
}

sv::TypeReference retain_systemverilog_declarator(
    sv::TypeReference replacement, const sv::TypeReference& use,
    const std::function<const sv::TypeDefinition*(TypeId)>& types,
    const bool packed_element)
{
    // A class type that names its specialization already (a type actual, 8.25)
    // keeps it: a typedef's declaration has only the written actuals.
    if (!use.container_form && !use.class_specialization.empty()) {
        replacement.class_specialization = use.class_specialization;
    }
    // `T [1:0]` with T a packed type bound to a type parameter is a packed
    // array of T: the use's dimensions come first (IEEE 1800-2017 7.4.1).
    const auto dimensions_of = [](const sv::TypeReference& type) {
        return type.packed_dimensions.empty() && type.packed_range
            ? std::vector<sv::PackedRange> { *type.packed_range }
            : type.packed_dimensions;
    };
    const auto extent = [](const sv::PackedRange& range)
        -> std::optional<std::uint64_t> {
        if (!range.left || !range.right) {
            return std::nullopt;
        }
        return static_cast<std::uint64_t>(*range.left >= *range.right
                       ? *range.left - *range.right
                       : *range.right - *range.left)
            + 1U;
    };
    if (use.packed_over_named_type && !use.packed_dimensions.empty()) {
        // The dimensions declared over the name come first, then the
        // selected type's own. A type that only names another keeps them
        // for the type it names.
        auto composed = use;
        if (sv::names_type_only(replacement)) {
            composed.target = replacement.target;
            composed.target_components = replacement.target_components;
            return composed;
        }
        if (sv::compose_packed_dimensions_over(composed, replacement, types)
            != sv::NamedPackedDimensions::composed) {
            // Not a packed array: the use stays as declared, which
            // elaboration reports.
            return use;
        }
        // The array is of the selected type, under that type's own name.
        replacement.packed_range = std::move(composed.packed_range);
        replacement.packed_dimensions = std::move(composed.packed_dimensions);
        replacement.executable_width = composed.executable_width;
        replacement.value_form = composed.value_form;
        replacement.signed_value = false;
        replacement.four_state = composed.four_state || use.four_state;
        replacement.composed_over = std::move(composed.composed_over);
        replacement.composed_over_components
            = std::move(composed.composed_over_components);
        replacement.packed_over_named_type = false;
        if (composed.value_form == sv::TypeForm::packed_integral) {
            // A composed array of bits names no type.
            replacement.target.target = { };
            sv::set_builtin_type(replacement, replacement.four_state
                    ? support::SystemVerilogBuiltinType::logic
                    : support::SystemVerilogBuiltinType::bit);
            replacement.named = false;
        }
    } else {
        std::vector<sv::PackedRange> composed;
        std::optional<std::uint64_t> composed_width { 1U };
        if (packed_element && use.packed_range && replacement.packed_range) {
            composed = dimensions_of(use);
            const auto element = dimensions_of(replacement);
            composed.insert(composed.end(), element.begin(), element.end());
            for (const auto& dimension : composed) {
                const auto size = extent(dimension);
                composed_width = size && composed_width
                    ? std::optional { *composed_width * *size }
                    : std::nullopt;
            }
        }
        if (!composed.empty() && composed_width && *composed_width != 0U) {
            const auto outer = extent(*use.packed_range).value_or(1U);
            replacement.packed_range = sv::PackedRange {
                static_cast<std::int64_t>(*composed_width) - 1, 0,
                std::nullopt, std::nullopt, true, use.packed_range->source };
            replacement.packed_dimensions = std::move(composed);
            if (replacement.executable_width) {
                replacement.executable_width
                    = *replacement.executable_width * outer;
            }
        } else if (use.packed_range) {
            replacement.packed_range = use.packed_range;
        }
        replacement.signed_value
            = replacement.signed_value || use.signed_value;
        replacement.four_state = replacement.four_state || use.four_state;
    }
    if (!use.container_form) {
        return replacement;
    }
    const auto nested_container = replacement.container_form
        ? std::optional { replacement }
        : std::nullopt;
    replacement.container_form = use.container_form;
    replacement.queue_maximum = use.queue_maximum;
    replacement.associative_index = use.associative_index;
    // The index type's full shape, its built-in kind among it (IEEE
    // 1800-2023 7.8.1, 7.8.2).
    replacement.associative_index_metadata = use.associative_index_metadata;
    replacement.unpacked_dimensions = use.unpacked_dimensions;
    replacement.container_element_types = use.container_element_types;
    if (nested_container
        && replacement.container_element_types.empty()) {
        replacement.container_element_types.push_back(*nested_container);
    }
    return replacement;
}

} // namespace fsim::semantic
