// SPDX-License-Identifier: Apache-2.0
#include "fsim/app/application.hpp"
#include "fsim/app/built_project.hpp"
#include "fsim/semantic/vhdl_hir.hpp"
#include "fsim/runtime/simir.hpp"
#include "fsim/app/design_artifact.hpp"

#include "fsim/runtime/scheduler.hpp"
#include "../../src/app/application_simulation_internal.hpp"
#include "../../src/runtime/simir_internal.hpp"
#include "fsim/support/environment.hpp"
#include "fsim/runtime/vcd_writer.hpp"

#include <algorithm>
#include <array>
#include <cassert>
#include <chrono>
#include <cstdint>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <optional>
#include <sstream>
#include <string>
#include <string_view>
#include <system_error>
#include <tuple>
#include <utility>
#include <vector>

namespace fsim::runtime::simir {

struct NativeRegionAllocationTestAccess {
  struct SignalMetadata {
    std::optional<std::pair<SimulationTick, std::uint64_t>> event;
    std::optional<std::pair<SimulationTick, std::uint64_t>> transaction;
    std::uint64_t revision{};

    friend bool operator==(
        const SignalMetadata&, const SignalMetadata&) = default;
  };

  [[nodiscard]] static SchedulerBatchCompactionStats generic_ticket_stats(
      const fsim::app::Simulation& simulation) noexcept {
    return simulation.impl_->interpreter->scheduler()
        .generic_batch_compaction_stats();
  }

  [[nodiscard]] static SignalMetadata signal_metadata(
      const fsim::app::Simulation& simulation, const SignalId signal) {
    const auto& state = *simulation.impl_->interpreter->impl_;
    return { state.signal_events.at(signal),
      state.signal_transactions.at(signal),
      state.signal_value_revisions.at(signal) };
  }

  [[nodiscard]] static bool process_queued(
      const fsim::app::Simulation& simulation, const ProcessId process) {
    const auto& state = *simulation.impl_->interpreter->impl_;
    return process < state.processes.size() && state.processes[process].queued;
  }

  [[nodiscard]] static bool process_waiting_on_static(
      const fsim::app::Simulation& simulation, const ProcessId process) {
    const auto& state = *simulation.impl_->interpreter->impl_;
    return process < state.processes.size()
        && state.processes[process].waiting_on_static;
  }

  [[nodiscard]] static SchedulerOrderKey reserve_order_key(
      fsim::app::Simulation& simulation, const StableOrder order) {
    return simulation.impl_->interpreter->scheduler().reserve_order_key(order);
  }

};

} // namespace fsim::runtime::simir

namespace {

using NativeAccess
    = fsim::runtime::simir::NativeRegionAllocationTestAccess;
using ProcessId = fsim::runtime::simir::ProcessId;
using SignalMetadata = NativeAccess::SignalMetadata;

void set_environment_variable(const char* const name, const char* const value)
{
#if defined(_WIN32)
  const auto result = ::_putenv_s(name, value == nullptr ? "" : value);
#else
  const auto result = value == nullptr
      ? ::unsetenv(name)
      : ::setenv(name, value, 1);
#endif
  if (result != 0) {
    std::abort();
  }
}

class ScopedEnvironment final {
public:
  ScopedEnvironment(const char* const name, const char* const value)
      : name_(name)
      , previous_(fsim::support::environment_variable(name)) {
    set_environment_variable(name_.c_str(), value);
  }

  ~ScopedEnvironment() {
    set_environment_variable(name_.c_str(),
        previous_ ? previous_->c_str() : nullptr);
  }

  ScopedEnvironment(const ScopedEnvironment&) = delete;
  ScopedEnvironment& operator=(const ScopedEnvironment&) = delete;

private:
  std::string name_;
  std::optional<std::string> previous_;
};

struct TemporaryDirectory {
  std::filesystem::path path;

  ~TemporaryDirectory() {
    std::error_code error;
    std::filesystem::remove_all(path, error);
  }
};

struct Change {
  std::string signal;
  std::string value;
  fsim::runtime::SimulationTick time{};
  std::uint64_t delta{};

