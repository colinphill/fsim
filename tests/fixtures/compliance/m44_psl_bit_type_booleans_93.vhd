-- fsim: top=m44_psl_bit_type_booleans_93(test) std=1993
-- SPDX-License-Identifier: Apache-2.0
-- In the VHDL flavor of PSL a Bit type, BIT or STD_ULOGIC and its subtypes,
-- is interpretable as a Boolean in every VHDL edition (IEEE 1850-2010
-- 5.1.1, 5.1.2): its True is '1' (and 'H' for STD_ULOGIC), its False every
-- other value (1850 clause 3). Before VHDL-2008 there is no condition
-- operator; the leaf is still a Boolean. The rising edges of clk are at 5,
-- 15, 25 and 35 ns: x is '1' at the first, 'H' at the second, '0' at the
-- third; y follows x one edge later; z (BIT) is '1' throughout.
library ieee;
use ieee.std_logic_1164.all;

entity m44_psl_bit_type_booleans_93 is
end entity;

architecture test of m44_psl_bit_type_booleans_93 is
  signal clk : std_logic := '0';
  signal x, y : std_logic := '0';
  signal z : bit := '1';
  signal running : boolean := true;
  -- psl default clock is rising_edge(clk);
begin
  -- psl bit_leaf : assert always z;
  -- psl logic_leaf : assert always x -> next y;
  -- psl high_leaf : assert always (x or y) report "neither x nor y";

  clk <= not clk after 5 ns when running;

  stimulus : process
  begin
    x <= '1';
    wait until clk = '1';
    y <= x;
    x <= 'H';
    wait until clk = '1';
    y <= x;
    x <= '0';
    wait until clk = '1';
    y <= x;
    wait until clk = '1';
    running <= false;
    report "PASS";
    wait;
  end process;
end architecture;
