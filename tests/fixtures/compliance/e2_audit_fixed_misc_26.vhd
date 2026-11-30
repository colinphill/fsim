-- fsim: top=e2_audit_fixed_misc_26(t) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2019 G.4 fixed_generic_pkg (ieee.fixed_pkg): RESIZE copies the
-- elements it keeps as they are, metavalues, 'L' and 'H' included
-- (third_party/ieee-1076-2019/ieee/fixed_generic_pkg-body.vhdl :3312-3475);
-- the saturation tests are the body's or/and reductions, and rounding is
-- round_fixed / round_up (:160-261): 'H' is not '1' in the rounding tests,
-- a rounded value with a metavalue is all 'X', and an sfixed overflow of such
-- a value saturates. TO_UFIXED / TO_SFIXED of an UNSIGNED / SIGNED with
-- bounds are that RESIZE (:2678-2736). Confirmed on Vivado xsim 2025.2.1.
library ieee;
use ieee.std_logic_1164.all;
use ieee.numeric_std.all;
use ieee.fixed_float_types.all;
use ieee.fixed_pkg.all;

entity e2_audit_fixed_misc_26 is
end entity e2_audit_fixed_misc_26;

architecture t of e2_audit_fixed_misc_26 is
begin
  process
    variable ok : boolean := true;
    variable u : ufixed(3 downto -2) := "01X1H0";
    variable v5 : ufixed(3 downto -2) := "0011H1";
    variable v6 : ufixed(2 downto -3) := "0H1110";
    variable v7 : ufixed(2 downto -3) := "X01111";
    variable s : sfixed(3 downto -2) := "1W0101";
    variable s9 : sfixed(2 downto -3) := "0X1111";
    variable s11 : sfixed(1 downto -3) := "H0111";
    variable s12 : sfixed(3 downto 0) := "0110";
    variable s12l : sfixed(3 downto 0) := "L110";
    variable s13 : sfixed(3 downto 0) := "10L1";
    variable u14 : ufixed(1 downto 0) := "11";
    variable u14h : ufixed(1 downto 0) := "1H";
    variable u14z : ufixed(1 downto 0) := "10";
    variable s15 : sfixed(1 downto 0) := "1X";
    variable uu : ufixed(3 downto -2);
    variable su : sfixed(3 downto -2);
    variable un : unsigned(2 downto 0) := "1X0";
    variable sn : signed(2 downto 0) := "1X0";
  begin
    if to_string(resize(u, 5, -4)) /= "0001X1.H000" then
      report "case 1: " & to_string(resize(u, 5, -4)) severity error;
      ok := false;
    end if;
    if to_string(resize(u, 3, -1)) /= "01X1.H" then
      report "case 2: " & to_string(resize(u, 3, -1)) severity error;
      ok := false;
    end if;
    if to_string(resize(u, 1, -2)) /= "11.11" then
      report "case 3: " & to_string(resize(u, 1, -2)) severity error;
      ok := false;
    end if;
    if to_string(resize(u, 1, -2, fixed_wrap)) /= "X1.H0" then
      report "case 4: " & to_string(resize(u, 1, -2, fixed_wrap)) severity error;
      ok := false;
    end if;
    if to_string(resize(v5, 3, -1)) /= "0011.H" then
      report "case 5: " & to_string(resize(v5, 3, -1)) severity error;
      ok := false;
    end if;
    if to_string(resize(v6, 2, -1)) /= "100.0" then
      report "case 6: " & to_string(resize(v6, 2, -1)) severity error;
      ok := false;
    end if;
    if to_string(resize(v7, 2, -1)) /= "XXX.X" then
      report "case 7: " & to_string(resize(v7, 2, -1)) severity error;
      ok := false;
    end if;
    if to_string(resize(s, 5, -4)) /= "111W01.0100" then
      report "case 8: " & to_string(resize(s, 5, -4)) severity error;
      ok := false;
    end if;
    if to_string(resize(s9, 2, -1)) /= "011.1" then
      report "case 9: " & to_string(resize(s9, 2, -1)) severity error;
      ok := false;
    end if;
    if to_string(resize(s9, 2, -1, fixed_wrap)) /= "XXX.X" then
      report "case 10: " & to_string(resize(s9, 2, -1, fixed_wrap)) severity error;
      ok := false;
    end if;
    if to_string(resize(s11, 1, -2)) /= "10.00" then
      report "case 11: " & to_string(resize(s11, 1, -2)) severity error;
      ok := false;
    end if;
    if to_string(resize(s11, 1, -2, fixed_wrap)) /= "11.00" then
      report "case 12: " & to_string(resize(s11, 1, -2, fixed_wrap)) severity error;
      ok := false;
    end if;
    if to_string(resize(s12, -1, -2)) /= "0.01" then
      report "case 13: " & to_string(resize(s12, -1, -2)) severity error;
      ok := false;
    end if;
    if to_string(resize(s12l, -1, -2)) /= "1.10" then
      report "case 14: " & to_string(resize(s12l, -1, -2)) severity error;
      ok := false;
    end if;
    if to_string(resize(s13, 1, 0)) /= "10.0" then
      report "case 15: " & to_string(resize(s13, 1, 0)) severity error;
      ok := false;
    end if;
    if to_string(resize(u14, 4, 2)) /= "00100.0" then
      report "case 16: " & to_string(resize(u14, 4, 2)) severity error;
      ok := false;
    end if;
    if to_string(resize(u14h, 4, 2)) /= "00100.0" then
      report "case 17: " & to_string(resize(u14h, 4, 2)) severity error;
      ok := false;
    end if;
    if to_string(resize(u14z, 4, 2)) /= "00000.0" then
      report "case 18: " & to_string(resize(u14z, 4, 2)) severity error;
      ok := false;
    end if;
    if to_string(resize(s15, 4, 2)) /= "00000.0" then
      report "case 19: " & to_string(resize(s15, 4, 2)) severity error;
      ok := false;
    end if;
    if to_string(resize(uu, 5, -4)) /= "00UUUU.UU00" then
      report "case 20: " & to_string(resize(uu, 5, -4)) severity error;
      ok := false;
    end if;
    if to_string(resize(su, 5, -4)) /= "UUUUUU.UU00" then
      report "case 21: " & to_string(resize(su, 5, -4)) severity error;
      ok := false;
    end if;
    if to_string(to_ufixed(un, 4, -1)) /= "001X0.0" then
      report "case 22: " & to_string(to_ufixed(un, 4, -1)) severity error;
      ok := false;
    end if;
    if to_string(to_sfixed(sn, 4, -1)) /= "111X0.0" then
      report "case 23: " & to_string(to_sfixed(sn, 4, -1)) severity error;
      ok := false;
    end if;
    if to_string(resize(u, 3, -1, fixed_saturate, fixed_truncate)) /= "01X1.H" then
      report "case 24: " & to_string(resize(u, 3, -1, fixed_saturate, fixed_truncate)) severity error;
      ok := false;
    end if;
    assert ok report "fixed_misc_26: FAIL" severity error;
    if ok then
      report "PASS";
    end if;
    wait;
  end process;
end architecture t;
