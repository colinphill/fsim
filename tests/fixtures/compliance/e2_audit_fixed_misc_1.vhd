-- fsim: top=e2_audit_fixed_misc_1(audit) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- Package: IEEE.fixed_generic_pkg (via ieee.fixed_pkg), IEEE Std 1076-2019 G.4; audited against the vendored package body
-- (third_party/ieee-derived/2008/ieee/fixed_generic_pkg-body.vhdl). Family: relational operators = /= < <= > >= on
-- ufixed/sfixed (body :2068-2414) and the NATURAL/INTEGER/REAL overloads (body :4102-4900). Expected values are derived
-- ufixed operands only. from the body text cited at each check, never from fsim output.
library ieee;
use ieee.std_logic_1164.all;
use ieee.fixed_pkg.all;

entity e2_audit_fixed_misc_1 is
end entity;

architecture audit of e2_audit_fixed_misc_1 is
begin
  process
    variable ok : boolean := true;
    variable bv : boolean;
    constant c1_a : ufixed(3 downto -2) := "011010";
    constant c1_b : ufixed(1 downto -1) := "110";
    constant c2_a : ufixed(3 downto -2) := "000110";
    constant c2_b : ufixed(0 downto -1) := "11";
    constant c3_a : ufixed(7 downto 4) := "0011";
    constant c3_b : ufixed(3 downto 0) := "1111";
    constant c4_a : ufixed(3 downto 0) := "1000";
    constant c4_b : ufixed(3 downto 0) := "0111";
    constant c5_a : ufixed(-1 downto -3) := "101";
    constant c5_b : ufixed(-2 downto -4) := "101";
    constant c6_a : ufixed(5 downto 3) := "100";
    constant c6_b : ufixed(1 downto -1) := "111";
    constant c7_a : ufixed(2 downto -2) := "00100";
    constant c7_b : ufixed(0 downto 0) := "1";
    constant c8_a : ufixed(3 downto 0) := "1111";
    constant c8_b : ufixed(4 downto 0) := "01111";
    constant c9_a : ufixed(3 downto 0) := "0000";
    constant c9_b : ufixed(0 downto -3) := "0000";
    constant c10_a : ufixed(3 downto 0) := "00HL";
    constant c10_b : ufixed(3 downto 0) := "0011";
    constant c11_a : ufixed(3 downto 0) := "00HL";
    constant c11_b : ufixed(1 downto 0) := "10";
    constant c12_a : ufixed(3 downto 0) := "01X1";
    constant c12_b : ufixed(3 downto 0) := "0101";
    constant c13_a : ufixed(3 downto 0) := "0101";
    constant c13_b : ufixed(3 downto 0) := "0U01";
    constant c14_a : ufixed(3 downto 0) := "0Z01";
    constant c14_b : ufixed(3 downto 0) := "0001";
    constant c15_a : ufixed(3 downto 0) := "0001";
    constant c15_b : ufixed(3 downto 0) := "W001";
    constant c16_a : ufixed(3 downto 0) := "-001";
    constant c16_b : ufixed(3 downto 0) := "0001";
    constant c17_a : ufixed(3 downto 0) := "0X01";
    constant c17_b : ufixed(3 downto 0) := "0X01";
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
    -- case 1, ufixed 6.5 vs 3.0 mixed ranges
    -- body :2068-2414 resize both to the common range then numeric_std compare (L/H -> 0/1 via TO_01, numeric_std-body :1791-1799, :1335-1342)
    -- left ufixed(3 downto -2)="011010" = 13/2, right ufixed(1 downto -1)="110" = 3
    bv := (c1_a = c1_b); chk(bv, false, "cmp 1 ufixed 6.5 vs 3.0 mixed ranges =");
    bv := (c1_a /= c1_b); chk(bv, true, "cmp 1 ufixed 6.5 vs 3.0 mixed ranges /=");
    bv := (c1_a < c1_b); chk(bv, false, "cmp 1 ufixed 6.5 vs 3.0 mixed ranges <");
    bv := (c1_a <= c1_b); chk(bv, false, "cmp 1 ufixed 6.5 vs 3.0 mixed ranges <=");
    bv := (c1_a > c1_b); chk(bv, true, "cmp 1 ufixed 6.5 vs 3.0 mixed ranges >");
    bv := (c1_a >= c1_b); chk(bv, true, "cmp 1 ufixed 6.5 vs 3.0 mixed ranges >=");
    -- case 2, ufixed 1.5 vs 1.5 different ranges
    -- body :2068-2414 resize both to the common range then numeric_std compare (L/H -> 0/1 via TO_01, numeric_std-body :1791-1799, :1335-1342)
    -- left ufixed(3 downto -2)="000110" = 3/2, right ufixed(0 downto -1)="11" = 3/2
    bv := (c2_a = c2_b); chk(bv, true, "cmp 2 ufixed 1.5 vs 1.5 different ranges =");
    bv := (c2_a /= c2_b); chk(bv, false, "cmp 2 ufixed 1.5 vs 1.5 different ranges /=");
    bv := (c2_a < c2_b); chk(bv, false, "cmp 2 ufixed 1.5 vs 1.5 different ranges <");
    bv := (c2_a <= c2_b); chk(bv, true, "cmp 2 ufixed 1.5 vs 1.5 different ranges <=");
    bv := (c2_a > c2_b); chk(bv, false, "cmp 2 ufixed 1.5 vs 1.5 different ranges >");
    bv := (c2_a >= c2_b); chk(bv, true, "cmp 2 ufixed 1.5 vs 1.5 different ranges >=");
    -- case 3, ufixed 48 vs 15 positive low index
    -- body :2068-2414 resize both to the common range then numeric_std compare (L/H -> 0/1 via TO_01, numeric_std-body :1791-1799, :1335-1342)
    -- left ufixed(7 downto 4)="0011" = 48, right ufixed(3 downto 0)="1111" = 15
    bv := (c3_a = c3_b); chk(bv, false, "cmp 3 ufixed 48 vs 15 positive low index =");
    bv := (c3_a /= c3_b); chk(bv, true, "cmp 3 ufixed 48 vs 15 positive low index /=");
    bv := (c3_a < c3_b); chk(bv, false, "cmp 3 ufixed 48 vs 15 positive low index <");
    bv := (c3_a <= c3_b); chk(bv, false, "cmp 3 ufixed 48 vs 15 positive low index <=");
    bv := (c3_a > c3_b); chk(bv, true, "cmp 3 ufixed 48 vs 15 positive low index >");
    bv := (c3_a >= c3_b); chk(bv, true, "cmp 3 ufixed 48 vs 15 positive low index >=");
    -- case 4, ufixed 8 vs 7 high bit set is unsigned
    -- body :2068-2414 resize both to the common range then numeric_std compare (L/H -> 0/1 via TO_01, numeric_std-body :1791-1799, :1335-1342)
    -- left ufixed(3 downto 0)="1000" = 8, right ufixed(3 downto 0)="0111" = 7
    bv := (c4_a = c4_b); chk(bv, false, "cmp 4 ufixed 8 vs 7 high bit set is unsigned =");
    bv := (c4_a /= c4_b); chk(bv, true, "cmp 4 ufixed 8 vs 7 high bit set is unsigned /=");
    bv := (c4_a < c4_b); chk(bv, false, "cmp 4 ufixed 8 vs 7 high bit set is unsigned <");
    bv := (c4_a <= c4_b); chk(bv, false, "cmp 4 ufixed 8 vs 7 high bit set is unsigned <=");
    bv := (c4_a > c4_b); chk(bv, true, "cmp 4 ufixed 8 vs 7 high bit set is unsigned >");
    bv := (c4_a >= c4_b); chk(bv, true, "cmp 4 ufixed 8 vs 7 high bit set is unsigned >=");
    -- case 5, ufixed fractions only 0.625 vs 0.3125
    -- body :2068-2414 resize both to the common range then numeric_std compare (L/H -> 0/1 via TO_01, numeric_std-body :1791-1799, :1335-1342)
    -- left ufixed(-1 downto -3)="101" = 5/8, right ufixed(-2 downto -4)="101" = 5/16
    bv := (c5_a = c5_b); chk(bv, false, "cmp 5 ufixed fractions only 0.625 vs 0.3125 =");
    bv := (c5_a /= c5_b); chk(bv, true, "cmp 5 ufixed fractions only 0.625 vs 0.3125 /=");
    bv := (c5_a < c5_b); chk(bv, false, "cmp 5 ufixed fractions only 0.625 vs 0.3125 <");
    bv := (c5_a <= c5_b); chk(bv, false, "cmp 5 ufixed fractions only 0.625 vs 0.3125 <=");
    bv := (c5_a > c5_b); chk(bv, true, "cmp 5 ufixed fractions only 0.625 vs 0.3125 >");
    bv := (c5_a >= c5_b); chk(bv, true, "cmp 5 ufixed fractions only 0.625 vs 0.3125 >=");
    -- case 6, ufixed 32 vs 3.5 disjoint ranges
    -- body :2068-2414 resize both to the common range then numeric_std compare (L/H -> 0/1 via TO_01, numeric_std-body :1791-1799, :1335-1342)
    -- left ufixed(5 downto 3)="100" = 32, right ufixed(1 downto -1)="111" = 7/2
    bv := (c6_a = c6_b); chk(bv, false, "cmp 6 ufixed 32 vs 3.5 disjoint ranges =");
    bv := (c6_a /= c6_b); chk(bv, true, "cmp 6 ufixed 32 vs 3.5 disjoint ranges /=");
    bv := (c6_a < c6_b); chk(bv, false, "cmp 6 ufixed 32 vs 3.5 disjoint ranges <");
    bv := (c6_a <= c6_b); chk(bv, false, "cmp 6 ufixed 32 vs 3.5 disjoint ranges <=");
    bv := (c6_a > c6_b); chk(bv, true, "cmp 6 ufixed 32 vs 3.5 disjoint ranges >");
    bv := (c6_a >= c6_b); chk(bv, true, "cmp 6 ufixed 32 vs 3.5 disjoint ranges >=");
    -- case 7, ufixed 1.0 vs 1 one-bit
    -- body :2068-2414 resize both to the common range then numeric_std compare (L/H -> 0/1 via TO_01, numeric_std-body :1791-1799, :1335-1342)
    -- left ufixed(2 downto -2)="00100" = 1, right ufixed(0 downto 0)="1" = 1
    bv := (c7_a = c7_b); chk(bv, true, "cmp 7 ufixed 1.0 vs 1 one-bit =");
    bv := (c7_a /= c7_b); chk(bv, false, "cmp 7 ufixed 1.0 vs 1 one-bit /=");
    bv := (c7_a < c7_b); chk(bv, false, "cmp 7 ufixed 1.0 vs 1 one-bit <");
    bv := (c7_a <= c7_b); chk(bv, true, "cmp 7 ufixed 1.0 vs 1 one-bit <=");
    bv := (c7_a > c7_b); chk(bv, false, "cmp 7 ufixed 1.0 vs 1 one-bit >");
    bv := (c7_a >= c7_b); chk(bv, true, "cmp 7 ufixed 1.0 vs 1 one-bit >=");
    -- case 8, ufixed all ones equal
    -- body :2068-2414 resize both to the common range then numeric_std compare (L/H -> 0/1 via TO_01, numeric_std-body :1791-1799, :1335-1342)
    -- left ufixed(3 downto 0)="1111" = 15, right ufixed(4 downto 0)="01111" = 15
    bv := (c8_a = c8_b); chk(bv, true, "cmp 8 ufixed all ones equal =");
    bv := (c8_a /= c8_b); chk(bv, false, "cmp 8 ufixed all ones equal /=");
    bv := (c8_a < c8_b); chk(bv, false, "cmp 8 ufixed all ones equal <");
    bv := (c8_a <= c8_b); chk(bv, true, "cmp 8 ufixed all ones equal <=");
    bv := (c8_a > c8_b); chk(bv, false, "cmp 8 ufixed all ones equal >");
    bv := (c8_a >= c8_b); chk(bv, true, "cmp 8 ufixed all ones equal >=");
    -- case 9, ufixed zero vs zero
    -- body :2068-2414 resize both to the common range then numeric_std compare (L/H -> 0/1 via TO_01, numeric_std-body :1791-1799, :1335-1342)
    -- left ufixed(3 downto 0)="0000" = 0, right ufixed(0 downto -3)="0000" = 0
    bv := (c9_a = c9_b); chk(bv, true, "cmp 9 ufixed zero vs zero =");
    bv := (c9_a /= c9_b); chk(bv, false, "cmp 9 ufixed zero vs zero /=");
    bv := (c9_a < c9_b); chk(bv, false, "cmp 9 ufixed zero vs zero <");
    bv := (c9_a <= c9_b); chk(bv, true, "cmp 9 ufixed zero vs zero <=");
    bv := (c9_a > c9_b); chk(bv, false, "cmp 9 ufixed zero vs zero >");
    bv := (c9_a >= c9_b); chk(bv, true, "cmp 9 ufixed zero vs zero >=");
    -- case 10, ufixed L H map to 0 1
    -- body :2068-2414 resize both to the common range then numeric_std compare (L/H -> 0/1 via TO_01, numeric_std-body :1791-1799, :1335-1342)
    -- left ufixed(3 downto 0)="00HL" = 2, right ufixed(3 downto 0)="0011" = 3
    bv := (c10_a = c10_b); chk(bv, false, "cmp 10 ufixed L H map to 0 1 =");
    bv := (c10_a /= c10_b); chk(bv, true, "cmp 10 ufixed L H map to 0 1 /=");
    bv := (c10_a < c10_b); chk(bv, true, "cmp 10 ufixed L H map to 0 1 <");
    bv := (c10_a <= c10_b); chk(bv, true, "cmp 10 ufixed L H map to 0 1 <=");
    bv := (c10_a > c10_b); chk(bv, false, "cmp 10 ufixed L H map to 0 1 >");
    bv := (c10_a >= c10_b); chk(bv, false, "cmp 10 ufixed L H map to 0 1 >=");
    -- case 11, ufixed L H equal 2
    -- body :2068-2414 resize both to the common range then numeric_std compare (L/H -> 0/1 via TO_01, numeric_std-body :1791-1799, :1335-1342)
    -- left ufixed(3 downto 0)="00HL" = 2, right ufixed(1 downto 0)="10" = 2
    bv := (c11_a = c11_b); chk(bv, true, "cmp 11 ufixed L H equal 2 =");
    bv := (c11_a /= c11_b); chk(bv, false, "cmp 11 ufixed L H equal 2 /=");
    bv := (c11_a < c11_b); chk(bv, false, "cmp 11 ufixed L H equal 2 <");
    bv := (c11_a <= c11_b); chk(bv, true, "cmp 11 ufixed L H equal 2 <=");
    bv := (c11_a > c11_b); chk(bv, false, "cmp 11 ufixed L H equal 2 >");
    bv := (c11_a >= c11_b); chk(bv, true, "cmp 11 ufixed L H equal 2 >=");
    -- case 12, ufixed X left
    -- metavalue operand: body :2080-2086 (= < <= > >=) returns FALSE; "/=" body :2140-2146 returns TRUE
    bv := (c12_a = c12_b); chk(bv, false, "cmp 12 ufixed X left =");
    bv := (c12_a /= c12_b); chk(bv, true, "cmp 12 ufixed X left /=");
    bv := (c12_a < c12_b); chk(bv, false, "cmp 12 ufixed X left <");
    bv := (c12_a <= c12_b); chk(bv, false, "cmp 12 ufixed X left <=");
    bv := (c12_a > c12_b); chk(bv, false, "cmp 12 ufixed X left >");
    bv := (c12_a >= c12_b); chk(bv, false, "cmp 12 ufixed X left >=");
    -- case 13, ufixed U right
    -- metavalue operand: body :2080-2086 (= < <= > >=) returns FALSE; "/=" body :2140-2146 returns TRUE
    bv := (c13_a = c13_b); chk(bv, false, "cmp 13 ufixed U right =");
    bv := (c13_a /= c13_b); chk(bv, true, "cmp 13 ufixed U right /=");
    bv := (c13_a < c13_b); chk(bv, false, "cmp 13 ufixed U right <");
    bv := (c13_a <= c13_b); chk(bv, false, "cmp 13 ufixed U right <=");
    bv := (c13_a > c13_b); chk(bv, false, "cmp 13 ufixed U right >");
    bv := (c13_a >= c13_b); chk(bv, false, "cmp 13 ufixed U right >=");
    -- case 14, ufixed Z left
    -- metavalue operand: body :2080-2086 (= < <= > >=) returns FALSE; "/=" body :2140-2146 returns TRUE
    bv := (c14_a = c14_b); chk(bv, false, "cmp 14 ufixed Z left =");
    bv := (c14_a /= c14_b); chk(bv, true, "cmp 14 ufixed Z left /=");
    bv := (c14_a < c14_b); chk(bv, false, "cmp 14 ufixed Z left <");
    bv := (c14_a <= c14_b); chk(bv, false, "cmp 14 ufixed Z left <=");
    bv := (c14_a > c14_b); chk(bv, false, "cmp 14 ufixed Z left >");
    bv := (c14_a >= c14_b); chk(bv, false, "cmp 14 ufixed Z left >=");
    -- case 15, ufixed W right
    -- metavalue operand: body :2080-2086 (= < <= > >=) returns FALSE; "/=" body :2140-2146 returns TRUE
    bv := (c15_a = c15_b); chk(bv, false, "cmp 15 ufixed W right =");
    bv := (c15_a /= c15_b); chk(bv, true, "cmp 15 ufixed W right /=");
    bv := (c15_a < c15_b); chk(bv, false, "cmp 15 ufixed W right <");
    bv := (c15_a <= c15_b); chk(bv, false, "cmp 15 ufixed W right <=");
    bv := (c15_a > c15_b); chk(bv, false, "cmp 15 ufixed W right >");
    bv := (c15_a >= c15_b); chk(bv, false, "cmp 15 ufixed W right >=");
    -- case 16, ufixed dash left
    -- metavalue operand: body :2080-2086 (= < <= > >=) returns FALSE; "/=" body :2140-2146 returns TRUE
    bv := (c16_a = c16_b); chk(bv, false, "cmp 16 ufixed dash left =");
    bv := (c16_a /= c16_b); chk(bv, true, "cmp 16 ufixed dash left /=");
    bv := (c16_a < c16_b); chk(bv, false, "cmp 16 ufixed dash left <");
    bv := (c16_a <= c16_b); chk(bv, false, "cmp 16 ufixed dash left <=");
    bv := (c16_a > c16_b); chk(bv, false, "cmp 16 ufixed dash left >");
    bv := (c16_a >= c16_b); chk(bv, false, "cmp 16 ufixed dash left >=");
    -- case 17, ufixed X in both identical
    -- metavalue operand: body :2080-2086 (= < <= > >=) returns FALSE; "/=" body :2140-2146 returns TRUE
    bv := (c17_a = c17_b); chk(bv, false, "cmp 17 ufixed X in both identical =");
    bv := (c17_a /= c17_b); chk(bv, true, "cmp 17 ufixed X in both identical /=");
    bv := (c17_a < c17_b); chk(bv, false, "cmp 17 ufixed X in both identical <");
    bv := (c17_a <= c17_b); chk(bv, false, "cmp 17 ufixed X in both identical <=");
    bv := (c17_a > c17_b); chk(bv, false, "cmp 17 ufixed X in both identical >");
    bv := (c17_a >= c17_b); chk(bv, false, "cmp 17 ufixed X in both identical >=");
    if ok then
      report "PASS";
    end if;
    wait;
  end process;
end architecture;
