-- fsim: top=bf_vhdl_alias_view_inout_elaborated_bounds(sim) std=2008
-- SPDX-License-Identifier: Apache-2.0
--
-- An alias with a subtype indication views its object with its own index
-- range: the element at index I is the object's element at the same
-- position from the left (IEEE 1076-2008 6.6.2, 8.4), also when no bound
-- of the view is known before the alias is elaborated (`w'length downto
-- vn`, `vn + 7 downto vn`) and the object is an inout formal (audit r44 F3:
-- AW(I) read and wrote W(I), AW(AW'LEFT) was outside W's range).
-- nvc 1.16 prints the PASS report; Vivado xsim 2025.2.1 stops with SIGSEGV.
library ieee;
use ieee.std_logic_1164.all;

entity bf_vhdl_alias_view_inout_elaborated_bounds is
end entity;

architecture sim of bf_vhdl_alias_view_inout_elaborated_bounds is
  procedure down(w : inout std_logic_vector; r : out std_logic_vector(1 to 4)) is
    variable vn : integer := 1;
    alias aw : std_logic_vector(w'length + vn - 1 downto vn) is w;
  begin
    r := aw(aw'left) & aw(1) & aw(2) & aw(aw'right);
    aw(1) := 'Z';
  end procedure;
  procedure down2(w : inout std_logic_vector; r : out std_logic_vector(1 to 2)) is
    variable vn : integer := 1;
    alias aw : std_logic_vector(vn + 7 downto vn) is w;
  begin
    r := aw(8) & aw(2);
    aw(8) := 'H';
  end procedure;
  procedure up(w : inout std_logic_vector; r : out std_logic_vector(1 to 2)) is
    variable vn : integer := 1;
    alias aw : std_logic_vector(vn to vn + 7) is w;
  begin
    r := aw(1) & aw(2);
    aw(2) := 'L';
  end procedure;
begin
  process
    variable w : std_logic_vector(7 downto 0) := x"A6";
    variable r4 : std_logic_vector(1 to 4);
    variable r2 : std_logic_vector(1 to 2);
  begin
    -- w = 1010_0110: aw(8) = w(7), aw(1) = w(0), aw(2) = w(1), aw'right = aw(1).
    down(w, r4);
    assert r4 = "1010" report "down read " & to_string(r4) severity failure;
    assert w = "1010011Z" report "down write " & to_string(w) severity failure;
    w := x"A6";
    down2(w, r2);
    assert r2 = "11" report "down2 read " & to_string(r2) severity failure;
    assert w = "H0100110" report "down2 write " & to_string(w) severity failure;
    w := x"A6";
    -- ascending view: aw(1) = w(7), aw(2) = w(6).
    up(w, r2);
    assert r2 = "10" report "up read " & to_string(r2) severity failure;
    assert w = "1L100110" report "up write " & to_string(w) severity failure;
    report "PASS";
    wait;
  end process;
end architecture;
