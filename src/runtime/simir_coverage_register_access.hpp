// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "fsim/runtime/simir_interpreter.hpp"
#include "fsim/support/coverage_option.hpp"

#include <string>
#include <utility>

namespace fsim::runtime::simir {

/// Runs a CoverageOption or CoverageQuery for every engine. `registers` is the process's
/// frame: `read(id, width)`, `write(id, value)`, `read_text(id)` and
/// `write_text(id, text)`; `defer(update)` schedules an update of the time
/// slot's NBA region (IEEE 1800-2023 4.4.2.6), and `fail(message)` stops the
/// run and does not return.
template <typename Registers>
void run_covergroup_operation(const CoverageOption& operation,
    const Interpreter::CoverageOptionHook& hook, Registers&& registers)
{
    if (!hook) {
        registers.fail("coverage option service is unavailable");
    }
    const bool text = support::coverage_option_string(operation.option);
    const std::uint64_t object = operation.of_object()
        ? registers.read(operation.object, 64U).low_word().aval
        : 0U;
    PackedLogic4 value;
    std::string string;
    if (operation.write && text) {
        string = registers.read_text(operation.text);
    } else if (operation.write) {
        value = registers.read(operation.value, 32U);
    }
    if (operation.write && operation.nonblocking) {
        // `v.option.m <= e` (IEEE 1800-2023 10.4.2): the value evaluated
        // now, set in the NBA region.
        registers.defer([&hook, deferred = operation, object,
                            deferred_value = std::move(value),
                            deferred_text = std::move(string)](
                            Scheduler&) mutable {
            hook(deferred, object, deferred_value, deferred_text);
        });
        return;
    }
    hook(operation, object, value, string);
    if (operation.write) {
        return;
    }
    if (text) {
        registers.write_text(operation.text, std::move(string));
        return;
    }
    if (value.width() != 32U || value.is_logic9()) {
        registers.fail("coverage option service returned an invalid value");
    }
    registers.write(operation.value, std::move(value));
}

template <typename Registers>
void run_covergroup_operation(const CoverageQuery& operation,
    const Interpreter::CoverageQueryHook& hook, Registers&& registers)
{
    if (!operation.valid()) {
        registers.fail("coverage query kind is invalid");
    }
    if (!hook) {
        registers.fail("coverage query service is unavailable");
    }
    auto value = hook(operation,
        operation.of_object()
            ? registers.read(operation.object, 64U).low_word().aval
            : 0U);
    if (value.width() != 64U || value.is_logic9()) {
        registers.fail("coverage query service returned an invalid real payload");
    }
    registers.write(operation.destination, std::move(value));
}

} // namespace fsim::runtime::simir
