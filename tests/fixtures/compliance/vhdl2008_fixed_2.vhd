-- fsim: top=e2_audit_fixed_arith_4d(test) top=e2_audit_fixed_arith_4e(test) top=e2_audit_fixed_misc_1(audit) top=e2_audit_fixed_misc_10(audit) top=e2_audit_fixed_misc_11(audit) top=e2_audit_fixed_misc_12(audit) top=e2_audit_fixed_misc_13(audit) top=e2_audit_fixed_misc_15(audit) top=e2_audit_fixed_misc_17(audit) top=e2_audit_fixed_misc_18(audit) top=e2_audit_fixed_misc_19(audit) top=e2_audit_fixed_misc_2(audit) top=e2_audit_fixed_misc_20(audit) top=e2_audit_fixed_misc_21(audit) top=e2_audit_fixed_misc_23(audit) top=e2_audit_fixed_misc_24(audit) top=e2_audit_fixed_misc_25(t) top=e2_audit_fixed_misc_26(t) top=e2_audit_fixed_misc_27(t) top=e2_audit_fixed_misc_3(audit) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- Topic file: 20 self-checking designs, each run as its own top (run_compliance.cmake).

-- ==== e2_audit_fixed_arith_4d ====
-- BD2 E2 D-a2 audit of IEEE.FIXED_GENERIC_PKG (remainder() and modulo() function forms).
-- Expected values are derived from the package body
-- third_party/ieee-derived/2008/ieee/fixed_generic_pkg-body.vhdl (IEEE 1076-2019 G.4);
-- each check's comment cites the body lines of the algorithm and the derivation.
-- The body is the formal definition: a native value that differs from it is a bug.
library ieee;
use ieee.std_logic_1164.all;
use ieee.numeric_std.all;
use ieee.fixed_float_types.all;
use ieee.fixed_pkg.all;
entity e2_audit_fixed_arith_4d is
end entity;

architecture test of e2_audit_fixed_arith_4d is
    function hiu (x : ufixed) return integer is begin return x'high; end function;
    function lou (x : ufixed) return integer is begin return x'low; end function;
    function his (x : sfixed) return integer is begin return x'high; end function;
    function los (x : sfixed) return integer is begin return x'low; end function;
begin
    process
        variable ok : boolean := true;
        procedure check (cond : boolean; msg : string) is
        begin
            assert cond report msg severity error;
            if not cond then ok := false; end if;
        end procedure;
        variable ua : ufixed(3 downto -2);
        variable ub : ufixed(2 downto -3);
        variable sa : sfixed(3 downto -2);
        variable sb : sfixed(2 downto -3);
        variable sb2 : sfixed(2 downto -3);
        variable r95 : ufixed(2 downto -3);
        variable r96 : ufixed(2 downto -3);
        variable r97 : sfixed(2 downto -3);
        variable r98 : sfixed(2 downto -3);
        variable r99 : sfixed(2 downto -3);
    begin
        ua := "010110";  -- 5.5
        ub := "001010";  -- 1.25
        sa := "101010";  -- -5.5
        sb := "001010";  -- 1.25
        sb2 := "110110";  -- -1.25
        -- remainder(ua, ub): body :732-788 ufixed remainder -> 000100 = 0.5, range (2 downto -3)
        r95 := remainder(ua, ub);
        check(std_logic_vector(r95) = "000100" and hiu(remainder(ua, ub)) = 2 and lou(remainder(ua, ub)) = -3, "remainder(ua, ub) got " & to_string(r95));
        -- modulo(ua, ub): body :841-852 ufixed modulo -> 000100 = 0.5, range (2 downto -3)
        r96 := modulo(ua, ub);
        check(std_logic_vector(r96) = "000100" and hiu(modulo(ua, ub)) = 2 and lou(modulo(ua, ub)) = -3, "modulo(ua, ub) got " & to_string(r96));
        -- remainder(sa, sb): body :789-820 sfixed remainder -11/2 rem 5/4 -> 111100 = -0.5, range (2 downto -3)
        r97 := remainder(sa, sb);
        check(std_logic_vector(r97) = "111100" and his(remainder(sa, sb)) = 2 and los(remainder(sa, sb)) = -3, "remainder(sa, sb) got " & to_string(r97));
        -- modulo(sa, sb): body :855-912 sfixed modulo -11/2 mod 5/4 -> 000110 = 0.75, range (2 downto -3)
        r98 := modulo(sa, sb);
        check(std_logic_vector(r98) = "000110" and his(modulo(sa, sb)) = 2 and los(modulo(sa, sb)) = -3, "modulo(sa, sb) got " & to_string(r98));
        -- modulo(sa, sb2): body :855-912 sfixed modulo -11/2 mod -5/4 -> 111100 = -0.5, range (2 downto -3)
        r99 := modulo(sa, sb2);
        check(std_logic_vector(r99) = "111100" and his(modulo(sa, sb2)) = 2 and los(modulo(sa, sb2)) = -3, "modulo(sa, sb2) got " & to_string(r99));
        if ok then report "PASS"; end if;
        wait;
    end process;
end architecture;


-- ==== e2_audit_fixed_arith_4e ====
-- BD2 E2 D-a2 audit of IEEE.FIXED_GENERIC_PKG (scalb (ufixed/sfixed, INTEGER N): the range moves, the bits stay).
-- Expected values are derived from the package body
-- third_party/ieee-derived/2008/ieee/fixed_generic_pkg-body.vhdl (IEEE 1076-2019 G.4);
-- each check's comment cites the body lines of the algorithm and the derivation.
-- The body is the formal definition: a native value that differs from it is a bug.
library ieee;
use ieee.std_logic_1164.all;
use ieee.numeric_std.all;
use ieee.fixed_float_types.all;
use ieee.fixed_pkg.all;
entity e2_audit_fixed_arith_4e is
end entity;

architecture test of e2_audit_fixed_arith_4e is
    function hiu (x : ufixed) return integer is begin return x'high; end function;
    function lou (x : ufixed) return integer is begin return x'low; end function;
    function his (x : sfixed) return integer is begin return x'high; end function;
    function los (x : sfixed) return integer is begin return x'low; end function;
begin
    process
        variable ok : boolean := true;
        procedure check (cond : boolean; msg : string) is
        begin
            assert cond report msg severity error;
            if not cond then ok := false; end if;
        end procedure;
        variable ua : ufixed(3 downto -2);
        variable sa : sfixed(3 downto -2);
        variable r100 : ufixed(5 downto 0);
        variable r101 : sfixed(5 downto 0);
        variable r102 : ufixed(0 downto -5);
        variable r103 : sfixed(0 downto -5);
        variable r104 : ufixed(3 downto -2);
        variable r105 : sfixed(3 downto -2);
    begin
        ua := "010110";  -- 5.5
        sa := "101010";  -- -5.5
        -- scalb(ua, 2): body :978-1016 result (3+2 downto -2+2) := y (same bits); value x 2**2 -> 010110 = 22.0, range (5 downto 0)
        r100 := scalb(ua, 2);
        check(std_logic_vector(r100) = "010110" and hiu(scalb(ua, 2)) = 5 and lou(scalb(ua, 2)) = 0, "scalb(ua, 2) got " & to_string(r100));
        -- scalb(sa, 2): body :978-1016 result (3+2 downto -2+2) := y (same bits); value x 2**2 -> 101010 = -22.0, range (5 downto 0)
        r101 := scalb(sa, 2);
        check(std_logic_vector(r101) = "101010" and his(scalb(sa, 2)) = 5 and los(scalb(sa, 2)) = 0, "scalb(sa, 2) got " & to_string(r101));
        -- scalb(ua, -3): body :978-1016 result (3+-3 downto -2+-3) := y (same bits); value x 2**-3 -> 010110 = 0.6875, range (0 downto -5)
        r102 := scalb(ua, -3);
        check(std_logic_vector(r102) = "010110" and hiu(scalb(ua, -3)) = 0 and lou(scalb(ua, -3)) = -5, "scalb(ua, -3) got " & to_string(r102));
        -- scalb(sa, -3): body :978-1016 result (3+-3 downto -2+-3) := y (same bits); value x 2**-3 -> 101010 = -0.6875, range (0 downto -5)
        r103 := scalb(sa, -3);
        check(std_logic_vector(r103) = "101010" and his(scalb(sa, -3)) = 0 and los(scalb(sa, -3)) = -5, "scalb(sa, -3) got " & to_string(r103));
        -- scalb(ua, 0): body :978-1016 result (3+0 downto -2+0) := y (same bits); value x 2**0 -> 010110 = 5.5, range (3 downto -2)
        r104 := scalb(ua, 0);
        check(std_logic_vector(r104) = "010110" and hiu(scalb(ua, 0)) = 3 and lou(scalb(ua, 0)) = -2, "scalb(ua, 0) got " & to_string(r104));
        -- scalb(sa, 0): body :978-1016 result (3+0 downto -2+0) := y (same bits); value x 2**0 -> 101010 = -5.5, range (3 downto -2)
        r105 := scalb(sa, 0);
        check(std_logic_vector(r105) = "101010" and his(scalb(sa, 0)) = 3 and los(scalb(sa, 0)) = -2, "scalb(sa, 0) got " & to_string(r105));
        if ok then report "PASS"; end if;
        wait;
    end process;
end architecture;


-- ==== e2_audit_fixed_misc_1 ====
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


-- ==== e2_audit_fixed_misc_10 ====
-- Package: IEEE.fixed_generic_pkg (via ieee.fixed_pkg), IEEE Std 1076-2019 G.4; audited against the vendored package body
-- (third_party/ieee-derived/2008/ieee/fixed_generic_pkg-body.vhdl). Family: logical operators and or nand nor xor xnor not
-- (vector, mixed std_ulogic and unary reduction forms, body :1267-1786) for ufixed and sfixed. Expected values are derived
-- sfixed vector forms. from the body text and std_logic_1164-body tables cited at each check, never from fsim output.
library ieee;
use ieee.std_logic_1164.all;
use ieee.fixed_pkg.all;

entity e2_audit_fixed_misc_10 is
end entity;

architecture audit of e2_audit_fixed_misc_10 is
begin
  process
    variable ok : boolean := true;
    variable bv : boolean;
    constant c77_a : sfixed(3 downto -2) := "011010";
    constant c77_b : sfixed(3 downto -2) := "110011";
    variable c77_r : sfixed(3 downto -2);
    variable c77_v : std_ulogic_vector(5 downto 0);
    constant c78_a : sfixed(3 downto -2) := "1UX0Z1";
    constant c78_b : sfixed(3 downto -2) := "0101HL";
    variable c78_r : sfixed(3 downto -2);
    variable c78_v : std_ulogic_vector(5 downto 0);
    constant c79_a : sfixed(3 downto -2) := "-10WLH";
    constant c79_b : sfixed(3 downto -2) := "H1-0XZ";
    variable c79_r : sfixed(3 downto -2);
    variable c79_v : std_ulogic_vector(5 downto 0);
    constant c80_a : sfixed(3 downto -2) := "ZZZZZZ";
    constant c80_b : sfixed(3 downto -2) := "UUUUUU";
    variable c80_r : sfixed(3 downto -2);
    variable c80_v : std_ulogic_vector(5 downto 0);
    constant c81_a : sfixed(3 downto -2) := "011010";
    constant c81_b : sfixed(3 downto -2) := "110011";
    variable c81_r : sfixed(3 downto -2);
    variable c81_v : std_ulogic_vector(5 downto 0);
    constant c82_a : sfixed(3 downto -2) := "1UX0Z1";
    constant c82_b : sfixed(3 downto -2) := "0101HL";
    variable c82_r : sfixed(3 downto -2);
    variable c82_v : std_ulogic_vector(5 downto 0);
    constant c83_a : sfixed(3 downto -2) := "-10WLH";
    constant c83_b : sfixed(3 downto -2) := "H1-0XZ";
    variable c83_r : sfixed(3 downto -2);
    variable c83_v : std_ulogic_vector(5 downto 0);
    constant c84_a : sfixed(3 downto -2) := "ZZZZZZ";
    constant c84_b : sfixed(3 downto -2) := "UUUUUU";
    variable c84_r : sfixed(3 downto -2);
    variable c84_v : std_ulogic_vector(5 downto 0);
    constant c85_a : sfixed(3 downto -2) := "011010";
    constant c85_b : sfixed(3 downto -2) := "110011";
    variable c85_r : sfixed(3 downto -2);
    variable c85_v : std_ulogic_vector(5 downto 0);
    constant c86_a : sfixed(3 downto -2) := "1UX0Z1";
    constant c86_b : sfixed(3 downto -2) := "0101HL";
    variable c86_r : sfixed(3 downto -2);
    variable c86_v : std_ulogic_vector(5 downto 0);
    constant c87_a : sfixed(3 downto -2) := "-10WLH";
    constant c87_b : sfixed(3 downto -2) := "H1-0XZ";
    variable c87_r : sfixed(3 downto -2);
    variable c87_v : std_ulogic_vector(5 downto 0);
    constant c88_a : sfixed(3 downto -2) := "ZZZZZZ";
    constant c88_b : sfixed(3 downto -2) := "UUUUUU";
    variable c88_r : sfixed(3 downto -2);
    variable c88_v : std_ulogic_vector(5 downto 0);
    constant c89_a : sfixed(3 downto -2) := "011010";
    constant c89_b : sfixed(3 downto -2) := "110011";
    variable c89_r : sfixed(3 downto -2);
    variable c89_v : std_ulogic_vector(5 downto 0);
    constant c90_a : sfixed(3 downto -2) := "1UX0Z1";
    constant c90_b : sfixed(3 downto -2) := "0101HL";
    variable c90_r : sfixed(3 downto -2);
    variable c90_v : std_ulogic_vector(5 downto 0);
    constant c91_a : sfixed(3 downto -2) := "-10WLH";
    constant c91_b : sfixed(3 downto -2) := "H1-0XZ";
    variable c91_r : sfixed(3 downto -2);
    variable c91_v : std_ulogic_vector(5 downto 0);
    constant c92_a : sfixed(3 downto -2) := "ZZZZZZ";
    constant c92_b : sfixed(3 downto -2) := "UUUUUU";
    variable c92_r : sfixed(3 downto -2);
    variable c92_v : std_ulogic_vector(5 downto 0);
    constant c93_a : sfixed(3 downto -2) := "011010";
    constant c93_b : sfixed(3 downto -2) := "110011";
    variable c93_r : sfixed(3 downto -2);
    variable c93_v : std_ulogic_vector(5 downto 0);
    constant c94_a : sfixed(3 downto -2) := "1UX0Z1";
    constant c94_b : sfixed(3 downto -2) := "0101HL";
    variable c94_r : sfixed(3 downto -2);
    variable c94_v : std_ulogic_vector(5 downto 0);
    constant c95_a : sfixed(3 downto -2) := "-10WLH";
    constant c95_b : sfixed(3 downto -2) := "H1-0XZ";
    variable c95_r : sfixed(3 downto -2);
    variable c95_v : std_ulogic_vector(5 downto 0);
    constant c96_a : sfixed(3 downto -2) := "ZZZZZZ";
    constant c96_b : sfixed(3 downto -2) := "UUUUUU";
    variable c96_r : sfixed(3 downto -2);
    variable c96_v : std_ulogic_vector(5 downto 0);
    constant c97_a : sfixed(3 downto -2) := "011010";
    constant c97_b : sfixed(3 downto -2) := "110011";
    variable c97_r : sfixed(3 downto -2);
    variable c97_v : std_ulogic_vector(5 downto 0);
    constant c98_a : sfixed(3 downto -2) := "1UX0Z1";
    constant c98_b : sfixed(3 downto -2) := "0101HL";
    variable c98_r : sfixed(3 downto -2);
    variable c98_v : std_ulogic_vector(5 downto 0);
    constant c99_a : sfixed(3 downto -2) := "-10WLH";
    constant c99_b : sfixed(3 downto -2) := "H1-0XZ";
    variable c99_r : sfixed(3 downto -2);
    variable c99_v : std_ulogic_vector(5 downto 0);
    constant c100_a : sfixed(3 downto -2) := "ZZZZZZ";
    constant c100_b : sfixed(3 downto -2) := "UUUUUU";
    variable c100_r : sfixed(3 downto -2);
    variable c100_v : std_ulogic_vector(5 downto 0);
    constant c101_a : sfixed(3 downto -2) := "011010";
    variable c101_r : sfixed(3 downto -2);
    variable c101_v : std_ulogic_vector(5 downto 0);
    constant c102_a : sfixed(3 downto -2) := "1UX0Z1";
    variable c102_r : sfixed(3 downto -2);
    variable c102_v : std_ulogic_vector(5 downto 0);
    constant c103_a : sfixed(3 downto -2) := "-10WLH";
    variable c103_r : sfixed(3 downto -2);
    variable c103_v : std_ulogic_vector(5 downto 0);
    constant c104_a : sfixed(3 downto -2) := "011010";
    constant c104_b : sfixed(2 downto -3) := "011010";
    variable c104_r : sfixed(3 downto -2);
    variable c104_v : std_ulogic_vector(5 downto 0);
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
    -- case 77: sfixed "011010" and "110011" = "010010"
    -- body :1267-1459 (vector forms; same bounds -> to_sulv(L) OP to_sulv(R), else all X), tables std_logic_1164-body :118-170
    c77_r := c77_a and c77_b;
    c77_v(5) := c77_r(3); c77_v(4) := c77_r(2); c77_v(3) := c77_r(1); c77_v(2) := c77_r(0); c77_v(1) := c77_r(-1); c77_v(0) := c77_r(-2);
    chkv(c77_v, "010010", "case 77 sfixed 011010 and 110011");
    -- case 78: sfixed "1UX0Z1" and "0101HL" = "0U00X0"
    -- body :1267-1459 (vector forms; same bounds -> to_sulv(L) OP to_sulv(R), else all X), tables std_logic_1164-body :118-170
    c78_r := c78_a and c78_b;
    c78_v(5) := c78_r(3); c78_v(4) := c78_r(2); c78_v(3) := c78_r(1); c78_v(2) := c78_r(0); c78_v(1) := c78_r(-1); c78_v(0) := c78_r(-2);
    chkv(c78_v, "0U00X0", "case 78 sfixed 1UX0Z1 and 0101HL");
    -- case 79: sfixed "-10WLH" and "H1-0XZ" = "X1000X"
    -- body :1267-1459 (vector forms; same bounds -> to_sulv(L) OP to_sulv(R), else all X), tables std_logic_1164-body :118-170
    c79_r := c79_a and c79_b;
    c79_v(5) := c79_r(3); c79_v(4) := c79_r(2); c79_v(3) := c79_r(1); c79_v(2) := c79_r(0); c79_v(1) := c79_r(-1); c79_v(0) := c79_r(-2);
    chkv(c79_v, "X1000X", "case 79 sfixed -10WLH and H1-0XZ");
    -- case 80: sfixed "ZZZZZZ" and "UUUUUU" = "UUUUUU"
    -- body :1267-1459 (vector forms; same bounds -> to_sulv(L) OP to_sulv(R), else all X), tables std_logic_1164-body :118-170
    c80_r := c80_a and c80_b;
    c80_v(5) := c80_r(3); c80_v(4) := c80_r(2); c80_v(3) := c80_r(1); c80_v(2) := c80_r(0); c80_v(1) := c80_r(-1); c80_v(0) := c80_r(-2);
    chkv(c80_v, "UUUUUU", "case 80 sfixed ZZZZZZ and UUUUUU");
    -- case 81: sfixed "011010" or "110011" = "111011"
    -- body :1267-1459 (vector forms; same bounds -> to_sulv(L) OP to_sulv(R), else all X), tables std_logic_1164-body :118-170
    c81_r := c81_a or c81_b;
    c81_v(5) := c81_r(3); c81_v(4) := c81_r(2); c81_v(3) := c81_r(1); c81_v(2) := c81_r(0); c81_v(1) := c81_r(-1); c81_v(0) := c81_r(-2);
    chkv(c81_v, "111011", "case 81 sfixed 011010 or 110011");
    -- case 82: sfixed "1UX0Z1" or "0101HL" = "11X111"
    -- body :1267-1459 (vector forms; same bounds -> to_sulv(L) OP to_sulv(R), else all X), tables std_logic_1164-body :118-170
    c82_r := c82_a or c82_b;
    c82_v(5) := c82_r(3); c82_v(4) := c82_r(2); c82_v(3) := c82_r(1); c82_v(2) := c82_r(0); c82_v(1) := c82_r(-1); c82_v(0) := c82_r(-2);
    chkv(c82_v, "11X111", "case 82 sfixed 1UX0Z1 or 0101HL");
    -- case 83: sfixed "-10WLH" or "H1-0XZ" = "11XXX1"
    -- body :1267-1459 (vector forms; same bounds -> to_sulv(L) OP to_sulv(R), else all X), tables std_logic_1164-body :118-170
    c83_r := c83_a or c83_b;
    c83_v(5) := c83_r(3); c83_v(4) := c83_r(2); c83_v(3) := c83_r(1); c83_v(2) := c83_r(0); c83_v(1) := c83_r(-1); c83_v(0) := c83_r(-2);
    chkv(c83_v, "11XXX1", "case 83 sfixed -10WLH or H1-0XZ");
    -- case 84: sfixed "ZZZZZZ" or "UUUUUU" = "UUUUUU"
    -- body :1267-1459 (vector forms; same bounds -> to_sulv(L) OP to_sulv(R), else all X), tables std_logic_1164-body :118-170
    c84_r := c84_a or c84_b;
    c84_v(5) := c84_r(3); c84_v(4) := c84_r(2); c84_v(3) := c84_r(1); c84_v(2) := c84_r(0); c84_v(1) := c84_r(-1); c84_v(0) := c84_r(-2);
    chkv(c84_v, "UUUUUU", "case 84 sfixed ZZZZZZ or UUUUUU");
    -- case 85: sfixed "011010" nand "110011" = "101101"
    -- body :1267-1459 (vector forms; same bounds -> to_sulv(L) OP to_sulv(R), else all X), tables std_logic_1164-body :118-170
    c85_r := c85_a nand c85_b;
    c85_v(5) := c85_r(3); c85_v(4) := c85_r(2); c85_v(3) := c85_r(1); c85_v(2) := c85_r(0); c85_v(1) := c85_r(-1); c85_v(0) := c85_r(-2);
    chkv(c85_v, "101101", "case 85 sfixed 011010 nand 110011");
    -- case 86: sfixed "1UX0Z1" nand "0101HL" = "1U11X1"
    -- body :1267-1459 (vector forms; same bounds -> to_sulv(L) OP to_sulv(R), else all X), tables std_logic_1164-body :118-170
    c86_r := c86_a nand c86_b;
    c86_v(5) := c86_r(3); c86_v(4) := c86_r(2); c86_v(3) := c86_r(1); c86_v(2) := c86_r(0); c86_v(1) := c86_r(-1); c86_v(0) := c86_r(-2);
    chkv(c86_v, "1U11X1", "case 86 sfixed 1UX0Z1 nand 0101HL");
    -- case 87: sfixed "-10WLH" nand "H1-0XZ" = "X0111X"
    -- body :1267-1459 (vector forms; same bounds -> to_sulv(L) OP to_sulv(R), else all X), tables std_logic_1164-body :118-170
    c87_r := c87_a nand c87_b;
    c87_v(5) := c87_r(3); c87_v(4) := c87_r(2); c87_v(3) := c87_r(1); c87_v(2) := c87_r(0); c87_v(1) := c87_r(-1); c87_v(0) := c87_r(-2);
    chkv(c87_v, "X0111X", "case 87 sfixed -10WLH nand H1-0XZ");
    -- case 88: sfixed "ZZZZZZ" nand "UUUUUU" = "UUUUUU"
    -- body :1267-1459 (vector forms; same bounds -> to_sulv(L) OP to_sulv(R), else all X), tables std_logic_1164-body :118-170
    c88_r := c88_a nand c88_b;
    c88_v(5) := c88_r(3); c88_v(4) := c88_r(2); c88_v(3) := c88_r(1); c88_v(2) := c88_r(0); c88_v(1) := c88_r(-1); c88_v(0) := c88_r(-2);
    chkv(c88_v, "UUUUUU", "case 88 sfixed ZZZZZZ nand UUUUUU");
    -- case 89: sfixed "011010" nor "110011" = "000100"
    -- body :1267-1459 (vector forms; same bounds -> to_sulv(L) OP to_sulv(R), else all X), tables std_logic_1164-body :118-170
    c89_r := c89_a nor c89_b;
    c89_v(5) := c89_r(3); c89_v(4) := c89_r(2); c89_v(3) := c89_r(1); c89_v(2) := c89_r(0); c89_v(1) := c89_r(-1); c89_v(0) := c89_r(-2);
    chkv(c89_v, "000100", "case 89 sfixed 011010 nor 110011");
    -- case 90: sfixed "1UX0Z1" nor "0101HL" = "00X000"
    -- body :1267-1459 (vector forms; same bounds -> to_sulv(L) OP to_sulv(R), else all X), tables std_logic_1164-body :118-170
    c90_r := c90_a nor c90_b;
    c90_v(5) := c90_r(3); c90_v(4) := c90_r(2); c90_v(3) := c90_r(1); c90_v(2) := c90_r(0); c90_v(1) := c90_r(-1); c90_v(0) := c90_r(-2);
    chkv(c90_v, "00X000", "case 90 sfixed 1UX0Z1 nor 0101HL");
    -- case 91: sfixed "-10WLH" nor "H1-0XZ" = "00XXX0"
    -- body :1267-1459 (vector forms; same bounds -> to_sulv(L) OP to_sulv(R), else all X), tables std_logic_1164-body :118-170
    c91_r := c91_a nor c91_b;
    c91_v(5) := c91_r(3); c91_v(4) := c91_r(2); c91_v(3) := c91_r(1); c91_v(2) := c91_r(0); c91_v(1) := c91_r(-1); c91_v(0) := c91_r(-2);
    chkv(c91_v, "00XXX0", "case 91 sfixed -10WLH nor H1-0XZ");
    -- case 92: sfixed "ZZZZZZ" nor "UUUUUU" = "UUUUUU"
    -- body :1267-1459 (vector forms; same bounds -> to_sulv(L) OP to_sulv(R), else all X), tables std_logic_1164-body :118-170
    c92_r := c92_a nor c92_b;
    c92_v(5) := c92_r(3); c92_v(4) := c92_r(2); c92_v(3) := c92_r(1); c92_v(2) := c92_r(0); c92_v(1) := c92_r(-1); c92_v(0) := c92_r(-2);
    chkv(c92_v, "UUUUUU", "case 92 sfixed ZZZZZZ nor UUUUUU");
    -- case 93: sfixed "011010" xor "110011" = "101001"
    -- body :1267-1459 (vector forms; same bounds -> to_sulv(L) OP to_sulv(R), else all X), tables std_logic_1164-body :118-170
    c93_r := c93_a xor c93_b;
    c93_v(5) := c93_r(3); c93_v(4) := c93_r(2); c93_v(3) := c93_r(1); c93_v(2) := c93_r(0); c93_v(1) := c93_r(-1); c93_v(0) := c93_r(-2);
    chkv(c93_v, "101001", "case 93 sfixed 011010 xor 110011");
    -- case 94: sfixed "1UX0Z1" xor "0101HL" = "1UX1X1"
    -- body :1267-1459 (vector forms; same bounds -> to_sulv(L) OP to_sulv(R), else all X), tables std_logic_1164-body :118-170
    c94_r := c94_a xor c94_b;
    c94_v(5) := c94_r(3); c94_v(4) := c94_r(2); c94_v(3) := c94_r(1); c94_v(2) := c94_r(0); c94_v(1) := c94_r(-1); c94_v(0) := c94_r(-2);
    chkv(c94_v, "1UX1X1", "case 94 sfixed 1UX0Z1 xor 0101HL");
    -- case 95: sfixed "-10WLH" xor "H1-0XZ" = "X0XXXX"
    -- body :1267-1459 (vector forms; same bounds -> to_sulv(L) OP to_sulv(R), else all X), tables std_logic_1164-body :118-170
    c95_r := c95_a xor c95_b;
    c95_v(5) := c95_r(3); c95_v(4) := c95_r(2); c95_v(3) := c95_r(1); c95_v(2) := c95_r(0); c95_v(1) := c95_r(-1); c95_v(0) := c95_r(-2);
    chkv(c95_v, "X0XXXX", "case 95 sfixed -10WLH xor H1-0XZ");
    -- case 96: sfixed "ZZZZZZ" xor "UUUUUU" = "UUUUUU"
    -- body :1267-1459 (vector forms; same bounds -> to_sulv(L) OP to_sulv(R), else all X), tables std_logic_1164-body :118-170
    c96_r := c96_a xor c96_b;
    c96_v(5) := c96_r(3); c96_v(4) := c96_r(2); c96_v(3) := c96_r(1); c96_v(2) := c96_r(0); c96_v(1) := c96_r(-1); c96_v(0) := c96_r(-2);
    chkv(c96_v, "UUUUUU", "case 96 sfixed ZZZZZZ xor UUUUUU");
    -- case 97: sfixed "011010" xnor "110011" = "010110"
    -- body :1267-1459 (vector forms; same bounds -> to_sulv(L) OP to_sulv(R), else all X), tables std_logic_1164-body :118-170
    c97_r := c97_a xnor c97_b;
    c97_v(5) := c97_r(3); c97_v(4) := c97_r(2); c97_v(3) := c97_r(1); c97_v(2) := c97_r(0); c97_v(1) := c97_r(-1); c97_v(0) := c97_r(-2);
    chkv(c97_v, "010110", "case 97 sfixed 011010 xnor 110011");
    -- case 98: sfixed "1UX0Z1" xnor "0101HL" = "0UX0X0"
    -- body :1267-1459 (vector forms; same bounds -> to_sulv(L) OP to_sulv(R), else all X), tables std_logic_1164-body :118-170
    c98_r := c98_a xnor c98_b;
    c98_v(5) := c98_r(3); c98_v(4) := c98_r(2); c98_v(3) := c98_r(1); c98_v(2) := c98_r(0); c98_v(1) := c98_r(-1); c98_v(0) := c98_r(-2);
    chkv(c98_v, "0UX0X0", "case 98 sfixed 1UX0Z1 xnor 0101HL");
    -- case 99: sfixed "-10WLH" xnor "H1-0XZ" = "X1XXXX"
    -- body :1267-1459 (vector forms; same bounds -> to_sulv(L) OP to_sulv(R), else all X), tables std_logic_1164-body :118-170
    c99_r := c99_a xnor c99_b;
    c99_v(5) := c99_r(3); c99_v(4) := c99_r(2); c99_v(3) := c99_r(1); c99_v(2) := c99_r(0); c99_v(1) := c99_r(-1); c99_v(0) := c99_r(-2);
    chkv(c99_v, "X1XXXX", "case 99 sfixed -10WLH xnor H1-0XZ");
    -- case 100: sfixed "ZZZZZZ" xnor "UUUUUU" = "UUUUUU"
    -- body :1267-1459 (vector forms; same bounds -> to_sulv(L) OP to_sulv(R), else all X), tables std_logic_1164-body :118-170
    c100_r := c100_a xnor c100_b;
    c100_v(5) := c100_r(3); c100_v(4) := c100_r(2); c100_v(3) := c100_r(1); c100_v(2) := c100_r(0); c100_v(1) := c100_r(-1); c100_v(0) := c100_r(-2);
    chkv(c100_v, "UUUUUU", "case 100 sfixed ZZZZZZ xnor UUUUUU");
    -- case 101: not sfixed "011010" = "100101"
    -- body :1267-1272 / :1364-1369: not to_sulv(L); not_table std_logic_1164-body :166-170
    c101_r := not c101_a;
    c101_v(5) := c101_r(3); c101_v(4) := c101_r(2); c101_v(3) := c101_r(1); c101_v(2) := c101_r(0); c101_v(1) := c101_r(-1); c101_v(0) := c101_r(-2);
    chkv(c101_v, "100101", "case 101 sfixed not 011010");
    -- case 102: not sfixed "1UX0Z1" = "0UX1X0"
    -- body :1267-1272 / :1364-1369: not to_sulv(L); not_table std_logic_1164-body :166-170
    c102_r := not c102_a;
    c102_v(5) := c102_r(3); c102_v(4) := c102_r(2); c102_v(3) := c102_r(1); c102_v(2) := c102_r(0); c102_v(1) := c102_r(-1); c102_v(0) := c102_r(-2);
    chkv(c102_v, "0UX1X0", "case 102 sfixed not 1UX0Z1");
    -- case 103: not sfixed "-10WLH" = "X01X10"
    -- body :1267-1272 / :1364-1369: not to_sulv(L); not_table std_logic_1164-body :166-170
    c103_r := not c103_a;
    c103_v(5) := c103_r(3); c103_v(4) := c103_r(2); c103_v(3) := c103_r(1); c103_v(2) := c103_r(0); c103_v(1) := c103_r(-1); c103_v(0) := c103_r(-2);
    chkv(c103_v, "X01X10", "case 103 sfixed not -10WLH");
    -- case 104: sfixed and with L bounds (3 downto -2) /= R bounds (2 downto -3)
    -- body :1274-1287: bounds differ -> warning and RESULT := (others => X), result has the range of L (:1286)
    c104_r := c104_a and c104_b;
    c104_v(5) := c104_r(3); c104_v(4) := c104_r(2); c104_v(3) := c104_r(1); c104_v(2) := c104_r(0); c104_v(1) := c104_r(-1); c104_v(0) := c104_r(-2);
    chkv(c104_v, "XXXXXX", "case 104 sfixed and with different bounds");
    if ok then
      report "PASS";
    end if;
    wait;
  end process;
