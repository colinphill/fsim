-- fsim: top=e2_audit_float_18(t) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2019 G.5 float_generic_pkg (ieee.float_pkg): TO_STRING of a FLOAT
-- is the sign, ':', the exponent, ':', the fraction, each element by
-- MVL9_to_char (third_party/ieee-1076-2019/ieee/float_generic_pkg-body.vhdl
-- :5584-5602); the package's TO_STRING hides the implicit one of the array
-- type (IEEE 1076-2019 12.3). TO_HSTRING and TO_OSTRING have no separators
-- (:5604-5620). Confirmed on Vivado xsim 2025.2.1.
library ieee;
use ieee.std_logic_1164.all;
use ieee.float_pkg.all;

entity e2_audit_float_18 is
end entity e2_audit_float_18;

architecture t of e2_audit_float_18 is
begin
  process
    variable ok : boolean := true;
    variable h : float(5 downto -10) := "0HL1UXZW-0101010";
    variable f32 : float32 := to_float(-0.75);
    variable f64 : float64 := to_float(-2.5, 11, 52);
    variable half : float(5 downto -10) := to_float(0.5, 5, 10);
  begin
    if to_string(h) /= "0:HL1UX:ZW-0101010" then
      report "case 1: " & to_string(h) severity error;
      ok := false;
    end if;
    if to_string(f32) /= "1:01111110:10000000000000000000000" then
      report "case 2: " & to_string(f32) severity error;
      ok := false;
    end if;
    if to_string(f32 + f32) /= "1:01111111:10000000000000000000000" then
      report "case 3: " & to_string(f32 + f32) severity error;
      ok := false;
    end if;
    if to_string(f64)
      /= "1:10000000000:0100000000000000000000000000000000000000000000000000"
    then
      report "case 4: " & to_string(f64) severity error;
      ok := false;
    end if;
    if to_string(half) /= "0:01110:0000000000" then
      report "case 5: " & to_string(half) severity error;
      ok := false;
    end if;
    if to_hstring(f32) /= "BF400000" then
      report "case 6: " & to_hstring(f32) severity error;
      ok := false;
    end if;
    if to_ostring(half) /= "034000" then
      report "case 7: " & to_ostring(half) severity error;
      ok := false;
    end if;
    assert ok report "float_18: FAIL" severity error;
    if ok then
      report "PASS";
    end if;
    wait;
  end process;
end architecture t;
