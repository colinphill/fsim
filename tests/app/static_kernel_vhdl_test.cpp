// SPDX-License-Identifier: Apache-2.0
//
// Engine v4 static kernel, VHDL delta mode: a VHDL design driven by a
// SystemVerilog testbench must produce the same transcript in the kernel as
// in the reference scheduler, and hidden kernel-owned VHDL signals must read
// back their exact values mid-run and at the end. The design covers package
// functions with loops (calls, automatic frames, integer checks), expression
// port actuals (port adapter processes), registers clocked through a
// one-delta-delayed clock (one samples a same-delta update, one samples
// through an adapter), a derived clock, a shared-variable RAM, process
// variables with initializers, weak Logic9 values, resolved vectors with
// disjoint concurrent drivers, dynamic slice assignments, an X injection, and
// a one-delta glitch that the testbench counts and feeds back into the design
// (each kernel round must be its own host delta), a pure chain that a
// clk register alone reads (collapsed into the delta of its source), and
// registers wider than 64 bits (chunked in the kernel's register file) that
// start 'U' and are read and written by dynamic slices, concatenations and
// wide constants (two instances whose wide constants differ only by a
// generic must not share native code).
#include "fsim/app/application.hpp"
#include "fsim/app/built_project.hpp"
#include "fsim/compiler/static_kernel_codegen.hpp"

#include <algorithm>
#include <chrono>
#include <cstdlib>
#include <filesystem>
#include <cstdint>
#include <fstream>
#include <iterator>
#include <iostream>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace {

// Sets, or with a null value unsets, a variable of this process.
void set_environment(const char* const name, const char* const value)
{
#if defined(_WIN32)
    (void)::_putenv_s(name, value == nullptr ? "" : value);
#else
    (void)(value == nullptr ? ::unsetenv(name) : ::setenv(name, value, 1));
#endif
}

using fsim::app::BuiltProject;
using fsim::app::Simulation;
using fsim::app::SimulationEngine;
using fsim::app::SystemVerilogVpiRuntimeUpdates;

void require(const bool condition, const std::string_view message)
{
    if (!condition) {
        std::cerr << "static kernel VHDL test failure: " << message << '\n';
        std::exit(1);
    }
}

constexpr std::string_view vhdl_source = R"(
library ieee;
use ieee.std_logic_1164.all;
use ieee.numeric_std.all;

package vk_pkg is
  function gf_mul(a : std_logic_vector; b : std_logic_vector; M : integer;
                  POLY : integer) return std_logic_vector;
  function popcount(v : std_logic_vector; W : integer) return integer;
end package vk_pkg;

package body vk_pkg is
  function gf_mul(a : std_logic_vector; b : std_logic_vector; M : integer;
                  POLY : integer) return std_logic_vector is
    variable au : std_logic_vector(M - 1 downto 0) := a;
    variable bu : std_logic_vector(M - 1 downto 0) := b;
    variable unred : std_logic_vector(2 * M - 2 downto 0) := (others => '0');
    variable red : std_logic_vector(2 * M - 2 downto 0);
    variable t : std_logic;
    variable prim_low : std_logic_vector(M - 1 downto 0) :=
      std_logic_vector(to_unsigned(POLY mod (2 ** M), M));
    variable prim_sh : std_logic_vector(2 * M - 2 downto 0);
    variable hi, sh : integer;
  begin
    for k in 0 to 2 * M - 2 loop
      t := '0';
      for ii in 0 to M - 1 loop
        if ii <= k and (k - ii) < M then
          t := t xor (au(ii) and bu(k - ii));
        end if;
      end loop;
      unred(k) := t;
    end loop;
    red := unred;
    for i in 0 to M - 2 loop
      hi := 2 * M - 2 - i;
      sh := hi - M;
      prim_sh := (others => '0');
      for j in 0 to M - 1 loop
        prim_sh(j + sh) := prim_low(j);
      end loop;
      if red(hi) = '1' then
        red := red xor prim_sh;
      end if;
    end loop;
    return red(M - 1 downto 0);
  end function;

  function popcount(v : std_logic_vector; W : integer) return integer is
    variable vv : std_logic_vector(W - 1 downto 0) := v;
    variable n : integer := 0;
  begin
    for i in 0 to W - 1 loop
      if vv(i) = '1' then
        n := n + 1;
      end if;
    end loop;
    return n;
  end function;
end package body vk_pkg;

library ieee;
use ieee.std_logic_1164.all;
use work.vk_pkg.all;