end architecture;


-- ==== e2_audit_fixed_misc_11 ====
-- Package: IEEE.fixed_generic_pkg (via ieee.fixed_pkg), IEEE Std 1076-2019 G.4; audited against the vendored package body
-- (third_party/ieee-derived/2008/ieee/fixed_generic_pkg-body.vhdl). Family: logical operators and or nand nor xor xnor not
-- (vector, mixed std_ulogic and unary reduction forms, body :1267-1786) for ufixed and sfixed. Expected values are derived
-- sfixed with a std_ulogic operand. from the body text and std_logic_1164-body tables cited at each check, never from fsim output.
library ieee;
use ieee.std_logic_1164.all;
use ieee.fixed_pkg.all;

entity e2_audit_fixed_misc_11 is
end entity;

architecture audit of e2_audit_fixed_misc_11 is
begin
  process
    variable ok : boolean := true;
    variable bv : boolean;
    constant c105_a : sfixed(3 downto -2) := "1U0Z-H";
    variable c105_r : sfixed(3 downto -2);
    variable c105_v : std_ulogic_vector(5 downto 0);
    constant c106_a : sfixed(3 downto -2) := "1U0Z-H";
    variable c106_r : sfixed(3 downto -2);
    variable c106_v : std_ulogic_vector(5 downto 0);
    constant c107_a : sfixed(3 downto -2) := "1U0Z-H";
    variable c107_r : sfixed(3 downto -2);
    variable c107_v : std_ulogic_vector(5 downto 0);
    constant c108_a : sfixed(3 downto -2) := "1U0Z-H";
    variable c108_r : sfixed(3 downto -2);
    variable c108_v : std_ulogic_vector(5 downto 0);
    constant c109_a : sfixed(3 downto -2) := "1U0Z-H";
    variable c109_r : sfixed(3 downto -2);
    variable c109_v : std_ulogic_vector(5 downto 0);
    constant c110_a : sfixed(3 downto -2) := "1U0Z-H";
    variable c110_r : sfixed(3 downto -2);
    variable c110_v : std_ulogic_vector(5 downto 0);
    constant c111_a : sfixed(3 downto -2) := "1U0Z-H";
    variable c111_r : sfixed(3 downto -2);
    variable c111_v : std_ulogic_vector(5 downto 0);
    constant c112_a : sfixed(3 downto -2) := "1U0Z-H";
    variable c112_r : sfixed(3 downto -2);
    variable c112_v : std_ulogic_vector(5 downto 0);
    constant c113_a : sfixed(3 downto -2) := "1U0Z-H";
    variable c113_r : sfixed(3 downto -2);
    variable c113_v : std_ulogic_vector(5 downto 0);
    constant c114_a : sfixed(3 downto -2) := "1U0Z-H";
    variable c114_r : sfixed(3 downto -2);
    variable c114_v : std_ulogic_vector(5 downto 0);
    constant c115_a : sfixed(3 downto -2) := "1U0Z-H";
    variable c115_r : sfixed(3 downto -2);
    variable c115_v : std_ulogic_vector(5 downto 0);
    constant c116_a : sfixed(3 downto -2) := "1U0Z-H";
    variable c116_r : sfixed(3 downto -2);
    variable c116_v : std_ulogic_vector(5 downto 0);
    constant c117_a : sfixed(3 downto -2) := "1U0Z-H";
    variable c117_r : sfixed(3 downto -2);
    variable c117_v : std_ulogic_vector(5 downto 0);
    constant c118_a : sfixed(3 downto -2) := "1U0Z-H";
    variable c118_r : sfixed(3 downto -2);
    variable c118_v : std_ulogic_vector(5 downto 0);
    constant c119_a : sfixed(3 downto -2) := "1U0Z-H";
    variable c119_r : sfixed(3 downto -2);
    variable c119_v : std_ulogic_vector(5 downto 0);
    constant c120_a : sfixed(3 downto -2) := "1U0Z-H";
    variable c120_r : sfixed(3 downto -2);
    variable c120_v : std_ulogic_vector(5 downto 0);
    constant c121_a : sfixed(3 downto -2) := "1U0Z-H";
    variable c121_r : sfixed(3 downto -2);
    variable c121_v : std_ulogic_vector(5 downto 0);
    constant c122_a : sfixed(3 downto -2) := "1U0Z-H";
    variable c122_r : sfixed(3 downto -2);
    variable c122_v : std_ulogic_vector(5 downto 0);
    constant c123_a : sfixed(3 downto -2) := "1U0Z-H";
    variable c123_r : sfixed(3 downto -2);
    variable c123_v : std_ulogic_vector(5 downto 0);
    constant c124_a : sfixed(3 downto -2) := "1U0Z-H";
    variable c124_r : sfixed(3 downto -2);
    variable c124_v : std_ulogic_vector(5 downto 0);
    constant c125_a : sfixed(3 downto -2) := "1U0Z-H";
    variable c125_r : sfixed(3 downto -2);
    variable c125_v : std_ulogic_vector(5 downto 0);
    constant c126_a : sfixed(3 downto -2) := "1U0Z-H";
    variable c126_r : sfixed(3 downto -2);
    variable c126_v : std_ulogic_vector(5 downto 0);
    constant c127_a : sfixed(3 downto -2) := "1U0Z-H";
    variable c127_r : sfixed(3 downto -2);
    variable c127_v : std_ulogic_vector(5 downto 0);
    constant c128_a : sfixed(3 downto -2) := "1U0Z-H";
    variable c128_r : sfixed(3 downto -2);
    variable c128_v : std_ulogic_vector(5 downto 0);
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
    -- case 105: '1' and sfixed "1U0Z-H" = "1U0XX1"
    -- body :1462-1520 (std_ulogic, fixed): result(i) := L OP R(i), tables std_logic_1164-body :118-170
    c105_r := '1' and c105_a;
    c105_v(5) := c105_r(3); c105_v(4) := c105_r(2); c105_v(3) := c105_r(1); c105_v(2) := c105_r(0); c105_v(1) := c105_r(-1); c105_v(0) := c105_r(-2);
    chkv(c105_v, "1U0XX1", "case 105 sfixed scalar 1 and");
    -- case 106: sfixed "1U0Z-H" and '1' = "1U0XX1"
    -- body :1462-1620 (fixed, std_ulogic): result(i) := L(i) OP R, tables std_logic_1164-body :118-170
    c106_r := c106_a and '1';
    c106_v(5) := c106_r(3); c106_v(4) := c106_r(2); c106_v(3) := c106_r(1); c106_v(2) := c106_r(0); c106_v(1) := c106_r(-1); c106_v(0) := c106_r(-2);
    chkv(c106_v, "1U0XX1", "case 106 sfixed and scalar 1");
    -- case 107: 'X' and sfixed "1U0Z-H" = "XU0XXX"
    -- body :1462-1520 (std_ulogic, fixed): result(i) := L OP R(i), tables std_logic_1164-body :118-170
    c107_r := 'X' and c107_a;
    c107_v(5) := c107_r(3); c107_v(4) := c107_r(2); c107_v(3) := c107_r(1); c107_v(2) := c107_r(0); c107_v(1) := c107_r(-1); c107_v(0) := c107_r(-2);
    chkv(c107_v, "XU0XXX", "case 107 sfixed scalar X and");
    -- case 108: sfixed "1U0Z-H" and 'X' = "XU0XXX"
    -- body :1462-1620 (fixed, std_ulogic): result(i) := L(i) OP R, tables std_logic_1164-body :118-170
    c108_r := c108_a and 'X';
    c108_v(5) := c108_r(3); c108_v(4) := c108_r(2); c108_v(3) := c108_r(1); c108_v(2) := c108_r(0); c108_v(1) := c108_r(-1); c108_v(0) := c108_r(-2);
    chkv(c108_v, "XU0XXX", "case 108 sfixed and scalar X");
    -- case 109: '1' or sfixed "1U0Z-H" = "111111"
    -- body :1462-1520 (std_ulogic, fixed): result(i) := L OP R(i), tables std_logic_1164-body :118-170
    c109_r := '1' or c109_a;
    c109_v(5) := c109_r(3); c109_v(4) := c109_r(2); c109_v(3) := c109_r(1); c109_v(2) := c109_r(0); c109_v(1) := c109_r(-1); c109_v(0) := c109_r(-2);
    chkv(c109_v, "111111", "case 109 sfixed scalar 1 or");
    -- case 110: sfixed "1U0Z-H" or '1' = "111111"
    -- body :1462-1620 (fixed, std_ulogic): result(i) := L(i) OP R, tables std_logic_1164-body :118-170
    c110_r := c110_a or '1';
    c110_v(5) := c110_r(3); c110_v(4) := c110_r(2); c110_v(3) := c110_r(1); c110_v(2) := c110_r(0); c110_v(1) := c110_r(-1); c110_v(0) := c110_r(-2);
    chkv(c110_v, "111111", "case 110 sfixed or scalar 1");
    -- case 111: 'X' or sfixed "1U0Z-H" = "1UXXX1"
    -- body :1462-1520 (std_ulogic, fixed): result(i) := L OP R(i), tables std_logic_1164-body :118-170
    c111_r := 'X' or c111_a;
    c111_v(5) := c111_r(3); c111_v(4) := c111_r(2); c111_v(3) := c111_r(1); c111_v(2) := c111_r(0); c111_v(1) := c111_r(-1); c111_v(0) := c111_r(-2);
    chkv(c111_v, "1UXXX1", "case 111 sfixed scalar X or");
    -- case 112: sfixed "1U0Z-H" or 'X' = "1UXXX1"
    -- body :1462-1620 (fixed, std_ulogic): result(i) := L(i) OP R, tables std_logic_1164-body :118-170
    c112_r := c112_a or 'X';
    c112_v(5) := c112_r(3); c112_v(4) := c112_r(2); c112_v(3) := c112_r(1); c112_v(2) := c112_r(0); c112_v(1) := c112_r(-1); c112_v(0) := c112_r(-2);
    chkv(c112_v, "1UXXX1", "case 112 sfixed or scalar X");
    -- case 113: '1' xor sfixed "1U0Z-H" = "0U1XX0"
    -- body :1462-1520 (std_ulogic, fixed): result(i) := L OP R(i), tables std_logic_1164-body :118-170
    c113_r := '1' xor c113_a;
    c113_v(5) := c113_r(3); c113_v(4) := c113_r(2); c113_v(3) := c113_r(1); c113_v(2) := c113_r(0); c113_v(1) := c113_r(-1); c113_v(0) := c113_r(-2);
    chkv(c113_v, "0U1XX0", "case 113 sfixed scalar 1 xor");
    -- case 114: sfixed "1U0Z-H" xor '1' = "0U1XX0"
    -- body :1462-1620 (fixed, std_ulogic): result(i) := L(i) OP R, tables std_logic_1164-body :118-170
    c114_r := c114_a xor '1';
    c114_v(5) := c114_r(3); c114_v(4) := c114_r(2); c114_v(3) := c114_r(1); c114_v(2) := c114_r(0); c114_v(1) := c114_r(-1); c114_v(0) := c114_r(-2);
    chkv(c114_v, "0U1XX0", "case 114 sfixed xor scalar 1");
    -- case 115: 'X' xor sfixed "1U0Z-H" = "XUXXXX"
    -- body :1462-1520 (std_ulogic, fixed): result(i) := L OP R(i), tables std_logic_1164-body :118-170
    c115_r := 'X' xor c115_a;
    c115_v(5) := c115_r(3); c115_v(4) := c115_r(2); c115_v(3) := c115_r(1); c115_v(2) := c115_r(0); c115_v(1) := c115_r(-1); c115_v(0) := c115_r(-2);
    chkv(c115_v, "XUXXXX", "case 115 sfixed scalar X xor");
    -- case 116: sfixed "1U0Z-H" xor 'X' = "XUXXXX"
    -- body :1462-1620 (fixed, std_ulogic): result(i) := L(i) OP R, tables std_logic_1164-body :118-170
    c116_r := c116_a xor 'X';
    c116_v(5) := c116_r(3); c116_v(4) := c116_r(2); c116_v(3) := c116_r(1); c116_v(2) := c116_r(0); c116_v(1) := c116_r(-1); c116_v(0) := c116_r(-2);
    chkv(c116_v, "XUXXXX", "case 116 sfixed xor scalar X");
    -- case 117: '1' nand sfixed "1U0Z-H" = "0U1XX0"
    -- body :1462-1520 (std_ulogic, fixed): result(i) := L OP R(i), tables std_logic_1164-body :118-170
    c117_r := '1' nand c117_a;
    c117_v(5) := c117_r(3); c117_v(4) := c117_r(2); c117_v(3) := c117_r(1); c117_v(2) := c117_r(0); c117_v(1) := c117_r(-1); c117_v(0) := c117_r(-2);
    chkv(c117_v, "0U1XX0", "case 117 sfixed scalar 1 nand");
    -- case 118: sfixed "1U0Z-H" nand '1' = "0U1XX0"
    -- body :1462-1620 (fixed, std_ulogic): result(i) := L(i) OP R, tables std_logic_1164-body :118-170
    c118_r := c118_a nand '1';
    c118_v(5) := c118_r(3); c118_v(4) := c118_r(2); c118_v(3) := c118_r(1); c118_v(2) := c118_r(0); c118_v(1) := c118_r(-1); c118_v(0) := c118_r(-2);
    chkv(c118_v, "0U1XX0", "case 118 sfixed nand scalar 1");
    -- case 119: 'X' nand sfixed "1U0Z-H" = "XU1XXX"
    -- body :1462-1520 (std_ulogic, fixed): result(i) := L OP R(i), tables std_logic_1164-body :118-170
    c119_r := 'X' nand c119_a;
    c119_v(5) := c119_r(3); c119_v(4) := c119_r(2); c119_v(3) := c119_r(1); c119_v(2) := c119_r(0); c119_v(1) := c119_r(-1); c119_v(0) := c119_r(-2);
    chkv(c119_v, "XU1XXX", "case 119 sfixed scalar X nand");
    -- case 120: sfixed "1U0Z-H" nand 'X' = "XU1XXX"
    -- body :1462-1620 (fixed, std_ulogic): result(i) := L(i) OP R, tables std_logic_1164-body :118-170
    c120_r := c120_a nand 'X';
    c120_v(5) := c120_r(3); c120_v(4) := c120_r(2); c120_v(3) := c120_r(1); c120_v(2) := c120_r(0); c120_v(1) := c120_r(-1); c120_v(0) := c120_r(-2);
    chkv(c120_v, "XU1XXX", "case 120 sfixed nand scalar X");
    -- case 121: '1' nor sfixed "1U0Z-H" = "000000"
    -- body :1462-1520 (std_ulogic, fixed): result(i) := L OP R(i), tables std_logic_1164-body :118-170
    c121_r := '1' nor c121_a;
    c121_v(5) := c121_r(3); c121_v(4) := c121_r(2); c121_v(3) := c121_r(1); c121_v(2) := c121_r(0); c121_v(1) := c121_r(-1); c121_v(0) := c121_r(-2);
    chkv(c121_v, "000000", "case 121 sfixed scalar 1 nor");
    -- case 122: sfixed "1U0Z-H" nor '1' = "000000"
    -- body :1462-1620 (fixed, std_ulogic): result(i) := L(i) OP R, tables std_logic_1164-body :118-170
    c122_r := c122_a nor '1';
    c122_v(5) := c122_r(3); c122_v(4) := c122_r(2); c122_v(3) := c122_r(1); c122_v(2) := c122_r(0); c122_v(1) := c122_r(-1); c122_v(0) := c122_r(-2);
    chkv(c122_v, "000000", "case 122 sfixed nor scalar 1");
    -- case 123: 'X' nor sfixed "1U0Z-H" = "0UXXX0"
    -- body :1462-1520 (std_ulogic, fixed): result(i) := L OP R(i), tables std_logic_1164-body :118-170
    c123_r := 'X' nor c123_a;
    c123_v(5) := c123_r(3); c123_v(4) := c123_r(2); c123_v(3) := c123_r(1); c123_v(2) := c123_r(0); c123_v(1) := c123_r(-1); c123_v(0) := c123_r(-2);
    chkv(c123_v, "0UXXX0", "case 123 sfixed scalar X nor");
    -- case 124: sfixed "1U0Z-H" nor 'X' = "0UXXX0"
    -- body :1462-1620 (fixed, std_ulogic): result(i) := L(i) OP R, tables std_logic_1164-body :118-170
    c124_r := c124_a nor 'X';
    c124_v(5) := c124_r(3); c124_v(4) := c124_r(2); c124_v(3) := c124_r(1); c124_v(2) := c124_r(0); c124_v(1) := c124_r(-1); c124_v(0) := c124_r(-2);
    chkv(c124_v, "0UXXX0", "case 124 sfixed nor scalar X");
    -- case 125: '1' xnor sfixed "1U0Z-H" = "1U0XX1"
    -- body :1462-1520 (std_ulogic, fixed): result(i) := L OP R(i), tables std_logic_1164-body :118-170
    c125_r := '1' xnor c125_a;
    c125_v(5) := c125_r(3); c125_v(4) := c125_r(2); c125_v(3) := c125_r(1); c125_v(2) := c125_r(0); c125_v(1) := c125_r(-1); c125_v(0) := c125_r(-2);
    chkv(c125_v, "1U0XX1", "case 125 sfixed scalar 1 xnor");
    -- case 126: sfixed "1U0Z-H" xnor '1' = "1U0XX1"
    -- body :1462-1620 (fixed, std_ulogic): result(i) := L(i) OP R, tables std_logic_1164-body :118-170
    c126_r := c126_a xnor '1';
    c126_v(5) := c126_r(3); c126_v(4) := c126_r(2); c126_v(3) := c126_r(1); c126_v(2) := c126_r(0); c126_v(1) := c126_r(-1); c126_v(0) := c126_r(-2);
    chkv(c126_v, "1U0XX1", "case 126 sfixed xnor scalar 1");
    -- case 127: 'X' xnor sfixed "1U0Z-H" = "XUXXXX"
    -- body :1462-1520 (std_ulogic, fixed): result(i) := L OP R(i), tables std_logic_1164-body :118-170
    c127_r := 'X' xnor c127_a;
    c127_v(5) := c127_r(3); c127_v(4) := c127_r(2); c127_v(3) := c127_r(1); c127_v(2) := c127_r(0); c127_v(1) := c127_r(-1); c127_v(0) := c127_r(-2);
    chkv(c127_v, "XUXXXX", "case 127 sfixed scalar X xnor");
    -- case 128: sfixed "1U0Z-H" xnor 'X' = "XUXXXX"
    -- body :1462-1620 (fixed, std_ulogic): result(i) := L(i) OP R, tables std_logic_1164-body :118-170
    c128_r := c128_a xnor 'X';
    c128_v(5) := c128_r(3); c128_v(4) := c128_r(2); c128_v(3) := c128_r(1); c128_v(2) := c128_r(0); c128_v(1) := c128_r(-1); c128_v(0) := c128_r(-2);
    chkv(c128_v, "XUXXXX", "case 128 sfixed xnor scalar X");
    if ok then
      report "PASS";
    end if;
    wait;
  end process;
