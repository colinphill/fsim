// SPDX-License-Identifier: Apache-2.0
#include "fsim/app/application.hpp"
#include "fsim/app/built_project.hpp"
#include "fsim/runtime/simir.hpp"

#include "fsim/runtime/vcd_writer.hpp"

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
#include <utility>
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
    std::array<std::string, 5> values;
    std::uint64_t protected_value { };
    std::string protected_wide;
    std::string access_local;
    std::string physical_local;
    std::string debugger_output;
    std::string vcd;
    std::vector<std::string> specialization_keys;
    std::string design_key;
    std::size_t compiled_processes { };
    std::size_t compiled_modules { };
    fsim::app::NativeCacheStatistics cache;
};

void write_source(
    const std::filesystem::path& source,
    const std::uint32_t increment)
{
    // FSIM-CONFORMANCE CF-VHDL-ACCESS-001 source=SRC-IEEE-P1076 expectation=execute
    // FSIM-CONFORMANCE CF-VHDL-PROTECTED-001 source=SRC-UVVM expectation=execute
    // FSIM-CONFORMANCE CF-VHDL-PHYSICAL-001 source=SRC-IEEE-P1076 expectation=execute
    std::ofstream output { source };
    output << R"(
package Counter_Types is
  type Counter is protected
    procedure Add(Value : integer);
    impure function Read return integer;
  end protected Counter;
  type Wide_Store is protected
    procedure Fill;
  end protected Wide_Store;
end package;

package body Counter_Types is
  type Counter is protected body
    variable Current_Value : integer := 7;
    procedure Add(Value : integer) is
    begin
      Current_Value := Current_Value + Value;
    end procedure;
    impure function Read return integer is
    begin
      return Current_Value;
    end function;
  end protected body Counter;
  type Wide_Store is protected body
    variable Wide_Value : bit_vector(136 downto 0);
    procedure Fill is
    begin
      Wide_Value := (others => '1');
    end procedure;
  end protected body Wide_Store;
end package body;

entity Advanced_Types is
end entity;

use work.Counter_Types.all;
architecture rtl of advanced_types is
  -- IEEE 1076-2008 9.3.5, 9.3.7, 5.4.1: the qualified expression's type
  -- mark gives the allocated object the designated bounds 7 downto 0 (a
  -- BIT_VECTOR'(...) literal would have 0 to 7, which no Byte_Pointer
  -- value designates: FSIM-ELAB-VHACCESS-023, gate BD2 V54).
  subtype Byte is bit_vector(7 downto 0);
  type Byte_Pointer is access Byte;
  type Distance is range -2000000 to 2000000 units
    um;
    mm = 1000 um;
  end units Distance;
  shared variable Shared_Counter : Counter;
  shared variable Shared_Wide : Wide_Store;
  signal Access_Result : bit_vector(7 downto 0);
  signal Was_Null : boolean;
  signal Was_Deallocated : boolean;
  signal Fresh_Identity : boolean;
  signal Physical_Result : Distance;
begin
  exercise : process
    variable Pointer : Byte_Pointer;
    variable Alias_Value : Byte_Pointer;
    variable Local_Distance : Distance;
  begin
    Was_Null <= Pointer = null;
    Pointer := new Byte'("10100101");
    Alias_Value := Pointer;
    Access_Result <= Pointer.all;
    Deallocate(Pointer);
    Was_Deallocated <= Pointer = null;
    Pointer := new Byte'("01011010");
    Fresh_Identity <= Alias_Value /= Pointer;
    Local_Distance := 2 mm;
    Physical_Result <= Local_Distance + )"
           << increment << R"( um;
    Shared_Counter.Add()"
           << increment << R"();
    Shared_Counter.Add(Shared_Counter.Read);
    wait;
  end process;

  wide_exercise : process
  begin
    Shared_Wide.Fill;
    wait;
  end process;
end architecture;
)";
    assert(output.good());
}

