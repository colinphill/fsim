-- fsim: top=vhdl_output_subelement_groups_nested_20261128(sim) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2019 6.5.7.1: an output formal of a record type may be
-- associated element by element, and an element that is itself a record
-- subelement by subelement (bo.n.x => yx, bo.n.y => yy). Each actual
-- receives its part of the formal's driving value; the element each
-- choice names is the one analysis stored for the association. The
-- associations are written out of declaration order (bo.v before bo.a,
-- bo.n.y before bo.n.x). A buffer formal grouped the same way reads back
-- its own value. Vivado xsim 2025.2.1 passes every check.
library ieee;
use ieee.std_logic_1164.all;
package vhdl_output_subelement_groups_nested_pkg is
  type inner_t is record
    x : integer;
    y : std_logic;
  end record;
  type rec_t is record
    a : integer;
    v : std_logic_vector(0 to 3);
    n : inner_t;
  end record;
end package;

library ieee;
use ieee.std_logic_1164.all;
use work.vhdl_output_subelement_groups_nested_pkg.all;
entity vhdl_output_subelement_groups_nested_leaf is
  port (bi : in integer; bo : out rec_t; bb_port : buffer inner_t; bb : out integer);
end entity;
architecture a of vhdl_output_subelement_groups_nested_leaf is
begin
  bo.a <= bi * 3;
  bo.v <= "1011";
  bo.n.x <= bi + 100;
  bo.n.y <= '1';
  bb_port.x <= 41;
  bb_port.y <= '0';
  bb <= bb_port.x + 1;
end architecture;

library ieee;
use ieee.std_logic_1164.all;
use work.vhdl_output_subelement_groups_nested_pkg.all;
entity vhdl_output_subelement_groups_nested_20261128 is
end entity;
architecture sim of vhdl_output_subelement_groups_nested_20261128 is
  signal xa : integer := 5;
  signal ya, yx, ba, bb : integer := 0;
  signal yv : std_logic_vector(0 to 3) := "0000";
  signal yy : std_logic := '0';
  signal byy : std_logic := 'U';
begin
  u : entity work.vhdl_output_subelement_groups_nested_leaf
    port map (bi => xa, bo.v => yv, bo.a => ya, bo.n.y => yy, bo.n.x => yx,
              bb_port.x => ba, bb_port.y => byy, bb => bb);
  process
  begin
    wait for 1 ns;
    assert ya = 15 report "FAIL: bo.a" severity failure;
    assert yv = "1011" report "FAIL: bo.v" severity failure;
    assert yx = 105 report "FAIL: bo.n.x" severity failure;
    assert yy = '1' report "FAIL: bo.n.y" severity failure;
    assert ba = 41 and byy = '0' report "FAIL: bb_port parts" severity failure;
    assert bb = 42 report "FAIL: buffer read" severity failure;
    report "ya=" & integer'image(ya) & " yv=" & to_string(yv) & " yx="
      & integer'image(yx) & " yy=" & std_logic'image(yy) & " ba="
      & integer'image(ba) & " bb=" & integer'image(bb);
    report "PASS";
    wait;
  end process;
end architecture;