end architecture;


-- ==== e2_audit_fixed_misc_12 ====
-- Package: IEEE.fixed_generic_pkg (via ieee.fixed_pkg), IEEE Std 1076-2019 G.4; audited against the vendored package body
-- (third_party/ieee-derived/2008/ieee/fixed_generic_pkg-body.vhdl). Family: logical operators and or nand nor xor xnor not
-- (vector, mixed std_ulogic and unary reduction forms, body :1267-1786) for ufixed and sfixed. Expected values are derived
-- sfixed unary reductions. from the body text and std_logic_1164-body tables cited at each check, never from fsim output.
library ieee;
use ieee.std_logic_1164.all;
use ieee.fixed_pkg.all;

entity e2_audit_fixed_misc_12 is
end entity;

architecture audit of e2_audit_fixed_misc_12 is
begin
  process
    variable ok : boolean := true;
    variable bv : boolean;
    constant c129_a : sfixed(3 downto -2) := "111111";
    variable c129_u : std_ulogic;
    constant c130_a : sfixed(3 downto -2) := "011010";
    variable c130_u : std_ulogic;
    constant c131_a : sfixed(3 downto -2) := "000000";
    variable c131_u : std_ulogic;
    constant c132_a : sfixed(3 downto -2) := "1UX0Z1";
    variable c132_u : std_ulogic;
    constant c133_a : sfixed(3 downto -2) := "111111";
    variable c133_u : std_ulogic;
    constant c134_a : sfixed(3 downto -2) := "011010";
    variable c134_u : std_ulogic;
    constant c135_a : sfixed(3 downto -2) := "000000";
    variable c135_u : std_ulogic;
    constant c136_a : sfixed(3 downto -2) := "1UX0Z1";
    variable c136_u : std_ulogic;
    constant c137_a : sfixed(3 downto -2) := "111111";
    variable c137_u : std_ulogic;
    constant c138_a : sfixed(3 downto -2) := "011010";
    variable c138_u : std_ulogic;
    constant c139_a : sfixed(3 downto -2) := "000000";
    variable c139_u : std_ulogic;
    constant c140_a : sfixed(3 downto -2) := "1UX0Z1";
    variable c140_u : std_ulogic;
    constant c141_a : sfixed(3 downto -2) := "111111";
    variable c141_u : std_ulogic;
    constant c142_a : sfixed(3 downto -2) := "011010";
    variable c142_u : std_ulogic;
    constant c143_a : sfixed(3 downto -2) := "000000";
    variable c143_u : std_ulogic;
    constant c144_a : sfixed(3 downto -2) := "1UX0Z1";
    variable c144_u : std_ulogic;
    constant c145_a : sfixed(3 downto -2) := "111111";
    variable c145_u : std_ulogic;
    constant c146_a : sfixed(3 downto -2) := "011010";
    variable c146_u : std_ulogic;
    constant c147_a : sfixed(3 downto -2) := "000000";
    variable c147_u : std_ulogic;
    constant c148_a : sfixed(3 downto -2) := "1UX0Z1";
    variable c148_u : std_ulogic;
    constant c149_a : sfixed(3 downto -2) := "111111";
    variable c149_u : std_ulogic;
    constant c150_a : sfixed(3 downto -2) := "011010";
    variable c150_u : std_ulogic;
    constant c151_a : sfixed(3 downto -2) := "000000";
    variable c151_u : std_ulogic;
    constant c152_a : sfixed(3 downto -2) := "1UX0Z1";
    variable c152_u : std_ulogic;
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
    -- case 129: unary and sfixed "111111" = '1'
    -- body :1727-1786 -> std_logic_1164-body "and" :509-516 .. "xnor" :569-576 (fold from the low index, init 1 for and/nand, 0 otherwise)
    c129_u := and c129_a;
    chku(c129_u, '1', "case 129 sfixed reduction and 111111");
    -- case 130: unary and sfixed "011010" = '0'
    -- body :1727-1786 -> std_logic_1164-body "and" :509-516 .. "xnor" :569-576 (fold from the low index, init 1 for and/nand, 0 otherwise)
    c130_u := and c130_a;
    chku(c130_u, '0', "case 130 sfixed reduction and 011010");
    -- case 131: unary and sfixed "000000" = '0'
    -- body :1727-1786 -> std_logic_1164-body "and" :509-516 .. "xnor" :569-576 (fold from the low index, init 1 for and/nand, 0 otherwise)
    c131_u := and c131_a;
    chku(c131_u, '0', "case 131 sfixed reduction and 000000");
    -- case 132: unary and sfixed "1UX0Z1" = '0'
    -- body :1727-1786 -> std_logic_1164-body "and" :509-516 .. "xnor" :569-576 (fold from the low index, init 1 for and/nand, 0 otherwise)
    c132_u := and c132_a;
    chku(c132_u, '0', "case 132 sfixed reduction and 1UX0Z1");
    -- case 133: unary or sfixed "111111" = '1'
    -- body :1727-1786 -> std_logic_1164-body "and" :509-516 .. "xnor" :569-576 (fold from the low index, init 1 for and/nand, 0 otherwise)
    c133_u := or c133_a;
    chku(c133_u, '1', "case 133 sfixed reduction or 111111");
    -- case 134: unary or sfixed "011010" = '1'
    -- body :1727-1786 -> std_logic_1164-body "and" :509-516 .. "xnor" :569-576 (fold from the low index, init 1 for and/nand, 0 otherwise)
    c134_u := or c134_a;
    chku(c134_u, '1', "case 134 sfixed reduction or 011010");
    -- case 135: unary or sfixed "000000" = '0'
    -- body :1727-1786 -> std_logic_1164-body "and" :509-516 .. "xnor" :569-576 (fold from the low index, init 1 for and/nand, 0 otherwise)
    c135_u := or c135_a;
    chku(c135_u, '0', "case 135 sfixed reduction or 000000");
    -- case 136: unary or sfixed "1UX0Z1" = '1'
    -- body :1727-1786 -> std_logic_1164-body "and" :509-516 .. "xnor" :569-576 (fold from the low index, init 1 for and/nand, 0 otherwise)
    c136_u := or c136_a;
    chku(c136_u, '1', "case 136 sfixed reduction or 1UX0Z1");
    -- case 137: unary nand sfixed "111111" = '0'
    -- body :1727-1786 -> std_logic_1164-body "and" :509-516 .. "xnor" :569-576 (fold from the low index, init 1 for and/nand, 0 otherwise)
    c137_u := nand c137_a;
    chku(c137_u, '0', "case 137 sfixed reduction nand 111111");
    -- case 138: unary nand sfixed "011010" = '1'
    -- body :1727-1786 -> std_logic_1164-body "and" :509-516 .. "xnor" :569-576 (fold from the low index, init 1 for and/nand, 0 otherwise)
    c138_u := nand c138_a;
    chku(c138_u, '1', "case 138 sfixed reduction nand 011010");
    -- case 139: unary nand sfixed "000000" = '1'
    -- body :1727-1786 -> std_logic_1164-body "and" :509-516 .. "xnor" :569-576 (fold from the low index, init 1 for and/nand, 0 otherwise)
    c139_u := nand c139_a;
    chku(c139_u, '1', "case 139 sfixed reduction nand 000000");
    -- case 140: unary nand sfixed "1UX0Z1" = '1'
    -- body :1727-1786 -> std_logic_1164-body "and" :509-516 .. "xnor" :569-576 (fold from the low index, init 1 for and/nand, 0 otherwise)
    c140_u := nand c140_a;
    chku(c140_u, '1', "case 140 sfixed reduction nand 1UX0Z1");
    -- case 141: unary nor sfixed "111111" = '0'
    -- body :1727-1786 -> std_logic_1164-body "and" :509-516 .. "xnor" :569-576 (fold from the low index, init 1 for and/nand, 0 otherwise)
    c141_u := nor c141_a;
    chku(c141_u, '0', "case 141 sfixed reduction nor 111111");
    -- case 142: unary nor sfixed "011010" = '0'
    -- body :1727-1786 -> std_logic_1164-body "and" :509-516 .. "xnor" :569-576 (fold from the low index, init 1 for and/nand, 0 otherwise)
    c142_u := nor c142_a;
    chku(c142_u, '0', "case 142 sfixed reduction nor 011010");
    -- case 143: unary nor sfixed "000000" = '1'
    -- body :1727-1786 -> std_logic_1164-body "and" :509-516 .. "xnor" :569-576 (fold from the low index, init 1 for and/nand, 0 otherwise)
    c143_u := nor c143_a;
    chku(c143_u, '1', "case 143 sfixed reduction nor 000000");
    -- case 144: unary nor sfixed "1UX0Z1" = '0'
    -- body :1727-1786 -> std_logic_1164-body "and" :509-516 .. "xnor" :569-576 (fold from the low index, init 1 for and/nand, 0 otherwise)
    c144_u := nor c144_a;
    chku(c144_u, '0', "case 144 sfixed reduction nor 1UX0Z1");
    -- case 145: unary xor sfixed "111111" = '0'
    -- body :1727-1786 -> std_logic_1164-body "and" :509-516 .. "xnor" :569-576 (fold from the low index, init 1 for and/nand, 0 otherwise)
    c145_u := xor c145_a;
    chku(c145_u, '0', "case 145 sfixed reduction xor 111111");
    -- case 146: unary xor sfixed "011010" = '1'
    -- body :1727-1786 -> std_logic_1164-body "and" :509-516 .. "xnor" :569-576 (fold from the low index, init 1 for and/nand, 0 otherwise)
    c146_u := xor c146_a;
    chku(c146_u, '1', "case 146 sfixed reduction xor 011010");
    -- case 147: unary xor sfixed "000000" = '0'
    -- body :1727-1786 -> std_logic_1164-body "and" :509-516 .. "xnor" :569-576 (fold from the low index, init 1 for and/nand, 0 otherwise)
    c147_u := xor c147_a;
    chku(c147_u, '0', "case 147 sfixed reduction xor 000000");
    -- case 148: unary xor sfixed "1UX0Z1" = 'U'
    -- body :1727-1786 -> std_logic_1164-body "and" :509-516 .. "xnor" :569-576 (fold from the low index, init 1 for and/nand, 0 otherwise)
    c148_u := xor c148_a;
    chku(c148_u, 'U', "case 148 sfixed reduction xor 1UX0Z1");
    -- case 149: unary xnor sfixed "111111" = '1'
    -- body :1727-1786 -> std_logic_1164-body "and" :509-516 .. "xnor" :569-576 (fold from the low index, init 1 for and/nand, 0 otherwise)
    c149_u := xnor c149_a;
    chku(c149_u, '1', "case 149 sfixed reduction xnor 111111");
    -- case 150: unary xnor sfixed "011010" = '0'
    -- body :1727-1786 -> std_logic_1164-body "and" :509-516 .. "xnor" :569-576 (fold from the low index, init 1 for and/nand, 0 otherwise)
    c150_u := xnor c150_a;
    chku(c150_u, '0', "case 150 sfixed reduction xnor 011010");
    -- case 151: unary xnor sfixed "000000" = '1'
    -- body :1727-1786 -> std_logic_1164-body "and" :509-516 .. "xnor" :569-576 (fold from the low index, init 1 for and/nand, 0 otherwise)
    c151_u := xnor c151_a;
    chku(c151_u, '1', "case 151 sfixed reduction xnor 000000");
    -- case 152: unary xnor sfixed "1UX0Z1" = 'U'
    -- body :1727-1786 -> std_logic_1164-body "and" :509-516 .. "xnor" :569-576 (fold from the low index, init 1 for and/nand, 0 otherwise)
    c152_u := xnor c152_a;
    chku(c152_u, 'U', "case 152 sfixed reduction xnor 1UX0Z1");
    if ok then
      report "PASS";
    end if;
    wait;
  end process;
end architecture;


-- ==== e2_audit_fixed_misc_13 ====
-- Package: IEEE.fixed_generic_pkg (via ieee.fixed_pkg), IEEE Std 1076-2019 G.4; audited against the vendored package body
-- (third_party/ieee-derived/2008/ieee/fixed_generic_pkg-body.vhdl). Family: the matching equality operators ?= and ?/=
-- (body :1788-1828, :1914-1954) with the numeric_std per-bit combination. The per-bit std_ulogic match table is the
-- ufixed operands only. IEEE 1076-2008 9.2.3 table. Expected values are derived from the cited text, never from fsim output.
library ieee;
use ieee.std_logic_1164.all;
use ieee.fixed_pkg.all;

entity e2_audit_fixed_misc_13 is
end entity;

