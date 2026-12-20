-- SPDX-License-Identifier: Apache-2.0
-- fsim: top=bf_vhdl_array_extrema std=2008
-- MINIMUM(L, R) and MAXIMUM(L, R) of a one-dimensional array type order
-- their operands with the type's "<" (IEEE 1076-2008 5.3.2.4, 9.2.3): element
-- by element from the left, each by its own type.
library ieee;
use ieee.std_logic_1164.all;

entity bf_vhdl_array_extrema is end entity;

architecture test of bf_vhdl_array_extrema is
  type numbers is array (natural range <>) of integer;
  type colour is (red, green, blue);
  type colours is array (natural range <>) of colour;
  signal low : numbers(0 to 2) := (1, -2, 3);
  signal high : numbers(5 downto 3) := (1, 2, -3);
  signal negative : integer_vector(0 to 1) := (-1, 5);
  signal positive : integer_vector(0 to 1) := (1, -5);
  signal warm : colours(0 to 1) := (green, blue);
  signal cold : colours(0 to 1) := (blue, red);
  signal unknown : std_ulogic_vector(0 to 1) := "X1";
  signal known : std_ulogic_vector(0 to 1) := "0Z";
  signal first : string(1 to 3) := "abc";
  signal second : string(1 to 3) := "abd";
  signal short : string(4 to 5) := "ab";

  impure function longer(a, b : string) return string is
  begin
    return maximum(a, b);
  end function;
begin
  process
    variable n : numbers(0 to 2);
    variable v : integer_vector(0 to 1);
    variable c : colours(0 to 1);
    variable l : std_ulogic_vector(0 to 1);
    variable s : string(1 to 3);
  begin
    wait for 1 ns;
    n := maximum(low, high);
    assert n = (1, 2, -3) report "maximum of integers" severity failure;
    n := minimum(low, high);
    assert n = (1, -2, 3) report "minimum of integers" severity failure;
    v := maximum(negative, positive);
    assert v = (1, -5) report "maximum with a negative left" severity failure;
    v := minimum(negative, positive);
    assert v = (-1, 5) report "minimum with a negative left" severity failure;
    c := maximum(warm, cold);
    assert c = (blue, red) report "maximum of enumerations" severity failure;
    c := minimum(warm, cold);
    assert c = (green, blue) report "minimum of enumerations" severity failure;
    -- 'X' is left of '0' in STD_ULOGIC.
    l := maximum(unknown, known);
    assert l = "0Z" report "maximum of logic" severity failure;
    l := minimum(unknown, known);
    assert l = "X1" report "minimum of logic" severity failure;
    s := maximum(first, second);
    assert s = "abd" report "maximum of strings" severity failure;
    s := minimum(first, second);
    assert s = "abc" report "minimum of strings" severity failure;
    -- A proper prefix is less than the longer array.
    assert minimum(first, short) = "ab" report "minimum of a prefix" severity failure;
    assert maximum(short, first) = "abc" report "maximum of a prefix" severity failure;
    assert longer(short, "b") = "b" report "maximum in a function" severity failure;
    assert longer(short, "a" & short) = "ab" report "maximum of a longer string" severity failure;
    assert maximum(first, "abc" & short) = "abcab" report "maximum of a concatenation" severity failure;
    report "PASS";
    wait;
  end process;
end architecture;
