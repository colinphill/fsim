-- fsim: top=vhdl_record_element_collision_mode_view_20261128(sim) std=2019
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2019 6.5.2, 15.4.3: a mode view element names the record
-- element whose identifier it writes. f and \F\ are two elements of
-- different types and widths (f : integer, \F\ : a 5-element
-- std_logic_vector); the view gives f mode out and \F\ mode in. The
-- leaf drives f from \F\ (the count of '1' elements plus 100); a middle
-- level passes its view port on to the leaf's (6.5.6.3), and the top
-- drives \F\ and reads f back.
-- One assertion per form. Vivado xsim 2025.2.1 passes every check.
library ieee;
use ieee.std_logic_1164.all;

package vhdl_record_element_collision_mode_view_pkg is
  type bus_t is record
    f : integer;
    \F\ : std_logic_vector(0 to 4);
  end record;
  view leaf_v of bus_t is
    f : out;
    \F\ : in;
  end view;
end package;

library ieee;
use ieee.std_logic_1164.all;
use work.vhdl_record_element_collision_mode_view_pkg.all;
entity vhdl_record_element_collision_mode_view_leaf is
  port (p : view leaf_v);
end entity;
architecture rtl of vhdl_record_element_collision_mode_view_leaf is
begin
  process (p.\F\)
    variable n : integer;
  begin
    n := 0;
    for k in p.\F\'range loop
      if p.\F\(k) = '1' then
        n := n + 1;
      end if;
    end loop;
    p.f <= 100 + n;
  end process;
end architecture;

library ieee;
use ieee.std_logic_1164.all;
use work.vhdl_record_element_collision_mode_view_pkg.all;
entity vhdl_record_element_collision_mode_view_mid is
  port (q : view leaf_v);
end entity;
architecture rtl of vhdl_record_element_collision_mode_view_mid is
begin
  u : entity work.vhdl_record_element_collision_mode_view_leaf port map (p => q);
end architecture;

library ieee;
use ieee.std_logic_1164.all;
use work.vhdl_record_element_collision_mode_view_pkg.all;
entity vhdl_record_element_collision_mode_view_20261128 is
end entity;
architecture sim of vhdl_record_element_collision_mode_view_20261128 is
  signal s, t : bus_t;
begin
  u1 : entity work.vhdl_record_element_collision_mode_view_leaf port map (p => s);
  u2 : entity work.vhdl_record_element_collision_mode_view_mid port map (q => t);
  process
  begin
    s.\F\ <= "10110";
    t.\F\ <= "11111";
    wait for 1 ns;
    assert s.f = 103 report "FAIL: view leaf s.f" severity failure;
    assert s.\F\ = "10110" report "FAIL: view leaf s.\F\" severity failure;
    assert t.f = 105 report "FAIL: view through mid t.f" severity failure;
    assert t.\F\ = "11111" report "FAIL: view through mid t.\F\" severity failure;
    report "s.f=" & integer'image(s.f) & " t.f=" & integer'image(t.f);
    report "PASS";
    wait;
  end process;
end architecture;