architecture audit of e2_audit_fixed_misc_13 is
begin
  process
    variable ok : boolean := true;
    variable bv : boolean;
    constant c1_a : ufixed(3 downto -2) := "011010";
    constant c1_b : ufixed(3 downto -2) := "011010";
    variable c1_u : std_ulogic;
    constant c2_a : ufixed(3 downto -2) := "011010";
    constant c2_b : ufixed(3 downto -2) := "011010";
    variable c2_u : std_ulogic;
    constant c3_a : ufixed(3 downto -2) := "011010";
    constant c3_b : ufixed(3 downto -2) := "011011";
    variable c3_u : std_ulogic;
    constant c4_a : ufixed(3 downto -2) := "011010";
    constant c4_b : ufixed(3 downto -2) := "011011";
    variable c4_u : std_ulogic;
    constant c5_a : ufixed(3 downto -2) := "000100";
    constant c5_b : ufixed(0 downto 0) := "1";
    variable c5_u : std_ulogic;
    constant c6_a : ufixed(3 downto -2) := "000100";
    constant c6_b : ufixed(0 downto 0) := "1";
    variable c6_u : std_ulogic;
    constant c7_a : ufixed(3 downto -2) := "000100";
    constant c7_b : ufixed(0 downto 0) := "0";
    variable c7_u : std_ulogic;
    constant c8_a : ufixed(3 downto -2) := "000100";
    constant c8_b : ufixed(0 downto 0) := "0";
    variable c8_u : std_ulogic;
    constant c9_a : ufixed(3 downto -2) := "01X010";
    constant c9_b : ufixed(3 downto -2) := "011010";
    variable c9_u : std_ulogic;
    constant c10_a : ufixed(3 downto -2) := "01X010";
    constant c10_b : ufixed(3 downto -2) := "011010";
    variable c10_u : std_ulogic;
    constant c11_a : ufixed(3 downto -2) := "0U1010";
    constant c11_b : ufixed(3 downto -2) := "011010";
    variable c11_u : std_ulogic;
    constant c12_a : ufixed(3 downto -2) := "0U1010";
    constant c12_b : ufixed(3 downto -2) := "011010";
    variable c12_u : std_ulogic;
    constant c13_a : ufixed(3 downto -2) := "0Z1010";
    constant c13_b : ufixed(3 downto -2) := "0Z1010";
    variable c13_u : std_ulogic;
    constant c14_a : ufixed(3 downto -2) := "0Z1010";
    constant c14_b : ufixed(3 downto -2) := "0Z1010";
    variable c14_u : std_ulogic;
    constant c15_a : ufixed(3 downto -2) := "01LH10";
    constant c15_b : ufixed(3 downto -2) := "010110";
    variable c15_u : std_ulogic;
    constant c16_a : ufixed(3 downto -2) := "01LH10";
    constant c16_b : ufixed(3 downto -2) := "010110";
    variable c16_u : std_ulogic;
    constant c17_a : ufixed(3 downto -2) := "0-1010";
    constant c17_b : ufixed(3 downto -2) := "011010";
    variable c17_u : std_ulogic;
    constant c18_a : ufixed(3 downto -2) := "0-1010";
    constant c18_b : ufixed(3 downto -2) := "011010";
    variable c18_u : std_ulogic;
    constant c19_a : ufixed(3 downto -2) := "0-1010";
    constant c19_b : ufixed(3 downto -2) := "011011";
    variable c19_u : std_ulogic;
    constant c20_a : ufixed(3 downto -2) := "0-1010";
    constant c20_b : ufixed(3 downto -2) := "011011";
    variable c20_u : std_ulogic;
    constant c21_a : ufixed(3 downto -2) := "0X1010";
    constant c21_b : ufixed(3 downto -2) := "011011";
    variable c21_u : std_ulogic;
    constant c22_a : ufixed(3 downto -2) := "0X1010";
    constant c22_b : ufixed(3 downto -2) := "011011";
    variable c22_u : std_ulogic;
    constant c23_a : ufixed(3 downto -2) := "1X1010";
    constant c23_b : ufixed(3 downto -2) := "0X1010";
    variable c23_u : std_ulogic;
    constant c24_a : ufixed(3 downto -2) := "1X1010";
    constant c24_b : ufixed(3 downto -2) := "0X1010";
    variable c24_u : std_ulogic;
    constant c25_a : ufixed(3 downto -2) := "0U10X0";
    constant c25_b : ufixed(3 downto -2) := "011010";
    variable c25_u : std_ulogic;
    constant c26_a : ufixed(3 downto -2) := "0U10X0";
    constant c26_b : ufixed(3 downto -2) := "011010";
    variable c26_u : std_ulogic;
    constant c27_a : ufixed(3 downto -2) := "01101W";
    constant c27_b : ufixed(3 downto -2) := "011010";
    variable c27_u : std_ulogic;
    constant c28_a : ufixed(3 downto -2) := "01101W";
    constant c28_b : ufixed(3 downto -2) := "011010";
    variable c28_u : std_ulogic;
    constant c29_a : ufixed(3 downto 0) := "1111";
    constant c29_b : ufixed(7 downto 0) := "00001111";
    variable c29_u : std_ulogic;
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
    -- case 1: ufixed(3 downto -2)="011010" ?= ufixed(3 downto -2)="011010" = '1'
    -- body :1788-1828 (ufixed) / :1914-1954 (sfixed): resize to common range then numeric_std "?=" :2592-2625 / "?/=" :2687-2718 (per-bit match table, U returns U, X sticks)
    c1_u := c1_a ?= c1_b;
    chku(c1_u, '1', "case 1 ufixed equal same range ?=");
    -- case 2: ufixed(3 downto -2)="011010" ?/= ufixed(3 downto -2)="011010" = '0'
    -- body :1788-1828 (ufixed) / :1914-1954 (sfixed): resize to common range then numeric_std "?=" :2592-2625 / "?/=" :2687-2718 (per-bit match table, U returns U, X sticks)
    c2_u := c2_a ?/= c2_b;
    chku(c2_u, '0', "case 2 ufixed equal same range ?/=");
    -- case 3: ufixed(3 downto -2)="011010" ?= ufixed(3 downto -2)="011011" = '0'
    -- body :1788-1828 (ufixed) / :1914-1954 (sfixed): resize to common range then numeric_std "?=" :2592-2625 / "?/=" :2687-2718 (per-bit match table, U returns U, X sticks)
    c3_u := c3_a ?= c3_b;
    chku(c3_u, '0', "case 3 ufixed differ in the last bit ?=");
    -- case 4: ufixed(3 downto -2)="011010" ?/= ufixed(3 downto -2)="011011" = '1'
    -- body :1788-1828 (ufixed) / :1914-1954 (sfixed): resize to common range then numeric_std "?=" :2592-2625 / "?/=" :2687-2718 (per-bit match table, U returns U, X sticks)
    c4_u := c4_a ?/= c4_b;
    chku(c4_u, '1', "case 4 ufixed differ in the last bit ?/=");
    -- case 5: ufixed(3 downto -2)="000100" ?= ufixed(0 downto 0)="1" = '1'
    -- body :1788-1828 (ufixed) / :1914-1954 (sfixed): resize to common range then numeric_std "?=" :2592-2625 / "?/=" :2687-2718 (per-bit match table, U returns U, X sticks)
    c5_u := c5_a ?= c5_b;
    chku(c5_u, '1', "case 5 ufixed equal different ranges ?=");
    -- case 6: ufixed(3 downto -2)="000100" ?/= ufixed(0 downto 0)="1" = '0'
    -- body :1788-1828 (ufixed) / :1914-1954 (sfixed): resize to common range then numeric_std "?=" :2592-2625 / "?/=" :2687-2718 (per-bit match table, U returns U, X sticks)
    c6_u := c6_a ?/= c6_b;
    chku(c6_u, '0', "case 6 ufixed equal different ranges ?/=");
    -- case 7: ufixed(3 downto -2)="000100" ?= ufixed(0 downto 0)="0" = '0'
    -- body :1788-1828 (ufixed) / :1914-1954 (sfixed): resize to common range then numeric_std "?=" :2592-2625 / "?/=" :2687-2718 (per-bit match table, U returns U, X sticks)
    c7_u := c7_a ?= c7_b;
    chku(c7_u, '0', "case 7 ufixed different ranges differ ?=");
    -- case 8: ufixed(3 downto -2)="000100" ?/= ufixed(0 downto 0)="0" = '1'
    -- body :1788-1828 (ufixed) / :1914-1954 (sfixed): resize to common range then numeric_std "?=" :2592-2625 / "?/=" :2687-2718 (per-bit match table, U returns U, X sticks)
    c8_u := c8_a ?/= c8_b;
    chku(c8_u, '1', "case 8 ufixed different ranges differ ?/=");
    -- case 9: ufixed(3 downto -2)="01X010" ?= ufixed(3 downto -2)="011010" = 'X'
    -- body :1788-1828 (ufixed) / :1914-1954 (sfixed): resize to common range then numeric_std "?=" :2592-2625 / "?/=" :2687-2718 (per-bit match table, U returns U, X sticks)
    c9_u := c9_a ?= c9_b;
    chku(c9_u, 'X', "case 9 ufixed X in one operand ?=");
    -- case 10: ufixed(3 downto -2)="01X010" ?/= ufixed(3 downto -2)="011010" = 'X'
    -- body :1788-1828 (ufixed) / :1914-1954 (sfixed): resize to common range then numeric_std "?=" :2592-2625 / "?/=" :2687-2718 (per-bit match table, U returns U, X sticks)
    c10_u := c10_a ?/= c10_b;
    chku(c10_u, 'X', "case 10 ufixed X in one operand ?/=");
    -- case 11: ufixed(3 downto -2)="0U1010" ?= ufixed(3 downto -2)="011010" = 'U'
    -- body :1788-1828 (ufixed) / :1914-1954 (sfixed): resize to common range then numeric_std "?=" :2592-2625 / "?/=" :2687-2718 (per-bit match table, U returns U, X sticks)
    c11_u := c11_a ?= c11_b;
    chku(c11_u, 'U', "case 11 ufixed U in one operand ?=");
    -- case 12: ufixed(3 downto -2)="0U1010" ?/= ufixed(3 downto -2)="011010" = 'U'
    -- body :1788-1828 (ufixed) / :1914-1954 (sfixed): resize to common range then numeric_std "?=" :2592-2625 / "?/=" :2687-2718 (per-bit match table, U returns U, X sticks)
    c12_u := c12_a ?/= c12_b;
    chku(c12_u, 'U', "case 12 ufixed U in one operand ?/=");
    -- case 13: ufixed(3 downto -2)="0Z1010" ?= ufixed(3 downto -2)="0Z1010" = 'X'
    -- body :1788-1828 (ufixed) / :1914-1954 (sfixed): resize to common range then numeric_std "?=" :2592-2625 / "?/=" :2687-2718 (per-bit match table, U returns U, X sticks)
    c13_u := c13_a ?= c13_b;
    chku(c13_u, 'X', "case 13 ufixed Z both sides ?=");
    -- case 14: ufixed(3 downto -2)="0Z1010" ?/= ufixed(3 downto -2)="0Z1010" = 'X'
    -- body :1788-1828 (ufixed) / :1914-1954 (sfixed): resize to common range then numeric_std "?=" :2592-2625 / "?/=" :2687-2718 (per-bit match table, U returns U, X sticks)
    c14_u := c14_a ?/= c14_b;
    chku(c14_u, 'X', "case 14 ufixed Z both sides ?/=");
    -- case 15: ufixed(3 downto -2)="01LH10" ?= ufixed(3 downto -2)="010110" = '1'
    -- body :1788-1828 (ufixed) / :1914-1954 (sfixed): resize to common range then numeric_std "?=" :2592-2625 / "?/=" :2687-2718 (per-bit match table, U returns U, X sticks)
    c15_u := c15_a ?= c15_b;
    chku(c15_u, '1', "case 15 ufixed L H match 0 1 ?=");
    -- case 16: ufixed(3 downto -2)="01LH10" ?/= ufixed(3 downto -2)="010110" = '0'
    -- body :1788-1828 (ufixed) / :1914-1954 (sfixed): resize to common range then numeric_std "?=" :2592-2625 / "?/=" :2687-2718 (per-bit match table, U returns U, X sticks)
    c16_u := c16_a ?/= c16_b;
    chku(c16_u, '0', "case 16 ufixed L H match 0 1 ?/=");
    -- case 17: ufixed(3 downto -2)="0-1010" ?= ufixed(3 downto -2)="011010" = '1'
    -- body :1788-1828 (ufixed) / :1914-1954 (sfixed): resize to common range then numeric_std "?=" :2592-2625 / "?/=" :2687-2718 (per-bit match table, U returns U, X sticks)
    c17_u := c17_a ?= c17_b;
    chku(c17_u, '1', "case 17 ufixed dash matches anything ?=");
    -- case 18: ufixed(3 downto -2)="0-1010" ?/= ufixed(3 downto -2)="011010" = '0'
    -- body :1788-1828 (ufixed) / :1914-1954 (sfixed): resize to common range then numeric_std "?=" :2592-2625 / "?/=" :2687-2718 (per-bit match table, U returns U, X sticks)
    c18_u := c18_a ?/= c18_b;
    chku(c18_u, '0', "case 18 ufixed dash matches anything ?/=");
    -- case 19: ufixed(3 downto -2)="0-1010" ?= ufixed(3 downto -2)="011011" = '0'
    -- body :1788-1828 (ufixed) / :1914-1954 (sfixed): resize to common range then numeric_std "?=" :2592-2625 / "?/=" :2687-2718 (per-bit match table, U returns U, X sticks)
    c19_u := c19_a ?= c19_b;
    chku(c19_u, '0', "case 19 ufixed dash and a differing bit ?=");
    -- case 20: ufixed(3 downto -2)="0-1010" ?/= ufixed(3 downto -2)="011011" = '1'
    -- body :1788-1828 (ufixed) / :1914-1954 (sfixed): resize to common range then numeric_std "?=" :2592-2625 / "?/=" :2687-2718 (per-bit match table, U returns U, X sticks)
    c20_u := c20_a ?/= c20_b;
    chku(c20_u, '1', "case 20 ufixed dash and a differing bit ?/=");
    -- case 21: ufixed(3 downto -2)="0X1010" ?= ufixed(3 downto -2)="011011" = 'X'
    -- body :1788-1828 (ufixed) / :1914-1954 (sfixed): resize to common range then numeric_std "?=" :2592-2625 / "?/=" :2687-2718 (per-bit match table, U returns U, X sticks)
    c21_u := c21_a ?= c21_b;
    chku(c21_u, 'X', "case 21 ufixed X above a differing bit gives X ?=");
    -- case 22: ufixed(3 downto -2)="0X1010" ?/= ufixed(3 downto -2)="011011" = 'X'
    -- body :1788-1828 (ufixed) / :1914-1954 (sfixed): resize to common range then numeric_std "?=" :2592-2625 / "?/=" :2687-2718 (per-bit match table, U returns U, X sticks)
    c22_u := c22_a ?/= c22_b;
    chku(c22_u, 'X', "case 22 ufixed X above a differing bit gives X ?/=");
    -- case 23: ufixed(3 downto -2)="1X1010" ?= ufixed(3 downto -2)="0X1010" = 'X'
    -- body :1788-1828 (ufixed) / :1914-1954 (sfixed): resize to common range then numeric_std "?=" :2592-2625 / "?/=" :2687-2718 (per-bit match table, U returns U, X sticks)
    c23_u := c23_a ?= c23_b;
    chku(c23_u, 'X', "case 23 ufixed differing bit above X gives X ?=");
    -- case 24: ufixed(3 downto -2)="1X1010" ?/= ufixed(3 downto -2)="0X1010" = 'X'
    -- body :1788-1828 (ufixed) / :1914-1954 (sfixed): resize to common range then numeric_std "?=" :2592-2625 / "?/=" :2687-2718 (per-bit match table, U returns U, X sticks)
    c24_u := c24_a ?/= c24_b;
    chku(c24_u, 'X', "case 24 ufixed differing bit above X gives X ?/=");
    -- case 25: ufixed(3 downto -2)="0U10X0" ?= ufixed(3 downto -2)="011010" = 'U'
    -- body :1788-1828 (ufixed) / :1914-1954 (sfixed): resize to common range then numeric_std "?=" :2592-2625 / "?/=" :2687-2718 (per-bit match table, U returns U, X sticks)
    c25_u := c25_a ?= c25_b;
    chku(c25_u, 'U', "case 25 ufixed U above X gives U ?=");
    -- case 26: ufixed(3 downto -2)="0U10X0" ?/= ufixed(3 downto -2)="011010" = 'U'
    -- body :1788-1828 (ufixed) / :1914-1954 (sfixed): resize to common range then numeric_std "?=" :2592-2625 / "?/=" :2687-2718 (per-bit match table, U returns U, X sticks)
    c26_u := c26_a ?/= c26_b;
    chku(c26_u, 'U', "case 26 ufixed U above X gives U ?/=");
    -- case 27: ufixed(3 downto -2)="01101W" ?= ufixed(3 downto -2)="011010" = 'X'
    -- body :1788-1828 (ufixed) / :1914-1954 (sfixed): resize to common range then numeric_std "?=" :2592-2625 / "?/=" :2687-2718 (per-bit match table, U returns U, X sticks)
    c27_u := c27_a ?= c27_b;
    chku(c27_u, 'X', "case 27 ufixed W in the low bit ?=");
    -- case 28: ufixed(3 downto -2)="01101W" ?/= ufixed(3 downto -2)="011010" = 'X'
    -- body :1788-1828 (ufixed) / :1914-1954 (sfixed): resize to common range then numeric_std "?=" :2592-2625 / "?/=" :2687-2718 (per-bit match table, U returns U, X sticks)
    c28_u := c28_a ?/= c28_b;
    chku(c28_u, 'X', "case 28 ufixed W in the low bit ?/=");
    -- case 29: ufixed(3 downto 0)="1111" ?= ufixed(7 downto 0)="00001111" = '1'
    -- body :1788-1828 (ufixed) / :1914-1954 (sfixed): resize to common range then numeric_std "?=" :2592-2625 / "?/=" :2687-2718 (per-bit match table, U returns U, X sticks)
    c29_u := c29_a ?= c29_b;
    chku(c29_u, '1', "case 29 ufixed zero extension 15 vs 15 ?=");
    if ok then
      report "PASS";
    end if;
    wait;
  end process;
end architecture;


-- ==== e2_audit_fixed_misc_15 ====
-- Package: IEEE.fixed_generic_pkg (via ieee.fixed_pkg), IEEE Std 1076-2019 G.4; audited against the vendored package body
-- (third_party/ieee-derived/2008/ieee/fixed_generic_pkg-body.vhdl). Family: the matching equality operators ?= and ?/=
-- (body :1788-1828, :1914-1954) with the numeric_std per-bit combination. The per-bit std_ulogic match table is the
-- sfixed operands only. IEEE 1076-2008 9.2.3 table. Expected values are derived from the cited text, never from fsim output.
library ieee;
use ieee.std_logic_1164.all;
use ieee.fixed_pkg.all;

entity e2_audit_fixed_misc_15 is
end entity;

