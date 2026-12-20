-- fsim: top=bf_vhdl_unconstrained_output_parts std=2008
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2008 6.5.6.3, 5.3.2.2: an unconstrained out or inout port of a resolved array type takes its bounds from
-- the slice or element associated with it.
library ieee;
use ieee.std_logic_1164.all;

entity bf_vhdl_unconstrained_output_parts_inverter is
  port (i : in std_logic_vector; o : out std_logic_vector; n : out natural);
end entity;

architecture rtl of bf_vhdl_unconstrained_output_parts_inverter is
begin
  o <= not i;
  n <= o'length * 100 + o'left;
end architecture;

library ieee;
use ieee.std_logic_1164.all;

entity bf_vhdl_unconstrained_output_parts_driver is
  port (b : inout std_logic_vector; drive : in std_logic_vector(3 downto 0); seen : out std_logic_vector);
end entity;

architecture rtl of bf_vhdl_unconstrained_output_parts_driver is
begin
  b <= drive;
  seen <= b;
end architecture;

library ieee;
use ieee.std_logic_1164.all;

entity bf_vhdl_unconstrained_output_parts is
end entity;

architecture sim of bf_vhdl_unconstrained_output_parts is
  type words is array (0 to 1) of std_logic_vector(3 downto 0);
  signal x : std_logic_vector(7 downto 0) := x"0F";
  signal y, z : std_logic_vector(7 downto 0);
  signal m, s : words;
  signal n1, n2 : natural;
  signal a, b : std_logic_vector(3 downto 0) := "ZZZZ";
begin
  low : entity work.bf_vhdl_unconstrained_output_parts_inverter
    port map (i => x(5 downto 2), o => y(7 downto 4), n => n1);
  element : entity work.bf_vhdl_unconstrained_output_parts_inverter
    port map (i => x(3 downto 0), o => m(1), n => n2);
  left_driver : entity work.bf_vhdl_unconstrained_output_parts_driver
    port map (b => z(5 downto 2), drive => a, seen => s(0));
  right_driver : entity work.bf_vhdl_unconstrained_output_parts_driver
    port map (b => z(5 downto 2), drive => b, seen => s(1));
  process
  begin
    wait for 1 ns;
    assert y = "1100UUUU" and m(1) = "0000" and m(0) = "UUUU" report "outputs" severity failure;
    assert n1 = 407 and n2 = 403 report "bounds" severity failure;
    x <= x"C3"; a <= "10Z1"; b <= "0ZZ1";
    wait for 1 ns;
    assert y = "1111UUUU" and m(1) = "1100" report "changed outputs" severity failure;
    assert z = "UUX0Z1UU" and s(0) = "X0Z1" and s(1) = "X0Z1" report "resolved" severity failure;
    report "PASS";
    wait;
  end process;
end architecture;
