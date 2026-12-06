// SPDX-License-Identifier: Apache-2.0
#include "fsim/app/application.hpp"
#include "fsim/app/built_project.hpp"
#include "fsim/semantic/vhdl_hir.hpp"
#include "fsim/semantic/vhdl_native_identity.hpp"
#include "fsim/support/vhdl_standard_package_form.hpp"
#include "fsim/runtime/simir.hpp"

#include "fsim/runtime/vcd_writer.hpp"
#include "fsim/support/vhdl_identifier.hpp"

#include "governed_process_limits.hpp"

#include <algorithm>
#include <array>
#include <cassert>
#include <chrono>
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
#include <variant>
#include <vector>

namespace {

struct TemporaryDirectory {
    std::filesystem::path path;

    ~TemporaryDirectory()
    {
        std::error_code error;
        std::filesystem::remove_all(path, error);
    }
};

struct Capture {
    fsim::runtime::RunResult result;
    std::vector<std::string> values;
    std::string local_value;
    std::string wide_local_value;
    std::vector<std::string> resolved_drivers;
    std::vector<std::string> reports;
    std::string vcd;
    std::size_t compiled_processes { };
    std::size_t compiled_modules { };
    fsim::app::NativeCacheStatistics native_cache;
};

fsim::project::Config make_config(
    const std::filesystem::path& directory,
    const std::filesystem::path& source,
    const fsim::project::Optimization optimization)
{
    fsim::project::Config config;
    config.base_directory = directory;
    config.project.name = "vhdl-logic9";
    config.project.top = "vhdl:work.vhdl_logic9(rtl)";
    config.project.time_resolution = "1ns";
    config.build.optimization = optimization;
    config.build.cache_path = directory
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

constexpr std::array<std::string_view, 30> signal_names {
    "vhdl_logic9.source",
    "vhdl_logic9.inverted",
    "vhdl_logic9.anded",
    "vhdl_logic9.ored",
    "vhdl_logic9.xored",
    "vhdl_logic9.nanded",
    "vhdl_logic9.nored",
    "vhdl_logic9.xnored",
    "vhdl_logic9.extracted",
    "vhdl_logic9.concatenated",
    "vhdl_logic9.delayed",
    "vhdl_logic9.equal_result",
    "vhdl_logic9.different_result",
    "vhdl_logic9.local_result",
    "vhdl_logic9.last_value_result",
    "vhdl_logic9.resolved_value",
    "vhdl_logic9.converted_ulogic",
    "vhdl_logic9.converted_logic",
    "vhdl_logic9.rise_seen",
    "vhdl_logic9.fall_seen",
    "vhdl_logic9.bit_mapped",
    "vhdl_logic9.x01_mapped",
    "vhdl_logic9.x01z_mapped",
    "vhdl_logic9.ux01_mapped",
    "vhdl_logic9.promoted",
    "vhdl_logic9.unknown_seen",
    "vhdl_logic9.known_seen",
    "vhdl_logic9.mapped_01",
    "vhdl_logic9.scalar_bit",
    "vhdl_logic9.scalar_unknown"
};

Capture run_once(
    const fsim::project::Config& config,
    const fsim::app::SimulationEngine engine)
{
    fsim::diagnostic::Engine diagnostics;
    auto project = fsim::app::build_project(config, diagnostics);
    if (!project) {
        for (const auto& diagnostic : diagnostics.diagnostics()) {
            std::cerr << diagnostic.code << ": "
                      << diagnostic.message << '\n';
        }
    }
    assert(project);
    const auto resolved_signal = project->design.find_signal("vhdl_logic9.resolved_value");
    assert(resolved_signal);
    std::vector<fsim::runtime::simir::ProcessId>
        resolved_driver_processes;
    for (const auto& process : project->design.processes()) {
        const auto writes_resolved = std::ranges::any_of(
            process.operations,
            [&](const auto& operation) {
                const auto writes =
                    [&](const auto* value) {
                        return value != nullptr
                            && value->signal.id() == *resolved_signal;
                    };
                return writes(fsim::runtime::simir::operation_get_if<
                           fsim::runtime::simir::WriteBlocking>(
                           &operation))
                    || writes(fsim::runtime::simir::operation_get_if<
                        fsim::runtime::simir::WriteUpdate>(
                        &operation))
                    || writes(fsim::runtime::simir::operation_get_if<
                        fsim::runtime::simir::WriteAfter>(
                        &operation))
                    || writes(fsim::runtime::simir::operation_get_if<
                        fsim::runtime::simir::WriteProjected>(
                        &operation))
                    || writes(fsim::runtime::simir::operation_get_if<
                        fsim::runtime::simir::
                            WriteProjectedWaveform>(
                        &operation));
            });
        if (writes_resolved) {
            resolved_driver_processes.push_back(process.id);
        }
    }
    assert(resolved_driver_processes.size() == 2);
    std::optional<std::pair<
        fsim::runtime::simir::ProcessId,
        std::size_t>>
        exact_local;
    std::optional<std::pair<
        fsim::runtime::simir::ProcessId,
        std::size_t>>
        wide_exact_local;
    for (const auto& process : project->design.processes()) {
        for (std::size_t index = 0;
            index < process.debug_locals.size();
            ++index) {
            if (process.debug_locals[index].name
                == "exact_local") {
                assert(
                    process.debug_locals[index].value_kind
                    == fsim::runtime::simir::ValueKind::logic9);
                exact_local = std::pair { process.id, index };
            } else if (process.debug_locals[index].name
                == "wide_exact_local") {
                assert(
                    process.debug_locals[index].value_kind
                    == fsim::runtime::simir::ValueKind::logic9);
                assert(process.debug_locals[index].width == 129U);
                wide_exact_local = std::pair { process.id, index };
            }
        }
    }
    assert(exact_local);
    assert(wide_exact_local);
    fsim::app::Simulation simulation {
        std::move(*project), config.run.max_deltas, engine
    };

    Capture capture;
    capture.compiled_processes = simulation.compiled_process_count();
    capture.compiled_modules = simulation.compiled_module_count();
    capture.native_cache = simulation.native_cache_statistics();
    simulation.set_report_hook(
        [&](const fsim::runtime::simir::ProcessId,
            const std::string_view message,
            const fsim::runtime::simir::AssertionSeverity,
            const fsim::runtime::simir::SourceLocation&,
            const fsim::runtime::SimulationTick,
            const std::uint64_t) {
            capture.reports.emplace_back(message);
        });

    std::array<
        fsim::runtime::simir::SignalId,
        signal_names.size()>
        signals { };
    std::array<
        fsim::runtime::VcdSignal,
        signal_names.size()>
        traces { };
    std::ostringstream vcd_output;
    fsim::runtime::VcdWriter vcd { vcd_output, "1ns", 64 };
    for (std::size_t index = 0;
        index < signal_names.size();
        ++index) {
        const auto signal = simulation.find_signal(signal_names[index]);
        assert(signal);
        signals[index] = *signal;
        const auto width = index == 8 ? 4U
            : index == 11 || index == 12
                || index == 18 || index == 19
                || index == 25 || index == 26
                || index == 28 || index == 29
            ? 1U
            : index == 24 ? 4U
                          : 8U;
        traces[index] = vcd.declare_signal(
            std::string { signal_names[index] }, width);
    }
    vcd.begin();
    for (std::size_t index = 0; index < signals.size(); ++index) {
        vcd.change(
            traces[index],
            simulation.read_signal(signals[index]));
    }
    simulation.set_signal_change_hook(
        [&](const fsim::runtime::simir::SignalId signal,
            const fsim::runtime::PackedLogic4& value,
            const fsim::runtime::SimulationTick time,
            const std::uint64_t) {
            const auto found = std::find(signals.begin(), signals.end(), signal);
            if (found == signals.end()) {
                return;
            }
            const auto index = static_cast<std::size_t>(
                std::distance(signals.begin(), found));
            vcd.set_time(time);
            vcd.change(traces[index], value);
        });

    capture.result = simulation.run();
    for (const auto signal : signals) {
        capture.values.push_back(
            simulation.read_signal(signal).to_msb_string());
    }
    capture.local_value = simulation.read_process_local(
                                        exact_local->first, exact_local->second)
                              .to_msb_string();
    capture.wide_local_value = simulation.read_process_local(
                                             wide_exact_local->first,
                                             wide_exact_local->second)
                                   .to_msb_string();
    for (const auto process : resolved_driver_processes) {
        capture.resolved_drivers.push_back(
            simulation.read_driver(
                          process, *resolved_signal)
                .to_msb_string());
    }
    std::ranges::sort(capture.resolved_drivers);
    vcd.flush();
    capture.vcd = vcd_output.str();
    return capture;
}

struct SliceSharingCapture {
    fsim::runtime::RunResult result;
    std::string values;
    std::size_t elaborated_processes { };
    std::size_t dynamic_part_inserts { };
    std::size_t dynamic_part_insert_processes { };
    std::size_t selection_shapes { };
    std::size_t compiled_processes { };
    std::size_t compiled_modules { };
};

void write_slice_sharing_source(
    const std::filesystem::path& source,
    const bool mixed_directions)
{
    std::ofstream output { source };
    output << R"(
library ieee;
use ieee.std_logic_1164.all;

entity slice_sharing_leaf is
  generic (ASCENDING : boolean := false);
  port (
    clock : in std_logic;
    payload : in std_logic_vector(1 downto 0);
    position : in integer range 0 to 6;
    result : out std_logic_vector(7 downto 0)
  );
end entity;

architecture rtl of slice_sharing_leaf is
begin
  descending_order : if not ASCENDING generate
    writer : process(payload, position)
      variable local_value : std_logic_vector(7 downto 0) := (others => '0');
    begin
      local_value(position + 1 downto position) := payload;
      result <= local_value;
    end process;
  end generate;
  ascending_order : if ASCENDING generate
    writer : process(payload, position)
      variable local_value : std_logic_vector(0 to 8) := (others => '0');
    begin
      local_value(position + 1 to position + 2) := payload;
      result <= local_value(0 to 7);
    end process;
  end generate;
end architecture;

library ieee;
use ieee.std_logic_1164.all;

entity slice_sharing_top is end entity;

architecture rtl of slice_sharing_top is
  type payload_array_t is array (0 to 127) of std_logic_vector(1 downto 0);
  type position_array_t is array (0 to 127) of integer range 0 to 6;
  type result_array_t is array (0 to 127) of std_logic_vector(7 downto 0);
  signal clock : std_logic := '0';
  signal payloads : payload_array_t;
  signal positions : position_array_t;
  signal results : result_array_t;
begin
  lanes : for lane in 0 to 127 generate
    descending : if lane < )";
    output << (mixed_directions ? 64 : 128);
    output << R"( generate
      cell : entity work.slice_sharing_leaf(rtl)
        generic map (ASCENDING => false)
        port map (
          clock => clock, payload => payloads(lane),
          position => positions(lane), result => results(lane));
    end generate;
    ascending : if lane >= )";
    output << (mixed_directions ? 64 : 128);
    output << R"( generate
      cell : entity work.slice_sharing_leaf(rtl)
        generic map (ASCENDING => true)
        port map (
          clock => clock, payload => payloads(lane),
          position => positions(lane), result => results(lane));
    end generate;
  end generate;

