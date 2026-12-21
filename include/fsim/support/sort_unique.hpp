// SPDX-License-Identifier: Apache-2.0
#pragma once

#include <algorithm>
#include <functional>
#include <vector>

namespace fsim::support {

// Sorts `values` by `projection` and keeps one of each run of values whose
// projections are equal.
template <typename Value, typename Projection = std::identity>
void sort_unique(std::vector<Value>& values, Projection projection = { })
{
    std::ranges::sort(values, { }, projection);
    const auto duplicate = std::ranges::unique(values, { }, projection);
    values.erase(duplicate.begin(), duplicate.end());
}

} // namespace fsim::support
