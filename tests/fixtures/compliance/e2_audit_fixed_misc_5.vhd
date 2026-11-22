-- fsim: top=e2_audit_fixed_misc_5(audit) std=2008
-- SPDX-License-Identifier: Apache-2.0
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
