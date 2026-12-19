-- fsim: top=bf_vhdl_std_ulogic_generic_bound_position(sim) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- A STD_ULOGIC subtype whose left bound is a generic or a constant of value
-- '0' or '1' starts at that value (IEEE 1076-2008 6.4.2.3, 16.7): the
-- bound is its position in STD_ULOGIC (2, 3), not a BIT value (0, 1).
library ieee;
use ieee.std_logic_1164.all;

entity bf_vhdl_std_ulogic_generic_bound_position is
  generic (g0 : std_ulogic := '0'; g1 : std_logic := '1');
end entity;

architecture sim of bf_vhdl_std_ulogic_generic_bound_position is
  constant k1 : std_ulogic := '1';
  subtype st is std_ulogic range g1 to '-';
  function f return string is
    variable v0 : std_ulogic range g0 to '-';
    variable v1 : std_ulogic range k1 to '-';
  begin
    return std_ulogic'image(v0) & std_ulogic'image(v1);
  end function;
begin
  process
    procedure np(a : out std_ulogic range g0 to 'H'; b : out std_logic range g1 to 'H') is
    begin
    end procedure;
    variable v0 : std_ulogic range g0 to '-';
    variable v1 : std_logic range g1 to '-';
    variable vk : std_ulogic range k1 to '-';
    variable vs : st;
    variable pa, pb : std_ulogic := 'U';
  begin
    assert v0 = '0' and v1 = '1' and vk = '1' and vs = '1'
      report "variables: " & std_ulogic'image(v0) & std_ulogic'image(v1)
        & std_ulogic'image(vk) & std_ulogic'image(vs) severity failure;
    assert f = "'0''1'" report "function locals: " & f severity failure;
    assert st'left = '1' and st'low = '1'
      report "st'left: " & std_ulogic'image(st'left) severity failure;
    np(pa, pb);
    assert pa = '0' and pb = '1'
      report "out formals: " & std_ulogic'image(pa) & std_ulogic'image(pb) severity failure;
    report "PASS";
    wait;
  end process;
end architecture;
