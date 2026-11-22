-- fsim: top=e2_audit_fixed_arith_3a(test) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- BD2 E2 D-a2 audit of IEEE.FIXED_GENERIC_PKG (TO_UFIXED(NATURAL)/TO_SFIXED(INTEGER), left/right and size_res forms).
-- Expected values are derived from the package body
-- third_party/ieee-derived/2008/ieee/fixed_generic_pkg-body.vhdl (IEEE 1076-2019 G.4);
-- each check's comment cites the body lines of the algorithm and the derivation.
-- The body is the formal definition: a native value that differs from it is a bug.
library ieee;
use ieee.std_logic_1164.all;
use ieee.numeric_std.all;
use ieee.fixed_float_types.all;
use ieee.fixed_pkg.all;
entity e2_audit_fixed_arith_3a is
end entity;

architecture test of e2_audit_fixed_arith_3a is

begin
    process
        variable ok : boolean := true;
        procedure check (cond : boolean; msg : string) is
        begin
            assert cond report msg severity error;
            if not cond then ok := false; end if;
        end procedure;
        variable c1 : ufixed(3 downto -2);
        variable c2 : ufixed(3 downto -2);
        variable c3 : ufixed(3 downto -2);
        variable c4 : ufixed(3 downto 0);
        variable c5 : ufixed(3 downto -3);
        variable c6 : ufixed(-1 downto -3);
        variable c7 : ufixed(7 downto 0);
        variable c8 : ufixed(0 downto 0);
        variable c9 : ufixed(0 downto 0);
        variable c10 : sfixed(3 downto -2);
        variable c11 : sfixed(3 downto 0);
        variable c12 : sfixed(3 downto 0);
        variable c13 : sfixed(3 downto 0);
        variable c14 : sfixed(3 downto 0);
        variable c15 : sfixed(3 downto -2);
        variable c16 : sfixed(1 downto -2);
        variable c17 : sfixed(0 downto -2);
        variable c18 : sfixed(-1 downto -3);
        variable c19 : sfixed(-1 downto -3);
        variable c20 : sfixed(7 downto 0);
        variable c21 : sfixed(7 downto 0);
        variable c22 : sfixed(7 downto 0);
        variable szu : ufixed(3 downto -2);
        variable szs : sfixed(4 downto -3);
        variable c23 : ufixed(3 downto -2);
        variable c24 : sfixed(4 downto -3);
    begin
        -- to_ufixed(5, 3, -2): body :2473-2518 low (left+1) bits of the integer into sresult(left downto 0); leftover bits saturate (:2496-2501) else resize(:2503); left<0: loop empty, argx/=0 saturates -> 010100 (5.0)
        c1 := to_ufixed(5, 3, -2);
        check(std_logic_vector(c1) = "010100", "to_ufixed(5, 3, -2) got " & to_string(c1));
        -- to_ufixed(0, 3, -2): body :2473-2518 low (left+1) bits of the integer into sresult(left downto 0); leftover bits saturate (:2496-2501) else resize(:2503); left<0: loop empty, argx/=0 saturates -> 000000 (0.0)
        c2 := to_ufixed(0, 3, -2);
        check(std_logic_vector(c2) = "000000", "to_ufixed(0, 3, -2) got " & to_string(c2));
        -- to_ufixed(16, 3, -2): body :2473-2518 low (left+1) bits of the integer into sresult(left downto 0); leftover bits saturate (:2496-2501) else resize(:2503); left<0: loop empty, argx/=0 saturates -> 111111 (15.75)
        c3 := to_ufixed(16, 3, -2);
        check(std_logic_vector(c3) = "111111", "to_ufixed(16, 3, -2) got " & to_string(c3));
        -- to_ufixed(17, 3, 0): body :2473-2518 low (left+1) bits of the integer into sresult(left downto 0); leftover bits saturate (:2496-2501) else resize(:2503); left<0: loop empty, argx/=0 saturates -> 1111 (15.0)
        c4 := to_ufixed(17, 3, 0);
        check(std_logic_vector(c4) = "1111", "to_ufixed(17, 3, 0) got " & to_string(c4));
        -- to_ufixed(7, 3, -3): body :2473-2518 low (left+1) bits of the integer into sresult(left downto 0); leftover bits saturate (:2496-2501) else resize(:2503); left<0: loop empty, argx/=0 saturates -> 0111000 (7.0)
        c5 := to_ufixed(7, 3, -3);
        check(std_logic_vector(c5) = "0111000", "to_ufixed(7, 3, -3) got " & to_string(c5));
        -- to_ufixed(1, -1, -3): body :2473-2518 low (left+1) bits of the integer into sresult(left downto 0); leftover bits saturate (:2496-2501) else resize(:2503); left<0: loop empty, argx/=0 saturates -> 111 (0.875)
        c6 := to_ufixed(1, -1, -3);
        check(std_logic_vector(c6) = "111", "to_ufixed(1, -1, -3) got " & to_string(c6));
        -- to_ufixed(255, 7, 0): body :2473-2518 low (left+1) bits of the integer into sresult(left downto 0); leftover bits saturate (:2496-2501) else resize(:2503); left<0: loop empty, argx/=0 saturates -> 11111111 (255.0)
        c7 := to_ufixed(255, 7, 0);
        check(std_logic_vector(c7) = "11111111", "to_ufixed(255, 7, 0) got " & to_string(c7));
        -- to_ufixed(1, 0, 0): body :2473-2518 low (left+1) bits of the integer into sresult(left downto 0); leftover bits saturate (:2496-2501) else resize(:2503); left<0: loop empty, argx/=0 saturates -> 1 (1.0)
        c8 := to_ufixed(1, 0, 0);
        check(std_logic_vector(c8) = "1", "to_ufixed(1, 0, 0) got " & to_string(c8));
        -- to_ufixed(2, 0, 0): body :2473-2518 low (left+1) bits of the integer into sresult(left downto 0); leftover bits saturate (:2496-2501) else resize(:2503); left<0: loop empty, argx/=0 saturates -> 1 (1.0)
        c9 := to_ufixed(2, 0, 0);
        check(std_logic_vector(c9) = "1", "to_ufixed(2, 0, 0) got " & to_string(c9));
        -- to_sfixed(-3, 3, -2): body :2520-2577 two's complement bits into sresult(left downto 0); truncated (argx/=0, left<0 or sign mismatch) saturates (not saturate when negative, :2557-2566) -> 110100 (-3.0)
        c10 := to_sfixed(-3, 3, -2);
        check(std_logic_vector(c10) = "110100", "to_sfixed(-3, 3, -2) got " & to_string(c10));
        -- to_sfixed(-8, 3, 0): body :2520-2577 two's complement bits into sresult(left downto 0); truncated (argx/=0, left<0 or sign mismatch) saturates (not saturate when negative, :2557-2566) -> 1000 (-8.0)
        c11 := to_sfixed(-8, 3, 0);
        check(std_logic_vector(c11) = "1000", "to_sfixed(-8, 3, 0) got " & to_string(c11));
        -- to_sfixed(7, 3, 0): body :2520-2577 two's complement bits into sresult(left downto 0); truncated (argx/=0, left<0 or sign mismatch) saturates (not saturate when negative, :2557-2566) -> 0111 (7.0)
        c12 := to_sfixed(7, 3, 0);
        check(std_logic_vector(c12) = "0111", "to_sfixed(7, 3, 0) got " & to_string(c12));
        -- to_sfixed(8, 3, 0): body :2520-2577 two's complement bits into sresult(left downto 0); truncated (argx/=0, left<0 or sign mismatch) saturates (not saturate when negative, :2557-2566) -> 0111 (7.0)
        c13 := to_sfixed(8, 3, 0);
        check(std_logic_vector(c13) = "0111", "to_sfixed(8, 3, 0) got " & to_string(c13));
        -- to_sfixed(-9, 3, 0): body :2520-2577 two's complement bits into sresult(left downto 0); truncated (argx/=0, left<0 or sign mismatch) saturates (not saturate when negative, :2557-2566) -> 1000 (-8.0)
        c14 := to_sfixed(-9, 3, 0);
        check(std_logic_vector(c14) = "1000", "to_sfixed(-9, 3, 0) got " & to_string(c14));
        -- to_sfixed(0, 3, -2): body :2520-2577 two's complement bits into sresult(left downto 0); truncated (argx/=0, left<0 or sign mismatch) saturates (not saturate when negative, :2557-2566) -> 000000 (0.0)
        c15 := to_sfixed(0, 3, -2);
        check(std_logic_vector(c15) = "000000", "to_sfixed(0, 3, -2) got " & to_string(c15));
        -- to_sfixed(5, 1, -2): body :2520-2577 two's complement bits into sresult(left downto 0); truncated (argx/=0, left<0 or sign mismatch) saturates (not saturate when negative, :2557-2566) -> 0111 (1.75)
        c16 := to_sfixed(5, 1, -2);
        check(std_logic_vector(c16) = "0111", "to_sfixed(5, 1, -2) got " & to_string(c16));
        -- to_sfixed(-1, 0, -2): body :2520-2577 two's complement bits into sresult(left downto 0); truncated (argx/=0, left<0 or sign mismatch) saturates (not saturate when negative, :2557-2566) -> 100 (-1.0)
        c17 := to_sfixed(-1, 0, -2);
        check(std_logic_vector(c17) = "100", "to_sfixed(-1, 0, -2) got " & to_string(c17));
        -- to_sfixed(1, -1, -3): body :2520-2577 two's complement bits into sresult(left downto 0); truncated (argx/=0, left<0 or sign mismatch) saturates (not saturate when negative, :2557-2566) -> 011 (0.375)
        c18 := to_sfixed(1, -1, -3);
        check(std_logic_vector(c18) = "011", "to_sfixed(1, -1, -3) got " & to_string(c18));
        -- to_sfixed(-1, -1, -3): body :2520-2577 two's complement bits into sresult(left downto 0); truncated (argx/=0, left<0 or sign mismatch) saturates (not saturate when negative, :2557-2566) -> 100 (-0.5)
        c19 := to_sfixed(-1, -1, -3);
        check(std_logic_vector(c19) = "100", "to_sfixed(-1, -1, -3) got " & to_string(c19));
        -- to_sfixed(100, 7, 0): body :2520-2577 two's complement bits into sresult(left downto 0); truncated (argx/=0, left<0 or sign mismatch) saturates (not saturate when negative, :2557-2566) -> 01100100 (100.0)
        c20 := to_sfixed(100, 7, 0);
        check(std_logic_vector(c20) = "01100100", "to_sfixed(100, 7, 0) got " & to_string(c20));
        -- to_sfixed(-128, 7, 0): body :2520-2577 two's complement bits into sresult(left downto 0); truncated (argx/=0, left<0 or sign mismatch) saturates (not saturate when negative, :2557-2566) -> 10000000 (-128.0)
        c21 := to_sfixed(-128, 7, 0);
        check(std_logic_vector(c21) = "10000000", "to_sfixed(-128, 7, 0) got " & to_string(c21));
        -- to_sfixed(-129, 7, 0): body :2520-2577 two's complement bits into sresult(left downto 0); truncated (argx/=0, left<0 or sign mismatch) saturates (not saturate when negative, :2557-2566) -> 10000000 (-128.0)
        c22 := to_sfixed(-129, 7, 0);
        check(std_logic_vector(c22) = "10000000", "to_sfixed(-129, 7, 0) got " & to_string(c22));
        szu := "000000"; szs := "00000000";
        -- to_ufixed(6, szu): body :2696-2719 size_res form = (size_res'high, size_res'low) -> 011000 (6.0)
        c23 := to_ufixed(6, szu);
        check(std_logic_vector(c23) = "011000", "to_ufixed(6, szu) got " & to_string(c23));
        -- to_sfixed(-6, szs): size_res form (4 downto -3), as :2757 -> 11010000 (-6.0)
        c24 := to_sfixed(-6, szs);
        check(std_logic_vector(c24) = "11010000", "to_sfixed(-6, szs) got " & to_string(c24));
        if ok then report "PASS"; end if;
        wait;
    end process;
end architecture;
