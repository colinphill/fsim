// SPDX-License-Identifier: Apache-2.0
#include "hierarchy_sv_array_pattern.hpp"

#include "fsim/support/index_distance.hpp"

#include <algorithm>

namespace fsim::elaboration {

bool unkeyed_choice(
    const semantic::sv::AssignmentPatternAssociation& association) noexcept
{
    return association.choice_spelling.empty()
        && association.choice_marker == support::ExpressionMarker::none;
}

std::optional<ArrayPatternItems> ArrayPatternItems::of(
    const semantic::sv::Expression& pattern, const std::int64_t left,
    const std::int64_t right, std::string& error,
    const std::function<std::optional<std::int64_t>(
        semantic::ExpressionId)>& index)
{
    const auto count = support::index_distance(left, right) + 1U;
    ArrayPatternItems items;
    items.left_ = left;
    items.step_ = left >= right ? -1 : 1;
    if (std::ranges::all_of(pattern.associations, unkeyed_choice)) {
        if (pattern.associations.size() != count) {
            error = "an assignment pattern has "
                + std::to_string(pattern.associations.size())
                + " items for " + std::to_string(count)
                + " array elements (IEEE 1800-2023 10.9.1)";
            return std::nullopt;
        }
        items.positional_ = &pattern.associations;
        return items;
    }
    for (const auto& association : pattern.associations) {
        if (association.choice_marker
            == support::ExpressionMarker::sv_default_choice) {
            items.fallback_ = association.value;
            continue;
        }
        const auto key = association.choices.size() == 1U
            ? index(association.choices.front())
            : std::nullopt;
        if (!key || *key < std::min(left, right)
            || *key > std::max(left, right)) {
            error = "an array pattern key is not an index of the array";
            return std::nullopt;
        }
        items.keyed_.insert_or_assign(*key, association.value);
    }
    if (!items.fallback_ && items.keyed_.size() != count) {
        error = "an array pattern leaves an element unassigned";
        return std::nullopt;
    }
    return items;
}

semantic::ExpressionId ArrayPatternItems::at(
    const std::uint64_t position) const
{
    if (positional_ != nullptr) {
        return (*positional_)[position].value;
    }
    const auto found
        = keyed_.find(left_ + step_ * static_cast<std::int64_t>(position));
    return found != keyed_.end() ? found->second : *fallback_;
}

} // namespace fsim::elaboration