entity vk_mult is
  port (a : in std_logic_vector(3 downto 0);
        b : in std_logic_vector(3 downto 0);
        p : out std_logic_vector(3 downto 0));
end entity vk_mult;

architecture rtl of vk_mult is
begin
  p <= gf_mul(a, b, 4, 19);
end architecture rtl;

library ieee;
use ieee.std_logic_1164.all;
use ieee.numeric_std.all;

entity vk_wconst is
  generic (SEED : std_logic_vector(7 downto 0));
  port (clk : in std_logic;
        d : in std_logic_vector(3 downto 0);
        q : out std_logic_vector(7 downto 0));
end entity vk_wconst;

architecture rtl of vk_wconst is
begin
  process(clk)
    variable w : std_logic_vector(135 downto 0);
    variable k : integer;
  begin
    if rising_edge(clk) then
      w := SEED & x"0123456789abcdef0f1e2d3c4b5a6978";
      k := to_integer(unsigned(d)) + 1;
      q <= w(k * 8 + 7 downto k * 8);
    end if;
  end process;
end architecture rtl;

library ieee;
use ieee.std_logic_1164.all;

entity vk_sub is
  port (clk : in std_logic;
        d : in std_logic_vector(3 downto 0);
        q : out std_logic_vector(3 downto 0));
end entity vk_sub;

architecture rtl of vk_sub is
begin
  process(clk)
  begin
    if rising_edge(clk) then
      q <= d;
    end if;
  end process;
end architecture rtl;

library ieee;
use ieee.std_logic_1164.all;
use ieee.numeric_std.all;

entity vk_ram is
  port (clk : in std_logic;
        we : in std_logic;
        addr : in std_logic_vector(3 downto 0);
        wd : in std_logic_vector(7 downto 0);
        rd : out std_logic_vector(7 downto 0));
end entity vk_ram;

architecture rtl of vk_ram is
  type mem_t is array (0 to 15) of std_logic_vector(7 downto 0);
  shared variable mem : mem_t;
begin
  process(clk)
  begin
    if rising_edge(clk) then
      rd <= mem(to_integer(unsigned(addr)));
      if we = '1' then
        mem(to_integer(unsigned(addr))) := wd;
      end if;
    end if;
  end process;
end architecture rtl;

library ieee;
use ieee.std_logic_1164.all;
use ieee.numeric_std.all;
use work.vk_pkg.all;

entity vk_dut is
  port (clk : in std_logic;
        rst_n : in std_logic;
        a : in std_logic_vector(3 downto 0);
        b : in std_logic_vector(3 downto 0);
        we : in std_logic;
        addr : in std_logic_vector(3 downto 0);
        prod : out std_logic_vector(3 downto 0);
        acc : out std_logic_vector(7 downto 0);
        rd : out std_logic_vector(7 downto 0);
        slow : out std_logic_vector(3 downto 0);
        mix : out std_logic_vector(7 downto 0);
        flags : out std_logic_vector(3 downto 0);
        cnt : out std_logic_vector(3 downto 0);
        late : out std_logic_vector(3 downto 0);
        late2 : out std_logic_vector(3 downto 0);
        pulse : out std_logic;
        fb : in std_logic;
        fbc : out std_logic_vector(3 downto 0);
        ch : out std_logic_vector(3 downto 0);
        wx : out std_logic_vector(7 downto 0);
        wk : out std_logic_vector(15 downto 0));
end entity vk_dut;

architecture rtl of vk_dut is
  type lane_t is array (0 to 3) of std_logic_vector(3 downto 0);
  signal s : lane_t;
  signal s_mult : lane_t;
  signal acc_r : std_logic_vector(7 downto 0);
  signal prod_i : std_logic_vector(3 downto 0);
  signal pc : std_logic_vector(3 downto 0);
  signal div : std_logic := '0';
  signal slow_r : unsigned(3 downto 0) := (others => '0');
  signal clk_d : std_logic;
  signal late_i : std_logic_vector(3 downto 0);
  signal weak : std_logic;
  signal nib : std_logic_vector(3 downto 0);
  signal g1, g2 : std_logic := '0';
  signal fb_r : unsigned(3 downto 0) := (others => '0');
  signal ch_r : std_logic_vector(3 downto 0) := "0001";
  signal ch1, ch2 : std_logic_vector(3 downto 0);
  signal wide_r : std_logic_vector(135 downto 0);
  signal wide_c : std_logic_vector(131 downto 0);
