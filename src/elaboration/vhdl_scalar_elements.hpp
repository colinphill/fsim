// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "fsim/elaboration/elaborator.hpp"

#include <vector>

namespace fsim::elaboration {

/// The scalar subelements wider than one bit (integers, enumerations,
/// physical and floating-point values) of a VHDL signal of any type, from
/// its least significant bit up. IEEE 1076-2008 10.5.2.2 gives each scalar
/// subelement its own driver.
[[nodiscard]] std::vector<runtime::simir::VhdlScalarRun>
vhdl_scalar_elements(const SignalInfo& signal);

} // namespace fsim::elaboration