fsim::project::Config make_config(
    const std::filesystem::path& directory,
    const std::filesystem::path& source,
    const fsim::project::Optimization optimization)
{
    fsim::project::Config config;
    config.base_directory = directory;
    config.project.name = "vhdl-advanced-types";
    config.project.top = "vhdl:work.advanced_types(rtl)";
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

    std::optional<std::pair<
        fsim::runtime::simir::ProcessId, std::size_t>>
        access_local;
    std::optional<std::pair<
        fsim::runtime::simir::ProcessId, std::size_t>>
        physical_local;
    for (const auto& process : project->design.processes()) {
        for (std::size_t index = 0;
            index < process.debug_locals.size(); ++index) {
            const auto& local = process.debug_locals[index];
            if (local.name == "pointer") {
                assert(local.type_name == "byte_pointer" && local.width == 32);
                access_local = std::pair { process.id, index };
            } else if (local.name == "local_distance") {
                assert(local.type_name == "distance" && local.width == 32);
                physical_local = std::pair { process.id, index };
            }
        }
    }
    assert(access_local && physical_local);
    const auto protected_member = project->design.find_container(
        "advanced_types.shared_counter.current_value");
    const auto protected_wide = project->design.find_container(
        "advanced_types.shared_wide.wide_value");
    assert(protected_member && protected_wide);

    Capture capture;
    capture.design_key = project->cache_key;
    capture.specialization_keys = project->specialization_cache_keys;
    fsim::app::Simulation simulation {
        std::move(*project), config.run.max_deltas, engine
    };
    capture.compiled_processes = simulation.compiled_process_count();
    capture.compiled_modules = simulation.compiled_module_count();
    capture.cache = simulation.native_cache_statistics();

    constexpr std::array<std::string_view, 5> paths {
        "advanced_types.access_result",
        "advanced_types.was_null",
        "advanced_types.was_deallocated",
        "advanced_types.fresh_identity",
        "advanced_types.physical_result"
    };
    constexpr std::array<std::size_t, 5> widths { 8, 1, 1, 1, 32 };
    std::array<fsim::runtime::simir::SignalId, 5> signals { };
    std::array<fsim::runtime::VcdSignal, 5> traces { };
    std::ostringstream vcd_output;
    fsim::runtime::VcdWriter vcd { vcd_output, "1ns", 64 };
    for (std::size_t index = 0; index < paths.size(); ++index) {
        const auto signal = simulation.find_signal(paths[index]);
        assert(signal);
        signals[index] = *signal;
        traces[index] = vcd.declare_signal(
            std::string { paths[index] }, widths[index]);
    }
    vcd.begin();
    for (std::size_t index = 0; index < signals.size(); ++index) {
        vcd.change(traces[index], simulation.read_signal(signals[index]));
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
    for (std::size_t index = 0; index < signals.size(); ++index) {
        capture.values[index] = simulation.read_signal(signals[index]).to_msb_string();
    }
    capture.protected_value = simulation.read_container_object(*protected_member)
                                  .elements.at(0)
                                  .low_word()
                                  .aval;
    capture.protected_wide = simulation.read_container_object(*protected_wide)
                                 .elements.at(0)
                                 .to_msb_string();
    capture.access_local = simulation.read_process_local(
                                         access_local->first, access_local->second)
                               .to_msb_string();
    capture.physical_local = simulation.read_process_local(
                                           physical_local->first, physical_local->second)
                                 .to_msb_string();
    {
        std::ostringstream debugger_output;
        std::ostringstream debugger_error;
        fsim::app::DebuggerControl debugger {
            simulation, debugger_output, debugger_error
        };
        debugger.execute({ "show", "access_result" });
        debugger.execute({ "show", "physical_result" });
        assert(debugger_error.str().empty());
        capture.debugger_output = debugger_output.str();
    }
    vcd.flush();
    capture.vcd = vcd_output.str();
    return capture;
}

void verify_capture(
    const Capture& capture,
    const std::uint32_t increment)
{
    assert(capture.result.status == fsim::runtime::RunStatus::completed);
    assert(capture.values[0] == "10100101");
    assert(capture.values[1] == "1");
    assert(capture.values[2] == "1");
    assert(capture.values[3] == "1");
    assert(
        capture.values[4]
        == fsim::runtime::PackedLogic4::from_aval_bval(
            32, 2000 + increment, 0)
            .to_msb_string());
    assert(capture.protected_value == 2 * (7 + increment));
    assert(capture.protected_wide == std::string(137, '1'));
    assert(capture.access_local
        == "00000000000000000000000000000010");
    assert(
        capture.physical_local
        == "00000000000000000000011111010000");
    assert(
        capture.debugger_output.find("access_result = 10100101")
        != std::string::npos);
    assert(
        capture.debugger_output.find("physical_result = ")
        != std::string::npos);
    assert(capture.vcd.find("b10100101") != std::string::npos);
    assert(capture.vcd.find(capture.values[4]) != std::string::npos);
}

void verify_vhdl_1987_declaration_execution(
    const std::filesystem::path& directory)
{
    const auto legacy_directory = directory / "legacy-1987";
    std::filesystem::create_directories(legacy_directory);
    const auto source = legacy_directory / "legacy_declarations.vhd";
    {
        std::ofstream output { source };
        output << R"(
entity Legacy_Declarations is
  port (Result : out bit_vector(136 downto 0));
end Legacy_Declarations;
architecture rtl of Legacy_Declarations is
begin
  exercise : process
  begin
    Result <= B")"
               << std::string(137U, '1') << R"(";
    wait;
  end process;
end rtl;
)";
        assert(output.good());
    }

    fsim::project::Config config;
    config.base_directory = legacy_directory;
    config.project.name = "vhdl87-declarations";
    config.project.top = "vhdl:work.legacy_declarations(rtl)";
    config.project.time_resolution = "1ns";
    config.build.optimization = fsim::project::Optimization::o0;
    config.build.cache_path = legacy_directory / "cache";
    config.run.max_deltas = 1000;
    fsim::project::SourceSet sources;
    sources.language = fsim::project::Language::vhdl;
    sources.standard = "1987";
    sources.library = "work";
    sources.files.push_back(source);
    config.source_sets.push_back(std::move(sources));

    fsim::diagnostic::Engine diagnostics;
    auto project = fsim::app::build_project(config, diagnostics);
    if (!project) {
        for (const auto& diagnostic : diagnostics.diagnostics()) {
            std::cerr << diagnostic.code << ": " << diagnostic.message << '\n';
        }
    }
    assert(project);
    fsim::app::Simulation simulation {
        std::move(*project), config.run.max_deltas,
        fsim::app::SimulationEngine::interpreter
    };
    const auto signal = simulation.find_signal("legacy_declarations.result");
    assert(signal);
    const auto result = simulation.run();
    const auto value = simulation.read_signal(*signal).to_msb_string();
    assert(result.status == fsim::runtime::RunStatus::completed && value.size() == 137U && std::ranges::all_of(value, [](const char bit) { return bit == '1'; }));
}

