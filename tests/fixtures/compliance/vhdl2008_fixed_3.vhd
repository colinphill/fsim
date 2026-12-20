-- fsim: top=e2_audit_fixed_misc_4(audit) top=e2_audit_fixed_misc_5(audit) top=e2_audit_fixed_misc_6(audit) top=e2_audit_fixed_misc_7(audit) top=e2_audit_fixed_misc_8(audit) top=e2_audit_fixed_misc_9(audit) top=e3_fixed_local_instance(test) top=vhdl_fixed_relation_widths_20261025(test) top=vhdl_fixed_to_slv(sim) top=vhdl_fixed_wrap_runtime_conversion_20261128(sim) top=be_r5_vhdl_float_to_vector(a) top=e2_audit_float_1(t) top=e2_audit_float_10(t) top=e2_audit_float_11(t) top=e2_audit_float_12(t) top=e2_audit_float_14(t) top=e2_audit_float_15(t) top=e2_audit_float_16(t) top=e2_audit_float_17(t) top=e2_audit_float_18(t) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- Topic file: 20 self-checking designs, each run as its own top (run_compliance.cmake).

-- ==== e2_audit_fixed_misc_4 ====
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


-- ==== e2_audit_fixed_misc_5 ====
-- Package: IEEE.fixed_generic_pkg (via ieee.fixed_pkg), IEEE Std 1076-2019 G.4; audited against the vendored package body
-- (third_party/ieee-derived/2008/ieee/fixed_generic_pkg-body.vhdl). Family: the shift and rotate operators sll srl rol ror sla sra
-- on ufixed and sfixed (body :1071-1225) with numeric_std helpers. Expected values are derived from the body text cited at each check,
-- ufixed operands only. never from fsim output.
library ieee;
use ieee.std_logic_1164.all;
use ieee.fixed_pkg.all;

entity e2_audit_fixed_misc_5 is
end entity;

architecture audit of e2_audit_fixed_misc_5 is
begin
  process
    variable ok : boolean := true;
    variable bv : boolean;
    constant c1_a : ufixed(3 downto -2) := "100110";
    variable c1_r : ufixed(3 downto -2);
    variable c1_v : std_ulogic_vector(5 downto 0);
    constant c2_a : ufixed(3 downto -2) := "100110";
    variable c2_r : ufixed(3 downto -2);
    variable c2_v : std_ulogic_vector(5 downto 0);
    constant c3_a : ufixed(3 downto -2) := "100110";
    variable c3_r : ufixed(3 downto -2);
    variable c3_v : std_ulogic_vector(5 downto 0);
    constant c4_a : ufixed(3 downto -2) := "100110";
    variable c4_r : ufixed(3 downto -2);
    variable c4_v : std_ulogic_vector(5 downto 0);
    constant c5_a : ufixed(3 downto -2) := "100110";
    variable c5_r : ufixed(3 downto -2);
    variable c5_v : std_ulogic_vector(5 downto 0);
    constant c6_a : ufixed(3 downto -2) := "100110";
    variable c6_r : ufixed(3 downto -2);
    variable c6_v : std_ulogic_vector(5 downto 0);
    constant c7_a : ufixed(3 downto -2) := "100110";
    variable c7_r : ufixed(3 downto -2);
    variable c7_v : std_ulogic_vector(5 downto 0);
    constant c8_a : ufixed(3 downto -2) := "100110";
    variable c8_r : ufixed(3 downto -2);
    variable c8_v : std_ulogic_vector(5 downto 0);
    constant c9_a : ufixed(3 downto -2) := "100110";
    variable c9_r : ufixed(3 downto -2);
    variable c9_v : std_ulogic_vector(5 downto 0);
    constant c10_a : ufixed(3 downto -2) := "100110";
    variable c10_r : ufixed(3 downto -2);
    variable c10_v : std_ulogic_vector(5 downto 0);
    constant c11_a : ufixed(3 downto -2) := "100110";
    variable c11_r : ufixed(3 downto -2);
    variable c11_v : std_ulogic_vector(5 downto 0);
    constant c12_a : ufixed(3 downto -2) := "100110";
    variable c12_r : ufixed(3 downto -2);
    variable c12_v : std_ulogic_vector(5 downto 0);
    constant c13_a : ufixed(3 downto -2) := "100110";
    variable c13_r : ufixed(3 downto -2);
    variable c13_v : std_ulogic_vector(5 downto 0);
    constant c14_a : ufixed(3 downto -2) := "100110";
    variable c14_r : ufixed(3 downto -2);
    variable c14_v : std_ulogic_vector(5 downto 0);
    constant c15_a : ufixed(3 downto -2) := "100110";
    variable c15_r : ufixed(3 downto -2);
    variable c15_v : std_ulogic_vector(5 downto 0);
    constant c16_a : ufixed(3 downto -2) := "100110";
    variable c16_r : ufixed(3 downto -2);
    variable c16_v : std_ulogic_vector(5 downto 0);
    constant c17_a : ufixed(3 downto -2) := "100110";
    variable c17_r : ufixed(3 downto -2);
    variable c17_v : std_ulogic_vector(5 downto 0);
    constant c18_a : ufixed(3 downto -2) := "100110";
    variable c18_r : ufixed(3 downto -2);
    variable c18_v : std_ulogic_vector(5 downto 0);
    constant c19_a : ufixed(3 downto -2) := "1X01Z0";
    variable c19_r : ufixed(3 downto -2);
    variable c19_v : std_ulogic_vector(5 downto 0);
    constant c20_a : ufixed(3 downto -2) := "1X01Z0";
    variable c20_r : ufixed(3 downto -2);
    variable c20_v : std_ulogic_vector(5 downto 0);
    constant c21_a : ufixed(3 downto -2) := "1X01Z0";
    variable c21_r : ufixed(3 downto -2);
    variable c21_v : std_ulogic_vector(5 downto 0);
    constant c22_a : ufixed(7 downto 4) := "1001";
    variable c22_r : ufixed(7 downto 4);
    variable c22_v : std_ulogic_vector(3 downto 0);
    constant c42_a : ufixed(3 downto -2) := "100111";
    variable c42_r : ufixed(3 downto -2);
    variable c42_v : std_ulogic_vector(5 downto 0);
    constant c43_a : ufixed(3 downto -2) := "100111";
    variable c43_r : ufixed(3 downto -2);
    variable c43_v : std_ulogic_vector(5 downto 0);
    constant c44_a : ufixed(3 downto -2) := "100111";
    variable c44_r : ufixed(3 downto -2);
    variable c44_v : std_ulogic_vector(5 downto 0);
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
    -- case 1: ufixed sll 2
    -- body :1071-1143 (ufixed sll/srl/rol/ror/sla/sra): to_uns, numeric_std operator, to_fixed
    -- numeric_std-body "sll" :2862-2870, "srl" :2892-2900, "rol" :2918-2929, "ror" :2950-2960 (negative COUNT reverses direction), XROL/XROR :252-282 (COUNT mod length)
    -- sll 2: SHIFT_LEFT -> "100110" shifted left 2 = "011000"
    c1_r := c1_a sll 2;
    c1_v(5) := c1_r(3); c1_v(4) := c1_r(2); c1_v(3) := c1_r(1); c1_v(2) := c1_r(0); c1_v(1) := c1_r(-1); c1_v(0) := c1_r(-2);
    chkv(c1_v, "011000", "case 1 ufixed sll 2");
    -- case 2: ufixed sll -2
    -- body :1071-1143 (ufixed sll/srl/rol/ror/sla/sra): to_uns, numeric_std operator, to_fixed
    -- numeric_std-body "sll" :2862-2870, "srl" :2892-2900, "rol" :2918-2929, "ror" :2950-2960 (negative COUNT reverses direction), XROL/XROR :252-282 (COUNT mod length)
    -- sll -2 = SHIFT_RIGHT 2 = "001001"
    c2_r := c2_a sll (-2);
    c2_v(5) := c2_r(3); c2_v(4) := c2_r(2); c2_v(3) := c2_r(1); c2_v(2) := c2_r(0); c2_v(1) := c2_r(-1); c2_v(0) := c2_r(-2);
    chkv(c2_v, "001001", "case 2 ufixed sll -2");
    -- case 3: ufixed sll 0
    -- body :1071-1143 (ufixed sll/srl/rol/ror/sla/sra): to_uns, numeric_std operator, to_fixed
    -- numeric_std-body "sll" :2862-2870, "srl" :2892-2900, "rol" :2918-2929, "ror" :2950-2960 (negative COUNT reverses direction), XROL/XROR :252-282 (COUNT mod length)
    -- sll 0
    c3_r := c3_a sll 0;
    c3_v(5) := c3_r(3); c3_v(4) := c3_r(2); c3_v(3) := c3_r(1); c3_v(2) := c3_r(0); c3_v(1) := c3_r(-1); c3_v(0) := c3_r(-2);
    chkv(c3_v, "100110", "case 3 ufixed sll 0");
    -- case 4: ufixed srl 1
    -- body :1071-1143 (ufixed sll/srl/rol/ror/sla/sra): to_uns, numeric_std operator, to_fixed
    -- numeric_std-body "sll" :2862-2870, "srl" :2892-2900, "rol" :2918-2929, "ror" :2950-2960 (negative COUNT reverses direction), XROL/XROR :252-282 (COUNT mod length)
    -- srl 1
    c4_r := c4_a srl 1;
    c4_v(5) := c4_r(3); c4_v(4) := c4_r(2); c4_v(3) := c4_r(1); c4_v(2) := c4_r(0); c4_v(1) := c4_r(-1); c4_v(0) := c4_r(-2);
    chkv(c4_v, "010011", "case 4 ufixed srl 1");
    -- case 5: ufixed srl -1
    -- body :1071-1143 (ufixed sll/srl/rol/ror/sla/sra): to_uns, numeric_std operator, to_fixed
    -- numeric_std-body "sll" :2862-2870, "srl" :2892-2900, "rol" :2918-2929, "ror" :2950-2960 (negative COUNT reverses direction), XROL/XROR :252-282 (COUNT mod length)
    -- srl -1 = SHIFT_LEFT 1 = "001100"
    c5_r := c5_a srl (-1);
    c5_v(5) := c5_r(3); c5_v(4) := c5_r(2); c5_v(3) := c5_r(1); c5_v(2) := c5_r(0); c5_v(1) := c5_r(-1); c5_v(0) := c5_r(-2);
    chkv(c5_v, "001100", "case 5 ufixed srl -1");
    -- case 6: ufixed srl 6
    -- body :1071-1143 (ufixed sll/srl/rol/ror/sla/sra): to_uns, numeric_std operator, to_fixed
    -- numeric_std-body "sll" :2862-2870, "srl" :2892-2900, "rol" :2918-2929, "ror" :2950-2960 (negative COUNT reverses direction), XROL/XROR :252-282 (COUNT mod length)
    -- srl 6 = length -> zeros (XSRL :221-232)
    c6_r := c6_a srl 6;
    c6_v(5) := c6_r(3); c6_v(4) := c6_r(2); c6_v(3) := c6_r(1); c6_v(2) := c6_r(0); c6_v(1) := c6_r(-1); c6_v(0) := c6_r(-2);
    chkv(c6_v, "000000", "case 6 ufixed srl 6");
    -- case 7: ufixed rol 2
    -- body :1071-1143 (ufixed sll/srl/rol/ror/sla/sra): to_uns, numeric_std operator, to_fixed
    -- numeric_std-body "sll" :2862-2870, "srl" :2892-2900, "rol" :2918-2929, "ror" :2950-2960 (negative COUNT reverses direction), XROL/XROR :252-282 (COUNT mod length)
    -- rol 2: XARG(3 downto 0) & XARG(5 downto 4) = "0110"&"10"
    c7_r := c7_a rol 2;
    c7_v(5) := c7_r(3); c7_v(4) := c7_r(2); c7_v(3) := c7_r(1); c7_v(2) := c7_r(0); c7_v(1) := c7_r(-1); c7_v(0) := c7_r(-2);
    chkv(c7_v, "011010", "case 7 ufixed rol 2");
    -- case 8: ufixed rol 0
    -- body :1071-1143 (ufixed sll/srl/rol/ror/sla/sra): to_uns, numeric_std operator, to_fixed
    -- numeric_std-body "sll" :2862-2870, "srl" :2892-2900, "rol" :2918-2929, "ror" :2950-2960 (negative COUNT reverses direction), XROL/XROR :252-282 (COUNT mod length)
    -- rol 0 unchanged
    c8_r := c8_a rol 0;
    c8_v(5) := c8_r(3); c8_v(4) := c8_r(2); c8_v(3) := c8_r(1); c8_v(2) := c8_r(0); c8_v(1) := c8_r(-1); c8_v(0) := c8_r(-2);
    chkv(c8_v, "100110", "case 8 ufixed rol 0");
    -- case 9: ufixed rol 6
    -- body :1071-1143 (ufixed sll/srl/rol/ror/sla/sra): to_uns, numeric_std operator, to_fixed
    -- numeric_std-body "sll" :2862-2870, "srl" :2892-2900, "rol" :2918-2929, "ror" :2950-2960 (negative COUNT reverses direction), XROL/XROR :252-282 (COUNT mod length)
    -- rol 6 = rol 0 (COUNT mod length, :252-266)
    c9_r := c9_a rol 6;
    c9_v(5) := c9_r(3); c9_v(4) := c9_r(2); c9_v(3) := c9_r(1); c9_v(2) := c9_r(0); c9_v(1) := c9_r(-1); c9_v(0) := c9_r(-2);
    chkv(c9_v, "100110", "case 9 ufixed rol 6");
    -- case 10: ufixed rol 8
    -- body :1071-1143 (ufixed sll/srl/rol/ror/sla/sra): to_uns, numeric_std operator, to_fixed
    -- numeric_std-body "sll" :2862-2870, "srl" :2892-2900, "rol" :2918-2929, "ror" :2950-2960 (negative COUNT reverses direction), XROL/XROR :252-282 (COUNT mod length)
    -- rol 8 = rol 2
    c10_r := c10_a rol 8;
    c10_v(5) := c10_r(3); c10_v(4) := c10_r(2); c10_v(3) := c10_r(1); c10_v(2) := c10_r(0); c10_v(1) := c10_r(-1); c10_v(0) := c10_r(-2);
    chkv(c10_v, "011010", "case 10 ufixed rol 8");
    -- case 11: ufixed rol -1
    -- body :1071-1143 (ufixed sll/srl/rol/ror/sla/sra): to_uns, numeric_std operator, to_fixed
    -- numeric_std-body "sll" :2862-2870, "srl" :2892-2900, "rol" :2918-2929, "ror" :2950-2960 (negative COUNT reverses direction), XROL/XROR :252-282 (COUNT mod length)
    -- rol -1 = ROTATE_RIGHT 1 = "010011"
    c11_r := c11_a rol (-1);
    c11_v(5) := c11_r(3); c11_v(4) := c11_r(2); c11_v(3) := c11_r(1); c11_v(2) := c11_r(0); c11_v(1) := c11_r(-1); c11_v(0) := c11_r(-2);
    chkv(c11_v, "010011", "case 11 ufixed rol -1");
    -- case 12: ufixed ror 2
    -- body :1071-1143 (ufixed sll/srl/rol/ror/sla/sra): to_uns, numeric_std operator, to_fixed
    -- numeric_std-body "sll" :2862-2870, "srl" :2892-2900, "rol" :2918-2929, "ror" :2950-2960 (negative COUNT reverses direction), XROL/XROR :252-282 (COUNT mod length)
    -- ror 2: XARG(5 downto 2) = "1001" low, XARG(1 downto 0) = "10" high
    c12_r := c12_a ror 2;
    c12_v(5) := c12_r(3); c12_v(4) := c12_r(2); c12_v(3) := c12_r(1); c12_v(2) := c12_r(0); c12_v(1) := c12_r(-1); c12_v(0) := c12_r(-2);
    chkv(c12_v, "101001", "case 12 ufixed ror 2");
    -- case 13: ufixed ror -2
    -- body :1071-1143 (ufixed sll/srl/rol/ror/sla/sra): to_uns, numeric_std operator, to_fixed
    -- numeric_std-body "sll" :2862-2870, "srl" :2892-2900, "rol" :2918-2929, "ror" :2950-2960 (negative COUNT reverses direction), XROL/XROR :252-282 (COUNT mod length)
    -- ror -2 = ROTATE_LEFT 2 = "011010"
    c13_r := c13_a ror (-2);
    c13_v(5) := c13_r(3); c13_v(4) := c13_r(2); c13_v(3) := c13_r(1); c13_v(2) := c13_r(0); c13_v(1) := c13_r(-1); c13_v(0) := c13_r(-2);
    chkv(c13_v, "011010", "case 13 ufixed ror -2");
    -- case 14: ufixed ror 7
    -- body :1071-1143 (ufixed sll/srl/rol/ror/sla/sra): to_uns, numeric_std operator, to_fixed
    -- numeric_std-body "sll" :2862-2870, "srl" :2892-2900, "rol" :2918-2929, "ror" :2950-2960 (negative COUNT reverses direction), XROL/XROR :252-282 (COUNT mod length)
    -- ror 7 = ror 1
    c14_r := c14_a ror 7;
    c14_v(5) := c14_r(3); c14_v(4) := c14_r(2); c14_v(3) := c14_r(1); c14_v(2) := c14_r(0); c14_v(1) := c14_r(-1); c14_v(0) := c14_r(-2);
    chkv(c14_v, "010011", "case 14 ufixed ror 7");
    -- case 15: ufixed sla 2
    -- body :1071-1143 (ufixed sll/srl/rol/ror/sla/sra): to_uns, numeric_std operator, to_fixed
    -- numeric_std-body "sll" :2862-2870, "srl" :2892-2900, "rol" :2918-2929, "ror" :2950-2960 (negative COUNT reverses direction), XROL/XROR :252-282 (COUNT mod length)
    -- ufixed sla: argslv sll COUNT (:1119-1130)
    c15_r := c15_a sla 2;
    c15_v(5) := c15_r(3); c15_v(4) := c15_r(2); c15_v(3) := c15_r(1); c15_v(2) := c15_r(0); c15_v(1) := c15_r(-1); c15_v(0) := c15_r(-2);
    chkv(c15_v, "011000", "case 15 ufixed sla 2");
    -- case 16: ufixed sla -2
    -- body :1071-1143 (ufixed sll/srl/rol/ror/sla/sra): to_uns, numeric_std operator, to_fixed
    -- numeric_std-body "sll" :2862-2870, "srl" :2892-2900, "rol" :2918-2929, "ror" :2950-2960 (negative COUNT reverses direction), XROL/XROR :252-282 (COUNT mod length)
    -- ufixed sla -2: sll -2 = SHIFT_RIGHT 2
    c16_r := c16_a sla (-2);
    c16_v(5) := c16_r(3); c16_v(4) := c16_r(2); c16_v(3) := c16_r(1); c16_v(2) := c16_r(0); c16_v(1) := c16_r(-1); c16_v(0) := c16_r(-2);
    chkv(c16_v, "001001", "case 16 ufixed sla -2");
    -- case 17: ufixed sra 2
    -- body :1071-1143 (ufixed sll/srl/rol/ror/sla/sra): to_uns, numeric_std operator, to_fixed
    -- numeric_std-body "sll" :2862-2870, "srl" :2892-2900, "rol" :2918-2929, "ror" :2950-2960 (negative COUNT reverses direction), XROL/XROR :252-282 (COUNT mod length)
    -- ufixed sra: argslv srl COUNT (:1132-1143), zero fill
    c17_r := c17_a sra 2;
    c17_v(5) := c17_r(3); c17_v(4) := c17_r(2); c17_v(3) := c17_r(1); c17_v(2) := c17_r(0); c17_v(1) := c17_r(-1); c17_v(0) := c17_r(-2);
    chkv(c17_v, "001001", "case 17 ufixed sra 2");
    -- case 18: ufixed sra -2
    -- body :1071-1143 (ufixed sll/srl/rol/ror/sla/sra): to_uns, numeric_std operator, to_fixed
    -- numeric_std-body "sll" :2862-2870, "srl" :2892-2900, "rol" :2918-2929, "ror" :2950-2960 (negative COUNT reverses direction), XROL/XROR :252-282 (COUNT mod length)
    -- ufixed sra -2: srl -2 = SHIFT_LEFT 2
    c18_r := c18_a sra (-2);
    c18_v(5) := c18_r(3); c18_v(4) := c18_r(2); c18_v(3) := c18_r(1); c18_v(2) := c18_r(0); c18_v(1) := c18_r(-1); c18_v(0) := c18_r(-2);
    chkv(c18_v, "011000", "case 18 ufixed sra -2");
    -- case 19: ufixed rol metavalues
    -- body :1071-1143 (ufixed sll/srl/rol/ror/sla/sra): to_uns, numeric_std operator, to_fixed
    -- numeric_std-body "sll" :2862-2870, "srl" :2892-2900, "rol" :2918-2929, "ror" :2950-2960 (negative COUNT reverses direction), XROL/XROR :252-282 (COUNT mod length)
    -- "1X01Z0" rol 2 = XARG(3 downto 0)&XARG(5 downto 4) = "01Z0"&"1X"
    c19_r := c19_a rol 2;
    c19_v(5) := c19_r(3); c19_v(4) := c19_r(2); c19_v(3) := c19_r(1); c19_v(2) := c19_r(0); c19_v(1) := c19_r(-1); c19_v(0) := c19_r(-2);
    chkv(c19_v, "01Z01X", "case 19 ufixed rol metavalues");
    -- case 20: ufixed ror metavalues
    -- body :1071-1143 (ufixed sll/srl/rol/ror/sla/sra): to_uns, numeric_std operator, to_fixed
    -- numeric_std-body "sll" :2862-2870, "srl" :2892-2900, "rol" :2918-2929, "ror" :2950-2960 (negative COUNT reverses direction), XROL/XROR :252-282 (COUNT mod length)
    -- "1X01Z0" ror 1 = "0"&"1X01Z"
    c20_r := c20_a ror 1;
    c20_v(5) := c20_r(3); c20_v(4) := c20_r(2); c20_v(3) := c20_r(1); c20_v(2) := c20_r(0); c20_v(1) := c20_r(-1); c20_v(0) := c20_r(-2);
    chkv(c20_v, "01X01Z", "case 20 ufixed ror metavalues");
    -- case 21: ufixed sll metavalues
    -- body :1071-1143 (ufixed sll/srl/rol/ror/sla/sra): to_uns, numeric_std operator, to_fixed
    -- numeric_std-body "sll" :2862-2870, "srl" :2892-2900, "rol" :2918-2929, "ror" :2950-2960 (negative COUNT reverses direction), XROL/XROR :252-282 (COUNT mod length)
    -- "1X01Z0" sll 3 = "1Z0"&"000"
    c21_r := c21_a sll 3;
    c21_v(5) := c21_r(3); c21_v(4) := c21_r(2); c21_v(3) := c21_r(1); c21_v(2) := c21_r(0); c21_v(1) := c21_r(-1); c21_v(0) := c21_r(-2);
    chkv(c21_v, "1Z0000", "case 21 ufixed sll metavalues");
    -- case 22: ufixed rol range 7 downto 4
    -- body :1071-1143 (ufixed sll/srl/rol/ror/sla/sra): to_uns, numeric_std operator, to_fixed
    -- numeric_std-body "sll" :2862-2870, "srl" :2892-2900, "rol" :2918-2929, "ror" :2950-2960 (negative COUNT reverses direction), XROL/XROR :252-282 (COUNT mod length)
    -- "1001" rol 1 = "0011"; result keeps the range
    c22_r := c22_a rol 1;
    c22_v(3) := c22_r(7); c22_v(2) := c22_r(6); c22_v(1) := c22_r(5); c22_v(0) := c22_r(4);
    chkv(c22_v, "0011", "case 22 ufixed rol range 7 downto 4");
    -- case 42: ufixed sla 2 low bit 1 (zero fill, not rightmost-bit fill)
    -- body :1071-1143 (ufixed sll/srl/rol/ror/sla/sra): to_uns, numeric_std operator, to_fixed
    -- ufixed sla (:1119-1130) = argslv sll COUNT: vacated bits are 0 (numeric_std XSLL :208-219): "100111" -> "011100"
    c42_r := c42_a sla 2;
    c42_v(5) := c42_r(3); c42_v(4) := c42_r(2); c42_v(3) := c42_r(1); c42_v(2) := c42_r(0); c42_v(1) := c42_r(-1); c42_v(0) := c42_r(-2);
    chkv(c42_v, "011100", "case 42 ufixed sla 2 low bit 1 (zero fill, not rightmost-bit fill)");
    -- case 43: ufixed sla -2 low bit 1
    -- body :1071-1143 (ufixed sll/srl/rol/ror/sla/sra): to_uns, numeric_std operator, to_fixed
    -- sla -2: argslv sll -2 = SHIFT_RIGHT 2 logical: "100111" -> "001001"
    c43_r := c43_a sla (-2);
    c43_v(5) := c43_r(3); c43_v(4) := c43_r(2); c43_v(3) := c43_r(1); c43_v(2) := c43_r(0); c43_v(1) := c43_r(-1); c43_v(0) := c43_r(-2);
    chkv(c43_v, "001001", "case 43 ufixed sla -2 low bit 1");
    -- case 44: ufixed sra 1 high bit 1 (zero fill)
    -- body :1071-1143 (ufixed sll/srl/rol/ror/sla/sra): to_uns, numeric_std operator, to_fixed
    -- ufixed sra (:1132-1143) = argslv srl COUNT: zero fill: "100111" -> "010011"
    c44_r := c44_a sra 1;
    c44_v(5) := c44_r(3); c44_v(4) := c44_r(2); c44_v(3) := c44_r(1); c44_v(2) := c44_r(0); c44_v(1) := c44_r(-1); c44_v(0) := c44_r(-2);
    chkv(c44_v, "010011", "case 44 ufixed sra 1 high bit 1 (zero fill)");
    if ok then
      report "PASS";
    end if;
    wait;
  end process;
