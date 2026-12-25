// SPDX-License-Identifier: Apache-2.0
#include "application_uvm_report_methods.hpp"

#include <algorithm>
#include <stdexcept>
#include <utility>

namespace fsim::app {

std::optional<runtime::PackedLogic4> invoke_uvm_report_setting(
    runtime::SystemVerilogUvmReportService& reports,
    const support::UvmRole method,
    const runtime::SystemVerilogClassHandle object,
    const std::span<const runtime::PackedLogic4> actuals,
    const std::span<const std::string> string_actuals,
    const std::uint64_t now)
{
    using runtime::PackedLogic4;
    using runtime::SystemVerilogUvmReportAction;
    using runtime::SystemVerilogUvmReportSeverity;
    using support::UvmRole;
    const auto word = [&](const std::size_t index) {
        if (index >= actuals.size() || actuals[index].low_word().bval != 0U) {
            throw std::invalid_argument {
                "a UVM report setting requires a known value"
            };
        }
        return static_cast<std::uint32_t>(actuals[index].low_word().aval);
    };
    const auto number = [&](const std::size_t index) {
        return static_cast<std::int32_t>(word(index));
    };
    const auto text = [&](const std::size_t index) {
        if (index >= string_actuals.size()) {
            throw std::invalid_argument {
                "a UVM report setting requires a string"
            };
        }
        return string_actuals[index];
    };
    const auto severity = [&](const std::size_t index) {
        return static_cast<SystemVerilogUvmReportSeverity>(word(index) & 3U);
    };
    const auto action = [&](const std::size_t index) {
        return static_cast<SystemVerilogUvmReportAction>(word(index));
    };
    const auto file = [&](const std::size_t index) {
        return static_cast<std::uint64_t>(word(index));
    };
    // A count is an int; the service holds none below zero.
    const auto count = [&](const std::size_t index) {
        return static_cast<std::uint64_t>(std::max(number(index), 0));
    };
    const auto integer = [](const std::uint64_t value) {
        return PackedLogic4::from_aval_bval(
            32U, static_cast<std::uint32_t>(value), 0U);
    };
    const auto done = PackedLogic4::from_aval_bval(1U, 0U, 0U);
    auto& server = reports.server();
    switch (method) {
    case UvmRole::report_set_verbosity_level:
        reports.set_verbosity(object, number(0U));
        return done;
    case UvmRole::report_set_id_verbosity:
        reports.set_id_verbosity(object, text(0U), number(1U));
        return done;
    case UvmRole::report_set_severity_id_verbosity:
        reports.set_severity_id_verbosity(object, severity(0U), text(1U), number(2U));
        return done;
    case UvmRole::report_set_severity_action:
        reports.set_severity_action(object, severity(0U), action(1U));
        return done;
    case UvmRole::report_set_id_action:
        reports.set_id_action(object, text(0U), action(1U));
        return done;
    case UvmRole::report_set_severity_id_action:
        reports.set_severity_id_action(object, severity(0U), text(1U), action(2U));
        return done;
    case UvmRole::report_set_default_file:
        reports.set_default_file(object, file(0U));
        return done;
    case UvmRole::report_set_id_file:
        reports.set_id_file(object, text(0U), file(1U));
        return done;
    case UvmRole::report_set_severity_file:
        reports.set_severity_file(object, severity(0U), file(1U));
        return done;
    case UvmRole::report_set_severity_id_file:
        reports.set_severity_id_file(object, severity(0U), text(1U), file(2U));
        return done;
    case UvmRole::report_set_verbosity_level_hier:
        reports.set_verbosity_hier(object, number(0U));
        return done;
    case UvmRole::report_set_id_verbosity_hier:
        reports.set_id_verbosity_hier(object, text(0U), number(1U));
        return done;
    case UvmRole::report_set_severity_id_verbosity_hier:
        reports.set_severity_id_verbosity_hier(object, severity(0U), text(1U), number(2U));
        return done;
    case UvmRole::report_set_severity_action_hier:
        reports.set_severity_action_hier(object, severity(0U), action(1U));
        return done;
    case UvmRole::report_set_id_action_hier:
        reports.set_id_action_hier(object, text(0U), action(1U));
        return done;
    case UvmRole::report_set_severity_id_action_hier:
        reports.set_severity_id_action_hier(object, severity(0U), text(1U), action(2U));
        return done;
    case UvmRole::report_set_default_file_hier:
        reports.set_default_file_hier(object, file(0U));
        return done;
    case UvmRole::report_set_id_file_hier:
        reports.set_id_file_hier(object, text(0U), file(1U));
        return done;
    case UvmRole::report_set_severity_file_hier:
        reports.set_severity_file_hier(object, severity(0U), file(1U));
        return done;
    case UvmRole::report_set_severity_id_file_hier:
        reports.set_severity_id_file_hier(object, severity(0U), text(1U), file(2U));
        return done;
    case UvmRole::report_set_severity_override:
        reports.set_severity_override(object, severity(0U), severity(1U));
        return done;
    case UvmRole::report_set_severity_id_override:
        reports.set_severity_id_override(
            object, severity(0U), text(1U), severity(2U));
        return done;
    case UvmRole::report_get_max_verbosity_level:
        return integer(static_cast<std::uint32_t>(reports.policy(
            object, SystemVerilogUvmReportSeverity::Info).verbosity));
    case UvmRole::report_get_file_handle:
        return integer(reports.policy(object, severity(0U), text(1U)).file);
    case UvmRole::report_set_max_quit_count:
    case UvmRole::server_set_max_quit_count: {
        const auto held = server.max_quit_count();
        const bool overridable = method == UvmRole::report_set_max_quit_count
            || (word(1U) & 1U) != 0U;
        if (!server.set_max_quit_count(count(0U), overridable)) {
            runtime::SystemVerilogUvmReportRequest request;
            request.report_object = object;
            request.severity = SystemVerilogUvmReportSeverity::Info;
            request.id = "NOMAXQUITOVR";
            request.message = "The max quit count setting of "
                + std::to_string(held) + " is not overridable to "
                + std::to_string(number(0U))
                + " due to a previous setting.";
            request.verbosity = 0;
            request.timestamp = now;
            (void)reports.report(request);
        }
        return done;
    }
    case UvmRole::server_get_max_quit_count:
        return integer(server.max_quit_count());
    case UvmRole::server_get_quit_count:
        return integer(server.quit_count());
    case UvmRole::server_set_quit_count:
        server.set_quit_count(count(0U));
        return done;
    case UvmRole::server_get_severity_count:
        return integer(server.severity_count(severity(0U)));
    case UvmRole::server_set_severity_count:
        server.set_severity_count(severity(0U), count(1U));
        return done;
    case UvmRole::server_get_id_count:
        return integer(server.id_count(text(0U)));
    case UvmRole::server_set_id_count:
        server.set_id_count(text(0U), count(1U));
        return done;
    default:
        return std::nullopt;
    }
}

} // namespace fsim::app
