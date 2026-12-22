// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "fsim/semantic/compiled_design_specialization.hpp"

namespace fsim::semantic {

/// The bounds of a type a class scope selects (`T::word_t`, IEEE 1800-2023
/// 8.25.1) read the class's parameters: they are folded in the unit the
/// class's actuals derive, so a reader in the selecting unit sees the
/// specialization's bounds, never the class's defaults. A bound that does
/// not fold stays as written.
void fold_class_scope_ranges(
    sv::TypeReference& type, const SpecializedHirUnit& unit);

} // namespace fsim::semantic