architecture audit of e2_audit_fixed_misc_15 is
begin
  process
    variable ok : boolean := true;
    variable bv : boolean;
    constant c30_a : sfixed(3 downto -2) := "011010";
    constant c30_b : sfixed(3 downto -2) := "011010";
    variable c30_u : std_ulogic;
    constant c31_a : sfixed(3 downto -2) := "011010";
    constant c31_b : sfixed(3 downto -2) := "011010";
    variable c31_u : std_ulogic;
    constant c32_a : sfixed(3 downto -2) := "011010";
    constant c32_b : sfixed(3 downto -2) := "011011";
    variable c32_u : std_ulogic;
    constant c33_a : sfixed(3 downto -2) := "011010";
    constant c33_b : sfixed(3 downto -2) := "011011";
    variable c33_u : std_ulogic;
    constant c34_a : sfixed(3 downto -2) := "111100";
    constant c34_b : sfixed(0 downto 0) := "1";
    variable c34_u : std_ulogic;
    constant c35_a : sfixed(3 downto -2) := "111100";
    constant c35_b : sfixed(0 downto 0) := "1";
    variable c35_u : std_ulogic;
    constant c36_a : sfixed(3 downto -2) := "000100";
    constant c36_b : sfixed(0 downto 0) := "0";
    variable c36_u : std_ulogic;
    constant c37_a : sfixed(3 downto -2) := "000100";
    constant c37_b : sfixed(0 downto 0) := "0";
    variable c37_u : std_ulogic;
    constant c38_a : sfixed(3 downto -2) := "01X010";
    constant c38_b : sfixed(3 downto -2) := "011010";
    variable c38_u : std_ulogic;
    constant c39_a : sfixed(3 downto -2) := "01X010";
    constant c39_b : sfixed(3 downto -2) := "011010";
    variable c39_u : std_ulogic;
    constant c40_a : sfixed(3 downto -2) := "0U1010";
    constant c40_b : sfixed(3 downto -2) := "011010";
    variable c40_u : std_ulogic;
    constant c41_a : sfixed(3 downto -2) := "0U1010";
    constant c41_b : sfixed(3 downto -2) := "011010";
    variable c41_u : std_ulogic;
    constant c42_a : sfixed(3 downto -2) := "0Z1010";
    constant c42_b : sfixed(3 downto -2) := "0Z1010";
    variable c42_u : std_ulogic;
    constant c43_a : sfixed(3 downto -2) := "0Z1010";
    constant c43_b : sfixed(3 downto -2) := "0Z1010";
    variable c43_u : std_ulogic;
    constant c44_a : sfixed(3 downto -2) := "01LH10";
    constant c44_b : sfixed(3 downto -2) := "010110";
    variable c44_u : std_ulogic;
    constant c45_a : sfixed(3 downto -2) := "01LH10";
    constant c45_b : sfixed(3 downto -2) := "010110";
    variable c45_u : std_ulogic;
    constant c46_a : sfixed(3 downto -2) := "0-1010";
    constant c46_b : sfixed(3 downto -2) := "011010";
    variable c46_u : std_ulogic;
    constant c47_a : sfixed(3 downto -2) := "0-1010";
    constant c47_b : sfixed(3 downto -2) := "011010";
    variable c47_u : std_ulogic;
    constant c48_a : sfixed(3 downto -2) := "0-1010";
    constant c48_b : sfixed(3 downto -2) := "011011";
    variable c48_u : std_ulogic;
    constant c49_a : sfixed(3 downto -2) := "0-1010";
    constant c49_b : sfixed(3 downto -2) := "011011";
    variable c49_u : std_ulogic;
    constant c50_a : sfixed(3 downto -2) := "0X1010";
    constant c50_b : sfixed(3 downto -2) := "011011";
    variable c50_u : std_ulogic;
    constant c51_a : sfixed(3 downto -2) := "0X1010";
    constant c51_b : sfixed(3 downto -2) := "011011";
    variable c51_u : std_ulogic;
    constant c52_a : sfixed(3 downto -2) := "1X1010";
    constant c52_b : sfixed(3 downto -2) := "0X1010";
    variable c52_u : std_ulogic;
    constant c53_a : sfixed(3 downto -2) := "1X1010";
    constant c53_b : sfixed(3 downto -2) := "0X1010";
    variable c53_u : std_ulogic;
    constant c54_a : sfixed(3 downto -2) := "0U10X0";
    constant c54_b : sfixed(3 downto -2) := "011010";
    variable c54_u : std_ulogic;
    constant c55_a : sfixed(3 downto -2) := "0U10X0";
    constant c55_b : sfixed(3 downto -2) := "011010";
    variable c55_u : std_ulogic;
    constant c56_a : sfixed(3 downto -2) := "01101W";
    constant c56_b : sfixed(3 downto -2) := "011010";
    variable c56_u : std_ulogic;
    constant c57_a : sfixed(3 downto -2) := "01101W";
    constant c57_b : sfixed(3 downto -2) := "011010";
    variable c57_u : std_ulogic;
    constant c58_a : sfixed(3 downto 0) := "1111";
    constant c58_b : sfixed(7 downto 0) := "11111111";
    variable c58_u : std_ulogic;
    constant c59_a : sfixed(3 downto 0) := "1111";
    constant c59_b : sfixed(7 downto 0) := "00001111";
    variable c59_u : std_ulogic;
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
    -- case 30: sfixed(3 downto -2)="011010" ?= sfixed(3 downto -2)="011010" = '1'
    -- body :1788-1828 (ufixed) / :1914-1954 (sfixed): resize to common range then numeric_std "?=" :2592-2625 / "?/=" :2687-2718 (per-bit match table, U returns U, X sticks)
    c30_u := c30_a ?= c30_b;
    chku(c30_u, '1', "case 30 sfixed equal same range ?=");
    -- case 31: sfixed(3 downto -2)="011010" ?/= sfixed(3 downto -2)="011010" = '0'
    -- body :1788-1828 (ufixed) / :1914-1954 (sfixed): resize to common range then numeric_std "?=" :2592-2625 / "?/=" :2687-2718 (per-bit match table, U returns U, X sticks)
    c31_u := c31_a ?/= c31_b;
    chku(c31_u, '0', "case 31 sfixed equal same range ?/=");
    -- case 32: sfixed(3 downto -2)="011010" ?= sfixed(3 downto -2)="011011" = '0'
    -- body :1788-1828 (ufixed) / :1914-1954 (sfixed): resize to common range then numeric_std "?=" :2592-2625 / "?/=" :2687-2718 (per-bit match table, U returns U, X sticks)
    c32_u := c32_a ?= c32_b;
    chku(c32_u, '0', "case 32 sfixed differ in the last bit ?=");
    -- case 33: sfixed(3 downto -2)="011010" ?/= sfixed(3 downto -2)="011011" = '1'
    -- body :1788-1828 (ufixed) / :1914-1954 (sfixed): resize to common range then numeric_std "?=" :2592-2625 / "?/=" :2687-2718 (per-bit match table, U returns U, X sticks)
    c33_u := c33_a ?/= c33_b;
    chku(c33_u, '1', "case 33 sfixed differ in the last bit ?/=");
    -- case 34: sfixed(3 downto -2)="111100" ?= sfixed(0 downto 0)="1" = '1'
    -- body :1788-1828 (ufixed) / :1914-1954 (sfixed): resize to common range then numeric_std "?=" :2592-2625 / "?/=" :2687-2718 (per-bit match table, U returns U, X sticks)
    c34_u := c34_a ?= c34_b;
    chku(c34_u, '1', "case 34 sfixed equal different ranges ?=");
    -- case 35: sfixed(3 downto -2)="111100" ?/= sfixed(0 downto 0)="1" = '0'
    -- body :1788-1828 (ufixed) / :1914-1954 (sfixed): resize to common range then numeric_std "?=" :2592-2625 / "?/=" :2687-2718 (per-bit match table, U returns U, X sticks)
    c35_u := c35_a ?/= c35_b;
    chku(c35_u, '0', "case 35 sfixed equal different ranges ?/=");
    -- case 36: sfixed(3 downto -2)="000100" ?= sfixed(0 downto 0)="0" = '0'
    -- body :1788-1828 (ufixed) / :1914-1954 (sfixed): resize to common range then numeric_std "?=" :2592-2625 / "?/=" :2687-2718 (per-bit match table, U returns U, X sticks)
    c36_u := c36_a ?= c36_b;
    chku(c36_u, '0', "case 36 sfixed different ranges differ ?=");
    -- case 37: sfixed(3 downto -2)="000100" ?/= sfixed(0 downto 0)="0" = '1'
    -- body :1788-1828 (ufixed) / :1914-1954 (sfixed): resize to common range then numeric_std "?=" :2592-2625 / "?/=" :2687-2718 (per-bit match table, U returns U, X sticks)
    c37_u := c37_a ?/= c37_b;
    chku(c37_u, '1', "case 37 sfixed different ranges differ ?/=");
    -- case 38: sfixed(3 downto -2)="01X010" ?= sfixed(3 downto -2)="011010" = 'X'
    -- body :1788-1828 (ufixed) / :1914-1954 (sfixed): resize to common range then numeric_std "?=" :2592-2625 / "?/=" :2687-2718 (per-bit match table, U returns U, X sticks)
    c38_u := c38_a ?= c38_b;
    chku(c38_u, 'X', "case 38 sfixed X in one operand ?=");
    -- case 39: sfixed(3 downto -2)="01X010" ?/= sfixed(3 downto -2)="011010" = 'X'
    -- body :1788-1828 (ufixed) / :1914-1954 (sfixed): resize to common range then numeric_std "?=" :2592-2625 / "?/=" :2687-2718 (per-bit match table, U returns U, X sticks)
    c39_u := c39_a ?/= c39_b;
    chku(c39_u, 'X', "case 39 sfixed X in one operand ?/=");
    -- case 40: sfixed(3 downto -2)="0U1010" ?= sfixed(3 downto -2)="011010" = 'U'
    -- body :1788-1828 (ufixed) / :1914-1954 (sfixed): resize to common range then numeric_std "?=" :2592-2625 / "?/=" :2687-2718 (per-bit match table, U returns U, X sticks)
    c40_u := c40_a ?= c40_b;
    chku(c40_u, 'U', "case 40 sfixed U in one operand ?=");
    -- case 41: sfixed(3 downto -2)="0U1010" ?/= sfixed(3 downto -2)="011010" = 'U'
    -- body :1788-1828 (ufixed) / :1914-1954 (sfixed): resize to common range then numeric_std "?=" :2592-2625 / "?/=" :2687-2718 (per-bit match table, U returns U, X sticks)
    c41_u := c41_a ?/= c41_b;
    chku(c41_u, 'U', "case 41 sfixed U in one operand ?/=");
    -- case 42: sfixed(3 downto -2)="0Z1010" ?= sfixed(3 downto -2)="0Z1010" = 'X'
    -- body :1788-1828 (ufixed) / :1914-1954 (sfixed): resize to common range then numeric_std "?=" :2592-2625 / "?/=" :2687-2718 (per-bit match table, U returns U, X sticks)
    c42_u := c42_a ?= c42_b;
    chku(c42_u, 'X', "case 42 sfixed Z both sides ?=");
    -- case 43: sfixed(3 downto -2)="0Z1010" ?/= sfixed(3 downto -2)="0Z1010" = 'X'
    -- body :1788-1828 (ufixed) / :1914-1954 (sfixed): resize to common range then numeric_std "?=" :2592-2625 / "?/=" :2687-2718 (per-bit match table, U returns U, X sticks)
    c43_u := c43_a ?/= c43_b;
    chku(c43_u, 'X', "case 43 sfixed Z both sides ?/=");
    -- case 44: sfixed(3 downto -2)="01LH10" ?= sfixed(3 downto -2)="010110" = '1'
    -- body :1788-1828 (ufixed) / :1914-1954 (sfixed): resize to common range then numeric_std "?=" :2592-2625 / "?/=" :2687-2718 (per-bit match table, U returns U, X sticks)
    c44_u := c44_a ?= c44_b;
    chku(c44_u, '1', "case 44 sfixed L H match 0 1 ?=");
    -- case 45: sfixed(3 downto -2)="01LH10" ?/= sfixed(3 downto -2)="010110" = '0'
    -- body :1788-1828 (ufixed) / :1914-1954 (sfixed): resize to common range then numeric_std "?=" :2592-2625 / "?/=" :2687-2718 (per-bit match table, U returns U, X sticks)
    c45_u := c45_a ?/= c45_b;
    chku(c45_u, '0', "case 45 sfixed L H match 0 1 ?/=");
    -- case 46: sfixed(3 downto -2)="0-1010" ?= sfixed(3 downto -2)="011010" = '1'
    -- body :1788-1828 (ufixed) / :1914-1954 (sfixed): resize to common range then numeric_std "?=" :2592-2625 / "?/=" :2687-2718 (per-bit match table, U returns U, X sticks)
    c46_u := c46_a ?= c46_b;
    chku(c46_u, '1', "case 46 sfixed dash matches anything ?=");
    -- case 47: sfixed(3 downto -2)="0-1010" ?/= sfixed(3 downto -2)="011010" = '0'
    -- body :1788-1828 (ufixed) / :1914-1954 (sfixed): resize to common range then numeric_std "?=" :2592-2625 / "?/=" :2687-2718 (per-bit match table, U returns U, X sticks)
    c47_u := c47_a ?/= c47_b;
    chku(c47_u, '0', "case 47 sfixed dash matches anything ?/=");
    -- case 48: sfixed(3 downto -2)="0-1010" ?= sfixed(3 downto -2)="011011" = '0'
    -- body :1788-1828 (ufixed) / :1914-1954 (sfixed): resize to common range then numeric_std "?=" :2592-2625 / "?/=" :2687-2718 (per-bit match table, U returns U, X sticks)
    c48_u := c48_a ?= c48_b;
    chku(c48_u, '0', "case 48 sfixed dash and a differing bit ?=");
    -- case 49: sfixed(3 downto -2)="0-1010" ?/= sfixed(3 downto -2)="011011" = '1'
    -- body :1788-1828 (ufixed) / :1914-1954 (sfixed): resize to common range then numeric_std "?=" :2592-2625 / "?/=" :2687-2718 (per-bit match table, U returns U, X sticks)
    c49_u := c49_a ?/= c49_b;
    chku(c49_u, '1', "case 49 sfixed dash and a differing bit ?/=");
    -- case 50: sfixed(3 downto -2)="0X1010" ?= sfixed(3 downto -2)="011011" = 'X'
    -- body :1788-1828 (ufixed) / :1914-1954 (sfixed): resize to common range then numeric_std "?=" :2592-2625 / "?/=" :2687-2718 (per-bit match table, U returns U, X sticks)
    c50_u := c50_a ?= c50_b;
    chku(c50_u, 'X', "case 50 sfixed X above a differing bit gives X ?=");
    -- case 51: sfixed(3 downto -2)="0X1010" ?/= sfixed(3 downto -2)="011011" = 'X'
    -- body :1788-1828 (ufixed) / :1914-1954 (sfixed): resize to common range then numeric_std "?=" :2592-2625 / "?/=" :2687-2718 (per-bit match table, U returns U, X sticks)
    c51_u := c51_a ?/= c51_b;
    chku(c51_u, 'X', "case 51 sfixed X above a differing bit gives X ?/=");
    -- case 52: sfixed(3 downto -2)="1X1010" ?= sfixed(3 downto -2)="0X1010" = 'X'
    -- body :1788-1828 (ufixed) / :1914-1954 (sfixed): resize to common range then numeric_std "?=" :2592-2625 / "?/=" :2687-2718 (per-bit match table, U returns U, X sticks)
    c52_u := c52_a ?= c52_b;
    chku(c52_u, 'X', "case 52 sfixed differing bit above X gives X ?=");
    -- case 53: sfixed(3 downto -2)="1X1010" ?/= sfixed(3 downto -2)="0X1010" = 'X'
    -- body :1788-1828 (ufixed) / :1914-1954 (sfixed): resize to common range then numeric_std "?=" :2592-2625 / "?/=" :2687-2718 (per-bit match table, U returns U, X sticks)
    c53_u := c53_a ?/= c53_b;
    chku(c53_u, 'X', "case 53 sfixed differing bit above X gives X ?/=");
    -- case 54: sfixed(3 downto -2)="0U10X0" ?= sfixed(3 downto -2)="011010" = 'U'
    -- body :1788-1828 (ufixed) / :1914-1954 (sfixed): resize to common range then numeric_std "?=" :2592-2625 / "?/=" :2687-2718 (per-bit match table, U returns U, X sticks)
    c54_u := c54_a ?= c54_b;
    chku(c54_u, 'U', "case 54 sfixed U above X gives U ?=");
    -- case 55: sfixed(3 downto -2)="0U10X0" ?/= sfixed(3 downto -2)="011010" = 'U'
    -- body :1788-1828 (ufixed) / :1914-1954 (sfixed): resize to common range then numeric_std "?=" :2592-2625 / "?/=" :2687-2718 (per-bit match table, U returns U, X sticks)
    c55_u := c55_a ?/= c55_b;
    chku(c55_u, 'U', "case 55 sfixed U above X gives U ?/=");
    -- case 56: sfixed(3 downto -2)="01101W" ?= sfixed(3 downto -2)="011010" = 'X'
    -- body :1788-1828 (ufixed) / :1914-1954 (sfixed): resize to common range then numeric_std "?=" :2592-2625 / "?/=" :2687-2718 (per-bit match table, U returns U, X sticks)
    c56_u := c56_a ?= c56_b;
    chku(c56_u, 'X', "case 56 sfixed W in the low bit ?=");
    -- case 57: sfixed(3 downto -2)="01101W" ?/= sfixed(3 downto -2)="011010" = 'X'
    -- body :1788-1828 (ufixed) / :1914-1954 (sfixed): resize to common range then numeric_std "?=" :2592-2625 / "?/=" :2687-2718 (per-bit match table, U returns U, X sticks)
    c57_u := c57_a ?/= c57_b;
    chku(c57_u, 'X', "case 57 sfixed W in the low bit ?/=");
    -- case 58: sfixed(3 downto 0)="1111" ?= sfixed(7 downto 0)="11111111" = '1'
    -- body :1788-1828 (ufixed) / :1914-1954 (sfixed): resize to common range then numeric_std "?=" :2592-2625 / "?/=" :2687-2718 (per-bit match table, U returns U, X sticks); sfixed resize sign-extends
    c58_u := c58_a ?= c58_b;
    chku(c58_u, '1', "case 58 sfixed sign extension -1 vs -1 ?=");
    -- case 59: sfixed(3 downto 0)="1111" ?= sfixed(7 downto 0)="00001111" = '0'
    -- body :1788-1828 (ufixed) / :1914-1954 (sfixed): resize to common range then numeric_std "?=" :2592-2625 / "?/=" :2687-2718 (per-bit match table, U returns U, X sticks); sfixed -1 /= 15
    c59_u := c59_a ?= c59_b;
    chku(c59_u, '0', "case 59 sfixed sign extension -1 vs 15 ?=");
    if ok then
      report "PASS";
    end if;
    wait;
  end process;
end architecture;


-- ==== e2_audit_fixed_misc_17 ====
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


-- ==== e2_audit_fixed_misc_18 ====
-- Package: IEEE.fixed_generic_pkg (via ieee.fixed_pkg), IEEE Std 1076-2019 G.4; audited against the vendored package body
-- (third_party/ieee-derived/2008/ieee/fixed_generic_pkg-body.vhdl). Family: the matching comparison operators ?= ?/= ?< ?<= ?> ?>=
-- with an INTEGER, NATURAL or REAL operand (body :4150-5002: l OP to_ufixed/to_sfixed (r, l%high, l%low)). Expected values are
-- derived from the body text cited at each check, never from fsim output.
library ieee;
use ieee.std_logic_1164.all;
use ieee.fixed_pkg.all;

entity e2_audit_fixed_misc_18 is
end entity;

architecture audit of e2_audit_fixed_misc_18 is
begin
  process
    variable ok : boolean := true;
    variable bv : boolean;
    constant c58_a : sfixed(3 downto -2) := "110100";
    variable c58_u : std_ulogic;
    constant c59_a : sfixed(3 downto -2) := "110100";
    variable c59_u : std_ulogic;
    constant c60_a : sfixed(3 downto -2) := "110100";
    variable c60_u : std_ulogic;
    constant c61_a : sfixed(1 downto -2) := "0111";
    variable c61_u : std_ulogic;
    constant c62_a : sfixed(1 downto -2) := "0111";
    variable c62_u : std_ulogic;
    constant c63_a : sfixed(1 downto -2) := "0111";
    variable c63_u : std_ulogic;
    constant c64_a : sfixed(1 downto -2) := "0111";
    variable c64_u : std_ulogic;
    constant c65_a : sfixed(1 downto -2) := "0111";
    variable c65_u : std_ulogic;
    constant c66_a : sfixed(1 downto -2) := "0111";
    variable c66_u : std_ulogic;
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
    -- case 58: (-0.5) ?<= a with sfixed(3 downto -2)="110100" = -3 and the other operand = -1/2 -> '0'
    -- body :4941-5002 l OP to_sfixed(r, l%high, l%low) (the numeric_std/fixed operator of the cited family; to_sfixed(-0.5,3,-2) exact, real on the left)
    c58_u := (-0.5) ?<= c58_a;
    chku(c58_u, '0', "case 58 sfixed (-0.5) ?<= a");
    -- case 59: (-0.5) ?> a with sfixed(3 downto -2)="110100" = -3 and the other operand = -1/2 -> '1'
    -- body :4941-5002 l OP to_sfixed(r, l%high, l%low) (the numeric_std/fixed operator of the cited family; to_sfixed(-0.5,3,-2) exact, real on the left)
    c59_u := (-0.5) ?> c59_a;
    chku(c59_u, '1', "case 59 sfixed (-0.5) ?> a");
    -- case 60: (-0.5) ?>= a with sfixed(3 downto -2)="110100" = -3 and the other operand = -1/2 -> '1'
    -- body :4941-5002 l OP to_sfixed(r, l%high, l%low) (the numeric_std/fixed operator of the cited family; to_sfixed(-0.5,3,-2) exact, real on the left)
    c60_u := (-0.5) ?>= c60_a;
    chku(c60_u, '1', "case 60 sfixed (-0.5) ?>= a");
    -- case 61: a ?= 5 with sfixed(1 downto -2)="0111" = 7/4 and the other operand = 7/4 -> '1'
    -- body :4602-4663 l OP to_sfixed(r, l%high, l%low) (the numeric_std/fixed operator of the cited family; to_sfixed(5,1,-2) saturates to 1.75 (:2548-2563))
    c61_u := c61_a ?= 5;
    chku(c61_u, '1', "case 61 sfixed a ?= 5");
    -- case 62: a ?/= 5 with sfixed(1 downto -2)="0111" = 7/4 and the other operand = 7/4 -> '0'
    -- body :4602-4663 l OP to_sfixed(r, l%high, l%low) (the numeric_std/fixed operator of the cited family; to_sfixed(5,1,-2) saturates to 1.75 (:2548-2563))
    c62_u := c62_a ?/= 5;
    chku(c62_u, '0', "case 62 sfixed a ?/= 5");
    -- case 63: a ?< 5 with sfixed(1 downto -2)="0111" = 7/4 and the other operand = 7/4 -> '0'
    -- body :4602-4663 l OP to_sfixed(r, l%high, l%low) (the numeric_std/fixed operator of the cited family; to_sfixed(5,1,-2) saturates to 1.75 (:2548-2563))
    c63_u := c63_a ?< 5;
    chku(c63_u, '0', "case 63 sfixed a ?< 5");
    -- case 64: a ?<= 5 with sfixed(1 downto -2)="0111" = 7/4 and the other operand = 7/4 -> '1'
    -- body :4602-4663 l OP to_sfixed(r, l%high, l%low) (the numeric_std/fixed operator of the cited family; to_sfixed(5,1,-2) saturates to 1.75 (:2548-2563))
    c64_u := c64_a ?<= 5;
    chku(c64_u, '1', "case 64 sfixed a ?<= 5");
    -- case 65: a ?> 5 with sfixed(1 downto -2)="0111" = 7/4 and the other operand = 7/4 -> '0'
    -- body :4602-4663 l OP to_sfixed(r, l%high, l%low) (the numeric_std/fixed operator of the cited family; to_sfixed(5,1,-2) saturates to 1.75 (:2548-2563))
    c65_u := c65_a ?> 5;
    chku(c65_u, '0', "case 65 sfixed a ?> 5");
    -- case 66: a ?>= 5 with sfixed(1 downto -2)="0111" = 7/4 and the other operand = 7/4 -> '1'
    -- body :4602-4663 l OP to_sfixed(r, l%high, l%low) (the numeric_std/fixed operator of the cited family; to_sfixed(5,1,-2) saturates to 1.75 (:2548-2563))
    c66_u := c66_a ?>= 5;
    chku(c66_u, '1', "case 66 sfixed a ?>= 5");
    if ok then
      report "PASS";
    end if;
    wait;
  end process;
end architecture;


-- ==== e2_audit_fixed_misc_19 ====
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


-- ==== e2_audit_fixed_misc_2 ====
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


-- ==== e2_audit_fixed_misc_20 ====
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


-- ==== e2_audit_fixed_misc_21 ====
-- Package: IEEE.fixed_generic_pkg (via ieee.fixed_pkg), IEEE Std 1076-2019 G.4; audited against the vendored package body
-- (third_party/ieee-derived/2008/ieee/fixed_generic_pkg-body.vhdl). Family: FROM_STRING / FROM_BSTRING / FROM_HSTRING /
-- FROM_OSTRING (and their aliases) (body :6092-6376) with READ/HREAD/OREAD. Expected values are derived from the body text
-- ufixed results only. cited at each check, never from fsim output.
library ieee;
use ieee.std_logic_1164.all;
use ieee.fixed_pkg.all;

entity e2_audit_fixed_misc_21 is
end entity;