begin
  wc0 : entity work.vk_wconst generic map (SEED => x"5a")
    port map (clk => clk, d => a, q => wk(7 downto 0));
  wc1 : entity work.vk_wconst generic map (SEED => x"c3")
    port map (clk => clk, d => a, q => wk(15 downto 8));
  -- Wide registers: wide_r starts 'U' and fills a byte per edge.
  process(clk)
    variable w : std_logic_vector(135 downto 0);
    variable k : integer;
  begin
    if rising_edge(clk) then
      w := wide_r;
      k := to_integer(unsigned(a));
      w(k * 8 + 7 downto k * 8) := acc_r;
      if a = "1111" then
        w(135 downto 128) := b & a;
      end if;
      wide_r <= w;
      wx <= wide_r(k * 8 + 7 downto k * 8) xor wide_r(135 downto 128);
      if rst_n = '0' then
        wide_c <= (others => '1');
      else
        wide_c <= prod_i & acc_r & s(0) & s(1) & s(2) & s(3) & acc_r & acc_r
          & acc_r & acc_r & acc_r & acc_r & acc_r & acc_r & acc_r & acc_r
          & acc_r & acc_r & acc_r;
      end if;
    end if;
  end process;

  -- A pure chain that only a clk register reads: it settles in the delta
  -- of its source's update.
  ch1 <= ch_r xor "0101";
  ch2 <= (ch1(2 downto 0) & ch1(3)) or "1000" when ch1(0) = '1'
    else ch1(2 downto 0) & ch1(3);
  process(clk)
  begin
    if rising_edge(clk) then
      ch_r <= ch2;
    end if;
  end process;
  ch <= ch_r;
  m : entity work.vk_mult port map (a => a, b => b, p => prod_i);

  -- A change of a(0) makes pulse rise and fall in consecutive deltas.
  g1 <= a(0);
  g2 <= g1;
  pulse <= g1 xor g2;
  process(fb)
  begin
    if rising_edge(fb) then
      fb_r <= fb_r + 1;
    end if;
  end process;
  fbc <= std_logic_vector(fb_r);
  mc : entity work.vk_mult
    port map (a => acc_r(3 downto 0), b => "0110", p => pc);
  g_lane : for i in 0 to 3 generate
    u : entity work.vk_mult
      port map (a => s(i), b => std_logic_vector(to_unsigned(i + 2, 4)),
                p => s_mult(i));
  end generate;
  ram : entity work.vk_ram
    port map (clk => clk, we => we, addr => addr, wd => acc_r, rd => rd);

  -- One delta behind clk: vk_sub samples acc_r after this edge's update.
  clk_d <= clk;
  sub : entity work.vk_sub
    port map (clk => clk_d, d => acc_r(7 downto 4), q => late_i);
  -- A plain actual adds no delta: this register sees nib's new value.
  sub2 : entity work.vk_sub port map (clk => clk_d, d => nib, q => late2);

  process(clk)
  begin
    if rising_edge(clk) then
      if rst_n = '0' then
        acc_r <= (others => '0');
        for i in 0 to 3 loop
          s(i) <= (others => '0');
        end loop;
        div <= '0';
      else
        acc_r <= std_logic_vector(unsigned(acc_r) + resize(unsigned(prod_i), 8))
          xor (pc & "0000");
        for i in 0 to 3 loop
          if i = to_integer(unsigned(a(1 downto 0))) then
            s(i) <= s_mult(i) xor b;
          end if;
        end loop;
        div <= not div;
        nib <= s_mult(0) xor a;
      end if;
    end if;
  end process;

  process(div)
  begin
    if rising_edge(div) then
      slow_r <= slow_r + unsigned(acc_r(3 downto 0));
    end if;
  end process;

  process(acc_r, s)
    variable v : unsigned(7 downto 0) := (others => '0');
    variable n : integer;
  begin
    v := unsigned(acc_r);
    for i in 0 to 3 loop
      -- 9.3.6: the operand is typed alone; s(i) & s(3 - i) also fits
      -- lane_t's element & element.
      v := v xor unsigned(std_logic_vector'(s(i) & s(3 - i)));
    end loop;
    n := popcount(std_logic_vector(v), 8);
    mix <= std_logic_vector(v);
    cnt <= std_logic_vector(to_unsigned(n, 4));
  end process;

  weak <= 'H' when acc_r(0) = '1' else 'L';
  flags(0) <= '1' when weak = '1' else '0';
  flags(1) <= to_x01(weak);
  flags(2) <= late_i(0) xor late_i(3);
  flags(3) <= '1' when popcount(acc_r, 8) > 3 else '0';

  assert rst_n /= '1' or unsigned(acc_r) /= 255
    report "accumulator saturated" severity note;

  prod <= prod_i;
  acc <= acc_r;
  slow <= std_logic_vector(slow_r);
  late <= late_i;
end architecture rtl;
)";