  stimulus : process
  begin
    for lane in 0 to 127 loop
      positions(lane) <= lane mod 6;
      if lane mod 4 = 0 then
        payloads(lane) <= "UX";
      elsif lane mod 4 = 1 then
        payloads(lane) <= "Z1";
      elsif lane mod 4 = 2 then
        payloads(lane) <= "H0";
      else
        payloads(lane) <= "-W";
      end if;
    end loop;
    wait for 1 ns;
    clock <= '1';
    wait for 1 ns;
    clock <= '0';
    for lane in 0 to 127 loop
      positions(lane) <= (lane + 2) mod 6;
      if lane mod 4 = 0 then
        payloads(lane) <= "W-";
      elsif lane mod 4 = 1 then
        payloads(lane) <= "1Z";
      elsif lane mod 4 = 2 then
        payloads(lane) <= "0H";
      else
        payloads(lane) <= "XU";
      end if;
    end loop;
    wait for 1 ns;
    clock <= '1';
    wait for 1 ns;
    clock <= '0';
    wait;
  end process;
end architecture;
)";
    assert(output.good());
}

SliceSharingCapture run_slice_sharing(
    const std::filesystem::path& source,
    const fsim::project::Optimization optimization,
    const fsim::app::SimulationEngine engine)
{
    fsim::project::Config config;
    config.base_directory = source.parent_path();
    config.project.name = source.stem().string();
    config.project.top = "vhdl:work.slice_sharing_top(rtl)";
    config.project.time_resolution = "1ns";
    config.build.optimization = optimization;
    config.build.cache_path = source.parent_path()
        / (source.stem().string()
            + (optimization == fsim::project::Optimization::o0
                    ? "-o0-cache" : "-o2-cache"));
    config.run.max_deltas = 1000;
    fsim::project::SourceSet sources;
    sources.language = fsim::project::Language::vhdl;
    sources.standard = "2008";
    sources.library = "work";
    sources.files.push_back(source);
    config.source_sets.push_back(std::move(sources));

    fsim::diagnostic::Engine diagnostics;
    auto project = fsim::app::build_project(config, diagnostics);
    if (!project) {
        for (const auto& diagnostic : diagnostics.diagnostics()) {
            std::cerr << diagnostic.code << ": "
                      << diagnostic.message << '\n';
        }
    }
    assert(project);
    using SelectionShape = std::tuple<
        std::int64_t, std::int64_t, std::uint32_t,
        std::uint32_t, bool, bool>;
    std::vector<SelectionShape> shapes;
    SliceSharingCapture capture;
    for (const auto& process : project->design.processes()) {
        bool process_has_dynamic_part_insert { };
        for (const auto& operation : process.operations) {
            const auto* insert = fsim::runtime::simir::operation_get_if<
                fsim::runtime::simir::DynamicPartInsert>(&operation);
            if (insert == nullptr) {
                continue;
            }
            ++capture.dynamic_part_inserts;
            const auto& selection = insert->selection;
            const SelectionShape shape {
                selection.left, selection.right, selection.base_offset,
                selection.width, selection.increasing,
                selection.source_descending
            };
            if (std::ranges::find(shapes, shape) == shapes.end()) {
                shapes.push_back(shape);
            }
            process_has_dynamic_part_insert = true;
        }
        capture.dynamic_part_insert_processes +=
            process_has_dynamic_part_insert ? 1U : 0U;
    }
    capture.selection_shapes = shapes.size();
    capture.elaborated_processes = project->design.processes().size();
    assert(capture.dynamic_part_inserts >= 128U);

    fsim::app::Simulation simulation {
        std::move(*project), config.run.max_deltas, engine
    };
    const auto results = simulation.find_signal("slice_sharing_top.results");
    assert(results);
    capture.compiled_processes = simulation.compiled_process_count();
    capture.compiled_modules = simulation.compiled_module_count();
    capture.result = simulation.run();
    capture.values = simulation.read_signal(*results).to_msb_string();
    return capture;
}

void verify_dynamic_part_insert_template_sharing(
    const std::filesystem::path& directory)
{
    const auto mixed_source = directory / "slice-sharing-mixed.vhd";
    const auto uniform_source = directory / "slice-sharing-uniform.vhd";
    write_slice_sharing_source(mixed_source, true);
    write_slice_sharing_source(uniform_source, false);
    for (const auto optimization : {
             fsim::project::Optimization::o0,
             fsim::project::Optimization::o2 }) {
        const auto reference = run_slice_sharing(
            mixed_source, optimization,
            fsim::app::SimulationEngine::interpreter);
        const auto compiled = run_slice_sharing(
            mixed_source, optimization,
            fsim::app::SimulationEngine::compiled);
        const auto uniform = run_slice_sharing(
            uniform_source, optimization,
            fsim::app::SimulationEngine::compiled);
        assert(reference.result.status == fsim::runtime::RunStatus::completed);
        assert(uniform.result.status == fsim::runtime::RunStatus::completed);
        assert(compiled.result.status == reference.result.status);
        assert(compiled.result.time == reference.result.time);
        assert(compiled.result.delta == reference.result.delta);
        assert(compiled.values == reference.values);
        assert(compiled.values.size() == 128U * 8U);
        assert(compiled.values.find('U') != std::string::npos);
        assert(compiled.values.find('Z') != std::string::npos);
        assert(compiled.values.find('W') != std::string::npos);
        assert(compiled.values.find('H') != std::string::npos);
        assert(compiled.dynamic_part_inserts >= 128U);
        assert(compiled.selection_shapes > uniform.selection_shapes);
#if defined(FSIM_HAS_LLVM)
        // Each of 128 leaf instances has two indexed input actuals and
        // one indexed output actual. Elaboration materializes one adapter
        // process for each of those three actuals; the clock name actual
        // aliases directly. `results` has resolved STD_LOGIC elements, so
        // each output formal is one source of the elements it is associated
        // with (IEEE 1076-2008 6.5.7.1, 14.7.3.2): a source stub of the
        // resolved signal plus one conversion driver for the element run
        // it places. The 641 processes are therefore 128 leaf writers, 384
        // actual adapters, 128 source stubs, and the top stimulus process.
        assert(compiled.elaborated_processes == 641U);
        assert(uniform.elaborated_processes == 641U);
        // DynamicPartInsert is emitted for the local dynamic-slice write in
        // each leaf writer. The top stimulus and port adapters use signal
        // element operations, not this local-register operation.
        assert(compiled.dynamic_part_insert_processes == 128U);
        assert(uniform.dynamic_part_insert_processes == 128U);
        assert(compiled.selection_shapes == 2U);
        assert(uniform.selection_shapes == 1U);
        // The top-level stimulus is one process in a separate specialization
        // and contributes one registration job. Each distinct writer
        // selection shape contributes one shared process-template job.
#endif
    }
}

struct DynamicProjectedTimelineEvent {
    fsim::runtime::SimulationTick time { };
    std::uint64_t delta { };
    std::string value;

    bool operator==(const DynamicProjectedTimelineEvent&) const = default;
};

struct DynamicProjectedCapture {
    fsim::runtime::RunResult result;
    std::array<std::vector<fsim::runtime::simir::SignalId>, 3>
        result_signals;
    std::array<std::vector<std::string>, 3> values;
    std::array<std::vector<std::vector<DynamicProjectedTimelineEvent>>, 3>
        timelines;
    std::array<std::size_t, 3> operation_modes { };
    std::size_t dynamic_projected_slices { };
    std::size_t target_width { };
    std::size_t compiled_processes { };
    std::size_t compiled_modules { };
};

