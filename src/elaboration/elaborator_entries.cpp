// SPDX-License-Identifier: Apache-2.0
// The elaborator's entry table (elaborator_entries.hpp).
#include "fsim/elaboration/elaborator_entries.hpp"

const fsim::elaboration::ElaboratorEntriesV1* fsim_elaborator_entries_v1()
{
    using namespace fsim::elaboration;
    static constexpr ElaboratorEntriesV1 entries {
        &elaborate,
        &apply_vital_wire_sources,
    };
    return &entries;
}