constexpr std::string_view sv_source = R"(
module vk_top;
  reg clk = 0;
  always #5 clk = ~clk;
  reg rst_n, we;
  reg [3:0] a, b, addr;
  wire [3:0] prod, slow, flags, cnt, late, late2, fbc, ch;
  wire pulse;
  integer pulses = 0;
  always @(pulse) pulses = pulses + 1;
  wire [7:0] acc, rd, mix, wx;
  wire [15:0] wk;
  vk_dut dut(.clk(clk), .rst_n(rst_n), .a(a), .b(b), .we(we), .addr(addr),
             .prod(prod), .acc(acc), .rd(rd), .slow(slow), .mix(mix),
             .flags(flags), .cnt(cnt), .late(late), .late2(late2),
             .pulse(pulse), .fb(pulse), .fbc(fbc), .ch(ch), .wx(wx), .wk(wk));
  integer cyc;
  initial begin
    rst_n = 0; we = 0; a = 0; b = 0; addr = 0;
    repeat (3) @(negedge clk);
    rst_n = 1;
    for (cyc = 0; cyc < 120; cyc = cyc + 1) begin
      @(negedge clk);
      a = cyc[3:0] ^ cyc[7:4];
      b = (cyc * 7) & 15;
      we = cyc[0];
      addr = (cyc * 5) & 15;
      if (cyc == 90) b = 4'bx01x;
      if (cyc == 100) begin
        rst_n = 0;
        @(negedge clk);
        rst_n = 1;
      end
    end
    $finish;
  end
  always @(posedge clk)
    $display("%0t p=%b acc=%h rd=%h slow=%h mix=%h flags=%b cnt=%h late=%h/%h pulses=%0d fb=%h ch=%h wx=%b wk=%h",
             $time, prod, acc, rd, slow, mix, flags, cnt, late, late2, pulses, fbc, ch, wx,
             wk);
endmodule
)";

[[nodiscard]] BuiltProject build(const std::filesystem::path& root)
{
    std::filesystem::create_directories(root);
    const auto vhdl_path = root / "static_kernel_vhdl.vhd";
    const auto sv_path = root / "static_kernel_vhdl_tb.sv";
    {
        std::ofstream file(vhdl_path);
        file << vhdl_source;
        require(static_cast<bool>(file), "the VHDL source must be written");
    }
    {
        std::ofstream file(sv_path);
        file << sv_source;
        require(static_cast<bool>(file), "the testbench must be written");
    }
    fsim::project::Config config;
    config.project.name = "static-kernel-vhdl";
    config.project.top = "sv:work.vk_top";
    config.base_directory = root;
    config.build.optimization = fsim::project::Optimization::o2;
    config.build.cache_path = root / "cache";
    config.run.max_deltas = 100'000U;
    config.run.trace_enabled = false;
    fsim::project::SourceSet vhdl;
    vhdl.language = fsim::project::Language::vhdl;
    vhdl.standard = "2008";
    vhdl.vhdl_compatibility = "legacy-unprotected-shared-variable";
    vhdl.library = "work";
    vhdl.files.push_back(vhdl_path);
    config.source_sets.push_back(std::move(vhdl));
    fsim::project::SourceSet sv;
    sv.language = fsim::project::Language::system_verilog;
    sv.standard = "2017";
    sv.library = "work";
    sv.files.push_back(sv_path);
    config.source_sets.push_back(std::move(sv));
    fsim::diagnostic::Engine diagnostics;
    auto project = fsim::app::build_project(config, diagnostics);
    if (!project) {
        for (const auto& item : diagnostics.diagnostics()) {
            std::cerr << item.code << ": " << item.message << '\n';
        }
    }
    require(project.has_value(), "the fixture must elaborate");
    return std::move(*project);
}

struct RunCapture {
    std::vector<std::string> lines;
    std::vector<std::string> mid_internal;
    std::vector<std::string> final_internal;
    /// The codes of the simulation's set-up warnings.
    std::vector<std::string> setup_codes;
    /// Native cache loads that failed, at set-up and after the run.
    std::uint64_t setup_load_failures { };
    std::uint64_t load_failures { };
};

