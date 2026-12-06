-- fsim: top=bf_uvvm_range_choice_aggregate_runtime_bounds(t) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2008 9.3.3.3, 10.6.2.1: an array aggregate with one named
-- association whose choice is X'RANGE or X'REVERSE_RANGE has X's index
-- range; assigned to a variable whose bounds are known only when the
-- subprogram runs, its length must equal the target's and its elements are
-- assigned by position. X is the target itself (the UVVM uart_bfm_pkg
-- `data_value := (data_value'range => 'X')`), another such variable, or a
-- formal whose actual has static bounds.
-- nvc 1.23.1 PASS. Vivado xsim 2025.2.1 leaves W unchanged for the
-- 'REVERSE_RANGE choice (9.3.3.3 gives the aggregate V's reversed range, of
-- W's length), otherwise PASS.
library ieee;
use ieee.std_logic_1164.all;

entity bf_uvvm_range_choice_aggregate_runtime_bounds is
end entity;

architecture t of bf_uvvm_range_choice_aggregate_runtime_bounds is
  procedure fill(constant d : in std_logic_vector; constant n : in natural;
                 variable r1, r2, r3, r4 : out string) is
    variable v : std_logic_vector(n - 1 downto 0) := (others => '0');
    variable w : std_logic_vector(n + 2 downto 3);
  begin
    v := (v'range => 'X');
    r1 := to_string(v);
    v := (w'range => 'Z');
    r2 := to_string(v);
    v := (d'range => '1');
    r3 := to_string(v);
    w := (v'reverse_range => 'H');
    r4 := to_string(w);
  end procedure;
begin
  process
    variable n : natural := 3;
    variable r1, r2, r3, r4 : string(1 to 3);
    variable s1, s2, s3, s4 : string(1 to 5);
  begin
    fill("101", n, r1, r2, r3, r4);
    assert r1 = "XXX" and r2 = "ZZZ" and r3 = "111" and r4 = "HHH"
      report "FAIL three: " & r1 & r2 & r3 & r4 severity failure;
    n := 5;
    fill("01010", n, s1, s2, s3, s4);
    assert s1 = "XXXXX" and s2 = "ZZZZZ" and s3 = "11111" and s4 = "HHHHH"
      report "FAIL five: " & s1 & s2 & s3 & s4 severity failure;
    report "PASS";
    wait;
  end process;
end architecture;
