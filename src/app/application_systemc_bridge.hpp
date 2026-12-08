// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "fsim/systemc/systemc_entries.hpp"

namespace fsim::app {

/// The SystemC bridge (libfsim_systemc), loaded from beside this library the
/// first time a command touches SystemC. Throws when it cannot be loaded.
[[nodiscard]] const systemc::SystemCEntriesV1& systemc_bridge();

} // namespace fsim::app