  friend bool operator==(const Change&, const Change&) = default;
};

struct Capture {
  fsim::runtime::RunResult result;
  std::vector<Change> changes;
  std::vector<std::pair<std::string, std::string>> final_values;
  std::string vcd;
  std::string resolution;
  std::size_t compiled_processes{};
  fsim::app::NativeCacheStatistics native_cache;
};

fsim::project::Config make_config(
    const std::filesystem::path& directory,
    const std::filesystem::path& source,
    const fsim::project::Optimization optimization) {
  fsim::project::Config config;
  config.base_directory = directory;
  config.project.name = "vhdl-projected";
  config.project.top = "vhdl:work.vhdl_projected(rtl)";
  config.project.time_resolution = "auto";
  config.build.optimization = optimization;
  config.build.cache_path =
      directory
      / (optimization == fsim::project::Optimization::o0
             ? "cache-o0"
             : "cache-o2");
  config.run.max_deltas = 1000;
  fsim::project::SourceSet sources;
  sources.language = fsim::project::Language::vhdl;
  sources.standard = "2008";
  sources.library = "work";
  sources.files.push_back(source);
  config.source_sets.push_back(std::move(sources));
  return config;
}

Capture run_once(
    const fsim::project::Config& config,
    const fsim::app::SimulationEngine engine) {
  fsim::diagnostic::Engine diagnostics;
  auto project = fsim::app::build_project(config, diagnostics);
  if (!project) {
    for (const auto& diagnostic : diagnostics.diagnostics()) {
      std::cerr << diagnostic.code << ": "
                << diagnostic.message << '\n';
    }
  }
  assert(project);

  Capture capture;
  capture.resolution = project->time_resolution;
  fsim::app::Simulation simulation{
      std::move(*project), config.run.max_deltas, engine};
  capture.compiled_processes = simulation.compiled_process_count();
  capture.native_cache = simulation.native_cache_statistics();

  constexpr std::array<std::string_view, 15> names{
      "vhdl_projected.default_output",
      "vhdl_projected.explicit_output",
      "vhdl_projected.transport_output",
      "vhdl_projected.selected_output",
      "vhdl_projected.slice_output",
      "vhdl_projected.conditional_output",
      "vhdl_projected.sequential_output",
      "vhdl_projected.waveform_output",
      "vhdl_projected.waveform_slice_output",
      "vhdl_projected.conditional_waveform_output",
      "vhdl_projected.selected_waveform_output",
      "vhdl_projected.resolved_output",
      "vhdl_projected.delta_output",
      "vhdl_projected.forced_output",
      "vhdl_projected.forced_driver_output"};
  std::array<fsim::runtime::simir::SignalId, names.size()> signals{};
  std::array<fsim::runtime::VcdSignal, names.size()> vcd_signals{};
  std::ostringstream vcd_output;
  fsim::runtime::VcdWriter vcd(
      vcd_output, capture.resolution, 128);
  for (std::size_t index = 0; index < names.size(); ++index) {
    const auto signal = simulation.find_signal(names[index]);
    assert(signal);
    signals[index] = *signal;
    vcd_signals[index] = vcd.declare_signal(
        std::string{names[index]},
        names[index].find("slice") != std::string_view::npos
            ? 4U
            : 1U);
  }
  vcd.begin(simulation.now());
  for (std::size_t index = 0; index < signals.size(); ++index) {
    vcd.change(
        vcd_signals[index], simulation.read_signal(signals[index]));
  }
  simulation.set_signal_change_hook(
      [&](const fsim::runtime::simir::SignalId signal,
          const fsim::runtime::PackedLogic4& value,
          const fsim::runtime::SimulationTick time,
          const std::uint64_t delta) {
        const auto found =
            std::find(signals.begin(), signals.end(), signal);
        if (found == signals.end()) {
          return;
        }
        const auto index = static_cast<std::size_t>(
            std::distance(signals.begin(), found));
        capture.changes.push_back(
            {
                std::string{names[index]},
                value.to_msb_string(),
                time,
                delta});
        vcd.set_time(time);
        vcd.change(vcd_signals[index], value);
      });
  capture.result = simulation.run();
  for (std::size_t index = 0; index < signals.size(); ++index) {
    capture.final_values.emplace_back(
        names[index],
        simulation.read_signal(signals[index]).to_msb_string());
  }
  vcd.flush();
  capture.vcd = vcd_output.str();
  return capture;
}

std::vector<std::pair<std::string, fsim::runtime::SimulationTick>>
changes_for(
    const Capture& capture,
    const std::string_view signal) {
  std::vector<std::pair<
      std::string,
      fsim::runtime::SimulationTick>> result;
  for (const auto& change : capture.changes) {
    if (change.signal == signal) {
      result.emplace_back(change.value, change.time);
    }
  }
  return result;
}

std::vector<std::tuple<
    std::string,
    fsim::runtime::SimulationTick,
    std::uint64_t>>
changes_with_delta(
    const Capture& capture,
    const std::string_view signal) {
  std::vector<std::tuple<
      std::string,
      fsim::runtime::SimulationTick,
      std::uint64_t>> result;
  for (const auto& change : capture.changes) {
    if (change.signal == signal) {
      result.emplace_back(change.value, change.time, change.delta);
    }
  }
  return result;
}

void verify_capture(const Capture& capture) {
  using TimedValue =
      std::pair<std::string, fsim::runtime::SimulationTick>;
  assert(capture.result.status == fsim::runtime::RunStatus::completed);
  assert(capture.result.time == 33);
  assert(capture.resolution == "1ps");
  assert((
      changes_for(capture, "vhdl_projected.default_output")
      == std::vector<TimedValue>{{"0", 5}}));
  assert((
      changes_for(capture, "vhdl_projected.explicit_output")
      == std::vector<TimedValue>{
          {"0", 5}, {"1", 25}, {"0", 28}}));
  assert((
      changes_for(capture, "vhdl_projected.transport_output")
      == std::vector<TimedValue>{
          {"0", 5}, {"1", 25}, {"0", 27}}));
  assert((
      changes_for(capture, "vhdl_projected.selected_output")
      == std::vector<TimedValue>{
          {"0", 4}, {"1", 24}, {"0", 27}}));
  assert((
      changes_for(capture, "vhdl_projected.slice_output")
      == std::vector<TimedValue>{
          {"U00U", 3}, {"U11U", 23}}));
  assert((
      changes_for(capture, "vhdl_projected.conditional_output")
      == std::vector<TimedValue>{
          {"0", 6}, {"1", 20}, {"0", 22}}));
  assert((
      changes_for(capture, "vhdl_projected.sequential_output")
      == std::vector<TimedValue>{
          {"0", 0}, {"1", 25}, {"0", 28}}));
  assert((
      changes_for(capture, "vhdl_projected.waveform_output")
      == std::vector<TimedValue>{
          {"0", 1}, {"1", 4}, {"0", 7}}));
  assert((
      changes_for(capture, "vhdl_projected.waveform_slice_output")
      == std::vector<TimedValue>{
          {"U00U", 2}, {"U11U", 5}}));
  assert((
      changes_for(capture, "vhdl_projected.conditional_waveform_output")
      == std::vector<TimedValue>{
          {"1", 21}, {"0", 23}}));
  assert((
      changes_for(capture, "vhdl_projected.selected_waveform_output")
      == std::vector<TimedValue>{
          {"1", 22}, {"0", 25}}));
  assert((
      changes_for(capture, "vhdl_projected.resolved_output")
      == std::vector<TimedValue>{
          {"0", 1}, {"X", 21}, {"1", 23}, {"0", 24}}));
  assert((
      changes_with_delta(capture, "vhdl_projected.delta_output")
      == std::vector<std::tuple<
          std::string,
          fsim::runtime::SimulationTick,
          // The first simulation cycle at time zero is delta 1 (owner
          // decision 11-14): delta_source updates in cycle 1, delta_middle
          // in cycle 2, delta_output in cycle 3 (IEEE 1076-2019 14.7.5).
          std::uint64_t>>{{"0", 0, 3}}));
  assert((
      changes_for(capture, "vhdl_projected.forced_output")
      == std::vector<TimedValue>{
          {"0", 0}, {"1", 2}, {"0", 6}}));
  assert((
      changes_for(capture, "vhdl_projected.forced_driver_output")
      == std::vector<TimedValue>{
          {"0", 0}, {"X", 2}, {"0", 6}}));
  assert(capture.vcd.find("$timescale 1ps $end")
         != std::string::npos);
  assert(capture.vcd.find("#28") != std::string::npos);
}

void verify_invalid_rejection(
    const std::filesystem::path& directory) {
  const auto source = directory / "invalid_rejection.vhd";
  {
    std::ofstream output(source, std::ios::binary);
    output << R"(
library ieee; use ieee.std_logic_1164.all; entity invalid_rejection is
end entity;
architecture rtl of invalid_rejection is
  signal result : std_logic;
begin
  result <= reject 6 ps inertial '1' after 5 ps;
end architecture;
)";
    assert(output.good());
  }
  auto config = make_config(
      directory, source, fsim::project::Optimization::o2);
  config.project.top =
      "vhdl:work.invalid_rejection(rtl)";
  fsim::diagnostic::Engine diagnostics;
  assert(!fsim::app::build_project(config, diagnostics));
  assert(std::ranges::any_of(
      diagnostics.diagnostics(),
      [](const auto& diagnostic) {
        return diagnostic.code == "FSIM-VHDL-SEM-032";
      }));