void write_dynamic_projected_process(
    std::ofstream& output,
    const std::string_view generate_name,
    const std::string_view condition,
    const std::string_view assignment)
{
    output << "\n  " << generate_name << " : if " << condition
           << " generate\n    writer : process(payload, position)\n";
    for (std::size_t index = 0; index < 110U; ++index) {
        output << "      variable stage_" << index << " : std_logic;\n";
    }
    output << "    begin\n      stage_0 := payload;\n";
    for (std::size_t index = 1; index < 110U; ++index) {
        output << "      stage_" << index << " := stage_" << index - 1U
               << ";\n";
    }
    output << "      " << assignment
           << "\n    end process;\n  end generate;\n";
}

void write_dynamic_projected_sharing_source(
    const std::filesystem::path& source)
{
    std::ofstream output { source };
    output << R"(
library ieee;
use ieee.std_logic_1164.all;

entity dynamic_projected_leaf is
  generic (STYLE : natural := 0);
  port (
    payload : in std_logic;
    position : in integer range 0 to 127;
    result : out std_logic_vector(127 downto 0)
  );
end entity;

architecture rtl of dynamic_projected_leaf is
begin
)";
    write_dynamic_projected_process(
        output,
        "default_inertial",
        "STYLE = 0",
        "result(position) <= stage_109 after 5 ns;");
    write_dynamic_projected_process(
        output,
        "transport_mode",
        "STYLE = 1",
        "result(position) <= transport stage_109 after 5 ns;");
    write_dynamic_projected_process(
        output,
        "explicit_rejection",
        "STYLE = 2",
        "result(position) <= reject 1 ns inertial stage_109 after 5 ns;");
    output << R"(
end architecture;

library ieee;
use ieee.std_logic_1164.all;

entity dynamic_projected_ascending_leaf is
  port (
    payload : in std_logic;
    position : in integer range 0 to 127;
    result : out std_logic_vector(0 to 127)
  );
end entity;

architecture rtl of dynamic_projected_ascending_leaf is
begin
)";
    write_dynamic_projected_process(
        output,
        "ascending_writer",
        "true",
        "result(position) <= stage_109 after 5 ns;");
    output << R"(
end architecture;

library ieee;
use ieee.std_logic_1164.all;

entity dynamic_projected_top is end entity;

architecture rtl of dynamic_projected_top is
  type result_array_t is array (0 to 44) of std_logic_vector(127 downto 0);
  type ascending_array_t is array (0 to 4) of std_logic_vector(0 to 127);
  signal payload : std_logic := 'U';
  signal inertial_results : result_array_t;
  signal transport_results : result_array_t;
  signal rejection_results : result_array_t;
  signal ascending_results : ascending_array_t;
begin
  lanes : for lane in 0 to 44 generate
    signal position : integer range 0 to 127 := lane;
  begin
    inertial_cell : entity work.dynamic_projected_leaf(rtl)
      generic map (STYLE => 0)
      port map (payload => payload, position => position,
                result => inertial_results(lane));
    transport_cell : entity work.dynamic_projected_leaf(rtl)
      generic map (STYLE => 1)
      port map (payload => payload, position => position,
                result => transport_results(lane));
    rejection_cell : entity work.dynamic_projected_leaf(rtl)
      generic map (STYLE => 2)
      port map (payload => payload, position => position,
                result => rejection_results(lane));
    ascending_lane : if lane < 5 generate
      ascending_cell : entity work.dynamic_projected_ascending_leaf(rtl)
        port map (payload => payload, position => position,
                  result => ascending_results(lane));
    end generate;
  end generate;

  stimulus : process
  begin
    payload <= 'H';
    wait for 2 ns;
    payload <= 'W';
    wait for 2 ns;
    payload <= 'Z';
    wait for 2 ns;
    payload <= 'X';
    wait for 6 ns;
    payload <= '0';
    wait;
  end process;
end architecture;
)";
    assert(output.good());
}

DynamicProjectedCapture run_dynamic_projected_sharing(
    const std::filesystem::path& source,
    const fsim::project::Optimization optimization,
    const fsim::app::SimulationEngine engine)
{
    fsim::project::Config config;
    config.base_directory = source.parent_path();
    config.project.name = source.stem().string();
    config.project.top = "vhdl:work.dynamic_projected_top(rtl)";
    config.project.time_resolution = "1ns";
    config.build.optimization = optimization;
    config.build.cache_path = source.parent_path()
        / (source.stem().string()
            + (optimization == fsim::project::Optimization::o0
                    ? "-o0-cache" : "-o2-cache"));
    config.run.max_deltas = 1000;
    fsim::project::SourceSet sources;
    sources.language = fsim::project::Language::vhdl;
    sources.standard = "2008";
    sources.library = "work";
    sources.files.push_back(source);
    config.source_sets.push_back(std::move(sources));

    fsim::diagnostic::Engine diagnostics;
    auto project = fsim::app::build_project(config, diagnostics);
    if (!project) {
        for (const auto& diagnostic : diagnostics.diagnostics()) {
            std::cerr << diagnostic.code << ": "
                      << diagnostic.message << '\n';
        }
    }
    assert(project);

    DynamicProjectedCapture capture;
    for (const auto& process : project->design.processes()) {
        for (const auto& operation : process.operations) {
            const auto* const projected
                = fsim::runtime::simir::operation_get_if<
                    fsim::runtime::simir::WriteProjectedDynamicSlice>(
                    &operation);
            if (!projected) {
                continue;
            }
            ++capture.dynamic_projected_slices;
            capture.target_width = std::max(
                capture.target_width,
                project->design.signals().at(projected->signal.id()).width);
            std::size_t mode_index { };
            if (projected->mode
                == fsim::runtime::simir::ProjectedDelayMode::transport) {
                mode_index = 1U;
            } else if (projected->rejection == projected->delay) {
                mode_index = 0U;
            } else if (projected->rejection < projected->delay) {
                mode_index = 2U;
            } else {
                assert(false);
            }
            ++capture.operation_modes[mode_index];
            capture.result_signals[mode_index].push_back(projected->signal.id());
        }
    }
    assert(capture.dynamic_projected_slices == 140U);
    assert(capture.operation_modes[0] == 50U);
    assert(capture.operation_modes[1] == 45U);
    assert(capture.operation_modes[2] == 45U);
    assert(capture.target_width >= 128U);
    for (std::size_t index = 0; index < capture.result_signals.size(); ++index) {
        auto& signals = capture.result_signals[index];
        assert(signals.size() == (index == 0U ? 50U : 45U));
        std::ranges::sort(signals);
        assert(std::ranges::adjacent_find(signals) == signals.end());
    }
    for (std::size_t index = 0; index < capture.result_signals.size(); ++index) {
        capture.timelines[index].resize(capture.result_signals[index].size());
    }

    fsim::app::Simulation simulation {
        std::move(*project), config.run.max_deltas, engine
    };
    capture.compiled_processes = simulation.compiled_process_count();
    capture.compiled_modules = simulation.compiled_module_count();
    simulation.set_signal_change_hook(
        [&](const fsim::runtime::simir::SignalId signal,
            const fsim::runtime::PackedLogic4& value,
            const fsim::runtime::SimulationTick time,
            const std::uint64_t delta) {
            for (std::size_t group = 0;
                group < capture.result_signals.size(); ++group) {
                const auto found = std::ranges::find(
                    capture.result_signals[group], signal);
                if (found == capture.result_signals[group].end()) {
                    continue;
                }
                assert(value.is_logic9());
                const auto lane = static_cast<std::size_t>(
                    std::distance(
                        capture.result_signals[group].begin(), found));
                capture.timelines[group][lane].push_back({
                    time, delta, value.to_msb_string()
                });
                return;
            }
        });
    capture.result = simulation.run();
    for (std::size_t group = 0;
        group < capture.result_signals.size(); ++group) {
        for (const auto signal : capture.result_signals[group]) {
            capture.values[group].push_back(
                simulation.read_signal(signal).to_msb_string());
        }
    }
    return capture;
}

void verify_dynamic_projected_template_sharing(
    const std::filesystem::path& directory)
{
    const auto source = directory / "dynamic-projected-sharing.vhd";
    write_dynamic_projected_sharing_source(source);
    for (const auto optimization : {
             fsim::project::Optimization::o0,
             fsim::project::Optimization::o2 }) {
        const auto reference = run_dynamic_projected_sharing(
            source, optimization,
            fsim::app::SimulationEngine::interpreter);
        const auto compiled = run_dynamic_projected_sharing(
            source, optimization,
            fsim::app::SimulationEngine::compiled);
        assert(reference.result.status == fsim::runtime::RunStatus::completed);
        assert(compiled.result.status == reference.result.status);
        assert(compiled.result.time == reference.result.time);
        assert(compiled.result.delta == reference.result.delta);
        assert(compiled.dynamic_projected_slices == 140U);
        assert(compiled.target_width >= 128U);
        for (std::size_t index = 0; index < reference.values.size(); ++index) {
            assert(compiled.values[index] == reference.values[index]);
            assert(compiled.timelines[index] == reference.timelines[index]);
            assert(compiled.values[index].size()
                == (index == 0U ? 50U : 45U));
            auto distinct_values = compiled.values[index];
            std::ranges::sort(distinct_values);
            assert(std::ranges::adjacent_find(distinct_values)
                == distinct_values.end());
            for (std::size_t lane = 0; lane < compiled.values[index].size();
                ++lane) {
                assert(std::ranges::count_if(
                           compiled.values[index][lane],
                           [](const char value) { return value != 'U'; })
                    == 1);
                assert(!compiled.timelines[index][lane].empty());
            }
        }
        assert(compiled.timelines[0] != compiled.timelines[1]);
        assert(compiled.timelines[0] != compiled.timelines[2]);
        const auto& transport_timeline = compiled.timelines[1];
        for (const char value : { 'H', 'W', 'Z', 'X' }) {
            assert(std::ranges::any_of(
                transport_timeline,
                [value](const auto& lane_timeline) {
                    return std::ranges::any_of(
                        lane_timeline,
                        [value](const auto& event) {
                            return event.value.find(value)
                                != std::string::npos;
                        });
                }));
        }
#if defined(FSIM_HAS_LLVM)
        // The 140 projected writers plus the top-level stimulus are compiled
        // separately; their four writer shapes and stimulus account for five modules.
#endif
    }
}

