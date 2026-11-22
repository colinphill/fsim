// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "fsim/semantic/model.hpp"

namespace fsim::app::application_detail {

// BD2 E2 shadow (verify only): find_by_id as 2ca63ec8 had it (the dense
// slot, then a linear search). Shared by the VPI translation units that
// compare an indexed HIR find with the old search under
// FSIM_VERIFY_LOOKUP_INDEXES.
template <typename Records, typename Tag>
[[nodiscard]] inline const typename Records::value_type* shadow_old_find_by_id(
    const Records& records, const semantic::Id<Tag> id) noexcept
{
    if (!id.valid()) {
        return nullptr;
    }
    if (id.value() < records.size() && records[id.value()].id == id) {
        return &records[id.value()];
    }
    for (const auto& record : records) {
        if (record.id == id) {
            return &record;
        }
    }
    return nullptr;
}

} // namespace fsim::app::application_detail