  const auto inexact_source =
      directory / "inexact_rejection.vhd";
  {
    std::ofstream output(inexact_source, std::ios::binary);
    output << R"(
library ieee; use ieee.std_logic_1164.all; entity inexact_rejection is
end entity;
architecture rtl of inexact_rejection is
  signal result : std_logic;
begin
  result <= reject 1 ps inertial '1' after 2 ps;
end architecture;
)";
    assert(output.good());
  }
  auto inexact_config = make_config(
      directory,
      inexact_source,
      fsim::project::Optimization::o2);
  inexact_config.project.top =
      "vhdl:work.inexact_rejection(rtl)";
  inexact_config.project.time_resolution = "2ps";
  fsim::diagnostic::Engine inexact_diagnostics;
  assert(!fsim::app::build_project(
      inexact_config, inexact_diagnostics));
  assert(std::ranges::any_of(
      inexact_diagnostics.diagnostics(),
      [](const auto& diagnostic) {
        return diagnostic.code == "FSIM-TIME-0003";
      }));

  const auto unordered_source =
      directory / "unordered_waveform.vhd";
  {
    std::ofstream output(unordered_source, std::ios::binary);
    output << R"(
library ieee; use ieee.std_logic_1164.all; entity unordered_waveform is
end entity;
architecture rtl of unordered_waveform is
  signal result : std_logic;
begin
  result <= transport '1' after 5 ps, '0' after 5 ps;
end architecture;
)";
    assert(output.good());
  }
  auto unordered_config = make_config(
      directory,
      unordered_source,
      fsim::project::Optimization::o2);
  unordered_config.project.top =
      "vhdl:work.unordered_waveform(rtl)";
  fsim::diagnostic::Engine unordered_diagnostics;
  assert(!fsim::app::build_project(
      unordered_config, unordered_diagnostics));
  assert(std::ranges::any_of(
      unordered_diagnostics.diagnostics(),
      [](const auto& diagnostic) {
        return diagnostic.code == "FSIM-VHDL-SEM-034";
      }));
}