void verify_capture(const Capture& capture)
{
    assert(
        capture.result.status
        == fsim::runtime::RunStatus::completed);
    assert(capture.result.time == 2);
    const std::vector<std::string> expected_values {
            "ULH-WZ01",
            "U10XXX10",
            "U01XXX01",
            "U01XXX01",
            "U10XXX10",
            "U10XXX10",
            "U10XXX10",
            "U01XXX01",
            "ULH-",
            "ULH-WZ01",
            "ZWLH-U01",
            "1",
            "1",
            "ULH-WZ01",
            "ULH-WZ01",
            "HLXWUXXW",
            "ULH-WZ01",
            "ULH-WZ01",
            "1",
            "1",
            "10111101",
            "X01XXX01",
            "X01XXZ01",
            "U01XXX01",
            "1010",
            "1",
            "0",
            // TO_01 maps every element to xmap when any element is not
            // 0, 1, L or H (IEEE 1076-2019 std_logic_1164 body).
            "11111111",
            "1",
            "0" };
    assert(capture.values == expected_values);
    assert((capture.reports
        == std::vector<std::string> {
            "ULH-WZ01", "065", "AC", std::string(65, '1'),
            std::string(17, 'F') }));
    assert(capture.local_value == "ULH-WZ01");
    assert(capture.wide_local_value == std::string(129, 'H'));
    assert((
        capture.resolved_drivers
        == std::vector<std::string> {
            "HZZLZ10W", "ZL-HU01Z" }));
    assert(
        capture.vcd.find("bx01xxz01")
        != std::string::npos);
    assert(
        capture.vcd.find("bzx01xx01")
        != std::string::npos);
    assert(capture.vcd.find("#2") != std::string::npos);
}

struct MixedCapture {
    fsim::runtime::RunResult result;
    std::string value;
    std::string wide_down;
    std::string wide_up;
    std::string standard;
    std::string predefined_environment;
    std::string compatibility_profile;
    std::string package;
    std::string package_revision;
    std::string debug_snapshot;
    std::string unit_identity;
    std::string provenance_vcd;
    std::size_t vhdl_activity_points { };
    std::size_t compiled_processes { };
    std::size_t compiled_modules { };
};

fsim::project::Config make_mixed_config(
    const std::filesystem::path& directory,
    const std::filesystem::path& sv_source,
    const std::filesystem::path& vhdl_source,
    const std::string& top,
    const fsim::project::Binding& binding,
    const std::string& cache_name,
    const fsim::project::Optimization optimization,
    const std::string_view vhdl_standard)
{
    fsim::project::Config config;
    config.base_directory = directory;
    config.project.name = cache_name;
    config.project.top = top;
    config.project.time_resolution = "1ns";
    config.build.optimization = optimization;
    config.build.cache_path = directory
        / (cache_name
            + (optimization == fsim::project::Optimization::o0
                    ? "-o0"
                    : "-o2"));
    config.run.max_deltas = 1000;

    fsim::project::SourceSet sv_sources;
    sv_sources.language = fsim::project::Language::system_verilog;
    sv_sources.standard = "2017";
    sv_sources.library = "work";
    sv_sources.files.push_back(sv_source);
    config.source_sets.push_back(std::move(sv_sources));

    fsim::project::SourceSet vhdl_sources;
    vhdl_sources.language = fsim::project::Language::vhdl;
    vhdl_sources.standard = std::string { vhdl_standard };
    vhdl_sources.library = "work";
    vhdl_sources.files.push_back(vhdl_source);
    config.source_sets.push_back(std::move(vhdl_sources));
    config.bindings.push_back(binding);
    return config;
}

MixedCapture run_mixed(
    const fsim::project::Config& config,
    const fsim::app::SimulationEngine engine,
    const std::string_view signal_path,
    const std::optional<std::string_view> vpi_alias_path = std::nullopt,
    const std::optional<std::string_view> wide_down_path = std::nullopt,
    const std::optional<std::string_view> wide_up_path = std::nullopt)
{
    fsim::diagnostic::Engine diagnostics;
    auto project = fsim::app::build_project(config, diagnostics);
    if (!project) {
        for (const auto& diagnostic : diagnostics.diagnostics()) {
            std::cerr << diagnostic.code << ": "
                      << diagnostic.message << '\n';
        }
    }
    assert(project);
    const auto signal = project->design.find_signal(signal_path);
    assert(signal);
    const auto wide_down = project->design.find_signal(
        wide_down_path.value_or("__no_wide_down_signal__"));
    const auto wide_up = project->design.find_signal(
        wide_up_path.value_or("__no_wide_up_signal__"));
    assert(!wide_down_path || wide_down);
    assert(!wide_up_path || wide_up);
    if (wide_down) {
        assert(project->design.signals().at(*wide_down).width == 137U);
    }
    if (wide_up) {
        assert(project->design.signals().at(*wide_up).width == 137U);
    }
    fsim::app::Simulation simulation {
        std::move(*project), config.run.max_deltas, engine
    };
    const auto expected_standard = std::ranges::find_if(
        config.source_sets, [](const auto& source_set) {
            return source_set.language == fsim::project::Language::vhdl;
        });
    assert(expected_standard != config.source_sets.end());
    std::optional<fsim_vpi_handle_v1> vpi_alias;
    if (vpi_alias_path) {
        auto& registry = simulation.systemverilog_vpi_objects();
        const auto alias = registry.find(*vpi_alias_path);
        assert(alias);
        assert(
            alias.value->kind
            == fsim::runtime::SystemVerilogVpiObjectKind::Port);
        const auto alias_type = registry.type_info(alias.value->handle);
        assert(alias_type);
        assert(
            alias_type.value->language
                == fsim::runtime::SystemVerilogVpiLanguage::SystemVerilog2017
            && alias_type.value->category
                == fsim::runtime::SystemVerilogVpiValueCategory::Logic4
            && alias_type.value->width == 8U
            && alias_type.value->descriptor
            && alias_type.value->descriptor->kind
                == fsim::runtime::SystemVerilogVpiDescriptorKind::PackedArray
            && alias_type.value->descriptor->children.size() == 1U
            && alias_type.value->descriptor->children.front().category
                == fsim::runtime::SystemVerilogVpiValueCategory::Logic4);
        vpi_alias = alias.value->handle;
    }
    MixedCapture capture;
    capture.compiled_processes = simulation.compiled_process_count();
    capture.compiled_modules = simulation.compiled_module_count();
    const auto debug_snapshot = simulation.vhdl_debug_snapshot();
    const auto provenance_scope = std::ranges::find_if(
        debug_snapshot.scopes, [](const auto& scope) {
            return !scope.package_dependencies.empty();
        });
    assert(provenance_scope != debug_snapshot.scopes.end());
    assert(provenance_scope->standard == expected_standard->standard);
    assert(
        provenance_scope->compatibility_profile
        == "fsim-synopsys-ieee-compat-v2");
    assert(provenance_scope->package_dependencies.size() == 2U);
    assert(std::ranges::any_of(
        provenance_scope->package_dependencies, [](const auto& package) {
            return package.package == "ieee.std_logic_1164";
        }));
    const auto compatibility_package = std::ranges::find_if(
        provenance_scope->package_dependencies, [](const auto& package) {
            return package.package == "ieee.std_logic_unsigned";
        });
    assert(compatibility_package
        != provenance_scope->package_dependencies.end());
    capture.standard = provenance_scope->standard;
    capture.predefined_environment
        = provenance_scope->predefined_environment;
    capture.compatibility_profile
        = provenance_scope->compatibility_profile;
    capture.package = compatibility_package->package;
    capture.package_revision = compatibility_package->revision;
    capture.debug_snapshot = fsim::app::format_vhdl_debug_snapshot(
        debug_snapshot);
    capture.unit_identity = provenance_scope->path + "|"
        + provenance_scope->library + ":" + provenance_scope->unit
        + "|" + std::to_string(provenance_scope->source_span);
    assert(
        capture.debug_snapshot.find(
            "standard=" + expected_standard->standard)
        != std::string::npos);
    assert(
        capture.debug_snapshot.find(
            "package=ieee.std_logic_unsigned@")
        != std::string::npos);
    const auto vhpi_scope = simulation.vhdl_vhpi_objects().lookup_object(
        provenance_scope->vhpi_handle);
    assert(vhpi_scope);
    assert(vhpi_scope.value.language_standard == capture.standard);
    assert(
        vhpi_scope.value.predefined_environment
        == capture.predefined_environment);
    assert(
        vhpi_scope.value.compatibility_profile
        == capture.compatibility_profile);
    assert(vhpi_scope.value.package_dependencies.size() == 2U);
    const auto vhpi_compatibility_package = std::ranges::find_if(
        vhpi_scope.value.package_dependencies, [](const auto& package) {
            return package.package == "ieee.std_logic_unsigned";
        });
    assert(vhpi_compatibility_package
        != vhpi_scope.value.package_dependencies.end());
    assert(vhpi_compatibility_package->revision
        == capture.package_revision);
    assert(
        !simulation.vhdl_vhpi_objects().find("ieee")
        && !simulation.vhdl_vhpi_objects().find(
            "ieee.std_logic_unsigned"));
    std::ostringstream provenance_output;
    fsim::runtime::VcdWriter provenance_vcd {
        provenance_output, "1ns", 64
    };
    provenance_vcd.begin();
    for (const auto& comment : simulation.vhdl_provenance_comments()) {
        provenance_vcd.comment(comment);
    }
    provenance_vcd.flush();
    capture.provenance_vcd = provenance_output.str();
    assert(
        capture.provenance_vcd.find("$comment fsim-vhdl-scope path=")
        != std::string::npos);
    assert(
        capture.provenance_vcd.find(
            "package=ieee.std_logic_unsigned@")
        != std::string::npos);
    simulation.set_execution_point_hook(
        [&](fsim::runtime::Scheduler&,
            const fsim::runtime::simir::ExecutionPoint& point) {
            if (point.compatibility_profile
                != "fsim-synopsys-ieee-compat-v2") {
                return;
            }
            assert(point.language_standard == expected_standard->standard);
            assert(
                point.compatibility_profile
                == "fsim-synopsys-ieee-compat-v2");
            ++capture.vhdl_activity_points;
        });
    capture.result = simulation.run();
    capture.value = simulation.read_signal(*signal).to_msb_string();
    if (wide_down) {
        capture.wide_down = simulation.read_signal(*wide_down).to_msb_string();
        std::string parse_error;
        const auto forced = fsim::app::parse_value(
            std::string(137U, '1'), 137U, parse_error);
        assert(forced);
        simulation.force_signal(*wide_down, *forced);
        assert(simulation.signal_is_forced(*wide_down));
        assert(
            simulation.read_signal(*wide_down).to_msb_string()
            == std::string(137U, '1'));
        simulation.release_signal(*wide_down);
        assert(!simulation.signal_is_forced(*wide_down));
        assert(
            simulation.read_signal(*wide_down).to_msb_string()
            == capture.wide_down);
    }
    if (wide_up) {
        capture.wide_up = simulation.read_signal(*wide_up).to_msb_string();
    }
    if (vpi_alias) {
        const auto snapshot
            = simulation.systemverilog_vpi_objects().snapshot_values();
        assert(snapshot);
        const auto packed_value = [&](const fsim_vpi_handle_v1 handle)
            -> const fsim::runtime::PackedLogic4& {
            const auto state = std::ranges::find_if(
                snapshot.objects, [handle](const auto& candidate) {
                    return candidate.source_handle == handle;
                });
            assert(state != snapshot.objects.end() && state->value);
            const auto* packed = std::get_if<fsim::runtime::PackedLogic4>(
                &state->value->payload);
            assert(packed);
            return *packed;
        };
        const auto& alias_value = packed_value(*vpi_alias);
        assert(!alias_value.is_logic9());
        assert(alias_value.to_msb_string() == "X01XXZ01");
    }
    assert(capture.vhdl_activity_points > 0U);
    return capture;
}

