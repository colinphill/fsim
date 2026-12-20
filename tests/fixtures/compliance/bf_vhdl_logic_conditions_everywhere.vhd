-- fsim: top=bf_vhdl_logic_conditions_everywhere std=2008
-- SPDX-License-Identifier: Apache-2.0
-- The condition operator is applied implicitly to a condition of type STD_ULOGIC, which is TRUE for
-- '1' and 'H' only (IEEE 1076-2008 9.2.9, 16.7): of a conditional assignment in a function that
-- elaboration calls, of a while loop, and of a wait statement; an unknown result of a matching
-- relational operator is FALSE.
library ieee;
use ieee.std_logic_1164.all;

entity bf_vhdl_logic_conditions_everywhere is
end entity;

architecture test of bf_vhdl_logic_conditions_everywhere is
  function pick(x : std_ulogic; a, b : integer) return integer is
    variable r : integer;
  begin
    r := a when x else b;
    return r;
  end function;
  function word(x : std_ulogic) return string is
    variable r : string(1 to 3);
  begin
    r := "yes" when x else "no ";
    return r;
  end function;
  constant c0 : std_ulogic := '0';
  constant folded : integer := pick('0', 10, 20);
  signal sized : bit_vector(1 to pick('0', 3, 5));
  signal sized_high : bit_vector(1 to pick('H', 3, 5));
  signal su : std_ulogic := 'U';
begin
  su <= 'X' after 1 ns, 'L' after 2 ns, '1' after 3 ns;

  process
    variable sv : std_logic_vector(0 to 3) := "11X1";
    variable x : std_ulogic := 'X';
    variable n, k : integer := 0;
  begin
    assert folded = 20 report "a folded call" severity failure;
    assert sized'length = 5 and sized_high'length = 3 report "a folded bound" severity failure;
    assert pick('U', 1, 2) = 2 and pick('X', 1, 2) = 2 and pick('0', 1, 2) = 2
       and pick('1', 1, 2) = 1 and pick('Z', 1, 2) = 2 and pick('W', 1, 2) = 2
       and pick('L', 1, 2) = 2 and pick('H', 1, 2) = 1 and pick('-', 1, 2) = 2
      report "a literal actual" severity failure;
    assert pick(c0, 1, 2) = 2 and pick(std_ulogic'('0'), 1, 2) = 2 report "a constant" severity failure;
    assert pick(x, 1, 2) = 2 and pick(sv(0), 1, 2) = 1 report "a variable" severity failure;
    assert word('0') = "no " and word('H') = "yes" report "a string result" severity failure;
    n := 1 when sv(3) ?> sv(2) else 2;
    assert n = 2 report "?> of an X" severity failure;
    n := 1 when x ?= x else 2;
    assert n = 2 report "?= of an X" severity failure;
    n := 1 when sv(0) ?= sv(1) else 2;
    assert n = 1 report "?= of two ones" severity failure;
    while sv(k) loop
      k := k + 1;
    end loop;
    assert k = 2 report "a loop ends at X" severity failure;
    wait until su;
    assert now = 3 ns report "a wait ends at '1' only" severity failure;
    report "PASS";
    wait;
  end process;
end architecture;
