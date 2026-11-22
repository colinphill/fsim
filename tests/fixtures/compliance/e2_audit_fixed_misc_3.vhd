-- fsim: top=e2_audit_fixed_misc_3(audit) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- Package: IEEE.fixed_generic_pkg (via ieee.fixed_pkg), IEEE Std 1076-2019 G.4; audited against the vendored package body
-- (third_party/ieee-derived/2008/ieee/fixed_generic_pkg-body.vhdl). Family: relational operators = /= < <= > >= on
-- ufixed/sfixed (body :2068-2414) and the NATURAL/INTEGER/REAL overloads (body :4102-4900). Expected values are derived
-- NATURAL/INTEGER/REAL mixed operands. from the body text cited at each check, never from fsim output.
library ieee;
use ieee.std_logic_1164.all;
use ieee.fixed_pkg.all;

entity e2_audit_fixed_misc_3 is
end entity;

architecture audit of e2_audit_fixed_misc_3 is
begin
  process
    variable ok : boolean := true;
    variable bv : boolean;
    constant c33_a : ufixed(3 downto -2) := "011010";
    constant c34_a : ufixed(3 downto -2) := "011010";
    constant c35_a : ufixed(3 downto -2) := "011000";
    constant c36_a : ufixed(1 downto -2) := "1111";
    constant c37_a : ufixed(1 downto -2) := "1111";
    constant c38_a : ufixed(1 downto -2) := "0111";
    constant c39_a : ufixed(1 downto -2) := "1100";
    constant c40_a : ufixed(-1 downto -3) := "111";
    constant c41_a : ufixed(-1 downto -3) := "100";
    constant c42_a : ufixed(5 downto 2) := "0011";
    constant c43_a : ufixed(5 downto 2) := "0100";
    constant c44_a : sfixed(3 downto -2) := "001010";
    constant c45_a : sfixed(3 downto -2) := "110011";
    constant c46_a : sfixed(3 downto -2) := "110100";
    constant c47_a : sfixed(1 downto -2) := "0111";
    constant c48_a : sfixed(1 downto -2) := "1000";
    constant c49_a : sfixed(1 downto -2) := "1100";
    constant c50_a : sfixed(-1 downto -3) := "011";
    constant c51_a : sfixed(2 downto 0) := "111";
    constant c52_a : ufixed(3 downto -2) := "011010";
    constant c53_a : ufixed(3 downto -2) := "011010";
    constant c54_a : ufixed(3 downto -2) := "011010";
    constant c55_a : ufixed(3 downto -2) := "011011";
    constant c56_a : ufixed(1 downto -2) := "1111";
    constant c57_a : ufixed(-1 downto -3) := "100";
    constant c58_a : sfixed(3 downto -2) := "110000";
    constant c59_a : sfixed(3 downto -2) := "111110";
    constant c60_a : sfixed(3 downto -2) := "111110";
    constant c61_a : sfixed(1 downto -2) := "0111";
    constant c62_a : sfixed(1 downto -2) := "1110";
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
    -- case 33, ufixed 6.5 vs integer 6: 
    -- body :4102-4109 compares with the conversion to_ufixed(r, l%high, l%low): to_ufixed(6,3,-2): 6 fits, 6.0 (:2473-2518)
    -- fixed operand ufixed(3 downto -2)="011010" = 13/2; converted other operand = 6
    bv := (c33_a = 6); chk(bv, false, "cmp 33 ufixed 6.5 vs integer 6 =");
    bv := (c33_a /= 6); chk(bv, true, "cmp 33 ufixed 6.5 vs integer 6 /=");
    bv := (c33_a < 6); chk(bv, false, "cmp 33 ufixed 6.5 vs integer 6 <");
    bv := (c33_a <= 6); chk(bv, false, "cmp 33 ufixed 6.5 vs integer 6 <=");
    bv := (c33_a > 6); chk(bv, true, "cmp 33 ufixed 6.5 vs integer 6 >");
    bv := (c33_a >= 6); chk(bv, true, "cmp 33 ufixed 6.5 vs integer 6 >=");
    -- case 34, ufixed 6.5 vs integer 7: 
    -- body :4102-4109 compares with the conversion to_ufixed(r, l%high, l%low): to_ufixed(7,3,-2) = 7.0 (:2473-2518)
    -- fixed operand ufixed(3 downto -2)="011010" = 13/2; converted other operand = 7
    bv := (c34_a = 7); chk(bv, false, "cmp 34 ufixed 6.5 vs integer 7 =");
    bv := (c34_a /= 7); chk(bv, true, "cmp 34 ufixed 6.5 vs integer 7 /=");
    bv := (c34_a < 7); chk(bv, true, "cmp 34 ufixed 6.5 vs integer 7 <");
    bv := (c34_a <= 7); chk(bv, true, "cmp 34 ufixed 6.5 vs integer 7 <=");
    bv := (c34_a > 7); chk(bv, false, "cmp 34 ufixed 6.5 vs integer 7 >");
    bv := (c34_a >= 7); chk(bv, false, "cmp 34 ufixed 6.5 vs integer 7 >=");
    -- case 35, ufixed natural 6 vs 6.0: operand/fixed order swapped
    -- body :4215-4222 compares with the conversion to_ufixed(r, l%high, l%low): to_ufixed(6,3,-2) = 6.0
    -- fixed operand ufixed(3 downto -2)="011000" = 6; converted other operand = 6
    bv := (6 = c35_a); chk(bv, true, "cmp 35 ufixed natural 6 vs 6.0 =");
    bv := (6 /= c35_a); chk(bv, false, "cmp 35 ufixed natural 6 vs 6.0 /=");
    bv := (6 < c35_a); chk(bv, false, "cmp 35 ufixed natural 6 vs 6.0 <");
    bv := (6 <= c35_a); chk(bv, true, "cmp 35 ufixed natural 6 vs 6.0 <=");
    bv := (6 > c35_a); chk(bv, false, "cmp 35 ufixed natural 6 vs 6.0 >");
    bv := (6 >= c35_a); chk(bv, true, "cmp 35 ufixed natural 6 vs 6.0 >=");
    -- case 36, ufixed (1 downto -2) 3.75 vs 5 saturates: 
    -- body :4102-4109 compares with the conversion to_ufixed(r, l%high, l%low): to_ufixed(5,1,-2): after 2 integer bits argx/=0 (:2491-2499) -> saturate(1,-2) = all ones = 3.75 (:2910-2919), so 3.75 = 5 is TRUE
    -- fixed operand ufixed(1 downto -2)="1111" = 15/4; converted other operand = 15/4
    bv := (c36_a = 5); chk(bv, true, "cmp 36 ufixed (1 downto -2) 3.75 vs 5 saturates =");
    bv := (c36_a /= 5); chk(bv, false, "cmp 36 ufixed (1 downto -2) 3.75 vs 5 saturates /=");
    bv := (c36_a < 5); chk(bv, false, "cmp 36 ufixed (1 downto -2) 3.75 vs 5 saturates <");
    bv := (c36_a <= 5); chk(bv, true, "cmp 36 ufixed (1 downto -2) 3.75 vs 5 saturates <=");
    bv := (c36_a > 5); chk(bv, false, "cmp 36 ufixed (1 downto -2) 3.75 vs 5 saturates >");
    bv := (c36_a >= 5); chk(bv, true, "cmp 36 ufixed (1 downto -2) 3.75 vs 5 saturates >=");
    -- case 37, ufixed (1 downto -2) 3.75 vs 4 saturates: 
    -- body :4102-4109 compares with the conversion to_ufixed(r, l%high, l%low): to_ufixed(4,1,-2): bits 0,0 then argx=1 /= 0 -> saturate = 3.75 (:2491-2499)
    -- fixed operand ufixed(1 downto -2)="1111" = 15/4; converted other operand = 15/4
    bv := (c37_a = 4); chk(bv, true, "cmp 37 ufixed (1 downto -2) 3.75 vs 4 saturates =");
    bv := (c37_a /= 4); chk(bv, false, "cmp 37 ufixed (1 downto -2) 3.75 vs 4 saturates /=");
    bv := (c37_a < 4); chk(bv, false, "cmp 37 ufixed (1 downto -2) 3.75 vs 4 saturates <");
    bv := (c37_a <= 4); chk(bv, true, "cmp 37 ufixed (1 downto -2) 3.75 vs 4 saturates <=");
    bv := (c37_a > 4); chk(bv, false, "cmp 37 ufixed (1 downto -2) 3.75 vs 4 saturates >");
    bv := (c37_a >= 4); chk(bv, true, "cmp 37 ufixed (1 downto -2) 3.75 vs 4 saturates >=");
    -- case 38, ufixed (1 downto -2) 1.75 vs 5 saturates: 
    -- body :4102-4109 compares with the conversion to_ufixed(r, l%high, l%low): to_ufixed(5,1,-2) = 3.75 (saturate), so 1.75 < 5
    -- fixed operand ufixed(1 downto -2)="0111" = 7/4; converted other operand = 15/4
    bv := (c38_a = 5); chk(bv, false, "cmp 38 ufixed (1 downto -2) 1.75 vs 5 saturates =");
    bv := (c38_a /= 5); chk(bv, true, "cmp 38 ufixed (1 downto -2) 1.75 vs 5 saturates /=");
    bv := (c38_a < 5); chk(bv, true, "cmp 38 ufixed (1 downto -2) 1.75 vs 5 saturates <");
    bv := (c38_a <= 5); chk(bv, true, "cmp 38 ufixed (1 downto -2) 1.75 vs 5 saturates <=");
    bv := (c38_a > 5); chk(bv, false, "cmp 38 ufixed (1 downto -2) 1.75 vs 5 saturates >");
    bv := (c38_a >= 5); chk(bv, false, "cmp 38 ufixed (1 downto -2) 1.75 vs 5 saturates >=");
    -- case 39, ufixed (1 downto -2) 3.0 vs 3 exact: 
    -- body :4102-4109 compares with the conversion to_ufixed(r, l%high, l%low): to_ufixed(3,1,-2) = 3.0 exact
    -- fixed operand ufixed(1 downto -2)="1100" = 3; converted other operand = 3
    bv := (c39_a = 3); chk(bv, true, "cmp 39 ufixed (1 downto -2) 3.0 vs 3 exact =");
    bv := (c39_a /= 3); chk(bv, false, "cmp 39 ufixed (1 downto -2) 3.0 vs 3 exact /=");
    bv := (c39_a < 3); chk(bv, false, "cmp 39 ufixed (1 downto -2) 3.0 vs 3 exact <");
    bv := (c39_a <= 3); chk(bv, true, "cmp 39 ufixed (1 downto -2) 3.0 vs 3 exact <=");
    bv := (c39_a > 3); chk(bv, false, "cmp 39 ufixed (1 downto -2) 3.0 vs 3 exact >");
    bv := (c39_a >= 3); chk(bv, true, "cmp 39 ufixed (1 downto -2) 3.0 vs 3 exact >=");
    -- case 40, ufixed (-1 downto -3) 0.875 vs 1 saturates: 
    -- body :4102-4109 compares with the conversion to_ufixed(r, l%high, l%low): to_ufixed(1,-1,-3): sresult(-1 downto 0) is null, arg/=0 leaves argx/=0 -> saturate(-1,-3) = 0.875 (:2480-2499)
    -- fixed operand ufixed(-1 downto -3)="111" = 7/8; converted other operand = 7/8
    bv := (c40_a = 1); chk(bv, true, "cmp 40 ufixed (-1 downto -3) 0.875 vs 1 saturates =");
    bv := (c40_a /= 1); chk(bv, false, "cmp 40 ufixed (-1 downto -3) 0.875 vs 1 saturates /=");
    bv := (c40_a < 1); chk(bv, false, "cmp 40 ufixed (-1 downto -3) 0.875 vs 1 saturates <");
    bv := (c40_a <= 1); chk(bv, true, "cmp 40 ufixed (-1 downto -3) 0.875 vs 1 saturates <=");
    bv := (c40_a > 1); chk(bv, false, "cmp 40 ufixed (-1 downto -3) 0.875 vs 1 saturates >");
    bv := (c40_a >= 1); chk(bv, true, "cmp 40 ufixed (-1 downto -3) 0.875 vs 1 saturates >=");
    -- case 41, ufixed (-1 downto -3) 0.5 vs 0: 
    -- body :4102-4109 compares with the conversion to_ufixed(r, l%high, l%low): to_ufixed(0,..) = 0 (:2514)
    -- fixed operand ufixed(-1 downto -3)="100" = 1/2; converted other operand = 0
    bv := (c41_a = 0); chk(bv, false, "cmp 41 ufixed (-1 downto -3) 0.5 vs 0 =");
    bv := (c41_a /= 0); chk(bv, true, "cmp 41 ufixed (-1 downto -3) 0.5 vs 0 /=");
    bv := (c41_a < 0); chk(bv, false, "cmp 41 ufixed (-1 downto -3) 0.5 vs 0 <");
    bv := (c41_a <= 0); chk(bv, false, "cmp 41 ufixed (-1 downto -3) 0.5 vs 0 <=");
    bv := (c41_a > 0); chk(bv, true, "cmp 41 ufixed (-1 downto -3) 0.5 vs 0 >");
    bv := (c41_a >= 0); chk(bv, true, "cmp 41 ufixed (-1 downto -3) 0.5 vs 0 >=");
    -- case 42, ufixed (5 downto 2) 12 vs 13 rounds to 12: 
    -- body :4102-4109 compares with the conversion to_ufixed(r, l%high, l%low): resize drops 2 low bits "01" with fixed_round (:3350-3390), remainder top bit 0 -> no round-up (round_fixed :219-224) -> 12
    -- fixed operand ufixed(5 downto 2)="0011" = 12; converted other operand = 12
    bv := (c42_a = 13); chk(bv, true, "cmp 42 ufixed (5 downto 2) 12 vs 13 rounds to 12 =");
    bv := (c42_a /= 13); chk(bv, false, "cmp 42 ufixed (5 downto 2) 12 vs 13 rounds to 12 /=");
    bv := (c42_a < 13); chk(bv, false, "cmp 42 ufixed (5 downto 2) 12 vs 13 rounds to 12 <");
    bv := (c42_a <= 13); chk(bv, true, "cmp 42 ufixed (5 downto 2) 12 vs 13 rounds to 12 <=");
    bv := (c42_a > 13); chk(bv, false, "cmp 42 ufixed (5 downto 2) 12 vs 13 rounds to 12 >");
    bv := (c42_a >= 13); chk(bv, true, "cmp 42 ufixed (5 downto 2) 12 vs 13 rounds to 12 >=");
    -- case 43, ufixed (5 downto 2) 16 vs 15 rounds to 16: 
    -- body :4102-4109 compares with the conversion to_ufixed(r, l%high, l%low): resize remainder "11": top bit 1 and a lower bit 1 -> round up (round_fixed :219-224) -> 16
    -- fixed operand ufixed(5 downto 2)="0100" = 16; converted other operand = 16
    bv := (c43_a = 15); chk(bv, true, "cmp 43 ufixed (5 downto 2) 16 vs 15 rounds to 16 =");
    bv := (c43_a /= 15); chk(bv, false, "cmp 43 ufixed (5 downto 2) 16 vs 15 rounds to 16 /=");
    bv := (c43_a < 15); chk(bv, false, "cmp 43 ufixed (5 downto 2) 16 vs 15 rounds to 16 <");
    bv := (c43_a <= 15); chk(bv, true, "cmp 43 ufixed (5 downto 2) 16 vs 15 rounds to 16 <=");
    bv := (c43_a > 15); chk(bv, false, "cmp 43 ufixed (5 downto 2) 16 vs 15 rounds to 16 >");
    bv := (c43_a >= 15); chk(bv, true, "cmp 43 ufixed (5 downto 2) 16 vs 15 rounds to 16 >=");
    -- case 44, sfixed 2.5 vs integer 2: 
    -- body :4554-4561 compares with the conversion to_sfixed(r, l%high, l%low): to_sfixed(2,3,-2) = 2.0 exact (:2520-2577)
    -- fixed operand sfixed(3 downto -2)="001010" = 5/2; converted other operand = 2
    bv := (c44_a = 2); chk(bv, false, "cmp 44 sfixed 2.5 vs integer 2 =");
    bv := (c44_a /= 2); chk(bv, true, "cmp 44 sfixed 2.5 vs integer 2 /=");
    bv := (c44_a < 2); chk(bv, false, "cmp 44 sfixed 2.5 vs integer 2 <");
    bv := (c44_a <= 2); chk(bv, false, "cmp 44 sfixed 2.5 vs integer 2 <=");
    bv := (c44_a > 2); chk(bv, true, "cmp 44 sfixed 2.5 vs integer 2 >");
    bv := (c44_a >= 2); chk(bv, true, "cmp 44 sfixed 2.5 vs integer 2 >=");
    -- case 45, sfixed -3.25 vs integer -3: 
    -- body :4554-4561 compares with the conversion to_sfixed(r, l%high, l%low): to_sfixed(-3,3,-2) = -3.0 exact (:2520-2577)
    -- fixed operand sfixed(3 downto -2)="110011" = -13/4; converted other operand = -3
    bv := (c45_a = (-3)); chk(bv, false, "cmp 45 sfixed -3.25 vs integer -3 =");
    bv := (c45_a /= (-3)); chk(bv, true, "cmp 45 sfixed -3.25 vs integer -3 /=");
    bv := (c45_a < (-3)); chk(bv, true, "cmp 45 sfixed -3.25 vs integer -3 <");
    bv := (c45_a <= (-3)); chk(bv, true, "cmp 45 sfixed -3.25 vs integer -3 <=");
    bv := (c45_a > (-3)); chk(bv, false, "cmp 45 sfixed -3.25 vs integer -3 >");
    bv := (c45_a >= (-3)); chk(bv, false, "cmp 45 sfixed -3.25 vs integer -3 >=");
    -- case 46, sfixed integer -3 vs -3.0: operand/fixed order swapped
    -- body :4667-4674 compares with the conversion to_sfixed(r, l%high, l%low): to_sfixed(-3,3,-2) = -3.0
    -- fixed operand sfixed(3 downto -2)="110100" = -3; converted other operand = -3
    bv := ((-3) = c46_a); chk(bv, true, "cmp 46 sfixed integer -3 vs -3.0 =");
    bv := ((-3) /= c46_a); chk(bv, false, "cmp 46 sfixed integer -3 vs -3.0 /=");
    bv := ((-3) < c46_a); chk(bv, false, "cmp 46 sfixed integer -3 vs -3.0 <");
    bv := ((-3) <= c46_a); chk(bv, true, "cmp 46 sfixed integer -3 vs -3.0 <=");
    bv := ((-3) > c46_a); chk(bv, false, "cmp 46 sfixed integer -3 vs -3.0 >");
    bv := ((-3) >= c46_a); chk(bv, true, "cmp 46 sfixed integer -3 vs -3.0 >=");
    -- case 47, sfixed (1 downto -2) 1.75 vs 5 saturates: 
    -- body :4554-4561 compares with the conversion to_sfixed(r, l%high, l%low): to_sfixed(5,1,-2): argx/=0 -> saturate(1,-2) = 0111 = 1.75 (:2548-2563, :2922-2933), so 1.75 = 5 is TRUE
    -- fixed operand sfixed(1 downto -2)="0111" = 7/4; converted other operand = 7/4
    bv := (c47_a = 5); chk(bv, true, "cmp 47 sfixed (1 downto -2) 1.75 vs 5 saturates =");
    bv := (c47_a /= 5); chk(bv, false, "cmp 47 sfixed (1 downto -2) 1.75 vs 5 saturates /=");
    bv := (c47_a < 5); chk(bv, false, "cmp 47 sfixed (1 downto -2) 1.75 vs 5 saturates <");
    bv := (c47_a <= 5); chk(bv, true, "cmp 47 sfixed (1 downto -2) 1.75 vs 5 saturates <=");
    bv := (c47_a > 5); chk(bv, false, "cmp 47 sfixed (1 downto -2) 1.75 vs 5 saturates >");
    bv := (c47_a >= 5); chk(bv, true, "cmp 47 sfixed (1 downto -2) 1.75 vs 5 saturates >=");
    -- case 48, sfixed (1 downto -2) -2.0 vs -5 saturates: 
    -- body :4554-4561 compares with the conversion to_sfixed(r, l%high, l%low): to_sfixed(-5,1,-2): underflow -> not saturate = 1000 = -2.0 (:2556-2561)
    -- fixed operand sfixed(1 downto -2)="1000" = -2; converted other operand = -2
    bv := (c48_a = (-5)); chk(bv, true, "cmp 48 sfixed (1 downto -2) -2.0 vs -5 saturates =");
    bv := (c48_a /= (-5)); chk(bv, false, "cmp 48 sfixed (1 downto -2) -2.0 vs -5 saturates /=");
    bv := (c48_a < (-5)); chk(bv, false, "cmp 48 sfixed (1 downto -2) -2.0 vs -5 saturates <");
    bv := (c48_a <= (-5)); chk(bv, true, "cmp 48 sfixed (1 downto -2) -2.0 vs -5 saturates <=");
    bv := (c48_a > (-5)); chk(bv, false, "cmp 48 sfixed (1 downto -2) -2.0 vs -5 saturates >");
    bv := (c48_a >= (-5)); chk(bv, true, "cmp 48 sfixed (1 downto -2) -2.0 vs -5 saturates >=");
    -- case 49, sfixed (1 downto -2) -1.0 vs -5 saturates: 
    -- body :4554-4561 compares with the conversion to_sfixed(r, l%high, l%low): to_sfixed(-5,1,-2) = -2.0 so -1.0 > -5
    -- fixed operand sfixed(1 downto -2)="1100" = -1; converted other operand = -2
    bv := (c49_a = (-5)); chk(bv, false, "cmp 49 sfixed (1 downto -2) -1.0 vs -5 saturates =");
    bv := (c49_a /= (-5)); chk(bv, true, "cmp 49 sfixed (1 downto -2) -1.0 vs -5 saturates /=");
    bv := (c49_a < (-5)); chk(bv, false, "cmp 49 sfixed (1 downto -2) -1.0 vs -5 saturates <");
    bv := (c49_a <= (-5)); chk(bv, false, "cmp 49 sfixed (1 downto -2) -1.0 vs -5 saturates <=");
    bv := (c49_a > (-5)); chk(bv, true, "cmp 49 sfixed (1 downto -2) -1.0 vs -5 saturates >");
    bv := (c49_a >= (-5)); chk(bv, true, "cmp 49 sfixed (1 downto -2) -1.0 vs -5 saturates >=");
    -- case 50, sfixed (-1 downto -3) 0.375 vs 1 saturates: 
    -- body :4554-4561 compares with the conversion to_sfixed(r, l%high, l%low): to_sfixed(1,-1,-3): left_index<0 -> truncated branch (:2548) -> saturate(-1,-3) = 011 = 0.375
    -- fixed operand sfixed(-1 downto -3)="011" = 3/8; converted other operand = 3/8
    bv := (c50_a = 1); chk(bv, true, "cmp 50 sfixed (-1 downto -3) 0.375 vs 1 saturates =");
    bv := (c50_a /= 1); chk(bv, false, "cmp 50 sfixed (-1 downto -3) 0.375 vs 1 saturates /=");
    bv := (c50_a < 1); chk(bv, false, "cmp 50 sfixed (-1 downto -3) 0.375 vs 1 saturates <");
    bv := (c50_a <= 1); chk(bv, true, "cmp 50 sfixed (-1 downto -3) 0.375 vs 1 saturates <=");
    bv := (c50_a > 1); chk(bv, false, "cmp 50 sfixed (-1 downto -3) 0.375 vs 1 saturates >");
    bv := (c50_a >= 1); chk(bv, true, "cmp 50 sfixed (-1 downto -3) 0.375 vs 1 saturates >=");
    -- case 51, sfixed (2 downto 0) -1 vs -1: 
    -- body :4554-4561 compares with the conversion to_sfixed(r, l%high, l%low): to_sfixed(-1,2,0) = 111 exact
    -- fixed operand sfixed(2 downto 0)="111" = -1; converted other operand = -1
    bv := (c51_a = (-1)); chk(bv, true, "cmp 51 sfixed (2 downto 0) -1 vs -1 =");
    bv := (c51_a /= (-1)); chk(bv, false, "cmp 51 sfixed (2 downto 0) -1 vs -1 /=");
    bv := (c51_a < (-1)); chk(bv, false, "cmp 51 sfixed (2 downto 0) -1 vs -1 <");
    bv := (c51_a <= (-1)); chk(bv, true, "cmp 51 sfixed (2 downto 0) -1 vs -1 <=");
    bv := (c51_a > (-1)); chk(bv, false, "cmp 51 sfixed (2 downto 0) -1 vs -1 >");
    bv := (c51_a >= (-1)); chk(bv, true, "cmp 51 sfixed (2 downto 0) -1 vs -1 >=");
    -- case 52, ufixed 6.5 vs real 6.5: 
    -- body :4328-4335 compares with the conversion to_ufixed(r, l%high, l%low): to_ufixed(6.5,3,-2) exact (:2579-2635)
    -- fixed operand ufixed(3 downto -2)="011010" = 13/2; converted other operand = 13/2
    bv := (c52_a = 6.5); chk(bv, true, "cmp 52 ufixed 6.5 vs real 6.5 =");
    bv := (c52_a /= 6.5); chk(bv, false, "cmp 52 ufixed 6.5 vs real 6.5 /=");
    bv := (c52_a < 6.5); chk(bv, false, "cmp 52 ufixed 6.5 vs real 6.5 <");
    bv := (c52_a <= 6.5); chk(bv, true, "cmp 52 ufixed 6.5 vs real 6.5 <=");
    bv := (c52_a > 6.5); chk(bv, false, "cmp 52 ufixed 6.5 vs real 6.5 >");
    bv := (c52_a >= 6.5); chk(bv, true, "cmp 52 ufixed 6.5 vs real 6.5 >=");
    -- case 53, ufixed 6.5 vs real 6.6 rounds to 6.5: 
    -- body :4328-4335 compares with the conversion to_ufixed(r, l%high, l%low): to_ufixed(6.6,3,-2): guard bits give 6.59375, remainder "011" top bit 0 -> no round-up (:2613-2625) -> 6.5
    -- fixed operand ufixed(3 downto -2)="011010" = 13/2; converted other operand = 13/2
    bv := (c53_a = 6.6); chk(bv, true, "cmp 53 ufixed 6.5 vs real 6.6 rounds to 6.5 =");
    bv := (c53_a /= 6.6); chk(bv, false, "cmp 53 ufixed 6.5 vs real 6.6 rounds to 6.5 /=");
    bv := (c53_a < 6.6); chk(bv, false, "cmp 53 ufixed 6.5 vs real 6.6 rounds to 6.5 <");
    bv := (c53_a <= 6.6); chk(bv, true, "cmp 53 ufixed 6.5 vs real 6.6 rounds to 6.5 <=");
    bv := (c53_a > 6.6); chk(bv, false, "cmp 53 ufixed 6.5 vs real 6.6 rounds to 6.5 >");
    bv := (c53_a >= 6.6); chk(bv, true, "cmp 53 ufixed 6.5 vs real 6.6 rounds to 6.5 >=");
    -- case 54, ufixed 6.5 vs real 6.625 tie to even: 
    -- body :4328-4335 compares with the conversion to_ufixed(r, l%high, l%low): remainder "100", arg low bit 0, no lower remainder bits -> round_fixed :219-224 rounds=false -> 6.5
    -- fixed operand ufixed(3 downto -2)="011010" = 13/2; converted other operand = 13/2
    bv := (c54_a = 6.625); chk(bv, true, "cmp 54 ufixed 6.5 vs real 6.625 tie to even =");
    bv := (c54_a /= 6.625); chk(bv, false, "cmp 54 ufixed 6.5 vs real 6.625 tie to even /=");
    bv := (c54_a < 6.625); chk(bv, false, "cmp 54 ufixed 6.5 vs real 6.625 tie to even <");
    bv := (c54_a <= 6.625); chk(bv, true, "cmp 54 ufixed 6.5 vs real 6.625 tie to even <=");
    bv := (c54_a > 6.625); chk(bv, false, "cmp 54 ufixed 6.5 vs real 6.625 tie to even >");
    bv := (c54_a >= 6.625); chk(bv, true, "cmp 54 ufixed 6.5 vs real 6.625 tie to even >=");
    -- case 55, ufixed 6.75 vs real 6.875 rounds up: 
    -- body :4328-4335 compares with the conversion to_ufixed(r, l%high, l%low): remainder "100", arg low bit (index -2) = 1 -> rounds up -> 7.0 (round_fixed :219-224), so 6.75 < 6.875
    -- fixed operand ufixed(3 downto -2)="011011" = 27/4; converted other operand = 7
    bv := (c55_a = 6.875); chk(bv, false, "cmp 55 ufixed 6.75 vs real 6.875 rounds up =");
    bv := (c55_a /= 6.875); chk(bv, true, "cmp 55 ufixed 6.75 vs real 6.875 rounds up /=");
    bv := (c55_a < 6.875); chk(bv, true, "cmp 55 ufixed 6.75 vs real 6.875 rounds up <");
    bv := (c55_a <= 6.875); chk(bv, true, "cmp 55 ufixed 6.75 vs real 6.875 rounds up <=");
    bv := (c55_a > 6.875); chk(bv, false, "cmp 55 ufixed 6.75 vs real 6.875 rounds up >");
    bv := (c55_a >= 6.875); chk(bv, false, "cmp 55 ufixed 6.75 vs real 6.875 rounds up >=");
    -- case 56, ufixed (1 downto -2) 3.75 vs real 5.0 saturates: 
    -- body :4328-4335 compares with the conversion to_ufixed(r, l%high, l%low): presult >= 2**(left_index+1) -> saturate (:2603-2611) = 3.75
    -- fixed operand ufixed(1 downto -2)="1111" = 15/4; converted other operand = 15/4
    bv := (c56_a = 5.0); chk(bv, true, "cmp 56 ufixed (1 downto -2) 3.75 vs real 5.0 saturates =");
    bv := (c56_a /= 5.0); chk(bv, false, "cmp 56 ufixed (1 downto -2) 3.75 vs real 5.0 saturates /=");
    bv := (c56_a < 5.0); chk(bv, false, "cmp 56 ufixed (1 downto -2) 3.75 vs real 5.0 saturates <");
    bv := (c56_a <= 5.0); chk(bv, true, "cmp 56 ufixed (1 downto -2) 3.75 vs real 5.0 saturates <=");
    bv := (c56_a > 5.0); chk(bv, false, "cmp 56 ufixed (1 downto -2) 3.75 vs real 5.0 saturates >");
    bv := (c56_a >= 5.0); chk(bv, true, "cmp 56 ufixed (1 downto -2) 3.75 vs real 5.0 saturates >=");
    -- case 57, ufixed real 0.5 vs 0.5: operand/fixed order swapped
    -- body :4441-4448 compares with the conversion to_ufixed(r, l%high, l%low): to_ufixed(0.5,-1,-3) = 100 exact
    -- fixed operand ufixed(-1 downto -3)="100" = 1/2; converted other operand = 1/2
    bv := (0.5 = c57_a); chk(bv, true, "cmp 57 ufixed real 0.5 vs 0.5 =");
    bv := (0.5 /= c57_a); chk(bv, false, "cmp 57 ufixed real 0.5 vs 0.5 /=");
    bv := (0.5 < c57_a); chk(bv, false, "cmp 57 ufixed real 0.5 vs 0.5 <");
    bv := (0.5 <= c57_a); chk(bv, true, "cmp 57 ufixed real 0.5 vs 0.5 <=");
    bv := (0.5 > c57_a); chk(bv, false, "cmp 57 ufixed real 0.5 vs 0.5 >");
    bv := (0.5 >= c57_a); chk(bv, true, "cmp 57 ufixed real 0.5 vs 0.5 >=");
    -- case 58, sfixed -4.0 vs real -1.0: 
    -- body :4780-4787 compares with the conversion to_sfixed(r, l%high, l%low): to_sfixed(-1.0,3,-2) = -1.0 (:2637-2694)
    -- fixed operand sfixed(3 downto -2)="110000" = -4; converted other operand = -1
    bv := (c58_a = (-1.0)); chk(bv, false, "cmp 58 sfixed -4.0 vs real -1.0 =");
    bv := (c58_a /= (-1.0)); chk(bv, true, "cmp 58 sfixed -4.0 vs real -1.0 /=");
    bv := (c58_a < (-1.0)); chk(bv, true, "cmp 58 sfixed -4.0 vs real -1.0 <");
    bv := (c58_a <= (-1.0)); chk(bv, true, "cmp 58 sfixed -4.0 vs real -1.0 <=");
    bv := (c58_a > (-1.0)); chk(bv, false, "cmp 58 sfixed -4.0 vs real -1.0 >");
    bv := (c58_a >= (-1.0)); chk(bv, false, "cmp 58 sfixed -4.0 vs real -1.0 >=");
    -- case 59, sfixed -0.5 vs real -0.375 tie to even: 
    -- body :4780-4787 compares with the conversion to_sfixed(r, l%high, l%low): negated guard-bit value: remainder "100", arg low bit 0 -> round_fixed :252-257 no round-up -> -0.5
    -- fixed operand sfixed(3 downto -2)="111110" = -1/2; converted other operand = -1/2
    bv := (c59_a = (-0.375)); chk(bv, true, "cmp 59 sfixed -0.5 vs real -0.375 tie to even =");
    bv := (c59_a /= (-0.375)); chk(bv, false, "cmp 59 sfixed -0.5 vs real -0.375 tie to even /=");
    bv := (c59_a < (-0.375)); chk(bv, false, "cmp 59 sfixed -0.5 vs real -0.375 tie to even <");
    bv := (c59_a <= (-0.375)); chk(bv, true, "cmp 59 sfixed -0.5 vs real -0.375 tie to even <=");
    bv := (c59_a > (-0.375)); chk(bv, false, "cmp 59 sfixed -0.5 vs real -0.375 tie to even >");
    bv := (c59_a >= (-0.375)); chk(bv, true, "cmp 59 sfixed -0.5 vs real -0.375 tie to even >=");
    -- case 60, sfixed -0.5 vs real -0.625 rounds to -0.5: 
    -- body :4780-4787 compares with the conversion to_sfixed(r, l%high, l%low): negated Xresult = -0.75 + remainder "100"; arg = -0.75 low bit 1 -> rounds up -> -0.5 (round_fixed :252-257)
    -- fixed operand sfixed(3 downto -2)="111110" = -1/2; converted other operand = -1/2
    bv := (c60_a = (-0.625)); chk(bv, true, "cmp 60 sfixed -0.5 vs real -0.625 rounds to -0.5 =");
    bv := (c60_a /= (-0.625)); chk(bv, false, "cmp 60 sfixed -0.5 vs real -0.625 rounds to -0.5 /=");
    bv := (c60_a < (-0.625)); chk(bv, false, "cmp 60 sfixed -0.5 vs real -0.625 rounds to -0.5 <");
    bv := (c60_a <= (-0.625)); chk(bv, true, "cmp 60 sfixed -0.5 vs real -0.625 rounds to -0.5 <=");
    bv := (c60_a > (-0.625)); chk(bv, false, "cmp 60 sfixed -0.5 vs real -0.625 rounds to -0.5 >");
    bv := (c60_a >= (-0.625)); chk(bv, true, "cmp 60 sfixed -0.5 vs real -0.625 rounds to -0.5 >=");
    -- case 61, sfixed (1 downto -2) 1.75 vs real 3.0 saturates: 
    -- body :4780-4787 compares with the conversion to_sfixed(r, l%high, l%low): arg >= 2**left_index -> saturate = 1.75 (:2655-2665)
    -- fixed operand sfixed(1 downto -2)="0111" = 7/4; converted other operand = 7/4
    bv := (c61_a = 3.0); chk(bv, true, "cmp 61 sfixed (1 downto -2) 1.75 vs real 3.0 saturates =");
    bv := (c61_a /= 3.0); chk(bv, false, "cmp 61 sfixed (1 downto -2) 1.75 vs real 3.0 saturates /=");
    bv := (c61_a < 3.0); chk(bv, false, "cmp 61 sfixed (1 downto -2) 1.75 vs real 3.0 saturates <");
    bv := (c61_a <= 3.0); chk(bv, true, "cmp 61 sfixed (1 downto -2) 1.75 vs real 3.0 saturates <=");
    bv := (c61_a > 3.0); chk(bv, false, "cmp 61 sfixed (1 downto -2) 1.75 vs real 3.0 saturates >");
    bv := (c61_a >= 3.0); chk(bv, true, "cmp 61 sfixed (1 downto -2) 1.75 vs real 3.0 saturates >=");
    -- case 62, sfixed real -0.5 vs -0.5: operand/fixed order swapped
    -- body :4893-4900 compares with the conversion to_sfixed(r, l%high, l%low): to_sfixed(-0.5,1,-2) = 1110 = -0.5 exact; real on the left
    -- fixed operand sfixed(1 downto -2)="1110" = -1/2; converted other operand = -1/2
    bv := ((-0.5) = c62_a); chk(bv, true, "cmp 62 sfixed real -0.5 vs -0.5 =");
    bv := ((-0.5) /= c62_a); chk(bv, false, "cmp 62 sfixed real -0.5 vs -0.5 /=");
    bv := ((-0.5) < c62_a); chk(bv, false, "cmp 62 sfixed real -0.5 vs -0.5 <");
    bv := ((-0.5) <= c62_a); chk(bv, true, "cmp 62 sfixed real -0.5 vs -0.5 <=");
    bv := ((-0.5) > c62_a); chk(bv, false, "cmp 62 sfixed real -0.5 vs -0.5 >");
    bv := ((-0.5) >= c62_a); chk(bv, true, "cmp 62 sfixed real -0.5 vs -0.5 >=");
    if ok then
      report "PASS";
    end if;
    wait;
  end process;
end architecture;
