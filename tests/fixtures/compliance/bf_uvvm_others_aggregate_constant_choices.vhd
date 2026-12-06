-- fsim: top=bf_uvvm_others_aggregate_constant_choices(test) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2008 9.3.3.3: an array aggregate with an others choice, whose
-- target's index range is known only at run time, and whose named choices
-- are simple names of locally static constants. A choice that is one simple
-- name could also name a record element (9.3.3.2); in an array aggregate it
-- is an index choice like any other.
-- Checked on nvc 1.23.1: PASS. Vivado xsim 2025.2.1: PASS.
library ieee;
use ieee.std_logic_1164.all;

entity bf_uvvm_others_aggregate_constant_choices is
end entity;

architecture test of bf_uvvm_others_aggregate_constant_choices is
  constant k : natural := 2;
  constant j : natural := 4;

  procedure p(constant n : in natural) is
    variable nn : natural := n;
    variable v : std_logic_vector(nn - 1 downto 0) := (k => '1', others => '0');
    variable w : integer_vector(1 to nn);
  begin
    assert v = "00100" report "FAIL initial value: " & to_string(v)
      severity failure;
    v := (j => 'H', k => 'X', others => 'W');
    assert v = "HWXWW" report "FAIL assignment: " & to_string(v)
      severity failure;
    w := (k => 7, j => 9, others => 0);
    assert w = (0, 7, 0, 9, 0) report "FAIL integers" severity failure;
  end procedure;
begin
  process
  begin
    p(5);
    report "PASS";
    wait;
  end process;
end architecture;