void verify_sequential_block_runtime(
    const std::filesystem::path& directory) {
  const auto block_directory = directory / "sequential-block-2019";
  std::filesystem::create_directories(block_directory);
  const auto source = block_directory / "sequential_block_runtime.vhd";
  {
    std::ofstream output(source, std::ios::binary);
    output << R"(
entity sequential_block_runtime is
end entity;
architecture rtl of sequential_block_runtime is
  type Bit_Pointer is access bit;
  signal wait_value : integer := 0;
  signal return_value : integer := 0;
  signal reentry_value : integer := 0;
  procedure leave_nested(variable target : out integer) is
  begin
    returned : block is
      variable local_value : integer := 7;
      variable transient : Bit_Pointer;
    begin
      transient := new bit;
      target := local_value;
      return;
      target := 99;
    end block returned;
  end procedure;
begin
  exercise : process
    variable result : integer := 0;
    variable iteration : integer := 0;
    variable total : integer := 0;
  begin
    delayed : block is
      variable retained : integer := 2;
    begin
      retained := retained + 1;
      wait for 2 ns;
      retained := retained + 2;
      wait_value <= retained;
    end block delayed;

    leave_nested(result);
    return_value <= result;

    while iteration < 2 loop
      iteration := iteration + 1;
      repeated : block is
        variable fresh : integer := 3;
      begin
        fresh := fresh + iteration;
        total := total + fresh;
      end block repeated;
    end loop;
    reentry_value <= total;
    wait;
  end process;
end architecture;
)";
    assert(output.good());
  }

  struct Result {
    fsim::runtime::RunResult run;
    std::array<std::uint64_t, 3> values{};
    std::size_t compiled_processes{};
  };
  const auto run = [&](const fsim::project::Optimization optimization,
                       const fsim::app::SimulationEngine engine) {
    auto config = make_config(block_directory, source, optimization);
    config.project.name = "vhdl-2019-sequential-block-runtime";
    config.project.top = "vhdl:work.sequential_block_runtime(rtl)";
    // The expected times count nanoseconds; "auto" resolves to 1 fs.
    config.project.time_resolution = "1ns";
    config.source_sets.front().standard = "2019";
    config.build.cache_path = block_directory
        / (optimization == fsim::project::Optimization::o0
               ? "cache-o0"
               : "cache-o2");
    fsim::diagnostic::Engine diagnostics;
    auto project = fsim::app::build_project(config, diagnostics);
    if (!project) {
      for (const auto& diagnostic : diagnostics.diagnostics()) {
        std::cerr << diagnostic.code << ": "
                  << diagnostic.message << '\n';
      }
    }
    assert(project);
    assert(std::ranges::any_of(
        project->design.processes().front().operations,
        [](const auto& operation) {
          return fsim::runtime::simir::operation_get_if<
                     fsim::runtime::simir::DeleteContainer>(&operation)
              != nullptr;
        }));
    for (const std::string_view label : {
             "delayed", "returned", "repeated"}) {
      const auto block = std::ranges::find(
          project->vhdl_hir.get().statements(), label,
          &fsim::semantic::vhdl::Statement::label);
      assert(
          block != project->vhdl_hir.get().statements().end()
          && block->kind == fsim::semantic::vhdl::StatementKind::block
          && block->nested_scope);
    }
    fsim::app::Simulation simulation{
        std::move(*project), config.run.max_deltas, engine};
    const auto waited = simulation.find_signal(
        "sequential_block_runtime.wait_value");
    const auto returned = simulation.find_signal(
        "sequential_block_runtime.return_value");
    const auto reentered = simulation.find_signal(
        "sequential_block_runtime.reentry_value");
    assert(waited && returned && reentered);
    Result result;
    result.compiled_processes = simulation.compiled_process_count();
    result.run = simulation.run();
    result.values = {
        simulation.read_signal(*waited).low_word().aval,
        simulation.read_signal(*returned).low_word().aval,
        simulation.read_signal(*reentered).low_word().aval};
    return result;
  };

  for (const auto optimization : {
           fsim::project::Optimization::o0,
           fsim::project::Optimization::o2}) {
    const auto reference = run(
        optimization, fsim::app::SimulationEngine::interpreter);
    const auto cold = run(
        optimization, fsim::app::SimulationEngine::compiled);
    const auto warm = run(
        optimization, fsim::app::SimulationEngine::compiled);
    constexpr std::array<std::uint64_t, 3> expected{5, 7, 9};
    assert(
        reference.run.status == fsim::runtime::RunStatus::completed
        && reference.run.time == 2
        && reference.values == expected
        && cold.run.status == reference.run.status
        && cold.run.time == reference.run.time
        && cold.values == reference.values
        && warm.run.status == reference.run.status
        && warm.run.time == reference.run.time
        && warm.values == reference.values);
  }

  const auto exception_source =
      block_directory / "sequential_block_exception.vhd";
  {
    std::ofstream output(exception_source, std::ios::binary);
    output << R"(
entity sequential_block_exception is
end entity;
architecture rtl of sequential_block_exception is
begin
  exercise : process
  begin
    failing : block is
      variable retained : integer := 4;
    begin
      wait for 1 ns;
      retained := retained + 1;
      assert retained = 0
        report "sequential block exception propagated"
        severity failure;
    end block failing;
    wait;
  end process;
end architecture;
)";
    assert(output.good());
  }
  for (const auto optimization : {
           fsim::project::Optimization::o0,
           fsim::project::Optimization::o2}) {
    for (const auto engine : {
             fsim::app::SimulationEngine::interpreter,
             fsim::app::SimulationEngine::compiled}) {
      auto config = make_config(
          block_directory, exception_source, optimization);
      config.project.name = "vhdl-2019-sequential-block-exception";
      config.project.top =
          "vhdl:work.sequential_block_exception(rtl)";
      config.source_sets.front().standard = "2019";
      config.build.cache_path = block_directory
          / (optimization == fsim::project::Optimization::o0
                 ? "exception-cache-o0"
                 : "exception-cache-o2");
      fsim::diagnostic::Engine diagnostics;
      auto project = fsim::app::build_project(config, diagnostics);
      if (!project) {
        for (const auto& diagnostic : diagnostics.diagnostics()) {
          std::cerr << diagnostic.code << ": "
                    << diagnostic.message << '\n';
        }
      }
      assert(project);
      assert(std::ranges::any_of(
          project->design.processes().front().operations,
          [](const auto& operation) {
            const auto* point =
                fsim::runtime::simir::operation_get_if<
                    fsim::runtime::simir::DebugPoint>(&operation);
            return point != nullptr
                && point->scope.find(".failing")
                    != std::string::npos;
          }));
      fsim::app::Simulation simulation{
          std::move(*project), config.run.max_deltas, engine};
      bool propagated = false;
      try {
        (void)simulation.run();
      } catch (const fsim::runtime::simir::AssertionError& error) {
        propagated = std::string_view{error.what()}.find(
                         "sequential block exception propagated")
                != std::string_view::npos
            && error.source().path.ends_with(
                "sequential_block_exception.vhd")
            && error.source().line != 0;
      }
      assert(propagated);
    }
  }
}

