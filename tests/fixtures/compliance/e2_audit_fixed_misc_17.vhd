-- fsim: top=e2_audit_fixed_misc_17(audit) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- Package: IEEE.fixed_generic_pkg (via ieee.fixed_pkg), IEEE Std 1076-2019 G.4; audited against the vendored package body
-- (third_party/ieee-derived/2008/ieee/fixed_generic_pkg-body.vhdl). Family: the matching comparison operators ?= ?/= ?< ?<= ?> ?>=
-- with an INTEGER, NATURAL or REAL operand (body :4150-5002: l OP to_ufixed/to_sfixed (r, l%high, l%low)). Expected values are
-- derived from the body text cited at each check, never from fsim output.
library ieee;
use ieee.std_logic_1164.all;
use ieee.fixed_pkg.all;

entity e2_audit_fixed_misc_17 is
end entity;

architecture audit of e2_audit_fixed_misc_17 is
begin
  process
    variable ok : boolean := true;
    variable bv : boolean;
    constant c1_a : ufixed(3 downto -2) := "011010";
    variable c1_u : std_ulogic;
    constant c2_a : ufixed(3 downto -2) := "011010";
    variable c2_u : std_ulogic;
    constant c3_a : ufixed(3 downto -2) := "011010";
    variable c3_u : std_ulogic;
    constant c4_a : ufixed(3 downto -2) := "011010";
    variable c4_u : std_ulogic;
    constant c5_a : ufixed(3 downto -2) := "011010";
    variable c5_u : std_ulogic;
    constant c6_a : ufixed(3 downto -2) := "011010";
    variable c6_u : std_ulogic;
    constant c7_a : ufixed(3 downto -2) := "011010";
    variable c7_u : std_ulogic;
    constant c8_a : ufixed(3 downto -2) := "011010";
    variable c8_u : std_ulogic;
    constant c9_a : ufixed(3 downto -2) := "011010";
    variable c9_u : std_ulogic;
    constant c10_a : ufixed(3 downto -2) := "011010";
    variable c10_u : std_ulogic;
    constant c11_a : ufixed(3 downto -2) := "011010";
    variable c11_u : std_ulogic;
    constant c12_a : ufixed(3 downto -2) := "011010";
    variable c12_u : std_ulogic;
    constant c13_a : ufixed(3 downto -2) := "011010";
    variable c13_u : std_ulogic;
    constant c14_a : ufixed(3 downto -2) := "011010";
    variable c14_u : std_ulogic;
    constant c15_a : ufixed(3 downto -2) := "011010";
    variable c15_u : std_ulogic;
    constant c16_a : ufixed(3 downto -2) := "011010";
    variable c16_u : std_ulogic;
    constant c17_a : ufixed(3 downto -2) := "011010";
    variable c17_u : std_ulogic;
    constant c18_a : ufixed(3 downto -2) := "011010";
    variable c18_u : std_ulogic;
    constant c19_a : ufixed(3 downto -2) := "011010";
    variable c19_u : std_ulogic;
    constant c20_a : ufixed(3 downto -2) := "011010";
    variable c20_u : std_ulogic;
    constant c21_a : ufixed(3 downto -2) := "011010";
    variable c21_u : std_ulogic;
    constant c22_a : ufixed(3 downto -2) := "011010";
    variable c22_u : std_ulogic;
    constant c23_a : ufixed(3 downto -2) := "011010";
    variable c23_u : std_ulogic;
    constant c24_a : ufixed(3 downto -2) := "011010";
    variable c24_u : std_ulogic;
    constant c25_a : ufixed(1 downto -2) := "1111";
    variable c25_u : std_ulogic;
    constant c26_a : ufixed(1 downto -2) := "1111";
    variable c26_u : std_ulogic;
    constant c27_a : ufixed(1 downto -2) := "1111";
    variable c27_u : std_ulogic;
    constant c28_a : ufixed(1 downto -2) := "1111";
    variable c28_u : std_ulogic;
    constant c29_a : ufixed(1 downto -2) := "1111";
    variable c29_u : std_ulogic;
    constant c30_a : ufixed(1 downto -2) := "1111";
    variable c30_u : std_ulogic;
    constant c31_a : sfixed(3 downto -2) := "110100";
    variable c31_u : std_ulogic;
    constant c32_a : sfixed(3 downto -2) := "110100";
    variable c32_u : std_ulogic;
    constant c33_a : sfixed(3 downto -2) := "110100";
    variable c33_u : std_ulogic;
    constant c34_a : sfixed(3 downto -2) := "110100";
    variable c34_u : std_ulogic;
    constant c35_a : sfixed(3 downto -2) := "110100";
    variable c35_u : std_ulogic;
    constant c36_a : sfixed(3 downto -2) := "110100";
    variable c36_u : std_ulogic;
    constant c37_a : sfixed(3 downto -2) := "110100";
    variable c37_u : std_ulogic;
    constant c38_a : sfixed(3 downto -2) := "110100";
    variable c38_u : std_ulogic;
    constant c39_a : sfixed(3 downto -2) := "110100";
    variable c39_u : std_ulogic;
    constant c40_a : sfixed(3 downto -2) := "110100";
    variable c40_u : std_ulogic;
    constant c41_a : sfixed(3 downto -2) := "110100";
    variable c41_u : std_ulogic;
    constant c42_a : sfixed(3 downto -2) := "110100";
    variable c42_u : std_ulogic;
    constant c43_a : sfixed(3 downto -2) := "110100";
    variable c43_u : std_ulogic;
    constant c44_a : sfixed(3 downto -2) := "110100";
    variable c44_u : std_ulogic;
    constant c45_a : sfixed(3 downto -2) := "110100";
    variable c45_u : std_ulogic;
    constant c46_a : sfixed(3 downto -2) := "110100";
    variable c46_u : std_ulogic;
    constant c47_a : sfixed(3 downto -2) := "110100";
    variable c47_u : std_ulogic;
    constant c48_a : sfixed(3 downto -2) := "110100";
    variable c48_u : std_ulogic;
    constant c49_a : sfixed(3 downto -2) := "110100";
    variable c49_u : std_ulogic;
    constant c50_a : sfixed(3 downto -2) := "110100";
    variable c50_u : std_ulogic;
    constant c51_a : sfixed(3 downto -2) := "110100";
    variable c51_u : std_ulogic;
    constant c52_a : sfixed(3 downto -2) := "110100";
    variable c52_u : std_ulogic;
    constant c53_a : sfixed(3 downto -2) := "110100";
    variable c53_u : std_ulogic;
    constant c54_a : sfixed(3 downto -2) := "110100";
    variable c54_u : std_ulogic;
    constant c55_a : sfixed(3 downto -2) := "110100";
    variable c55_u : std_ulogic;
    constant c56_a : sfixed(3 downto -2) := "110100";
    variable c56_u : std_ulogic;
    constant c57_a : sfixed(3 downto -2) := "110100";
    variable c57_u : std_ulogic;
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
    -- case 1: a ?= 6 with ufixed(3 downto -2)="011010" = 13/2 and the other operand = 6 -> '0'
    -- body :4150-4211 l OP to_ufixed(r, l%high, l%low) (the numeric_std/fixed operator of the cited family; to_ufixed(6,3,-2)=6.0)
    c1_u := c1_a ?= 6;
    chku(c1_u, '0', "case 1 ufixed a ?= 6");
    -- case 2: a ?/= 6 with ufixed(3 downto -2)="011010" = 13/2 and the other operand = 6 -> '1'
    -- body :4150-4211 l OP to_ufixed(r, l%high, l%low) (the numeric_std/fixed operator of the cited family; to_ufixed(6,3,-2)=6.0)
    c2_u := c2_a ?/= 6;
    chku(c2_u, '1', "case 2 ufixed a ?/= 6");
    -- case 3: a ?< 6 with ufixed(3 downto -2)="011010" = 13/2 and the other operand = 6 -> '0'
    -- body :4150-4211 l OP to_ufixed(r, l%high, l%low) (the numeric_std/fixed operator of the cited family; to_ufixed(6,3,-2)=6.0)
    c3_u := c3_a ?< 6;
    chku(c3_u, '0', "case 3 ufixed a ?< 6");
    -- case 4: a ?<= 6 with ufixed(3 downto -2)="011010" = 13/2 and the other operand = 6 -> '0'
    -- body :4150-4211 l OP to_ufixed(r, l%high, l%low) (the numeric_std/fixed operator of the cited family; to_ufixed(6,3,-2)=6.0)
    c4_u := c4_a ?<= 6;
    chku(c4_u, '0', "case 4 ufixed a ?<= 6");
    -- case 5: a ?> 6 with ufixed(3 downto -2)="011010" = 13/2 and the other operand = 6 -> '1'
    -- body :4150-4211 l OP to_ufixed(r, l%high, l%low) (the numeric_std/fixed operator of the cited family; to_ufixed(6,3,-2)=6.0)
    c5_u := c5_a ?> 6;
    chku(c5_u, '1', "case 5 ufixed a ?> 6");
    -- case 6: a ?>= 6 with ufixed(3 downto -2)="011010" = 13/2 and the other operand = 6 -> '1'
    -- body :4150-4211 l OP to_ufixed(r, l%high, l%low) (the numeric_std/fixed operator of the cited family; to_ufixed(6,3,-2)=6.0)
    c6_u := c6_a ?>= 6;
    chku(c6_u, '1', "case 6 ufixed a ?>= 6");
    -- case 7: 6 ?= a with ufixed(3 downto -2)="011010" = 13/2 and the other operand = 6 -> '0'
    -- body :4263-4324 l OP to_ufixed(r, l%high, l%low) (the numeric_std/fixed operator of the cited family; to_ufixed(6,3,-2)=6.0, integer on the left)
    c7_u := 6 ?= c7_a;
    chku(c7_u, '0', "case 7 ufixed 6 ?= a");
    -- case 8: 6 ?/= a with ufixed(3 downto -2)="011010" = 13/2 and the other operand = 6 -> '1'
    -- body :4263-4324 l OP to_ufixed(r, l%high, l%low) (the numeric_std/fixed operator of the cited family; to_ufixed(6,3,-2)=6.0, integer on the left)
    c8_u := 6 ?/= c8_a;
    chku(c8_u, '1', "case 8 ufixed 6 ?/= a");
    -- case 9: 6 ?< a with ufixed(3 downto -2)="011010" = 13/2 and the other operand = 6 -> '1'
    -- body :4263-4324 l OP to_ufixed(r, l%high, l%low) (the numeric_std/fixed operator of the cited family; to_ufixed(6,3,-2)=6.0, integer on the left)
    c9_u := 6 ?< c9_a;
    chku(c9_u, '1', "case 9 ufixed 6 ?< a");
    -- case 10: 6 ?<= a with ufixed(3 downto -2)="011010" = 13/2 and the other operand = 6 -> '1'
    -- body :4263-4324 l OP to_ufixed(r, l%high, l%low) (the numeric_std/fixed operator of the cited family; to_ufixed(6,3,-2)=6.0, integer on the left)
    c10_u := 6 ?<= c10_a;
    chku(c10_u, '1', "case 10 ufixed 6 ?<= a");
    -- case 11: 6 ?> a with ufixed(3 downto -2)="011010" = 13/2 and the other operand = 6 -> '0'
    -- body :4263-4324 l OP to_ufixed(r, l%high, l%low) (the numeric_std/fixed operator of the cited family; to_ufixed(6,3,-2)=6.0, integer on the left)
    c11_u := 6 ?> c11_a;
    chku(c11_u, '0', "case 11 ufixed 6 ?> a");
    -- case 12: 6 ?>= a with ufixed(3 downto -2)="011010" = 13/2 and the other operand = 6 -> '0'
    -- body :4263-4324 l OP to_ufixed(r, l%high, l%low) (the numeric_std/fixed operator of the cited family; to_ufixed(6,3,-2)=6.0, integer on the left)
    c12_u := 6 ?>= c12_a;
    chku(c12_u, '0', "case 12 ufixed 6 ?>= a");
    -- case 13: a ?= 6.5 with ufixed(3 downto -2)="011010" = 13/2 and the other operand = 13/2 -> '1'
    -- body :4376-4437 l OP to_ufixed(r, l%high, l%low) (the numeric_std/fixed operator of the cited family; to_ufixed(6.5,3,-2) exact)
    c13_u := c13_a ?= 6.5;
    chku(c13_u, '1', "case 13 ufixed a ?= 6.5");
    -- case 14: a ?/= 6.5 with ufixed(3 downto -2)="011010" = 13/2 and the other operand = 13/2 -> '0'
    -- body :4376-4437 l OP to_ufixed(r, l%high, l%low) (the numeric_std/fixed operator of the cited family; to_ufixed(6.5,3,-2) exact)
    c14_u := c14_a ?/= 6.5;
    chku(c14_u, '0', "case 14 ufixed a ?/= 6.5");
    -- case 15: a ?< 6.5 with ufixed(3 downto -2)="011010" = 13/2 and the other operand = 13/2 -> '0'
    -- body :4376-4437 l OP to_ufixed(r, l%high, l%low) (the numeric_std/fixed operator of the cited family; to_ufixed(6.5,3,-2) exact)
    c15_u := c15_a ?< 6.5;
    chku(c15_u, '0', "case 15 ufixed a ?< 6.5");
    -- case 16: a ?<= 6.5 with ufixed(3 downto -2)="011010" = 13/2 and the other operand = 13/2 -> '1'
    -- body :4376-4437 l OP to_ufixed(r, l%high, l%low) (the numeric_std/fixed operator of the cited family; to_ufixed(6.5,3,-2) exact)
    c16_u := c16_a ?<= 6.5;
    chku(c16_u, '1', "case 16 ufixed a ?<= 6.5");
    -- case 17: a ?> 6.5 with ufixed(3 downto -2)="011010" = 13/2 and the other operand = 13/2 -> '0'
    -- body :4376-4437 l OP to_ufixed(r, l%high, l%low) (the numeric_std/fixed operator of the cited family; to_ufixed(6.5,3,-2) exact)
    c17_u := c17_a ?> 6.5;
    chku(c17_u, '0', "case 17 ufixed a ?> 6.5");
    -- case 18: a ?>= 6.5 with ufixed(3 downto -2)="011010" = 13/2 and the other operand = 13/2 -> '1'
    -- body :4376-4437 l OP to_ufixed(r, l%high, l%low) (the numeric_std/fixed operator of the cited family; to_ufixed(6.5,3,-2) exact)
    c18_u := c18_a ?>= 6.5;
    chku(c18_u, '1', "case 18 ufixed a ?>= 6.5");
    -- case 19: 6.25 ?= a with ufixed(3 downto -2)="011010" = 13/2 and the other operand = 25/4 -> '0'
    -- body :4489-4550 l OP to_ufixed(r, l%high, l%low) (the numeric_std/fixed operator of the cited family; to_ufixed(6.25,3,-2) exact, real on the left)
    c19_u := 6.25 ?= c19_a;
    chku(c19_u, '0', "case 19 ufixed 6.25 ?= a");
    -- case 20: 6.25 ?/= a with ufixed(3 downto -2)="011010" = 13/2 and the other operand = 25/4 -> '1'
    -- body :4489-4550 l OP to_ufixed(r, l%high, l%low) (the numeric_std/fixed operator of the cited family; to_ufixed(6.25,3,-2) exact, real on the left)
    c20_u := 6.25 ?/= c20_a;
    chku(c20_u, '1', "case 20 ufixed 6.25 ?/= a");
    -- case 21: 6.25 ?< a with ufixed(3 downto -2)="011010" = 13/2 and the other operand = 25/4 -> '1'
    -- body :4489-4550 l OP to_ufixed(r, l%high, l%low) (the numeric_std/fixed operator of the cited family; to_ufixed(6.25,3,-2) exact, real on the left)
    c21_u := 6.25 ?< c21_a;
    chku(c21_u, '1', "case 21 ufixed 6.25 ?< a");
    -- case 22: 6.25 ?<= a with ufixed(3 downto -2)="011010" = 13/2 and the other operand = 25/4 -> '1'
    -- body :4489-4550 l OP to_ufixed(r, l%high, l%low) (the numeric_std/fixed operator of the cited family; to_ufixed(6.25,3,-2) exact, real on the left)
    c22_u := 6.25 ?<= c22_a;
    chku(c22_u, '1', "case 22 ufixed 6.25 ?<= a");
    -- case 23: 6.25 ?> a with ufixed(3 downto -2)="011010" = 13/2 and the other operand = 25/4 -> '0'
    -- body :4489-4550 l OP to_ufixed(r, l%high, l%low) (the numeric_std/fixed operator of the cited family; to_ufixed(6.25,3,-2) exact, real on the left)
    c23_u := 6.25 ?> c23_a;
    chku(c23_u, '0', "case 23 ufixed 6.25 ?> a");
    -- case 24: 6.25 ?>= a with ufixed(3 downto -2)="011010" = 13/2 and the other operand = 25/4 -> '0'
    -- body :4489-4550 l OP to_ufixed(r, l%high, l%low) (the numeric_std/fixed operator of the cited family; to_ufixed(6.25,3,-2) exact, real on the left)
    c24_u := 6.25 ?>= c24_a;
    chku(c24_u, '0', "case 24 ufixed 6.25 ?>= a");
    -- case 25: a ?= 5 with ufixed(1 downto -2)="1111" = 15/4 and the other operand = 15/4 -> '1'
    -- body :4150-4211 l OP to_ufixed(r, l%high, l%low) (the numeric_std/fixed operator of the cited family; to_ufixed(5,1,-2) saturates to 3.75 (:2491-2499))
    c25_u := c25_a ?= 5;
    chku(c25_u, '1', "case 25 ufixed a ?= 5");
    -- case 26: a ?/= 5 with ufixed(1 downto -2)="1111" = 15/4 and the other operand = 15/4 -> '0'
    -- body :4150-4211 l OP to_ufixed(r, l%high, l%low) (the numeric_std/fixed operator of the cited family; to_ufixed(5,1,-2) saturates to 3.75 (:2491-2499))
    c26_u := c26_a ?/= 5;
    chku(c26_u, '0', "case 26 ufixed a ?/= 5");
    -- case 27: a ?< 5 with ufixed(1 downto -2)="1111" = 15/4 and the other operand = 15/4 -> '0'
    -- body :4150-4211 l OP to_ufixed(r, l%high, l%low) (the numeric_std/fixed operator of the cited family; to_ufixed(5,1,-2) saturates to 3.75 (:2491-2499))
    c27_u := c27_a ?< 5;
    chku(c27_u, '0', "case 27 ufixed a ?< 5");
    -- case 28: a ?<= 5 with ufixed(1 downto -2)="1111" = 15/4 and the other operand = 15/4 -> '1'
    -- body :4150-4211 l OP to_ufixed(r, l%high, l%low) (the numeric_std/fixed operator of the cited family; to_ufixed(5,1,-2) saturates to 3.75 (:2491-2499))
    c28_u := c28_a ?<= 5;
    chku(c28_u, '1', "case 28 ufixed a ?<= 5");
    -- case 29: a ?> 5 with ufixed(1 downto -2)="1111" = 15/4 and the other operand = 15/4 -> '0'
    -- body :4150-4211 l OP to_ufixed(r, l%high, l%low) (the numeric_std/fixed operator of the cited family; to_ufixed(5,1,-2) saturates to 3.75 (:2491-2499))
    c29_u := c29_a ?> 5;
    chku(c29_u, '0', "case 29 ufixed a ?> 5");
    -- case 30: a ?>= 5 with ufixed(1 downto -2)="1111" = 15/4 and the other operand = 15/4 -> '1'
    -- body :4150-4211 l OP to_ufixed(r, l%high, l%low) (the numeric_std/fixed operator of the cited family; to_ufixed(5,1,-2) saturates to 3.75 (:2491-2499))
    c30_u := c30_a ?>= 5;
    chku(c30_u, '1', "case 30 ufixed a ?>= 5");
    -- case 31: a ?= (-3) with sfixed(3 downto -2)="110100" = -3 and the other operand = -3 -> '1'
    -- body :4602-4663 l OP to_sfixed(r, l%high, l%low) (the numeric_std/fixed operator of the cited family; to_sfixed(-3,3,-2) = -3.0)
    c31_u := c31_a ?= (-3);
    chku(c31_u, '1', "case 31 sfixed a ?= (-3)");
    -- case 32: a ?/= (-3) with sfixed(3 downto -2)="110100" = -3 and the other operand = -3 -> '0'
    -- body :4602-4663 l OP to_sfixed(r, l%high, l%low) (the numeric_std/fixed operator of the cited family; to_sfixed(-3,3,-2) = -3.0)
    c32_u := c32_a ?/= (-3);
    chku(c32_u, '0', "case 32 sfixed a ?/= (-3)");
    -- case 33: a ?< (-3) with sfixed(3 downto -2)="110100" = -3 and the other operand = -3 -> '0'
    -- body :4602-4663 l OP to_sfixed(r, l%high, l%low) (the numeric_std/fixed operator of the cited family; to_sfixed(-3,3,-2) = -3.0)
    c33_u := c33_a ?< (-3);
    chku(c33_u, '0', "case 33 sfixed a ?< (-3)");
    -- case 34: a ?<= (-3) with sfixed(3 downto -2)="110100" = -3 and the other operand = -3 -> '1'
    -- body :4602-4663 l OP to_sfixed(r, l%high, l%low) (the numeric_std/fixed operator of the cited family; to_sfixed(-3,3,-2) = -3.0)
    c34_u := c34_a ?<= (-3);
    chku(c34_u, '1', "case 34 sfixed a ?<= (-3)");
    -- case 35: a ?> (-3) with sfixed(3 downto -2)="110100" = -3 and the other operand = -3 -> '0'
    -- body :4602-4663 l OP to_sfixed(r, l%high, l%low) (the numeric_std/fixed operator of the cited family; to_sfixed(-3,3,-2) = -3.0)
    c35_u := c35_a ?> (-3);
    chku(c35_u, '0', "case 35 sfixed a ?> (-3)");
    -- case 36: a ?>= (-3) with sfixed(3 downto -2)="110100" = -3 and the other operand = -3 -> '1'
    -- body :4602-4663 l OP to_sfixed(r, l%high, l%low) (the numeric_std/fixed operator of the cited family; to_sfixed(-3,3,-2) = -3.0)
    c36_u := c36_a ?>= (-3);
    chku(c36_u, '1', "case 36 sfixed a ?>= (-3)");
    -- case 37: (-2) ?= a with sfixed(3 downto -2)="110100" = -3 and the other operand = -2 -> '0'
    -- body :4715-4776 l OP to_sfixed(r, l%high, l%low) (the numeric_std/fixed operator of the cited family; to_sfixed(-2,3,-2) = -2.0, integer on the left)
    c37_u := (-2) ?= c37_a;
    chku(c37_u, '0', "case 37 sfixed (-2) ?= a");
    -- case 38: (-2) ?/= a with sfixed(3 downto -2)="110100" = -3 and the other operand = -2 -> '1'
    -- body :4715-4776 l OP to_sfixed(r, l%high, l%low) (the numeric_std/fixed operator of the cited family; to_sfixed(-2,3,-2) = -2.0, integer on the left)
    c38_u := (-2) ?/= c38_a;
    chku(c38_u, '1', "case 38 sfixed (-2) ?/= a");
    -- case 39: (-2) ?< a with sfixed(3 downto -2)="110100" = -3 and the other operand = -2 -> '0'
    -- body :4715-4776 l OP to_sfixed(r, l%high, l%low) (the numeric_std/fixed operator of the cited family; to_sfixed(-2,3,-2) = -2.0, integer on the left)
    c39_u := (-2) ?< c39_a;
    chku(c39_u, '0', "case 39 sfixed (-2) ?< a");
    -- case 40: (-2) ?<= a with sfixed(3 downto -2)="110100" = -3 and the other operand = -2 -> '0'
    -- body :4715-4776 l OP to_sfixed(r, l%high, l%low) (the numeric_std/fixed operator of the cited family; to_sfixed(-2,3,-2) = -2.0, integer on the left)
    c40_u := (-2) ?<= c40_a;
    chku(c40_u, '0', "case 40 sfixed (-2) ?<= a");
    -- case 41: (-2) ?> a with sfixed(3 downto -2)="110100" = -3 and the other operand = -2 -> '1'
    -- body :4715-4776 l OP to_sfixed(r, l%high, l%low) (the numeric_std/fixed operator of the cited family; to_sfixed(-2,3,-2) = -2.0, integer on the left)
    c41_u := (-2) ?> c41_a;
    chku(c41_u, '1', "case 41 sfixed (-2) ?> a");
    -- case 42: (-2) ?>= a with sfixed(3 downto -2)="110100" = -3 and the other operand = -2 -> '1'
    -- body :4715-4776 l OP to_sfixed(r, l%high, l%low) (the numeric_std/fixed operator of the cited family; to_sfixed(-2,3,-2) = -2.0, integer on the left)
    c42_u := (-2) ?>= c42_a;
    chku(c42_u, '1', "case 42 sfixed (-2) ?>= a");
    -- case 43: a ?= 2 with sfixed(3 downto -2)="110100" = -3 and the other operand = 2 -> '0'
    -- body :4602-4663 l OP to_sfixed(r, l%high, l%low) (the numeric_std/fixed operator of the cited family; to_sfixed(2,3,-2) = 2.0)
    c43_u := c43_a ?= 2;
    chku(c43_u, '0', "case 43 sfixed a ?= 2");
    -- case 44: a ?/= 2 with sfixed(3 downto -2)="110100" = -3 and the other operand = 2 -> '1'
    -- body :4602-4663 l OP to_sfixed(r, l%high, l%low) (the numeric_std/fixed operator of the cited family; to_sfixed(2,3,-2) = 2.0)
    c44_u := c44_a ?/= 2;
    chku(c44_u, '1', "case 44 sfixed a ?/= 2");
    -- case 45: a ?< 2 with sfixed(3 downto -2)="110100" = -3 and the other operand = 2 -> '1'
    -- body :4602-4663 l OP to_sfixed(r, l%high, l%low) (the numeric_std/fixed operator of the cited family; to_sfixed(2,3,-2) = 2.0)
    c45_u := c45_a ?< 2;
    chku(c45_u, '1', "case 45 sfixed a ?< 2");
    -- case 46: a ?<= 2 with sfixed(3 downto -2)="110100" = -3 and the other operand = 2 -> '1'
    -- body :4602-4663 l OP to_sfixed(r, l%high, l%low) (the numeric_std/fixed operator of the cited family; to_sfixed(2,3,-2) = 2.0)
    c46_u := c46_a ?<= 2;
    chku(c46_u, '1', "case 46 sfixed a ?<= 2");
    -- case 47: a ?> 2 with sfixed(3 downto -2)="110100" = -3 and the other operand = 2 -> '0'
    -- body :4602-4663 l OP to_sfixed(r, l%high, l%low) (the numeric_std/fixed operator of the cited family; to_sfixed(2,3,-2) = 2.0)
    c47_u := c47_a ?> 2;
    chku(c47_u, '0', "case 47 sfixed a ?> 2");
    -- case 48: a ?>= 2 with sfixed(3 downto -2)="110100" = -3 and the other operand = 2 -> '0'
    -- body :4602-4663 l OP to_sfixed(r, l%high, l%low) (the numeric_std/fixed operator of the cited family; to_sfixed(2,3,-2) = 2.0)
    c48_u := c48_a ?>= 2;
    chku(c48_u, '0', "case 48 sfixed a ?>= 2");
    -- case 49: a ?= (-3.0) with sfixed(3 downto -2)="110100" = -3 and the other operand = -3 -> '1'
    -- body :4828-4889 l OP to_sfixed(r, l%high, l%low) (the numeric_std/fixed operator of the cited family; to_sfixed(-3.0,3,-2) exact)
    c49_u := c49_a ?= (-3.0);
    chku(c49_u, '1', "case 49 sfixed a ?= (-3.0)");
    -- case 50: a ?/= (-3.0) with sfixed(3 downto -2)="110100" = -3 and the other operand = -3 -> '0'
    -- body :4828-4889 l OP to_sfixed(r, l%high, l%low) (the numeric_std/fixed operator of the cited family; to_sfixed(-3.0,3,-2) exact)
    c50_u := c50_a ?/= (-3.0);
    chku(c50_u, '0', "case 50 sfixed a ?/= (-3.0)");
    -- case 51: a ?< (-3.0) with sfixed(3 downto -2)="110100" = -3 and the other operand = -3 -> '0'
    -- body :4828-4889 l OP to_sfixed(r, l%high, l%low) (the numeric_std/fixed operator of the cited family; to_sfixed(-3.0,3,-2) exact)
    c51_u := c51_a ?< (-3.0);
    chku(c51_u, '0', "case 51 sfixed a ?< (-3.0)");
    -- case 52: a ?<= (-3.0) with sfixed(3 downto -2)="110100" = -3 and the other operand = -3 -> '1'
    -- body :4828-4889 l OP to_sfixed(r, l%high, l%low) (the numeric_std/fixed operator of the cited family; to_sfixed(-3.0,3,-2) exact)
    c52_u := c52_a ?<= (-3.0);
    chku(c52_u, '1', "case 52 sfixed a ?<= (-3.0)");
    -- case 53: a ?> (-3.0) with sfixed(3 downto -2)="110100" = -3 and the other operand = -3 -> '0'
    -- body :4828-4889 l OP to_sfixed(r, l%high, l%low) (the numeric_std/fixed operator of the cited family; to_sfixed(-3.0,3,-2) exact)
    c53_u := c53_a ?> (-3.0);
    chku(c53_u, '0', "case 53 sfixed a ?> (-3.0)");
    -- case 54: a ?>= (-3.0) with sfixed(3 downto -2)="110100" = -3 and the other operand = -3 -> '1'
    -- body :4828-4889 l OP to_sfixed(r, l%high, l%low) (the numeric_std/fixed operator of the cited family; to_sfixed(-3.0,3,-2) exact)
    c54_u := c54_a ?>= (-3.0);
    chku(c54_u, '1', "case 54 sfixed a ?>= (-3.0)");
    -- case 55: (-0.5) ?= a with sfixed(3 downto -2)="110100" = -3 and the other operand = -1/2 -> '0'
    -- body :4941-5002 l OP to_sfixed(r, l%high, l%low) (the numeric_std/fixed operator of the cited family; to_sfixed(-0.5,3,-2) exact, real on the left)
    c55_u := (-0.5) ?= c55_a;
    chku(c55_u, '0', "case 55 sfixed (-0.5) ?= a");
    -- case 56: (-0.5) ?/= a with sfixed(3 downto -2)="110100" = -3 and the other operand = -1/2 -> '1'
    -- body :4941-5002 l OP to_sfixed(r, l%high, l%low) (the numeric_std/fixed operator of the cited family; to_sfixed(-0.5,3,-2) exact, real on the left)
    c56_u := (-0.5) ?/= c56_a;
    chku(c56_u, '1', "case 56 sfixed (-0.5) ?/= a");
    -- case 57: (-0.5) ?< a with sfixed(3 downto -2)="110100" = -3 and the other operand = -1/2 -> '0'
    -- body :4941-5002 l OP to_sfixed(r, l%high, l%low) (the numeric_std/fixed operator of the cited family; to_sfixed(-0.5,3,-2) exact, real on the left)
    c57_u := (-0.5) ?< c57_a;
    chku(c57_u, '0', "case 57 sfixed (-0.5) ?< a");
    if ok then
      report "PASS";
    end if;
    wait;
  end process;
end architecture;