end architecture;


-- ==== e2_audit_fixed_misc_6 ====
-- Package: IEEE.fixed_generic_pkg (via ieee.fixed_pkg), IEEE Std 1076-2019 G.4; audited against the vendored package body
-- (third_party/ieee-derived/2008/ieee/fixed_generic_pkg-body.vhdl). Family: the shift and rotate operators sll srl rol ror sla sra
-- on ufixed and sfixed (body :1071-1225) with numeric_std helpers. Expected values are derived from the body text cited at each check,
-- sfixed operands only. never from fsim output.
library ieee;
use ieee.std_logic_1164.all;
use ieee.fixed_pkg.all;

entity e2_audit_fixed_misc_6 is
end entity;

architecture audit of e2_audit_fixed_misc_6 is
begin
  process
    variable ok : boolean := true;
    variable bv : boolean;
    constant c23_a : sfixed(3 downto -2) := "100110";
    variable c23_r : sfixed(3 downto -2);
    variable c23_v : std_ulogic_vector(5 downto 0);
    constant c24_a : sfixed(3 downto -2) := "100110";
    variable c24_r : sfixed(3 downto -2);
    variable c24_v : std_ulogic_vector(5 downto 0);
    constant c25_a : sfixed(3 downto -2) := "100110";
    variable c25_r : sfixed(3 downto -2);
    variable c25_v : std_ulogic_vector(5 downto 0);
    constant c26_a : sfixed(3 downto -2) := "100110";
    variable c26_r : sfixed(3 downto -2);
    variable c26_v : std_ulogic_vector(5 downto 0);
    constant c27_a : sfixed(3 downto -2) := "100110";
    variable c27_r : sfixed(3 downto -2);
    variable c27_v : std_ulogic_vector(5 downto 0);
    constant c28_a : sfixed(3 downto -2) := "100110";
    variable c28_r : sfixed(3 downto -2);
    variable c28_v : std_ulogic_vector(5 downto 0);
    constant c29_a : sfixed(3 downto -2) := "100110";
    variable c29_r : sfixed(3 downto -2);
    variable c29_v : std_ulogic_vector(5 downto 0);
    constant c30_a : sfixed(3 downto -2) := "100110";
    variable c30_r : sfixed(3 downto -2);
    variable c30_v : std_ulogic_vector(5 downto 0);
    constant c31_a : sfixed(3 downto -2) := "100110";
    variable c31_r : sfixed(3 downto -2);
    variable c31_v : std_ulogic_vector(5 downto 0);
    constant c32_a : sfixed(3 downto -2) := "100110";
    variable c32_r : sfixed(3 downto -2);
    variable c32_v : std_ulogic_vector(5 downto 0);
    constant c33_a : sfixed(3 downto -2) := "100110";
    variable c33_r : sfixed(3 downto -2);
    variable c33_v : std_ulogic_vector(5 downto 0);
    constant c34_a : sfixed(3 downto -2) := "100110";
    variable c34_r : sfixed(3 downto -2);
    variable c34_v : std_ulogic_vector(5 downto 0);
    constant c35_a : sfixed(3 downto -2) := "100110";
    variable c35_r : sfixed(3 downto -2);
    variable c35_v : std_ulogic_vector(5 downto 0);
    constant c36_a : sfixed(3 downto -2) := "100110";
    variable c36_r : sfixed(3 downto -2);
    variable c36_v : std_ulogic_vector(5 downto 0);
    constant c37_a : sfixed(3 downto -2) := "100110";
    variable c37_r : sfixed(3 downto -2);
    variable c37_v : std_ulogic_vector(5 downto 0);
    constant c38_a : sfixed(3 downto -2) := "100110";
    variable c38_r : sfixed(3 downto -2);
    variable c38_v : std_ulogic_vector(5 downto 0);
    constant c39_a : sfixed(3 downto -2) := "X10Z01";
    variable c39_r : sfixed(3 downto -2);
    variable c39_v : std_ulogic_vector(5 downto 0);
    constant c40_a : sfixed(3 downto -2) := "X10Z01";
    variable c40_r : sfixed(3 downto -2);
    variable c40_v : std_ulogic_vector(5 downto 0);
    constant c41_a : sfixed(3 downto -2) := "1X01Z0";
    variable c41_r : sfixed(3 downto -2);
    variable c41_v : std_ulogic_vector(5 downto 0);
    constant c45_a : sfixed(3 downto -2) := "100111";
    variable c45_r : sfixed(3 downto -2);
    variable c45_v : std_ulogic_vector(5 downto 0);
    constant c46_a : sfixed(3 downto -2) := "100111";
    variable c46_r : sfixed(3 downto -2);
    variable c46_v : std_ulogic_vector(5 downto 0);
    constant c47_a : sfixed(3 downto -2) := "100111";
    variable c47_r : sfixed(3 downto -2);
    variable c47_v : std_ulogic_vector(5 downto 0);
    constant c48_a : sfixed(3 downto -2) := "100111";
    variable c48_r : sfixed(3 downto -2);
    variable c48_v : std_ulogic_vector(5 downto 0);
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
    -- case 23: sfixed sll 2
    -- body :1145-1225 (sfixed): to_s, numeric_std operator, to_fixed
    -- numeric_std-body "sll" :2862-2870, "srl" :2892-2900, "rol" :2918-2929, "ror" :2950-2960 (negative COUNT reverses direction), XROL/XROR :252-282 (COUNT mod length)
    -- sll 2 logical
    c23_r := c23_a sll 2;
    c23_v(5) := c23_r(3); c23_v(4) := c23_r(2); c23_v(3) := c23_r(1); c23_v(2) := c23_r(0); c23_v(1) := c23_r(-1); c23_v(0) := c23_r(-2);
    chkv(c23_v, "011000", "case 23 sfixed sll 2");
    -- case 24: sfixed sll -2
    -- body :1145-1225 (sfixed): to_s, numeric_std operator, to_fixed
    -- numeric_std-body "sll" :2862-2870, "srl" :2892-2900, "rol" :2918-2929, "ror" :2950-2960 (negative COUNT reverses direction), XROL/XROR :252-282 (COUNT mod length)
    -- sll -2 = SHIFT_RIGHT: numeric_std SIGNED "sll" (:2877-2885) uses XSLL/XSRL logical (zero fill) so "001001"
    c24_r := c24_a sll (-2);
    c24_v(5) := c24_r(3); c24_v(4) := c24_r(2); c24_v(3) := c24_r(1); c24_v(2) := c24_r(0); c24_v(1) := c24_r(-1); c24_v(0) := c24_r(-2);
    chkv(c24_v, "001001", "case 24 sfixed sll -2");
    -- case 25: sfixed srl 2
    -- body :1145-1225 (sfixed): to_s, numeric_std operator, to_fixed
    -- numeric_std-body "sll" :2862-2870, "srl" :2892-2900, "rol" :2918-2929, "ror" :2950-2960 (negative COUNT reverses direction), XROL/XROR :252-282 (COUNT mod length)
    -- srl 2 on SIGNED is logical (:2907-2915): zero fill
    c25_r := c25_a srl 2;
    c25_v(5) := c25_r(3); c25_v(4) := c25_r(2); c25_v(3) := c25_r(1); c25_v(2) := c25_r(0); c25_v(1) := c25_r(-1); c25_v(0) := c25_r(-2);
    chkv(c25_v, "001001", "case 25 sfixed srl 2");
    -- case 26: sfixed srl -1
    -- body :1145-1225 (sfixed): to_s, numeric_std operator, to_fixed
    -- numeric_std-body "sll" :2862-2870, "srl" :2892-2900, "rol" :2918-2929, "ror" :2950-2960 (negative COUNT reverses direction), XROL/XROR :252-282 (COUNT mod length)
    -- srl -1 = SHIFT_LEFT 1
    c26_r := c26_a srl (-1);
    c26_v(5) := c26_r(3); c26_v(4) := c26_r(2); c26_v(3) := c26_r(1); c26_v(2) := c26_r(0); c26_v(1) := c26_r(-1); c26_v(0) := c26_r(-2);
    chkv(c26_v, "001100", "case 26 sfixed srl -1");
    -- case 27: sfixed rol 2
    -- body :1145-1225 (sfixed): to_s, numeric_std operator, to_fixed
    -- numeric_std-body "sll" :2862-2870, "srl" :2892-2900, "rol" :2918-2929, "ror" :2950-2960 (negative COUNT reverses direction), XROL/XROR :252-282 (COUNT mod length)
    -- rol 2
    c27_r := c27_a rol 2;
    c27_v(5) := c27_r(3); c27_v(4) := c27_r(2); c27_v(3) := c27_r(1); c27_v(2) := c27_r(0); c27_v(1) := c27_r(-1); c27_v(0) := c27_r(-2);
    chkv(c27_v, "011010", "case 27 sfixed rol 2");
    -- case 28: sfixed rol -1
    -- body :1145-1225 (sfixed): to_s, numeric_std operator, to_fixed
    -- numeric_std-body "sll" :2862-2870, "srl" :2892-2900, "rol" :2918-2929, "ror" :2950-2960 (negative COUNT reverses direction), XROL/XROR :252-282 (COUNT mod length)
    -- rol -1 = ROTATE_RIGHT 1
    c28_r := c28_a rol (-1);
    c28_v(5) := c28_r(3); c28_v(4) := c28_r(2); c28_v(3) := c28_r(1); c28_v(2) := c28_r(0); c28_v(1) := c28_r(-1); c28_v(0) := c28_r(-2);
    chkv(c28_v, "010011", "case 28 sfixed rol -1");
    -- case 29: sfixed ror 2
    -- body :1145-1225 (sfixed): to_s, numeric_std operator, to_fixed
    -- numeric_std-body "sll" :2862-2870, "srl" :2892-2900, "rol" :2918-2929, "ror" :2950-2960 (negative COUNT reverses direction), XROL/XROR :252-282 (COUNT mod length)
    -- ror 2
    c29_r := c29_a ror 2;
    c29_v(5) := c29_r(3); c29_v(4) := c29_r(2); c29_v(3) := c29_r(1); c29_v(2) := c29_r(0); c29_v(1) := c29_r(-1); c29_v(0) := c29_r(-2);
    chkv(c29_v, "101001", "case 29 sfixed ror 2");
    -- case 30: sfixed ror 9
    -- body :1145-1225 (sfixed): to_s, numeric_std operator, to_fixed
    -- numeric_std-body "sll" :2862-2870, "srl" :2892-2900, "rol" :2918-2929, "ror" :2950-2960 (negative COUNT reverses direction), XROL/XROR :252-282 (COUNT mod length)
    -- ror 9 = ror 3 (9 mod 6, XROR :268-282): RESULT(2 downto 0)=XARG(5 downto 3)="100", RESULT(5 downto 3)=XARG(2 downto 0)="110" -> "110100"
    c30_r := c30_a ror 9;
    c30_v(5) := c30_r(3); c30_v(4) := c30_r(2); c30_v(3) := c30_r(1); c30_v(2) := c30_r(0); c30_v(1) := c30_r(-1); c30_v(0) := c30_r(-2);
    chkv(c30_v, "110100", "case 30 sfixed ror 9");
    -- case 31: sfixed sla 2
    -- body :1145-1225 (sfixed): to_s, numeric_std operator, to_fixed
    -- numeric_std-body "sll" :2862-2870, "srl" :2892-2900, "rol" :2918-2929, "ror" :2950-2960 (negative COUNT reverses direction), XROL/XROR :252-282 (COUNT mod length)
    -- sfixed sla COUNT>0: argslv sll COUNT (:1193-1208)
    c31_r := c31_a sla 2;
    c31_v(5) := c31_r(3); c31_v(4) := c31_r(2); c31_v(3) := c31_r(1); c31_v(2) := c31_r(0); c31_v(1) := c31_r(-1); c31_v(0) := c31_r(-2);
    chkv(c31_v, "011000", "case 31 sfixed sla 2");
    -- case 32: sfixed sla 0
    -- body :1145-1225 (sfixed): to_s, numeric_std operator, to_fixed
    -- numeric_std-body "sll" :2862-2870, "srl" :2892-2900, "rol" :2918-2929, "ror" :2950-2960 (negative COUNT reverses direction), XROL/XROR :252-282 (COUNT mod length)
    -- sfixed sla 0: else branch argslv sra -0 = unchanged
    c32_r := c32_a sla 0;
    c32_v(5) := c32_r(3); c32_v(4) := c32_r(2); c32_v(3) := c32_r(1); c32_v(2) := c32_r(0); c32_v(1) := c32_r(-1); c32_v(0) := c32_r(-2);
    chkv(c32_v, "100110", "case 32 sfixed sla 0");
    -- case 33: sfixed sla -2
    -- body :1145-1225 (sfixed): to_s, numeric_std operator, to_fixed
    -- numeric_std-body "sll" :2862-2870, "srl" :2892-2900, "rol" :2918-2929, "ror" :2950-2960 (negative COUNT reverses direction), XROL/XROR :252-282 (COUNT mod length)
    -- sfixed sla -2: else branch argslv sra 2 = arithmetic: "11"&"1001"
    c33_r := c33_a sla (-2);
    c33_v(5) := c33_r(3); c33_v(4) := c33_r(2); c33_v(3) := c33_r(1); c33_v(2) := c33_r(0); c33_v(1) := c33_r(-1); c33_v(0) := c33_r(-2);
    chkv(c33_v, "111001", "case 33 sfixed sla -2");
    -- case 34: sfixed sra 2
    -- body :1145-1225 (sfixed): to_s, numeric_std operator, to_fixed
    -- numeric_std-body "sll" :2862-2870, "srl" :2892-2900, "rol" :2918-2929, "ror" :2950-2960 (negative COUNT reverses direction), XROL/XROR :252-282 (COUNT mod length)
    -- sfixed sra COUNT>0: argslv sra COUNT = XSRA sign fill (:1210-1225)
    c34_r := c34_a sra 2;
    c34_v(5) := c34_r(3); c34_v(4) := c34_r(2); c34_v(3) := c34_r(1); c34_v(2) := c34_r(0); c34_v(1) := c34_r(-1); c34_v(0) := c34_r(-2);
    chkv(c34_v, "111001", "case 34 sfixed sra 2");
    -- case 35: sfixed sra 1
    -- body :1145-1225 (sfixed): to_s, numeric_std operator, to_fixed
    -- numeric_std-body "sll" :2862-2870, "srl" :2892-2900, "rol" :2918-2929, "ror" :2950-2960 (negative COUNT reverses direction), XROL/XROR :252-282 (COUNT mod length)
    -- sra 1 sign fill "1"&"10011"
    c35_r := c35_a sra 1;
    c35_v(5) := c35_r(3); c35_v(4) := c35_r(2); c35_v(3) := c35_r(1); c35_v(2) := c35_r(0); c35_v(1) := c35_r(-1); c35_v(0) := c35_r(-2);
    chkv(c35_v, "110011", "case 35 sfixed sra 1");
    -- case 36: sfixed sra 7
    -- body :1145-1225 (sfixed): to_s, numeric_std operator, to_fixed
    -- numeric_std-body "sll" :2862-2870, "srl" :2892-2900, "rol" :2918-2929, "ror" :2950-2960 (negative COUNT reverses direction), XROL/XROR :252-282 (COUNT mod length)
    -- sra 7 > length-1 acts as 5: all sign bits
    c36_r := c36_a sra 7;
    c36_v(5) := c36_r(3); c36_v(4) := c36_r(2); c36_v(3) := c36_r(1); c36_v(2) := c36_r(0); c36_v(1) := c36_r(-1); c36_v(0) := c36_r(-2);
    chkv(c36_v, "111111", "case 36 sfixed sra 7");
    -- case 37: sfixed sra 0
    -- body :1145-1225 (sfixed): to_s, numeric_std operator, to_fixed
    -- numeric_std-body "sll" :2862-2870, "srl" :2892-2900, "rol" :2918-2929, "ror" :2950-2960 (negative COUNT reverses direction), XROL/XROR :252-282 (COUNT mod length)
    -- sfixed sra 0: else branch argslv sll -0 unchanged
    c37_r := c37_a sra 0;
    c37_v(5) := c37_r(3); c37_v(4) := c37_r(2); c37_v(3) := c37_r(1); c37_v(2) := c37_r(0); c37_v(1) := c37_r(-1); c37_v(0) := c37_r(-2);
    chkv(c37_v, "100110", "case 37 sfixed sra 0");
    -- case 38: sfixed sra -2
    -- body :1145-1225 (sfixed): to_s, numeric_std operator, to_fixed
    -- numeric_std-body "sll" :2862-2870, "srl" :2892-2900, "rol" :2918-2929, "ror" :2950-2960 (negative COUNT reverses direction), XROL/XROR :252-282 (COUNT mod length)
    -- sfixed sra -2: else branch argslv sll 2 = "011000"
    c38_r := c38_a sra (-2);
    c38_v(5) := c38_r(3); c38_v(4) := c38_r(2); c38_v(3) := c38_r(1); c38_v(2) := c38_r(0); c38_v(1) := c38_r(-1); c38_v(0) := c38_r(-2);
    chkv(c38_v, "011000", "case 38 sfixed sra -2");
    -- case 39: sfixed sra sign X fills X
    -- body :1145-1225 (sfixed): to_s, numeric_std operator, to_fixed
    -- numeric_std-body XSRA :234-250: fill = ARG(left) = X
    c39_r := c39_a sra 2;
    c39_v(5) := c39_r(3); c39_v(4) := c39_r(2); c39_v(3) := c39_r(1); c39_v(2) := c39_r(0); c39_v(1) := c39_r(-1); c39_v(0) := c39_r(-2);
    chkv(c39_v, "XXX10Z", "case 39 sfixed sra sign X fills X");
    -- case 40: sfixed sla -1 sign metavalue
    -- body :1145-1225 (sfixed): to_s, numeric_std operator, to_fixed
    -- sla COUNT<=0: argslv sra 1: RESULT(4 downto 0)=XARG(5 downto 1)="X10Z0", RESULT(5)=XARG(5)=X
    c40_r := c40_a sla (-1);
    c40_v(5) := c40_r(3); c40_v(4) := c40_r(2); c40_v(3) := c40_r(1); c40_v(2) := c40_r(0); c40_v(1) := c40_r(-1); c40_v(0) := c40_r(-2);
    chkv(c40_v, "XX10Z0", "case 40 sfixed sla -1 sign metavalue");
    -- case 41: sfixed ror metavalues
    -- body :1145-1225 (sfixed): to_s, numeric_std operator, to_fixed
    -- numeric_std-body "sll" :2862-2870, "srl" :2892-2900, "rol" :2918-2929, "ror" :2950-2960 (negative COUNT reverses direction), XROL/XROR :252-282 (COUNT mod length)
    -- "1X01Z0" ror 1 = "0"&"1X01Z"
    c41_r := c41_a ror 1;
    c41_v(5) := c41_r(3); c41_v(4) := c41_r(2); c41_v(3) := c41_r(1); c41_v(2) := c41_r(0); c41_v(1) := c41_r(-1); c41_v(0) := c41_r(-2);
    chkv(c41_v, "01X01Z", "case 41 sfixed ror metavalues");
    -- case 45: sfixed sla 2 low bit 1 (zero fill)
    -- body :1145-1225 (sfixed): to_s, numeric_std operator, to_fixed
    -- sfixed sla COUNT>0 (:1193-1208): argslv sll COUNT, zero fill: "100111" -> "011100"
    c45_r := c45_a sla 2;
    c45_v(5) := c45_r(3); c45_v(4) := c45_r(2); c45_v(3) := c45_r(1); c45_v(2) := c45_r(0); c45_v(1) := c45_r(-1); c45_v(0) := c45_r(-2);
    chkv(c45_v, "011100", "case 45 sfixed sla 2 low bit 1 (zero fill)");
    -- case 46: sfixed sra -2 low bit 1 (zero fill)
    -- body :1145-1225 (sfixed): to_s, numeric_std operator, to_fixed
    -- sfixed sra COUNT<=0 (:1210-1225): argslv sll 2 zero fill: "100111" -> "011100"
    c46_r := c46_a sra (-2);
    c46_v(5) := c46_r(3); c46_v(4) := c46_r(2); c46_v(3) := c46_r(1); c46_v(2) := c46_r(0); c46_v(1) := c46_r(-1); c46_v(0) := c46_r(-2);
    chkv(c46_v, "011100", "case 46 sfixed sra -2 low bit 1 (zero fill)");
    -- case 47: sfixed sla -2 low bit 1
    -- body :1145-1225 (sfixed): to_s, numeric_std operator, to_fixed
    -- sfixed sla COUNT<=0: argslv sra 2 sign fill: "100111" -> "111001"
    c47_r := c47_a sla (-2);
    c47_v(5) := c47_r(3); c47_v(4) := c47_r(2); c47_v(3) := c47_r(1); c47_v(2) := c47_r(0); c47_v(1) := c47_r(-1); c47_v(0) := c47_r(-2);
    chkv(c47_v, "111001", "case 47 sfixed sla -2 low bit 1");
    -- case 48: sfixed sra 2 low bit 1
    -- body :1145-1225 (sfixed): to_s, numeric_std operator, to_fixed
    -- sfixed sra COUNT>0: argslv sra 2 sign fill: "100111" -> "111001"
    c48_r := c48_a sra 2;
    c48_v(5) := c48_r(3); c48_v(4) := c48_r(2); c48_v(3) := c48_r(1); c48_v(2) := c48_r(0); c48_v(1) := c48_r(-1); c48_v(0) := c48_r(-2);
    chkv(c48_v, "111001", "case 48 sfixed sra 2 low bit 1");
    if ok then
      report "PASS";
    end if;
    wait;
  end process;
