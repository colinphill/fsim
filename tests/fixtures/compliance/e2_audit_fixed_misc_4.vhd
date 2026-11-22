-- fsim: top=e2_audit_fixed_misc_4(audit) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- Package: IEEE.fixed_generic_pkg (via ieee.fixed_pkg), IEEE Std 1076-2019 G.4; audited against the vendored package body
-- (third_party/ieee-derived/2008/ieee/fixed_generic_pkg-body.vhdl). Family: SHIFT_LEFT / SHIFT_RIGHT on ufixed and
-- sfixed (body :1228-1262) with the numeric_std XSLL/XSRL/XSRA helpers (numeric_std-body :208-250). Expected values are
-- derived from the body text cited at each check, never from fsim output.
library ieee;
use ieee.std_logic_1164.all;
use ieee.fixed_pkg.all;

entity e2_audit_fixed_misc_4 is
end entity;

architecture audit of e2_audit_fixed_misc_4 is
begin
  process
    variable ok : boolean := true;
    variable bv : boolean;
    constant c1_a : ufixed(3 downto -2) := "011010";
    variable c1_r : ufixed(3 downto -2);
    variable c1_v : std_ulogic_vector(5 downto 0);
    constant c2_a : ufixed(3 downto -2) := "011010";
    variable c2_r : ufixed(3 downto -2);
    variable c2_v : std_ulogic_vector(5 downto 0);
    constant c3_a : ufixed(3 downto -2) := "011010";
    variable c3_r : ufixed(3 downto -2);
    variable c3_v : std_ulogic_vector(5 downto 0);
    constant c4_a : ufixed(3 downto -2) := "011010";
    variable c4_r : ufixed(3 downto -2);
    variable c4_v : std_ulogic_vector(5 downto 0);
    constant c5_a : ufixed(3 downto -2) := "100001";
    variable c5_r : ufixed(3 downto -2);
    variable c5_v : std_ulogic_vector(5 downto 0);
    constant c6_a : ufixed(3 downto -2) := "100001";
    variable c6_r : ufixed(3 downto -2);
    variable c6_v : std_ulogic_vector(5 downto 0);
    constant c7_a : ufixed(3 downto -2) := "100001";
    variable c7_r : ufixed(3 downto -2);
    variable c7_v : std_ulogic_vector(5 downto 0);
    constant c8_a : ufixed(3 downto -2) := "100001";
    variable c8_r : ufixed(3 downto -2);
    variable c8_v : std_ulogic_vector(5 downto 0);
    constant c9_a : ufixed(3 downto -2) := "100001";
    variable c9_r : ufixed(3 downto -2);
    variable c9_v : std_ulogic_vector(5 downto 0);
    constant c10_a : ufixed(3 downto -2) := "100001";
    variable c10_r : ufixed(3 downto -2);
    variable c10_v : std_ulogic_vector(5 downto 0);
    constant c11_a : ufixed(3 downto -2) := "100001";
    variable c11_r : ufixed(3 downto -2);
    variable c11_v : std_ulogic_vector(5 downto 0);
    constant c12_a : ufixed(3 downto -2) := "100001";
    variable c12_r : ufixed(3 downto -2);
    variable c12_v : std_ulogic_vector(5 downto 0);
    constant c13_a : ufixed(7 downto 4) := "1001";
    variable c13_r : ufixed(7 downto 4);
    variable c13_v : std_ulogic_vector(3 downto 0);
    constant c14_a : ufixed(7 downto 4) := "1001";
    variable c14_r : ufixed(7 downto 4);
    variable c14_v : std_ulogic_vector(3 downto 0);
    constant c15_a : ufixed(3 downto -2) := "1X01Z0";
    variable c15_r : ufixed(3 downto -2);
    variable c15_v : std_ulogic_vector(5 downto 0);
    constant c16_a : ufixed(3 downto -2) := "1X01Z0";
    variable c16_r : ufixed(3 downto -2);
    variable c16_v : std_ulogic_vector(5 downto 0);
    constant c17_a : ufixed(3 downto -2) := "011010";
    variable c17_r : ufixed(3 downto -2);
    variable c17_v : std_ulogic_vector(5 downto 0);
    variable c17_n : natural := 2;
    constant c18_a : ufixed(3 downto -2) := "100001";
    variable c18_r : ufixed(3 downto -2);
    variable c18_v : std_ulogic_vector(5 downto 0);
    variable c18_n : natural := 4;
    constant c19_a : sfixed(3 downto 0) := "1010";
    variable c19_r : sfixed(3 downto 0);
    variable c19_v : std_ulogic_vector(3 downto 0);
    constant c20_a : sfixed(3 downto 0) := "1010";
    variable c20_r : sfixed(3 downto 0);
    variable c20_v : std_ulogic_vector(3 downto 0);
    constant c21_a : sfixed(3 downto 0) := "1010";
    variable c21_r : sfixed(3 downto 0);
    variable c21_v : std_ulogic_vector(3 downto 0);
    constant c22_a : sfixed(3 downto 0) := "1010";
    variable c22_r : sfixed(3 downto 0);
    variable c22_v : std_ulogic_vector(3 downto 0);
    constant c23_a : sfixed(3 downto 0) := "1010";
    variable c23_r : sfixed(3 downto 0);
    variable c23_v : std_ulogic_vector(3 downto 0);
    constant c24_a : sfixed(3 downto 0) := "1010";
    variable c24_r : sfixed(3 downto 0);
    variable c24_v : std_ulogic_vector(3 downto 0);
    constant c25_a : sfixed(3 downto 0) := "1010";
    variable c25_r : sfixed(3 downto 0);
    variable c25_v : std_ulogic_vector(3 downto 0);
    constant c26_a : sfixed(3 downto 0) := "1010";
    variable c26_r : sfixed(3 downto 0);
    variable c26_v : std_ulogic_vector(3 downto 0);
    constant c27_a : sfixed(3 downto 0) := "1010";
    variable c27_r : sfixed(3 downto 0);
    variable c27_v : std_ulogic_vector(3 downto 0);
    constant c28_a : sfixed(3 downto 0) := "1010";
    variable c28_r : sfixed(3 downto 0);
    variable c28_v : std_ulogic_vector(3 downto 0);
    constant c29_a : sfixed(3 downto 0) := "0110";
    variable c29_r : sfixed(3 downto 0);
    variable c29_v : std_ulogic_vector(3 downto 0);
    constant c30_a : sfixed(3 downto 0) := "0110";
    variable c30_r : sfixed(3 downto 0);
    variable c30_v : std_ulogic_vector(3 downto 0);
    constant c31_a : sfixed(3 downto 0) := "0110";
    variable c31_r : sfixed(3 downto 0);
    variable c31_v : std_ulogic_vector(3 downto 0);
    constant c32_a : sfixed(3 downto -2) := "100110";
    variable c32_r : sfixed(3 downto -2);
    variable c32_v : std_ulogic_vector(5 downto 0);
    constant c33_a : sfixed(3 downto -2) := "100110";
    variable c33_r : sfixed(3 downto -2);
    variable c33_v : std_ulogic_vector(5 downto 0);
    constant c34_a : sfixed(3 downto -2) := "X10Z01";
    variable c34_r : sfixed(3 downto -2);
    variable c34_v : std_ulogic_vector(5 downto 0);
    constant c35_a : sfixed(3 downto -2) := "1X01Z0";
    variable c35_r : sfixed(3 downto -2);
    variable c35_v : std_ulogic_vector(5 downto 0);
    constant c36_a : sfixed(3 downto -2) := "1X01Z0";
    variable c36_r : sfixed(3 downto -2);
    variable c36_v : std_ulogic_vector(5 downto 0);
    constant c37_a : sfixed(0 downto 0) := "1";
    variable c37_r : sfixed(0 downto 0);
    variable c37_v : std_ulogic_vector(0 downto 0);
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
    -- case 1: shift_left ufixed(3 downto -2) '011010' by 0
    -- body :1228-1235 (ufixed) / :1246-1253 (sfixed): SHIFT_LEFT = ARG sla COUNT; ufixed sla (:1119-1130) = numeric_std sll; sfixed sla (:1193-1208) COUNT>0 -> sll
    -- numeric_std-body XSLL :208-219 (COUNT > length-1 gives all zeros)
    c1_r := shift_left(c1_a, 0);
    c1_v(5) := c1_r(3); c1_v(4) := c1_r(2); c1_v(3) := c1_r(1); c1_v(2) := c1_r(0); c1_v(1) := c1_r(-1); c1_v(0) := c1_r(-2);
    chkv(c1_v, "011010", "case 1 shift_left ufixed(3 downto -2) '011010' by 0");
    -- case 2: shift_left ufixed(3 downto -2) '011010' by 1
    -- body :1228-1235 (ufixed) / :1246-1253 (sfixed): SHIFT_LEFT = ARG sla COUNT; ufixed sla (:1119-1130) = numeric_std sll; sfixed sla (:1193-1208) COUNT>0 -> sll
    -- numeric_std-body XSLL :208-219 (COUNT > length-1 gives all zeros)
    c2_r := shift_left(c2_a, 1);
    c2_v(5) := c2_r(3); c2_v(4) := c2_r(2); c2_v(3) := c2_r(1); c2_v(2) := c2_r(0); c2_v(1) := c2_r(-1); c2_v(0) := c2_r(-2);
    chkv(c2_v, "110100", "case 2 shift_left ufixed(3 downto -2) '011010' by 1");
    -- case 3: shift_left ufixed(3 downto -2) '011010' by 2
    -- body :1228-1235 (ufixed) / :1246-1253 (sfixed): SHIFT_LEFT = ARG sla COUNT; ufixed sla (:1119-1130) = numeric_std sll; sfixed sla (:1193-1208) COUNT>0 -> sll
    -- numeric_std-body XSLL :208-219 (COUNT > length-1 gives all zeros)
    c3_r := shift_left(c3_a, 2);
    c3_v(5) := c3_r(3); c3_v(4) := c3_r(2); c3_v(3) := c3_r(1); c3_v(2) := c3_r(0); c3_v(1) := c3_r(-1); c3_v(0) := c3_r(-2);
    chkv(c3_v, "101000", "case 3 shift_left ufixed(3 downto -2) '011010' by 2");
    -- case 4: shift_left ufixed(3 downto -2) '011010' by 5
    -- body :1228-1235 (ufixed) / :1246-1253 (sfixed): SHIFT_LEFT = ARG sla COUNT; ufixed sla (:1119-1130) = numeric_std sll; sfixed sla (:1193-1208) COUNT>0 -> sll
    -- numeric_std-body XSLL :208-219 (COUNT > length-1 gives all zeros)
    c4_r := shift_left(c4_a, 5);
    c4_v(5) := c4_r(3); c4_v(4) := c4_r(2); c4_v(3) := c4_r(1); c4_v(2) := c4_r(0); c4_v(1) := c4_r(-1); c4_v(0) := c4_r(-2);
    chkv(c4_v, "000000", "case 4 shift_left ufixed(3 downto -2) '011010' by 5");
    -- case 5: shift_left ufixed '100001' by 5
    -- body :1228-1235 (ufixed) / :1246-1253 (sfixed): SHIFT_LEFT = ARG sla COUNT; ufixed sla (:1119-1130) = numeric_std sll; sfixed sla (:1193-1208) COUNT>0 -> sll
    -- numeric_std-body XSLL :208-219 (COUNT > length-1 gives all zeros)
    c5_r := shift_left(c5_a, 5);
    c5_v(5) := c5_r(3); c5_v(4) := c5_r(2); c5_v(3) := c5_r(1); c5_v(2) := c5_r(0); c5_v(1) := c5_r(-1); c5_v(0) := c5_r(-2);
    chkv(c5_v, "100000", "case 5 shift_left ufixed '100001' by 5");
    -- case 6: shift_left ufixed '100001' by 6
    -- body :1228-1235 (ufixed) / :1246-1253 (sfixed): SHIFT_LEFT = ARG sla COUNT; ufixed sla (:1119-1130) = numeric_std sll; sfixed sla (:1193-1208) COUNT>0 -> sll
    -- numeric_std-body XSLL :208-219 (COUNT > length-1 gives all zeros)
    c6_r := shift_left(c6_a, 6);
    c6_v(5) := c6_r(3); c6_v(4) := c6_r(2); c6_v(3) := c6_r(1); c6_v(2) := c6_r(0); c6_v(1) := c6_r(-1); c6_v(0) := c6_r(-2);
    chkv(c6_v, "000000", "case 6 shift_left ufixed '100001' by 6");
    -- case 7: shift_left ufixed '100001' by 9
    -- body :1228-1235 (ufixed) / :1246-1253 (sfixed): SHIFT_LEFT = ARG sla COUNT; ufixed sla (:1119-1130) = numeric_std sll; sfixed sla (:1193-1208) COUNT>0 -> sll
    -- numeric_std-body XSLL :208-219 (COUNT > length-1 gives all zeros)
    c7_r := shift_left(c7_a, 9);
    c7_v(5) := c7_r(3); c7_v(4) := c7_r(2); c7_v(3) := c7_r(1); c7_v(2) := c7_r(0); c7_v(1) := c7_r(-1); c7_v(0) := c7_r(-2);
    chkv(c7_v, "000000", "case 7 shift_left ufixed '100001' by 9");
    -- case 8: shift_right ufixed '100001' by 0
    -- body :1237-1244: SHIFT_RIGHT (ufixed) = ARG sra COUNT; ufixed sra (:1132-1143) = unsigned srl (zero fill)
    -- numeric_std-body XSRL :221-232
    c8_r := shift_right(c8_a, 0);
    c8_v(5) := c8_r(3); c8_v(4) := c8_r(2); c8_v(3) := c8_r(1); c8_v(2) := c8_r(0); c8_v(1) := c8_r(-1); c8_v(0) := c8_r(-2);
    chkv(c8_v, "100001", "case 8 shift_right ufixed '100001' by 0");
    -- case 9: shift_right ufixed '100001' by 1
    -- body :1237-1244: SHIFT_RIGHT (ufixed) = ARG sra COUNT; ufixed sra (:1132-1143) = unsigned srl (zero fill)
    -- numeric_std-body XSRL :221-232
    c9_r := shift_right(c9_a, 1);
    c9_v(5) := c9_r(3); c9_v(4) := c9_r(2); c9_v(3) := c9_r(1); c9_v(2) := c9_r(0); c9_v(1) := c9_r(-1); c9_v(0) := c9_r(-2);
    chkv(c9_v, "010000", "case 9 shift_right ufixed '100001' by 1");
    -- case 10: shift_right ufixed '100001' by 5
    -- body :1237-1244: SHIFT_RIGHT (ufixed) = ARG sra COUNT; ufixed sra (:1132-1143) = unsigned srl (zero fill)
    -- numeric_std-body XSRL :221-232
    c10_r := shift_right(c10_a, 5);
    c10_v(5) := c10_r(3); c10_v(4) := c10_r(2); c10_v(3) := c10_r(1); c10_v(2) := c10_r(0); c10_v(1) := c10_r(-1); c10_v(0) := c10_r(-2);
    chkv(c10_v, "000001", "case 10 shift_right ufixed '100001' by 5");
    -- case 11: shift_right ufixed '100001' by 6
    -- body :1237-1244: SHIFT_RIGHT (ufixed) = ARG sra COUNT; ufixed sra (:1132-1143) = unsigned srl (zero fill)
    -- numeric_std-body XSRL :221-232
    c11_r := shift_right(c11_a, 6);
    c11_v(5) := c11_r(3); c11_v(4) := c11_r(2); c11_v(3) := c11_r(1); c11_v(2) := c11_r(0); c11_v(1) := c11_r(-1); c11_v(0) := c11_r(-2);
    chkv(c11_v, "000000", "case 11 shift_right ufixed '100001' by 6");
    -- case 12: shift_right ufixed '100001' by 40
    -- body :1237-1244: SHIFT_RIGHT (ufixed) = ARG sra COUNT; ufixed sra (:1132-1143) = unsigned srl (zero fill)
    -- numeric_std-body XSRL :221-232
    c12_r := shift_right(c12_a, 40);
    c12_v(5) := c12_r(3); c12_v(4) := c12_r(2); c12_v(3) := c12_r(1); c12_v(2) := c12_r(0); c12_v(1) := c12_r(-1); c12_v(0) := c12_r(-2);
    chkv(c12_v, "000000", "case 12 shift_right ufixed '100001' by 40");
    -- case 13: shift_left ufixed(7 downto 4) positive low index
    -- body :1228-1235 (ufixed) / :1246-1253 (sfixed): SHIFT_LEFT = ARG sla COUNT; ufixed sla (:1119-1130) = numeric_std sll; sfixed sla (:1193-1208) COUNT>0 -> sll
    -- result keeps ARG range (7 downto 4): "1001" sll 1 = "0010"
    c13_r := shift_left(c13_a, 1);
    c13_v(3) := c13_r(7); c13_v(2) := c13_r(6); c13_v(1) := c13_r(5); c13_v(0) := c13_r(4);
    chkv(c13_v, "0010", "case 13 shift_left ufixed(7 downto 4) positive low index");
    -- case 14: shift_right ufixed(7 downto 4) positive low index
    -- body :1237-1244: SHIFT_RIGHT (ufixed) = ARG sra COUNT; ufixed sra (:1132-1143) = unsigned srl (zero fill)
    -- "1001" srl 2 = "0010"
    c14_r := shift_right(c14_a, 2);
    c14_v(3) := c14_r(7); c14_v(2) := c14_r(6); c14_v(1) := c14_r(5); c14_v(0) := c14_r(4);
    chkv(c14_v, "0010", "case 14 shift_right ufixed(7 downto 4) positive low index");
    -- case 15: shift_left ufixed metavalues
    -- body :1228-1235 (ufixed) / :1246-1253 (sfixed): SHIFT_LEFT = ARG sla COUNT; ufixed sla (:1119-1130) = numeric_std sll; sfixed sla (:1193-1208) COUNT>0 -> sll
    -- metavalues move with their bit: "1X01Z0" sll 1 = "X01Z00"
    c15_r := shift_left(c15_a, 1);
    c15_v(5) := c15_r(3); c15_v(4) := c15_r(2); c15_v(3) := c15_r(1); c15_v(2) := c15_r(0); c15_v(1) := c15_r(-1); c15_v(0) := c15_r(-2);
    chkv(c15_v, "X01Z00", "case 15 shift_left ufixed metavalues");
    -- case 16: shift_right ufixed metavalues
    -- body :1237-1244: SHIFT_RIGHT (ufixed) = ARG sra COUNT; ufixed sra (:1132-1143) = unsigned srl (zero fill)
    -- "1X01Z0" srl 1 = "01X01Z"
    c16_r := shift_right(c16_a, 1);
    c16_v(5) := c16_r(3); c16_v(4) := c16_r(2); c16_v(3) := c16_r(1); c16_v(2) := c16_r(0); c16_v(1) := c16_r(-1); c16_v(0) := c16_r(-2);
    chkv(c16_v, "01X01Z", "case 16 shift_right ufixed metavalues");
    -- case 17: shift_left ufixed dynamic count
    -- body :1228-1235 (ufixed) / :1246-1253 (sfixed): SHIFT_LEFT = ARG sla COUNT; ufixed sla (:1119-1130) = numeric_std sll; sfixed sla (:1193-1208) COUNT>0 -> sll
    -- numeric_std-body XSLL :208-219 (COUNT > length-1 gives all zeros)
    -- count variable = 2
    c17_r := shift_left(c17_a, c17_n);
    c17_v(5) := c17_r(3); c17_v(4) := c17_r(2); c17_v(3) := c17_r(1); c17_v(2) := c17_r(0); c17_v(1) := c17_r(-1); c17_v(0) := c17_r(-2);
    chkv(c17_v, "101000", "case 17 shift_left ufixed dynamic count");
    -- case 18: shift_right ufixed dynamic count
    -- body :1237-1244: SHIFT_RIGHT (ufixed) = ARG sra COUNT; ufixed sra (:1132-1143) = unsigned srl (zero fill)
    -- numeric_std-body XSRL :221-232
    -- count variable = 4
    c18_r := shift_right(c18_a, c18_n);
    c18_v(5) := c18_r(3); c18_v(4) := c18_r(2); c18_v(3) := c18_r(1); c18_v(2) := c18_r(0); c18_v(1) := c18_r(-1); c18_v(0) := c18_r(-2);
    chkv(c18_v, "000010", "case 18 shift_right ufixed dynamic count");
    -- case 19: shift_left sfixed(3 downto 0) '1010' by 0
    -- body :1228-1235 (ufixed) / :1246-1253 (sfixed): SHIFT_LEFT = ARG sla COUNT; ufixed sla (:1119-1130) = numeric_std sll; sfixed sla (:1193-1208) COUNT>0 -> sll
    -- numeric_std-body XSLL :208-219 (COUNT > length-1 gives all zeros)
    c19_r := shift_left(c19_a, 0);
    c19_v(3) := c19_r(3); c19_v(2) := c19_r(2); c19_v(1) := c19_r(1); c19_v(0) := c19_r(0);
    chkv(c19_v, "1010", "case 19 shift_left sfixed(3 downto 0) '1010' by 0");
    -- case 20: shift_left sfixed(3 downto 0) '1010' by 1
    -- body :1228-1235 (ufixed) / :1246-1253 (sfixed): SHIFT_LEFT = ARG sla COUNT; ufixed sla (:1119-1130) = numeric_std sll; sfixed sla (:1193-1208) COUNT>0 -> sll
    -- numeric_std-body XSLL :208-219 (COUNT > length-1 gives all zeros)
    c20_r := shift_left(c20_a, 1);
    c20_v(3) := c20_r(3); c20_v(2) := c20_r(2); c20_v(1) := c20_r(1); c20_v(0) := c20_r(0);
    chkv(c20_v, "0100", "case 20 shift_left sfixed(3 downto 0) '1010' by 1");
    -- case 21: shift_left sfixed(3 downto 0) '1010' by 3
    -- body :1228-1235 (ufixed) / :1246-1253 (sfixed): SHIFT_LEFT = ARG sla COUNT; ufixed sla (:1119-1130) = numeric_std sll; sfixed sla (:1193-1208) COUNT>0 -> sll
    -- numeric_std-body XSLL :208-219 (COUNT > length-1 gives all zeros)
    c21_r := shift_left(c21_a, 3);
    c21_v(3) := c21_r(3); c21_v(2) := c21_r(2); c21_v(1) := c21_r(1); c21_v(0) := c21_r(0);
    chkv(c21_v, "0000", "case 21 shift_left sfixed(3 downto 0) '1010' by 3");
    -- case 22: shift_left sfixed(3 downto 0) '1010' by 4
    -- body :1228-1235 (ufixed) / :1246-1253 (sfixed): SHIFT_LEFT = ARG sla COUNT; ufixed sla (:1119-1130) = numeric_std sll; sfixed sla (:1193-1208) COUNT>0 -> sll
    -- numeric_std-body XSLL :208-219 (COUNT > length-1 gives all zeros)
    c22_r := shift_left(c22_a, 4);
    c22_v(3) := c22_r(3); c22_v(2) := c22_r(2); c22_v(1) := c22_r(1); c22_v(0) := c22_r(0);
    chkv(c22_v, "0000", "case 22 shift_left sfixed(3 downto 0) '1010' by 4");
    -- case 23: shift_right sfixed '1010' by 0
    -- body :1255-1262: SHIFT_RIGHT (sfixed) = ARG sra COUNT; sfixed sra (:1210-1225) COUNT>0 -> numeric_std sra = XSRA (sign fill)
    -- numeric_std-body XSRA :234-250 (fills with ARG(left) even when it is a metavalue; COUNT > length-1 acts as length-1)
    -- "1010" is negative: sign bit fills
    c23_r := shift_right(c23_a, 0);
    c23_v(3) := c23_r(3); c23_v(2) := c23_r(2); c23_v(1) := c23_r(1); c23_v(0) := c23_r(0);
    chkv(c23_v, "1010", "case 23 shift_right sfixed '1010' by 0");
    -- case 24: shift_right sfixed '1010' by 1
    -- body :1255-1262: SHIFT_RIGHT (sfixed) = ARG sra COUNT; sfixed sra (:1210-1225) COUNT>0 -> numeric_std sra = XSRA (sign fill)
    -- numeric_std-body XSRA :234-250 (fills with ARG(left) even when it is a metavalue; COUNT > length-1 acts as length-1)
    -- "1010" is negative: sign bit fills
    c24_r := shift_right(c24_a, 1);
    c24_v(3) := c24_r(3); c24_v(2) := c24_r(2); c24_v(1) := c24_r(1); c24_v(0) := c24_r(0);
    chkv(c24_v, "1101", "case 24 shift_right sfixed '1010' by 1");
    -- case 25: shift_right sfixed '1010' by 2
    -- body :1255-1262: SHIFT_RIGHT (sfixed) = ARG sra COUNT; sfixed sra (:1210-1225) COUNT>0 -> numeric_std sra = XSRA (sign fill)
    -- numeric_std-body XSRA :234-250 (fills with ARG(left) even when it is a metavalue; COUNT > length-1 acts as length-1)
    -- "1010" is negative: sign bit fills
    c25_r := shift_right(c25_a, 2);
    c25_v(3) := c25_r(3); c25_v(2) := c25_r(2); c25_v(1) := c25_r(1); c25_v(0) := c25_r(0);
    chkv(c25_v, "1110", "case 25 shift_right sfixed '1010' by 2");
    -- case 26: shift_right sfixed '1010' by 3
    -- body :1255-1262: SHIFT_RIGHT (sfixed) = ARG sra COUNT; sfixed sra (:1210-1225) COUNT>0 -> numeric_std sra = XSRA (sign fill)
    -- numeric_std-body XSRA :234-250 (fills with ARG(left) even when it is a metavalue; COUNT > length-1 acts as length-1)
    -- "1010" is negative: sign bit fills
    c26_r := shift_right(c26_a, 3);
    c26_v(3) := c26_r(3); c26_v(2) := c26_r(2); c26_v(1) := c26_r(1); c26_v(0) := c26_r(0);
    chkv(c26_v, "1111", "case 26 shift_right sfixed '1010' by 3");
    -- case 27: shift_right sfixed '1010' by 4
    -- body :1255-1262: SHIFT_RIGHT (sfixed) = ARG sra COUNT; sfixed sra (:1210-1225) COUNT>0 -> numeric_std sra = XSRA (sign fill)
    -- numeric_std-body XSRA :234-250 (fills with ARG(left) even when it is a metavalue; COUNT > length-1 acts as length-1)
    -- "1010" is negative: sign bit fills
    c27_r := shift_right(c27_a, 4);
    c27_v(3) := c27_r(3); c27_v(2) := c27_r(2); c27_v(1) := c27_r(1); c27_v(0) := c27_r(0);
    chkv(c27_v, "1111", "case 27 shift_right sfixed '1010' by 4");
    -- case 28: shift_right sfixed '1010' by 10
    -- body :1255-1262: SHIFT_RIGHT (sfixed) = ARG sra COUNT; sfixed sra (:1210-1225) COUNT>0 -> numeric_std sra = XSRA (sign fill)
    -- numeric_std-body XSRA :234-250 (fills with ARG(left) even when it is a metavalue; COUNT > length-1 acts as length-1)
    -- "1010" is negative: sign bit fills
    c28_r := shift_right(c28_a, 10);
    c28_v(3) := c28_r(3); c28_v(2) := c28_r(2); c28_v(1) := c28_r(1); c28_v(0) := c28_r(0);
    chkv(c28_v, "1111", "case 28 shift_right sfixed '1010' by 10");
    -- case 29: shift_right sfixed '0110' by 1
    -- body :1255-1262: SHIFT_RIGHT (sfixed) = ARG sra COUNT; sfixed sra (:1210-1225) COUNT>0 -> numeric_std sra = XSRA (sign fill)
    -- numeric_std-body XSRA :234-250 (fills with ARG(left) even when it is a metavalue; COUNT > length-1 acts as length-1)
    c29_r := shift_right(c29_a, 1);
    c29_v(3) := c29_r(3); c29_v(2) := c29_r(2); c29_v(1) := c29_r(1); c29_v(0) := c29_r(0);
    chkv(c29_v, "0011", "case 29 shift_right sfixed '0110' by 1");
    -- case 30: shift_right sfixed '0110' by 4
    -- body :1255-1262: SHIFT_RIGHT (sfixed) = ARG sra COUNT; sfixed sra (:1210-1225) COUNT>0 -> numeric_std sra = XSRA (sign fill)
    -- numeric_std-body XSRA :234-250 (fills with ARG(left) even when it is a metavalue; COUNT > length-1 acts as length-1)
    c30_r := shift_right(c30_a, 4);
    c30_v(3) := c30_r(3); c30_v(2) := c30_r(2); c30_v(1) := c30_r(1); c30_v(0) := c30_r(0);
    chkv(c30_v, "0000", "case 30 shift_right sfixed '0110' by 4");
    -- case 31: shift_right sfixed '0110' by 0
    -- body :1255-1262: SHIFT_RIGHT (sfixed) = ARG sra COUNT; sfixed sra (:1210-1225) COUNT>0 -> numeric_std sra = XSRA (sign fill)
    -- numeric_std-body XSRA :234-250 (fills with ARG(left) even when it is a metavalue; COUNT > length-1 acts as length-1)
    c31_r := shift_right(c31_a, 0);
    c31_v(3) := c31_r(3); c31_v(2) := c31_r(2); c31_v(1) := c31_r(1); c31_v(0) := c31_r(0);
    chkv(c31_v, "0110", "case 31 shift_right sfixed '0110' by 0");
    -- case 32: shift_left sfixed(3 downto -2) '100110' by 2
    -- body :1228-1235 (ufixed) / :1246-1253 (sfixed): SHIFT_LEFT = ARG sla COUNT; ufixed sla (:1119-1130) = numeric_std sll; sfixed sla (:1193-1208) COUNT>0 -> sll
    -- numeric_std-body XSLL :208-219 (COUNT > length-1 gives all zeros)
    c32_r := shift_left(c32_a, 2);
    c32_v(5) := c32_r(3); c32_v(4) := c32_r(2); c32_v(3) := c32_r(1); c32_v(2) := c32_r(0); c32_v(1) := c32_r(-1); c32_v(0) := c32_r(-2);
    chkv(c32_v, "011000", "case 32 shift_left sfixed(3 downto -2) '100110' by 2");
    -- case 33: shift_right sfixed(3 downto -2) '100110' by 2
    -- body :1255-1262: SHIFT_RIGHT (sfixed) = ARG sra COUNT; sfixed sra (:1210-1225) COUNT>0 -> numeric_std sra = XSRA (sign fill)
    -- numeric_std-body XSRA :234-250 (fills with ARG(left) even when it is a metavalue; COUNT > length-1 acts as length-1)
    c33_r := shift_right(c33_a, 2);
    c33_v(5) := c33_r(3); c33_v(4) := c33_r(2); c33_v(3) := c33_r(1); c33_v(2) := c33_r(0); c33_v(1) := c33_r(-1); c33_v(0) := c33_r(-2);
    chkv(c33_v, "111001", "case 33 shift_right sfixed(3 downto -2) '100110' by 2");
    -- case 34: shift_right sfixed sign metavalue X fills X
    -- body :1255-1262: SHIFT_RIGHT (sfixed) = ARG sra COUNT; sfixed sra (:1210-1225) COUNT>0 -> numeric_std sra = XSRA (sign fill)
    -- numeric_std-body XSRA :234-250 (fills with ARG(left) even when it is a metavalue; COUNT > length-1 acts as length-1)
    c34_r := shift_right(c34_a, 2);
    c34_v(5) := c34_r(3); c34_v(4) := c34_r(2); c34_v(3) := c34_r(1); c34_v(2) := c34_r(0); c34_v(1) := c34_r(-1); c34_v(0) := c34_r(-2);
    chkv(c34_v, "XXX10Z", "case 34 shift_right sfixed sign metavalue X fills X");
    -- case 35: shift_right sfixed metavalue in body
    -- body :1255-1262: SHIFT_RIGHT (sfixed) = ARG sra COUNT; sfixed sra (:1210-1225) COUNT>0 -> numeric_std sra = XSRA (sign fill)
    -- numeric_std-body XSRA :234-250 (fills with ARG(left) even when it is a metavalue; COUNT > length-1 acts as length-1)
    c35_r := shift_right(c35_a, 1);
    c35_v(5) := c35_r(3); c35_v(4) := c35_r(2); c35_v(3) := c35_r(1); c35_v(2) := c35_r(0); c35_v(1) := c35_r(-1); c35_v(0) := c35_r(-2);
    chkv(c35_v, "11X01Z", "case 35 shift_right sfixed metavalue in body");
    -- case 36: shift_left sfixed metavalue
    -- body :1228-1235 (ufixed) / :1246-1253 (sfixed): SHIFT_LEFT = ARG sla COUNT; ufixed sla (:1119-1130) = numeric_std sll; sfixed sla (:1193-1208) COUNT>0 -> sll
    -- numeric_std-body XSLL :208-219 (COUNT > length-1 gives all zeros)
    c36_r := shift_left(c36_a, 3);
    c36_v(5) := c36_r(3); c36_v(4) := c36_r(2); c36_v(3) := c36_r(1); c36_v(2) := c36_r(0); c36_v(1) := c36_r(-1); c36_v(0) := c36_r(-2);
    chkv(c36_v, "1Z0000", "case 36 shift_left sfixed metavalue");
    -- case 37: shift_right sfixed one bit
    -- body :1255-1262: SHIFT_RIGHT (sfixed) = ARG sra COUNT; sfixed sra (:1210-1225) COUNT>0 -> numeric_std sra = XSRA (sign fill)
    -- XSRA returns ARG when ARG'length <= 1 (:241)
    c37_r := shift_right(c37_a, 1);
    c37_v(0) := c37_r(0);
    chkv(c37_v, "1", "case 37 shift_right sfixed one bit");
    if ok then
      report "PASS";
    end if;
    wait;
  end process;
end architecture;
