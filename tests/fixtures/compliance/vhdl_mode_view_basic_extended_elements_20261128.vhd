-- fsim: top=vhdl_mode_view_basic_extended_elements_20261128(sim) std=2019
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2019 6.5.2, 15.4.3: a mode view element names the record
-- element whose identifier it writes; f and \F\ are two elements, so the
-- view below gives f mode out and \F\ mode in (its converse the reverse).
-- The leaf drives f from \F\; the top drives \F\ and reads f back. Vivado
-- xsim 2025.2.1 passes every check.
package vhdl_mode_view_basic_extended_elements_pkg is
  type bus_t is record
    f : integer;
    \F\ : integer;
  end record;
  view leaf_v of bus_t is
    f : out;
    \F\ : in;
  end view;
end package;

use work.vhdl_mode_view_basic_extended_elements_pkg.all;
entity vhdl_mode_view_basic_extended_elements_leaf is
  port (p : view leaf_v);
end entity;
architecture rtl of vhdl_mode_view_basic_extended_elements_leaf is
begin
  p.f <= p.\F\ + 100;
end architecture;

use work.vhdl_mode_view_basic_extended_elements_pkg.all;
entity vhdl_mode_view_basic_extended_elements_20261128 is
end entity;
architecture sim of vhdl_mode_view_basic_extended_elements_20261128 is
  signal s : bus_t;
begin
  u : entity work.vhdl_mode_view_basic_extended_elements_leaf port map (p => s);
  s.\F\ <= 5;
  process
  begin
    wait for 1 ns;
    assert s.\F\ = 5 report "FAIL: s.\F\" severity failure;
    assert s.f = 105 report "FAIL: s.f" severity failure;
    report "s.f=" & integer'image(s.f) & " s.F=" & integer'image(s.\F\);
    report "PASS";
    wait;
  end process;
end architecture;
