-- fsim: top=vhdl_record_element_collision_ports_20261128(sim) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2019 15.4.3, 6.5.7.1: the formal part `p.\F\` of an individual
-- association names the element \F\ of the record port p, `p.f` the
-- element f (f : integer, \F\ : a 5-element std_logic_vector). The ports
-- are associated as whole records and by subelement groups in an entity
-- instantiation, a component instantiation and a block header (11.2);
-- the binding indication of a configuration specification is
-- vhdl_record_element_collision_binding_20261128. The leaf adds 1 to f
-- and inverts \F\. One assertion per form. Vivado xsim 2025.2.1 passes
-- every check.
library ieee;
use ieee.std_logic_1164.all;

package vhdl_record_element_collision_ports_pkg is
  type rec_t is record
    f : integer;
    \F\ : std_logic_vector(0 to 4);
  end record;
end package;

library ieee;
use ieee.std_logic_1164.all;
use work.vhdl_record_element_collision_ports_pkg.all;

entity vhdl_record_element_collision_ports_leaf is
  port (i : in rec_t; o : out rec_t);
end entity;

architecture rtl of vhdl_record_element_collision_ports_leaf is
begin
  o.f <= i.f + 1;
  o.\F\ <= not i.\F\;
end architecture;

library ieee;
use ieee.std_logic_1164.all;
use work.vhdl_record_element_collision_ports_pkg.all;

entity vhdl_record_element_collision_ports_20261128 is
end entity;

architecture sim of vhdl_record_element_collision_ports_20261128 is
  component vhdl_record_element_collision_ports_leaf is
    port (i : in rec_t; o : out rec_t);
  end component;
  signal s : rec_t := (f => 10, \F\ => "11000");
  signal r1 : rec_t;
  signal a_f, b_f, c_f, d_f, x_f, y_f : integer := 0;
  signal a_ff, b_ff, c_ff, d_ff, x_ff, y_ff : std_logic_vector(0 to 4) := "00000";
begin
  a_f <= 20;
  a_ff <= "10100";
  c_f <= 30;
  c_ff <= "01110";
  x_f <= 40;
  x_ff <= "00011";
  -- whole records
  u1 : entity work.vhdl_record_element_collision_ports_leaf
    port map (i => s, o => r1);
  -- subelement groups, entity instantiation
  u2 : entity work.vhdl_record_element_collision_ports_leaf
    port map (i.\F\ => a_ff, i.f => a_f, o.f => b_f, o.\F\ => b_ff);
  -- subelement groups, component instantiation (default binding)
  u3 : vhdl_record_element_collision_ports_leaf
    port map (i.f => c_f, i.\F\ => c_ff, o.\F\ => d_ff, o.f => d_f);
  -- subelement groups, block header
  blk : block
    port (bi : in rec_t; bo : out rec_t);
    port map (bi.\F\ => x_ff, bi.f => x_f, bo.f => y_f, bo.\F\ => y_ff);
  begin
    bo.f <= bi.f * 2;
    bo.\F\ <= bi.\F\(1 to 4) & '1';
  end block;
  process
  begin
    wait for 1 ns;
    assert r1.f = 11 report "FAIL: whole record r1.f" severity failure;
    assert r1.\F\ = "00111" report "FAIL: whole record r1.\F\" severity failure;
    assert b_f = 21 report "FAIL: entity group o.f" severity failure;
    assert b_ff = "01011" report "FAIL: entity group o.\F\" severity failure;
    assert d_f = 31 report "FAIL: component group o.f" severity failure;
    assert d_ff = "10001" report "FAIL: component group o.\F\" severity failure;
    assert y_f = 80 report "FAIL: block group bo.f" severity failure;
    assert y_ff = "00111" report "FAIL: block group bo.\F\" severity failure;
    report "r1=" & integer'image(r1.f) & "/" & to_string(r1.\F\)
      & " b=" & integer'image(b_f) & "/" & to_string(b_ff)
      & " d=" & integer'image(d_f) & "/" & to_string(d_ff)
      & " y=" & integer'image(y_f) & "/" & to_string(y_ff);
    report "PASS";
    wait;
  end process;
end architecture;
