-- fsim: top=e2_audit_fixed_misc_2(audit) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- Package: IEEE.fixed_generic_pkg (via ieee.fixed_pkg), IEEE Std 1076-2019 G.4; audited against the vendored package body
-- (third_party/ieee-derived/2008/ieee/fixed_generic_pkg-body.vhdl). Family: relational operators = /= < <= > >= on
-- ufixed/sfixed (body :2068-2414) and the NATURAL/INTEGER/REAL overloads (body :4102-4900). Expected values are derived
-- sfixed operands only. from the body text cited at each check, never from fsim output.
library ieee;
use ieee.std_logic_1164.all;
use ieee.fixed_pkg.all;

entity e2_audit_fixed_misc_2 is
end entity;

architecture audit of e2_audit_fixed_misc_2 is
begin
  process
    variable ok : boolean := true;
    variable bv : boolean;
    constant c18_a : sfixed(3 downto -2) := "110100";
    constant c18_b : sfixed(1 downto -1) := "101";
    constant c19_a : sfixed(3 downto 0) := "1111";
    constant c19_b : sfixed(7 downto 0) := "11111111";
    constant c20_a : sfixed(3 downto 0) := "1000";
    constant c20_b : sfixed(3 downto 0) := "0111";
    constant c21_a : sfixed(0 downto -2) := "111";
    constant c21_b : sfixed(-1 downto -2) := "11";
    constant c22_a : sfixed(2 downto 0) := "011";
    constant c22_b : sfixed(4 downto 2) := "100";
    constant c23_a : sfixed(2 downto 2) := "1";
    constant c23_b : sfixed(3 downto 0) := "1100";
    constant c24_a : sfixed(2 downto 2) := "1";
    constant c24_b : sfixed(0 downto 0) := "0";
    constant c25_a : sfixed(1 downto -2) := "0111";
    constant c25_b : sfixed(0 downto -1) := "01";
    constant c26_a : sfixed(3 downto 0) := "1HLH";
    constant c26_b : sfixed(3 downto 0) := "1101";
    constant c27_a : sfixed(3 downto 0) := "1HLH";
    constant c27_b : sfixed(3 downto 0) := "1110";
    constant c28_a : sfixed(3 downto 0) := "01X1";
    constant c28_b : sfixed(3 downto 0) := "0101";
    constant c29_a : sfixed(3 downto 0) := "0101";
    constant c29_b : sfixed(3 downto 0) := "01Z1";
    constant c30_a : sfixed(3 downto 0) := "U101";
    constant c30_b : sfixed(3 downto 0) := "0101";
    constant c31_a : sfixed(3 downto 0) := "1001";
    constant c31_b : sfixed(3 downto 0) := "W001";
    constant c32_a : sfixed(3 downto 0) := "0101";
    constant c32_b : sfixed(3 downto 0) := "010-";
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
    -- case 18, sfixed -3.0 vs -1.5
    -- body :2068-2414 resize both to the common range then numeric_std compare (L/H -> 0/1 via TO_01, numeric_std-body :1791-1799, :1335-1342)
    -- left sfixed(3 downto -2)="110100" = -3, right sfixed(1 downto -1)="101" = -3/2
    bv := (c18_a = c18_b); chk(bv, false, "cmp 18 sfixed -3.0 vs -1.5 =");
    bv := (c18_a /= c18_b); chk(bv, true, "cmp 18 sfixed -3.0 vs -1.5 /=");
    bv := (c18_a < c18_b); chk(bv, true, "cmp 18 sfixed -3.0 vs -1.5 <");
    bv := (c18_a <= c18_b); chk(bv, true, "cmp 18 sfixed -3.0 vs -1.5 <=");
    bv := (c18_a > c18_b); chk(bv, false, "cmp 18 sfixed -3.0 vs -1.5 >");
    bv := (c18_a >= c18_b); chk(bv, false, "cmp 18 sfixed -3.0 vs -1.5 >=");
    -- case 19, sfixed -1 vs -1 sign extension
    -- body :2068-2414 resize both to the common range then numeric_std compare (L/H -> 0/1 via TO_01, numeric_std-body :1791-1799, :1335-1342)
    -- left sfixed(3 downto 0)="1111" = -1, right sfixed(7 downto 0)="11111111" = -1
    bv := (c19_a = c19_b); chk(bv, true, "cmp 19 sfixed -1 vs -1 sign extension =");
    bv := (c19_a /= c19_b); chk(bv, false, "cmp 19 sfixed -1 vs -1 sign extension /=");
    bv := (c19_a < c19_b); chk(bv, false, "cmp 19 sfixed -1 vs -1 sign extension <");
    bv := (c19_a <= c19_b); chk(bv, true, "cmp 19 sfixed -1 vs -1 sign extension <=");
    bv := (c19_a > c19_b); chk(bv, false, "cmp 19 sfixed -1 vs -1 sign extension >");
    bv := (c19_a >= c19_b); chk(bv, true, "cmp 19 sfixed -1 vs -1 sign extension >=");
    -- case 20, sfixed -8 vs 7 high bit is sign
    -- body :2068-2414 resize both to the common range then numeric_std compare (L/H -> 0/1 via TO_01, numeric_std-body :1791-1799, :1335-1342)
    -- left sfixed(3 downto 0)="1000" = -8, right sfixed(3 downto 0)="0111" = 7
    bv := (c20_a = c20_b); chk(bv, false, "cmp 20 sfixed -8 vs 7 high bit is sign =");
    bv := (c20_a /= c20_b); chk(bv, true, "cmp 20 sfixed -8 vs 7 high bit is sign /=");
    bv := (c20_a < c20_b); chk(bv, true, "cmp 20 sfixed -8 vs 7 high bit is sign <");
    bv := (c20_a <= c20_b); chk(bv, true, "cmp 20 sfixed -8 vs 7 high bit is sign <=");
    bv := (c20_a > c20_b); chk(bv, false, "cmp 20 sfixed -8 vs 7 high bit is sign >");
    bv := (c20_a >= c20_b); chk(bv, false, "cmp 20 sfixed -8 vs 7 high bit is sign >=");
    -- case 21, sfixed -0.25 vs -0.25 negative high index
    -- body :2068-2414 resize both to the common range then numeric_std compare (L/H -> 0/1 via TO_01, numeric_std-body :1791-1799, :1335-1342)
    -- left sfixed(0 downto -2)="111" = -1/4, right sfixed(-1 downto -2)="11" = -1/4
    bv := (c21_a = c21_b); chk(bv, true, "cmp 21 sfixed -0.25 vs -0.25 negative high index =");
    bv := (c21_a /= c21_b); chk(bv, false, "cmp 21 sfixed -0.25 vs -0.25 negative high index /=");
    bv := (c21_a < c21_b); chk(bv, false, "cmp 21 sfixed -0.25 vs -0.25 negative high index <");
    bv := (c21_a <= c21_b); chk(bv, true, "cmp 21 sfixed -0.25 vs -0.25 negative high index <=");
    bv := (c21_a > c21_b); chk(bv, false, "cmp 21 sfixed -0.25 vs -0.25 negative high index >");
    bv := (c21_a >= c21_b); chk(bv, true, "cmp 21 sfixed -0.25 vs -0.25 negative high index >=");
    -- case 22, sfixed 3 vs -16
    -- body :2068-2414 resize both to the common range then numeric_std compare (L/H -> 0/1 via TO_01, numeric_std-body :1791-1799, :1335-1342)
    -- left sfixed(2 downto 0)="011" = 3, right sfixed(4 downto 2)="100" = -16
    bv := (c22_a = c22_b); chk(bv, false, "cmp 22 sfixed 3 vs -16 =");
    bv := (c22_a /= c22_b); chk(bv, true, "cmp 22 sfixed 3 vs -16 /=");
    bv := (c22_a < c22_b); chk(bv, false, "cmp 22 sfixed 3 vs -16 <");
    bv := (c22_a <= c22_b); chk(bv, false, "cmp 22 sfixed 3 vs -16 <=");
    bv := (c22_a > c22_b); chk(bv, true, "cmp 22 sfixed 3 vs -16 >");
    bv := (c22_a >= c22_b); chk(bv, true, "cmp 22 sfixed 3 vs -16 >=");
    -- case 23, sfixed -4 vs -4 one bit at index 2
    -- body :2068-2414 resize both to the common range then numeric_std compare (L/H -> 0/1 via TO_01, numeric_std-body :1791-1799, :1335-1342)
    -- left sfixed(2 downto 2)="1" = -4, right sfixed(3 downto 0)="1100" = -4
    bv := (c23_a = c23_b); chk(bv, true, "cmp 23 sfixed -4 vs -4 one bit at index 2 =");
    bv := (c23_a /= c23_b); chk(bv, false, "cmp 23 sfixed -4 vs -4 one bit at index 2 /=");
    bv := (c23_a < c23_b); chk(bv, false, "cmp 23 sfixed -4 vs -4 one bit at index 2 <");
    bv := (c23_a <= c23_b); chk(bv, true, "cmp 23 sfixed -4 vs -4 one bit at index 2 <=");
    bv := (c23_a > c23_b); chk(bv, false, "cmp 23 sfixed -4 vs -4 one bit at index 2 >");
    bv := (c23_a >= c23_b); chk(bv, true, "cmp 23 sfixed -4 vs -4 one bit at index 2 >=");
    -- case 24, sfixed -4 vs 0
    -- body :2068-2414 resize both to the common range then numeric_std compare (L/H -> 0/1 via TO_01, numeric_std-body :1791-1799, :1335-1342)
    -- left sfixed(2 downto 2)="1" = -4, right sfixed(0 downto 0)="0" = 0
    bv := (c24_a = c24_b); chk(bv, false, "cmp 24 sfixed -4 vs 0 =");
    bv := (c24_a /= c24_b); chk(bv, true, "cmp 24 sfixed -4 vs 0 /=");
    bv := (c24_a < c24_b); chk(bv, true, "cmp 24 sfixed -4 vs 0 <");
    bv := (c24_a <= c24_b); chk(bv, true, "cmp 24 sfixed -4 vs 0 <=");
    bv := (c24_a > c24_b); chk(bv, false, "cmp 24 sfixed -4 vs 0 >");
    bv := (c24_a >= c24_b); chk(bv, false, "cmp 24 sfixed -4 vs 0 >=");
    -- case 25, sfixed 1.75 vs 0.5
    -- body :2068-2414 resize both to the common range then numeric_std compare (L/H -> 0/1 via TO_01, numeric_std-body :1791-1799, :1335-1342)
    -- left sfixed(1 downto -2)="0111" = 7/4, right sfixed(0 downto -1)="01" = 1/2
    bv := (c25_a = c25_b); chk(bv, false, "cmp 25 sfixed 1.75 vs 0.5 =");
    bv := (c25_a /= c25_b); chk(bv, true, "cmp 25 sfixed 1.75 vs 0.5 /=");
    bv := (c25_a < c25_b); chk(bv, false, "cmp 25 sfixed 1.75 vs 0.5 <");
    bv := (c25_a <= c25_b); chk(bv, false, "cmp 25 sfixed 1.75 vs 0.5 <=");
    bv := (c25_a > c25_b); chk(bv, true, "cmp 25 sfixed 1.75 vs 0.5 >");
    bv := (c25_a >= c25_b); chk(bv, true, "cmp 25 sfixed 1.75 vs 0.5 >=");
    -- case 26, sfixed L H map -3 equal
    -- body :2068-2414 resize both to the common range then numeric_std compare (L/H -> 0/1 via TO_01, numeric_std-body :1791-1799, :1335-1342)
    -- left sfixed(3 downto 0)="1HLH" = -3, right sfixed(3 downto 0)="1101" = -3
    bv := (c26_a = c26_b); chk(bv, true, "cmp 26 sfixed L H map -3 equal =");
    bv := (c26_a /= c26_b); chk(bv, false, "cmp 26 sfixed L H map -3 equal /=");
    bv := (c26_a < c26_b); chk(bv, false, "cmp 26 sfixed L H map -3 equal <");
    bv := (c26_a <= c26_b); chk(bv, true, "cmp 26 sfixed L H map -3 equal <=");
    bv := (c26_a > c26_b); chk(bv, false, "cmp 26 sfixed L H map -3 equal >");
    bv := (c26_a >= c26_b); chk(bv, true, "cmp 26 sfixed L H map -3 equal >=");
    -- case 27, sfixed L H map -3 vs -2
    -- body :2068-2414 resize both to the common range then numeric_std compare (L/H -> 0/1 via TO_01, numeric_std-body :1791-1799, :1335-1342)
    -- left sfixed(3 downto 0)="1HLH" = -3, right sfixed(3 downto 0)="1110" = -2
    bv := (c27_a = c27_b); chk(bv, false, "cmp 27 sfixed L H map -3 vs -2 =");
    bv := (c27_a /= c27_b); chk(bv, true, "cmp 27 sfixed L H map -3 vs -2 /=");
    bv := (c27_a < c27_b); chk(bv, true, "cmp 27 sfixed L H map -3 vs -2 <");
    bv := (c27_a <= c27_b); chk(bv, true, "cmp 27 sfixed L H map -3 vs -2 <=");
    bv := (c27_a > c27_b); chk(bv, false, "cmp 27 sfixed L H map -3 vs -2 >");
    bv := (c27_a >= c27_b); chk(bv, false, "cmp 27 sfixed L H map -3 vs -2 >=");
    -- case 28, sfixed X left
    -- metavalue operand: body :2080-2086 (= < <= > >=) returns FALSE; "/=" body :2140-2146 returns TRUE
    bv := (c28_a = c28_b); chk(bv, false, "cmp 28 sfixed X left =");
    bv := (c28_a /= c28_b); chk(bv, true, "cmp 28 sfixed X left /=");
    bv := (c28_a < c28_b); chk(bv, false, "cmp 28 sfixed X left <");
    bv := (c28_a <= c28_b); chk(bv, false, "cmp 28 sfixed X left <=");
    bv := (c28_a > c28_b); chk(bv, false, "cmp 28 sfixed X left >");
    bv := (c28_a >= c28_b); chk(bv, false, "cmp 28 sfixed X left >=");
    -- case 29, sfixed Z right
    -- metavalue operand: body :2080-2086 (= < <= > >=) returns FALSE; "/=" body :2140-2146 returns TRUE
    bv := (c29_a = c29_b); chk(bv, false, "cmp 29 sfixed Z right =");
    bv := (c29_a /= c29_b); chk(bv, true, "cmp 29 sfixed Z right /=");
    bv := (c29_a < c29_b); chk(bv, false, "cmp 29 sfixed Z right <");
    bv := (c29_a <= c29_b); chk(bv, false, "cmp 29 sfixed Z right <=");
    bv := (c29_a > c29_b); chk(bv, false, "cmp 29 sfixed Z right >");
    bv := (c29_a >= c29_b); chk(bv, false, "cmp 29 sfixed Z right >=");
    -- case 30, sfixed U left
    -- metavalue operand: body :2080-2086 (= < <= > >=) returns FALSE; "/=" body :2140-2146 returns TRUE
    bv := (c30_a = c30_b); chk(bv, false, "cmp 30 sfixed U left =");
    bv := (c30_a /= c30_b); chk(bv, true, "cmp 30 sfixed U left /=");
    bv := (c30_a < c30_b); chk(bv, false, "cmp 30 sfixed U left <");
    bv := (c30_a <= c30_b); chk(bv, false, "cmp 30 sfixed U left <=");
    bv := (c30_a > c30_b); chk(bv, false, "cmp 30 sfixed U left >");
    bv := (c30_a >= c30_b); chk(bv, false, "cmp 30 sfixed U left >=");
    -- case 31, sfixed W right sign
    -- metavalue operand: body :2080-2086 (= < <= > >=) returns FALSE; "/=" body :2140-2146 returns TRUE
    bv := (c31_a = c31_b); chk(bv, false, "cmp 31 sfixed W right sign =");
    bv := (c31_a /= c31_b); chk(bv, true, "cmp 31 sfixed W right sign /=");
    bv := (c31_a < c31_b); chk(bv, false, "cmp 31 sfixed W right sign <");
    bv := (c31_a <= c31_b); chk(bv, false, "cmp 31 sfixed W right sign <=");
    bv := (c31_a > c31_b); chk(bv, false, "cmp 31 sfixed W right sign >");
    bv := (c31_a >= c31_b); chk(bv, false, "cmp 31 sfixed W right sign >=");
    -- case 32, sfixed dash right
    -- metavalue operand: body :2080-2086 (= < <= > >=) returns FALSE; "/=" body :2140-2146 returns TRUE
    bv := (c32_a = c32_b); chk(bv, false, "cmp 32 sfixed dash right =");
    bv := (c32_a /= c32_b); chk(bv, true, "cmp 32 sfixed dash right /=");
    bv := (c32_a < c32_b); chk(bv, false, "cmp 32 sfixed dash right <");
    bv := (c32_a <= c32_b); chk(bv, false, "cmp 32 sfixed dash right <=");
    bv := (c32_a > c32_b); chk(bv, false, "cmp 32 sfixed dash right >");
    bv := (c32_a >= c32_b); chk(bv, false, "cmp 32 sfixed dash right >=");
    if ok then
      report "PASS";
    end if;
    wait;
  end process;
end architecture;