void verify_vhdl_1993_shared_execution(
    const std::filesystem::path& directory)
{
    const auto legacy_directory = directory / "legacy-1993-shared";
    std::filesystem::create_directories(legacy_directory);
    const auto source = legacy_directory / "legacy_shared.vhd";
    {
        std::ofstream output { source };
        output << R"(
entity Legacy_Shared is end entity;
architecture rtl of legacy_shared is
  shared variable Count : integer := 1;
  signal Observed : integer;
begin
  first : process
  begin
    Count := Count + 2;
    Observed <= Count;
    wait;
  end process;
  second : process
  begin
    Count := Count + 3;
    wait;
  end process;
end architecture;
)";
        assert(output.good());
    }

    fsim::project::Config config;
    config.base_directory = legacy_directory;
    config.project.name = "vhdl93-shared";
    config.project.top = "vhdl:work.legacy_shared(rtl)";
    config.project.time_resolution = "1ns";
    config.build.optimization = fsim::project::Optimization::o0;
    config.build.cache_path = legacy_directory / "cache";
    config.run.max_deltas = 1000;
    fsim::project::SourceSet sources;
    sources.language = fsim::project::Language::vhdl;
    sources.standard = "1993";
    sources.library = "work";
    sources.files.push_back(source);
    config.source_sets.push_back(std::move(sources));

    for (const auto engine : {
             fsim::app::SimulationEngine::interpreter,
             fsim::app::SimulationEngine::compiled }) {
        fsim::diagnostic::Engine diagnostics;
        auto project = fsim::app::build_project(config, diagnostics);
        if (!project) {
            for (const auto& diagnostic : diagnostics.diagnostics()) {
                std::cerr << diagnostic.code << ": " << diagnostic.message << '\n';
            }
        }
        assert(project);
        fsim::app::Simulation simulation {
            std::move(*project), config.run.max_deltas, engine
        };
        const auto count = simulation.find_signal("legacy_shared.count");
        const auto observed = simulation.find_signal("legacy_shared.observed");
        assert(count && observed);
        assert(simulation.read_signal(*count).low_word().aval == 1U);
        const auto result = simulation.run();
        assert(
            result.status == fsim::runtime::RunStatus::completed
            && simulation.read_signal(*count).low_word().aval == 6U
            && simulation.read_signal(*observed).low_word().aval == 3U);
    }
}

