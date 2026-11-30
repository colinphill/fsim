-- fsim: top=vhdl_fixed_null_truncation_reports_20261128(sim) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2019 G.4 (fixed_generic_pkg body): a matching relational
-- operator with a null operand warns "null detected, returning X" and
-- returns 'X'; IS_X of a null array is FALSE (no element is a metavalue,
-- 16.7); TO_UFIXED and TO_SFIXED of a REAL or INTEGER beyond the result
-- range warn "vector truncated" and saturate (fixed_saturate, the
-- default). The warnings are listed in the .expected-errors file beside
-- this fixture. Vivado xsim 2025.2.1 prints the same values and warnings.
library ieee;
use ieee.std_logic_1164.all;
use ieee.fixed_pkg.all;

entity vhdl_fixed_null_truncation_reports_20261128 is
end entity;

architecture sim of vhdl_fixed_null_truncation_reports_20261128 is
begin
  process
    variable a : ufixed(3 downto 0) := "0101";
    variable n : ufixed(-1 downto 0);
    variable sn : sfixed(-1 downto 0);
    variable sa : sfixed(3 downto 0) := "0101";
    variable z : std_logic_vector(1 to 0);
    variable u : ufixed(3 downto -2);
    variable s : sfixed(3 downto -2);
    variable r : real := 20.0;
    variable i : natural := 20;
  begin
    assert (a ?= n) = 'X' report "FAIL: a ?= null" severity failure;
    assert (n ?/= a) = 'X' report "FAIL: null ?/= a" severity failure;
    assert (sa ?< sn) = 'X' report "FAIL: sa ?< null" severity failure;
    assert not is_x(n) report "FAIL: is_x(null ufixed)" severity failure;
    assert not is_x(sn) report "FAIL: is_x(null sfixed)" severity failure;
    assert not is_x(z) report "FAIL: is_x(null slv)" severity failure;
    u := to_ufixed(20.0, 3, -2);
    assert to_string(u) = "1111.11" report "FAIL: to_ufixed(20.0)" severity failure;
    u := to_ufixed(r, u);
    assert to_string(u) = "1111.11" report "FAIL: to_ufixed(r, u)" severity failure;
    s := to_sfixed(20.0, 3, -2);
    assert to_string(s) = "0111.11" report "FAIL: to_sfixed(20.0)" severity failure;
    s := to_sfixed(-r, s);
    assert to_string(s) = "1000.00" report "FAIL: to_sfixed(-r, s)" severity failure;
    u := to_ufixed(i, 3, -2);
    assert to_string(u) = "1111.11" report "FAIL: to_ufixed(i)" severity failure;
    -- The operator converts its REAL operand to ufixed(a'range) first.
    assert to_string(a + r) = "10100.0" report "FAIL: a + r" severity failure;
    u := to_ufixed(2.3, 3, -2);
    assert to_string(u) = "0010.01" report "FAIL: to_ufixed(2.3)" severity failure;
    report "u=" & to_string(u) & " s=" & to_string(s);
    report "PASS";
    wait;
  end process;
end architecture;