end architecture;


-- ==== e2_audit_fixed_misc_7 ====
-- Package: IEEE.fixed_generic_pkg (via ieee.fixed_pkg), IEEE Std 1076-2019 G.4; audited against the vendored package body
-- (third_party/ieee-derived/2008/ieee/fixed_generic_pkg-body.vhdl). Family: logical operators and or nand nor xor xnor not
-- (vector, mixed std_ulogic and unary reduction forms, body :1267-1786) for ufixed and sfixed. Expected values are derived
-- ufixed vector forms. from the body text and std_logic_1164-body tables cited at each check, never from fsim output.
library ieee;
use ieee.std_logic_1164.all;
use ieee.fixed_pkg.all;

entity e2_audit_fixed_misc_7 is
end entity;

architecture audit of e2_audit_fixed_misc_7 is
begin
  process
    variable ok : boolean := true;
    variable bv : boolean;
    constant c1_a : ufixed(3 downto -2) := "011010";
    constant c1_b : ufixed(3 downto -2) := "110011";
    variable c1_r : ufixed(3 downto -2);
    variable c1_v : std_ulogic_vector(5 downto 0);
    constant c2_a : ufixed(3 downto -2) := "1UX0Z1";
    constant c2_b : ufixed(3 downto -2) := "0101HL";
    variable c2_r : ufixed(3 downto -2);
    variable c2_v : std_ulogic_vector(5 downto 0);
    constant c3_a : ufixed(3 downto -2) := "-10WLH";
    constant c3_b : ufixed(3 downto -2) := "H1-0XZ";
    variable c3_r : ufixed(3 downto -2);
    variable c3_v : std_ulogic_vector(5 downto 0);
    constant c4_a : ufixed(3 downto -2) := "ZZZZZZ";
    constant c4_b : ufixed(3 downto -2) := "UUUUUU";
    variable c4_r : ufixed(3 downto -2);
    variable c4_v : std_ulogic_vector(5 downto 0);
    constant c5_a : ufixed(3 downto -2) := "011010";
    constant c5_b : ufixed(3 downto -2) := "110011";
    variable c5_r : ufixed(3 downto -2);
    variable c5_v : std_ulogic_vector(5 downto 0);
    constant c6_a : ufixed(3 downto -2) := "1UX0Z1";
    constant c6_b : ufixed(3 downto -2) := "0101HL";
    variable c6_r : ufixed(3 downto -2);
    variable c6_v : std_ulogic_vector(5 downto 0);
    constant c7_a : ufixed(3 downto -2) := "-10WLH";
    constant c7_b : ufixed(3 downto -2) := "H1-0XZ";
    variable c7_r : ufixed(3 downto -2);
    variable c7_v : std_ulogic_vector(5 downto 0);
    constant c8_a : ufixed(3 downto -2) := "ZZZZZZ";
    constant c8_b : ufixed(3 downto -2) := "UUUUUU";
    variable c8_r : ufixed(3 downto -2);
    variable c8_v : std_ulogic_vector(5 downto 0);
    constant c9_a : ufixed(3 downto -2) := "011010";
    constant c9_b : ufixed(3 downto -2) := "110011";
    variable c9_r : ufixed(3 downto -2);
    variable c9_v : std_ulogic_vector(5 downto 0);
    constant c10_a : ufixed(3 downto -2) := "1UX0Z1";
    constant c10_b : ufixed(3 downto -2) := "0101HL";
    variable c10_r : ufixed(3 downto -2);
    variable c10_v : std_ulogic_vector(5 downto 0);
    constant c11_a : ufixed(3 downto -2) := "-10WLH";
    constant c11_b : ufixed(3 downto -2) := "H1-0XZ";
    variable c11_r : ufixed(3 downto -2);
    variable c11_v : std_ulogic_vector(5 downto 0);
    constant c12_a : ufixed(3 downto -2) := "ZZZZZZ";
    constant c12_b : ufixed(3 downto -2) := "UUUUUU";
    variable c12_r : ufixed(3 downto -2);
    variable c12_v : std_ulogic_vector(5 downto 0);
    constant c13_a : ufixed(3 downto -2) := "011010";
    constant c13_b : ufixed(3 downto -2) := "110011";
    variable c13_r : ufixed(3 downto -2);
    variable c13_v : std_ulogic_vector(5 downto 0);
    constant c14_a : ufixed(3 downto -2) := "1UX0Z1";
    constant c14_b : ufixed(3 downto -2) := "0101HL";
    variable c14_r : ufixed(3 downto -2);
    variable c14_v : std_ulogic_vector(5 downto 0);
    constant c15_a : ufixed(3 downto -2) := "-10WLH";
    constant c15_b : ufixed(3 downto -2) := "H1-0XZ";
    variable c15_r : ufixed(3 downto -2);
    variable c15_v : std_ulogic_vector(5 downto 0);
    constant c16_a : ufixed(3 downto -2) := "ZZZZZZ";
    constant c16_b : ufixed(3 downto -2) := "UUUUUU";
    variable c16_r : ufixed(3 downto -2);
    variable c16_v : std_ulogic_vector(5 downto 0);
    constant c17_a : ufixed(3 downto -2) := "011010";
    constant c17_b : ufixed(3 downto -2) := "110011";
    variable c17_r : ufixed(3 downto -2);
    variable c17_v : std_ulogic_vector(5 downto 0);
    constant c18_a : ufixed(3 downto -2) := "1UX0Z1";
    constant c18_b : ufixed(3 downto -2) := "0101HL";
    variable c18_r : ufixed(3 downto -2);
    variable c18_v : std_ulogic_vector(5 downto 0);
    constant c19_a : ufixed(3 downto -2) := "-10WLH";
    constant c19_b : ufixed(3 downto -2) := "H1-0XZ";
    variable c19_r : ufixed(3 downto -2);
    variable c19_v : std_ulogic_vector(5 downto 0);
    constant c20_a : ufixed(3 downto -2) := "ZZZZZZ";
    constant c20_b : ufixed(3 downto -2) := "UUUUUU";
    variable c20_r : ufixed(3 downto -2);
    variable c20_v : std_ulogic_vector(5 downto 0);
    constant c21_a : ufixed(3 downto -2) := "011010";
    constant c21_b : ufixed(3 downto -2) := "110011";
    variable c21_r : ufixed(3 downto -2);
    variable c21_v : std_ulogic_vector(5 downto 0);
    constant c22_a : ufixed(3 downto -2) := "1UX0Z1";
    constant c22_b : ufixed(3 downto -2) := "0101HL";
    variable c22_r : ufixed(3 downto -2);
    variable c22_v : std_ulogic_vector(5 downto 0);
    constant c23_a : ufixed(3 downto -2) := "-10WLH";
    constant c23_b : ufixed(3 downto -2) := "H1-0XZ";
    variable c23_r : ufixed(3 downto -2);
    variable c23_v : std_ulogic_vector(5 downto 0);
    constant c24_a : ufixed(3 downto -2) := "ZZZZZZ";
    constant c24_b : ufixed(3 downto -2) := "UUUUUU";
    variable c24_r : ufixed(3 downto -2);
    variable c24_v : std_ulogic_vector(5 downto 0);
    constant c25_a : ufixed(3 downto -2) := "011010";
    variable c25_r : ufixed(3 downto -2);
    variable c25_v : std_ulogic_vector(5 downto 0);
    constant c26_a : ufixed(3 downto -2) := "1UX0Z1";
    variable c26_r : ufixed(3 downto -2);
    variable c26_v : std_ulogic_vector(5 downto 0);
    constant c27_a : ufixed(3 downto -2) := "-10WLH";
    variable c27_r : ufixed(3 downto -2);
    variable c27_v : std_ulogic_vector(5 downto 0);
    constant c28_a : ufixed(3 downto -2) := "011010";
    constant c28_b : ufixed(2 downto -3) := "011010";
    variable c28_r : ufixed(3 downto -2);
    variable c28_v : std_ulogic_vector(5 downto 0);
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
    -- case 1: ufixed "011010" and "110011" = "010010"
    -- body :1267-1459 (vector forms; same bounds -> to_sulv(L) OP to_sulv(R), else all X), tables std_logic_1164-body :118-170
    c1_r := c1_a and c1_b;
    c1_v(5) := c1_r(3); c1_v(4) := c1_r(2); c1_v(3) := c1_r(1); c1_v(2) := c1_r(0); c1_v(1) := c1_r(-1); c1_v(0) := c1_r(-2);
    chkv(c1_v, "010010", "case 1 ufixed 011010 and 110011");
    -- case 2: ufixed "1UX0Z1" and "0101HL" = "0U00X0"
    -- body :1267-1459 (vector forms; same bounds -> to_sulv(L) OP to_sulv(R), else all X), tables std_logic_1164-body :118-170
    c2_r := c2_a and c2_b;
    c2_v(5) := c2_r(3); c2_v(4) := c2_r(2); c2_v(3) := c2_r(1); c2_v(2) := c2_r(0); c2_v(1) := c2_r(-1); c2_v(0) := c2_r(-2);
    chkv(c2_v, "0U00X0", "case 2 ufixed 1UX0Z1 and 0101HL");
    -- case 3: ufixed "-10WLH" and "H1-0XZ" = "X1000X"
    -- body :1267-1459 (vector forms; same bounds -> to_sulv(L) OP to_sulv(R), else all X), tables std_logic_1164-body :118-170
    c3_r := c3_a and c3_b;
    c3_v(5) := c3_r(3); c3_v(4) := c3_r(2); c3_v(3) := c3_r(1); c3_v(2) := c3_r(0); c3_v(1) := c3_r(-1); c3_v(0) := c3_r(-2);
    chkv(c3_v, "X1000X", "case 3 ufixed -10WLH and H1-0XZ");
    -- case 4: ufixed "ZZZZZZ" and "UUUUUU" = "UUUUUU"
    -- body :1267-1459 (vector forms; same bounds -> to_sulv(L) OP to_sulv(R), else all X), tables std_logic_1164-body :118-170
    c4_r := c4_a and c4_b;
    c4_v(5) := c4_r(3); c4_v(4) := c4_r(2); c4_v(3) := c4_r(1); c4_v(2) := c4_r(0); c4_v(1) := c4_r(-1); c4_v(0) := c4_r(-2);
    chkv(c4_v, "UUUUUU", "case 4 ufixed ZZZZZZ and UUUUUU");
    -- case 5: ufixed "011010" or "110011" = "111011"
    -- body :1267-1459 (vector forms; same bounds -> to_sulv(L) OP to_sulv(R), else all X), tables std_logic_1164-body :118-170
    c5_r := c5_a or c5_b;
    c5_v(5) := c5_r(3); c5_v(4) := c5_r(2); c5_v(3) := c5_r(1); c5_v(2) := c5_r(0); c5_v(1) := c5_r(-1); c5_v(0) := c5_r(-2);
    chkv(c5_v, "111011", "case 5 ufixed 011010 or 110011");
    -- case 6: ufixed "1UX0Z1" or "0101HL" = "11X111"
    -- body :1267-1459 (vector forms; same bounds -> to_sulv(L) OP to_sulv(R), else all X), tables std_logic_1164-body :118-170
    c6_r := c6_a or c6_b;
    c6_v(5) := c6_r(3); c6_v(4) := c6_r(2); c6_v(3) := c6_r(1); c6_v(2) := c6_r(0); c6_v(1) := c6_r(-1); c6_v(0) := c6_r(-2);
    chkv(c6_v, "11X111", "case 6 ufixed 1UX0Z1 or 0101HL");
    -- case 7: ufixed "-10WLH" or "H1-0XZ" = "11XXX1"
    -- body :1267-1459 (vector forms; same bounds -> to_sulv(L) OP to_sulv(R), else all X), tables std_logic_1164-body :118-170
    c7_r := c7_a or c7_b;
    c7_v(5) := c7_r(3); c7_v(4) := c7_r(2); c7_v(3) := c7_r(1); c7_v(2) := c7_r(0); c7_v(1) := c7_r(-1); c7_v(0) := c7_r(-2);
    chkv(c7_v, "11XXX1", "case 7 ufixed -10WLH or H1-0XZ");
    -- case 8: ufixed "ZZZZZZ" or "UUUUUU" = "UUUUUU"
    -- body :1267-1459 (vector forms; same bounds -> to_sulv(L) OP to_sulv(R), else all X), tables std_logic_1164-body :118-170
    c8_r := c8_a or c8_b;
    c8_v(5) := c8_r(3); c8_v(4) := c8_r(2); c8_v(3) := c8_r(1); c8_v(2) := c8_r(0); c8_v(1) := c8_r(-1); c8_v(0) := c8_r(-2);
    chkv(c8_v, "UUUUUU", "case 8 ufixed ZZZZZZ or UUUUUU");
    -- case 9: ufixed "011010" nand "110011" = "101101"
    -- body :1267-1459 (vector forms; same bounds -> to_sulv(L) OP to_sulv(R), else all X), tables std_logic_1164-body :118-170
    c9_r := c9_a nand c9_b;
    c9_v(5) := c9_r(3); c9_v(4) := c9_r(2); c9_v(3) := c9_r(1); c9_v(2) := c9_r(0); c9_v(1) := c9_r(-1); c9_v(0) := c9_r(-2);
    chkv(c9_v, "101101", "case 9 ufixed 011010 nand 110011");
    -- case 10: ufixed "1UX0Z1" nand "0101HL" = "1U11X1"
    -- body :1267-1459 (vector forms; same bounds -> to_sulv(L) OP to_sulv(R), else all X), tables std_logic_1164-body :118-170
    c10_r := c10_a nand c10_b;
    c10_v(5) := c10_r(3); c10_v(4) := c10_r(2); c10_v(3) := c10_r(1); c10_v(2) := c10_r(0); c10_v(1) := c10_r(-1); c10_v(0) := c10_r(-2);
    chkv(c10_v, "1U11X1", "case 10 ufixed 1UX0Z1 nand 0101HL");
    -- case 11: ufixed "-10WLH" nand "H1-0XZ" = "X0111X"
    -- body :1267-1459 (vector forms; same bounds -> to_sulv(L) OP to_sulv(R), else all X), tables std_logic_1164-body :118-170
    c11_r := c11_a nand c11_b;
    c11_v(5) := c11_r(3); c11_v(4) := c11_r(2); c11_v(3) := c11_r(1); c11_v(2) := c11_r(0); c11_v(1) := c11_r(-1); c11_v(0) := c11_r(-2);
    chkv(c11_v, "X0111X", "case 11 ufixed -10WLH nand H1-0XZ");
    -- case 12: ufixed "ZZZZZZ" nand "UUUUUU" = "UUUUUU"
    -- body :1267-1459 (vector forms; same bounds -> to_sulv(L) OP to_sulv(R), else all X), tables std_logic_1164-body :118-170
    c12_r := c12_a nand c12_b;
    c12_v(5) := c12_r(3); c12_v(4) := c12_r(2); c12_v(3) := c12_r(1); c12_v(2) := c12_r(0); c12_v(1) := c12_r(-1); c12_v(0) := c12_r(-2);
    chkv(c12_v, "UUUUUU", "case 12 ufixed ZZZZZZ nand UUUUUU");
    -- case 13: ufixed "011010" nor "110011" = "000100"
    -- body :1267-1459 (vector forms; same bounds -> to_sulv(L) OP to_sulv(R), else all X), tables std_logic_1164-body :118-170
    c13_r := c13_a nor c13_b;
    c13_v(5) := c13_r(3); c13_v(4) := c13_r(2); c13_v(3) := c13_r(1); c13_v(2) := c13_r(0); c13_v(1) := c13_r(-1); c13_v(0) := c13_r(-2);
    chkv(c13_v, "000100", "case 13 ufixed 011010 nor 110011");
    -- case 14: ufixed "1UX0Z1" nor "0101HL" = "00X000"
    -- body :1267-1459 (vector forms; same bounds -> to_sulv(L) OP to_sulv(R), else all X), tables std_logic_1164-body :118-170
    c14_r := c14_a nor c14_b;
    c14_v(5) := c14_r(3); c14_v(4) := c14_r(2); c14_v(3) := c14_r(1); c14_v(2) := c14_r(0); c14_v(1) := c14_r(-1); c14_v(0) := c14_r(-2);
    chkv(c14_v, "00X000", "case 14 ufixed 1UX0Z1 nor 0101HL");
    -- case 15: ufixed "-10WLH" nor "H1-0XZ" = "00XXX0"
    -- body :1267-1459 (vector forms; same bounds -> to_sulv(L) OP to_sulv(R), else all X), tables std_logic_1164-body :118-170
    c15_r := c15_a nor c15_b;
    c15_v(5) := c15_r(3); c15_v(4) := c15_r(2); c15_v(3) := c15_r(1); c15_v(2) := c15_r(0); c15_v(1) := c15_r(-1); c15_v(0) := c15_r(-2);
    chkv(c15_v, "00XXX0", "case 15 ufixed -10WLH nor H1-0XZ");
    -- case 16: ufixed "ZZZZZZ" nor "UUUUUU" = "UUUUUU"
    -- body :1267-1459 (vector forms; same bounds -> to_sulv(L) OP to_sulv(R), else all X), tables std_logic_1164-body :118-170
    c16_r := c16_a nor c16_b;
    c16_v(5) := c16_r(3); c16_v(4) := c16_r(2); c16_v(3) := c16_r(1); c16_v(2) := c16_r(0); c16_v(1) := c16_r(-1); c16_v(0) := c16_r(-2);
    chkv(c16_v, "UUUUUU", "case 16 ufixed ZZZZZZ nor UUUUUU");
    -- case 17: ufixed "011010" xor "110011" = "101001"
    -- body :1267-1459 (vector forms; same bounds -> to_sulv(L) OP to_sulv(R), else all X), tables std_logic_1164-body :118-170
    c17_r := c17_a xor c17_b;
    c17_v(5) := c17_r(3); c17_v(4) := c17_r(2); c17_v(3) := c17_r(1); c17_v(2) := c17_r(0); c17_v(1) := c17_r(-1); c17_v(0) := c17_r(-2);
    chkv(c17_v, "101001", "case 17 ufixed 011010 xor 110011");
    -- case 18: ufixed "1UX0Z1" xor "0101HL" = "1UX1X1"
    -- body :1267-1459 (vector forms; same bounds -> to_sulv(L) OP to_sulv(R), else all X), tables std_logic_1164-body :118-170
    c18_r := c18_a xor c18_b;
    c18_v(5) := c18_r(3); c18_v(4) := c18_r(2); c18_v(3) := c18_r(1); c18_v(2) := c18_r(0); c18_v(1) := c18_r(-1); c18_v(0) := c18_r(-2);
    chkv(c18_v, "1UX1X1", "case 18 ufixed 1UX0Z1 xor 0101HL");
    -- case 19: ufixed "-10WLH" xor "H1-0XZ" = "X0XXXX"
    -- body :1267-1459 (vector forms; same bounds -> to_sulv(L) OP to_sulv(R), else all X), tables std_logic_1164-body :118-170
    c19_r := c19_a xor c19_b;
    c19_v(5) := c19_r(3); c19_v(4) := c19_r(2); c19_v(3) := c19_r(1); c19_v(2) := c19_r(0); c19_v(1) := c19_r(-1); c19_v(0) := c19_r(-2);
    chkv(c19_v, "X0XXXX", "case 19 ufixed -10WLH xor H1-0XZ");
    -- case 20: ufixed "ZZZZZZ" xor "UUUUUU" = "UUUUUU"
    -- body :1267-1459 (vector forms; same bounds -> to_sulv(L) OP to_sulv(R), else all X), tables std_logic_1164-body :118-170
    c20_r := c20_a xor c20_b;
    c20_v(5) := c20_r(3); c20_v(4) := c20_r(2); c20_v(3) := c20_r(1); c20_v(2) := c20_r(0); c20_v(1) := c20_r(-1); c20_v(0) := c20_r(-2);
    chkv(c20_v, "UUUUUU", "case 20 ufixed ZZZZZZ xor UUUUUU");
    -- case 21: ufixed "011010" xnor "110011" = "010110"
    -- body :1267-1459 (vector forms; same bounds -> to_sulv(L) OP to_sulv(R), else all X), tables std_logic_1164-body :118-170
    c21_r := c21_a xnor c21_b;
    c21_v(5) := c21_r(3); c21_v(4) := c21_r(2); c21_v(3) := c21_r(1); c21_v(2) := c21_r(0); c21_v(1) := c21_r(-1); c21_v(0) := c21_r(-2);
    chkv(c21_v, "010110", "case 21 ufixed 011010 xnor 110011");
    -- case 22: ufixed "1UX0Z1" xnor "0101HL" = "0UX0X0"
    -- body :1267-1459 (vector forms; same bounds -> to_sulv(L) OP to_sulv(R), else all X), tables std_logic_1164-body :118-170
    c22_r := c22_a xnor c22_b;
    c22_v(5) := c22_r(3); c22_v(4) := c22_r(2); c22_v(3) := c22_r(1); c22_v(2) := c22_r(0); c22_v(1) := c22_r(-1); c22_v(0) := c22_r(-2);
    chkv(c22_v, "0UX0X0", "case 22 ufixed 1UX0Z1 xnor 0101HL");
    -- case 23: ufixed "-10WLH" xnor "H1-0XZ" = "X1XXXX"
    -- body :1267-1459 (vector forms; same bounds -> to_sulv(L) OP to_sulv(R), else all X), tables std_logic_1164-body :118-170
    c23_r := c23_a xnor c23_b;
    c23_v(5) := c23_r(3); c23_v(4) := c23_r(2); c23_v(3) := c23_r(1); c23_v(2) := c23_r(0); c23_v(1) := c23_r(-1); c23_v(0) := c23_r(-2);
    chkv(c23_v, "X1XXXX", "case 23 ufixed -10WLH xnor H1-0XZ");
    -- case 24: ufixed "ZZZZZZ" xnor "UUUUUU" = "UUUUUU"
    -- body :1267-1459 (vector forms; same bounds -> to_sulv(L) OP to_sulv(R), else all X), tables std_logic_1164-body :118-170
    c24_r := c24_a xnor c24_b;
    c24_v(5) := c24_r(3); c24_v(4) := c24_r(2); c24_v(3) := c24_r(1); c24_v(2) := c24_r(0); c24_v(1) := c24_r(-1); c24_v(0) := c24_r(-2);
    chkv(c24_v, "UUUUUU", "case 24 ufixed ZZZZZZ xnor UUUUUU");
    -- case 25: not ufixed "011010" = "100101"
    -- body :1267-1272 / :1364-1369: not to_sulv(L); not_table std_logic_1164-body :166-170
    c25_r := not c25_a;
    c25_v(5) := c25_r(3); c25_v(4) := c25_r(2); c25_v(3) := c25_r(1); c25_v(2) := c25_r(0); c25_v(1) := c25_r(-1); c25_v(0) := c25_r(-2);
    chkv(c25_v, "100101", "case 25 ufixed not 011010");
    -- case 26: not ufixed "1UX0Z1" = "0UX1X0"
    -- body :1267-1272 / :1364-1369: not to_sulv(L); not_table std_logic_1164-body :166-170
    c26_r := not c26_a;
    c26_v(5) := c26_r(3); c26_v(4) := c26_r(2); c26_v(3) := c26_r(1); c26_v(2) := c26_r(0); c26_v(1) := c26_r(-1); c26_v(0) := c26_r(-2);
    chkv(c26_v, "0UX1X0", "case 26 ufixed not 1UX0Z1");
    -- case 27: not ufixed "-10WLH" = "X01X10"
    -- body :1267-1272 / :1364-1369: not to_sulv(L); not_table std_logic_1164-body :166-170
    c27_r := not c27_a;
    c27_v(5) := c27_r(3); c27_v(4) := c27_r(2); c27_v(3) := c27_r(1); c27_v(2) := c27_r(0); c27_v(1) := c27_r(-1); c27_v(0) := c27_r(-2);
    chkv(c27_v, "X01X10", "case 27 ufixed not -10WLH");
    -- case 28: ufixed and with L bounds (3 downto -2) /= R bounds (2 downto -3)
    -- body :1274-1287: bounds differ -> warning and RESULT := (others => X), result has the range of L (:1286)
    c28_r := c28_a and c28_b;
    c28_v(5) := c28_r(3); c28_v(4) := c28_r(2); c28_v(3) := c28_r(1); c28_v(2) := c28_r(0); c28_v(1) := c28_r(-1); c28_v(0) := c28_r(-2);
    chkv(c28_v, "XXXXXX", "case 28 ufixed and with different bounds");
    if ok then
      report "PASS";
    end if;
    wait;
  end process;