void verify_vhdl_2008_shared_ram_compatibility(
    const std::filesystem::path& directory)
{
    const auto ram_directory = directory / "legacy-2008-shared-ram";
    std::filesystem::create_directories(ram_directory);
    const auto entity_source = ram_directory / "shared_ram_entity.vhd";
    {
        std::ofstream output { entity_source };
        output << R"(
entity Shared_Ram_Compatibility is end entity;
)";
        assert(output.good());
    }
    {
        std::ofstream architecture_output {
            ram_directory / "shared_ram_architecture.vhd" };
        architecture_output << R"(
library ieee;
use ieee.std_logic_1164.all;
architecture rtl of shared_ram_compatibility is
  type ram_t is array (0 to 3) of std_logic_vector(7 downto 0);
  shared variable ram : ram_t;
  shared variable shared_bit : std_logic;
  signal clock : std_logic := '0';
  signal write_first : std_logic := '0';
  signal write_second : std_logic := '0';
  signal bit_after_first_write : std_logic;
  signal bit_before_second_write : std_logic;
  signal bit_after_second_write : std_logic;
  signal bit_observed_first : std_logic;
  signal bit_observed_second : std_logic;
  signal read_after_first_write : std_logic_vector(7 downto 0);
  signal read_before_second_write : std_logic_vector(7 downto 0);
  signal read_after_second_write : std_logic_vector(7 downto 0);
  signal observed_first : std_logic_vector(7 downto 0);
  signal observed_second : std_logic_vector(7 downto 0);
  signal observed_disjoint_first : std_logic_vector(7 downto 0);
  signal observed_disjoint_second : std_logic_vector(7 downto 0);
begin
  writer_zero : process(clock)
  begin
    if clock'event and clock = '1' then
      if write_first = '1' then
        shared_bit := '0';
        bit_after_first_write <= shared_bit;
        ram(0) := x"AA";
        read_after_first_write <= ram(0);
        ram(1) := x"3C";
      end if;
    end if;
  end process;

  writer_one : process(clock)
  begin
    if clock'event and clock = '1' then
      if write_second = '1' then
        bit_before_second_write <= shared_bit;
        shared_bit := '1';
        bit_after_second_write <= shared_bit;
        read_before_second_write <= ram(0);
        ram(0) := x"55";
        read_after_second_write <= ram(0);
      end if;
    end if;
  end process;

  reader : process
  begin
    wait until clock'event and clock = '0';
    bit_observed_first <= shared_bit;
    observed_first <= ram(0);
    observed_disjoint_first <= ram(1);
    wait until clock'event and clock = '0';
    bit_observed_second <= shared_bit;
    observed_second <= ram(0);
    observed_disjoint_second <= ram(1);
    wait;
  end process;

  stimulus : process
  begin
    write_first <= '1';
    wait for 5 ns;
    clock <= '1';
    wait for 5 ns;
    clock <= '0';
    write_first <= '0';
    write_second <= '1';
    wait for 5 ns;
    clock <= '1';
    wait for 5 ns;
    clock <= '0';
    wait;
  end process;
end architecture;
)";
        assert(architecture_output.good());
    }

    const auto make_config = [&](const fsim::project::Optimization optimization,
                                  const bool entity_compatibility,
                                  const bool architecture_compatibility) {
        fsim::project::Config config;
        config.base_directory = ram_directory;
        config.project.name = "vhdl-2008-shared-ram";
        config.project.top = "vhdl:work.shared_ram_compatibility(rtl)";
        config.project.time_resolution = "1ns";
        config.build.optimization = optimization;
        config.build.cache_path = ram_directory
            / (optimization == fsim::project::Optimization::o0
                    ? "cache-o0"
                    : "cache-o2");
        config.run.max_deltas = 1000;
        fsim::project::SourceSet entity_sources;
        entity_sources.language = fsim::project::Language::vhdl;
        entity_sources.standard = "2008";
        entity_sources.library = "work";
        if (entity_compatibility) {
            entity_sources.vhdl_compatibility
                = "legacy-unprotected-shared-variable";
        }
        entity_sources.files.push_back(entity_source);
        config.source_sets.push_back(std::move(entity_sources));
        fsim::project::SourceSet architecture_sources;
        architecture_sources.language = fsim::project::Language::vhdl;
        architecture_sources.standard = "2008";
        architecture_sources.library = "work";
        if (architecture_compatibility) {
            architecture_sources.vhdl_compatibility
                = "legacy-unprotected-shared-variable";
        }
        architecture_sources.files.push_back(
            ram_directory / "shared_ram_architecture.vhd");
        config.source_sets.push_back(std::move(architecture_sources));
        return config;
    };

    for (const auto optimization : {
             fsim::project::Optimization::o0,
             fsim::project::Optimization::o2 }) {
        auto config = make_config(optimization, false, true);

        for (const auto engine : {
                 fsim::app::SimulationEngine::interpreter,
                 fsim::app::SimulationEngine::compiled }) {
            fsim::diagnostic::Engine diagnostics;
            auto project = fsim::app::build_project(config, diagnostics);
            if (!project) {
                for (const auto& diagnostic : diagnostics.diagnostics()) {
                    std::cerr << diagnostic.code << ": "
                              << diagnostic.message << '\n';
                }
            }
            assert(project);
            fsim::app::Simulation simulation {
                std::move(*project), config.run.max_deltas, engine
            };
            const auto bit_after_first_write
                = simulation.find_signal(
                    "shared_ram_compatibility.bit_after_first_write");
            const auto bit_before_second_write
                = simulation.find_signal(
                    "shared_ram_compatibility.bit_before_second_write");
            const auto bit_after_second_write
                = simulation.find_signal(
                    "shared_ram_compatibility.bit_after_second_write");
            const auto bit_observed_first
                = simulation.find_signal(
                    "shared_ram_compatibility.bit_observed_first");
            const auto bit_observed_second
                = simulation.find_signal(
                    "shared_ram_compatibility.bit_observed_second");
            const auto read_after_first_write
                = simulation.find_signal(
                    "shared_ram_compatibility.read_after_first_write");
            const auto read_before_second_write
                = simulation.find_signal(
                    "shared_ram_compatibility.read_before_second_write");
            const auto read_after_second_write
                = simulation.find_signal(
                    "shared_ram_compatibility.read_after_second_write");
            const auto observed_first
                = simulation.find_signal(
                    "shared_ram_compatibility.observed_first");
            const auto observed_second
                = simulation.find_signal(
                    "shared_ram_compatibility.observed_second");
            const auto observed_disjoint_first
                = simulation.find_signal(
                    "shared_ram_compatibility.observed_disjoint_first");
            const auto observed_disjoint_second
                = simulation.find_signal(
                    "shared_ram_compatibility.observed_disjoint_second");
            assert(bit_after_first_write && bit_before_second_write
                && bit_after_second_write && bit_observed_first
                && bit_observed_second && read_after_first_write
                && read_before_second_write && read_after_second_write
                && observed_first && observed_second
                && observed_disjoint_first && observed_disjoint_second);
            const auto result = simulation.run();
            assert(result.status == fsim::runtime::RunStatus::completed);
            assert(simulation.read_signal(*bit_after_first_write)
                .to_msb_string() == "0");
            assert(simulation.read_signal(*bit_before_second_write)
                .to_msb_string() == "0");
            assert(simulation.read_signal(*bit_after_second_write)
                .to_msb_string() == "1");
            assert(simulation.read_signal(*bit_observed_first)
                .to_msb_string() == "0");
            assert(simulation.read_signal(*bit_observed_second)
                .to_msb_string() == "1");
            assert(simulation.read_signal(*read_after_first_write)
                .to_msb_string() == "10101010");
            assert(simulation.read_signal(*read_before_second_write)
                .to_msb_string() == "10101010");
            assert(simulation.read_signal(*read_after_second_write)
                .to_msb_string() == "01010101");
            assert(simulation.read_signal(*observed_first)
                .to_msb_string() == "10101010");
            assert(simulation.read_signal(*observed_second)
                .to_msb_string() == "01010101");
            assert(simulation.read_signal(*observed_disjoint_first)
                .to_msb_string() == "00111100");
            assert(simulation.read_signal(*observed_disjoint_second)
                .to_msb_string() == "00111100");
        }

        for (const auto& [entity_compatibility, architecture_compatibility] : {
                 std::pair { false, false }, std::pair { true, false } }) {
            const auto rejected_config = make_config(
                optimization, entity_compatibility,
                architecture_compatibility);
            fsim::diagnostic::Engine rejected_diagnostics;
            const auto rejected_project = fsim::app::build_project(
                rejected_config, rejected_diagnostics);
            assert(!rejected_project);
            assert(std::ranges::any_of(
                rejected_diagnostics.diagnostics(),
                [](const auto& diagnostic) {
                    return diagnostic.code == "FSIM-ELAB-VHPROTECTED-008";
                }));
        }
    }
}

