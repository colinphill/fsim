// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "fsim/elaboration/elaborator.hpp"
#include "fsim/runtime/simir.hpp"

#include <span>
#include <vector>

namespace fsim::elaboration::elaboration_detail {
// The regions `process` drives. A write through a signal slot (a contextual
// program's, REPLAN R3 slice B) goes to `slots`; without `slots` a slot
// target is a logic error.
std::vector<runtime::simir::Process::DriverRegion>
collect_driver_regions(
    const runtime::simir::Process& process,
    std::span<const std::size_t> register_widths,
    std::span<const runtime::simir::Signal> signals = { },
    std::vector<SlotDriverRegion>* slots = nullptr);

// Drop repeated regions, keeping the first of each in place: a process has
// one driver of each scalar subelement it writes (IEEE 1076-2008 14.7.2),
// however many of its statements, or the programs it invokes, write it.
void unique_driver_regions(
    std::vector<runtime::simir::Process::DriverRegion>& regions);

// The region of `signal` a call drives that binds the slot of `region` to it.
runtime::simir::Process::DriverRegion bind_slot_driver_region(
    const SlotDriverRegion& region, runtime::simir::SignalId signal,
    std::span<const runtime::simir::Signal> signals);

}  // namespace fsim::elaboration::elaboration_detail
