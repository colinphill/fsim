// SPDX-License-Identifier: Apache-2.0
#pragma once

#include <cstdint>
#include <string>

namespace fsim::runtime::simir {

// The text TEXTIO WRITE gives a TIME value of `ticks` (of
// `resolution_femtoseconds` each) in the unit support::vhdl_time_units
// [unit_index]: the value as a multiple of the unit, with the fraction it
// needs, then a space and the unit name (IEEE 1076-2008 16.4).
[[nodiscard]] std::string vhdl_time_unit_text(std::int64_t ticks,
    std::uint32_t unit_index, std::uint64_t resolution_femtoseconds);

} // namespace fsim::runtime::simir