void verify_vhdl_2019_access_lifetime(
    const std::filesystem::path& directory)
{
    const auto lifetime_directory = directory / "access-2019";
    std::filesystem::create_directories(lifetime_directory);
    const auto source = lifetime_directory / "access_lifetime.vhd";
    {
        std::ofstream output { source };
        output << R"(
entity Access_Lifetime is end entity;
architecture rtl of access_lifetime is
  type Bit_Pointer is access bit;
  signal Released_Null : boolean;
  signal Alias_Value : bit;
  signal Fresh_Value : bit;
begin
  exercise : process
    variable Pointer : Bit_Pointer;
    variable Saved : Bit_Pointer;
  begin
    Pointer := new bit;
    Saved := Pointer;
    Deallocate(Pointer);
    Deallocate(Pointer);
    Released_Null <= Pointer = null;
    Alias_Value <= Saved.all;
    Saved := null;
    Pointer := new bit;
    Pointer.all := '1';
    Fresh_Value <= Pointer.all;
    wait;
  end process;
end architecture;
)";
        assert(output.good());
    }

    for (const auto optimization : {
             fsim::project::Optimization::o0,
             fsim::project::Optimization::o2 }) {
        fsim::project::Config config;
        config.base_directory = lifetime_directory;
        config.project.name = "vhdl-2019-access-lifetime";
        config.project.top = "vhdl:work.access_lifetime(rtl)";
        config.project.time_resolution = "1ns";
        config.build.optimization = optimization;
        config.build.cache_path = lifetime_directory
            / (optimization == fsim::project::Optimization::o0
                    ? "cache-o0"
                    : "cache-o2");
        config.run.max_deltas = 1000;
        fsim::project::SourceSet sources;
        sources.language = fsim::project::Language::vhdl;
        sources.standard = "2019";
        sources.library = "work";
        sources.files.push_back(source);
        config.source_sets.push_back(std::move(sources));

        for (const auto engine : {
                 fsim::app::SimulationEngine::interpreter,
                 fsim::app::SimulationEngine::compiled }) {
            fsim::diagnostic::Engine diagnostics;
            auto project = fsim::app::build_project(config, diagnostics);
            if (!project) {
                for (const auto& diagnostic : diagnostics.diagnostics()) {
                    std::cerr << diagnostic.code << ": "
                              << diagnostic.message << " at "
                              << diagnostic.span.begin.line << ':'
                              << diagnostic.span.begin.column << '\n';
                }
            }
            assert(project);
            assert(std::ranges::any_of(
                project->vhdl_hir.get().types(),
                [](const auto& type) {
                    return type.name == "bit_pointer"
                        && !type.deallocate_releases_storage
                        && type.reclaim_when_unreachable;
                }));
            assert(std::ranges::count_if(
                project->design.processes().front().operations,
                [](const auto& operation) {
                    return fsim::runtime::simir::operation_get_if<
                               fsim::runtime::simir::DeleteContainer>(
                               &operation)
                        != nullptr;
                }) >= 4);
            fsim::app::Simulation simulation {
                std::move(*project), config.run.max_deltas, engine
            };
            const auto released = simulation.find_signal(
                "access_lifetime.released_null");
            const auto alias = simulation.find_signal(
                "access_lifetime.alias_value");
            const auto fresh = simulation.find_signal(
                "access_lifetime.fresh_value");
            assert(released && alias && fresh);
            const auto result = simulation.run();
            assert(
                result.status == fsim::runtime::RunStatus::completed
                && simulation.read_signal(*released).to_msb_string() == "1"
                && simulation.read_signal(*alias).to_msb_string() == "0"
                && simulation.read_signal(*fresh).to_msb_string() == "1");
        }
    }
}