void verify_wide_projected_waveforms(
    const std::filesystem::path& directory)
{
    const auto source = directory / "wide_projected_waveforms.vhd";
    {
        std::ofstream output { source };
        output << R"(
library ieee;
use ieee.std_logic_1164.all;

entity wide_projected_waveforms is
  port (
    whole : out std_logic_vector(79 downto 0);
    sliced : out std_logic_vector(87 downto 0)
  );
end entity;

architecture rtl of wide_projected_waveforms is
  signal source_value : std_logic_vector(79 downto 0);
begin
  source_value <= (others => 'H');
  whole <= transport source_value after 2 ns,
    (others => 'Z') after 4 ns;
  sliced(79 downto 8) <= reject 1 ns inertial
    (others => 'X') after 2 ns,
    (others => 'L') after 4 ns;
end architecture;
)";
        assert(output.good());
    }

    struct WaveformCapture {
        fsim::runtime::RunResult result;
        std::vector<std::tuple<std::string, std::uint64_t, std::string>>
            changes;
        std::array<std::string, 2> final_values;
        std::size_t compiled_processes { };
        std::size_t process_count { };
    };
    for (const auto optimization : {
             fsim::project::Optimization::o0,
             fsim::project::Optimization::o2 }) {
        auto config = make_config(directory, source, optimization);
        config.project.name = "wide-projected-waveforms";
        config.project.top = "vhdl:work.wide_projected_waveforms(rtl)";
        config.build.cache_path = directory
            / (optimization == fsim::project::Optimization::o0
                    ? "wide-projected-o0"
                    : "wide-projected-o2");
        const auto run = [&](const fsim::app::SimulationEngine engine) {
            fsim::diagnostic::Engine diagnostics;
            auto project = fsim::app::build_project(config, diagnostics);
            if (!project) {
                for (const auto& diagnostic : diagnostics.diagnostics()) {
                    std::cerr << diagnostic.code << ": "
                              << diagnostic.message << '\n';
                }
            }
            assert(project);
            bool has_whole_waveform { };
            bool has_slice_waveform { };
            for (const auto& process : project->design.processes()) {
                for (const auto& operation : process.operations) {
                    has_whole_waveform = has_whole_waveform
                        || fsim::runtime::simir::operation_holds<
                            fsim::runtime::simir::WriteProjectedWaveform>(
                            operation);
                    has_slice_waveform = has_slice_waveform
                        || fsim::runtime::simir::operation_holds<
                            fsim::runtime::simir::WriteProjectedWaveformSlice>(
                            operation);
                }
            }
            assert(has_whole_waveform && has_slice_waveform);
            const auto process_count = project->design.processes().size();
            fsim::app::Simulation simulation {
                std::move(*project), config.run.max_deltas, engine };
            const std::array signals {
                simulation.find_signal("wide_projected_waveforms.whole"),
                simulation.find_signal("wide_projected_waveforms.sliced")
            };
            assert(signals[0] && signals[1]);
            WaveformCapture capture;
            capture.process_count = process_count;
            capture.compiled_processes
                = simulation.compiled_process_count();
            simulation.set_signal_change_hook(
                [&](const fsim::runtime::simir::SignalId signal,
                    const fsim::runtime::PackedLogic4& value,
                    const fsim::runtime::SimulationTick time,
                    const std::uint64_t) {
                    for (std::size_t index = 0; index < signals.size();
                        ++index) {
                        if (signal == *signals[index]) {
                            capture.changes.emplace_back(
                                index == 0 ? "whole" : "sliced",
                                time, value.to_msb_string());
                        }
                    }
                });
            capture.result = simulation.run();
            for (std::size_t index = 0; index < signals.size(); ++index) {
                capture.final_values[index]
                    = simulation.read_signal(*signals[index]).to_msb_string();
            }
            return capture;
        };
        const auto reference = run(
            fsim::app::SimulationEngine::interpreter);
        const auto compiled = run(
            fsim::app::SimulationEngine::compiled);
        assert(reference.result.status
            == fsim::runtime::RunStatus::completed);
        assert(reference.result.time == 4U);
        assert(compiled.result.status == reference.result.status);
        assert(compiled.result.time == reference.result.time);
        assert(compiled.changes == reference.changes);
        assert(compiled.final_values == reference.final_values);
        assert(reference.final_values[0] == std::string(80U, 'Z'));
        assert(reference.final_values[1]
            == std::string(8U, 'U') + std::string(72U, 'L')
                + std::string(8U, 'U'));
        assert(std::ranges::find(reference.changes,
            std::tuple { std::string { "whole" }, std::uint64_t { 2U },
                std::string(80U, 'H') }) != reference.changes.end());
        assert(std::ranges::find(reference.changes,
            std::tuple { std::string { "sliced" }, std::uint64_t { 2U },
                std::string(8U, 'U') + std::string(72U, 'X')
                    + std::string(8U, 'U') })
            != reference.changes.end());
    }
}