architecture audit of e2_audit_fixed_misc_21 is
begin
  process
    variable ok : boolean := true;
    variable bv : boolean;
    variable c1_r : ufixed(3 downto -2);
    variable c1_v : std_ulogic_vector(5 downto 0);
    variable c2_r : ufixed(3 downto -2);
    variable c2_v : std_ulogic_vector(5 downto 0);
    variable c3_r : ufixed(3 downto -2);
    variable c3_v : std_ulogic_vector(5 downto 0);
    variable c4_r : ufixed(3 downto -2);
    variable c4_v : std_ulogic_vector(5 downto 0);
    variable c5_r : ufixed(3 downto -2);
    variable c5_v : std_ulogic_vector(5 downto 0);
    variable c6_r : ufixed(3 downto -2);
    variable c6_v : std_ulogic_vector(5 downto 0);
    variable c7_r : ufixed(3 downto -2);
    variable c7_v : std_ulogic_vector(5 downto 0);
    variable c8_r : ufixed(1 downto -1);
    variable c8_v : std_ulogic_vector(2 downto 0);
    variable c9_r : ufixed(7 downto 4);
    variable c9_v : std_ulogic_vector(3 downto 0);
    variable c10_r : ufixed(3 downto -2);
    variable c10_v : std_ulogic_vector(5 downto 0);
    constant c10_s : ufixed(3 downto -2) := "000000";
    variable c11_r : ufixed(3 downto -2);
    variable c11_v : std_ulogic_vector(5 downto 0);
    variable c12_r : ufixed(4 downto -3);
    variable c12_v : std_ulogic_vector(7 downto 0);
    variable c13_r : ufixed(3 downto -4);
    variable c13_v : std_ulogic_vector(7 downto 0);
    variable c14_r : ufixed(5 downto -3);
    variable c14_v : std_ulogic_vector(8 downto 0);
    variable c15_r : ufixed(3 downto -2);
    variable c15_v : std_ulogic_vector(5 downto 0);
    variable c16_r : ufixed(3 downto -2);
    variable c16_v : std_ulogic_vector(5 downto 0);
    variable c17_r : ufixed(7 downto 0);
    variable c17_v : std_ulogic_vector(7 downto 0);
    variable c18_r : ufixed(3 downto -2);
    variable c18_v : std_ulogic_vector(5 downto 0);
    variable c19_r : ufixed(3 downto -2);
    variable c19_v : std_ulogic_vector(5 downto 0);
    variable c20_r : ufixed(3 downto -2);
    variable c20_v : std_ulogic_vector(5 downto 0);
    variable c21_r : ufixed(3 downto -2);
    variable c21_v : std_ulogic_vector(5 downto 0);
    constant c21_s : ufixed(3 downto -2) := "000000";
    variable c22_r : ufixed(3 downto -2);
    variable c22_v : std_ulogic_vector(5 downto 0);
    constant c22_s : ufixed(3 downto -2) := "000000";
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
    -- case 1: from_string("011010", 3, -2) = "011010" (ufixed(3 downto -2))
    -- body :6092-6109 from_string -> READ(L, result, good) :5153-5207 (ufixed) / :5282-5350 (sfixed): characters U X 0 1 Z W L H - copied to the bits, "_" skipped, "." accepted only after bit 0
    c1_r := from_string("011010", 3, -2);
    c1_v(5) := c1_r(3); c1_v(4) := c1_r(2); c1_v(3) := c1_r(1); c1_v(2) := c1_r(0); c1_v(1) := c1_r(-1); c1_v(0) := c1_r(-2);
    chkv(c1_v, "011010", "case 1 ufixed binary no point");
    -- case 2: from_string("0110.10", 3, -2) = "011010" (ufixed(3 downto -2))
    -- body :6092-6109 from_string -> READ(L, result, good) :5153-5207 (ufixed) / :5282-5350 (sfixed): characters U X 0 1 Z W L H - copied to the bits, "_" skipped, "." accepted only after bit 0
    c2_r := from_string("0110.10", 3, -2);
    c2_v(5) := c2_r(3); c2_v(4) := c2_r(2); c2_v(3) := c2_r(1); c2_v(2) := c2_r(0); c2_v(1) := c2_r(-1); c2_v(0) := c2_r(-2);
    chkv(c2_v, "011010", "case 2 ufixed binary with point");
    -- case 3: from_string("01_10.1_0", 3, -2) = "011010" (ufixed(3 downto -2))
    -- body :6092-6109 from_string -> READ(L, result, good) :5153-5207 (ufixed) / :5282-5350 (sfixed): characters U X 0 1 Z W L H - copied to the bits, "_" skipped, "." accepted only after bit 0
    c3_r := from_string("01_10.1_0", 3, -2);
    c3_v(5) := c3_r(3); c3_v(4) := c3_r(2); c3_v(3) := c3_r(1); c3_v(2) := c3_r(0); c3_v(1) := c3_r(-1); c3_v(0) := c3_r(-2);
    chkv(c3_v, "011010", "case 3 ufixed binary with underscores");
    -- case 4: from_string("01X0.Z1", 3, -2) = "01X0Z1" (ufixed(3 downto -2))
    -- body :6092-6109 from_string -> READ(L, result, good) :5153-5207 (ufixed) / :5282-5350 (sfixed): characters U X 0 1 Z W L H - copied to the bits, "_" skipped, "." accepted only after bit 0
    c4_r := from_string("01X0.Z1", 3, -2);
    c4_v(5) := c4_r(3); c4_v(4) := c4_r(2); c4_v(3) := c4_r(1); c4_v(2) := c4_r(0); c4_v(1) := c4_r(-1); c4_v(0) := c4_r(-2);
    chkv(c4_v, "01X0Z1", "case 4 ufixed binary metavalues");
    -- case 5: from_string("0UW0.L-", 3, -2) = "0UW0L-" (ufixed(3 downto -2))
    -- body :6092-6109 from_string -> READ(L, result, good) :5153-5207 (ufixed) / :5282-5350 (sfixed): characters U X 0 1 Z W L H - copied to the bits, "_" skipped, "." accepted only after bit 0
    c5_r := from_string("0UW0.L-", 3, -2);
    c5_v(5) := c5_r(3); c5_v(4) := c5_r(2); c5_v(3) := c5_r(1); c5_v(2) := c5_r(0); c5_v(1) := c5_r(-1); c5_v(0) := c5_r(-2);
    chkv(c5_v, "0UW0L-", "case 5 ufixed binary U W L dash");
    -- case 6: from_bstring("0110.10", 3, -2) = "011010" (ufixed(3 downto -2))
    -- body :6092-6109 from_string -> READ(L, result, good) :5153-5207 (ufixed) / :5282-5350 (sfixed): characters U X 0 1 Z W L H - copied to the bits, "_" skipped, "." accepted only after bit 0 (alias from_bstring)
    c6_r := from_bstring("0110.10", 3, -2);
    c6_v(5) := c6_r(3); c6_v(4) := c6_r(2); c6_v(3) := c6_r(1); c6_v(2) := c6_r(0); c6_v(1) := c6_r(-1); c6_v(0) := c6_r(-2);
    chkv(c6_v, "011010", "case 6 ufixed from_bstring alias");
    -- case 7: from_binary_string("0110.10", 3, -2) = "011010" (ufixed(3 downto -2))
    -- body :6092-6109 from_string -> READ(L, result, good) :5153-5207 (ufixed) / :5282-5350 (sfixed): characters U X 0 1 Z W L H - copied to the bits, "_" skipped, "." accepted only after bit 0 (alias from_binary_string)
    c7_r := from_binary_string("0110.10", 3, -2);
    c7_v(5) := c7_r(3); c7_v(4) := c7_r(2); c7_v(3) := c7_r(1); c7_v(2) := c7_r(0); c7_v(1) := c7_r(-1); c7_v(0) := c7_r(-2);
    chkv(c7_v, "011010", "case 7 ufixed from_binary_string alias");
    -- case 8: from_string("10.1", 1, -1) = "101" (ufixed(1 downto -1))
    -- body :6092-6109 from_string -> READ(L, result, good) :5153-5207 (ufixed) / :5282-5350 (sfixed): characters U X 0 1 Z W L H - copied to the bits, "_" skipped, "." accepted only after bit 0
    c8_r := from_string("10.1", 1, -1);
    c8_v(2) := c8_r(1); c8_v(1) := c8_r(0); c8_v(0) := c8_r(-1);
    chkv(c8_v, "101", "case 8 ufixed binary 2.1 short");
    -- case 9: from_string("1001", 7, 4) = "1001" (ufixed(7 downto 4))
    -- body :6092-6109 from_string -> READ(L, result, good) :5153-5207 (ufixed) / :5282-5350 (sfixed): characters U X 0 1 Z W L H - copied to the bits, "_" skipped, "." accepted only after bit 0
    c9_r := from_string("1001", 7, 4);
    c9_v(3) := c9_r(7); c9_v(2) := c9_r(6); c9_v(1) := c9_r(5); c9_v(0) := c9_r(4);
    chkv(c9_v, "1001", "case 9 ufixed binary positive low index");
    -- case 10: from_string("0110.10", c10_s) = "011010" (ufixed(3 downto -2))
    -- body :6092-6109 from_string -> READ(L, result, good) :5153-5207 (ufixed) / :5282-5350 (sfixed): characters U X 0 1 Z W L H - copied to the bits, "_" skipped, "." accepted only after bit 0; size_res form :6210-6216 / :6234-6240
    c10_r := from_string("0110.10", c10_s);
    c10_v(5) := c10_r(3); c10_v(4) := c10_r(2); c10_v(3) := c10_r(1); c10_v(2) := c10_r(0); c10_v(1) := c10_r(-1); c10_v(0) := c10_r(-2);
    chkv(c10_v, "011010", "case 10 ufixed size_res form");
    -- case 11: from_string("0110.10") = "011010" (ufixed(3 downto -2))
    -- body :6314-6322 from_string(bstring): calculate_string_boundry :6262-6310 gives the bounds from the "." position, then from_string(bstring, left, right)
    c11_r := from_string("0110.10");
    c11_v(5) := c11_r(3); c11_v(4) := c11_r(2); c11_v(3) := c11_r(1); c11_v(2) := c11_r(0); c11_v(1) := c11_r(-1); c11_v(0) := c11_r(-2);
    chkv(c11_v, "011010", "case 11 ufixed one-argument form bounds from the point");
    -- case 12: from_string("10110.011") = "10110011" (ufixed(4 downto -3))
    -- body :6314-6322 from_string(bstring): calculate_string_boundry :6262-6310 gives the bounds from the "." position, then from_string(bstring, left, right)
    c12_r := from_string("10110.011");
    c12_v(7) := c12_r(4); c12_v(6) := c12_r(3); c12_v(5) := c12_r(2); c12_v(4) := c12_r(1); c12_v(3) := c12_r(0); c12_v(2) := c12_r(-1); c12_v(1) := c12_r(-2); c12_v(0) := c12_r(-3);
    chkv(c12_v, "10110011", "case 12 ufixed one-argument form 5.3");
    -- case 13: from_hstring("6.8") = "01101000" (ufixed(3 downto -4))
    -- body :6338-6346 from_hstring(hstring) : bounds (3,-4) from calculate_string_boundry (l=0,r=-1 times 4)
    c13_r := from_hstring("6.8");
    c13_v(7) := c13_r(3); c13_v(6) := c13_r(2); c13_v(5) := c13_r(1); c13_v(4) := c13_r(0); c13_v(3) := c13_r(-1); c13_v(2) := c13_r(-2); c13_v(1) := c13_r(-3); c13_v(0) := c13_r(-4);
    chkv(c13_v, "01101000", "case 13 ufixed one-argument hstring");
    -- case 14: from_ostring("06.4") = "000110100" (ufixed(5 downto -3))
    -- body :6328-6336 from_ostring(ostring): bounds (1,-1) -> (5,-3)
    c14_r := from_ostring("06.4");
    c14_v(8) := c14_r(5); c14_v(7) := c14_r(4); c14_v(6) := c14_r(3); c14_v(5) := c14_r(2); c14_v(4) := c14_r(1); c14_v(3) := c14_r(0); c14_v(2) := c14_r(-1); c14_v(1) := c14_r(-2); c14_v(0) := c14_r(-3);
    chkv(c14_v, "000110100", "case 14 ufixed one-argument ostring");
    -- case 15: from_hstring("6.8", 3, -2) = "011010" (ufixed(3 downto -2))
    -- body :6133-6150 from_hstring -> HREAD :5731-5792 (ufixed) / :5796-5830 (sfixed): hbv = ((max(4,high+1)+3)/4)*4-1, lbv = ((min(0,low)-3)/4)*4; hex digits fill slv, low bits beyond VALUE dropped
    c15_r := from_hstring("6.8", 3, -2);
    c15_v(5) := c15_r(3); c15_v(4) := c15_r(2); c15_v(3) := c15_r(1); c15_v(2) := c15_r(0); c15_v(1) := c15_r(-1); c15_v(0) := c15_r(-2);
    chkv(c15_v, "011010", "case 15 ufixed hex with point");
    -- case 16: from_hex_string("6.8", 3, -2) = "011010" (ufixed(3 downto -2))
    -- body :6133-6150 from_hstring -> HREAD :5731-5792 (ufixed) / :5796-5830 (sfixed): hbv = ((max(4,high+1)+3)/4)*4-1, lbv = ((min(0,low)-3)/4)*4; hex digits fill slv, low bits beyond VALUE dropped (alias from_hex_string)
    c16_r := from_hex_string("6.8", 3, -2);
    c16_v(5) := c16_r(3); c16_v(4) := c16_r(2); c16_v(3) := c16_r(1); c16_v(2) := c16_r(0); c16_v(1) := c16_r(-1); c16_v(0) := c16_r(-2);
    chkv(c16_v, "011010", "case 16 ufixed from_hex_string alias");
    -- case 17: from_hstring("1A", 7, 0) = "00011010" (ufixed(7 downto 0))
    -- body :6133-6150 from_hstring -> HREAD :5731-5792 (ufixed) / :5796-5830 (sfixed): hbv = ((max(4,high+1)+3)/4)*4-1, lbv = ((min(0,low)-3)/4)*4; hex digits fill slv, low bits beyond VALUE dropped
    c17_r := from_hstring("1A", 7, 0);
    c17_v(7) := c17_r(7); c17_v(6) := c17_r(6); c17_v(5) := c17_r(5); c17_v(4) := c17_r(4); c17_v(3) := c17_r(3); c17_v(2) := c17_r(2); c17_v(1) := c17_r(1); c17_v(0) := c17_r(0);
    chkv(c17_v, "00011010", "case 17 ufixed hex no point");
    -- case 18: from_hstring("X.8", 3, -2) = "XXXX10" (ufixed(3 downto -2))
    -- body :6133-6150 from_hstring -> HREAD :5731-5792 (ufixed) / :5796-5830 (sfixed): hbv = ((max(4,high+1)+3)/4)*4-1, lbv = ((min(0,low)-3)/4)*4; hex digits fill slv, low bits beyond VALUE dropped; Char2QuadBits 'X' -> XXXX
    c18_r := from_hstring("X.8", 3, -2);
    c18_v(5) := c18_r(3); c18_v(4) := c18_r(2); c18_v(3) := c18_r(1); c18_v(2) := c18_r(0); c18_v(1) := c18_r(-1); c18_v(0) := c18_r(-2);
    chkv(c18_v, "XXXX10", "case 18 ufixed hex metavalue");
    -- case 19: from_ostring("06.4", 3, -2) = "011010" (ufixed(3 downto -2))
    -- body :6114-6131 from_ostring -> OREAD (ufixed :5475-5503): obv = ((max(3,high+1)+2)/3)*3-1, lbv = ((min(0,low)-2)/3)*3; octal digits fill slv, bits beyond VALUE dropped
    c19_r := from_ostring("06.4", 3, -2);
    c19_v(5) := c19_r(3); c19_v(4) := c19_r(2); c19_v(3) := c19_r(1); c19_v(2) := c19_r(0); c19_v(1) := c19_r(-1); c19_v(0) := c19_r(-2);
    chkv(c19_v, "011010", "case 19 ufixed octal with point");
    -- case 20: from_octal_string("06.4", 3, -2) = "011010" (ufixed(3 downto -2))
    -- body :6114-6131 from_ostring -> OREAD (ufixed :5475-5503): obv = ((max(3,high+1)+2)/3)*3-1, lbv = ((min(0,low)-2)/3)*3; octal digits fill slv, bits beyond VALUE dropped (alias from_octal_string)
    c20_r := from_octal_string("06.4", 3, -2);
    c20_v(5) := c20_r(3); c20_v(4) := c20_r(2); c20_v(3) := c20_r(1); c20_v(2) := c20_r(0); c20_v(1) := c20_r(-1); c20_v(0) := c20_r(-2);
    chkv(c20_v, "011010", "case 20 ufixed from_octal_string alias");
    -- case 21: from_hstring("6.8", c21_s) = "011010" (ufixed(3 downto -2))
    -- body :6133-6150 from_hstring -> HREAD :5731-5792 (ufixed) / :5796-5830 (sfixed): hbv = ((max(4,high+1)+3)/4)*4-1, lbv = ((min(0,low)-3)/4)*4; hex digits fill slv, low bits beyond VALUE dropped; size_res form :6226-6232 / :6368-6376
    c21_r := from_hstring("6.8", c21_s);
    c21_v(5) := c21_r(3); c21_v(4) := c21_r(2); c21_v(3) := c21_r(1); c21_v(2) := c21_r(0); c21_v(1) := c21_r(-1); c21_v(0) := c21_r(-2);
    chkv(c21_v, "011010", "case 21 ufixed hstring size_res form");
    -- case 22: from_ostring("06.4", c22_s) = "011010" (ufixed(3 downto -2))
    -- body :6114-6131 from_ostring -> OREAD (ufixed :5475-5503): obv = ((max(3,high+1)+2)/3)*3-1, lbv = ((min(0,low)-2)/3)*3; octal digits fill slv, bits beyond VALUE dropped; size_res form :6218-6224 / :6358-6366
    c22_r := from_ostring("06.4", c22_s);
    c22_v(5) := c22_r(3); c22_v(4) := c22_r(2); c22_v(3) := c22_r(1); c22_v(2) := c22_r(0); c22_v(1) := c22_r(-1); c22_v(0) := c22_r(-2);
    chkv(c22_v, "011010", "case 22 ufixed ostring size_res form");
    if ok then
      report "PASS";
    end if;
    wait;
  end process;
end architecture;


-- ==== e2_audit_fixed_misc_23 ====
-- Package: IEEE.fixed_generic_pkg (via ieee.fixed_pkg), IEEE Std 1076-2019 G.4; audited against the vendored package body
-- (third_party/ieee-derived/2008/ieee/fixed_generic_pkg-body.vhdl). Family: find_leftmost / find_rightmost, Is_Negative,
-- std_match, to_01, to_X01, to_X01Z, to_UX01 and Is_X (body :1018-1069, :2041-2065, :3236-3328). Expected values are
-- derived from the body text cited at each check, never from fsim output.
library ieee;
use ieee.std_logic_1164.all;
use ieee.fixed_pkg.all;

entity e2_audit_fixed_misc_23 is
end entity;