end architecture;


-- ==== e2_audit_fixed_misc_8 ====
-- Package: IEEE.fixed_generic_pkg (via ieee.fixed_pkg), IEEE Std 1076-2019 G.4; audited against the vendored package body
-- (third_party/ieee-derived/2008/ieee/fixed_generic_pkg-body.vhdl). Family: logical operators and or nand nor xor xnor not
-- (vector, mixed std_ulogic and unary reduction forms, body :1267-1786) for ufixed and sfixed. Expected values are derived
-- ufixed with a std_ulogic operand. from the body text and std_logic_1164-body tables cited at each check, never from fsim output.
library ieee;
use ieee.std_logic_1164.all;
use ieee.fixed_pkg.all;

entity e2_audit_fixed_misc_8 is
end entity;

architecture audit of e2_audit_fixed_misc_8 is
begin
  process
    variable ok : boolean := true;
    variable bv : boolean;
    constant c29_a : ufixed(3 downto -2) := "1U0Z-H";
    variable c29_r : ufixed(3 downto -2);
    variable c29_v : std_ulogic_vector(5 downto 0);
    constant c30_a : ufixed(3 downto -2) := "1U0Z-H";
    variable c30_r : ufixed(3 downto -2);
    variable c30_v : std_ulogic_vector(5 downto 0);
    constant c31_a : ufixed(3 downto -2) := "1U0Z-H";
    variable c31_r : ufixed(3 downto -2);
    variable c31_v : std_ulogic_vector(5 downto 0);
    constant c32_a : ufixed(3 downto -2) := "1U0Z-H";
    variable c32_r : ufixed(3 downto -2);
    variable c32_v : std_ulogic_vector(5 downto 0);
    constant c33_a : ufixed(3 downto -2) := "1U0Z-H";
    variable c33_r : ufixed(3 downto -2);
    variable c33_v : std_ulogic_vector(5 downto 0);
    constant c34_a : ufixed(3 downto -2) := "1U0Z-H";
    variable c34_r : ufixed(3 downto -2);
    variable c34_v : std_ulogic_vector(5 downto 0);
    constant c35_a : ufixed(3 downto -2) := "1U0Z-H";
    variable c35_r : ufixed(3 downto -2);
    variable c35_v : std_ulogic_vector(5 downto 0);
    constant c36_a : ufixed(3 downto -2) := "1U0Z-H";
    variable c36_r : ufixed(3 downto -2);
    variable c36_v : std_ulogic_vector(5 downto 0);
    constant c37_a : ufixed(3 downto -2) := "1U0Z-H";
    variable c37_r : ufixed(3 downto -2);
    variable c37_v : std_ulogic_vector(5 downto 0);
    constant c38_a : ufixed(3 downto -2) := "1U0Z-H";
    variable c38_r : ufixed(3 downto -2);
    variable c38_v : std_ulogic_vector(5 downto 0);
    constant c39_a : ufixed(3 downto -2) := "1U0Z-H";
    variable c39_r : ufixed(3 downto -2);
    variable c39_v : std_ulogic_vector(5 downto 0);
    constant c40_a : ufixed(3 downto -2) := "1U0Z-H";
    variable c40_r : ufixed(3 downto -2);
    variable c40_v : std_ulogic_vector(5 downto 0);
    constant c41_a : ufixed(3 downto -2) := "1U0Z-H";
    variable c41_r : ufixed(3 downto -2);
    variable c41_v : std_ulogic_vector(5 downto 0);
    constant c42_a : ufixed(3 downto -2) := "1U0Z-H";
    variable c42_r : ufixed(3 downto -2);
    variable c42_v : std_ulogic_vector(5 downto 0);
    constant c43_a : ufixed(3 downto -2) := "1U0Z-H";
    variable c43_r : ufixed(3 downto -2);
    variable c43_v : std_ulogic_vector(5 downto 0);
    constant c44_a : ufixed(3 downto -2) := "1U0Z-H";
    variable c44_r : ufixed(3 downto -2);
    variable c44_v : std_ulogic_vector(5 downto 0);
    constant c45_a : ufixed(3 downto -2) := "1U0Z-H";
    variable c45_r : ufixed(3 downto -2);
    variable c45_v : std_ulogic_vector(5 downto 0);
    constant c46_a : ufixed(3 downto -2) := "1U0Z-H";
    variable c46_r : ufixed(3 downto -2);
    variable c46_v : std_ulogic_vector(5 downto 0);
    constant c47_a : ufixed(3 downto -2) := "1U0Z-H";
    variable c47_r : ufixed(3 downto -2);
    variable c47_v : std_ulogic_vector(5 downto 0);
    constant c48_a : ufixed(3 downto -2) := "1U0Z-H";
    variable c48_r : ufixed(3 downto -2);
    variable c48_v : std_ulogic_vector(5 downto 0);
    constant c49_a : ufixed(3 downto -2) := "1U0Z-H";
    variable c49_r : ufixed(3 downto -2);
    variable c49_v : std_ulogic_vector(5 downto 0);
    constant c50_a : ufixed(3 downto -2) := "1U0Z-H";
    variable c50_r : ufixed(3 downto -2);
    variable c50_v : std_ulogic_vector(5 downto 0);
    constant c51_a : ufixed(3 downto -2) := "1U0Z-H";
    variable c51_r : ufixed(3 downto -2);
    variable c51_v : std_ulogic_vector(5 downto 0);
    constant c52_a : ufixed(3 downto -2) := "1U0Z-H";
    variable c52_r : ufixed(3 downto -2);
    variable c52_v : std_ulogic_vector(5 downto 0);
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
    -- case 29: '1' and ufixed "1U0Z-H" = "1U0XX1"
    -- body :1462-1520 (std_ulogic, fixed): result(i) := L OP R(i), tables std_logic_1164-body :118-170
    c29_r := '1' and c29_a;
    c29_v(5) := c29_r(3); c29_v(4) := c29_r(2); c29_v(3) := c29_r(1); c29_v(2) := c29_r(0); c29_v(1) := c29_r(-1); c29_v(0) := c29_r(-2);
    chkv(c29_v, "1U0XX1", "case 29 ufixed scalar 1 and");
    -- case 30: ufixed "1U0Z-H" and '1' = "1U0XX1"
    -- body :1462-1620 (fixed, std_ulogic): result(i) := L(i) OP R, tables std_logic_1164-body :118-170
    c30_r := c30_a and '1';
    c30_v(5) := c30_r(3); c30_v(4) := c30_r(2); c30_v(3) := c30_r(1); c30_v(2) := c30_r(0); c30_v(1) := c30_r(-1); c30_v(0) := c30_r(-2);
    chkv(c30_v, "1U0XX1", "case 30 ufixed and scalar 1");
    -- case 31: 'X' and ufixed "1U0Z-H" = "XU0XXX"
    -- body :1462-1520 (std_ulogic, fixed): result(i) := L OP R(i), tables std_logic_1164-body :118-170
    c31_r := 'X' and c31_a;
    c31_v(5) := c31_r(3); c31_v(4) := c31_r(2); c31_v(3) := c31_r(1); c31_v(2) := c31_r(0); c31_v(1) := c31_r(-1); c31_v(0) := c31_r(-2);
    chkv(c31_v, "XU0XXX", "case 31 ufixed scalar X and");
    -- case 32: ufixed "1U0Z-H" and 'X' = "XU0XXX"
    -- body :1462-1620 (fixed, std_ulogic): result(i) := L(i) OP R, tables std_logic_1164-body :118-170
    c32_r := c32_a and 'X';
    c32_v(5) := c32_r(3); c32_v(4) := c32_r(2); c32_v(3) := c32_r(1); c32_v(2) := c32_r(0); c32_v(1) := c32_r(-1); c32_v(0) := c32_r(-2);
    chkv(c32_v, "XU0XXX", "case 32 ufixed and scalar X");
    -- case 33: '1' or ufixed "1U0Z-H" = "111111"
    -- body :1462-1520 (std_ulogic, fixed): result(i) := L OP R(i), tables std_logic_1164-body :118-170
    c33_r := '1' or c33_a;
    c33_v(5) := c33_r(3); c33_v(4) := c33_r(2); c33_v(3) := c33_r(1); c33_v(2) := c33_r(0); c33_v(1) := c33_r(-1); c33_v(0) := c33_r(-2);
    chkv(c33_v, "111111", "case 33 ufixed scalar 1 or");
    -- case 34: ufixed "1U0Z-H" or '1' = "111111"
    -- body :1462-1620 (fixed, std_ulogic): result(i) := L(i) OP R, tables std_logic_1164-body :118-170
    c34_r := c34_a or '1';
    c34_v(5) := c34_r(3); c34_v(4) := c34_r(2); c34_v(3) := c34_r(1); c34_v(2) := c34_r(0); c34_v(1) := c34_r(-1); c34_v(0) := c34_r(-2);
    chkv(c34_v, "111111", "case 34 ufixed or scalar 1");
    -- case 35: 'X' or ufixed "1U0Z-H" = "1UXXX1"
    -- body :1462-1520 (std_ulogic, fixed): result(i) := L OP R(i), tables std_logic_1164-body :118-170
    c35_r := 'X' or c35_a;
    c35_v(5) := c35_r(3); c35_v(4) := c35_r(2); c35_v(3) := c35_r(1); c35_v(2) := c35_r(0); c35_v(1) := c35_r(-1); c35_v(0) := c35_r(-2);
    chkv(c35_v, "1UXXX1", "case 35 ufixed scalar X or");
    -- case 36: ufixed "1U0Z-H" or 'X' = "1UXXX1"
    -- body :1462-1620 (fixed, std_ulogic): result(i) := L(i) OP R, tables std_logic_1164-body :118-170
    c36_r := c36_a or 'X';
    c36_v(5) := c36_r(3); c36_v(4) := c36_r(2); c36_v(3) := c36_r(1); c36_v(2) := c36_r(0); c36_v(1) := c36_r(-1); c36_v(0) := c36_r(-2);
    chkv(c36_v, "1UXXX1", "case 36 ufixed or scalar X");
    -- case 37: '1' xor ufixed "1U0Z-H" = "0U1XX0"
    -- body :1462-1520 (std_ulogic, fixed): result(i) := L OP R(i), tables std_logic_1164-body :118-170
    c37_r := '1' xor c37_a;
    c37_v(5) := c37_r(3); c37_v(4) := c37_r(2); c37_v(3) := c37_r(1); c37_v(2) := c37_r(0); c37_v(1) := c37_r(-1); c37_v(0) := c37_r(-2);
    chkv(c37_v, "0U1XX0", "case 37 ufixed scalar 1 xor");
    -- case 38: ufixed "1U0Z-H" xor '1' = "0U1XX0"
    -- body :1462-1620 (fixed, std_ulogic): result(i) := L(i) OP R, tables std_logic_1164-body :118-170
    c38_r := c38_a xor '1';
    c38_v(5) := c38_r(3); c38_v(4) := c38_r(2); c38_v(3) := c38_r(1); c38_v(2) := c38_r(0); c38_v(1) := c38_r(-1); c38_v(0) := c38_r(-2);
    chkv(c38_v, "0U1XX0", "case 38 ufixed xor scalar 1");
    -- case 39: 'X' xor ufixed "1U0Z-H" = "XUXXXX"
    -- body :1462-1520 (std_ulogic, fixed): result(i) := L OP R(i), tables std_logic_1164-body :118-170
    c39_r := 'X' xor c39_a;
    c39_v(5) := c39_r(3); c39_v(4) := c39_r(2); c39_v(3) := c39_r(1); c39_v(2) := c39_r(0); c39_v(1) := c39_r(-1); c39_v(0) := c39_r(-2);
    chkv(c39_v, "XUXXXX", "case 39 ufixed scalar X xor");
    -- case 40: ufixed "1U0Z-H" xor 'X' = "XUXXXX"
    -- body :1462-1620 (fixed, std_ulogic): result(i) := L(i) OP R, tables std_logic_1164-body :118-170
    c40_r := c40_a xor 'X';
    c40_v(5) := c40_r(3); c40_v(4) := c40_r(2); c40_v(3) := c40_r(1); c40_v(2) := c40_r(0); c40_v(1) := c40_r(-1); c40_v(0) := c40_r(-2);
    chkv(c40_v, "XUXXXX", "case 40 ufixed xor scalar X");
    -- case 41: '1' nand ufixed "1U0Z-H" = "0U1XX0"
    -- body :1462-1520 (std_ulogic, fixed): result(i) := L OP R(i), tables std_logic_1164-body :118-170
    c41_r := '1' nand c41_a;
    c41_v(5) := c41_r(3); c41_v(4) := c41_r(2); c41_v(3) := c41_r(1); c41_v(2) := c41_r(0); c41_v(1) := c41_r(-1); c41_v(0) := c41_r(-2);
    chkv(c41_v, "0U1XX0", "case 41 ufixed scalar 1 nand");
    -- case 42: ufixed "1U0Z-H" nand '1' = "0U1XX0"
    -- body :1462-1620 (fixed, std_ulogic): result(i) := L(i) OP R, tables std_logic_1164-body :118-170
    c42_r := c42_a nand '1';
    c42_v(5) := c42_r(3); c42_v(4) := c42_r(2); c42_v(3) := c42_r(1); c42_v(2) := c42_r(0); c42_v(1) := c42_r(-1); c42_v(0) := c42_r(-2);
    chkv(c42_v, "0U1XX0", "case 42 ufixed nand scalar 1");
    -- case 43: 'X' nand ufixed "1U0Z-H" = "XU1XXX"
    -- body :1462-1520 (std_ulogic, fixed): result(i) := L OP R(i), tables std_logic_1164-body :118-170
    c43_r := 'X' nand c43_a;
    c43_v(5) := c43_r(3); c43_v(4) := c43_r(2); c43_v(3) := c43_r(1); c43_v(2) := c43_r(0); c43_v(1) := c43_r(-1); c43_v(0) := c43_r(-2);
    chkv(c43_v, "XU1XXX", "case 43 ufixed scalar X nand");
    -- case 44: ufixed "1U0Z-H" nand 'X' = "XU1XXX"
    -- body :1462-1620 (fixed, std_ulogic): result(i) := L(i) OP R, tables std_logic_1164-body :118-170
    c44_r := c44_a nand 'X';
    c44_v(5) := c44_r(3); c44_v(4) := c44_r(2); c44_v(3) := c44_r(1); c44_v(2) := c44_r(0); c44_v(1) := c44_r(-1); c44_v(0) := c44_r(-2);
    chkv(c44_v, "XU1XXX", "case 44 ufixed nand scalar X");
    -- case 45: '1' nor ufixed "1U0Z-H" = "000000"
    -- body :1462-1520 (std_ulogic, fixed): result(i) := L OP R(i), tables std_logic_1164-body :118-170
    c45_r := '1' nor c45_a;
    c45_v(5) := c45_r(3); c45_v(4) := c45_r(2); c45_v(3) := c45_r(1); c45_v(2) := c45_r(0); c45_v(1) := c45_r(-1); c45_v(0) := c45_r(-2);
    chkv(c45_v, "000000", "case 45 ufixed scalar 1 nor");
    -- case 46: ufixed "1U0Z-H" nor '1' = "000000"
    -- body :1462-1620 (fixed, std_ulogic): result(i) := L(i) OP R, tables std_logic_1164-body :118-170
    c46_r := c46_a nor '1';
    c46_v(5) := c46_r(3); c46_v(4) := c46_r(2); c46_v(3) := c46_r(1); c46_v(2) := c46_r(0); c46_v(1) := c46_r(-1); c46_v(0) := c46_r(-2);
    chkv(c46_v, "000000", "case 46 ufixed nor scalar 1");
    -- case 47: 'X' nor ufixed "1U0Z-H" = "0UXXX0"
    -- body :1462-1520 (std_ulogic, fixed): result(i) := L OP R(i), tables std_logic_1164-body :118-170
    c47_r := 'X' nor c47_a;
    c47_v(5) := c47_r(3); c47_v(4) := c47_r(2); c47_v(3) := c47_r(1); c47_v(2) := c47_r(0); c47_v(1) := c47_r(-1); c47_v(0) := c47_r(-2);
    chkv(c47_v, "0UXXX0", "case 47 ufixed scalar X nor");
    -- case 48: ufixed "1U0Z-H" nor 'X' = "0UXXX0"
    -- body :1462-1620 (fixed, std_ulogic): result(i) := L(i) OP R, tables std_logic_1164-body :118-170
    c48_r := c48_a nor 'X';
    c48_v(5) := c48_r(3); c48_v(4) := c48_r(2); c48_v(3) := c48_r(1); c48_v(2) := c48_r(0); c48_v(1) := c48_r(-1); c48_v(0) := c48_r(-2);
    chkv(c48_v, "0UXXX0", "case 48 ufixed nor scalar X");
    -- case 49: '1' xnor ufixed "1U0Z-H" = "1U0XX1"
    -- body :1462-1520 (std_ulogic, fixed): result(i) := L OP R(i), tables std_logic_1164-body :118-170
    c49_r := '1' xnor c49_a;
    c49_v(5) := c49_r(3); c49_v(4) := c49_r(2); c49_v(3) := c49_r(1); c49_v(2) := c49_r(0); c49_v(1) := c49_r(-1); c49_v(0) := c49_r(-2);
    chkv(c49_v, "1U0XX1", "case 49 ufixed scalar 1 xnor");
    -- case 50: ufixed "1U0Z-H" xnor '1' = "1U0XX1"
    -- body :1462-1620 (fixed, std_ulogic): result(i) := L(i) OP R, tables std_logic_1164-body :118-170
    c50_r := c50_a xnor '1';
    c50_v(5) := c50_r(3); c50_v(4) := c50_r(2); c50_v(3) := c50_r(1); c50_v(2) := c50_r(0); c50_v(1) := c50_r(-1); c50_v(0) := c50_r(-2);
    chkv(c50_v, "1U0XX1", "case 50 ufixed xnor scalar 1");
    -- case 51: 'X' xnor ufixed "1U0Z-H" = "XUXXXX"
    -- body :1462-1520 (std_ulogic, fixed): result(i) := L OP R(i), tables std_logic_1164-body :118-170
    c51_r := 'X' xnor c51_a;
    c51_v(5) := c51_r(3); c51_v(4) := c51_r(2); c51_v(3) := c51_r(1); c51_v(2) := c51_r(0); c51_v(1) := c51_r(-1); c51_v(0) := c51_r(-2);
    chkv(c51_v, "XUXXXX", "case 51 ufixed scalar X xnor");
    -- case 52: ufixed "1U0Z-H" xnor 'X' = "XUXXXX"
    -- body :1462-1620 (fixed, std_ulogic): result(i) := L(i) OP R, tables std_logic_1164-body :118-170
    c52_r := c52_a xnor 'X';
    c52_v(5) := c52_r(3); c52_v(4) := c52_r(2); c52_v(3) := c52_r(1); c52_v(2) := c52_r(0); c52_v(1) := c52_r(-1); c52_v(0) := c52_r(-2);
    chkv(c52_v, "XUXXXX", "case 52 ufixed xnor scalar X");
    if ok then
      report "PASS";
    end if;
    wait;
  end process;