void verify_vhdl_2019_reflection(
    const std::filesystem::path& directory)
{
    const auto reflection_directory = directory / "reflection-2019";
    std::filesystem::create_directories(reflection_directory);
    const auto source = reflection_directory / "reflection.vhd";
    {
        std::ofstream output { source };
        output << R"(
library std;
use std.reflection.all;

entity Reflection_2019 is end entity;
architecture rtl of reflection_2019 is
  type State_T is (Idle, Busy, Done);
  subtype Active_T is State_T range Busy to Done;
  subtype Small_Int is integer range 2 to 5;
  type Pair_T is record
    First : integer;
    Second : State_T;
  end record;
  type Values_T is array(1 to 2) of integer;
  type Integer_Pointer is access integer;
  type Distance_T is range 0 to 10000 units
    um;
    mm = 1000 um;
  end units Distance_T;
  type Integer_File is file of integer;
  type Guard_T is protected
    impure function Read return integer;
  end protected Guard_T;
  signal Class_Code : integer;
  signal Literal_Count : integer;
  signal Snapshot_Pos : integer;
  signal Left_Pos : integer;
  signal Is_Ascending : boolean;
  signal Integer_Left : integer;
  signal Record_Length : integer;
  signal Record_First : integer;
  signal Array_Dimensions : integer;
  signal Array_Second : integer;
  signal Access_Value : integer;
  signal Access_Null : boolean;
  signal Physical_Units : integer;
  signal Physical_Unit : integer;
  signal Floating_Class : integer;
  signal Protected_Class : integer;
  signal File_Class : integer;
  signal File_Mode : integer;
begin
  exercise : process
    variable State : Active_T := Busy;
    variable Pair_Value : Pair_T := (7, Busy);
    variable Values : Values_T;
    variable Pointer : Integer_Pointer;
    variable Distance : Distance_T;
    variable Real_Value : real := 1.5;
    variable Type_View : Subtype_Mirror;
    variable Enum_Type : Enumeration_Subtype_Mirror;
    variable Value_View : Value_Mirror;
    variable Enum_Value : Enumeration_Value_Mirror;
    variable Left_Value : Enumeration_Value_Mirror;
    variable Integer_Type : Integer_Subtype_Mirror;
    variable Integer_Value : Integer_Value_Mirror;
    variable Record_Value : Record_Value_Mirror;
    variable Record_Type : Record_Subtype_Mirror;
    variable Array_Value : Array_Value_Mirror;
    variable Array_Type : Array_Subtype_Mirror;
    variable Access_Value_View : Access_Value_Mirror;
    variable Physical_Value : Physical_Value_Mirror;
    variable Physical_Type : Physical_Subtype_Mirror;
    variable File_Value : File_Value_Mirror;
    file Reflection_Output : Integer_File open write_mode is "reflection-output.dat";
  begin
    Type_View := Active_T'reflect;
    Enum_Type := Type_View.to_enumeration;
    Value_View := State'reflect;
    Enum_Value := Value_View.to_enumeration;
    Left_Value := Enum_Type.left;
    State := Done;
    Class_Code <= Type_Class'pos(Type_View.get_type_class);
    -- 16.12: LENGTH, DIMENSIONS, UNITS_LENGTH and UNIT_INDEX return INDEX
    -- or a subtype of it, a type of its own: converted to INTEGER (9.3.6).
    Literal_Count <= integer(Enum_Type.length);
    Snapshot_Pos <= Enum_Value.pos;
    Left_Pos <= Left_Value.pos;
    Is_Ascending <= Enum_Type.ascending;
    assert Enum_Value.image = "busy"
      report "reflection value mirrors must retain immutable snapshots"
      severity failure;
    Value_View := Enum_Value.to_value_mirror;
    Type_View := Enum_Type.to_subtype_mirror;
    Enum_Value := Enum_Type.enumeration_literal("done");
    assert Enum_Value.pos = 2
      report "enumeration literal reflection returned the wrong ordinal"
      severity failure;
    Type_View := Small_Int'reflect;
    Integer_Type := Type_View.to_integer;
    Integer_Value := Integer_Type.left;
    Integer_Left <= Integer_Value.value;
    Value_View := Pair_Value'reflect;
    Record_Value := Value_View.to_record;
    Record_Type := Record_Value.get_subtype_mirror;
    Record_Length <= integer(Record_Type.length);
    Value_View := Record_Value.get("first");
    Integer_Value := Value_View.to_integer;
    Record_First <= Integer_Value.value;
    Values(1) := 11;
    Values(2) := 22;
    Value_View := Values'reflect;
    Array_Value := Value_View.to_array;
    Array_Type := Array_Value.get_subtype_mirror;
    Array_Dimensions <= integer(Array_Type.dimensions);
    Value_View := Array_Value.get(2);
    Integer_Value := Value_View.to_integer;
    Array_Second <= Integer_Value.value;
    Pointer := new integer;
    Pointer.all := 9;
    Value_View := Pointer'reflect;
    Access_Value_View := Value_View.to_access;
    Pointer.all := 10;
    Access_Null <= Access_Value_View.is_null;
    Value_View := Access_Value_View.get;
    Integer_Value := Value_View.to_integer;
    Access_Value <= Integer_Value.value;
    Distance := 2 mm;
    Value_View := Distance'reflect;
    Physical_Value := Value_View.to_physical;
    Physical_Type := Physical_Value.get_subtype_mirror;
    Physical_Units <= integer(Physical_Type.units_length);
    Physical_Unit <= integer(Physical_Value.unit_index);
    Value_View := Real_Value'reflect;
    Floating_Class <= Type_Class'pos(Value_View.get_value_class);
    Type_View := Guard_T'reflect;
    Protected_Class <= Type_Class'pos(Type_View.get_type_class);
    Type_View := Integer_File'reflect;
    File_Class <= Type_Class'pos(Type_View.get_type_class);
    Value_View := Reflection_Output'reflect;
    File_Value := Value_View.to_file;
    assert File_Value.get_file_logical_name = "reflection-output.dat"
      report "file reflection lost the logical name"
      severity failure;
    File_Mode <= File_Open_Kind'pos(File_Value.get_file_open_kind);
    wait;
  end process;
end architecture;
)";
        assert(output.good());
    }

    for (const auto optimization : {
             fsim::project::Optimization::o0,
             fsim::project::Optimization::o2 }) {
        fsim::project::Config config;
        config.base_directory = reflection_directory;
        config.project.name = "vhdl-2019-reflection";
        config.project.top = "vhdl:work.reflection_2019(rtl)";
        config.project.time_resolution = "1ns";
        config.build.optimization = optimization;
        config.build.cache_path = reflection_directory
            / (optimization == fsim::project::Optimization::o0
                    ? "cache-o0" : "cache-o2");
        config.run.max_deltas = 1000;
        fsim::project::SourceSet sources;
        sources.language = fsim::project::Language::vhdl;
        sources.standard = "2019";
        sources.library = "work";
        sources.files.push_back(source);
        config.source_sets.push_back(std::move(sources));

        for (const auto engine : {
                 fsim::app::SimulationEngine::interpreter,
                 fsim::app::SimulationEngine::compiled,
                 fsim::app::SimulationEngine::compiled }) {
            fsim::diagnostic::Engine diagnostics;
            auto project = fsim::app::build_project(config, diagnostics);
            if (!project) {
                for (const auto& diagnostic : diagnostics.diagnostics()) {
                    std::cerr << diagnostic.code << ": "
                              << diagnostic.message << " at "
                              << diagnostic.span.begin.line << ':'
                              << diagnostic.span.begin.column << '\n';
                }
            }
            assert(project);
            fsim::app::Simulation simulation {
                std::move(*project), config.run.max_deltas, engine
            };
            const auto class_code = simulation.find_signal(
                "reflection_2019.class_code");
            const auto count = simulation.find_signal(
                "reflection_2019.literal_count");
            const auto snapshot = simulation.find_signal(
                "reflection_2019.snapshot_pos");
            const auto left = simulation.find_signal(
                "reflection_2019.left_pos");
            const auto ascending = simulation.find_signal(
                "reflection_2019.is_ascending");
            const auto integer_left = simulation.find_signal(
                "reflection_2019.integer_left");
            const auto record_length = simulation.find_signal(
                "reflection_2019.record_length");
            const auto record_first = simulation.find_signal(
                "reflection_2019.record_first");
            const auto array_dimensions = simulation.find_signal(
                "reflection_2019.array_dimensions");
            const auto array_second = simulation.find_signal(
                "reflection_2019.array_second");
            const auto access_value = simulation.find_signal(
                "reflection_2019.access_value");
            const auto access_null = simulation.find_signal(
                "reflection_2019.access_null");
            const auto physical_units = simulation.find_signal(
                "reflection_2019.physical_units");
            const auto physical_unit = simulation.find_signal(
                "reflection_2019.physical_unit");
            const auto floating_class = simulation.find_signal(
                "reflection_2019.floating_class");
            const auto protected_class = simulation.find_signal(
                "reflection_2019.protected_class");
            const auto file_class = simulation.find_signal(
                "reflection_2019.file_class");
            const auto file_mode = simulation.find_signal(
                "reflection_2019.file_mode");
            assert(class_code && count && snapshot && left && ascending
                && integer_left && record_length && record_first
                && array_dimensions && array_second && access_value
                && access_null && physical_units && physical_unit
                && floating_class && protected_class && file_class
                && file_mode);
            const auto result = simulation.run();
            assert(result.status == fsim::runtime::RunStatus::completed);
            assert(simulation.read_signal(*class_code).low_word().aval == 0U);
            assert(simulation.read_signal(*count).low_word().aval == 2U);
            assert(simulation.read_signal(*snapshot).low_word().aval == 1U);
            assert(simulation.read_signal(*left).low_word().aval == 1U);
            assert(simulation.read_signal(*ascending).low_word().aval == 1U);
            assert(simulation.read_signal(*integer_left).low_word().aval == 2U);
            assert(simulation.read_signal(*record_length).low_word().aval == 2U);
            assert(simulation.read_signal(*record_first).low_word().aval == 7U);
            assert(simulation.read_signal(*array_dimensions).low_word().aval == 1U);
            assert(simulation.read_signal(*array_second).low_word().aval == 22U);
            assert(simulation.read_signal(*access_value).low_word().aval == 9U);
            assert(simulation.read_signal(*access_null).low_word().aval == 0U);
            assert(simulation.read_signal(*physical_units).low_word().aval == 2U);
            assert(simulation.read_signal(*physical_unit).low_word().aval == 1U);
            assert(simulation.read_signal(*floating_class).low_word().aval == 2U);
            assert(simulation.read_signal(*protected_class).low_word().aval == 8U);
            assert(simulation.read_signal(*file_class).low_word().aval == 7U);
            assert(simulation.read_signal(*file_mode).low_word().aval == 1U);
        }
    }
}

