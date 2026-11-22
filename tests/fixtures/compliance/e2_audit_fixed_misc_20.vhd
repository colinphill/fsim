-- fsim: top=e2_audit_fixed_misc_20(audit) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- Package: IEEE.fixed_generic_pkg (via ieee.fixed_pkg), IEEE Std 1076-2019 G.4; audited against the vendored package body
-- (third_party/ieee-derived/2008/ieee/fixed_generic_pkg-body.vhdl). Family: TO_STRING / TO_BSTRING / TO_HSTRING / TO_OSTRING
-- (body :5869-6083) with the std_logic_1164 TO_HSTRING/TO_OSTRING helpers. Expected strings are derived from the body text
-- sfixed operands only. cited at each check, never from fsim output.
library ieee;
use ieee.std_logic_1164.all;
use ieee.fixed_pkg.all;

entity e2_audit_fixed_misc_20 is
end entity;

architecture audit of e2_audit_fixed_misc_20 is
begin
  process
    variable ok : boolean := true;
    variable bv : boolean;
    constant c1_a : sfixed(3 downto -2) := "011010";
    constant c2_a : sfixed(3 downto -2) := "011010";
    constant c3_a : sfixed(3 downto -2) := "011010";
    constant c4_a : sfixed(-1 downto -3) := "101";
    constant c5_a : sfixed(-1 downto -3) := "101";
    constant c6_a : sfixed(-1 downto -3) := "101";
    constant c7_a : sfixed(7 downto 4) := "1001";
    constant c8_a : sfixed(7 downto 4) := "1001";
    constant c9_a : sfixed(7 downto 4) := "1001";
    constant c10_a : sfixed(3 downto 0) := "1011";
    constant c11_a : sfixed(3 downto 0) := "1011";
    constant c12_a : sfixed(3 downto 0) := "1011";
    constant c13_a : sfixed(2 downto -5) := "10110101";
    constant c14_a : sfixed(2 downto -5) := "10110101";
    constant c15_a : sfixed(2 downto -5) := "10110101";
    constant c16_a : sfixed(5 downto -6) := "110010100101";
    constant c17_a : sfixed(5 downto -6) := "110010100101";
    constant c18_a : sfixed(5 downto -6) := "110010100101";
    constant c19_a : sfixed(0 downto 0) := "1";
    constant c20_a : sfixed(0 downto 0) := "1";
    constant c21_a : sfixed(0 downto 0) := "1";
    constant c22_a : sfixed(-3 downto -3) := "1";
    constant c23_a : sfixed(-3 downto -3) := "1";
    constant c24_a : sfixed(-3 downto -3) := "1";
    constant c25_a : sfixed(3 downto -2) := "01X0Z1";
    constant c26_a : sfixed(3 downto -2) := "01X0Z1";
    constant c27_a : sfixed(3 downto -2) := "01X0Z1";
    constant c28_a : sfixed(0 downto -1) := "1U";
    constant c29_a : sfixed(0 downto -1) := "1U";
    constant c30_a : sfixed(0 downto -1) := "1U";
    constant c31_a : sfixed(1 downto -3) := "1101L";
    constant c32_a : sfixed(1 downto -3) := "1101L";
    constant c33_a : sfixed(1 downto -3) := "1101L";
    constant c34_a : sfixed(3 downto -2) := "011010";
    constant c35_a : sfixed(3 downto -2) := "011010";
    constant c36_a : sfixed(3 downto -2) := "011010";
    constant c37_a : sfixed(3 downto -2) := "011010";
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
    -- case 1: to_string of sfixed(3 downto -2)="011010" = "0110.10"
    -- body :5906-5937 TO_STRING
    chks(to_string(c1_a), "0110.10", "case 1 sfixed(3 downto -2) 011010 to_string");
    -- case 2: to_hstring of sfixed(3 downto -2)="011010" = "6.8"
    -- body :6049-6083 TO_HSTRING (+ std_logic_1164-body TO_HSTRING :1066-1100)
    chks(to_hstring(c2_a), "6.8", "case 2 sfixed(3 downto -2) 011010 to_hstring");
    -- case 3: to_ostring of sfixed(3 downto -2)="011010" = "06.4"
    -- body :6013-6047 TO_OSTRING (+ std_logic_1164-body TO_OSTRING :1039-1064)
    chks(to_ostring(c3_a), "06.4", "case 3 sfixed(3 downto -2) 011010 to_ostring");
    -- case 4: to_string of sfixed(-1 downto -3)="101" = "1.101"
    -- body :5906-5937 TO_STRING
    chks(to_string(c4_a), "1.101", "case 4 sfixed(-1 downto -3) 101 to_string");
    -- case 5: to_hstring of sfixed(-1 downto -3)="101" = "F.A"
    -- body :6049-6083 TO_HSTRING (+ std_logic_1164-body TO_HSTRING :1066-1100)
    chks(to_hstring(c5_a), "F.A", "case 5 sfixed(-1 downto -3) 101 to_hstring");
    -- case 6: to_ostring of sfixed(-1 downto -3)="101" = "7.5"
    -- body :6013-6047 TO_OSTRING (+ std_logic_1164-body TO_OSTRING :1039-1064)
    chks(to_ostring(c6_a), "7.5", "case 6 sfixed(-1 downto -3) 101 to_ostring");
    -- case 7: to_string of sfixed(7 downto 4)="1001" = "10010000.0"
    -- body :5906-5937 TO_STRING
    chks(to_string(c7_a), "10010000.0", "case 7 sfixed(7 downto 4) 1001 to_string");
    -- case 8: to_hstring of sfixed(7 downto 4)="1001" = "90.0"
    -- body :6049-6083 TO_HSTRING (+ std_logic_1164-body TO_HSTRING :1066-1100)
    chks(to_hstring(c8_a), "90.0", "case 8 sfixed(7 downto 4) 1001 to_hstring");
    -- case 9: to_ostring of sfixed(7 downto 4)="1001" = "620.0"
    -- body :6013-6047 TO_OSTRING (+ std_logic_1164-body TO_OSTRING :1039-1064)
    chks(to_ostring(c9_a), "620.0", "case 9 sfixed(7 downto 4) 1001 to_ostring");
    -- case 10: to_string of sfixed(3 downto 0)="1011" = "1011.0"
    -- body :5906-5937 TO_STRING
    chks(to_string(c10_a), "1011.0", "case 10 sfixed(3 downto 0) 1011 to_string");
    -- case 11: to_hstring of sfixed(3 downto 0)="1011" = "B.0"
    -- body :6049-6083 TO_HSTRING (+ std_logic_1164-body TO_HSTRING :1066-1100)
    chks(to_hstring(c11_a), "B.0", "case 11 sfixed(3 downto 0) 1011 to_hstring");
    -- case 12: to_ostring of sfixed(3 downto 0)="1011" = "73.0"
    -- body :6013-6047 TO_OSTRING (+ std_logic_1164-body TO_OSTRING :1039-1064)
    chks(to_ostring(c12_a), "73.0", "case 12 sfixed(3 downto 0) 1011 to_ostring");
    -- case 13: to_string of sfixed(2 downto -5)="10110101" = "101.10101"
    -- body :5906-5937 TO_STRING
    chks(to_string(c13_a), "101.10101", "case 13 sfixed(2 downto -5) 10110101 to_string");
    -- case 14: to_hstring of sfixed(2 downto -5)="10110101" = "D.A8"
    -- body :6049-6083 TO_HSTRING (+ std_logic_1164-body TO_HSTRING :1066-1100)
    chks(to_hstring(c14_a), "D.A8", "case 14 sfixed(2 downto -5) 10110101 to_hstring");
    -- case 15: to_ostring of sfixed(2 downto -5)="10110101" = "5.52"
    -- body :6013-6047 TO_OSTRING (+ std_logic_1164-body TO_OSTRING :1039-1064)
    chks(to_ostring(c15_a), "5.52", "case 15 sfixed(2 downto -5) 10110101 to_ostring");
    -- case 16: to_string of sfixed(5 downto -6)="110010100101" = "110010.100101"
    -- body :5906-5937 TO_STRING
    chks(to_string(c16_a), "110010.100101", "case 16 sfixed(5 downto -6) 110010100101 to_string");
    -- case 17: to_hstring of sfixed(5 downto -6)="110010100101" = "F2.94"
    -- body :6049-6083 TO_HSTRING (+ std_logic_1164-body TO_HSTRING :1066-1100)
    chks(to_hstring(c17_a), "F2.94", "case 17 sfixed(5 downto -6) 110010100101 to_hstring");
    -- case 18: to_ostring of sfixed(5 downto -6)="110010100101" = "62.45"
    -- body :6013-6047 TO_OSTRING (+ std_logic_1164-body TO_OSTRING :1039-1064)
    chks(to_ostring(c18_a), "62.45", "case 18 sfixed(5 downto -6) 110010100101 to_ostring");
    -- case 19: to_string of sfixed(0 downto 0)="1" = "1.0"
    -- body :5906-5937 TO_STRING
    chks(to_string(c19_a), "1.0", "case 19 sfixed(0 downto 0) 1 to_string");
    -- case 20: to_hstring of sfixed(0 downto 0)="1" = "F.0"
    -- body :6049-6083 TO_HSTRING (+ std_logic_1164-body TO_HSTRING :1066-1100)
    chks(to_hstring(c20_a), "F.0", "case 20 sfixed(0 downto 0) 1 to_hstring");
    -- case 21: to_ostring of sfixed(0 downto 0)="1" = "7.0"
    -- body :6013-6047 TO_OSTRING (+ std_logic_1164-body TO_OSTRING :1039-1064)
    chks(to_ostring(c21_a), "7.0", "case 21 sfixed(0 downto 0) 1 to_ostring");
    -- case 22: to_string of sfixed(-3 downto -3)="1" = "1.111"
    -- body :5906-5937 TO_STRING
    chks(to_string(c22_a), "1.111", "case 22 sfixed(-3 downto -3) 1 to_string");
    -- case 23: to_hstring of sfixed(-3 downto -3)="1" = "F.E"
    -- body :6049-6083 TO_HSTRING (+ std_logic_1164-body TO_HSTRING :1066-1100)
    chks(to_hstring(c23_a), "F.E", "case 23 sfixed(-3 downto -3) 1 to_hstring");
    -- case 24: to_ostring of sfixed(-3 downto -3)="1" = "7.7"
    -- body :6013-6047 TO_OSTRING (+ std_logic_1164-body TO_OSTRING :1039-1064)
    chks(to_ostring(c24_a), "7.7", "case 24 sfixed(-3 downto -3) 1 to_ostring");
    -- case 25: to_string of sfixed(3 downto -2)="01X0Z1" = "01X0.Z1"
    -- body :5906-5937 TO_STRING
    chks(to_string(c25_a), "01X0.Z1", "case 25 sfixed(3 downto -2) 01X0Z1 to_string");
    -- case 26: to_hstring of sfixed(3 downto -2)="01X0Z1" = "X.X"
    -- body :6049-6083 TO_HSTRING (+ std_logic_1164-body TO_HSTRING :1066-1100)
    chks(to_hstring(c26_a), "X.X", "case 26 sfixed(3 downto -2) 01X0Z1 to_hstring");
    -- case 27: to_ostring of sfixed(3 downto -2)="01X0Z1" = "0X.X"
    -- body :6013-6047 TO_OSTRING (+ std_logic_1164-body TO_OSTRING :1039-1064)
    chks(to_ostring(c27_a), "0X.X", "case 27 sfixed(3 downto -2) 01X0Z1 to_ostring");
    -- case 28: to_string of sfixed(0 downto -1)="1U" = "1.U"
    -- body :5906-5937 TO_STRING
    chks(to_string(c28_a), "1.U", "case 28 sfixed(0 downto -1) 1U to_string");
    -- case 29: to_hstring of sfixed(0 downto -1)="1U" = "F.X"
    -- body :6049-6083 TO_HSTRING (+ std_logic_1164-body TO_HSTRING :1066-1100)
    chks(to_hstring(c29_a), "F.X", "case 29 sfixed(0 downto -1) 1U to_hstring");
    -- case 30: to_ostring of sfixed(0 downto -1)="1U" = "7.X"
    -- body :6013-6047 TO_OSTRING (+ std_logic_1164-body TO_OSTRING :1039-1064)
    chks(to_ostring(c30_a), "7.X", "case 30 sfixed(0 downto -1) 1U to_ostring");
    -- case 31: to_string of sfixed(1 downto -3)="1101L" = "11.01L"
    -- body :5906-5937 TO_STRING
    chks(to_string(c31_a), "11.01L", "case 31 sfixed(1 downto -3) 1101L to_string");
    -- case 32: to_hstring of sfixed(1 downto -3)="1101L" = "F.4"
    -- body :6049-6083 TO_HSTRING (+ std_logic_1164-body TO_HSTRING :1066-1100)
    chks(to_hstring(c32_a), "F.4", "case 32 sfixed(1 downto -3) 1101L to_hstring");
    -- case 33: to_ostring of sfixed(1 downto -3)="1101L" = "7.2"
    -- body :6013-6047 TO_OSTRING (+ std_logic_1164-body TO_OSTRING :1039-1064)
    chks(to_ostring(c33_a), "7.2", "case 33 sfixed(1 downto -3) 1101L to_ostring");
    -- case 34: to_bstring of sfixed(3 downto -2)="011010" = "0110.10"
    -- body :5906-5937 TO_STRING
    chks(to_bstring(c34_a), "0110.10", "case 34 sfixed(3 downto -2) 011010 to_bstring");
    -- case 35: to_binary_string of sfixed(3 downto -2)="011010" = "0110.10"
    -- body :5906-5937 TO_STRING
    chks(to_binary_string(c35_a), "0110.10", "case 35 sfixed(3 downto -2) 011010 to_binary_string");
    -- case 36: to_hex_string of sfixed(3 downto -2)="011010" = "6.8"
    -- body :6049-6083 TO_HSTRING (+ std_logic_1164-body TO_HSTRING :1066-1100)
    chks(to_hex_string(c36_a), "6.8", "case 36 sfixed(3 downto -2) 011010 to_hex_string");
    -- case 37: to_octal_string of sfixed(3 downto -2)="011010" = "06.4"
    -- body :6013-6047 TO_OSTRING (+ std_logic_1164-body TO_OSTRING :1039-1064)
    chks(to_octal_string(c37_a), "06.4", "case 37 sfixed(3 downto -2) 011010 to_octal_string");
    if ok then
      report "PASS";
    end if;
    wait;
  end process;
end architecture;