end architecture;


-- ==== e2_audit_fixed_misc_9 ====
-- Package: IEEE.fixed_generic_pkg (via ieee.fixed_pkg), IEEE Std 1076-2019 G.4; audited against the vendored package body
-- (third_party/ieee-derived/2008/ieee/fixed_generic_pkg-body.vhdl). Family: logical operators and or nand nor xor xnor not
-- (vector, mixed std_ulogic and unary reduction forms, body :1267-1786) for ufixed and sfixed. Expected values are derived
-- ufixed unary reductions. from the body text and std_logic_1164-body tables cited at each check, never from fsim output.
library ieee;
use ieee.std_logic_1164.all;
use ieee.fixed_pkg.all;

entity e2_audit_fixed_misc_9 is
end entity;

architecture audit of e2_audit_fixed_misc_9 is
begin
  process
    variable ok : boolean := true;
    variable bv : boolean;
    constant c53_a : ufixed(3 downto -2) := "111111";
    variable c53_u : std_ulogic;
    constant c54_a : ufixed(3 downto -2) := "011010";
    variable c54_u : std_ulogic;
    constant c55_a : ufixed(3 downto -2) := "000000";
    variable c55_u : std_ulogic;
    constant c56_a : ufixed(3 downto -2) := "1UX0Z1";
    variable c56_u : std_ulogic;
    constant c57_a : ufixed(3 downto -2) := "111111";
    variable c57_u : std_ulogic;
    constant c58_a : ufixed(3 downto -2) := "011010";
    variable c58_u : std_ulogic;
    constant c59_a : ufixed(3 downto -2) := "000000";
    variable c59_u : std_ulogic;
    constant c60_a : ufixed(3 downto -2) := "1UX0Z1";
    variable c60_u : std_ulogic;
    constant c61_a : ufixed(3 downto -2) := "111111";
    variable c61_u : std_ulogic;
    constant c62_a : ufixed(3 downto -2) := "011010";
    variable c62_u : std_ulogic;
    constant c63_a : ufixed(3 downto -2) := "000000";
    variable c63_u : std_ulogic;
    constant c64_a : ufixed(3 downto -2) := "1UX0Z1";
    variable c64_u : std_ulogic;
    constant c65_a : ufixed(3 downto -2) := "111111";
    variable c65_u : std_ulogic;
    constant c66_a : ufixed(3 downto -2) := "011010";
    variable c66_u : std_ulogic;
    constant c67_a : ufixed(3 downto -2) := "000000";
    variable c67_u : std_ulogic;
    constant c68_a : ufixed(3 downto -2) := "1UX0Z1";
    variable c68_u : std_ulogic;
    constant c69_a : ufixed(3 downto -2) := "111111";
    variable c69_u : std_ulogic;
    constant c70_a : ufixed(3 downto -2) := "011010";
    variable c70_u : std_ulogic;
    constant c71_a : ufixed(3 downto -2) := "000000";
    variable c71_u : std_ulogic;
    constant c72_a : ufixed(3 downto -2) := "1UX0Z1";
    variable c72_u : std_ulogic;
    constant c73_a : ufixed(3 downto -2) := "111111";
    variable c73_u : std_ulogic;
    constant c74_a : ufixed(3 downto -2) := "011010";
    variable c74_u : std_ulogic;
    constant c75_a : ufixed(3 downto -2) := "000000";
    variable c75_u : std_ulogic;
    constant c76_a : ufixed(3 downto -2) := "1UX0Z1";
    variable c76_u : std_ulogic;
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
    -- case 53: unary and ufixed "111111" = '1'
    -- body :1727-1786 -> std_logic_1164-body "and" :509-516 .. "xnor" :569-576 (fold from the low index, init 1 for and/nand, 0 otherwise)
    c53_u := and c53_a;
    chku(c53_u, '1', "case 53 ufixed reduction and 111111");
    -- case 54: unary and ufixed "011010" = '0'
    -- body :1727-1786 -> std_logic_1164-body "and" :509-516 .. "xnor" :569-576 (fold from the low index, init 1 for and/nand, 0 otherwise)
    c54_u := and c54_a;
    chku(c54_u, '0', "case 54 ufixed reduction and 011010");
    -- case 55: unary and ufixed "000000" = '0'
    -- body :1727-1786 -> std_logic_1164-body "and" :509-516 .. "xnor" :569-576 (fold from the low index, init 1 for and/nand, 0 otherwise)
    c55_u := and c55_a;
    chku(c55_u, '0', "case 55 ufixed reduction and 000000");
    -- case 56: unary and ufixed "1UX0Z1" = '0'
    -- body :1727-1786 -> std_logic_1164-body "and" :509-516 .. "xnor" :569-576 (fold from the low index, init 1 for and/nand, 0 otherwise)
    c56_u := and c56_a;
    chku(c56_u, '0', "case 56 ufixed reduction and 1UX0Z1");
    -- case 57: unary or ufixed "111111" = '1'
    -- body :1727-1786 -> std_logic_1164-body "and" :509-516 .. "xnor" :569-576 (fold from the low index, init 1 for and/nand, 0 otherwise)
    c57_u := or c57_a;
    chku(c57_u, '1', "case 57 ufixed reduction or 111111");
    -- case 58: unary or ufixed "011010" = '1'
    -- body :1727-1786 -> std_logic_1164-body "and" :509-516 .. "xnor" :569-576 (fold from the low index, init 1 for and/nand, 0 otherwise)
    c58_u := or c58_a;
    chku(c58_u, '1', "case 58 ufixed reduction or 011010");
    -- case 59: unary or ufixed "000000" = '0'
    -- body :1727-1786 -> std_logic_1164-body "and" :509-516 .. "xnor" :569-576 (fold from the low index, init 1 for and/nand, 0 otherwise)
    c59_u := or c59_a;
    chku(c59_u, '0', "case 59 ufixed reduction or 000000");
    -- case 60: unary or ufixed "1UX0Z1" = '1'
    -- body :1727-1786 -> std_logic_1164-body "and" :509-516 .. "xnor" :569-576 (fold from the low index, init 1 for and/nand, 0 otherwise)
    c60_u := or c60_a;
    chku(c60_u, '1', "case 60 ufixed reduction or 1UX0Z1");
    -- case 61: unary nand ufixed "111111" = '0'
    -- body :1727-1786 -> std_logic_1164-body "and" :509-516 .. "xnor" :569-576 (fold from the low index, init 1 for and/nand, 0 otherwise)
    c61_u := nand c61_a;
    chku(c61_u, '0', "case 61 ufixed reduction nand 111111");
    -- case 62: unary nand ufixed "011010" = '1'
    -- body :1727-1786 -> std_logic_1164-body "and" :509-516 .. "xnor" :569-576 (fold from the low index, init 1 for and/nand, 0 otherwise)
    c62_u := nand c62_a;
    chku(c62_u, '1', "case 62 ufixed reduction nand 011010");
    -- case 63: unary nand ufixed "000000" = '1'
    -- body :1727-1786 -> std_logic_1164-body "and" :509-516 .. "xnor" :569-576 (fold from the low index, init 1 for and/nand, 0 otherwise)
    c63_u := nand c63_a;
    chku(c63_u, '1', "case 63 ufixed reduction nand 000000");
    -- case 64: unary nand ufixed "1UX0Z1" = '1'
    -- body :1727-1786 -> std_logic_1164-body "and" :509-516 .. "xnor" :569-576 (fold from the low index, init 1 for and/nand, 0 otherwise)
    c64_u := nand c64_a;
    chku(c64_u, '1', "case 64 ufixed reduction nand 1UX0Z1");
    -- case 65: unary nor ufixed "111111" = '0'
    -- body :1727-1786 -> std_logic_1164-body "and" :509-516 .. "xnor" :569-576 (fold from the low index, init 1 for and/nand, 0 otherwise)
    c65_u := nor c65_a;
    chku(c65_u, '0', "case 65 ufixed reduction nor 111111");
    -- case 66: unary nor ufixed "011010" = '0'
    -- body :1727-1786 -> std_logic_1164-body "and" :509-516 .. "xnor" :569-576 (fold from the low index, init 1 for and/nand, 0 otherwise)
    c66_u := nor c66_a;
    chku(c66_u, '0', "case 66 ufixed reduction nor 011010");
    -- case 67: unary nor ufixed "000000" = '1'
    -- body :1727-1786 -> std_logic_1164-body "and" :509-516 .. "xnor" :569-576 (fold from the low index, init 1 for and/nand, 0 otherwise)
    c67_u := nor c67_a;
    chku(c67_u, '1', "case 67 ufixed reduction nor 000000");
    -- case 68: unary nor ufixed "1UX0Z1" = '0'
    -- body :1727-1786 -> std_logic_1164-body "and" :509-516 .. "xnor" :569-576 (fold from the low index, init 1 for and/nand, 0 otherwise)
    c68_u := nor c68_a;
    chku(c68_u, '0', "case 68 ufixed reduction nor 1UX0Z1");
    -- case 69: unary xor ufixed "111111" = '0'
    -- body :1727-1786 -> std_logic_1164-body "and" :509-516 .. "xnor" :569-576 (fold from the low index, init 1 for and/nand, 0 otherwise)
    c69_u := xor c69_a;
    chku(c69_u, '0', "case 69 ufixed reduction xor 111111");
    -- case 70: unary xor ufixed "011010" = '1'
    -- body :1727-1786 -> std_logic_1164-body "and" :509-516 .. "xnor" :569-576 (fold from the low index, init 1 for and/nand, 0 otherwise)
    c70_u := xor c70_a;
    chku(c70_u, '1', "case 70 ufixed reduction xor 011010");
    -- case 71: unary xor ufixed "000000" = '0'
    -- body :1727-1786 -> std_logic_1164-body "and" :509-516 .. "xnor" :569-576 (fold from the low index, init 1 for and/nand, 0 otherwise)
    c71_u := xor c71_a;
    chku(c71_u, '0', "case 71 ufixed reduction xor 000000");
    -- case 72: unary xor ufixed "1UX0Z1" = 'U'
    -- body :1727-1786 -> std_logic_1164-body "and" :509-516 .. "xnor" :569-576 (fold from the low index, init 1 for and/nand, 0 otherwise)
    c72_u := xor c72_a;
    chku(c72_u, 'U', "case 72 ufixed reduction xor 1UX0Z1");
    -- case 73: unary xnor ufixed "111111" = '1'
    -- body :1727-1786 -> std_logic_1164-body "and" :509-516 .. "xnor" :569-576 (fold from the low index, init 1 for and/nand, 0 otherwise)
    c73_u := xnor c73_a;
    chku(c73_u, '1', "case 73 ufixed reduction xnor 111111");
    -- case 74: unary xnor ufixed "011010" = '0'
    -- body :1727-1786 -> std_logic_1164-body "and" :509-516 .. "xnor" :569-576 (fold from the low index, init 1 for and/nand, 0 otherwise)
    c74_u := xnor c74_a;
    chku(c74_u, '0', "case 74 ufixed reduction xnor 011010");
    -- case 75: unary xnor ufixed "000000" = '1'
    -- body :1727-1786 -> std_logic_1164-body "and" :509-516 .. "xnor" :569-576 (fold from the low index, init 1 for and/nand, 0 otherwise)
    c75_u := xnor c75_a;
    chku(c75_u, '1', "case 75 ufixed reduction xnor 000000");
    -- case 76: unary xnor ufixed "1UX0Z1" = 'U'
    -- body :1727-1786 -> std_logic_1164-body "and" :509-516 .. "xnor" :569-576 (fold from the low index, init 1 for and/nand, 0 otherwise)
    c76_u := xnor c76_a;
    chku(c76_u, 'U', "case 76 ufixed reduction xnor 1UX0Z1");
    if ok then
      report "PASS";
    end if;
    wait;
  end process;
end architecture;


-- ==== e3_fixed_local_instance ====
-- BD2 E3 W3: native IEEE.FIXED_GENERIC_PKG subprograms called through LOCAL package
-- instances (IEEE 1076-2019 4.9) whose generics differ from the defaults. The
-- instance's generics are the defaults of the trailing formals of RESIZE, TO_INTEGER,
-- TO_UFIXED, so each result below differs between the two instances.
-- Expected values are derived from the package body
-- third_party/ieee-1076-2019/ieee/fixed_generic_pkg-body.vhdl (G.4); each check cites
-- the body lines of the algorithm it follows.
library ieee;
use ieee.std_logic_1164.all;
use ieee.fixed_float_types.all;

entity e3_fixed_local_instance is
end entity;

architecture test of e3_fixed_local_instance is
    -- Truncating, wrapping, silent.
    package my_trunc is new ieee.fixed_generic_pkg
        generic map (fixed_round_style => fixed_truncate,
            fixed_overflow_style => fixed_wrap,
            fixed_guard_bits => 3, no_warning => true);
    -- Rounding, saturating (the package defaults written out).
    package my_near is new ieee.fixed_generic_pkg
        generic map (fixed_round_style => fixed_round,
            fixed_overflow_style => fixed_saturate,
            fixed_guard_bits => 3, no_warning => false);
