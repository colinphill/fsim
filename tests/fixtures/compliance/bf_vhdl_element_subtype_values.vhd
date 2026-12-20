-- fsim: top=bf_vhdl_element_subtype_values std=2008
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2008 10.5.2.1, 10.6.2.1, 4.2.2.2: every value of an element's
-- subtype, its bounds too, is assigned to array and record elements of
-- integer, enumeration, CHARACTER, REAL and STD_ULOGIC subtypes.
library ieee;
use ieee.std_logic_1164.all;

entity bf_vhdl_element_subtype_values is
end entity;

architecture sim of bf_vhdl_element_subtype_values is
  type color is (red, orange, yellow, green, blue, indigo);
  subtype cool is color range indigo downto green;
  subtype small is integer range -2 to 5;
  type smalls is array (natural range <>) of small;
  type cools is array (0 to 2) of cool;
  type letters is array (1 to 3) of character range 'a' to 'z';
  type reals is array (0 to 1) of real range -1.0 to 1.0;
  type states is array (0 to 2) of X01;
  type item is record
    n : natural;
    c : cool;
    s : smalls(0 to 1);
  end record;
  type items is array (0 to 3) of item;
  signal sn : smalls(0 to 7) := (others => 0);
  signal sr : item := (0, green, (0, 0));
  procedure next_value(v : inout integer) is
  begin
    v := v + 1;
  end procedure;
begin
  process
    variable a : smalls(0 to 7);
    variable c : cools;
    variable l : letters;
    variable r : reals;
    variable x : states;
    variable t : items;
    variable sum : integer := 0;
  begin
    for pass in 0 to 2 loop
      for i in 0 to 7 loop
        a(i) := i - 2;
        sn(7 - i) <= i - 2;
        t(i mod 4).n := i * i;
        t(i mod 4).s(i mod 2) := a(i);
      end loop;
      for i in 0 to 2 loop
        c(i) := color'val(3 + (i + pass) mod 3);
        l(i + 1) := character'val(97 + i * 12 + pass / 2);
        x(i) := std_ulogic'val(1 + (i + pass) mod 3);
        t(i).c := c(i);
      end loop;
      r(0) := -1.0;
      r(1) := real(pass) / 2.0;
      sr.n <= pass;
      sr.c <= c(pass) after 1 ns;
      wait for 2 ns;
    end loop;
    next_value(a(0));
    next_value(t(1).s(0));
    for i in a'range loop
      sum := sum + a(i) * (i + 1);
    end loop;
    assert sum = 97 report "integer elements " & integer'image(sum) severity failure;
    assert sn = (5, 4, 3, 2, 1, 0, -1, -2) report "signal elements" severity failure;
    assert c(0) = indigo and c(1) = green and c(2) = blue report "enumeration elements" severity failure;
    assert l(1) = 'b' and l(2) = 'n' and l(3) = 'z' report "character elements" severity failure;
    assert r(0) = -1.0 and r(1) = 1.0 report "real elements" severity failure;
    assert x(0) = '1' and x(1) = 'X' and x(2) = '0' report "std_ulogic elements" severity failure;
    assert t(3).n = 49 and t(2).c = blue and t(1).s(0) = -1 report "record elements" severity failure;
    assert sr.n = 2 and sr.c = blue report "signal record elements" severity failure;
    report "PASS";
    wait;
  end process;
end architecture;
