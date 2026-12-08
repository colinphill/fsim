// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "fsim/elaboration/elaborator_entries.hpp"

namespace fsim::app {

/// The elaborator (fsim_elaborator), loaded beside the application on first
/// use; throws std::runtime_error when it cannot be loaded.
[[nodiscard]] const elaboration::ElaboratorEntriesV1& elaborator();

} // namespace fsim::app