void verify_executable_hir(const fsim::project::Config& config) {
  fsim::diagnostic::Engine diagnostics;
  auto checked = fsim::app::check_project(config, diagnostics);
  if (!checked) {
    for (const auto& diagnostic : diagnostics.diagnostics()) {
      std::cerr << diagnostic.code << ": " << diagnostic.message << '\n';
    }
  }
  assert(checked);
  const auto architecture = std::ranges::find_if(
      checked->vhdl_hir.units(), [](const auto& unit) {
        return unit.kind
                   == fsim::semantic::vhdl::UnitKind::architecture
            && unit.name == "rtl"
            && unit.primary_name == "vhdl_projected";
      });
  assert(architecture != checked->vhdl_hir.units().end());
  assert(architecture->disconnection_specifications.size() == 3);
  const auto& named_disconnection
      = architecture->disconnection_specifications[0];
  assert(
      named_disconnection.selection
          == fsim::semantic::vhdl::DisconnectionSelection::explicit_names
      && named_disconnection.signals.size() == 2
      && named_disconnection.signals[0].canonical == "default_drive"
      && named_disconnection.signals[1].canonical == "explicit_drive"
      && named_disconnection.type_mark.canonical == "std_logic"
      && named_disconnection.delay.primary.expression
      && named_disconnection.source.valid()
      && named_disconnection.origin.valid());
  assert(
      architecture->disconnection_specifications[1].selection
          == fsim::semantic::vhdl::DisconnectionSelection::all
      && architecture->disconnection_specifications[1]
             .delay.primary.magnitude == 3
      && architecture->disconnection_specifications[1]
             .delay.primary.unit == "ps");
  assert(
      architecture->disconnection_specifications[2].selection
          == fsim::semantic::vhdl::DisconnectionSelection::others
      && architecture->disconnection_specifications[2]
             .delay.primary.magnitude == 4
      && architecture->disconnection_specifications[2]
             .delay.primary.unit == "ps");

  const auto generated_disconnections = std::ranges::find(
      architecture->generates,
      std::string { "retained_disconnections" },
      &fsim::semantic::vhdl::GenerateRegion::label);
  assert(generated_disconnections != architecture->generates.end());
  assert(
      generated_disconnections->disconnection_specifications.size() == 1
      && generated_disconnections->disconnection_specifications.front()
             .selection
          == fsim::semantic::vhdl::DisconnectionSelection::all
      && generated_disconnections->disconnection_specifications.front()
             .delay.primary.expression);
  const auto nested_disconnections = std::ranges::find(
      generated_disconnections->nested,
      std::string { "nested_disconnections" },
      &fsim::semantic::vhdl::GenerateRegion::label);
  assert(nested_disconnections != generated_disconnections->nested.end());
  assert(
      nested_disconnections->disconnection_specifications.size() == 1
      && nested_disconnections->disconnection_specifications.front()
             .selection
          == fsim::semantic::vhdl::DisconnectionSelection::others);
  const auto alternative_disconnections = std::ranges::find_if(
      generated_disconnections->nested,
      [](const auto& region) {
        return region.disconnection_specifications.size() == 1
            && region.disconnection_specifications.front().selection
                == fsim::semantic::vhdl::DisconnectionSelection::
                    explicit_names;
      });
  assert(alternative_disconnections
      != generated_disconnections->nested.end());
  assert(
      alternative_disconnections->disconnection_specifications.front()
          .signals.front().canonical == "alternative_guarded");

  fsim::diagnostic::Engine codec_diagnostics;
  const auto encoded = fsim::app::serialize_vhdl_hir_state(
      checked->vhdl_hir, checked->semantics, codec_diagnostics);
  assert(encoded && !codec_diagnostics.has_error());
  auto restored = fsim::app::deserialize_vhdl_hir_state(
      *encoded, "vhdl-disconnection-hir.bin", checked->semantics,
      codec_diagnostics);
  assert(restored && !codec_diagnostics.has_error());
  const auto restored_architecture = std::ranges::find_if(
      restored->units(), [](const auto& unit) {
        return unit.kind
                   == fsim::semantic::vhdl::UnitKind::architecture
            && unit.name == "rtl"
            && unit.primary_name == "vhdl_projected";
      });
  assert(restored_architecture != restored->units().end());
  assert(
      restored_architecture->disconnection_specifications.size() == 3
      && restored_architecture->disconnection_specifications.front()
             .delay.primary.expression
          == named_disconnection.delay.primary.expression);
  assert(fsim::app::serialize_vhdl_hir_state(
             *restored, checked->semantics, codec_diagnostics)
      == encoded);
  auto invalid = *restored;
  auto invalid_architecture = std::ranges::find_if(
      invalid.mutable_units(), [](const auto& unit) {
        return unit.kind
                   == fsim::semantic::vhdl::UnitKind::architecture
            && unit.name == "rtl"
            && unit.primary_name == "vhdl_projected";
      });
  assert(invalid_architecture != invalid.mutable_units().end());
  invalid_architecture->disconnection_specifications.front().selection
      = static_cast<fsim::semantic::vhdl::DisconnectionSelection>(255);
  fsim::diagnostic::Engine invalid_codec_diagnostics;
  assert(!fsim::app::serialize_vhdl_hir_state(
      invalid, checked->semantics, invalid_codec_diagnostics));
  assert(invalid_codec_diagnostics.has_error());

  const auto reject_top_level_hir_corruption = [&](auto mutate) {
    auto corrupted = *restored;
    mutate(corrupted);
    fsim::diagnostic::Engine corruption_diagnostics;
    assert(!fsim::app::serialize_vhdl_hir_state(
        corrupted, checked->semantics, corruption_diagnostics));
    assert(corruption_diagnostics.has_error());
  };
  auto instance_semantics = checked->semantics;
  auto instance_hir = *restored;
  const auto instance_id = instance_semantics.add_instance(
      architecture->scope, "validation_instance", "vhdl_projected",
      architecture->source, architecture->origin);
  fsim::semantic::vhdl::Instance validation_instance;
  validation_instance.id = instance_id;
  validation_instance.scope = architecture->scope;
  validation_instance.target.spelling = "vhdl_projected";
  validation_instance.target.canonical = "vhdl_projected";
  validation_instance.name = "validation_instance";
  validation_instance.source = architecture->source;
  validation_instance.origin = architecture->origin;
  instance_hir.mutable_instances().push_back(validation_instance);
  fsim::diagnostic::Engine instance_diagnostics;
  assert(fsim::app::serialize_vhdl_hir_state(
      instance_hir, instance_semantics, instance_diagnostics));
  assert(!instance_diagnostics.has_error());
  instance_hir.mutable_instances().push_back(validation_instance);
  fsim::diagnostic::Engine duplicate_instance_diagnostics;
  assert(!fsim::app::serialize_vhdl_hir_state(
      instance_hir, instance_semantics, duplicate_instance_diagnostics));
  assert(duplicate_instance_diagnostics.has_error());
  assert(!restored->overload_sets().empty());
  reject_top_level_hir_corruption([](auto& hir) {
    hir.mutable_overload_sets().push_back(hir.overload_sets().front());
  });
  reject_top_level_hir_corruption([](auto& hir) {
    hir.mutable_overload_sets().front().canonical_name.clear();
  });
  reject_top_level_hir_corruption([](auto& hir) {
    auto& overload = hir.mutable_overload_sets().front();
    overload.declarations.push_back(overload.declarations.front());
  });
  assert(architecture->processes.size() == 5);
  assert(std::ranges::any_of(
      checked->vhdl_hir.processes(),
      [](const auto& process) {
        return process.name == "settled_observer"
            && process.postponed;
      }));
  assert(std::ranges::any_of(
      checked->vhdl_hir.statements(),
      [](const auto& statement) {
        return statement.label == "settled_concurrent_observer"
            && statement.postponed;
      }));
  assert(std::ranges::any_of(
      checked->vhdl_hir.statements(),
      [](const auto& statement) {
        return statement.label == "settled_procedure_observer"
            && statement.postponed;
      }));
  assert(std::ranges::any_of(
      checked->vhdl_hir.statements(),
      [](const auto& statement) {
        return statement.label == "guarded_driver"
            && statement.disconnection_delay
            && statement.disconnection_delay->primary.magnitude == 2;
      }));
  assert(!architecture->concurrent_statements.empty());
  const auto waveform = std::ranges::find_if(
      checked->vhdl_hir.statements(), [](const auto& statement) {
        return statement.kind
                   == fsim::semantic::vhdl::StatementKind::signal_assignment
            && statement.waveform.size() == 3;
      });
  assert(waveform != checked->vhdl_hir.statements().end());
  assert(
      waveform->delay_mechanism
      == fsim::semantic::vhdl::DelayMechanism::transport);
  assert(waveform->waveform[0].delay);
  assert(waveform->waveform[1].delay);
  assert(waveform->waveform[2].delay);
  assert(
      waveform->waveform[0].delay->primary.magnitude == 1);
  assert(
      waveform->waveform[2].delay->primary.magnitude == 7);
  assert(std::ranges::any_of(
      checked->vhdl_hir.statements(), [](const auto& statement) {
        return statement.unaffected;
      }));
  assert(std::ranges::any_of(
      checked->vhdl_hir.statements(), [](const auto& statement) {
        return statement.kind
            == fsim::semantic::vhdl::StatementKind::wait_statement;
      }));
  assert(!checked->vhdl_hir.expressions().empty());
  assert(
      checked->semantics.expression_identities().size()
      == checked->vhdl_hir.expressions().size());
  assert(
      checked->semantics.statement_identities().size()
      == checked->vhdl_hir.statements().size());
  assert(
      checked->semantics.process_identities().size()
      == checked->vhdl_hir.processes().size());
  const auto retained_statement = waveform->id;
  const auto retained_expression = waveform->waveform.front().value;
  // check_project() returned after destroying compile-local parser storage.
  assert(waveform->id == retained_statement);
  assert(waveform->waveform.front().value == retained_expression);
}