architecture audit of e2_audit_fixed_misc_23 is
begin
  process
    variable ok : boolean := true;
    variable bv : boolean;
    constant c1_a : ufixed(3 downto -2) := "011010";
    variable c1_i : integer;
    constant c2_a : ufixed(3 downto -2) := "011010";
    variable c2_i : integer;
    constant c3_a : ufixed(3 downto -2) := "011010";
    variable c3_i : integer;
    constant c4_a : ufixed(3 downto -2) := "011010";
    variable c4_i : integer;
    constant c5_a : ufixed(3 downto -2) := "011010";
    variable c5_i : integer;
    constant c6_a : ufixed(3 downto -2) := "011010";
    variable c6_i : integer;
    constant c7_a : ufixed(3 downto -2) := "011010";
    variable c7_i : integer;
    constant c8_a : ufixed(3 downto -2) := "011010";
    variable c8_i : integer;
    constant c9_a : ufixed(3 downto -2) := "000000";
    variable c9_i : integer;
    constant c10_a : ufixed(3 downto -2) := "000000";
    variable c10_i : integer;
    constant c11_a : ufixed(3 downto -2) := "00H0L0";
    variable c11_i : integer;
    constant c12_a : ufixed(3 downto -2) := "00H0L0";
    variable c12_i : integer;
    constant c13_a : ufixed(3 downto -2) := "00H0L0";
    variable c13_i : integer;
    constant c14_a : ufixed(7 downto 4) := "1001";
    variable c14_i : integer;
    constant c15_a : ufixed(-1 downto -3) := "101";
    variable c15_i : integer;
    constant c16_a : ufixed(-1 downto -3) := "000";
    variable c16_i : integer;
    constant c17_a : sfixed(3 downto 0) := "1010";
    variable c17_i : integer;
    constant c18_a : sfixed(3 downto 0) := "1010";
    variable c18_i : integer;
    constant c19_a : sfixed(3 downto 0) := "1010";
    variable c19_i : integer;
    constant c20_a : sfixed(3 downto 0) := "1010";
    variable c20_i : integer;
    constant c21_a : sfixed(3 downto 0) := "0000";
    variable c21_i : integer;
    constant c22_a : sfixed(3 downto 0) := "0000";
    variable c22_i : integer;
    constant c23_a : sfixed(3 downto -2) := "00H0L0";
    variable c23_i : integer;
    constant c24_a : sfixed(3 downto 0) := "1010";
    variable c24_q : boolean;
    constant c25_a : sfixed(3 downto 0) := "0101";
    variable c25_q : boolean;
    constant c26_a : sfixed(3 downto 0) := "H010";
    variable c26_q : boolean;
    constant c27_a : sfixed(3 downto 0) := "X010";
    variable c27_q : boolean;
    constant c28_a : sfixed(3 downto 0) := "L010";
    variable c28_q : boolean;
    constant c29_a : sfixed(3 downto -2) := "100000";
    variable c29_q : boolean;
    constant c30_a : sfixed(-1 downto -3) := "100";
    variable c30_q : boolean;
    constant c31_a : ufixed(3 downto 0) := "01-1";
    constant c31_b : ufixed(3 downto 0) := "0101";
    variable c31_q : boolean;
    constant c32_a : ufixed(3 downto 0) := "01X1";
    constant c32_b : ufixed(3 downto 0) := "0101";
    variable c32_q : boolean;
    constant c33_a : ufixed(3 downto 0) := "01H1";
    constant c33_b : ufixed(3 downto 0) := "0111";
    variable c33_q : boolean;
    constant c34_a : ufixed(3 downto 0) := "0101";
    constant c34_b : ufixed(2 downto -1) := "0101";
    variable c34_q : boolean;
    constant c35_a : ufixed(3 downto 0) := "0101";
    constant c35_b : ufixed(3 downto 0) := "0101";
    variable c35_q : boolean;
    constant c36_a : ufixed(3 downto 0) := "0U01";
    constant c36_b : ufixed(3 downto 0) := "0001";
    variable c36_q : boolean;
    constant c37_a : sfixed(3 downto 0) := "01-1";
    constant c37_b : sfixed(3 downto 0) := "0101";
    variable c37_q : boolean;
    constant c38_a : sfixed(3 downto 0) := "01X1";
    constant c38_b : sfixed(3 downto 0) := "0101";
    variable c38_q : boolean;
    constant c39_a : sfixed(3 downto 0) := "01H1";
    constant c39_b : sfixed(3 downto 0) := "0111";
    variable c39_q : boolean;
    constant c40_a : sfixed(3 downto 0) := "0101";
    constant c40_b : sfixed(2 downto -1) := "0101";
    variable c40_q : boolean;
    constant c41_a : sfixed(3 downto 0) := "0101";
    constant c41_b : sfixed(3 downto 0) := "0101";
    variable c41_q : boolean;
    constant c42_a : sfixed(3 downto 0) := "0U01";
    constant c42_b : sfixed(3 downto 0) := "0001";
    variable c42_q : boolean;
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
    -- case 1: find_leftmost(a, '1') on ufixed(3 downto -2)="011010" = 2
    -- body :1038-1047 (ufixed) / :1060-1069 (sfixed) find_leftmost: first i in arg'range with arg(i) ?= y, else arg'low-1
    c1_i := find_leftmost(c1_a, '1');
    chki(c1_i, 2, "case 1 ufixed find_leftmost(011010, '1')");
    -- case 2: find_rightmost(a, '1') on ufixed(3 downto -2)="011010" = -1
    -- body :1027-1036 (ufixed) / :1049-1058 (sfixed) find_rightmost: first i in arg'reverse_range with arg(i) ?= y, else arg'high+1
    c2_i := find_rightmost(c2_a, '1');
    chki(c2_i, -1, "case 2 ufixed find_rightmost(011010, '1')");
    -- case 3: find_leftmost(a, '0') on ufixed(3 downto -2)="011010" = 3
    -- body :1038-1047 (ufixed) / :1060-1069 (sfixed) find_leftmost: first i in arg'range with arg(i) ?= y, else arg'low-1
    c3_i := find_leftmost(c3_a, '0');
    chki(c3_i, 3, "case 3 ufixed find_leftmost(011010, '0')");
    -- case 4: find_rightmost(a, '0') on ufixed(3 downto -2)="011010" = -2
    -- body :1027-1036 (ufixed) / :1049-1058 (sfixed) find_rightmost: first i in arg'reverse_range with arg(i) ?= y, else arg'high+1
    c4_i := find_rightmost(c4_a, '0');
    chki(c4_i, -2, "case 4 ufixed find_rightmost(011010, '0')");
    -- case 5: find_leftmost(a, 'X') on ufixed(3 downto -2)="011010" = -3
    -- body :1038-1047 (ufixed) / :1060-1069 (sfixed) find_leftmost: first i in arg'range with arg(i) ?= y, else arg'low-1; '1' ?= 'X' is X, not '1', so no match
    c5_i := find_leftmost(c5_a, 'X');
    chki(c5_i, -3, "case 5 ufixed find_leftmost(011010, 'X')");
    -- case 6: find_rightmost(a, 'X') on ufixed(3 downto -2)="011010" = 4
    -- body :1027-1036 (ufixed) / :1049-1058 (sfixed) find_rightmost: first i in arg'reverse_range with arg(i) ?= y, else arg'high+1; no match
    c6_i := find_rightmost(c6_a, 'X');
    chki(c6_i, 4, "case 6 ufixed find_rightmost(011010, 'X')");
    -- case 7: find_leftmost(a, '-') on ufixed(3 downto -2)="011010" = 3
    -- body :1038-1047 (ufixed) / :1060-1069 (sfixed) find_leftmost: first i in arg'range with arg(i) ?= y, else arg'low-1; '-' matches every element
    c7_i := find_leftmost(c7_a, '-');
    chki(c7_i, 3, "case 7 ufixed find_leftmost(011010, '-')");
    -- case 8: find_rightmost(a, '-') on ufixed(3 downto -2)="011010" = -2
    -- body :1027-1036 (ufixed) / :1049-1058 (sfixed) find_rightmost: first i in arg'reverse_range with arg(i) ?= y, else arg'high+1; '-' matches every element
    c8_i := find_rightmost(c8_a, '-');
    chki(c8_i, -2, "case 8 ufixed find_rightmost(011010, '-')");
    -- case 9: find_leftmost(a, '1') on ufixed(3 downto -2)="000000" = -3
    -- body :1038-1047 (ufixed) / :1060-1069 (sfixed) find_leftmost: first i in arg'range with arg(i) ?= y, else arg'low-1; no 1
    c9_i := find_leftmost(c9_a, '1');
    chki(c9_i, -3, "case 9 ufixed find_leftmost(000000, '1')");
    -- case 10: find_rightmost(a, '1') on ufixed(3 downto -2)="000000" = 4
    -- body :1027-1036 (ufixed) / :1049-1058 (sfixed) find_rightmost: first i in arg'reverse_range with arg(i) ?= y, else arg'high+1; no 1
    c10_i := find_rightmost(c10_a, '1');
    chki(c10_i, 4, "case 10 ufixed find_rightmost(000000, '1')");
    -- case 11: find_leftmost(a, '1') on ufixed(3 downto -2)="00H0L0" = 1
    -- body :1038-1047 (ufixed) / :1060-1069 (sfixed) find_leftmost: first i in arg'range with arg(i) ?= y, else arg'low-1; H ?= 1 is 1
    c11_i := find_leftmost(c11_a, '1');
    chki(c11_i, 1, "case 11 ufixed find_leftmost(00H0L0, '1')");
    -- case 12: find_rightmost(a, '0') on ufixed(3 downto -2)="00H0L0" = -2
    -- body :1027-1036 (ufixed) / :1049-1058 (sfixed) find_rightmost: first i in arg'reverse_range with arg(i) ?= y, else arg'high+1; L ?= 0 is 1; the last element is a 0
    c12_i := find_rightmost(c12_a, '0');
    chki(c12_i, -2, "case 12 ufixed find_rightmost(00H0L0, '0')");
    -- case 13: find_rightmost(a, '1') on ufixed(3 downto -2)="00H0L0" = 1
    -- body :1027-1036 (ufixed) / :1049-1058 (sfixed) find_rightmost: first i in arg'reverse_range with arg(i) ?= y, else arg'high+1; H at index 1
    c13_i := find_rightmost(c13_a, '1');
    chki(c13_i, 1, "case 13 ufixed find_rightmost(00H0L0, '1')");
    -- case 14: find_leftmost(a, '0') on ufixed(7 downto 4)="1001" = 6
    -- body :1038-1047 (ufixed) / :1060-1069 (sfixed) find_leftmost: first i in arg'range with arg(i) ?= y, else arg'low-1; range (7 downto 4): index 6 is the first 0
    c14_i := find_leftmost(c14_a, '0');
    chki(c14_i, 6, "case 14 ufixed find_leftmost(1001, '0')");
    -- case 15: find_rightmost(a, '1') on ufixed(-1 downto -3)="101" = -3
    -- body :1027-1036 (ufixed) / :1049-1058 (sfixed) find_rightmost: first i in arg'reverse_range with arg(i) ?= y, else arg'high+1
    c15_i := find_rightmost(c15_a, '1');
    chki(c15_i, -3, "case 15 ufixed find_rightmost(101, '1')");
    -- case 16: find_leftmost(a, '1') on ufixed(-1 downto -3)="000" = -4
    -- body :1038-1047 (ufixed) / :1060-1069 (sfixed) find_leftmost: first i in arg'range with arg(i) ?= y, else arg'low-1; no 1: arg low - 1 = -4
    c16_i := find_leftmost(c16_a, '1');
    chki(c16_i, -4, "case 16 ufixed find_leftmost(000, '1')");
    -- case 17: find_leftmost(a, '1') on sfixed(3 downto 0)="1010" = 3
    -- body :1038-1047 (ufixed) / :1060-1069 (sfixed) find_leftmost: first i in arg'range with arg(i) ?= y, else arg'low-1
    c17_i := find_leftmost(c17_a, '1');
    chki(c17_i, 3, "case 17 sfixed find_leftmost(1010, '1')");
    -- case 18: find_rightmost(a, '1') on sfixed(3 downto 0)="1010" = 1
    -- body :1027-1036 (ufixed) / :1049-1058 (sfixed) find_rightmost: first i in arg'reverse_range with arg(i) ?= y, else arg'high+1
    c18_i := find_rightmost(c18_a, '1');
    chki(c18_i, 1, "case 18 sfixed find_rightmost(1010, '1')");
    -- case 19: find_leftmost(a, '0') on sfixed(3 downto 0)="1010" = 2
    -- body :1038-1047 (ufixed) / :1060-1069 (sfixed) find_leftmost: first i in arg'range with arg(i) ?= y, else arg'low-1
    c19_i := find_leftmost(c19_a, '0');
    chki(c19_i, 2, "case 19 sfixed find_leftmost(1010, '0')");
    -- case 20: find_rightmost(a, '0') on sfixed(3 downto 0)="1010" = 0
    -- body :1027-1036 (ufixed) / :1049-1058 (sfixed) find_rightmost: first i in arg'reverse_range with arg(i) ?= y, else arg'high+1
    c20_i := find_rightmost(c20_a, '0');
    chki(c20_i, 0, "case 20 sfixed find_rightmost(1010, '0')");
    -- case 21: find_leftmost(a, '1') on sfixed(3 downto 0)="0000" = -1
    -- body :1038-1047 (ufixed) / :1060-1069 (sfixed) find_leftmost: first i in arg'range with arg(i) ?= y, else arg'low-1; no 1: arg low - 1 = -1
    c21_i := find_leftmost(c21_a, '1');
    chki(c21_i, -1, "case 21 sfixed find_leftmost(0000, '1')");
    -- case 22: find_rightmost(a, '1') on sfixed(3 downto 0)="0000" = 4
    -- body :1027-1036 (ufixed) / :1049-1058 (sfixed) find_rightmost: first i in arg'reverse_range with arg(i) ?= y, else arg'high+1; no 1: arg high + 1 = 4
    c22_i := find_rightmost(c22_a, '1');
    chki(c22_i, 4, "case 22 sfixed find_rightmost(0000, '1')");
    -- case 23: find_leftmost(a, '1') on sfixed(3 downto -2)="00H0L0" = 1
    -- body :1038-1047 (ufixed) / :1060-1069 (sfixed) find_leftmost: first i in arg'range with arg(i) ?= y, else arg'low-1; H ?= 1 is 1
    c23_i := find_leftmost(c23_a, '1');
    chki(c23_i, 1, "case 23 sfixed find_leftmost(00H0L0, '1')");
    -- case 24: Is_Negative({a}) a=sfixed(3 downto 0)"1010" = True
    -- body :1018-1025 Is_Negative: to_X01(arg(arg%high)) = 1
    c24_q := Is_Negative(c24_a);
    chk(c24_q, true, "case 24 sfixed Is_Negative(1010)");
    -- case 25: Is_Negative({a}) a=sfixed(3 downto 0)"0101" = False
    -- body :1018-1025 Is_Negative: to_X01(arg(arg%high)) = 1
    c25_q := Is_Negative(c25_a);
    chk(c25_q, false, "case 25 sfixed Is_Negative(0101)");
    -- case 26: Is_Negative({a}) a=sfixed(3 downto 0)"H010" = True
    -- body :1018-1025 Is_Negative: to_X01(arg(arg%high)) = 1; to_X01(H) = 1
    c26_q := Is_Negative(c26_a);
    chk(c26_q, true, "case 26 sfixed Is_Negative(H010)");
    -- case 27: Is_Negative({a}) a=sfixed(3 downto 0)"X010" = False
    -- body :1018-1025 Is_Negative: to_X01(arg(arg%high)) = 1; to_X01(X) = X
    c27_q := Is_Negative(c27_a);
    chk(c27_q, false, "case 27 sfixed Is_Negative(X010)");
    -- case 28: Is_Negative({a}) a=sfixed(3 downto 0)"L010" = False
    -- body :1018-1025 Is_Negative: to_X01(arg(arg%high)) = 1; to_X01(L) = 0
    c28_q := Is_Negative(c28_a);
    chk(c28_q, false, "case 28 sfixed Is_Negative(L010)");
    -- case 29: Is_Negative({a}) a=sfixed(3 downto -2)"100000" = True
    -- body :1018-1025 Is_Negative: to_X01(arg(arg%high)) = 1
    c29_q := Is_Negative(c29_a);
    chk(c29_q, true, "case 29 sfixed Is_Negative(100000)");
    -- case 30: Is_Negative({a}) a=sfixed(-1 downto -3)"100" = True
    -- body :1018-1025 Is_Negative: to_X01(arg(arg%high)) = 1; sign bit index -1
    c30_q := Is_Negative(c30_a);
    chk(c30_q, true, "case 30 sfixed Is_Negative(100)");
    -- case 31: std_match({a}, {b}) a=ufixed(3 downto 0)"01-1" = True
    -- body :2041-2052 (ufixed) / :2054-2065 (sfixed) std_match: equal bounds -> std_match(to_sulv(L), to_sulv(R)), otherwise FALSE with a warning; - matches anything
    c31_q := std_match(c31_a, c31_b);
    chk(c31_q, true, "case 31 ufixed std_match(01-1, 0101)");
    -- case 32: std_match({a}, {b}) a=ufixed(3 downto 0)"01X1" = False
    -- body :2041-2052 (ufixed) / :2054-2065 (sfixed) std_match: equal bounds -> std_match(to_sulv(L), to_sulv(R)), otherwise FALSE with a warning; X matches nothing
    c32_q := std_match(c32_a, c32_b);
    chk(c32_q, false, "case 32 ufixed std_match(01X1, 0101)");
    -- case 33: std_match({a}, {b}) a=ufixed(3 downto 0)"01H1" = True
    -- body :2041-2052 (ufixed) / :2054-2065 (sfixed) std_match: equal bounds -> std_match(to_sulv(L), to_sulv(R)), otherwise FALSE with a warning; H matches 1
    c33_q := std_match(c33_a, c33_b);
    chk(c33_q, true, "case 33 ufixed std_match(01H1, 0111)");
    -- case 34: std_match({a}, {b}) a=ufixed(3 downto 0)"0101" = False
    -- body :2041-2052 (ufixed) / :2054-2065 (sfixed) std_match: equal bounds -> std_match(to_sulv(L), to_sulv(R)), otherwise FALSE with a warning; bounds (3 downto 0) /= (2 downto -1) -> FALSE
    c34_q := std_match(c34_a, c34_b);
    chk(c34_q, false, "case 34 ufixed std_match(0101, 0101)");
    -- case 35: std_match({a}, {b}) a=ufixed(3 downto 0)"0101" = True
    -- body :2041-2052 (ufixed) / :2054-2065 (sfixed) std_match: equal bounds -> std_match(to_sulv(L), to_sulv(R)), otherwise FALSE with a warning
    c35_q := std_match(c35_a, c35_b);
    chk(c35_q, true, "case 35 ufixed std_match(0101, 0101)");
    -- case 36: std_match({a}, {b}) a=ufixed(3 downto 0)"0U01" = False
    -- body :2041-2052 (ufixed) / :2054-2065 (sfixed) std_match: equal bounds -> std_match(to_sulv(L), to_sulv(R)), otherwise FALSE with a warning; U matches nothing but -
    c36_q := std_match(c36_a, c36_b);
    chk(c36_q, false, "case 36 ufixed std_match(0U01, 0001)");
    -- case 37: std_match({a}, {b}) a=sfixed(3 downto 0)"01-1" = True
    -- body :2041-2052 (ufixed) / :2054-2065 (sfixed) std_match: equal bounds -> std_match(to_sulv(L), to_sulv(R)), otherwise FALSE with a warning; - matches anything
    c37_q := std_match(c37_a, c37_b);
    chk(c37_q, true, "case 37 sfixed std_match(01-1, 0101)");
    -- case 38: std_match({a}, {b}) a=sfixed(3 downto 0)"01X1" = False
    -- body :2041-2052 (ufixed) / :2054-2065 (sfixed) std_match: equal bounds -> std_match(to_sulv(L), to_sulv(R)), otherwise FALSE with a warning; X matches nothing
    c38_q := std_match(c38_a, c38_b);
    chk(c38_q, false, "case 38 sfixed std_match(01X1, 0101)");
    -- case 39: std_match({a}, {b}) a=sfixed(3 downto 0)"01H1" = True
    -- body :2041-2052 (ufixed) / :2054-2065 (sfixed) std_match: equal bounds -> std_match(to_sulv(L), to_sulv(R)), otherwise FALSE with a warning; H matches 1
    c39_q := std_match(c39_a, c39_b);
    chk(c39_q, true, "case 39 sfixed std_match(01H1, 0111)");
    -- case 40: std_match({a}, {b}) a=sfixed(3 downto 0)"0101" = False
    -- body :2041-2052 (ufixed) / :2054-2065 (sfixed) std_match: equal bounds -> std_match(to_sulv(L), to_sulv(R)), otherwise FALSE with a warning; bounds (3 downto 0) /= (2 downto -1) -> FALSE
    c40_q := std_match(c40_a, c40_b);
    chk(c40_q, false, "case 40 sfixed std_match(0101, 0101)");
    -- case 41: std_match({a}, {b}) a=sfixed(3 downto 0)"0101" = True
    -- body :2041-2052 (ufixed) / :2054-2065 (sfixed) std_match: equal bounds -> std_match(to_sulv(L), to_sulv(R)), otherwise FALSE with a warning
    c41_q := std_match(c41_a, c41_b);
    chk(c41_q, true, "case 41 sfixed std_match(0101, 0101)");
    -- case 42: std_match({a}, {b}) a=sfixed(3 downto 0)"0U01" = False
    -- body :2041-2052 (ufixed) / :2054-2065 (sfixed) std_match: equal bounds -> std_match(to_sulv(L), to_sulv(R)), otherwise FALSE with a warning; U matches nothing but -
    c42_q := std_match(c42_a, c42_b);
    chk(c42_q, false, "case 42 sfixed std_match(0U01, 0001)");
    if ok then
      report "PASS";
    end if;
    wait;
  end process;
end architecture;


-- ==== e2_audit_fixed_misc_24 ====
-- Package: IEEE.fixed_generic_pkg (via ieee.fixed_pkg), IEEE Std 1076-2019 G.4; audited against the vendored package body
-- (third_party/ieee-derived/2008/ieee/fixed_generic_pkg-body.vhdl). Family: find_leftmost / find_rightmost, Is_Negative,
-- std_match, to_01, to_X01, to_X01Z, to_UX01 and Is_X (body :1018-1069, :2041-2065, :3236-3328). Expected values are
-- derived from the body text cited at each check, never from fsim output.
library ieee;
use ieee.std_logic_1164.all;
use ieee.fixed_pkg.all;

entity e2_audit_fixed_misc_24 is
end entity;

