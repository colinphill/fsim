-- fsim: top=e2_audit_fixed_misc_6(audit) std=2008
-- SPDX-License-Identifier: Apache-2.0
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