void verify_wide_pending_projected_cancellation(
    const std::filesystem::path& directory) {
  for (const auto width : {65U, 129U}) {
    const auto case_directory = directory
        / ("wide-projected-cancellation-" + std::to_string(width));
    std::filesystem::create_directories(case_directory);
    const auto source = case_directory / "wide_projected_cancellation.vhd";
    {
      std::ofstream output(source, std::ios::binary);
      output << R"(
entity projected_cancel is end entity;
architecture rtl of projected_cancel is
  signal wide : bit_vector()" << (width - 1U) << R"( downto 0)
      := (others => '0');
  signal transaction_before : bit := '0';
  signal transaction_after : bit := '0';
  signal transaction_after_future : bit := '0';
begin
  owner: process
  begin
    wide <= (others => '1') after 10 ps;
    wait for 2 ps;
    wide <= (others => '0');
    wait for 10 ps;
    wait;
  end process;
  probe: process
  begin
    wait for 1 ps;
    transaction_before <= wide'transaction;
    wait for 2 ps;
    transaction_after <= wide'transaction;
    wait for 8 ps;
    transaction_after_future <= wide'transaction;
    wait;
  end process;
end architecture;
)";
      assert(output.good());
    }

    struct CancellationCapture {
      fsim::runtime::RunResult result;
      std::vector<Change> changes;
      std::string final_value;
      std::array<std::string, 3> transaction_samples;
      std::size_t compiled_processes { };
    };
    const auto run = [&](const fsim::project::Optimization optimization,
                         const fsim::app::SimulationEngine engine) {
      auto config = make_config(case_directory, source, optimization);
      config.project.top = "vhdl:work.projected_cancel(rtl)";
      // The delays count picoseconds; "auto" resolves to 1 fs for VHDL.
      config.project.time_resolution = "1ps";
      config.build.cache_path = case_directory
          / (optimization == fsim::project::Optimization::o0
                 ? "cache-o0"
                 : "cache-o2");
      fsim::diagnostic::Engine diagnostics;
      auto project = fsim::app::build_project(config, diagnostics);
      if (!project) {
        for (const auto& diagnostic : diagnostics.diagnostics()) {
          std::cerr << diagnostic.code << ": "
                    << diagnostic.message << '\n';
        }
      }
      assert(project);
      bool has_wide_projected_pair = false;
      for (const auto& process : project->design.processes()) {
        for (const auto& operation : process.operations) {
          const auto* const delayed
              = fsim::runtime::simir::operation_get_if<
                  fsim::runtime::simir::WriteProjected>(&operation);
          if (delayed == nullptr || delayed->delay != 10U
              || delayed->mode
                  != fsim::runtime::simir::ProjectedDelayMode::inertial
              || project->design.signals().at(delayed->signal.id()).width
                  != width) {
            continue;
          }
          has_wide_projected_pair |= std::ranges::any_of(
              process.operations, [&](const auto& next_operation) {
                const auto* const immediate
                    = fsim::runtime::simir::operation_get_if<
                        fsim::runtime::simir::WriteProjected>(
                        &next_operation);
                return immediate != nullptr
                    && immediate->signal == delayed->signal
                    && immediate->delay == 0U
                    && immediate->mode
                        == fsim::runtime::simir::ProjectedDelayMode::inertial;
              });
        }
      }
      assert(has_wide_projected_pair);
      fsim::app::Simulation simulation {
          std::move(*project), config.run.max_deltas, engine };
      const auto wide = simulation.find_signal("projected_cancel.wide");
      assert(wide);
      std::array<fsim::runtime::simir::SignalId, 3> transaction_signals{};
      for (std::size_t index = 0; index < transaction_signals.size();
           ++index) {
        const auto name = std::array<std::string_view, 3> {
            "projected_cancel.transaction_before",
            "projected_cancel.transaction_after",
            "projected_cancel.transaction_after_future"}[index];
        const auto signal = simulation.find_signal(name);
        assert(signal);
        transaction_signals[index] = *signal;
      }
      CancellationCapture capture;
      capture.compiled_processes = simulation.compiled_process_count();
      simulation.set_signal_change_hook(
          [&](const fsim::runtime::simir::SignalId signal,
              const fsim::runtime::PackedLogic4& value,
              const fsim::runtime::SimulationTick time,
              const std::uint64_t delta) {
            if (signal == *wide) {
              capture.changes.push_back({
                  "projected_cancel.wide", value.to_msb_string(),
                  time, delta });
            }
          });
      const auto pending = simulation.run(3U);
      assert(pending.status == fsim::runtime::RunStatus::time_limit
          && simulation.has_pending());
      capture.result = simulation.run();
      capture.final_value = simulation.read_signal(*wide).to_msb_string();
      for (std::size_t index = 0; index < transaction_signals.size();
           ++index) {
        capture.transaction_samples[index]
            = simulation.read_signal(transaction_signals[index])
                  .to_msb_string();
      }
      return capture;
    };

    for (const auto optimization : {
             fsim::project::Optimization::o0,
             fsim::project::Optimization::o2}) {
      const auto reference = run(
          optimization, fsim::app::SimulationEngine::interpreter);
      const auto compiled = run(
          optimization, fsim::app::SimulationEngine::compiled);
      const auto expected = std::string(width, '0');
      assert(reference.result.status == fsim::runtime::RunStatus::completed
          && reference.result.time == 12U
          && reference.changes.empty()
          && reference.final_value == expected
          && reference.transaction_samples[0]
              != reference.transaction_samples[1]
          && reference.transaction_samples[1]
              == reference.transaction_samples[2]);
      assert(compiled.result.status == reference.result.status
          && compiled.result.time == reference.result.time
          && compiled.changes == reference.changes
          && compiled.final_value == reference.final_value
          && compiled.transaction_samples
              == reference.transaction_samples);
      assert(compiled.compiled_processes == 0U);
    }
  }
}

}  // namespace