architecture audit of e2_audit_fixed_misc_24 is
begin
  process
    variable ok : boolean := true;
    variable bv : boolean;
    constant c43_a : ufixed(3 downto -2) := "01XZ-U";
    variable c43_r : ufixed(3 downto -2);
    variable c43_v : std_ulogic_vector(5 downto 0);
    constant c44_a : ufixed(3 downto -2) := "01XZ-U";
    variable c44_r : ufixed(3 downto -2);
    variable c44_v : std_ulogic_vector(5 downto 0);
    constant c45_a : ufixed(3 downto -2) := "0L1H10";
    variable c45_r : ufixed(3 downto -2);
    variable c45_v : std_ulogic_vector(5 downto 0);
    constant c46_a : ufixed(3 downto -2) := "011010";
    variable c46_r : ufixed(3 downto -2);
    variable c46_v : std_ulogic_vector(5 downto 0);
    constant c47_a : ufixed(3 downto -2) := "01XZ-U";
    variable c47_r : ufixed(3 downto -2);
    variable c47_v : std_ulogic_vector(5 downto 0);
    constant c48_a : ufixed(3 downto -2) := "L1HZWU";
    variable c48_r : ufixed(3 downto -2);
    variable c48_v : std_ulogic_vector(5 downto 0);
    constant c49_a : ufixed(3 downto -2) := "01XZ-U";
    variable c49_r : ufixed(3 downto -2);
    variable c49_v : std_ulogic_vector(5 downto 0);
    constant c50_a : ufixed(3 downto -2) := "01XZ-U";
    variable c50_r : ufixed(3 downto -2);
    variable c50_v : std_ulogic_vector(5 downto 0);
    constant c51_a : sfixed(3 downto -2) := "01XZ-U";
    variable c51_r : sfixed(3 downto -2);
    variable c51_v : std_ulogic_vector(5 downto 0);
    constant c52_a : sfixed(3 downto -2) := "01XZ-U";
    variable c52_r : sfixed(3 downto -2);
    variable c52_v : std_ulogic_vector(5 downto 0);
    constant c53_a : sfixed(3 downto -2) := "0L1H10";
    variable c53_r : sfixed(3 downto -2);
    variable c53_v : std_ulogic_vector(5 downto 0);
    constant c54_a : sfixed(3 downto -2) := "011010";
    variable c54_r : sfixed(3 downto -2);
    variable c54_v : std_ulogic_vector(5 downto 0);
    constant c55_a : sfixed(3 downto -2) := "01XZ-U";
    variable c55_r : sfixed(3 downto -2);
    variable c55_v : std_ulogic_vector(5 downto 0);
    constant c56_a : sfixed(3 downto -2) := "L1HZWU";
    variable c56_r : sfixed(3 downto -2);
    variable c56_v : std_ulogic_vector(5 downto 0);
    constant c57_a : sfixed(3 downto -2) := "01XZ-U";
    variable c57_r : sfixed(3 downto -2);
    variable c57_v : std_ulogic_vector(5 downto 0);
    constant c58_a : sfixed(3 downto -2) := "01XZ-U";
    variable c58_r : sfixed(3 downto -2);
    variable c58_v : std_ulogic_vector(5 downto 0);
    constant c59_a : ufixed(3 downto -2) := "01X0Z1";
    variable c59_q : boolean;
    constant c60_a : ufixed(3 downto -2) := "011010";
    variable c60_q : boolean;
    constant c61_a : ufixed(3 downto -2) := "0H1L10";
    variable c61_q : boolean;
    constant c62_a : ufixed(3 downto -2) := "01-010";
    variable c62_q : boolean;
    constant c63_a : ufixed(3 downto -2) := "0U1010";
    variable c63_q : boolean;
    constant c64_a : ufixed(3 downto -2) := "0W1010";
    variable c64_q : boolean;
    constant c65_a : sfixed(3 downto -2) := "01X0Z1";
    variable c65_q : boolean;
    constant c66_a : sfixed(3 downto -2) := "011010";
    variable c66_q : boolean;
    constant c67_a : sfixed(3 downto -2) := "0H1L10";
    variable c67_q : boolean;
    constant c68_a : sfixed(3 downto -2) := "01-010";
    variable c68_q : boolean;
    constant c69_a : sfixed(3 downto -2) := "0U1010";
    variable c69_q : boolean;
    constant c70_a : sfixed(3 downto -2) := "0W1010";
    variable c70_q : boolean;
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
    -- case 43: to_01(a) on ufixed(3 downto -2)="01XZ-U" = "000000"
    -- body :3236-3266 to_01 -> to_fixed(to_01(to_uns(s), XMAP)) with std_logic_1164 TO_01 :824-844 (any metavalue makes every element XMAP); default XMAP 0
    c43_r := to_01(c43_a);
    c43_v(5) := c43_r(3); c43_v(4) := c43_r(2); c43_v(3) := c43_r(1); c43_v(2) := c43_r(0); c43_v(1) := c43_r(-1); c43_v(0) := c43_r(-2);
    chkv(c43_v, "000000", "case 43 ufixed to_01(01XZ-U)");
    -- case 44: to_01(a, '1') on ufixed(3 downto -2)="01XZ-U" = "111111"
    -- body :3236-3266 to_01 -> to_fixed(to_01(to_uns(s), XMAP)) with std_logic_1164 TO_01 :824-844 (any metavalue makes every element XMAP); XMAP 1
    c44_r := to_01(c44_a, '1');
    c44_v(5) := c44_r(3); c44_v(4) := c44_r(2); c44_v(3) := c44_r(1); c44_v(2) := c44_r(0); c44_v(1) := c44_r(-1); c44_v(0) := c44_r(-2);
    chkv(c44_v, "111111", "case 44 ufixed to_01(01XZ-U, '1')");
    -- case 45: to_01(a) on ufixed(3 downto -2)="0L1H10" = "001110"
    -- body :3236-3266 to_01 -> to_fixed(to_01(to_uns(s), XMAP)) with std_logic_1164 TO_01 :824-844 (any metavalue makes every element XMAP); L,H mapped to 0,1, no bad element
    c45_r := to_01(c45_a);
    c45_v(5) := c45_r(3); c45_v(4) := c45_r(2); c45_v(3) := c45_r(1); c45_v(2) := c45_r(0); c45_v(1) := c45_r(-1); c45_v(0) := c45_r(-2);
    chkv(c45_v, "001110", "case 45 ufixed to_01(0L1H10)");
    -- case 46: to_01(a) on ufixed(3 downto -2)="011010" = "011010"
    -- body :3236-3266 to_01 -> to_fixed(to_01(to_uns(s), XMAP)) with std_logic_1164 TO_01 :824-844 (any metavalue makes every element XMAP)
    c46_r := to_01(c46_a);
    c46_v(5) := c46_r(3); c46_v(4) := c46_r(2); c46_v(3) := c46_r(1); c46_v(2) := c46_r(0); c46_v(1) := c46_r(-1); c46_v(0) := c46_r(-2);
    chkv(c46_v, "011010", "case 46 ufixed to_01(011010)");
    -- case 47: to_x01(a) on ufixed(3 downto -2)="01XZ-U" = "01XXXX"
    -- body :3288-3300 to_X01 -> std_logic_1164 To_X01 (cvt_to_x01 :671-680): U X Z W - -> X, L -> 0, H -> 1
    c47_r := to_x01(c47_a);
    c47_v(5) := c47_r(3); c47_v(4) := c47_r(2); c47_v(3) := c47_r(1); c47_v(2) := c47_r(0); c47_v(1) := c47_r(-1); c47_v(0) := c47_r(-2);
    chkv(c47_v, "01XXXX", "case 47 ufixed to_x01(01XZ-U)");
    -- case 48: to_x01(a) on ufixed(3 downto -2)="L1HZWU" = "011XXX"
    -- body :3288-3300 to_X01; cvt_to_x01 :671-680
    c48_r := to_x01(c48_a);
    c48_v(5) := c48_r(3); c48_v(4) := c48_r(2); c48_v(3) := c48_r(1); c48_v(2) := c48_r(0); c48_v(1) := c48_r(-1); c48_v(0) := c48_r(-2);
    chkv(c48_v, "011XXX", "case 48 ufixed to_x01(L1HZWU)");
    -- case 49: to_x01z(a) on ufixed(3 downto -2)="01XZ-U" = "01XZXX"
    -- body :3302-3314 to_X01Z; cvt_to_x01z :694-703: Z stays Z
    c49_r := to_x01z(c49_a);
    c49_v(5) := c49_r(3); c49_v(4) := c49_r(2); c49_v(3) := c49_r(1); c49_v(2) := c49_r(0); c49_v(1) := c49_r(-1); c49_v(0) := c49_r(-2);
    chkv(c49_v, "01XZXX", "case 49 ufixed to_x01z(01XZ-U)");
    -- case 50: to_ux01(a) on ufixed(3 downto -2)="01XZ-U" = "01XXXU"
    -- body :3316-3328 to_UX01; cvt_to_ux01 :717-726: U stays U
    c50_r := to_ux01(c50_a);
    c50_v(5) := c50_r(3); c50_v(4) := c50_r(2); c50_v(3) := c50_r(1); c50_v(2) := c50_r(0); c50_v(1) := c50_r(-1); c50_v(0) := c50_r(-2);
    chkv(c50_v, "01XXXU", "case 50 ufixed to_ux01(01XZ-U)");
    -- case 51: to_01(a) on sfixed(3 downto -2)="01XZ-U" = "000000"
    -- body :3236-3266 to_01 -> to_fixed(to_01(to_uns(s), XMAP)) with std_logic_1164 TO_01 :824-844 (any metavalue makes every element XMAP); default XMAP 0
    c51_r := to_01(c51_a);
    c51_v(5) := c51_r(3); c51_v(4) := c51_r(2); c51_v(3) := c51_r(1); c51_v(2) := c51_r(0); c51_v(1) := c51_r(-1); c51_v(0) := c51_r(-2);
    chkv(c51_v, "000000", "case 51 sfixed to_01(01XZ-U)");
    -- case 52: to_01(a, '1') on sfixed(3 downto -2)="01XZ-U" = "111111"
    -- body :3236-3266 to_01 -> to_fixed(to_01(to_uns(s), XMAP)) with std_logic_1164 TO_01 :824-844 (any metavalue makes every element XMAP); XMAP 1
    c52_r := to_01(c52_a, '1');
    c52_v(5) := c52_r(3); c52_v(4) := c52_r(2); c52_v(3) := c52_r(1); c52_v(2) := c52_r(0); c52_v(1) := c52_r(-1); c52_v(0) := c52_r(-2);
    chkv(c52_v, "111111", "case 52 sfixed to_01(01XZ-U, '1')");
    -- case 53: to_01(a) on sfixed(3 downto -2)="0L1H10" = "001110"
    -- body :3236-3266 to_01 -> to_fixed(to_01(to_uns(s), XMAP)) with std_logic_1164 TO_01 :824-844 (any metavalue makes every element XMAP); L,H mapped to 0,1, no bad element
    c53_r := to_01(c53_a);
    c53_v(5) := c53_r(3); c53_v(4) := c53_r(2); c53_v(3) := c53_r(1); c53_v(2) := c53_r(0); c53_v(1) := c53_r(-1); c53_v(0) := c53_r(-2);
    chkv(c53_v, "001110", "case 53 sfixed to_01(0L1H10)");
    -- case 54: to_01(a) on sfixed(3 downto -2)="011010" = "011010"
    -- body :3236-3266 to_01 -> to_fixed(to_01(to_uns(s), XMAP)) with std_logic_1164 TO_01 :824-844 (any metavalue makes every element XMAP)
    c54_r := to_01(c54_a);
    c54_v(5) := c54_r(3); c54_v(4) := c54_r(2); c54_v(3) := c54_r(1); c54_v(2) := c54_r(0); c54_v(1) := c54_r(-1); c54_v(0) := c54_r(-2);
    chkv(c54_v, "011010", "case 54 sfixed to_01(011010)");
    -- case 55: to_x01(a) on sfixed(3 downto -2)="01XZ-U" = "01XXXX"
    -- body :3288-3300 to_X01 -> std_logic_1164 To_X01 (cvt_to_x01 :671-680): U X Z W - -> X, L -> 0, H -> 1
    c55_r := to_x01(c55_a);
    c55_v(5) := c55_r(3); c55_v(4) := c55_r(2); c55_v(3) := c55_r(1); c55_v(2) := c55_r(0); c55_v(1) := c55_r(-1); c55_v(0) := c55_r(-2);
    chkv(c55_v, "01XXXX", "case 55 sfixed to_x01(01XZ-U)");
    -- case 56: to_x01(a) on sfixed(3 downto -2)="L1HZWU" = "011XXX"
    -- body :3288-3300 to_X01; cvt_to_x01 :671-680
    c56_r := to_x01(c56_a);
    c56_v(5) := c56_r(3); c56_v(4) := c56_r(2); c56_v(3) := c56_r(1); c56_v(2) := c56_r(0); c56_v(1) := c56_r(-1); c56_v(0) := c56_r(-2);
    chkv(c56_v, "011XXX", "case 56 sfixed to_x01(L1HZWU)");
    -- case 57: to_x01z(a) on sfixed(3 downto -2)="01XZ-U" = "01XZXX"
    -- body :3302-3314 to_X01Z; cvt_to_x01z :694-703: Z stays Z
    c57_r := to_x01z(c57_a);
    c57_v(5) := c57_r(3); c57_v(4) := c57_r(2); c57_v(3) := c57_r(1); c57_v(2) := c57_r(0); c57_v(1) := c57_r(-1); c57_v(0) := c57_r(-2);
    chkv(c57_v, "01XZXX", "case 57 sfixed to_x01z(01XZ-U)");
    -- case 58: to_ux01(a) on sfixed(3 downto -2)="01XZ-U" = "01XXXU"
    -- body :3316-3328 to_UX01; cvt_to_ux01 :717-726: U stays U
    c58_r := to_ux01(c58_a);
    c58_v(5) := c58_r(3); c58_v(4) := c58_r(2); c58_v(3) := c58_r(1); c58_v(2) := c58_r(0); c58_v(1) := c58_r(-1); c58_v(0) := c58_r(-2);
    chkv(c58_v, "01XXXU", "case 58 sfixed to_ux01(01XZ-U)");
    -- case 59: is_x({a}) a=ufixed(3 downto -2)"01X0Z1" = True
    -- body :3268-3286 Is_X -> std_logic_1164 Is_X :1015-1024 (U X Z W - are metavalues; L H are not)
    c59_q := is_x(c59_a);
    chk(c59_q, true, "case 59 ufixed is_x(01X0Z1)");
    -- case 60: is_x({a}) a=ufixed(3 downto -2)"011010" = False
    -- body :3268-3286 Is_X -> std_logic_1164 Is_X :1015-1024 (U X Z W - are metavalues; L H are not)
    c60_q := is_x(c60_a);
    chk(c60_q, false, "case 60 ufixed is_x(011010)");
    -- case 61: is_x({a}) a=ufixed(3 downto -2)"0H1L10" = False
    -- body :3268-3286 Is_X -> std_logic_1164 Is_X :1015-1024 (U X Z W - are metavalues; L H are not)
    c61_q := is_x(c61_a);
    chk(c61_q, false, "case 61 ufixed is_x(0H1L10)");
    -- case 62: is_x({a}) a=ufixed(3 downto -2)"01-010" = True
    -- body :3268-3286 Is_X -> std_logic_1164 Is_X :1015-1024 (U X Z W - are metavalues; L H are not)
    c62_q := is_x(c62_a);
    chk(c62_q, true, "case 62 ufixed is_x(01-010)");
    -- case 63: is_x({a}) a=ufixed(3 downto -2)"0U1010" = True
    -- body :3268-3286 Is_X -> std_logic_1164 Is_X :1015-1024 (U X Z W - are metavalues; L H are not)
    c63_q := is_x(c63_a);
    chk(c63_q, true, "case 63 ufixed is_x(0U1010)");
    -- case 64: is_x({a}) a=ufixed(3 downto -2)"0W1010" = True
    -- body :3268-3286 Is_X -> std_logic_1164 Is_X :1015-1024 (U X Z W - are metavalues; L H are not)
    c64_q := is_x(c64_a);
    chk(c64_q, true, "case 64 ufixed is_x(0W1010)");
    -- case 65: is_x({a}) a=sfixed(3 downto -2)"01X0Z1" = True
    -- body :3268-3286 Is_X -> std_logic_1164 Is_X :1015-1024 (U X Z W - are metavalues; L H are not)
    c65_q := is_x(c65_a);
    chk(c65_q, true, "case 65 sfixed is_x(01X0Z1)");
    -- case 66: is_x({a}) a=sfixed(3 downto -2)"011010" = False
    -- body :3268-3286 Is_X -> std_logic_1164 Is_X :1015-1024 (U X Z W - are metavalues; L H are not)
    c66_q := is_x(c66_a);
    chk(c66_q, false, "case 66 sfixed is_x(011010)");
    -- case 67: is_x({a}) a=sfixed(3 downto -2)"0H1L10" = False
    -- body :3268-3286 Is_X -> std_logic_1164 Is_X :1015-1024 (U X Z W - are metavalues; L H are not)
    c67_q := is_x(c67_a);
    chk(c67_q, false, "case 67 sfixed is_x(0H1L10)");
    -- case 68: is_x({a}) a=sfixed(3 downto -2)"01-010" = True
    -- body :3268-3286 Is_X -> std_logic_1164 Is_X :1015-1024 (U X Z W - are metavalues; L H are not)
    c68_q := is_x(c68_a);
    chk(c68_q, true, "case 68 sfixed is_x(01-010)");
    -- case 69: is_x({a}) a=sfixed(3 downto -2)"0U1010" = True
    -- body :3268-3286 Is_X -> std_logic_1164 Is_X :1015-1024 (U X Z W - are metavalues; L H are not)
    c69_q := is_x(c69_a);
    chk(c69_q, true, "case 69 sfixed is_x(0U1010)");
    -- case 70: is_x({a}) a=sfixed(3 downto -2)"0W1010" = True
    -- body :3268-3286 Is_X -> std_logic_1164 Is_X :1015-1024 (U X Z W - are metavalues; L H are not)
    c70_q := is_x(c70_a);
    chk(c70_q, true, "case 70 sfixed is_x(0W1010)");
    if ok then
      report "PASS";
    end if;
    wait;
  end process;
end architecture;


-- ==== e2_audit_fixed_misc_25 ====
-- IEEE 1076-2019 G.4 fixed_generic_pkg (ieee.fixed_pkg): TO_X01, TO_X01Z and
-- TO_UX01 of a null UFIXED/SFIXED return a null array
-- (third_party/ieee-1076-2019/ieee/fixed_generic_pkg-body.vhdl :3277-3310,
-- through the std_logic_1164 vector mappings), assigned to a null target
-- (F-E2-185). Confirmed on Vivado xsim 2025.2.1.
library ieee;
use ieee.std_logic_1164.all;
use ieee.fixed_pkg.all;

entity e2_audit_fixed_misc_25 is
end entity e2_audit_fixed_misc_25;

architecture t of e2_audit_fixed_misc_25 is
begin
  process
    variable ok : boolean := true;
    variable n : ufixed(-1 downto 0);
    variable sn : sfixed(-1 downto 0);
  begin
    n := to_x01(n);
    ok := ok and n'length = 0;
    sn := to_ux01(sn);
    ok := ok and sn'length = 0;
    sn := to_x01z(sn);
    ok := ok and sn'length = 0;
    sn := to_x01(sn);
    ok := ok and sn'length = 0;
    assert ok report "fixed_misc_25: FAIL" severity error;
    if ok then
      report "PASS";
    end if;
    wait;
  end process;
end architecture t;


-- ==== e2_audit_fixed_misc_26 ====
-- IEEE 1076-2019 G.4 fixed_generic_pkg (ieee.fixed_pkg): RESIZE copies the
-- elements it keeps as they are, metavalues, 'L' and 'H' included
-- (third_party/ieee-1076-2019/ieee/fixed_generic_pkg-body.vhdl :3312-3475);
-- the saturation tests are the body's or/and reductions, and rounding is
-- round_fixed / round_up (:160-261): 'H' is not '1' in the rounding tests,
-- a rounded value with a metavalue is all 'X', and an sfixed overflow of such
-- a value saturates. TO_UFIXED / TO_SFIXED of an UNSIGNED / SIGNED with
-- bounds are that RESIZE (:2678-2736). Confirmed on Vivado xsim 2025.2.1.
library ieee;
use ieee.std_logic_1164.all;
use ieee.numeric_std.all;
use ieee.fixed_float_types.all;
use ieee.fixed_pkg.all;

entity e2_audit_fixed_misc_26 is
end entity e2_audit_fixed_misc_26;

architecture t of e2_audit_fixed_misc_26 is
begin
  process
    variable ok : boolean := true;
    variable u : ufixed(3 downto -2) := "01X1H0";
    variable v5 : ufixed(3 downto -2) := "0011H1";
    variable v6 : ufixed(2 downto -3) := "0H1110";
    variable v7 : ufixed(2 downto -3) := "X01111";
    variable s : sfixed(3 downto -2) := "1W0101";
    variable s9 : sfixed(2 downto -3) := "0X1111";
    variable s11 : sfixed(1 downto -3) := "H0111";
    variable s12 : sfixed(3 downto 0) := "0110";
    variable s12l : sfixed(3 downto 0) := "L110";
    variable s13 : sfixed(3 downto 0) := "10L1";
    variable u14 : ufixed(1 downto 0) := "11";
    variable u14h : ufixed(1 downto 0) := "1H";
    variable u14z : ufixed(1 downto 0) := "10";
    variable s15 : sfixed(1 downto 0) := "1X";
    variable uu : ufixed(3 downto -2);
    variable su : sfixed(3 downto -2);
    variable un : unsigned(2 downto 0) := "1X0";
    variable sn : signed(2 downto 0) := "1X0";
  begin
    if to_string(resize(u, 5, -4)) /= "0001X1.H000" then
      report "case 1: " & to_string(resize(u, 5, -4)) severity error;
      ok := false;
    end if;
    if to_string(resize(u, 3, -1)) /= "01X1.H" then
      report "case 2: " & to_string(resize(u, 3, -1)) severity error;
      ok := false;
    end if;
    if to_string(resize(u, 1, -2)) /= "11.11" then
      report "case 3: " & to_string(resize(u, 1, -2)) severity error;
      ok := false;
    end if;
    if to_string(resize(u, 1, -2, fixed_wrap)) /= "X1.H0" then
      report "case 4: " & to_string(resize(u, 1, -2, fixed_wrap)) severity error;
      ok := false;
    end if;
    if to_string(resize(v5, 3, -1)) /= "0011.H" then
      report "case 5: " & to_string(resize(v5, 3, -1)) severity error;
      ok := false;
    end if;
    if to_string(resize(v6, 2, -1)) /= "100.0" then
      report "case 6: " & to_string(resize(v6, 2, -1)) severity error;
      ok := false;
    end if;
    if to_string(resize(v7, 2, -1)) /= "XXX.X" then
      report "case 7: " & to_string(resize(v7, 2, -1)) severity error;
      ok := false;
    end if;
    if to_string(resize(s, 5, -4)) /= "111W01.0100" then
      report "case 8: " & to_string(resize(s, 5, -4)) severity error;
      ok := false;
    end if;
    if to_string(resize(s9, 2, -1)) /= "011.1" then
      report "case 9: " & to_string(resize(s9, 2, -1)) severity error;
      ok := false;
    end if;
    if to_string(resize(s9, 2, -1, fixed_wrap)) /= "XXX.X" then
      report "case 10: " & to_string(resize(s9, 2, -1, fixed_wrap)) severity error;
      ok := false;
    end if;
    if to_string(resize(s11, 1, -2)) /= "10.00" then
      report "case 11: " & to_string(resize(s11, 1, -2)) severity error;
      ok := false;
    end if;
    if to_string(resize(s11, 1, -2, fixed_wrap)) /= "11.00" then
      report "case 12: " & to_string(resize(s11, 1, -2, fixed_wrap)) severity error;
      ok := false;
    end if;
    if to_string(resize(s12, -1, -2)) /= "0.01" then
      report "case 13: " & to_string(resize(s12, -1, -2)) severity error;
      ok := false;
    end if;
    if to_string(resize(s12l, -1, -2)) /= "1.10" then
      report "case 14: " & to_string(resize(s12l, -1, -2)) severity error;
      ok := false;
    end if;
    if to_string(resize(s13, 1, 0)) /= "10.0" then
      report "case 15: " & to_string(resize(s13, 1, 0)) severity error;
      ok := false;
    end if;
    if to_string(resize(u14, 4, 2)) /= "00100.0" then
      report "case 16: " & to_string(resize(u14, 4, 2)) severity error;
      ok := false;
    end if;
    if to_string(resize(u14h, 4, 2)) /= "00100.0" then
      report "case 17: " & to_string(resize(u14h, 4, 2)) severity error;
      ok := false;
    end if;
    if to_string(resize(u14z, 4, 2)) /= "00000.0" then
      report "case 18: " & to_string(resize(u14z, 4, 2)) severity error;
      ok := false;
    end if;
    if to_string(resize(s15, 4, 2)) /= "00000.0" then
      report "case 19: " & to_string(resize(s15, 4, 2)) severity error;
      ok := false;
    end if;
    if to_string(resize(uu, 5, -4)) /= "00UUUU.UU00" then
      report "case 20: " & to_string(resize(uu, 5, -4)) severity error;
      ok := false;
    end if;
    if to_string(resize(su, 5, -4)) /= "UUUUUU.UU00" then
      report "case 21: " & to_string(resize(su, 5, -4)) severity error;
      ok := false;
    end if;
    if to_string(to_ufixed(un, 4, -1)) /= "001X0.0" then
      report "case 22: " & to_string(to_ufixed(un, 4, -1)) severity error;
      ok := false;
    end if;
    if to_string(to_sfixed(sn, 4, -1)) /= "111X0.0" then
      report "case 23: " & to_string(to_sfixed(sn, 4, -1)) severity error;
      ok := false;
    end if;
    if to_string(resize(u, 3, -1, fixed_saturate, fixed_truncate)) /= "01X1.H" then
      report "case 24: " & to_string(resize(u, 3, -1, fixed_saturate, fixed_truncate)) severity error;
      ok := false;
    end if;
    assert ok report "fixed_misc_26: FAIL" severity error;
    if ok then
      report "PASS";
    end if;
    wait;
  end process;
end architecture t;


-- ==== e2_audit_fixed_misc_27 ====
-- IEEE 1076-2019 9.3.6: a type conversion to an unconstrained array subtype
-- (UFIXED is a subtype of UNRESOLVED_ufixed, G.4; and a design's own
-- subtype of an unconstrained array type) takes its operand's index range:
-- SFIXED and UFIXED are closely related (same element type, INTEGER index).
-- Read in an assignment, as an actual of an unconstrained formal, and as the
-- operand of TO_STRING. Confirmed on Vivado xsim 2025.2.1.
library ieee;
use ieee.std_logic_1164.all;
use ieee.fixed_pkg.all;

entity e2_audit_fixed_misc_27 is
end entity e2_audit_fixed_misc_27;

architecture t of e2_audit_fixed_misc_27 is
  type word is array (integer range <>) of std_ulogic;
  subtype plain_word is word;
  type other is array (integer range <>) of std_ulogic;
  function len (x : ufixed) return integer is
  begin
    return x'length;
  end function;
  function high (x : ufixed) return integer is
  begin
    return x'high;
  end function;
begin
  process
    variable ok : boolean := true;
    variable s : sfixed(3 downto -3) := "1101100";
    variable u : ufixed(3 downto -3);
    variable b : other(3 downto -3) := "1101100";
    variable w : word(3 downto -3);
  begin
    u := ufixed(s);
    if to_string(u) /= "1101.100" then
      report "case 1: " & to_string(u) severity error;
      ok := false;
    end if;
    if to_string(ufixed(s)) /= "1101.100" then
      report "case 2: " & to_string(ufixed(s)) severity error;
      ok := false;
    end if;
    if len(ufixed(s)) /= 7 or high(ufixed(s)) /= 3 then
      report "case 3: " & integer'image(len(ufixed(s))) severity error;
      ok := false;
    end if;
    w := plain_word(b);
    if w(3) /= '1' or w(1) /= '0' or w(-1) /= '1' or w(-3) /= '0' then
      report "case 4" severity error;
      ok := false;
    end if;
    assert ok report "fixed_misc_27: FAIL" severity error;
    if ok then
      report "PASS";
    end if;
    wait;
  end process;
end architecture t;


-- ==== e2_audit_fixed_misc_3 ====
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
