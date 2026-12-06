-- fsim: top=bf_uvvm_others_aggregate_runtime_bounds(t) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2008 9.3.3.1, 9.3.3.3, 10.6.2.1: an array aggregate with an
-- others choice and named choices, or positional elements, initializes or
-- is assigned to a variable whose bounds are known only when the
-- subprogram runs. The aggregate takes the target's index range: a named
-- choice names its index, a positional element counts from the target's
-- left bound in the target's direction, and others fills the rest. The
-- named choices are locally static, as a choice of an aggregate with more
-- than one association must be (9.3.3.3).
library ieee;
use ieee.std_logic_1164.all;

entity bf_uvvm_others_aggregate_runtime_bounds is
end entity;

architecture t of bf_uvvm_others_aggregate_runtime_bounds is
  procedure p(constant n : in natural; variable r : out string) is
    variable nn : natural := n;
    variable v_down : std_logic_vector(nn - 1 downto 0) := (0 => '1', others => '0');
    variable v_up : std_logic_vector(1 to nn) := ('1', 'Z', others => 'L');
    variable v_ints : integer_vector(nn downto 1);
  begin
    assert v_down = "00001" report "FAIL init named: " & to_string(v_down) severity failure;
    assert v_up = "1ZLLL" report "FAIL init positional: " & to_string(v_up) severity failure;
    v_down := (4 => 'H', 2 | 1 => 'X', others => 'W');
    assert v_down = "HWXXW" report "FAIL named: " & to_string(v_down) severity failure;
    v_down := ('1', '0', others => 'Z');
    assert v_down = "10ZZZ" report "FAIL positional descending: " & to_string(v_down) severity failure;
    v_ints := (1 => 11, 5 => 55, others => -1);
    assert v_ints = (55, -1, -1, -1, 11) report "FAIL integers" severity failure;
    r := to_string(v_up);
  end procedure;
begin
  process
    variable r : string(1 to 5);
  begin
    p(5, r);
    assert r = "1ZLLL" report "FAIL result: " & r severity failure;
    report "PASS";
    wait;
  end process;
end architecture;