int main() {
  const auto nonce =
      std::chrono::steady_clock::now().time_since_epoch().count();
  TemporaryDirectory directory{
      std::filesystem::temp_directory_path()
      / ("fsim-vhdl-projected-test-" + std::to_string(nonce))};
  std::filesystem::create_directories(directory.path);
  const auto source = directory.path / "vhdl_projected.vhd";
  {
    // FSIM-CONFORMANCE CF-VHDL-TRANSACTION-001 source=SRC-IEEE-P1076 expectation=execute
    std::ofstream output(source, std::ios::binary);
    output << R"(
library ieee; use ieee.std_logic_1164.all; entity vhdl_projected is
end entity;

architecture rtl of vhdl_projected is
  signal default_drive : std_logic;
  signal explicit_drive : std_logic;
  signal transport_drive : std_logic;
  signal selected_drive : std_logic;
  signal slice_drive : std_logic_vector(1 downto 0);
  signal selector : boolean;
  signal default_output : std_logic;
  signal explicit_output : std_logic;
  signal transport_output : std_logic;
  signal selected_output : std_logic;
  signal slice_output : std_logic_vector(3 downto 0);
  signal conditional_output : std_logic;
  signal sequential_output : std_logic;
  signal waveform_output : std_logic;
  signal waveform_slice_output : std_logic_vector(3 downto 0);
  signal conditional_waveform_output : std_logic;
  signal selected_waveform_output : std_logic;
  signal resolved_a : std_logic;
  signal resolved_b : std_logic;
  signal resolved_output : std_logic;
  signal delta_source : std_logic;
  signal delta_middle : std_logic;
  signal delta_output : std_logic;
  signal forced_output : std_logic;
  signal forced_driver_output : std_logic;
  signal guard_enabled : boolean;
  signal guarded_value : std_logic;
  constant rejection_limit : time := 2 ps;
  constant projected_delay : time := 5 ps;
  disconnect default_drive, explicit_drive : std_logic
    after projected_delay;
  disconnect all : boolean after 3 ps;
  disconnect others : std_logic_vector after 4 ps;
  procedure observe_settled(value : in std_logic) is
  begin
    null;
  end procedure;
begin
  default_output <= default_drive after 5 ps;
  explicit_output <=
      reject rejection_limit inertial
      explicit_drive after projected_delay;
  transport_output <= transport transport_drive after 5 ps;
  with selector select
    selected_output <= reject 2 ps inertial
      selected_drive after 4 ps when true,
      '0' after 4 ps when others;
  slice_output(2 downto 1) <=
      transport slice_drive after 3 ps;
  conditional_output <= transport
      transport_drive when selector else '0' after 6 ps;
  waveform_output <= transport
      '0' after 1 ps, '1' after 4 ps, '0' after 7 ps;
  waveform_slice_output(2 downto 1) <= transport
      "00" after 2 ps, "11" after 5 ps;
  conditional_waveform_output <= transport
      '1' after 1 ps, '0' after 3 ps
      when selector else unaffected;
  with selector select
    selected_waveform_output <= transport
      '1' after 2 ps, '0' after 5 ps when true,
      unaffected when others;
  resolved_output <= transport resolved_a after 1 ps;
  resolved_output <= transport resolved_b after 1 ps;
  delta_middle <= transport delta_source;
  delta_output <= transport delta_middle;

  guarded_scope: block (guard_enabled) is
    disconnect guarded_value : std_logic after 2 ps;
  begin
    guarded_driver: guarded_value <= guarded '1';
  end block guarded_scope;

  retained_disconnections: if true generate
    signal generated_guarded : std_logic;
    disconnect all : std_logic after projected_delay;
  begin
    nested_disconnections: block is
      signal nested_guarded : std_logic;
      disconnect others : std_logic after 5 ps;
    begin
    end block nested_disconnections;
  else generate
    signal alternative_guarded : std_logic;
    disconnect alternative_guarded : std_logic after 6 ps;
  begin
  end generate retained_disconnections;

  settled_concurrent_observer: postponed assert
      not delta_source'event or delta_source = '0'
    report "postponed concurrent assertion missed the committed value"
    severity failure;

  settled_procedure_observer: postponed observe_settled(delta_source);

  settled_observer: postponed process(delta_source)
  begin
    if delta_source'event then
      assert delta_source = '0'
        report "postponed process missed the committed triggering value"
        severity failure;
    end if;
  end postponed process settled_observer;

  stimulus: process
  begin
    default_drive <= '0';
    explicit_drive <= '0';
    transport_drive <= '0';
    selected_drive <= '0';
    slice_drive <= "00";
    selector <= false;
    resolved_a <= '0';
    resolved_b <= 'Z';
    delta_source <= '0';
    wait for 20 ps;
    default_drive <= '1';
    explicit_drive <= '1';
    transport_drive <= '1';
    selected_drive <= '1';
    slice_drive <= "11";
    selector <= true;
    resolved_a <= '1';
    resolved_b <= '0';
    wait for 2 ps;
    default_drive <= '0';
    transport_drive <= '0';
    resolved_b <= 'Z';
    wait for 1 ps;
    explicit_drive <= '0';
    selector <= false;
    resolved_a <= '0';
    wait for 10 ps;
    wait;
  end process;

  sequential: process
  begin
    sequential_output <= '0';
    wait for 20 ps;
    sequential_output <= reject 2 ps inertial '1' after 5 ps;
    wait for 3 ps;
    sequential_output <= reject 2 ps inertial '0' after 5 ps;
    wait;
  end process;

  forcing: process
  begin
    forced_output <= '0';
    forced_driver_output <= 'Z';
    wait for 2 ps;
    forced_output <= force in '1';
    forced_driver_output <= force out '1';
    -- A force is only scheduled; the update applies it (IEEE 1076-2019
    -- 14.7.3.2), so this process's driver (16.2.4) still reads 'Z'.
    assert forced_driver_output'driving_value = 'Z'
      report "force out must take effect in the update"
      severity failure;
    wait for 2 ps;
    forced_output <= '0';
    wait for 2 ps;
    forced_output <= release in;
    forced_driver_output <= release out;
    wait for 0 ps;
    assert forced_driver_output'driving_value = 'Z'
      report "release out must restore driving_value"
      severity failure;
    wait;
  end process;

  other_forced_driver: process
  begin
    forced_driver_output <= '0';
    wait;
  end process;
end architecture;
)";
    assert(output.good());
  }

  verify_executable_hir(
      make_config(
          directory.path,
          source,
          fsim::project::Optimization::o0));
  verify_sequential_block_runtime(directory.path);
  verify_wide_pending_projected_cancellation(directory.path);

  for (const auto optimization : {
           fsim::project::Optimization::o0,
           fsim::project::Optimization::o2}) {
    // "auto" resolves to 1 fs for a VHDL design; the expectations are in ps.
    auto config = make_config(directory.path, source, optimization);
    config.project.time_resolution = "1ps";
    const auto reference =
        run_once(config, fsim::app::SimulationEngine::interpreter);
    const auto cold =
        run_once(config, fsim::app::SimulationEngine::compiled);
    const auto warm =
        run_once(config, fsim::app::SimulationEngine::compiled);
    verify_capture(reference);
    assert(reference.result.status == cold.result.status);
    assert(reference.result.time == cold.result.time);
    assert(reference.changes == cold.changes);
    assert(reference.final_values == cold.final_values);
    assert(reference.vcd == cold.vcd);
    assert(reference.changes == warm.changes);
    assert(reference.final_values == warm.final_values);
    assert(reference.vcd == warm.vcd);
    assert(cold.compiled_processes == 0);
    assert(warm.compiled_processes == 0);
  }
  verify_invalid_rejection(directory.path);
  std::cout << "VHDL projected waveform application tests passed\n";
  return 0;
}
