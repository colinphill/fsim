// SPDX-License-Identifier: Apache-2.0
#include "compiled_design_class_scope_ranges.hpp"

#include <cstdint>
#include <limits>
#include <optional>

namespace fsim::semantic {

void fold_class_scope_ranges(
    sv::TypeReference& type, const SpecializedHirUnit& unit)
{
    // The extent of a range from its integer bounds, if both are known.
    const auto extent = [](const sv::PackedRange& range)
        -> std::optional<std::uint64_t> {
        if (!range.left || !range.right) {
            return std::nullopt;
        }
        const auto difference = *range.left >= *range.right
            ? static_cast<std::uint64_t>(*range.left)
                - static_cast<std::uint64_t>(*range.right)
            : static_cast<std::uint64_t>(*range.right)
                - static_cast<std::uint64_t>(*range.left);
        return difference + 1U;
    };
    // The product of the packed extents (7.4.1), as the width counts them.
    const auto packed_extents = [&]() -> std::optional<std::uint64_t> {
        std::uint64_t product { 1U };
        const auto include = [&](const sv::PackedRange& range) {
            const auto value = extent(range);
            if (!value || *value == 0U
                || *value > std::numeric_limits<std::uint32_t>::max()
                || product > std::numeric_limits<std::uint32_t>::max()
                        / *value) {
                return false;
            }
            product *= *value;
            return true;
        };
        if (!type.packed_dimensions.empty()) {
            for (const auto& dimension : type.packed_dimensions) {
                if (!include(dimension)) {
                    return std::nullopt;
                }
            }
        } else if (type.packed_range && !include(*type.packed_range)) {
            return std::nullopt;
        }
        return product;
    };
    const auto written_extents = packed_extents();
    bool folded_packed { };
    const auto fold = [&](sv::PackedRange& range) {
        if (!range.left_expression && !range.right_expression) {
            return false;
        }
        const auto left = range.left_expression
            ? unit.evaluate_integral_expression(*range.left_expression)
            : range.left;
        const auto right = range.right_expression
            ? unit.evaluate_integral_expression(*range.right_expression)
            : range.right;
        if (!left || !right) {
            return false;
        }
        const bool changed = range.left != left || range.right != right;
        range.left = left;
        range.right = right;
        range.left_expression.reset();
        range.right_expression.reset();
        range.descending = *left >= *right;
        return changed;
    };
    if (type.packed_range && fold(*type.packed_range)) {
        folded_packed = true;
    }
    for (auto& dimension : type.packed_dimensions) {
        folded_packed = fold(dimension) || folded_packed;
    }
    for (auto& dimension : type.unpacked_dimensions) {
        static_cast<void>(fold(dimension));
    }
    // The range of a packed array of several dimensions spans them all
    // (7.4.1), whatever expression it was written as over a named type.
    const auto extents = packed_extents();
    if (!type.packed_dimensions.empty() && extents && *extents != 0U) {
        const auto source = type.packed_range ? type.packed_range->source
                                              : type.packed_dimensions.front().source;
        const auto flattened = sv::PackedRange { static_cast<std::int64_t>(*extents) - 1,
            0, std::nullopt, std::nullopt, true, source };
        if (type.packed_range != flattened) {
            type.packed_range = flattened;
            folded_packed = true;
        }
    }
    // The width is the element's width times the packed extents (7.4.1):
    // the extents written as the class's defaults give way to this
    // specialization's.
    if (!folded_packed) {
        return;
    }
    // A vector of a single-bit type (`logic [W-1:0]`) has one-bit elements
    // whatever its written bounds were.
    using Builtin = support::SystemVerilogBuiltinType;
    const bool bit_vector = !type.target.target.valid()
        && !type.packed_over_named_type
        && (type.builtin == Builtin::none || type.builtin == Builtin::bit
            || type.builtin == Builtin::logic || type.builtin == Builtin::reg);
    if (bit_vector && extents) {
        type.executable_width = *extents;
        return;
    }
    if (!type.executable_width) {
        return;
    }
    if (!bit_vector
        && (!written_extents
            || *type.executable_width % *written_extents != 0U)) {
        return;
    }
    const auto element = bit_vector
        ? std::uint64_t { 1U }
        : *type.executable_width / *written_extents;
    if (!extents || element == 0U
        || *extents > std::numeric_limits<std::uint64_t>::max() / element) {
        return;
    }
    type.executable_width = element * *extents;
}

} // namespace fsim::semantic
