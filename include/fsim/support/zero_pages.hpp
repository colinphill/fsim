// SPDX-License-Identifier: Apache-2.0
#pragma once

#include <cstddef>

namespace fsim::support {

/// Memory taken from the system in whole pages, zeroed and not yet touched:
/// a page counts toward the process's resident memory only once it is
/// written (C2: a mostly-zero kernel register file costs only its written
/// pages). Null when the system refuses. `bytes` is the size asked for.
[[nodiscard]] void* allocate_zero_pages(std::size_t bytes) noexcept;
void free_zero_pages(void* pages, std::size_t bytes) noexcept;

} // namespace fsim::support