void verify_wide_signal_attributes(
    const std::filesystem::path& directory)
{
    const auto source = directory / "wide_signal_attributes.vhd";
    {
        std::ofstream output { source };
        output << R"(
library ieee;
use ieee.std_logic_1164.all;

entity wide_signal_attributes is
end entity;

architecture rtl of wide_signal_attributes is
  signal logic9_source : std_logic_vector(128 downto 0);
  signal logic9_last : std_logic_vector(128 downto 0);
  signal logic9_driving : std_logic_vector(128 downto 0);
  signal logic4_source : bit_vector(128 downto 0);
  signal logic4_last : bit_vector(128 downto 0);
  signal logic4_driving : bit_vector(128 downto 0);
begin
  probe : process
  begin
    logic9_source <= (others => 'H');
    logic4_source <= (others => '1');
    wait for 1 ns;
    logic9_source <= (others => 'W');
    logic4_source <= (others => '0');
    wait for 1 ns;
    logic9_last <= logic9_source'last_value;
    logic9_driving <= logic9_source'driving_value;
    logic4_last <= logic4_source'last_value;
    logic4_driving <= logic4_source'driving_value;
    wait;
  end process;
end architecture;
)";
        assert(output.good());
    }

    struct Capture {
        fsim::runtime::RunResult result;
        std::array<std::string, 4> values;
        std::size_t process_count { };
        std::size_t compiled_processes { };
    };
    const auto run = [&](const fsim::project::Config& config,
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
        std::size_t last_value_count { };
        std::size_t driving_value_count { };
        for (const auto& process : project->design.processes()) {
            for (const auto& operation : process.operations) {
                if (const auto* last
                    = fsim::runtime::simir::operation_get_if<
                        fsim::runtime::simir::SignalLastValue>(&operation)) {
                    assert(last->signal.id() < project->design.signals().size());
                    assert(project->design.signals()[last->signal.id()].width > 64U);
                    ++last_value_count;
                }
                if (const auto* driving
                    = fsim::runtime::simir::operation_get_if<
                        fsim::runtime::simir::SignalDrivingValue>(&operation)) {
                    assert(driving->signal.id() < project->design.signals().size());
                    assert(
                        project->design.signals()[driving->signal.id()].width > 64U);
                    ++driving_value_count;
                }
            }
        }
        // A whole array's 'LAST_VALUE is taken element by element (IEEE
        // 1076-2008 16.2.4): one read per element of each 129-bit vector.
        assert(last_value_count == 2U * 129U);
        assert(driving_value_count == 2U);
        const auto process_count = project->design.processes().size();
        fsim::app::Simulation simulation {
            std::move(*project), config.run.max_deltas, engine };
        constexpr std::array names {
            "wide_signal_attributes.logic9_last",
            "wide_signal_attributes.logic9_driving",
            "wide_signal_attributes.logic4_last",
            "wide_signal_attributes.logic4_driving"
        };
        std::array<fsim::runtime::simir::SignalId, names.size()> signals { };
        for (std::size_t index = 0; index < names.size(); ++index) {
            const auto signal = simulation.find_signal(names[index]);
            assert(signal);
            signals[index] = *signal;
        }
        Capture capture;
        capture.process_count = process_count;
        capture.result = simulation.run();
        capture.compiled_processes = simulation.compiled_process_count();
        for (std::size_t index = 0; index < signals.size(); ++index) {
            capture.values[index]
                = simulation.read_signal(signals[index]).to_msb_string();
        }
        return capture;
    };

    for (const auto optimization : {
             fsim::project::Optimization::o0,
             fsim::project::Optimization::o2 }) {
        auto config = make_config(directory, source, optimization);
        config.project.name = "wide-signal-attributes";
        config.project.top = "vhdl:work.wide_signal_attributes(rtl)";
        config.build.cache_path = directory
            / (optimization == fsim::project::Optimization::o0
                    ? "wide-attributes-o0"
                    : "wide-attributes-o2");
        const auto reference = run(
            config, fsim::app::SimulationEngine::interpreter);
        const auto compiled = run(
            config, fsim::app::SimulationEngine::compiled);
        assert(reference.result.status == fsim::runtime::RunStatus::completed);
        assert(compiled.result.status == reference.result.status);
        assert(compiled.result.time == reference.result.time);
        assert(compiled.result.delta == reference.result.delta);
        assert(compiled.values == reference.values);
        assert(compiled.values[0] == std::string(129U, 'H'));
        assert(compiled.values[1] == std::string(129U, 'W'));
        assert(compiled.values[2] == std::string(129U, '1'));
        assert(compiled.values[3] == std::string(129U, '0'));
#if defined(FSIM_HAS_LLVM)
        assert(compiled.process_count == 1U);
#endif
    }
}

} // namespace

