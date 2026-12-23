// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "fsim/semantic/systemverilog_hir.hpp"

#include <cstdint>
#include <functional>
#include <map>
#include <optional>
#include <string>
#include <vector>

namespace fsim::elaboration {

/// An assignment pattern item with no choice at all (positional); a `key`
/// choice has an empty spelling too and is told apart by its marker.
[[nodiscard]] bool unkeyed_choice(
    const semantic::sv::AssignmentPatternAssociation& association) noexcept;

/// The item an array's assignment pattern gives each element (IEEE 1800-2023
/// 10.9.1): by position from the left bound, by index, or the `default:` item
/// for the elements no other item names. It refers to the pattern's record.
class ArrayPatternItems {
public:
    /// The items of `pattern` for an array of bounds `left` and `right`; none,
    /// with the reason in `error`, when an element has no item or a key is no
    /// index of the array. `index` gives a key's constant value.
    [[nodiscard]] static std::optional<ArrayPatternItems> of(
        const semantic::sv::Expression& pattern, std::int64_t left,
        std::int64_t right, std::string& error,
        const std::function<std::optional<std::int64_t>(
            semantic::ExpressionId)>& index);

    /// The item of the element `position` places right of the left bound.
    [[nodiscard]] semantic::ExpressionId at(std::uint64_t position) const;

private:
    /// The associations when every item is positional.
    const std::vector<semantic::sv::AssignmentPatternAssociation>* positional_ { };
    std::int64_t left_ { };
    std::int64_t step_ { };
    std::map<std::int64_t, semantic::ExpressionId> keyed_;
    std::optional<semantic::ExpressionId> fallback_;
};

} // namespace fsim::elaboration
