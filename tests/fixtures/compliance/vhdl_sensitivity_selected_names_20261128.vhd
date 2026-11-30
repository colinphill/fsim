-- fsim: top=vhdl_sensitivity_selected_names_20261128(sim) std=2019
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2019 11.3, 10.2: a process sensitivity list is the sensitivity
-- clause of the equivalent wait statement at the end of the process; a
-- selected name in it denotes the record element (or the element of a
-- mode-view port, 6.5.2) it names, so the process resumes when that
-- element changes and not when another element of the same record does.
-- f and \F\ are two elements (15.4.3). Vivado xsim 2025.2.1 passes every
-- check.
library ieee;
use ieee.std_logic_1164.all;

package vhdl_sensitivity_selected_names_pkg is
  type bus_t is record
    f : integer;
    \F\ : std_logic_vector(0 to 3);
    g : integer;
  end record;
  view leaf_v of bus_t is
    f : out;
    \F\ : in;
    g : in;
  end view;
end package;

library ieee;
use ieee.std_logic_1164.all;
use work.vhdl_sensitivity_selected_names_pkg.all;
entity vhdl_sensitivity_selected_names_leaf is
  port (p : view leaf_v);
end entity;
architecture rtl of vhdl_sensitivity_selected_names_leaf is
begin
  -- Resumes on p.\F\ only: p.g changes do not count.
  process (p.\F\)
    variable wakes : integer := 0;
  begin
    wakes := wakes + 1;
    p.f <= wakes;
  end process;
end architecture;

library ieee;
use ieee.std_logic_1164.all;
use work.vhdl_sensitivity_selected_names_pkg.all;
entity vhdl_sensitivity_selected_names_20261128 is
end entity;
architecture sim of vhdl_sensitivity_selected_names_20261128 is
  signal s : bus_t := (f => 0, \F\ => "0000", g => 0);
  signal r : bus_t := (f => 0, \F\ => "0000", g => 0);
  signal count_f, count_upper : integer := 0;
begin
  u : entity work.vhdl_sensitivity_selected_names_leaf port map (p => s);
  -- Resumes on r.f only.
  process (r.f)
  begin
    count_f <= count_f + 1;
  end process;
  -- Resumes on r.\F\ only.
  process (r.\F\)
  begin
    count_upper <= count_upper + 1;
  end process;
  process
  begin
    wait for 1 ns;
    s.g <= 5;
    r.g <= 5;
    wait for 1 ns;
    s.g <= 6;
    r.\F\ <= "1010";
    wait for 1 ns;
    s.\F\ <= "1100";
    r.f <= 3;
    wait for 1 ns;
    s.\F\ <= "0011";
    wait for 1 ns;
    -- Initialization runs each process once (14.7.5.2), then one resume
    -- per change of the element named.
    assert s.f = 3 report "FAIL: leaf wakes " & integer'image(s.f) severity failure;
    assert count_f = 2 report "FAIL: r.f wakes " & integer'image(count_f) severity failure;
    assert count_upper = 2 report "FAIL: r.\F\ wakes " & integer'image(count_upper) severity failure;
    report "s.f=" & integer'image(s.f) & " count_f=" & integer'image(count_f)
      & " count_upper=" & integer'image(count_upper);
    report "PASS";
    wait;
  end process;
end architecture;