begin
    process
        variable ok : boolean := true;
        procedure check (cond : boolean; msg : string) is
        begin
            assert cond report msg severity error;
            if not cond then ok := false; end if;
        end procedure;
        -- 5.75 = 0101.11, -2.25 = 1101.11, 9.5 = 1001.10, 5.5 = 00101.1
        variable ta : my_trunc.ufixed(3 downto -2) := "010111";
        variable ts : my_trunc.sfixed(3 downto -2) := "110111";
        variable tb : my_trunc.ufixed(3 downto -2) := "100110";
        variable tc : my_trunc.sfixed(4 downto -1) := "001011";
        variable tr1 : my_trunc.ufixed(3 downto 0);
        variable tr4 : my_trunc.ufixed(2 downto 0);
        variable tr5 : my_trunc.sfixed(2 downto 0);
        variable tr6 : my_trunc.ufixed(3 downto 0);
        variable tr7 : my_trunc.ufixed(3 downto 0);
        variable na : my_near.ufixed(3 downto -2) := "010111";
        variable ns : my_near.sfixed(3 downto -2) := "110111";
        variable nb : my_near.ufixed(3 downto -2) := "100110";
        variable nc : my_near.sfixed(4 downto -1) := "001011";
        variable nr1 : my_near.ufixed(3 downto 0);
        variable nr4 : my_near.ufixed(2 downto 0);
        variable nr5 : my_near.sfixed(2 downto 0);
        variable nr7 : my_near.ufixed(3 downto 0);
    begin
        -- my_trunc: fixed_truncate, fixed_wrap.
        -- RESIZE (ufixed) body :3312-3375: arghigh 3, arglow -2, left 3, right 0: the final
        -- branch (:3357-3363) copies invec(3 downto 0) = 0101 and sets needs_rounding only
        -- for fixed_round, so the result is 0101.
        tr1 := my_trunc.resize(ta, 3, 0);
        check(std_logic_vector(tr1) = "0101", "trunc resize 5.75 got " & my_trunc.to_string(tr1));
        -- TO_INTEGER (ufixed) :3157-3186 resizes to (4 downto 0) with the instance styles:
        -- 00101 = 5.
        check(my_trunc.to_integer(ta) = 5, "trunc to_integer 5.75 got "
            & integer'image(my_trunc.to_integer(ta)));
        -- TO_INTEGER (sfixed) :3188-3216; RESIZE (sfixed) :3377-3472, final branch
        -- (:3451-3462): result(3 downto 0) = 1101, no rounding, sign extension of bit 4:
        -- 11101 = -3.
        check(my_trunc.to_integer(ts) = -3, "trunc to_integer -2.25 got "
            & integer'image(my_trunc.to_integer(ts)));
        -- RESIZE (ufixed) to (2 downto 0) of 9.5: arghigh 3 > left 2 (:3341-3354); the style
        -- is fixed_wrap, so no saturation; result(2 downto 0) = invec(2 downto 0) = 001.
        tr4 := my_trunc.resize(tb, 2, 0);
        check(std_logic_vector(tr4) = "001", "trunc resize 9.5 wrap got " & my_trunc.to_string(tr4));
        -- RESIZE (sfixed) to (2 downto 0) of 5.5 (00101.1): arghigh 4 > left 2, sign 0,
        -- reduced = or(invec(3 downto 2)) = 1 (:3420-3426) but fixed_wrap does not saturate:
        -- right 0 > arglow -1: result = invec(2 downto 0) = 101, no rounding.
        tr5 := my_trunc.resize(tc, 2, 0);
        check(std_logic_vector(tr5) = "101", "trunc resize 5.5 wrap got " & my_trunc.to_string(tr5));
        -- TO_UFIXED (NATURAL) :2455-2500 of 20 = 10100 into 4 integer bits: the loop leaves
        -- argx = 1 /= 0 (:2482), fixed_wrap does not return saturate (:2487-2489), the 4 bits
        -- 0100 are resized unchanged: 0100.
        tr6 := my_trunc.to_ufixed(20, 3, 0);
        check(std_logic_vector(tr6) = "0100", "trunc to_ufixed 20 got " & my_trunc.to_string(tr6));
        -- TO_UFIXED (REAL) :2561-2617 of 2.8125 with 3 guard bits: Xresult = 0010.110
        -- (2 + 0.5 + 0.25, the remaining 0.0625 is lost); round_style fixed_truncate takes
        -- Xresult(3 downto 0) = 0010 (:2607-2614).
        tr7 := my_trunc.to_ufixed(2.8125, 3, 0);
        check(std_logic_vector(tr7) = "0010", "trunc to_ufixed 2.8125 got " & my_trunc.to_string(tr7));

        -- my_near: fixed_round, fixed_saturate.
        -- RESIZE (ufixed) :3357-3363 with needs_rounding; round_fixed (:191-221): the
        -- remainder 11 has its top bit set and a further 1, so rounds = true, round_up of
        -- 0101 is 0110.
        nr1 := my_near.resize(na, 3, 0);
        check(std_logic_vector(nr1) = "0110", "near resize 5.75 got " & my_near.to_string(nr1));
        -- TO_INTEGER (ufixed): resize to (4 downto 0), 00110 = 6.
        check(my_near.to_integer(na) = 6, "near to_integer 5.75 got "
            & integer'image(my_near.to_integer(na)));
        -- TO_INTEGER (sfixed): result 11101 then round_fixed (sfixed, :224-260): remainder
        -- 11 rounds (arg(low) = 1), round_up gives 11110 = -2.
        check(my_near.to_integer(ns) = -2, "near to_integer -2.25 got "
            & integer'image(my_near.to_integer(ns)));
        -- RESIZE (ufixed) 9.5 to (2 downto 0): fixed_saturate and or(invec(3 downto 3)) = 1
        -- (:3341-3346) give saturate (2, 0) = 111.
        nr4 := my_near.resize(nb, 2, 0);
        check(std_logic_vector(nr4) = "111", "near resize 9.5 saturate got " & my_near.to_string(nr4));
        -- RESIZE (sfixed) 5.5 to (2 downto 0): saturate positive (:3420-3426) = 011.
        nr5 := my_near.resize(nc, 2, 0);
        check(std_logic_vector(nr5) = "011", "near resize 5.5 saturate got " & my_near.to_string(nr5));
        -- TO_UFIXED (REAL) 2.8125: Xresult = 0010.110, guard_bits > 0 and fixed_round:
        -- round_fixed (0010, remainder 110) rounds (top bit set, a further 1): 0011.
        nr7 := my_near.to_ufixed(2.8125, 3, 0);
        check(std_logic_vector(nr7) = "0011", "near to_ufixed 2.8125 got " & my_near.to_string(nr7));
        if ok then report "PASS"; end if;
        wait;
    end process;
end architecture;


-- ==== vhdl_fixed_relation_widths_20261025 ====
-- FIXED_GENERIC_PKG declares the relational operators of UFIXED and SFIXED,
-- which compare values at a common binary point (IEEE 1076-2019 G.4), so
-- operands of different index ranges compare by value, not as arrays.
library ieee;
use ieee.std_logic_1164.all;
use ieee.fixed_pkg.all;

entity vhdl_fixed_relation_widths_20261025 is
end entity;

architecture test of vhdl_fixed_relation_widths_20261025 is
begin
    process
        variable x, y, z : ufixed(7 downto -3) := (others => '0');
        variable s : ufixed(8 downto -3);
    begin
        x := to_ufixed(5, 7, -3);
        y := to_ufixed(6, 7, -3);
        z := to_ufixed(11, 7, -3);
        s := x + y;
        assert x + y = z report "x + y = z compared as arrays" severity failure;
        assert s = z report "s = z compared as arrays" severity failure;
        assert not (x + y /= z) report "x + y /= z" severity failure;
        assert not (x + y < z) report "x + y < z" severity failure;
        assert x + y <= z report "x + y <= z" severity failure;
        assert x < s report "x < s" severity failure;
        report "PASS" severity note;
        wait;
    end process;
end architecture;


-- ==== vhdl_fixed_to_slv_20261128 ====
-- IEEE 1076-2008 16.10, fixed_generic_pkg TO_SLV / TO_SULV and the alias
-- TO_STDLOGICVECTOR: the result is a STD_LOGIC_VECTOR (ARG'LENGTH-1
-- downto 0) holding ARG's elements unchanged, left element first,
-- metavalues included, for UFIXED and SFIXED variables and signals.
-- Values from the package body, confirmed on Vivado xsim 2025.2.1.
library ieee;
use ieee.std_logic_1164.all;
use ieee.fixed_pkg.all;

entity vhdl_fixed_to_slv is
end entity;

architecture sim of vhdl_fixed_to_slv is
  signal us : ufixed(3 downto -2) := "011100";
  signal ss : sfixed(1 downto -3) := "10110";
begin
  process
    variable u : ufixed(3 downto -2) := "01X1H0";
    variable s : sfixed(3 downto -2) := "110010";
    variable sl : std_logic_vector(5 downto 0);
    variable sl5 : std_logic_vector(4 downto 0);
    variable su : std_ulogic_vector(5 downto 0);
    variable failures : natural := 0;
    procedure check(condition : boolean; what : string) is
    begin
      if not condition then
        report "FAIL " & what severity error;
        failures := failures + 1;
      end if;
    end procedure;
  begin
    sl := to_slv(u);
    check(sl = "01X1H0", "to_slv ufixed variable");
    sl := to_slv(s);
    check(sl = "110010", "to_slv sfixed variable");
    sl := to_slv(us);
    check(sl = "011100", "to_slv ufixed signal");
    sl5 := to_slv(ss);
    check(sl5 = "10110", "to_slv sfixed signal");
    su := to_sulv(u);
    check(su = "01X1H0", "to_sulv ufixed");
    sl := to_stdlogicvector(s);
    check(sl = "110010", "to_stdlogicvector sfixed");
    check(to_slv(u)(4) = '1' and to_slv(u)(3) = 'X', "to_slv element");
    if failures = 0 then
      report "PASS";
    end if;
    wait;
  end process;
end architecture;


-- ==== vhdl_fixed_wrap_runtime_conversion_20261128 ====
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


-- ==== be_r5_vhdl_float_to_vector ====
-- IEEE 1076-2019 16.10, float_generic_pkg to_unsigned / to_signed (FLOAT,
-- size | size_res, round_style): float_to_unsigned of the body, for binary32
-- and binary64 (gate BE R5, next-gate-found entry 145: they were taken as
-- NUMERIC_STD's integer resize of the raw bits). Also a parameterless FLOAT
-- function written as a name (9.3.4: `pos_inffp`). Vivado xsim 2025.2.1
-- prints PASS.
library ieee;
use ieee.std_logic_1164.all;
use ieee.numeric_std.all;
use ieee.fixed_float_types.all;
use ieee.float_pkg.all;
entity be_r5_vhdl_float_to_vector is end entity;
architecture a of be_r5_vhdl_float_to_vector is
begin
  process
    variable d : float64 := to_float(6.75, float64'high, -float64'low);
    variable f : float32 := to_float(6.5, 8, 23);
    variable big : float32 := to_float(1000.0, 8, 23);
    variable neg : float32 := to_float(-5.5, 8, 23);
    variable x : float32;
    variable u : unsigned(7 downto 0);
    variable s : signed(7 downto 0);
    variable u2 : unsigned(1 downto 0);
    variable d2 : float64;
    variable inf : float32;
  begin
    u := to_unsigned(d, u'length);
    assert u = "00000111" report "float64 to_unsigned" severity failure;
    s := to_signed(-d, s'length);
    assert s = "11111001" report "float64 to_signed" severity failure;
    d2 := to_float(u, d2);
    assert to_real(d2) = 7.0 report "to_float (unsigned)" severity failure;
    assert to_unsigned(f, 8) = "00000110" report "nearest even" severity failure;
    assert to_unsigned(f, 8, round_inf) = "00000111" report "round_inf" severity failure;
    assert to_unsigned(f, u) = "00000110" report "size_res" severity failure;
    assert to_signed(f, s) = "00000110" report "signed size_res" severity failure;
    assert to_unsigned(big, 8) = "11111111" report "unsigned overflow" severity failure;
    assert to_signed(big, 8) = "01111111" report "signed overflow" severity failure;
    assert to_signed(-big, 8) = "10000000" report "signed negative overflow" severity failure;
    assert to_unsigned(neg, 8) = "00000000" report "unsigned of negative" severity failure;
    assert to_signed(neg, 8) = "11111010" report "signed negative" severity failure;
    assert to_unsigned(pos_inffp, 8) = "11111111" report "+inf" severity failure;
    assert to_signed(neg_inffp, 8) = "10000000" report "-inf" severity failure;
    assert to_string(to_unsigned(nanfp, 8)) = "XXXXXXXX" report "nan" severity failure;
    assert to_string(to_unsigned(x, 8)) = "XXXXXXXX" report "metavalue" severity failure;
    u2 := to_unsigned(f, 2);
    assert u2 = "11" report "two elements" severity failure;
    assert to_unsigned(to_float(2.5, 8, 23), 8) = "00000010" report "tie to even" severity failure;
    inf := pos_inffp;
    assert classfp(inf) = pos_inf report "pos_inffp name" severity failure;
    report "PASS";
    wait;
  end process;
end architecture;


-- ==== e2_audit_float_1 ====
-- IEEE 1076-2019 G.5 float_generic_pkg (ieee.float_pkg, binary32): audit of the
-- native constants and conversions against the package body
-- (third_party/ieee-derived/2008/ieee/float_generic_pkg-body.vhdl, cited as
-- ":<line>"): zerofp/neg_zerofp/nanfp/qnanfp/pos_inffp/neg_inffp, to_float from
-- INTEGER (static and run-time operand) and from REAL (run-time operand).
library ieee;
use ieee.std_logic_1164.all;
use ieee.float_pkg.all;

entity e2_audit_float_1 is
end entity e2_audit_float_1;

architecture t of e2_audit_float_1 is
begin
  process
    variable ok : boolean := true;
    variable x, y, z, m : float32;
    variable r  : real;
    variable i  : integer;
    variable bl : boolean;
    variable u  : std_ulogic;
    variable b  : std_ulogic_vector(31 downto 0);
  begin
    -- ---- constants (body :4934-5011) ----
    -- zerofp
    -- body :4934-4943 all '0' -> 00000000
    z := zerofp(8, 23);
    b := std_ulogic_vector(z);
    assert b = x"00000000" report "float1: zerofp got " & to_hstring(b) severity error;
    ok := ok and b = x"00000000";
    -- neg_zerofp
    -- body :5002-5011 sign bit only -> 80000000
    z := neg_zerofp(8, 23);
    b := std_ulogic_vector(z);
    assert b = x"80000000" report "float1: neg_zerofp got " & to_hstring(b) severity error;
    ok := ok and b = x"80000000";
    -- pos_inffp
    -- body :4978-4988 exponent all '1' -> 7F800000
    z := pos_inffp(8, 23);
    b := std_ulogic_vector(z);
    assert b = x"7F800000" report "float1: pos_inffp got " & to_hstring(b) severity error;
    ok := ok and b = x"7F800000";
    -- neg_inffp
    -- body :4990-5000 sign+exponent all '1' -> FF800000
    z := neg_inffp(8, 23);
    b := std_ulogic_vector(z);
    assert b = x"FF800000" report "float1: neg_inffp got " & to_hstring(b) severity error;
    ok := ok and b = x"FF800000";
    -- nanfp
    -- body :4945-4961 exponent all '1' and result(-1) := '1' (fraction MSB, bit 22) -> 7FC00000
    z := nanfp(8, 23);
    b := std_ulogic_vector(z);
    assert b = x"7FC00000" report "float1: nanfp got " & to_hstring(b) severity error;
    ok := ok and b = x"7FC00000";
    -- qnanfp
    -- body :4963-4976 exponent all '1' and result(-fraction_width) := '1' (fraction LSB, bit 0) -> 7F800001
    z := qnanfp(8, 23);
    b := std_ulogic_vector(z);
    assert b = x"7F800001" report "float1: qnanfp got " & to_hstring(b) severity error;
    ok := ok and b = x"7F800001";
    -- ---- to_float (INTEGER) :2659-2757, static operands ----
    -- to_float(0)
    -- 0 -> zerofp (:2687-2689)
    z := to_float(0, 8, 23);
    b := std_ulogic_vector(z);
    assert b = x"00000000" report "float1: to_float(0) got " & to_hstring(b) severity error;
    ok := ok and b = x"00000000";
    -- to_float(1)
    -- shift=log2(1)=0, expon=to_signed(-1,8)=11111111, top flipped 01111111; fraction loop is a null range -> 3F800000
    z := to_float(1, 8, 23);
    b := std_ulogic_vector(z);
    assert b = x"3F800000" report "float1: to_float(1) got " & to_hstring(b) severity error;
    ok := ok and b = x"3F800000";
    -- to_float(-1)
    -- sign bit set (:2680-2685) -> BF800000
    z := to_float(-1, 8, 23);
    b := std_ulogic_vector(z);
    assert b = x"BF800000" report "float1: to_float(-1) got " & to_hstring(b) severity error;
    ok := ok and b = x"BF800000";
    -- to_float(5)
    -- 5 = 1.01b*2**2: expon=1 -> field 10000001, fraction loop sets fract(21) -> 40A00000
    z := to_float(5, 8, 23);
    b := std_ulogic_vector(z);
    assert b = x"40A00000" report "float1: to_float(5) got " & to_hstring(b) severity error;
    ok := ok and b = x"40A00000";
    -- to_float(2**24+1)
    -- loop leaves arg_int=1, shiftr=1: roundfrac=2**0=1 (:2722); equal and fract(0)='0' -> no round (tie to even, :2725-2726) -> 4B800000
    z := to_float(16777217, 8, 23);
    b := std_ulogic_vector(z);
    assert b = x"4B800000" report "float1: to_float(2**24+1) got " & to_hstring(b) severity error;
    ok := ok and b = x"4B800000";
    -- to_float(2**24+2)
    -- exactly representable, remainder 0 -> 4B800001
    z := to_float(16777218, 8, 23);
    b := std_ulogic_vector(z);
    assert b = x"4B800001" report "float1: to_float(2**24+2) got " & to_hstring(b) severity error;
    ok := ok and b = x"4B800001";
    -- to_float(2**24+3)
    -- arg_int=1 with fract(0)='1': equal and fract(0)='1' -> round up (:2725-2726, fp_round :243-256) -> 2**24+4 = 4B800002
    z := to_float(16777219, 8, 23);
    b := std_ulogic_vector(z);
    assert b = x"4B800002" report "float1: to_float(2**24+3) got " & to_hstring(b) severity error;
    ok := ok and b = x"4B800002";
    -- to_float(2**31-1)
    -- remainder 127 > roundfrac 64 -> round up; fraction all ones -> fp_round expon+1, fraction 0 -> 2**31 = 4F000000
    z := to_float(2147483647, 8, 23);
    b := std_ulogic_vector(z);
    assert b = x"4F000000" report "float1: to_float(2**31-1) got " & to_hstring(b) severity error;
    ok := ok and b = x"4F000000";
    -- to_float(-(2**31-1))
    -- as above with sign -> CF000000
    z := to_float(-2147483647, 8, 23);
    b := std_ulogic_vector(z);
    assert b = x"CF000000" report "float1: to_float(-(2**31-1)) got " & to_hstring(b) severity error;
    ok := ok and b = x"CF000000";
    -- to_float(123456789)
    -- 27 significant bits; the 3 dropped bits are 101 > half -> round up -> 123456792 = 4CEB79A3
    z := to_float(123456789, 8, 23);
    b := std_ulogic_vector(z);
    assert b = x"4CEB79A3" report "float1: to_float(123456789) got " & to_hstring(b) severity error;
    ok := ok and b = x"4CEB79A3";
    -- ---- to_float (INTEGER) :2659-2757, run-time operand ----
    -- to_float(var 16777217)
    -- same algorithm as the static case -> 4B800000
    i := 16777217;
    z := to_float(i, 8, 23);
    b := std_ulogic_vector(z);
    assert b = x"4B800000" report "float1: to_float(var 16777217) got " & to_hstring(b) severity error;
    ok := ok and b = x"4B800000";
    -- to_float(var 16777219)
    -- -> 4B800002
    i := 16777219;
    z := to_float(i, 8, 23);
    b := std_ulogic_vector(z);
    assert b = x"4B800002" report "float1: to_float(var 16777219) got " & to_hstring(b) severity error;
    ok := ok and b = x"4B800002";
    -- to_float(var -7)
    -- -7 = -1.11b*2**2: field 10000001, fraction 110.. -> C0E00000
    i := -7;
    z := to_float(i, 8, 23);
    b := std_ulogic_vector(z);
    assert b = x"C0E00000" report "float1: to_float(var -7) got " & to_hstring(b) severity error;
    ok := ok and b = x"C0E00000";
    -- ---- to_float (REAL) :2569-2657, run-time operand ----
    -- to_float(1.0)
    -- -> 3F800000
    r := 1.0;
    z := to_float(r, 8, 23);
    b := std_ulogic_vector(z);
    assert b = x"3F800000" report "float1: to_float(1.0) got " & to_hstring(b) severity error;
    ok := ok and b = x"3F800000";
    -- to_float(-2.5)
    -- -1.01b*2**1 -> sign 1, field 10000000, fraction 010.. -> C0200000
    r := -2.5;
    z := to_float(r, 8, 23);
    b := std_ulogic_vector(z);
    assert b = x"C0200000" report "float1: to_float(-2.5) got " & to_hstring(b) severity error;
    ok := ok and b = x"C0200000";
    -- to_float(0.1)
    -- 0.1 = 1.6*2**-4, 1.6 = 1.1001 1001 ...b: after 23 fraction bits the remainder 1100.. > roundfrac (:2630) -> round up -> 3DCCCCCD
    r := 0.1;
    z := to_float(r, 8, 23);
    b := std_ulogic_vector(z);
    assert b = x"3DCCCCCD" report "float1: to_float(0.1) got " & to_hstring(b) severity error;
    ok := ok and b = x"3DCCCCCD";
    -- to_float(16777217.0)
    -- frac = 2**-24 = roundfrac and fract(0)='0' -> no round (:2630) -> 4B800000
    r := 16777217.0;
    z := to_float(r, 8, 23);
    b := std_ulogic_vector(z);
    assert b = x"4B800000" report "float1: to_float(16777217.0) got " & to_hstring(b) severity error;
    ok := ok and b = x"4B800000";
    -- to_float(16777219.0)
    -- frac = 2**-24 = roundfrac and fract(0)='1' -> round up -> 4B800002
    r := 16777219.0;
    z := to_float(r, 8, 23);
    b := std_ulogic_vector(z);
    assert b = x"4B800002" report "float1: to_float(16777219.0) got " & to_hstring(b) severity error;
    ok := ok and b = x"4B800002";
    -- to_float(1+2**-24)
    -- frac = roundfrac, fract(0)='0' -> tie, no round -> 3F800000
    r := 1.0 + 2.0**(-24);
    z := to_float(r, 8, 23);
    b := std_ulogic_vector(z);
    assert b = x"3F800000" report "float1: to_float(1+2**-24) got " & to_hstring(b) severity error;
    ok := ok and b = x"3F800000";
    -- to_float(1+2**-24+2**-40)
    -- frac > roundfrac -> round up -> 3F800001
    r := 1.0 + 2.0**(-24) + 2.0**(-40);
    z := to_float(r, 8, 23);
    b := std_ulogic_vector(z);
    assert b = x"3F800001" report "float1: to_float(1+2**-24+2**-40) got " & to_hstring(b) severity error;
    ok := ok and b = x"3F800001";
    -- to_float(2**-126)
    -- test_boundary :166-190: log2=-126 is not < exp_min(-126) -> normal; expon=to_signed(-127,8), top flipped = 00000001 -> 00800000
    r := 2.0**(-126);
    z := to_float(r, 8, 23);
    b := std_ulogic_vector(z);
    assert b = x"00800000" report "float1: to_float(2**-126) got " & to_hstring(b) severity error;
    ok := ok and b = x"00800000";
    -- to_float(max denormal)
    -- (2**23-1)*2**-149: log2=-127 < exp_min and >= exp_ext_min(-149) -> denormal (:170-171); frac=arg*2**126 -> all fraction bits -> 007FFFFF
    r := 8388607.0 * 2.0**(-149);
    z := to_float(r, 8, 23);
    b := std_ulogic_vector(z);
    assert b = x"007FFFFF" report "float1: to_float(max denormal) got " & to_hstring(b) severity error;
    ok := ok and b = x"007FFFFF";
    -- to_float(2**-149)
    -- log2=-149 is not < exp_ext_min -> denormal, fract(0)='1' -> 00000001
    r := 2.0**(-149);
    z := to_float(r, 8, 23);
    b := std_ulogic_vector(z);
    assert b = x"00000001" report "float1: to_float(2**-149) got " & to_hstring(b) severity error;
    ok := ok and b = x"00000001";
    -- to_float(1.5*2**-149)
    -- denormal tie: frac=roundfrac=2**-24, fract(0)='1' -> round up -> 00000002
    r := 1.5 * 2.0**(-149);
    z := to_float(r, 8, 23);
    b := std_ulogic_vector(z);
    assert b = x"00000002" report "float1: to_float(1.5*2**-149) got " & to_hstring(b) severity error;
    ok := ok and b = x"00000002";
    -- to_float(2**-150)
    -- log2=-150 < exp_ext_min(-149) -> btype zero (:168-169) -> 00000000
    r := 2.0**(-150);
    z := to_float(r, 8, 23);
    b := std_ulogic_vector(z);
    assert b = x"00000000" report "float1: to_float(2**-150) got " & to_hstring(b) severity error;
    ok := ok and b = x"00000000";
    -- to_float(0.75*2**-149)
    -- log2=-150 < exp_ext_min(-149) -> zero: the body does not round to nearest below the smallest denormal (IEEE round-to-nearest would give 00000001) -> 00000000
    r := 0.75 * 2.0**(-149);
    z := to_float(r, 8, 23);
    b := std_ulogic_vector(z);
    assert b = x"00000000" report "float1: to_float(0.75*2**-149) got " & to_hstring(b) severity error;
    ok := ok and b = x"00000000";
    -- to_float(1.0e-45)
    -- 1.0e-45 = 0.71*2**-149, log2=-150 -> zero by the same rule -> 00000000
    r := 1.0e-45;
    z := to_float(r, 8, 23);
    b := std_ulogic_vector(z);
    assert b = x"00000000" report "float1: to_float(1.0e-45) got " & to_hstring(b) severity error;
    ok := ok and b = x"00000000";
    -- to_float(max finite)
    -- (2**24-1)*2**104: log2=127 -> field FE, fraction all ones -> 7F7FFFFF
    r := 16777215.0 * 2.0**104;
    z := to_float(r, 8, 23);
    b := std_ulogic_vector(z);
    assert b = x"7F7FFFFF" report "float1: to_float(max finite) got " & to_hstring(b) severity error;
    ok := ok and b = x"7F7FFFFF";
    -- to_float(2**128)
    -- test_boundary :181-182 gives infinity only when log2 > expon_base+1 = 128; log2 = 128 is normal: expon=to_signed(127,8), top flipped -> field FF, fraction 0 -> 7F800000
    r := 2.0**128;
    z := to_float(r, 8, 23);
    b := std_ulogic_vector(z);
    assert b = x"7F800000" report "float1: to_float(2**128) got " & to_hstring(b) severity error;
    ok := ok and b = x"7F800000";
    -- to_float(1.5*2**128)
    -- log2=128 is normal as above, frac=0.5 -> fraction MSB set: field FF, fraction 400000 -> 7FC00000 (the body yields a NaN pattern, not infinity)
    r := 1.5 * 2.0**128;
    z := to_float(r, 8, 23);
    b := std_ulogic_vector(z);
    assert b = x"7FC00000" report "float1: to_float(1.5*2**128) got " & to_hstring(b) severity error;
    ok := ok and b = x"7FC00000";
    -- to_float(2**129)
    -- log2=129 > 128 -> infinity (:181-182) -> 7F800000
    r := 2.0**129;
    z := to_float(r, 8, 23);
    b := std_ulogic_vector(z);
    assert b = x"7F800000" report "float1: to_float(2**129) got " & to_hstring(b) severity error;
    ok := ok and b = x"7F800000";
    -- to_float(-2**129)
    -- -> FF800000 (sign set at :2593)
    r := -2.0**129;
    z := to_float(r, 8, 23);
    b := std_ulogic_vector(z);
    assert b = x"FF800000" report "float1: to_float(-2**129) got " & to_hstring(b) severity error;
    ok := ok and b = x"FF800000";
    -- to_float(0.0)
    -- arg = 0.0 -> btype zero (:161-162), sign '0' -> 00000000
    r := 0.0;
    z := to_float(r, 8, 23);
    b := std_ulogic_vector(z);
    assert b = x"00000000" report "float1: to_float(0.0) got " & to_hstring(b) severity error;
    ok := ok and b = x"00000000";
    -- to_float(-0.0)
    -- the sign test is arg_real < 0.0 (:2592), false for -0.0, so the sign bit stays '0' -> 00000000
    r := 0.0;
    r := -r;
    z := to_float(r, 8, 23);
    b := std_ulogic_vector(z);
    assert b = x"00000000" report "float1: to_float(-0.0) got " & to_hstring(b) severity error;
    ok := ok and b = x"00000000";
    if ok then
      report "PASS";
    end if;
    wait;
  end process;
end architecture t;


-- ==== e2_audit_float_10 ====
-- IEEE 1076-2019 G.5 float_generic_pkg (ieee.float_pkg, binary32): native to_real of
-- a special value against the package body (float_generic_pkg-body.vhdl :3578-3628).
-- One case per fixture: a native result outside REAL ends the simulation.
library ieee;
use ieee.std_logic_1164.all;
use ieee.float_pkg.all;

entity e2_audit_float_10 is
end entity e2_audit_float_10;

architecture t of e2_audit_float_10 is
begin
  process
    variable ok : boolean := true;
    variable x, y, z, m : float32;
    variable r  : real;
    variable i  : integer;
    variable bl : boolean;
    variable u  : std_ulogic;
    variable b  : std_ulogic_vector(31 downto 0);
  begin
    -- to_real -inf
    -- neg_inf -> REAL'low (:3598-3599)
    x := x"FF800000";
    r := to_real(x);
    assert r = real'low report "float10: to_real -inf got " & real'image(r) severity error;
    ok := ok and r = real'low;
    if ok then
      report "PASS";
    end if;
    wait;
  end process;
end architecture t;


-- ==== e2_audit_float_11 ====
-- IEEE 1076-2019 G.5 float_generic_pkg (ieee.float_pkg, binary32): native to_real of
-- a special value against the package body (float_generic_pkg-body.vhdl :3578-3628).
-- One case per fixture: a native result outside REAL ends the simulation.
library ieee;
use ieee.std_logic_1164.all;
use ieee.float_pkg.all;

entity e2_audit_float_11 is
end entity e2_audit_float_11;

architecture t of e2_audit_float_11 is
begin
  process
    variable ok : boolean := true;
    variable x, y, z, m : float32;
    variable r  : real;
    variable i  : integer;
    variable bl : boolean;
    variable u  : std_ulogic;
    variable b  : std_ulogic_vector(31 downto 0);
  begin
    -- to_real NaN
    -- nan -> 0.0 (:3596-3597)
    x := x"7FC00000";
    r := to_real(x);
    assert r = 0.0 report "float11: to_real NaN got " & real'image(r) severity error;
    ok := ok and r = 0.0;
    if ok then
      report "PASS";
    end if;
    wait;
  end process;
end architecture t;


-- ==== e2_audit_float_12 ====
-- IEEE 1076-2019 G.5 float_generic_pkg (ieee.float_pkg, binary32): native to_real of
-- a special value against the package body (float_generic_pkg-body.vhdl :3578-3628).
-- One case per fixture: a native result outside REAL ends the simulation.
library ieee;
use ieee.std_logic_1164.all;
use ieee.float_pkg.all;

entity e2_audit_float_12 is
end entity e2_audit_float_12;

architecture t of e2_audit_float_12 is
begin
  process
    variable ok : boolean := true;
    variable x, y, z, m : float32;
    variable r  : real;
    variable i  : integer;
    variable bl : boolean;
    variable u  : std_ulogic;
    variable b  : std_ulogic_vector(31 downto 0);
  begin
    -- to_real qNaN
    -- quiet_nan -> 0.0 (:3596-3597)
    x := x"7F800001";
    r := to_real(x);
    assert r = 0.0 report "float12: to_real qNaN got " & real'image(r) severity error;
    ok := ok and r = 0.0;
    if ok then
      report "PASS";
    end if;
    wait;
  end process;
end architecture t;


-- ==== e2_audit_float_14 ====
-- IEEE 1076-2019 G.5 float_generic_pkg (ieee.float_pkg, binary32): audit of the
-- natives that fsim lowers only for locally static operands (calls built from
-- to_float(INTEGER, 8, 23), zerofp/neg_zerofp/nanfp/qnanfp/pos_inffp/neg_inffp(8, 23),
-- add/subtract/multiply/divide): sqrt :1752, finite :4905, isnan :4919,
-- unordered :4888, is_negative :1825, to_slv :404, to_integer :3155 and the
-- named add/subtract/multiply/divide with special operands, against the package
-- body (float_generic_pkg-body.vhdl, ":<line>").
-- (part 2 of 2)
library ieee;
use ieee.std_logic_1164.all;
use ieee.float_pkg.all;

entity e2_audit_float_14 is
end entity e2_audit_float_14;

architecture t of e2_audit_float_14 is
begin
  process
    variable ok : boolean := true;
    variable x, y, z, m : float32;
    variable r  : real;
    variable i  : integer;
    variable bl : boolean;
    variable u  : std_ulogic;
    variable b  : std_ulogic_vector(31 downto 0);
    variable bs : std_logic_vector(31 downto 0);
  begin
    -- to_slv(neg_zerofp(8, 23))
    -- bits of -0
    bs := to_slv(neg_zerofp(8, 23));
    assert bs = x"80000000" report "float14: to_slv(neg_zerofp(8, 23)) got " & to_hstring(bs) severity error;
    ok := ok and bs = x"80000000";
    -- to_slv(nanfp(8, 23))
    -- nanfp bits (:4945-4961)
    bs := to_slv(nanfp(8, 23));
    assert bs = x"7FC00000" report "float14: to_slv(nanfp(8, 23)) got " & to_hstring(bs) severity error;
    ok := ok and bs = x"7FC00000";
    -- to_slv(qnanfp(8, 23))
    -- qnanfp bits (:4963-4976)
    bs := to_slv(qnanfp(8, 23));
    assert bs = x"7F800001" report "float14: to_slv(qnanfp(8, 23)) got " & to_hstring(bs) severity error;
    ok := ok and bs = x"7F800001";
    -- to_slv(neg_inffp(8, 23))
    -- -inf
    bs := to_slv(neg_inffp(8, 23));
    assert bs = x"FF800000" report "float14: to_slv(neg_inffp(8, 23)) got " & to_hstring(bs) severity error;
    ok := ok and bs = x"FF800000";
    -- ==== to_integer :3155-3226 (round to nearest even; zero, denormal, NaN -> 0; inf -> INTEGER'high/low) ====
    -- to_integer(to_float(5, 8, 23))
    -- 5.0 -> 5
    i := to_integer(to_float(5, 8, 23));
    assert i = 5 report "float14: to_integer(to_float(5, 8, 23)) got " & integer'image(i) severity error;
    ok := ok and i = 5;
    -- to_integer(to_float(-7, 8, 23))
    -- -7
    i := to_integer(to_float(-7, 8, 23));
    assert i = -7 report "float14: to_integer(to_float(-7, 8, 23)) got " & integer'image(i) severity error;
    ok := ok and i = -7;
    -- to_integer(zerofp(8, 23))
    -- pos_zero -> 0 (:3172-3173)
    i := to_integer(zerofp(8, 23));
    assert i = 0 report "float14: to_integer(zerofp(8, 23)) got " & integer'image(i) severity error;
    ok := ok and i = 0;
    -- to_integer(neg_zerofp(8, 23))
    -- neg_zero -> 0
    i := to_integer(neg_zerofp(8, 23));
    assert i = 0 report "float14: to_integer(neg_zerofp(8, 23)) got " & integer'image(i) severity error;
    ok := ok and i = 0;
    -- to_integer(divide(to_float(1, 8, 23), to_float(2, 8, 23)))
    -- 0.5: base=-1, round bit set but fraction zero and fract(24)=0 -> 0 (tie to even; :3189-3195, :3203-3208)
    i := to_integer(divide(to_float(1, 8, 23), to_float(2, 8, 23)));
    assert i = 0 report "float14: to_integer(divide(to_float(1, 8, 23), to_float(2, 8, 23))) got " & integer'image(i) severity error;
    ok := ok and i = 0;
    -- to_integer(divide(to_float(3, 8, 23), to_float(4, 8, 23)))
    -- 0.75 -> 1 (round bit and lower bits)
    i := to_integer(divide(to_float(3, 8, 23), to_float(4, 8, 23)));
    assert i = 1 report "float14: to_integer(divide(to_float(3, 8, 23), to_float(4, 8, 23))) got " & integer'image(i) severity error;
    ok := ok and i = 1;
    -- to_integer(divide(to_float(-5, 8, 23), to_float(2, 8, 23)))
    -- -2.5 -> tie to even -> -2 (:3222)
    i := to_integer(divide(to_float(-5, 8, 23), to_float(2, 8, 23)));
    assert i = -2 report "float14: to_integer(divide(to_float(-5, 8, 23), to_float(2, 8, 23))) got " & integer'image(i) severity error;
    ok := ok and i = -2;
    -- to_integer(divide(to_float(5, 8, 23), to_float(2, 8, 23)))
    -- 2.5 -> 2
    i := to_integer(divide(to_float(5, 8, 23), to_float(2, 8, 23)));
    assert i = 2 report "float14: to_integer(divide(to_float(5, 8, 23), to_float(2, 8, 23))) got " & integer'image(i) severity error;
    ok := ok and i = 2;
    -- to_integer(divide(to_float(7, 8, 23), to_float(2, 8, 23)))
    -- 3.5 -> 4
    i := to_integer(divide(to_float(7, 8, 23), to_float(2, 8, 23)));
    assert i = 4 report "float14: to_integer(divide(to_float(7, 8, 23), to_float(2, 8, 23))) got " & integer'image(i) severity error;
    ok := ok and i = 4;
    -- to_integer(divide(to_float(9, 8, 23), to_float(2, 8, 23)))
    -- 4.5 -> 4
    i := to_integer(divide(to_float(9, 8, 23), to_float(2, 8, 23)));
    assert i = 4 report "float14: to_integer(divide(to_float(9, 8, 23), to_float(2, 8, 23))) got " & integer'image(i) severity error;
    ok := ok and i = 4;
    -- to_integer(divide(to_float(11, 8, 23), to_float(2, 8, 23)))
    -- 5.5 -> 6
    i := to_integer(divide(to_float(11, 8, 23), to_float(2, 8, 23)));
    assert i = 6 report "float14: to_integer(divide(to_float(11, 8, 23), to_float(2, 8, 23))) got " & integer'image(i) severity error;
    ok := ok and i = 6;
    -- to_integer(to_float(16777216, 8, 23))
    -- 2**24 (base >= frac'high branch, :3191-3192)
    i := to_integer(to_float(16777216, 8, 23));
    assert i = 16777216 report "float14: to_integer(to_float(16777216, 8, 23)) got " & integer'image(i) severity error;
    ok := ok and i = 16777216;
    -- to_integer(to_float(2147483520, 8, 23))
    -- largest binary32 below 2**31
    i := to_integer(to_float(2147483520, 8, 23));
    assert i = 2147483520 report "float14: to_integer(to_float(2147483520, 8, 23)) got " & integer'image(i) severity error;
    ok := ok and i = 2147483520;
    if ok then
      report "PASS";
    end if;
    wait;
  end process;
end architecture t;


-- ==== e2_audit_float_15 ====
-- IEEE 1076-2019 G.5 float_generic_pkg (ieee.float_pkg, binary32): subprograms the
-- package body defines and a user can call with run-time (non-static) operands
-- or in other forms: abs, sqrt, finite, isnan, unordered, is_negative,
-- to_integer, to_slv, the size_res forms of the constants, to_float from
-- STD_ULOGIC_VECTOR/UNSIGNED/SIGNED. The e1b2 lowering reports an elaboration
-- error for each (FSIM-ELAB-VHFLT-001/003, FSIM-ELAB-082); the expected values
-- come from float_generic_pkg-body.vhdl (":<line>").
library ieee;
use ieee.std_logic_1164.all;
use ieee.float_pkg.all;

entity e2_audit_float_15 is
end entity e2_audit_float_15;

architecture t of e2_audit_float_15 is
begin
  process
    variable ok : boolean := true;
    variable x, y, z, m : float32;
    variable r  : real;
    variable i  : integer;
    variable bl : boolean;
    variable u  : std_ulogic;
    variable b  : std_ulogic_vector(31 downto 0);
    variable bs : std_logic_vector(31 downto 0);
  begin
    -- ==== abs :691-705 (clears the sign bit; to_01(arg,'X') first) ====
    -- abs -3.0
    -- sign bit forced to '0' (:699-700)
    x := x"C0400000";
    z := abs(x);
    b := std_ulogic_vector(z);
    assert b = x"40400000" report "float15: abs -3.0 got " & to_hstring(b) severity error;
    ok := ok and b = x"40400000";
    -- abs -0
    -- sign bit forced to '0' (:699-700)
    x := x"80000000";
    z := abs(x);
    b := std_ulogic_vector(z);
    assert b = x"00000000" report "float15: abs -0 got " & to_hstring(b) severity error;
    ok := ok and b = x"00000000";
    -- abs -NaN
    -- sign bit forced to '0' (:699-700)
    x := x"FFC00000";
    z := abs(x);
    b := std_ulogic_vector(z);
    assert b = x"7FC00000" report "float15: abs -NaN got " & to_hstring(b) severity error;
    ok := ok and b = x"7FC00000";
    -- abs -inf
    -- sign bit forced to '0' (:699-700)
    x := x"FF800000";
    z := abs(x);
    b := std_ulogic_vector(z);
    assert b = x"7F800000" report "float15: abs -inf got " & to_hstring(b) severity error;
    ok := ok and b = x"7F800000";
    -- abs 3.0
    -- sign bit forced to '0' (:699-700)
    x := x"40400000";
    z := abs(x);
    b := std_ulogic_vector(z);
    assert b = x"40400000" report "float15: abs 3.0 got " & to_hstring(b) severity error;
    ok := ok and b = x"40400000";
    -- ==== sqrt :1752-1823 with a run-time operand ====
    -- sqrt var 4.0
    -- perfect square -> 2.0
    x := x"40800000";
    z := sqrt(x);
    b := std_ulogic_vector(z);
    assert b = x"40000000" report "float15: sqrt var 4.0 got " & to_hstring(b) severity error;
    ok := ok and b = x"40000000";
    -- sqrt var -4.0
    -- neg_normal -> qnanfp (:1775-1780)
    x := x"C0800000";
    z := sqrt(x);
    b := std_ulogic_vector(z);
    assert b = x"7F800001" report "float15: sqrt var -4.0 got " & to_hstring(b) severity error;
    ok := ok and b = x"7F800001";
    -- sqrt var +0
    -- pos_zero -> zerofp (:1784-1786)
    x := x"00000000";
    z := sqrt(x);
    b := std_ulogic_vector(z);
    assert b = x"00000000" report "float15: sqrt var +0 got " & to_hstring(b) severity error;
    ok := ok and b = x"00000000";
    -- sqrt var -0
    -- neg_zero -> neg_zerofp (:1787-1789)
    x := x"80000000";
    z := sqrt(x);
    b := std_ulogic_vector(z);
    assert b = x"80000000" report "float15: sqrt var -0 got " & to_hstring(b) severity error;
    ok := ok and b = x"80000000";
    -- sqrt var +inf
    -- pos_inf -> pos_inffp (:1781-1783)
    x := x"7F800000";
    z := sqrt(x);
    b := std_ulogic_vector(z);
    assert b = x"7F800000" report "float15: sqrt var +inf got " & to_hstring(b) severity error;
    ok := ok and b = x"7F800000";
    -- sqrt var NaN
    -- nan -> qnanfp (:1775-1780)
    x := x"7FC00000";
    z := sqrt(x);
    b := std_ulogic_vector(z);
    assert b = x"7F800001" report "float15: sqrt var NaN got " & to_hstring(b) severity error;
    ok := ok and b = x"7F800001";
    -- ==== finite :4905-4916 / isnan :4919-4932 / unordered :4888-4902 / is_negative :1825-1829, run-time operands ====
    -- finite var 3.0
    -- pos_normal -> false
    x := x"40400000";
    bl := finite(x);
    assert bl = false report "float15: finite var 3.0 got " & boolean'image(bl) severity error;
    ok := ok and bl = false;
    -- finite var +inf
    -- pos_inf -> true
    x := x"7F800000";
    bl := finite(x);
    assert bl = true report "float15: finite var +inf got " & boolean'image(bl) severity error;
    ok := ok and bl = true;
    -- finite var -inf
    -- neg_inf -> true
    x := x"FF800000";
    bl := finite(x);
    assert bl = true report "float15: finite var -inf got " & boolean'image(bl) severity error;
    ok := ok and bl = true;
    -- finite var NaN
    -- nan -> false
    x := x"7FC00000";
    bl := finite(x);
    assert bl = false report "float15: finite var NaN got " & boolean'image(bl) severity error;
    ok := ok and bl = false;
    -- isnan var NaN
    -- nan -> true
    x := x"7FC00000";
    bl := isnan(x);
    assert bl = true report "float15: isnan var NaN got " & boolean'image(bl) severity error;
    ok := ok and bl = true;
    -- isnan var qNaN
    -- quiet_nan -> true
    x := x"7F800001";
    bl := isnan(x);
    assert bl = true report "float15: isnan var qNaN got " & boolean'image(bl) severity error;
    ok := ok and bl = true;
    -- isnan var 3.0
    -- normal -> false
    x := x"40400000";
    bl := isnan(x);
    assert bl = false report "float15: isnan var 3.0 got " & boolean'image(bl) severity error;
    ok := ok and bl = false;
    -- unordered var NaN,1
    -- nan operand
    x := x"7FC00000";
    y := x"3F800000";
    bl := unordered(x, y);
    assert bl = true report "float15: unordered var NaN,1 got " & boolean'image(bl) severity error;
    ok := ok and bl = true;
    -- unordered var 1,2
    -- ordered
    x := x"3F800000";
    y := x"40000000";
    bl := unordered(x, y);
    assert bl = false report "float15: unordered var 1,2 got " & boolean'image(bl) severity error;
    ok := ok and bl = false;
    -- unordered var inf,1
    -- infinity is ordered
    x := x"7F800000";
    y := x"3F800000";
    bl := unordered(x, y);
    assert bl = false report "float15: unordered var inf,1 got " & boolean'image(bl) severity error;
    ok := ok and bl = false;
    -- is_negative var -0
    -- sign bit set
    x := x"80000000";
    bl := is_negative(x);
    assert bl = true report "float15: is_negative var -0 got " & boolean'image(bl) severity error;
    ok := ok and bl = true;
    -- is_negative var +0
    -- sign bit clear
    x := x"00000000";
    bl := is_negative(x);
    assert bl = false report "float15: is_negative var +0 got " & boolean'image(bl) severity error;
    ok := ok and bl = false;
    -- is_negative var -3
    -- sign bit set
    x := x"C0400000";
    bl := is_negative(x);
    assert bl = true report "float15: is_negative var -3 got " & boolean'image(bl) severity error;
    ok := ok and bl = true;
    -- ==== to_integer :3155-3226 with a run-time operand ====
    -- to_integer var 5.0
    -- 5
    x := x"40A00000";
    i := to_integer(x);
    assert i = 5 report "float15: to_integer var 5.0 got " & integer'image(i) severity error;
    ok := ok and i = 5;
    -- to_integer var 2.5
    -- tie to even
    x := x"40200000";
    i := to_integer(x);
    assert i = 2 report "float15: to_integer var 2.5 got " & integer'image(i) severity error;
    ok := ok and i = 2;
    -- to_integer var 3.5
    -- tie to even
    x := x"40600000";
    i := to_integer(x);
    assert i = 4 report "float15: to_integer var 3.5 got " & integer'image(i) severity error;
    ok := ok and i = 4;
    -- to_integer var 0.5
    -- 0.5 -> 0
    x := x"3F000000";
    i := to_integer(x);
    assert i = 0 report "float15: to_integer var 0.5 got " & integer'image(i) severity error;
    ok := ok and i = 0;
    -- to_integer var 0.75
    -- 0.75 -> 1
    x := x"3F400000";
    i := to_integer(x);
    assert i = 1 report "float15: to_integer var 0.75 got " & integer'image(i) severity error;
    ok := ok and i = 1;
    -- to_integer var -2.5
    -- -2
    x := x"C0200000";
    i := to_integer(x);
    assert i = -2 report "float15: to_integer var -2.5 got " & integer'image(i) severity error;
    ok := ok and i = -2;
    -- to_integer var NaN
    -- nan -> 0 (:3172-3173)
    x := x"7FC00000";
    i := to_integer(x);
    assert i = 0 report "float15: to_integer var NaN got " & integer'image(i) severity error;
    ok := ok and i = 0;
    -- to_integer var +inf
    -- pos_inf -> INTEGER'high (:3174-3175)
    x := x"7F800000";
    i := to_integer(x);
    assert i = 2147483647 report "float15: to_integer var +inf got " & integer'image(i) severity error;
    ok := ok and i = 2147483647;
    -- to_integer var -inf
    -- neg_inf -> INTEGER'low (:3176-3177)
    x := x"FF800000";
    i := to_integer(x);
    assert i = -2147483648 report "float15: to_integer var -inf got " & integer'image(i) severity error;
    ok := ok and i = -2147483648;
    -- to_integer var mind
    -- denormal -> 0 (:3172-3173)
    x := x"00000001";
    i := to_integer(x);
    assert i = 0 report "float15: to_integer var mind got " & integer'image(i) severity error;
    ok := ok and i = 0;
    -- ==== to_slv :404-407 with a run-time operand ====
    -- to_slv var 1.0
    -- bits of the operand
    x := x"3F800000";
    bs := to_slv(x);
    assert bs = x"3F800000" report "float15: to_slv var 1.0 got " & to_hstring(bs) severity error;
    ok := ok and bs = x"3F800000";
    -- to_slv var -0
    -- bits of the operand
    x := x"80000000";
    bs := to_slv(x);
    assert bs = x"80000000" report "float15: to_slv var -0 got " & to_hstring(bs) severity error;
    ok := ok and bs = x"80000000";
    -- to_slv var NaN
    -- bits of the operand
    x := x"7FC00000";
    bs := to_slv(x);
    assert bs = x"7FC00000" report "float15: to_slv var NaN got " & to_hstring(bs) severity error;
    ok := ok and bs = x"7FC00000";
    -- ==== size_res forms of the constants :5015-5069 (sized by the argument) ====
    -- zerofp(x)
    -- size_res form returns the sized constant (:5015-5022)
    x := x"40400000";
    z := zerofp(x);
    b := std_ulogic_vector(z);
    assert b = x"00000000" report "float15: zerofp(x) got " & to_hstring(b) severity error;
    ok := ok and b = x"00000000";
    -- neg_zerofp(x)
    -- size_res form returns the sized constant (:5060-5067)
    x := x"40400000";
    z := neg_zerofp(x);
    b := std_ulogic_vector(z);
    assert b = x"80000000" report "float15: neg_zerofp(x) got " & to_hstring(b) severity error;
    ok := ok and b = x"80000000";
    -- pos_inffp(x)
    -- size_res form returns the sized constant (:5042-5049)
    x := x"40400000";
    z := pos_inffp(x);
    b := std_ulogic_vector(z);
    assert b = x"7F800000" report "float15: pos_inffp(x) got " & to_hstring(b) severity error;
    ok := ok and b = x"7F800000";
    -- neg_inffp(x)
    -- size_res form returns the sized constant (:5051-5058)
    x := x"40400000";
    z := neg_inffp(x);
    b := std_ulogic_vector(z);
    assert b = x"FF800000" report "float15: neg_inffp(x) got " & to_hstring(b) severity error;
    ok := ok and b = x"FF800000";
    -- nanfp(x)
    -- size_res form returns the sized constant (:5024-5031)
    x := x"40400000";
    z := nanfp(x);
    b := std_ulogic_vector(z);
    assert b = x"7FC00000" report "float15: nanfp(x) got " & to_hstring(b) severity error;
    ok := ok and b = x"7FC00000";
    -- qnanfp(x)
    -- size_res form returns the sized constant (:5033-5040)
    x := x"40400000";
    z := qnanfp(x);
    b := std_ulogic_vector(z);
    assert b = x"7F800001" report "float15: qnanfp(x) got " & to_hstring(b) severity error;
    ok := ok and b = x"7F800001";
    -- ==== to_float from vectors :2862-2876 (STD_ULOGIC_VECTOR: bits reinterpreted) and :2759-2857 (UNSIGNED/SIGNED: integer value) ====
    -- to_float(sulv)
    -- bits reinterpreted: 3F800000
    b := x"3F800000";
    z := to_float(b, 8, 23);
    b := std_ulogic_vector(z);
    assert b = x"3F800000" report "float15: to_float(sulv) got " & to_hstring(b) severity error;
    ok := ok and b = x"3F800000";
    -- to_float(unsigned 5)
    -- value 5 -> 40A00000
    z := to_float(ieee.numeric_std.to_unsigned(5, 32), 8, 23);
    b := std_ulogic_vector(z);
    assert b = x"40A00000" report "float15: to_float(unsigned 5) got " & to_hstring(b) severity error;
    ok := ok and b = x"40A00000";
    -- to_float(signed -5)
    -- value -5 -> C0A00000
    z := to_float(ieee.numeric_std.to_signed(-5, 32), 8, 23);
    b := std_ulogic_vector(z);
    assert b = x"C0A00000" report "float15: to_float(signed -5) got " & to_hstring(b) severity error;
    ok := ok and b = x"C0A00000";
    if ok then
      report "PASS";
    end if;
    wait;
  end process;
end architecture t;


-- ==== e2_audit_float_16 ====
-- IEEE 1076-2019 G.5 float_generic_pkg (ieee.float_pkg, binary32): audit of
-- the trailing arguments round_style, guard, check_error and denormalize of
-- the native subprograms against the package body
-- (third_party/ieee-derived/2008/ieee/float_generic_pkg-body.vhdl, cited as
-- ":<line>"): add :806-870, multiply :982-986, divide :1240-1261, normalize :411-494 with
-- check_round :197-239 (round_nearest, round_inf, round_neginf, round_zero),
-- guard bits, check_error false (an all-ones exponent is a normal number,
-- Classfp :585) and denormalize false (no denormal results, :450-460).
library ieee;
use ieee.std_logic_1164.all;
use ieee.fixed_float_types.all;  -- round_nearest .. round_zero (12.4: not re-exported by float_pkg)
use ieee.float_pkg.all;

entity e2_audit_float_16 is
end entity e2_audit_float_16;

architecture t of e2_audit_float_16 is
begin
  process
    variable ok : boolean := true;
    variable x, y : float32;
    variable r    : real;
    variable i    : integer;

    procedure chk (constant tag  : in string;
                   constant got  : in float32;
                   constant want : in std_ulogic_vector(31 downto 0)) is
    begin
      assert std_ulogic_vector(got) = want
        report "float16: " & tag & " got " & to_hstring(std_ulogic_vector(got))
          & " want " & to_hstring(want) severity error;
      ok := ok and std_ulogic_vector(got) = want;
    end procedure chk;

    procedure chki (constant tag  : in string;
                    constant got  : in integer;
                    constant want : in integer) is
    begin
      assert got = want
        report "float16: " & tag & " got " & integer'image(got)
          & " want " & integer'image(want) severity error;
      ok := ok and got = want;
    end procedure chki;
  begin
    -- ---- add: 1.0 + 2**-24 is the tie between 3F800000 and 3F800001.
    -- Three guard bits: ufract = 2**26 + 4, remainder 100, sticky 0
    -- (:816-844, :411-494): nearest keeps the even 3F800000 (:197-239),
    -- round_inf rounds the positive value up (:197-239), round_neginf and
    -- round_zero truncate (:197-239).
    x := x"3F800000";
    y := x"33800000";
    chk("add nearest", add(x, y, round_style => round_nearest), x"3F800000");
    chk("add inf", add(x, y, round_style => round_inf), x"3F800001");
    chk("add neginf", add(x, y, round_style => round_neginf), x"3F800000");
    chk("add zero", add(x, y, round_style => round_zero), x"3F800000");
    -- the same for the negative pair: round_neginf rounds the magnitude up
    x := x"BF800000";
    y := x"B3800000";
    chk("add neg nearest", add(x, y, round_style => round_nearest), x"BF800000");
    chk("add neg inf", add(x, y, round_style => round_inf), x"BF800000");
    chk("add neg neginf", add(x, y, round_style => round_neginf), x"BF800001");
    chk("add neg zero", add(x, y, round_style => round_zero), x"BF800000");
    -- guard => 0: fractr = 2**23 shifted by 24 leaves 0, the sticky bit
    -- (smallfract, :841) is or-ed into the least significant bit (:844) and
    -- normalize with nguard 0 cannot round (:411-494): 2**23 + 1 -> 3F800001,
    -- whatever the round_style says
    x := x"3F800000";
    y := x"33800000";
    chk("add guard 0", add(x, y, guard => 0), x"3F800001");
    chk("add guard 0 zero", add(x, y, round_zero, 0), x"3F800001");
    -- ---- multiply: (1 + 2**-23)**2 = 1 + 2**-22 + 2**-46: sfract =
    -- 2**26 + 16, sticky 1, remainder 000 (:982-986): nearest and round_zero
    -- 3F800002, round_inf (sticky counts, :197-239) 3F800003
    x := x"3F800001";
    y := x"3F800001";
    chk("mul nearest", multiply(x, y, round_style => round_nearest), x"3F800002");
    chk("mul inf", multiply(x, y, round_style => round_inf), x"3F800003");
    chk("mul neginf", multiply(x, y, round_style => round_neginf), x"3F800002");
    chk("mul zero", multiply(x, y, round_style => round_zero), x"3F800002");
    x := x"BF800001";
    chk("mul neg nearest", multiply(x, y, round_style => round_nearest), x"BF800002");
    chk("mul neg inf", multiply(x, y, round_style => round_inf), x"BF800002");
    chk("mul neg neginf", multiply(x, y, round_style => round_neginf), x"BF800003");
    chk("mul neg zero", multiply(x, y, round_style => round_zero), x"BF800002");
    -- ---- divide: 1/3 = 0.0101..01|1010.. : nearest rounds up (the guard
    -- bits 101 and the sticky '1', :1240-1261), round_zero and round_neginf
    -- truncate, round_inf rounds up
    x := x"3F800000";
    y := x"40400000";
    chk("div nearest", divide(x, y, round_style => round_nearest), x"3EAAAAAB");
    chk("div inf", divide(x, y, round_style => round_inf), x"3EAAAAAB");
    chk("div neginf", divide(x, y, round_style => round_neginf), x"3EAAAAAA");
    chk("div zero", divide(x, y, round_style => round_zero), x"3EAAAAAA");
    -- ---- denormalize: 2**-100 * 2**-30 = 2**-130, rexpon -131 (:982)
    x := x"0D800000";
    y := x"30800000";
    chk("mul denormalize true", multiply(x, y), x"00080000");
    chk("mul denormalize true arg", multiply(x, y, denormalize => true), x"00080000");
    -- exp < -expon_base-1 without denormalize is a zero (:442-452)
    chk("mul denormalize false", multiply(x, y, denormalize => false), x"00000000");
    -- ---- check_error false: 7FC00000 is the normal number 1.5 * 2**128 and
    -- the product overflows to the infinity (:452); the default is a
    -- NaN operand and the quiet NaN of qnanfp
    x := x"7FC00000";
    y := x"3F800000";
    chk("mul nan check", multiply(x, y), x"7F800001");
    chk("mul nan no check", multiply(x, y, check_error => false), x"7F800000");
    -- +inf + -inf: with check_error false both are +-2**128, equal
    -- exponents, ufract 0 gives the sign '0' (:844-870) and a zero (:442)
    x := x"7F800000";
    y := x"FF800000";
    chk("add inf check", add(x, y), x"7F800001");
    chk("add inf no check", add(x, y, check_error => false), x"00000000");
    -- classfp with check_error false: an all-ones exponent is pos_normal
    x := x"7F800000";
    assert classfp(x) = pos_inf report "float16: classfp default" severity error;
    ok := ok and classfp(x) = pos_inf;
    assert classfp(x, false) = pos_normal
      report "float16: classfp no check" severity error;
    ok := ok and classfp(x, false) = pos_normal;
    -- ---- to_integer: round_style (:3155-3226, base < -1 :3189). 2.5: base 1, round bit 1,
    -- nothing below it -> nearest ties to even 2, round_inf (round bit and
    -- not sign) 3, round_neginf 2, round_zero 2
    x := x"40200000";
    chki("int 2.5 nearest", to_integer(x, round_nearest), 2);
    chki("int 2.5 inf", to_integer(x, round_inf), 3);
    chki("int 2.5 neginf", to_integer(x, round_neginf), 2);
    chki("int 2.5 zero", to_integer(x, round_zero), 2);
    x := x"C0200000";
    chki("int -2.5 nearest", to_integer(x, round_nearest), -2);
    chki("int -2.5 inf", to_integer(x, round_inf), -2);
    chki("int -2.5 neginf", to_integer(x, round_neginf), -3);
    chki("int -2.5 zero", to_integer(x, round_zero), -2);
    -- 2.7: round bit and bits below it set
    x := x"402CCCCD";
    chki("int 2.7 nearest", to_integer(x, round_nearest), 3);
    chki("int 2.7 inf", to_integer(x, round_inf), 3);
    chki("int 2.7 neginf", to_integer(x, round_neginf), 2);
    chki("int 2.7 zero", to_integer(x, round_zero), 2);
    -- 2.25: the round bit is 0, round_inf tests only that bit (:3211)
    x := x"40100000";
    chki("int 2.25 inf", to_integer(x, round_inf), 2);
    -- 0.5 (base -1, hidden bit is the round bit) and 0.3 (base < -1: 0)
    x := x"3F000000";
    chki("int 0.5 nearest", to_integer(x, round_nearest), 0);
    chki("int 0.5 inf", to_integer(x, round_inf), 1);
    chki("int 0.5 zero", to_integer(x, round_zero), 0);
    x := x"3E99999A";
    chki("int 0.3 inf", to_integer(x, round_inf), 0);
    -- ---- to_float (INTEGER): 2**24 + 1 is the tie between 4B800000 and
    -- 4B800001 (:2725)
    chk("int2f nearest", to_float(16777217, 8, 23, round_style => round_nearest), x"4B800000");
    chk("int2f inf", to_float(16777217, 8, 23, round_style => round_inf), x"4B800001");
    chk("int2f neginf", to_float(16777217, 8, 23, round_style => round_neginf), x"4B800000");
    chk("int2f zero", to_float(16777217, 8, 23, round_style => round_zero), x"4B800000");
    chk("int2f neg inf", to_float(-16777217, 8, 23, round_style => round_inf), x"CB800000");
    chk("int2f neg neginf", to_float(-16777217, 8, 23, round_style => round_neginf), x"CB800001");
    -- ---- to_float (REAL): 1 + 2**-24 is the tie between 3F800000 and
    -- 3F800001 (:2610-2640)
    r := 1.000000059604644775390625;
    chk("real2f nearest", to_float(r, 8, 23, round_style => round_nearest), x"3F800000");
    chk("real2f inf", to_float(r, 8, 23, round_style => round_inf), x"3F800001");
    chk("real2f neginf", to_float(r, 8, 23, round_style => round_neginf), x"3F800000");
    chk("real2f zero", to_float(r, 8, 23, round_style => round_zero), x"3F800000");
    r := -1.000000059604644775390625;
    chk("real2f neg inf", to_float(r, 8, 23, round_style => round_inf), x"BF800000");
    chk("real2f neg neginf", to_float(r, 8, 23, round_style => round_neginf), x"BF800001");
    -- denormalize: 1.5 * 2**-127 is the denormal 00600000 by default; with
    -- denormalize false test_boundary calls it normal (:142-190) and the
    -- exponent field 0 holds the fraction 0.5 (:2580-2640): 00400000
    r := 2.0 ** (-127);
    r := r * 1.5;
    chk("real2f denormal", to_float(r, 8, 23), x"00600000");
    chk("real2f denormalize false", to_float(r, 8, 23, denormalize => false), x"00400000");
    -- resize to the same size ignores every style argument (:2462-2480)
    x := x"3F800001";
    chk("resize zero", resize(x, 8, 23, round_style => round_zero), x"3F800001");
    if ok then
      report "PASS";
    end if;
    wait;
  end process;
end architecture t;


-- ==== e2_audit_float_17 ====
-- IEEE 1076-2019 G.5 float_generic_pkg (ieee.float_pkg) at formats other than
-- binary32 (F-E2-181): float64, float128 and float(5 downto -10) values of the
-- operators, the named arithmetic (rem, mod, sqrt, reciprocal, dividebyp2,
-- mac, scalb, nextafter, copysign, maximum, minimum), the conversions
-- (to_float of REAL/INTEGER/SIGNED, resize, to_float32/64/128, to_integer,
-- to_real, logb), the constants and the relations. Every expected value is the
-- package body's (third_party/ieee-1076-2019/ieee/float_generic_pkg-body.vhdl),
-- confirmed on Vivado xsim 2025.2.1.
library ieee;
use ieee.std_logic_1164.all;
use ieee.numeric_std.all;
use ieee.float_pkg.all;

entity e2_audit_float_17 is
end entity e2_audit_float_17;

architecture t of e2_audit_float_17 is
begin
  process
    variable ok : boolean := true;
    variable a, b : float64;
    variable q, p : float128;
    variable s : float32;
    variable h : float(5 downto -10);
    variable i : integer;
    variable r : real;
    procedure check(name : string; got, want : std_ulogic_vector) is
    begin
      assert got = want
        report "float17: " & name & " got " & to_hstring(got) & " want " & to_hstring(want)
        severity error;
      ok := ok and got = want;
    end procedure;
    procedure check(name : string; got, want : integer) is
    begin
      assert got = want
        report "float17: " & name & " got " & integer'image(got) & " want " & integer'image(want)
        severity error;
      ok := ok and got = want;
    end procedure;
    procedure check(name : string; got, want : boolean) is
    begin
      assert got = want
        report "float17: " & name & " got " & boolean'image(got)
        severity error;
      ok := ok and got = want;
    end procedure;
  begin
    a := to_float(1.5, 11, 52);
    b := to_float(3.0, 11, 52);
    -- ---- float64 (11 downto -52) ----
    check("a", to_slv(a), x"3FF8000000000000");
    check("b", to_slv(b), x"4008000000000000");
    check("add", to_slv(a + b), x"4012000000000000");
    check("sub", to_slv(a - b), x"BFF8000000000000");
    check("mul", to_slv(a * b), x"4012000000000000");
    check("div", to_slv(a / b), x"3FE0000000000000");
    check("neg", to_slv(- a), x"BFF8000000000000");
    check("abs", to_slv(abs (a - b)), x"3FF8000000000000");
    check("rem", to_slv(to_float(7.5, 11, 52) rem to_float(2.0, 11, 52)), x"3FF8000000000000");
    check("mod", to_slv(to_float(-7.5, 11, 52) mod to_float(2.0, 11, 52)), x"3FE0000000000000");
    check("sqrt", to_slv(sqrt(to_float(2.0, 11, 52))), x"3FF6A09E667F3BCC");
    check("plus real", to_slv(a + 2.5), x"4010000000000000");
    check("times integer", to_slv(a * 3), x"4012000000000000");
    check("to_float integer", to_slv(to_float(-7, 11, 52)), x"C01C000000000000");
    check("to_float real", to_slv(to_float(0.1, 11, 52)), x"3FB999999999999A");
    check("to_float denormal", to_slv(to_float(1.0e-310, 11, 52)), x"000012688B70E62B");
    check("to_float signed", to_slv(to_float(signed'("10000000011"), 11, 52)), x"C08FE80000000000");
    check("reciprocal", to_slv(reciprocal(b)), x"3FD5555555555555");
    check("dividebyp2", to_slv(dividebyp2(b, to_float(4.0, 11, 52))), x"3FE8000000000000");
    check("mac", to_slv(mac(a, b, to_float(0.25, 11, 52))), x"4013000000000000");
    check("maximum", to_slv(maximum(a, b)), x"4008000000000000");
    check("minimum", to_slv(minimum(a, b)), x"3FF8000000000000");
    check("scalb", to_slv(scalb(a, 3)), x"4028000000000000");
    check("nextafter", to_slv(nextafter(a, b)), x"3FF8000000000001");
    check("copysign", to_slv(copysign(a, - b)), x"BFF8000000000000");
    check("qnanfp", to_slv(qnanfp(11, 52)), x"7FF0000000000001");
    check("pos_inffp", to_slv(pos_inffp(11, 52)), x"7FF0000000000000");
    check("neg_zerofp", to_slv(neg_zerofp(11, 52)), x"8000000000000000");
    check("overflow", to_slv(a * to_float(1.0e300, 11, 52) * to_float(1.0e300, 11, 52)), x"7FF0000000000000");
    check("to_float64", to_slv(to_float64(to_float(0.1, 8, 23))), x"3FB99999A0000000");
    s := to_float32(to_float(0.1, 11, 52));
    check("to_float32", to_slv(s), x"3DCCCCCD");
    s := resize(to_float(1.0e100, 11, 52), 8, 23);
    check("resize overflow", to_slv(s), x"7F800000");
    check("to_integer tie", to_integer(to_float(-2.5, 11, 52)), -2);
    check("to_integer", to_integer(to_float(123456.75, 11, 52)), 123457);
    r := to_real(to_float(0.1, 11, 52));
    check("to_real", r = 0.1, true);
    check("logb", logb(to_float(1000.0, 11, 52)), 9);
    check("eq", a = b, false);
    check("eq self", a = a, true);
    check("ne", a /= b, true);
    check("lt", a < b, true);
    check("lt reverse", b < a, false);
    check("le", a <= a, true);
    check("le reverse", b <= a, false);
    check("gt", b > a, true);
    check("ge", a >= b, false);
    check("lt negative", - b < - a, true);
    check("classfp normal", classfp(- a) = neg_normal, true);
    check("classfp denormal", classfp(to_float(1.0e-310, 11, 52)) = pos_denormal, true);
    check("isnan", isnan(qnanfp(11, 52)), true);
    check("isnan number", isnan(a), false);
    check("finite", finite(pos_inffp(11, 52)), true);
    -- ---- float128 (15 downto -112) ----
    q := to_float(1.5, 15, 112);
    p := to_float(3.0, 15, 112);
    check("q", to_slv(q), x"3FFF8000000000000000000000000000");
    check("q add", to_slv(q + p), x"40012000000000000000000000000000");
    check("q mul", to_slv(q * p), x"40012000000000000000000000000000");
    check("q div", to_slv(q / p), x"3FFE0000000000000000000000000000");
    check("q sub", to_slv(q - p), x"BFFF8000000000000000000000000000");
    check("q sqrt", to_slv(sqrt(to_float(2.0, 15, 112))), x"3FFF6A09E667F3BCC908B2FB1366EA95");
    check("q to_float integer", to_slv(to_float(123456789, 15, 112)), x"4019D6F3454000000000000000000000");
    check("to_float128", to_slv(to_float128(to_float(0.1, 11, 52))), x"3FFB999999999999A000000000000000");
    check("q to_float64", to_slv(to_float64(q / p)), x"3FE0000000000000");
    check("q to_integer", to_integer(q * p), 4);
    check("q lt", q < p, true);
    check("q eq", q = p, false);
    -- ---- float (5 downto -10) ----
    h := to_float(0.333, 5, 10);
    check("h", to_slv(h), x"3554");
    check("h add", to_slv(h + h), x"3954");
    check("h mul", to_slv(h * to_float(100.0, 5, 10)), x"502A");
    -- test_boundary (:2586-2600): 70000.0 is below 2**(bias+2), its
    -- exponent field all ones.
    check("h above", to_slv(to_float(70000.0, 5, 10)), x"7C46");
    check("h denormal", to_slv(to_float(1.0e-6, 5, 10)), x"0011");
    r := to_real(h);
    check("h to_real", r = 0.3330078125, true);
    if ok then
      report "PASS";
    end if;
    wait;
  end process;
end architecture t;


-- ==== e2_audit_float_18 ====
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
