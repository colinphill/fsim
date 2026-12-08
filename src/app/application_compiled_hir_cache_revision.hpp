// SPDX-License-Identifier: Apache-2.0
#pragma once

#include <cstdint>

namespace fsim::app::application_detail {

// The producer revision in every design key (make_cache_key), which names a
// design's artifacts; there is no compiled-HIR cache (removed 12-08: a hit
// cost more than linking the objects again). Kept out of
// application_internal.hpp so changing it does not rebuild every
// application translation unit.
inline constexpr std::uint32_t compiled_hir_cache_producer_revision = 142U;

} // namespace fsim::app::application_detail
