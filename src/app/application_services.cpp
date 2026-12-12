// SPDX-License-Identifier: Apache-2.0
#include "application_internal.hpp"
#include "application_workspace.hpp"
#include "application_workspace_systemc.hpp"
#include "fsim/cli/driver.hpp"
#include "fsim/diagnostic/diagnostic.hpp"
#include "fsim/project/configuration.hpp"
#include "fsim/project/project.hpp"
#include "tcl.hpp"
#include <iostream>
#include <istream>
#include <ostream>
#include <utility>

namespace fsim::app {
using namespace application_detail;

namespace {

// A design file a run loaded that changed before its VHDL HIR was read
// (DesignArtifactChanged, Q-C4-9) is reported as FSIM-WS-006, not as an
// unhandled command failure (audit F13).
cli::Handler reporting_changed_design(cli::Handler handler) {
  return [handler = std::move(handler)](
             const cli::Invocation& invocation,
             const project::Config& config,
             diagnostic::Engine& diagnostics,
             std::ostream& output,
             std::ostream& error) {
    try {
      return handler(invocation, config, diagnostics, output, error);
    } catch (const DesignArtifactChanged& changed) {
      diagnostics.error("FSIM-WS-006", changed.what());
      return 1;
    }
  };
}

} // namespace

cli::Services make_cli_services(std::istream& input) {
  cli::Handler tcl =
      [&input](
          const cli::Invocation& invocation,
          const project::Config& config,
          diagnostic::Engine& diagnostics,
          std::ostream& output,
          std::ostream& error) {
        return handle_tcl(
            invocation,
            config,
            diagnostics,
            input,
            output,
            error);
      };
  tcl = reporting_changed_design(std::move(tcl));
  cli::Services services {
      handle_check,
      handle_build,
      reporting_changed_design(handle_run),
      tcl,
      std::move(tcl),
      handle_workspace_compile,
      handle_workspace_elaborate,
      reporting_changed_design(handle_workspace_simulate),
      handle_workspace_systemc_compile,
      handle_workspace_systemc_link,
      handle_coverage_merge,
      handle_coverage_report,
      handle_workspace_library,
      handle_workspace_library,
      handle_workspace_library,
      handle_workspace_library,
      handle_workspace_library,
      handle_workspace_library};
  services.load_configuration = static_cast<bool (*)(const cli::Invocation&,
      project::Configuration&, diagnostic::Engine&)>(load_configuration_scripts);
  services.snapshot_info = handle_workspace_snapshot_info;
  return services;
}

cli::Services make_cli_services() {
  return make_cli_services(std::cin);
}

cli::Services make_stdio_cli_services() {
  auto services = make_cli_services();
  services.stdio_run = reporting_changed_design(handle_run_stdio);
  services.stdio_simulate = reporting_changed_design(handle_workspace_simulate_stdio);
  return services;
}


} // namespace fsim::app
