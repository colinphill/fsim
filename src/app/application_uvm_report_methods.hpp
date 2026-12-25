// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "fsim/runtime/class_heap.hpp"
#include "fsim/runtime/packed_value.hpp"
#include "fsim/runtime/uvm_report.hpp"
#include "fsim/support/uvm_role.hpp"

#include <cstdint>
#include <optional>
#include <span>
#include <string>

namespace fsim::app {

/// Answers a call of a method of the library's uvm_report_object,
/// uvm_component or uvm_report_server that reads or changes report settings
/// or counts (IEEE 1800.2-2020 6.3, 6.5.1), all of which `reports` holds.
/// Each formal's actual is at its position in `actuals`, or in
/// `string_actuals` for a string. No value: `method` is none of these.
[[nodiscard]] std::optional<runtime::PackedLogic4> invoke_uvm_report_setting(
    runtime::SystemVerilogUvmReportService& reports,
    support::UvmRole method,
    runtime::SystemVerilogClassHandle object,
    std::span<const runtime::PackedLogic4> actuals,
    std::span<const std::string> string_actuals,
    std::uint64_t now);

} // namespace fsim::app