int main()
{
    fsim::test::install_governed_process_address_space_ceiling();
    const auto serial = std::chrono::steady_clock::now().time_since_epoch().count();
    TemporaryDirectory directory {
        std::filesystem::temp_directory_path()
        / ("fsim-vhdl-logic9-" + std::to_string(serial))
    };
    std::filesystem::create_directories(directory.path);
    const auto source = directory.path / "logic9.vhd";
    {
        std::ofstream output { source };
        output << R"(
library ieee;
use ieee.std_logic_1164.all;

entity vhdl_logic9 is
  port (
    source : out std_logic_vector(7 downto 0);
    inverted : out std_logic_vector(7 downto 0);
    anded : out std_logic_vector(7 downto 0);
    ored : out std_logic_vector(7 downto 0);
    xored : out std_logic_vector(7 downto 0);
    nanded : out std_logic_vector(7 downto 0);
    nored : out std_logic_vector(7 downto 0);
    xnored : out std_logic_vector(7 downto 0);
    extracted : out std_logic_vector(3 downto 0);
    concatenated : out std_logic_vector(7 downto 0);
    delayed : out std_logic_vector(7 downto 0);
    equal_result : out boolean;
    different_result : out boolean;
    local_result : out std_logic_vector(7 downto 0);
    last_value_result : out std_logic_vector(7 downto 0);
    resolved_value : out std_logic_vector(7 downto 0);
    converted_ulogic : out std_ulogic_vector(7 downto 0);
    converted_logic : out std_logic_vector(7 downto 0);
    rise_seen : out std_logic;
    fall_seen : out std_logic;
    bit_mapped : out bit_vector(7 downto 0);
    x01_mapped : out std_logic_vector(7 downto 0);
    x01z_mapped : out std_logic_vector(7 downto 0);
    ux01_mapped : out std_logic_vector(7 downto 0);
    promoted : out std_logic_vector(3 downto 0);
    unknown_seen : out boolean;
    known_seen : out boolean;
    mapped_01 : out std_logic_vector(7 downto 0);
    scalar_bit : out bit;
    scalar_unknown : out boolean
  );
end entity;

architecture rtl of vhdl_logic9 is
  signal attribute_source : std_logic_vector(7 downto 0);
  signal edge_clock : std_logic;
  signal wide_source : std_logic_vector(128 downto 0);
begin
  source <= "ULH-WZ01";
  inverted <= not source;
  anded <= source and "11111111";
  ored <= source or "00000000";
  xored <= source xor "11111111";
  nanded <= source nand "11111111";
  nored <= source nor "00000000";
  xnored <= source xnor "11111111";
  extracted <= source(7 downto 4);
  concatenated <= source(7 downto 4) & source(3 downto 0);
  delayed <= transport "ZWLH-U01" after 2 ns;
  equal_result <= true when source = "ULH-WZ01" else false;
  different_result <= true when source /= "ULH-WZ00" else false;
  local_copy : process
    variable exact_local :
      std_logic_vector(7 downto 0) := "ULH-WZ01";
  begin
    local_result <= exact_local;
    wait;
  end process;
  wide_source <= (others => 'H');
  wide_local_copy : process
    variable wide_exact_local :
      std_logic_vector(128 downto 0) := (others => 'U');
  begin
    wait for 1 ns;
    wide_exact_local := wide_source;
    wait;
  end process;
  attribute_source <= transport
    "ULH-WZ01" after 1 ns,
    "ZWLH-U01" after 2 ns;
  last_value_result <= attribute_source'last_value;
  resolved_value <= "ZL-HU01Z";
  resolved_value <= "HZZLZ10W";
  converted_ulogic <= std_ulogic_vector(source);
  converted_logic <= std_logic_vector(std_ulogic_vector(source));
  bit_mapped <= to_bitvector(source, '1');
  x01_mapped <= to_x01(source);
  x01z_mapped <= to_x01z(source);
  ux01_mapped <= to_ux01(source);
  promoted <= to_stdlogicvector(bit_vector'("1010"));
  unknown_seen <= is_x(source);
  known_seen <= is_x("01LH");
  mapped_01 <= to_01(source, '1');
  scalar_bit <= to_bit('U', '1');
  scalar_unknown <= is_x('H');
  edge_clock <= transport '0', '1' after 1 ns, '0' after 2 ns;
  rising_probe : process(edge_clock)
  begin
    if rising_edge(edge_clock) then
      rise_seen <= '1';
    end if;
  end process;
  falling_probe : process(edge_clock)
  begin
    if falling_edge(edge_clock) then
      fall_seen <= '1';
    end if;
  end process;
  string_probe : process
  begin
    report to_string(std_ulogic_vector'("ULH-WZ01"));
    report to_ostring(std_ulogic_vector'("00110101"));
    report to_hstring(std_ulogic_vector'("10101100"));
    report to_string(std_ulogic_vector'("11111111111111111111111111111111111111111111111111111111111111111"));
    report to_hstring(std_ulogic_vector'("11111111111111111111111111111111111111111111111111111111111111111111"));
    wait;
  end process;
end architecture;
)";
        assert(output.good());
    }

    const auto revision_source = directory.path / "revision_lexical.vhd";
    const auto wide_revision_value = std::string(137U, '1');
    constexpr std::array revision_profiles {
        std::pair { std::string_view { "1987" },
            std::string_view { "shared" } },
        std::pair { std::string_view { "1993" },
            std::string_view { "protected" } },
        std::pair { std::string_view { "2000" },
            std::string_view { "context" } },
        std::pair { std::string_view { "2002" },
            std::string_view { "context" } },
    };
    for (const auto& [standard, later_reserved_identifier] : revision_profiles) {
        {
            std::ofstream output { revision_source };
            output
                << "entity revision_lexical is\n"
                   "  port (result : out bit_vector(136 downto 0));\n"
                   "end revision_lexical;\n"
                   "architecture rtl of revision_lexical is\n"
                   "  signal "
                << later_reserved_identifier
                << " : bit_vector(136 downto 0);\n"
                   "begin\n  "
                << later_reserved_identifier << " <= B\""
                << wide_revision_value << "\";\n  result <= "
                << later_reserved_identifier
                << ";\nend rtl;\n";
            assert(output.good());
        }
        auto config = make_config(
            directory.path,
            revision_source,
            fsim::project::Optimization::o0);
        config.project.name = "vhdl-lexical-" + std::string { standard };
        config.project.top = "vhdl:work.revision_lexical(rtl)";
        config.build.cache_path = directory.path
            / ("cache-lexical-" + std::string { standard });
        config.source_sets.front().standard = std::string { standard };
        fsim::diagnostic::Engine diagnostics;
        auto project = fsim::app::build_project(config, diagnostics);
        if (!project) {
            for (const auto& diagnostic : diagnostics.diagnostics()) {
                std::cerr << diagnostic.code << ": "
                          << diagnostic.message << '\n';
            }
        }
        assert(project);
        const auto result_signal = project->design.find_signal("revision_lexical.result");
        assert(result_signal);
        fsim::app::Simulation simulation {
            std::move(*project),
            config.run.max_deltas,
            fsim::app::SimulationEngine::interpreter
        };
        const auto run = simulation.run();
        assert(run.status == fsim::runtime::RunStatus::completed);
        assert(
            simulation.read_signal(*result_signal).to_msb_string()
            == wide_revision_value);
    }

    const auto old_invalid_source = directory.path / "old_invalid_literal.vhd";
    {
        std::ofstream output { old_invalid_source };
        output << R"(
architecture rtl of old_invalid_literal is
  signal value : bit_vector(136 downto 0);
begin
  value <= 137B"1";
end architecture;
)";
        assert(output.good());
    }
    {
        auto config = make_config(
            directory.path,
            old_invalid_source,
            fsim::project::Optimization::o0);
        config.project.top = "vhdl:work.old_invalid_literal(rtl)";
        config.source_sets.front().standard = "2002";
        fsim::diagnostic::Engine diagnostics;
        const auto checked = fsim::app::check_project(config, diagnostics);
        assert(!checked);
        assert(std::ranges::any_of(
            diagnostics.diagnostics(),
            [](const fsim::diagnostic::Diagnostic& diagnostic) {
                return diagnostic.code == "FSIM-VHDL-LEX-001"
                    && diagnostic.span.begin.line == 5U
                    && diagnostic.span.begin.column == 12U;
            }));
    }

    {
        const auto config = make_config(
            directory.path,
            source,
            fsim::project::Optimization::o0);
        fsim::diagnostic::Engine diagnostics;
        const auto checked = fsim::app::check_project(config, diagnostics);
        if (!checked || diagnostics.has_error()) {
            for (const auto& diagnostic : diagnostics.diagnostics()) {
                std::cerr << diagnostic.code << ": " << diagnostic.message << "\n";
            }
        }
        assert(checked);
        assert(!diagnostics.has_error());
        assert(checked->source_count == 1);
        assert(checked->hdl_sources.size() == 1);
        // STD_LOGIC_1164 comes from the precompiled standard library
        // (owner 11-19, gate BD D2): no projected source, one precompiled
        // dependency on the 2008 edition's artifact.
        assert(std::ranges::none_of(checked->standard_sources,
            [](const fsim::app::CheckedSource& source) {
                return source.path.filename() == "std_logic_1164.vhdl"
                    || source.path.filename() == "std_logic_1164-body.vhdl";
            }));
        const auto logic_dependency = std::ranges::find(
            checked->precompiled_vhdl_package_dependencies,
            std::string { "ieee.std_logic_1164" },
            &fsim::library::VhdlPackageDependency::package);
        assert(logic_dependency
            != checked->precompiled_vhdl_package_dependencies.end());
        assert(logic_dependency->standard == "2008");
        assert(logic_dependency->revision.starts_with("fsim-stdlib:"));
        const auto& hir = checked->vhdl_hir;
        const auto package = std::ranges::find_if(
            hir.units(),
            [](const fsim::semantic::vhdl::Unit& unit) {
                return unit.kind == fsim::semantic::vhdl::UnitKind::package
                    && unit.library == "ieee"
                    && unit.name == "std_logic_1164"
                    && unit.primary_name.empty();
            });
        assert(package != hir.units().end());
        assert(package->standard_package_form
            == fsim::support::VhdlStandardPackageForm::artifact);
        assert(package->standard_package_revision
            == logic_dependency->revision);
        // The real declarations (IEEE 1076-2019 16.7): STD_ULOGIC is an
        // ordinary enumeration type carrying its native identity, and the
        // resolved subtypes are declared.
        const auto declared = [&](const std::string_view name,
                                  const fsim::semantic::vhdl::DeclarationForm form) {
            return std::ranges::any_of(package->declarations,
                [&](const auto id) {
                    const auto* declaration = hir.find_declaration(id);
                    return declaration != nullptr && declaration->form == form
                        && fsim::support::ascii_lower(declaration->name)
                            == name;
                });
        };
        using Form = fsim::semantic::vhdl::DeclarationForm;
        assert(declared("std_ulogic", Form::type));
        assert(declared("std_logic", Form::subtype));
        assert(declared("std_logic_vector", Form::subtype));
        assert(declared("x01", Form::subtype));
        assert(declared("ux01z", Form::subtype));
        assert(std::ranges::any_of(package->declarations, [&](const auto id) {
            const auto* declaration = hir.find_declaration(id);
            const auto* native = declaration != nullptr
                ? fsim::semantic::vhdl_native_of(*declaration)
                : nullptr;
            return native != nullptr
                && native->name == fsim::semantic::VhdlNativeName::std_ulogic;
        }));
        // The package body stays in the precompiled library until
        // elaboration links it (lazy load): the checked HIR holds none.
        assert(std::ranges::none_of(
            hir.units(),
            [](const fsim::semantic::vhdl::Unit& unit) {
                return unit.kind == fsim::semantic::vhdl::UnitKind::package
                    && unit.library == "ieee"
                    && unit.name == "std_logic_1164"
                    && !unit.primary_name.empty();
            }));
    }

    const auto conflict_source = directory.path / "std_logic_1164_conflict.vhd";
    {
        std::ofstream output { conflict_source };
        output << R"(
library ieee;
use ieee.std_logic_1164.all;
package std_logic_1164 is
end package std_logic_1164;
)";
        assert(output.good());
    }
    {
        auto config = make_config(
            directory.path,
            conflict_source,
            fsim::project::Optimization::o0);
        config.source_sets.front().library = "ieee";
        fsim::diagnostic::Engine diagnostics;
        const auto checked = fsim::app::check_project(config, diagnostics);
        assert(!checked);
        assert(std::ranges::any_of(
            diagnostics.diagnostics(),
            [](const fsim::diagnostic::Diagnostic& diagnostic) {
                return diagnostic.code == "FSIM-FE-VHSTD-004";
            }));
    }

    const auto textio_source = directory.path / "std_logic_textio_use.vhd";
    {
        std::ofstream output { textio_source };
        output << R"(
library ieee;
use ieee.std_logic_textio.all;
entity std_logic_textio_use is
end entity;
)";
        assert(output.good());
    }
    {
        const auto config = make_config(
            directory.path,
            textio_source,
            fsim::project::Optimization::o0);
        fsim::diagnostic::Engine diagnostics;
        const auto checked = fsim::app::check_project(config, diagnostics);
        assert(checked);
        assert(!diagnostics.has_error());
        // STD_LOGIC_1164, TEXTIO (gate BD D2) and STD_LOGIC_TEXTIO (gate BD2
        // E2) are precompiled: no source is injected.
        assert(checked->standard_sources.empty());
        assert(std::ranges::any_of(
            checked->precompiled_vhdl_package_dependencies,
            [](const fsim::library::VhdlPackageDependency& dependency) {
                return dependency.package == "ieee.std_logic_textio"
                    && dependency.revision.starts_with("fsim-stdlib:");
            }));
        assert(std::ranges::any_of(
            checked->vhdl_hir.units(),
            [](const fsim::semantic::vhdl::Unit& unit) {
                return unit.kind == fsim::semantic::vhdl::UnitKind::package
                    && unit.library == "ieee"
                    && unit.name == "std_logic_textio";
            }));
    }

    const auto dynamic_string_source = directory.path / "dynamic_logic_string.vhd";
    {
        std::ofstream output { dynamic_string_source };
        output << R"(
library ieee;
use ieee.std_logic_1164.all;
entity dynamic_logic_string is
end entity;
architecture rtl of dynamic_logic_string is
  signal value : std_logic_vector(3 downto 0);
begin
  value <= "1010";
  probe : process(value)
  begin
    report to_hstring(value);
  end process;
end architecture;
)";
        assert(output.good());
    }
    {
        auto config = make_config(
            directory.path,
            dynamic_string_source,
            fsim::project::Optimization::o0);
        config.project.top = "vhdl:work.dynamic_logic_string(rtl)";
        fsim::diagnostic::Engine diagnostics;
        // TO_HSTRING of a runtime value formats it when the report executes.
        const auto project = fsim::app::build_project(config, diagnostics);
        assert(project);
        assert(!diagnostics.has_error());
    }

    const auto sv_parent_source = directory.path / "sv_parent.sv";
    {
        std::ofstream output { sv_parent_source };
        output << R"(
module sv_logic9_parent;
  logic [7:0] result;
  vhdl_logic9_child child(.result(result));
endmodule
)";
        assert(output.good());
    }
    const auto vhdl_child_source = directory.path / "vhdl_child.vhd";
    {
        std::ofstream output { vhdl_child_source };
        output << R"(
library ieee;
use ieee.std_logic_1164.all;
entity vhdl_logic9_child is
  port (result : out std_logic_vector(7 downto 0));
end vhdl_logic9_child;
library ieee;
use ieee.std_logic_1164.all;
use ieee.std_logic_unsigned.all;
architecture rtl of vhdl_logic9_child is
  signal wide_down_source : std_logic_vector(136 downto 0);
  signal wide_down_result : std_logic_vector(136 downto 0);
  signal wide_up_source : std_logic_vector(0 to 136);
  signal wide_up_result : std_logic_vector(0 to 136);
begin
  result <= "ULH-WZ01";
  wide_down_source <= (136 => '1', others => '0');
  wide_down_result <= wide_down_source + 1;
  wide_up_source <= (136 => '1', others => '0');
  wide_up_result <= wide_up_source + 1;
end rtl;
)";
        assert(output.good());
    }

    const auto vhdl_parent_source = directory.path / "vhdl_parent.vhd";
    {
        std::ofstream output { vhdl_parent_source };
        output << R"(
library ieee;
use ieee.std_logic_1164.all;
entity vhdl_logic9_parent is
  port (result : out std_logic_vector(7 downto 0));
end vhdl_logic9_parent;
library ieee;
use ieee.std_logic_1164.all;
use ieee.std_logic_unsigned.all;
architecture rtl of vhdl_logic9_parent is
  component sv_logic9_child is
    port (
      data : in std_logic_vector(7 downto 0);
      result : out std_logic_vector(7 downto 0)
    );
  end component;
  signal source : std_logic_vector(7 downto 0);
  signal wide_down_source : std_logic_vector(136 downto 0);
  signal wide_down_result : std_logic_vector(136 downto 0);
  signal wide_up_source : std_logic_vector(0 to 136);
  signal wide_up_result : std_logic_vector(0 to 136);
begin
  source <= "ULH-WZ01";
  wide_down_source <= (136 => '1', others => '0');
  wide_down_result <= wide_down_source + 1;
  wide_up_source <= (136 => '1', others => '0');
  wide_up_result <= wide_up_source + 1;
  child : sv_logic9_child
    port map (data => source, result => result);
end rtl;
)";
        assert(output.good());
    }
    const auto sv_child_source = directory.path / "sv_child.sv";
    {
        std::ofstream output { sv_child_source };
        output << R"(
module sv_logic9_child(
  input logic [7:0] data,
  output logic [7:0] result
);
  assign result = data;
endmodule
)";
        assert(output.good());
    }

    for (const auto optimization : {
             fsim::project::Optimization::o0,
             fsim::project::Optimization::o2 }) {
        const auto config = make_config(directory.path, source, optimization);
        const auto reference = run_once(
            config, fsim::app::SimulationEngine::interpreter);
        const auto compiled = run_once(
            config, fsim::app::SimulationEngine::compiled);
        verify_capture(reference);
        verify_capture(compiled);
        assert(reference.result.status == compiled.result.status);
        assert(reference.result.time == compiled.result.time);
        assert(reference.result.delta == compiled.result.delta);
        assert(reference.values == compiled.values);
        assert(reference.local_value == compiled.local_value);
        assert(reference.wide_local_value == compiled.wide_local_value);
        assert(reference.reports == compiled.reports);
        assert(
            reference.resolved_drivers
            == compiled.resolved_drivers);
        assert(reference.vcd == compiled.vcd);
#if defined(FSIM_HAS_LLVM)
        assert(compiled.native_cache.hits == 0);
#endif

        for (const auto standard : {
                 std::string_view { "1987" },
                 std::string_view { "1993" },
                 std::string_view { "2000" },
                 std::string_view { "2002" } }) {
            const auto expected_wide_down
                = "1" + std::string(135, '0') + "1";
            const auto expected_wide_up
                = std::string(135, '0') + "10";
            const auto sv_parent_config = make_mixed_config(
                directory.path,
                sv_parent_source,
                vhdl_child_source,
                "sv:work.sv_logic9_parent",
                { "sv_logic9_parent.child",
                    "vhdl:work.vhdl_logic9_child(rtl)",
                    std::nullopt },
                "sv-parent-logic9-" + std::string { standard },
                optimization,
                standard);
            const auto sv_parent_reference = run_mixed(
                sv_parent_config,
                fsim::app::SimulationEngine::interpreter,
                "sv_logic9_parent.result",
                std::nullopt,
                "sv_logic9_parent.child.wide_down_result",
                "sv_logic9_parent.child.wide_up_result");
            const auto sv_parent_compiled = run_mixed(
                sv_parent_config,
                fsim::app::SimulationEngine::compiled,
                "sv_logic9_parent.result",
                std::nullopt,
                "sv_logic9_parent.child.wide_down_result",
                "sv_logic9_parent.child.wide_up_result");
            assert(
                sv_parent_reference.result.status
                == fsim::runtime::RunStatus::completed);
            assert(sv_parent_reference.value == "X01XXZ01");
            assert(sv_parent_reference.wide_down == expected_wide_down);
            assert(sv_parent_reference.wide_up == expected_wide_up);
            assert(
                sv_parent_reference.result.status
                == sv_parent_compiled.result.status);
            assert(
                sv_parent_reference.result.time
                == sv_parent_compiled.result.time);
            assert(
                sv_parent_reference.result.delta
                == sv_parent_compiled.result.delta);
            assert(
                sv_parent_reference.value
                == sv_parent_compiled.value);
            assert(
                sv_parent_reference.wide_down
                == sv_parent_compiled.wide_down);
            assert(
                sv_parent_reference.wide_up
                == sv_parent_compiled.wide_up);
            assert(sv_parent_reference.standard == standard);
            assert(
                sv_parent_reference.standard
                == sv_parent_compiled.standard);
            assert(
                sv_parent_reference.predefined_environment
                == sv_parent_compiled.predefined_environment);
            assert(
                sv_parent_reference.compatibility_profile
                == sv_parent_compiled.compatibility_profile);
            assert(
                sv_parent_reference.package
                == sv_parent_compiled.package);
            assert(
                sv_parent_reference.package_revision
                == sv_parent_compiled.package_revision);
            assert(
                sv_parent_reference.unit_identity
                == sv_parent_compiled.unit_identity);
            assert(
                sv_parent_reference.provenance_vcd
                == sv_parent_compiled.provenance_vcd);

            const auto vhdl_parent_config = make_mixed_config(
                directory.path,
                sv_child_source,
                vhdl_parent_source,
                "vhdl:work.vhdl_logic9_parent(rtl)",
                { "vhdl_logic9_parent.child",
                    "sv:work.sv_logic9_child",
                    std::nullopt },
                "vhdl-parent-logic9-" + std::string { standard },
                optimization,
                standard);
            const auto vhdl_parent_reference = run_mixed(
                vhdl_parent_config,
                fsim::app::SimulationEngine::interpreter,
                "vhdl_logic9_parent.result",
                "vhdl_logic9_parent.child.result",
                "vhdl_logic9_parent.wide_down_result",
                "vhdl_logic9_parent.wide_up_result");
            const auto vhdl_parent_compiled = run_mixed(
                vhdl_parent_config,
                fsim::app::SimulationEngine::compiled,
                "vhdl_logic9_parent.result",
                "vhdl_logic9_parent.child.result",
                "vhdl_logic9_parent.wide_down_result",
                "vhdl_logic9_parent.wide_up_result");
            assert(
                vhdl_parent_reference.result.status
                == fsim::runtime::RunStatus::completed);
            assert(vhdl_parent_reference.value == "X01XXZ01");
            assert(vhdl_parent_reference.wide_down == expected_wide_down);
            assert(vhdl_parent_reference.wide_up == expected_wide_up);
            assert(
                vhdl_parent_reference.result.status
                == vhdl_parent_compiled.result.status);
            assert(
                vhdl_parent_reference.result.time
                == vhdl_parent_compiled.result.time);
            assert(
                vhdl_parent_reference.result.delta
                == vhdl_parent_compiled.result.delta);
            assert(
                vhdl_parent_reference.value
                == vhdl_parent_compiled.value);
            assert(
                vhdl_parent_reference.wide_down
                == vhdl_parent_compiled.wide_down);
            assert(
                vhdl_parent_reference.wide_up
                == vhdl_parent_compiled.wide_up);
            assert(vhdl_parent_reference.standard == standard);
            assert(
                vhdl_parent_reference.predefined_environment
                == vhdl_parent_compiled.predefined_environment);
            assert(
                vhdl_parent_reference.compatibility_profile
                == vhdl_parent_compiled.compatibility_profile);
            assert(
                vhdl_parent_reference.package
                == vhdl_parent_compiled.package);
            assert(
                vhdl_parent_reference.package_revision
                == vhdl_parent_compiled.package_revision);
            assert(
                vhdl_parent_reference.unit_identity
                == vhdl_parent_compiled.unit_identity);
            assert(
                vhdl_parent_reference.provenance_vcd
                == vhdl_parent_compiled.provenance_vcd);
        }
    }

    verify_dynamic_part_insert_template_sharing(directory.path);
    verify_dynamic_projected_template_sharing(directory.path);
    verify_wide_projected_waveforms(directory.path);
    verify_wide_signal_attributes(directory.path);

    std::cout
        << "FSIM-VHDL-OLDER-MODES-PASS "
           "revisions=1987/1993/2000/2002 "
           "engines=interpreter/llvm-o0/llvm-o2 "
           "stages=mixed-systemverilog/debug/vhpi/vcd widths=137logic9 "
           "directions=ascending/descending resources=as6g/delta1000/vcd64\n";
    return 0;
}
