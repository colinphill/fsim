// SPDX-License-Identifier: Apache-2.0
//
// The readers of a kernel-owned signal's edges in an engine v4 static kernel.
#pragma once

#include "fsim/runtime/simir.hpp"

#include <cstdint>

namespace fsim::runtime::simir::static_kernel_detail {

struct EdgeReader {
    std::uint32_t member { };
    EdgeKind edge { EdgeKind::posedge };
};

} // namespace fsim::runtime::simir::static_kernel_detail