/// Appends a byte to every entry of a cache database, which each entry's
/// checksum then rejects.
// Appends a byte to every entry's payload and counts it in the entry's
// size (ObjectCache: <directory>/<key>, a 32-byte header
// whose bytes 8-15 hold the payload size), so each fails its checksum.
void corrupt_every_entry(const std::filesystem::path& cache)
{
    std::size_t corrupted { };
    for (const auto& file : std::filesystem::recursive_directory_iterator { cache }) {
        if (!file.is_regular_file() || file.path().filename().string().size() != 64U) {
            continue;
        }
        std::string bytes;
        {
            std::ifstream stream { file.path(), std::ios::binary };
            bytes.assign(std::istreambuf_iterator<char> { stream }, { });
        }
        require(bytes.size() >= 32U, "a static-kernel cache entry must have its header");
        bytes += 'x';
        std::uint64_t size { };
        for (std::size_t index = 0U; index < 8U; ++index) {
            size |= std::uint64_t { static_cast<unsigned char>(bytes[8U + index]) }
                << (index * 8U);
        }
        ++size;
        for (std::size_t index = 0U; index < 8U; ++index) {
            bytes[8U + index] = static_cast<char>((size >> (index * 8U)) & 0xffU);
        }
        std::ofstream stream { file.path(), std::ios::binary | std::ios::trunc };
        stream.write(bytes.data(), static_cast<std::streamsize>(bytes.size()));
        require(static_cast<bool>(stream), "a static-kernel cache entry must be rewritten");
        ++corrupted;
    }
    require(corrupted > 0U, "the static-kernel cache must hold entries");
}

const std::vector<std::string> internal_paths {
    "vk_top.dut.s",
    "vk_top.dut.s_mult",
    "vk_top.dut.pc",
    "vk_top.dut.div",
    "vk_top.dut.clk_d",
    "vk_top.dut.weak",
    "vk_top.dut.slow_r",
    "vk_top.dut.ch2",
    "vk_top.dut.wide_r",
    "vk_top.dut.wide_c",
};

/// With a cache, the kernel's code is built ahead of time into it
/// (`ahead_of_time`, as elaborate --aot does) or loaded from it.
[[nodiscard]] RunCapture run(const std::filesystem::path& root,
    const SimulationEngine engine, const bool kernel,
    const std::filesystem::path& cache = { }, const bool ahead_of_time = false)
{
    auto project = build(root);
    project.cache_path = cache;
    if (kernel) {
        const auto plan = project.design.plan_static_kernel();
        if (plan.disabled) {
            std::cerr << "kernel disabled: " << plan.disabled_reason << '\n';
        }
        require(!plan.disabled, "the fixture must be eligible for the kernel");
        require(plan.members > 20U && plan.owned_signals > 20U,
            "the kernel must own the VHDL design");
        require(plan.collapse_members >= 2U,
            "the chain read only by a clk register must collapse");
    }
    project.cone_fusion = kernel;
    set_environment("FSIM_STATIC_KERNEL", kernel ? "1" : "0");
    std::optional<fsim::compiler::StaticKernelAheadOfTimeScope> aot;
    if (ahead_of_time) {
        aot.emplace();
    }
    Simulation simulation(std::move(project), 100'000U, engine,
        SystemVerilogVpiRuntimeUpdates::omitted);
    aot.reset();
    RunCapture capture;
    for (const auto& warning : simulation.setup_diagnostics()) {
        capture.setup_codes.push_back(warning.code);
    }
    capture.setup_load_failures
        = simulation.native_cache_statistics(false).load_failures;
    std::string pending;
    simulation.set_output_hook(
        [&](fsim::runtime::simir::ProcessId, std::string_view text,
            const bool newline, fsim::runtime::SimulationTick,
            std::uint64_t) {
            pending += text;
            if (newline) {
                capture.lines.push_back(pending);
                pending.clear();
            }
        });
    const auto sample = [&](std::vector<std::string>& into) {
        for (const auto& path : internal_paths) {
            const auto signal = simulation.find_signal(path);
            if (!signal) {
                std::cerr << "missing internal signal " << path << '\n';
            }
            require(signal.has_value(), "internal signal must remain addressable");
            into.push_back(
                simulation.read_signal_snapshot(*signal).to_msb_string());
        }
    };
    for (fsim::runtime::SimulationTick until = 1U;
         capture.lines.size() < 70U; until *= 2U) {
        (void)simulation.run(until);
        require(!simulation.finished(),
            "the mid-run observation point must precede $finish");
    }
    sample(capture.mid_internal);
    (void)simulation.run();
    sample(capture.final_internal);
    capture.load_failures
        = simulation.native_cache_statistics(false).load_failures;
    return capture;
}

} // namespace

