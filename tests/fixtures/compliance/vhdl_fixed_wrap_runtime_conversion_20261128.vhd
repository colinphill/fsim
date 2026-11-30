-- fsim: top=vhdl_fixed_wrap_runtime_conversion_20261128(sim) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2019 G.4 (fixed_generic_pkg-body TO_UFIXED / TO_SFIXED of REAL
-- and INTEGER, round_fixed): with fixed_wrap a value beyond the range is
-- taken modulo 2**(left_index+1) (a negative one's magnitude, then negated
-- in two's complement), and a carry of the rounding is dropped; each warns
-- "vector truncated". fsim used to reject run-time values with fixed_wrap
-- (FSIM-ELAB-VHFIX-001). Values verified on Vivado xsim 2025.2.1.
library ieee;
use ieee.std_logic_1164.all;
use ieee.fixed_float_types.all;
use ieee.fixed_pkg.all;
entity vhdl_fixed_wrap_runtime_conversion_20261128 is
end entity;
architecture sim of vhdl_fixed_wrap_runtime_conversion_20261128 is
  signal r1 : real := 13.75;
  signal r2 : real := -13.75;
  signal r3 : real := 7.9;
  signal r4 : real := 3.9;
  signal r5 : real := 100.3;
  signal r6 : real := 5.75;
  signal i1 : integer := 29;
  signal i2 : integer := -29;
begin
  process
    variable a : ufixed(2 downto -2);
    variable b : sfixed(2 downto -2);
  begin
    wait for 1 ns;
    a := to_ufixed(r1, 2, -2, fixed_wrap, fixed_truncate);
    assert to_string(a) = "101.11" report "FAIL: u1 " & to_string(a) severity failure;
    b := to_sfixed(r1, 2, -2, fixed_wrap, fixed_truncate);
    assert to_string(b) = "101.11" report "FAIL: s1 " & to_string(b) severity failure;
    b := to_sfixed(r2, 2, -2, fixed_wrap, fixed_truncate);
    assert to_string(b) = "010.01" report "FAIL: s2 " & to_string(b) severity failure;
    a := to_ufixed(r3, 2, -2, fixed_wrap, fixed_round);
    assert to_string(a) = "000.00" report "FAIL: u3 " & to_string(a) severity failure;
    b := to_sfixed(r4, 2, -2, fixed_wrap, fixed_round);
    assert to_string(b) = "100.00" report "FAIL: s4 " & to_string(b) severity failure;
    a := to_ufixed(r5, 2, -2, fixed_wrap, fixed_round);
    assert to_string(a) = "100.01" report "FAIL: u5 " & to_string(a) severity failure;
    b := to_sfixed(-r5, 2, -2, fixed_wrap, fixed_round);
    assert to_string(b) = "011.11" report "FAIL: s5 " & to_string(b) severity failure;
    a := to_ufixed(r6, 2, -2, fixed_wrap, fixed_truncate);
    assert to_string(a) = "101.11" report "FAIL: u6 " & to_string(a) severity failure;
    a := to_ufixed(i1, 2, -2, fixed_wrap, fixed_truncate);
    assert to_string(a) = "101.00" report "FAIL: ui " & to_string(a) severity failure;
    b := to_sfixed(i2, 2, -2, fixed_wrap, fixed_truncate);
    assert to_string(b) = "011.00" report "FAIL: si " & to_string(b) severity failure;
    b := to_sfixed(i1, 2, -2, fixed_wrap, fixed_truncate);
    assert to_string(b) = "101.00" report "FAIL: si2 " & to_string(b) severity failure;
    report "PASS";
    wait;
  end process;
end architecture;
