-- fsim: top=e2_audit_fixed_misc_19(audit) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- Package: IEEE.fixed_generic_pkg (via ieee.fixed_pkg), IEEE Std 1076-2019 G.4; audited against the vendored package body
-- (third_party/ieee-derived/2008/ieee/fixed_generic_pkg-body.vhdl). Family: TO_STRING / TO_BSTRING / TO_HSTRING / TO_OSTRING
-- (body :5869-6083) with the std_logic_1164 TO_HSTRING/TO_OSTRING helpers. Expected strings are derived from the body text
-- ufixed operands only. cited at each check, never from fsim output.
library ieee;
use ieee.std_logic_1164.all;
use ieee.fixed_pkg.all;

entity e2_audit_fixed_misc_19 is
end entity;

architecture audit of e2_audit_fixed_misc_19 is
begin
  process
    variable ok : boolean := true;
    variable bv : boolean;
    constant c1_a : ufixed(3 downto -2) := "011010";
    constant c2_a : ufixed(3 downto -2) := "011010";
    constant c3_a : ufixed(3 downto -2) := "011010";
    constant c4_a : ufixed(-1 downto -3) := "101";
    constant c5_a : ufixed(-1 downto -3) := "101";
    constant c6_a : ufixed(-1 downto -3) := "101";
    constant c7_a : ufixed(7 downto 4) := "1001";
    constant c8_a : ufixed(7 downto 4) := "1001";
    constant c9_a : ufixed(7 downto 4) := "1001";
    constant c10_a : ufixed(3 downto 0) := "1011";
    constant c11_a : ufixed(3 downto 0) := "1011";
    constant c12_a : ufixed(3 downto 0) := "1011";
    constant c13_a : ufixed(2 downto -5) := "10110101";
    constant c14_a : ufixed(2 downto -5) := "10110101";
    constant c15_a : ufixed(2 downto -5) := "10110101";
    constant c16_a : ufixed(5 downto -6) := "110010100101";
    constant c17_a : ufixed(5 downto -6) := "110010100101";
    constant c18_a : ufixed(5 downto -6) := "110010100101";
    constant c19_a : ufixed(0 downto 0) := "1";
    constant c20_a : ufixed(0 downto 0) := "1";
    constant c21_a : ufixed(0 downto 0) := "1";
    constant c22_a : ufixed(-3 downto -3) := "1";
    constant c23_a : ufixed(-3 downto -3) := "1";
    constant c24_a : ufixed(-3 downto -3) := "1";
    constant c25_a : ufixed(3 downto -2) := "01X0Z1";
    constant c26_a : ufixed(3 downto -2) := "01X0Z1";
    constant c27_a : ufixed(3 downto -2) := "01X0Z1";
    constant c28_a : ufixed(0 downto -1) := "1U";
    constant c29_a : ufixed(0 downto -1) := "1U";
    constant c30_a : ufixed(0 downto -1) := "1U";
    constant c31_a : ufixed(1 downto -3) := "1101L";
    constant c32_a : ufixed(1 downto -3) := "1101L";
    constant c33_a : ufixed(1 downto -3) := "1101L";
    constant c34_a : ufixed(3 downto -2) := "011010";
    constant c35_a : ufixed(3 downto -2) := "011010";
    constant c36_a : ufixed(3 downto -2) := "011010";
    constant c37_a : ufixed(3 downto -2) := "011010";
    procedure chk (got, want : boolean; name : string) is
    begin
      if got /= want then ok := false; end if;
      assert got = want report name & " got " & boolean'image(got) severity error;
    end procedure;
    procedure chkv (got, want : std_ulogic_vector; name : string) is
    begin
      if got /= want then ok := false; end if;
      assert got = want report name & " got " & to_string(got) & " want " & to_string(want) severity error;
    end procedure;
    procedure chki (got, want : integer; name : string) is
    begin
      if got /= want then ok := false; end if;
      assert got = want report name & " got " & integer'image(got) severity error;
    end procedure;
    procedure chku (got, want : std_ulogic; name : string) is
    begin
      if got /= want then ok := false; end if;
      assert got = want report name & " got " & std_ulogic'image(got) severity error;
    end procedure;
    procedure chks (got, want : string; name : string) is
    begin
      if got /= want then ok := false; end if;
      assert got = want report name & " got " & got severity error;
    end procedure;
  begin
    -- case 1: to_string of ufixed(3 downto -2)="011010" = "0110.10"
    -- body :5869-5904 TO_STRING
    chks(to_string(c1_a), "0110.10", "case 1 ufixed(3 downto -2) 011010 to_string");
    -- case 2: to_hstring of ufixed(3 downto -2)="011010" = "6.8"
    -- body :5976-6011 TO_HSTRING (+ std_logic_1164-body TO_HSTRING :1066-1100)
    chks(to_hstring(c2_a), "6.8", "case 2 ufixed(3 downto -2) 011010 to_hstring");
    -- case 3: to_ostring of ufixed(3 downto -2)="011010" = "06.4"
    -- body :5939-5974 TO_OSTRING (+ std_logic_1164-body TO_OSTRING :1039-1064)
    chks(to_ostring(c3_a), "06.4", "case 3 ufixed(3 downto -2) 011010 to_ostring");
    -- case 4: to_string of ufixed(-1 downto -3)="101" = "0.101"
    -- body :5869-5904 TO_STRING
    chks(to_string(c4_a), "0.101", "case 4 ufixed(-1 downto -3) 101 to_string");
    -- case 5: to_hstring of ufixed(-1 downto -3)="101" = "0.A"
    -- body :5976-6011 TO_HSTRING (+ std_logic_1164-body TO_HSTRING :1066-1100)
    chks(to_hstring(c5_a), "0.A", "case 5 ufixed(-1 downto -3) 101 to_hstring");
    -- case 6: to_ostring of ufixed(-1 downto -3)="101" = "0.5"
    -- body :5939-5974 TO_OSTRING (+ std_logic_1164-body TO_OSTRING :1039-1064)
    chks(to_ostring(c6_a), "0.5", "case 6 ufixed(-1 downto -3) 101 to_ostring");
    -- case 7: to_string of ufixed(7 downto 4)="1001" = "10010000.0"
    -- body :5869-5904 TO_STRING
    chks(to_string(c7_a), "10010000.0", "case 7 ufixed(7 downto 4) 1001 to_string");
    -- case 8: to_hstring of ufixed(7 downto 4)="1001" = "90.0"
    -- body :5976-6011 TO_HSTRING (+ std_logic_1164-body TO_HSTRING :1066-1100)
    chks(to_hstring(c8_a), "90.0", "case 8 ufixed(7 downto 4) 1001 to_hstring");
    -- case 9: to_ostring of ufixed(7 downto 4)="1001" = "220.0"
    -- body :5939-5974 TO_OSTRING (+ std_logic_1164-body TO_OSTRING :1039-1064)
    chks(to_ostring(c9_a), "220.0", "case 9 ufixed(7 downto 4) 1001 to_ostring");
    -- case 10: to_string of ufixed(3 downto 0)="1011" = "1011.0"
    -- body :5869-5904 TO_STRING
    chks(to_string(c10_a), "1011.0", "case 10 ufixed(3 downto 0) 1011 to_string");
    -- case 11: to_hstring of ufixed(3 downto 0)="1011" = "B.0"
    -- body :5976-6011 TO_HSTRING (+ std_logic_1164-body TO_HSTRING :1066-1100)
    chks(to_hstring(c11_a), "B.0", "case 11 ufixed(3 downto 0) 1011 to_hstring");
    -- case 12: to_ostring of ufixed(3 downto 0)="1011" = "13.0"
    -- body :5939-5974 TO_OSTRING (+ std_logic_1164-body TO_OSTRING :1039-1064)
    chks(to_ostring(c12_a), "13.0", "case 12 ufixed(3 downto 0) 1011 to_ostring");
    -- case 13: to_string of ufixed(2 downto -5)="10110101" = "101.10101"
    -- body :5869-5904 TO_STRING
    chks(to_string(c13_a), "101.10101", "case 13 ufixed(2 downto -5) 10110101 to_string");
    -- case 14: to_hstring of ufixed(2 downto -5)="10110101" = "5.A8"
    -- body :5976-6011 TO_HSTRING (+ std_logic_1164-body TO_HSTRING :1066-1100)
    chks(to_hstring(c14_a), "5.A8", "case 14 ufixed(2 downto -5) 10110101 to_hstring");
    -- case 15: to_ostring of ufixed(2 downto -5)="10110101" = "5.52"
    -- body :5939-5974 TO_OSTRING (+ std_logic_1164-body TO_OSTRING :1039-1064)
    chks(to_ostring(c15_a), "5.52", "case 15 ufixed(2 downto -5) 10110101 to_ostring");
    -- case 16: to_string of ufixed(5 downto -6)="110010100101" = "110010.100101"
    -- body :5869-5904 TO_STRING
    chks(to_string(c16_a), "110010.100101", "case 16 ufixed(5 downto -6) 110010100101 to_string");
    -- case 17: to_hstring of ufixed(5 downto -6)="110010100101" = "32.94"
    -- body :5976-6011 TO_HSTRING (+ std_logic_1164-body TO_HSTRING :1066-1100)
    chks(to_hstring(c17_a), "32.94", "case 17 ufixed(5 downto -6) 110010100101 to_hstring");
    -- case 18: to_ostring of ufixed(5 downto -6)="110010100101" = "62.45"
    -- body :5939-5974 TO_OSTRING (+ std_logic_1164-body TO_OSTRING :1039-1064)
    chks(to_ostring(c18_a), "62.45", "case 18 ufixed(5 downto -6) 110010100101 to_ostring");
    -- case 19: to_string of ufixed(0 downto 0)="1" = "1.0"
    -- body :5869-5904 TO_STRING
    chks(to_string(c19_a), "1.0", "case 19 ufixed(0 downto 0) 1 to_string");
    -- case 20: to_hstring of ufixed(0 downto 0)="1" = "1.0"
    -- body :5976-6011 TO_HSTRING (+ std_logic_1164-body TO_HSTRING :1066-1100)
    chks(to_hstring(c20_a), "1.0", "case 20 ufixed(0 downto 0) 1 to_hstring");
    -- case 21: to_ostring of ufixed(0 downto 0)="1" = "1.0"
    -- body :5939-5974 TO_OSTRING (+ std_logic_1164-body TO_OSTRING :1039-1064)
    chks(to_ostring(c21_a), "1.0", "case 21 ufixed(0 downto 0) 1 to_ostring");
    -- case 22: to_string of ufixed(-3 downto -3)="1" = "0.001"
    -- body :5869-5904 TO_STRING
    chks(to_string(c22_a), "0.001", "case 22 ufixed(-3 downto -3) 1 to_string");
    -- case 23: to_hstring of ufixed(-3 downto -3)="1" = "0.2"
    -- body :5976-6011 TO_HSTRING (+ std_logic_1164-body TO_HSTRING :1066-1100)
    chks(to_hstring(c23_a), "0.2", "case 23 ufixed(-3 downto -3) 1 to_hstring");
    -- case 24: to_ostring of ufixed(-3 downto -3)="1" = "0.1"
    -- body :5939-5974 TO_OSTRING (+ std_logic_1164-body TO_OSTRING :1039-1064)
    chks(to_ostring(c24_a), "0.1", "case 24 ufixed(-3 downto -3) 1 to_ostring");
    -- case 25: to_string of ufixed(3 downto -2)="01X0Z1" = "01X0.Z1"
    -- body :5869-5904 TO_STRING
    chks(to_string(c25_a), "01X0.Z1", "case 25 ufixed(3 downto -2) 01X0Z1 to_string");
    -- case 26: to_hstring of ufixed(3 downto -2)="01X0Z1" = "X.X"
    -- body :5976-6011 TO_HSTRING (+ std_logic_1164-body TO_HSTRING :1066-1100)
    chks(to_hstring(c26_a), "X.X", "case 26 ufixed(3 downto -2) 01X0Z1 to_hstring");
    -- case 27: to_ostring of ufixed(3 downto -2)="01X0Z1" = "0X.X"
    -- body :5939-5974 TO_OSTRING (+ std_logic_1164-body TO_OSTRING :1039-1064)
    chks(to_ostring(c27_a), "0X.X", "case 27 ufixed(3 downto -2) 01X0Z1 to_ostring");
    -- case 28: to_string of ufixed(0 downto -1)="1U" = "1.U"
    -- body :5869-5904 TO_STRING
    chks(to_string(c28_a), "1.U", "case 28 ufixed(0 downto -1) 1U to_string");
    -- case 29: to_hstring of ufixed(0 downto -1)="1U" = "1.X"
    -- body :5976-6011 TO_HSTRING (+ std_logic_1164-body TO_HSTRING :1066-1100)
    chks(to_hstring(c29_a), "1.X", "case 29 ufixed(0 downto -1) 1U to_hstring");
    -- case 30: to_ostring of ufixed(0 downto -1)="1U" = "1.X"
    -- body :5939-5974 TO_OSTRING (+ std_logic_1164-body TO_OSTRING :1039-1064)
    chks(to_ostring(c30_a), "1.X", "case 30 ufixed(0 downto -1) 1U to_ostring");
    -- case 31: to_string of ufixed(1 downto -3)="1101L" = "11.01L"
    -- body :5869-5904 TO_STRING
    chks(to_string(c31_a), "11.01L", "case 31 ufixed(1 downto -3) 1101L to_string");
    -- case 32: to_hstring of ufixed(1 downto -3)="1101L" = "3.4"
    -- body :5976-6011 TO_HSTRING (+ std_logic_1164-body TO_HSTRING :1066-1100)
    chks(to_hstring(c32_a), "3.4", "case 32 ufixed(1 downto -3) 1101L to_hstring");
    -- case 33: to_ostring of ufixed(1 downto -3)="1101L" = "3.2"
    -- body :5939-5974 TO_OSTRING (+ std_logic_1164-body TO_OSTRING :1039-1064)
    chks(to_ostring(c33_a), "3.2", "case 33 ufixed(1 downto -3) 1101L to_ostring");
    -- case 34: to_bstring of ufixed(3 downto -2)="011010" = "0110.10"
    -- body :5869-5904 TO_STRING
    chks(to_bstring(c34_a), "0110.10", "case 34 ufixed(3 downto -2) 011010 to_bstring");
    -- case 35: to_binary_string of ufixed(3 downto -2)="011010" = "0110.10"
    -- body :5869-5904 TO_STRING
    chks(to_binary_string(c35_a), "0110.10", "case 35 ufixed(3 downto -2) 011010 to_binary_string");
    -- case 36: to_hex_string of ufixed(3 downto -2)="011010" = "6.8"
    -- body :5976-6011 TO_HSTRING (+ std_logic_1164-body TO_HSTRING :1066-1100)
    chks(to_hex_string(c36_a), "6.8", "case 36 ufixed(3 downto -2) 011010 to_hex_string");
    -- case 37: to_octal_string of ufixed(3 downto -2)="011010" = "06.4"
    -- body :5939-5974 TO_OSTRING (+ std_logic_1164-body TO_OSTRING :1039-1064)
    chks(to_octal_string(c37_a), "06.4", "case 37 ufixed(3 downto -2) 011010 to_octal_string");
    if ok then
      report "PASS";
    end if;
    wait;
  end process;
end architecture;