int main()
{
    const auto root = std::filesystem::temp_directory_path()
        / ("fsim-static-kernel-vhdl-test-"
            + std::to_string(std::chrono::steady_clock::now()
                    .time_since_epoch().count()));
    std::filesystem::remove_all(root);
    std::filesystem::create_directories(root);
    for (const auto engine :
        { SimulationEngine::interpreter, SimulationEngine::compiled }) {
        const auto reference = run(root / "reference", engine, false);
        const auto kernel = run(root / "kernel", engine, true);
        require(reference.lines.size() > 120U,
            "the reference transcript must cover every cycle");
        if (kernel.lines != reference.lines) {
            for (std::size_t index = 0U; index < reference.lines.size()
                 && index < kernel.lines.size(); ++index) {
                if (kernel.lines[index] != reference.lines[index]) {
                    std::cerr << "reference: " << reference.lines[index]
                              << "\nkernel:    " << kernel.lines[index] << '\n';
                    break;
                }
            }
            std::cerr << "reference lines=" << reference.lines.size()
                      << " kernel lines=" << kernel.lines.size() << '\n';
        }
        require(kernel.lines == reference.lines,
            "kernel and reference transcripts must be identical");
        for (std::size_t index = 0U; index < internal_paths.size(); ++index) {
            if (kernel.mid_internal[index] != reference.mid_internal[index]
                || kernel.final_internal[index]
                    != reference.final_internal[index]) {
                std::cerr << internal_paths[index] << " reference mid="
                          << reference.mid_internal[index] << " final="
                          << reference.final_internal[index] << " kernel mid="
                          << kernel.mid_internal[index] << " final="
                          << kernel.final_internal[index] << '\n';
            }
        }
        require(kernel.mid_internal == reference.mid_internal,
            "hidden signals must materialize their exact values mid-run");
        require(kernel.final_internal == reference.final_internal,
            "hidden signals must materialize their exact values at the end");
        if (engine == SimulationEngine::compiled) {
            // Code built ahead of time, then loaded instead of compiled.
            const auto cache = root / "cache";
            const auto built = run(root / "aot", engine, true, cache, true);
            require(std::filesystem::exists(cache / "static-kernel.objects")
                    && !std::filesystem::is_empty(cache / "static-kernel.objects"),
                "an ahead-of-time build must store the kernel's code");
            const auto loaded = run(root / "loaded", engine, true, cache, false);
            for (const auto* capture : { &built, &loaded }) {
                require(capture->lines == reference.lines,
                    "kernel code built ahead of time must match the reference");
                require(capture->mid_internal == reference.mid_internal
                        && capture->final_internal == reference.final_internal,
                    "kernel code built ahead of time must keep hidden values");
            }
            require(loaded.setup_codes.empty(),
                "an intact static-kernel cache must load without warnings");
            require(loaded.load_failures == 0U,
                "an intact static-kernel cache must load every entry");
            // A corrupt entry is a miss that is reported and erased: the run
            // compiles the kernel afresh, and the next run is a plain miss.
            corrupt_every_entry(cache / "static-kernel.objects");
            const auto corrupt = run(root / "corrupt", engine, true, cache, false);
            require(corrupt.lines == reference.lines
                    && corrupt.final_internal == reference.final_internal,
                "a corrupt static-kernel cache must not change the run");
            if (std::ranges::find(corrupt.setup_codes, "FSIM-CACHE-0002")
                == corrupt.setup_codes.end()) {
                std::cerr << "corrupt run: setup warnings="
                          << corrupt.setup_codes.size()
                          << " setup load failures="
                          << corrupt.setup_load_failures
                          << " load failures after the run="
                          << corrupt.load_failures << '\n';
            }
            require(std::ranges::find(corrupt.setup_codes, "FSIM-CACHE-0002")
                    != corrupt.setup_codes.end(),
                "a corrupt static-kernel cache entry must be reported");
            const auto after = run(root / "after", engine, true, cache, false);
            require(after.lines == reference.lines,
                "the run after a discarded entry must match the reference");
            require(after.setup_codes.empty(),
                "a discarded entry must not be reported again");
        }
    }
    std::filesystem::remove_all(root);
    std::cout << "static kernel VHDL tests passed\n";
    return 0;
}
