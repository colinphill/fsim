-- fsim: top=be_r5_vhdl_numeric_metavalue_relations(a) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2019 16.8.5, NUMERIC_STD body C.23-C.48: the relations compare
-- TO_01 (L, 'X') and TO_01 (R, 'X'). 'L' and 'H' are '0' and '1' without a
-- warning; any other metavalue warns and "=" and the orderings return FALSE,
-- "/=" TRUE (gate BE R5 found issue F-BE-R5-EQX: "=" returned TRUE for equal
-- metavalue elements). Vivado xsim 2025.2.1 agrees except "/=", which it
-- returns FALSE without the body's warning; the body wins.
library ieee;
use ieee.std_logic_1164.all;
use ieee.numeric_std.all;
entity be_r5_vhdl_numeric_metavalue_relations is end entity;
architecture a of be_r5_vhdl_numeric_metavalue_relations is
begin
  process
    variable u : unsigned(7 downto 0) := "XXXXXXXX";
    variable v : unsigned(7 downto 0) := "XXXXXXXX";
    variable h : unsigned(7 downto 0) := "0000000H";
    variable one : unsigned(7 downto 0) := "00000001";
    variable two : unsigned(7 downto 0) := "00000010";
    variable z : unsigned(3 downto 0) := "00Z0";
    variable k : unsigned(3 downto 0) := "0000";
    variable l : signed(3 downto 0) := "L0H1";
    variable p : signed(5 downto 0) := "000011";
    variable s : signed(3 downto 0) := "X01X";
  begin
    assert not (u = v) report "= metavalue" severity failure;
    assert not (u = "XXXXXXXX") report "= metavalue literal" severity failure;
    assert u /= v report "/= metavalue" severity failure;
    assert not (s = s) report "signed = metavalue" severity failure;
    assert not (z = k) and z /= k and not (z < k) report "Z" severity failure;
    assert h = one and not (h /= one) report "H is 1" severity failure;
    assert h < two and not (h >= two) report "H ordering" severity failure;
    assert l = p report "signed L H" severity failure;
    report "PASS";
    wait;
  end process;
end architecture;