void verify_protected_revision_execution(
    const std::filesystem::path& directory)
{
    for (const std::string_view standard : { "2000", "2002" }) {
        const auto revision_directory = directory / ("protected-" + std::string { standard });
        std::filesystem::create_directories(revision_directory);
        const auto source = revision_directory / "advanced_types.vhd";
        write_source(source, 4);
        auto config = make_config(
            revision_directory, source, fsim::project::Optimization::o0);
        config.source_sets.front().standard = standard;
        const auto reference = run_once(
            config, fsim::app::SimulationEngine::interpreter);
        const auto compiled = run_once(
            config, fsim::app::SimulationEngine::compiled);
        verify_capture(reference, 4);
        verify_capture(compiled, 4);
        assert(
            reference.values == compiled.values
            && reference.protected_value == compiled.protected_value
            && reference.protected_wide == compiled.protected_wide
            && reference.result.time == compiled.result.time
            && reference.result.delta == compiled.result.delta);
    }
}

} // namespace

int main()
{
    const auto serial = std::chrono::steady_clock::now().time_since_epoch().count();
    TemporaryDirectory directory {
        std::filesystem::temp_directory_path()
        / ("fsim-vhdl-advanced-types-" + std::to_string(serial))
    };
    std::filesystem::create_directories(directory.path);
    const auto source = directory.path / "advanced_types.vhd";

    for (const auto optimization : {
             fsim::project::Optimization::o0,
             fsim::project::Optimization::o2 }) {
        write_source(source, 4);
        const auto config = make_config(
            directory.path, source, optimization);
        const auto reference = run_once(
            config, fsim::app::SimulationEngine::interpreter);
        const auto cold = run_once(
            config, fsim::app::SimulationEngine::compiled);
        const auto warm = run_once(
            config, fsim::app::SimulationEngine::compiled);
        verify_capture(reference, 4);
        verify_capture(cold, 4);
        verify_capture(warm, 4);
        assert(cold.design_key == reference.design_key
            && warm.design_key == reference.design_key);
        assert(reference.result.time == cold.result.time);
        assert(reference.result.delta == cold.result.delta);
        assert(reference.values == cold.values && cold.values == warm.values);
        assert(reference.protected_value == cold.protected_value);
        assert(reference.vcd == cold.vcd && cold.vcd == warm.vcd);
        assert(reference.specialization_keys == cold.specialization_keys);
#if defined(FSIM_HAS_LLVM)
        assert(cold.cache.hits == 0);
        assert(warm.cache.misses == 0);
#endif

        write_source(source, 5);
        const auto edited = run_once(
            config, fsim::app::SimulationEngine::compiled);
        verify_capture(edited, 5);
        assert(edited.design_key != cold.design_key);
        assert(edited.specialization_keys != cold.specialization_keys);
#if defined(FSIM_HAS_LLVM)
        assert(edited.cache.hits == 0);
#endif
    }
    verify_vhdl_2019_access_lifetime(directory.path);
    verify_vhdl_2019_reflection(directory.path);
    verify_protected_revision_execution(directory.path);
    verify_vhdl_1993_shared_execution(directory.path);
    verify_vhdl_2008_shared_ram_compatibility(directory.path);
    verify_vhdl_1987_declaration_execution(directory.path);
    std::cout << "VHDL advanced type application tests passed\n";
    return 0;
}
