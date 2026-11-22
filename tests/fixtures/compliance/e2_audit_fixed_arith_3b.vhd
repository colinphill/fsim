-- fsim: top=e2_audit_fixed_arith_3b(test) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- BD2 E2 D-a2 audit of IEEE.FIXED_GENERIC_PKG (TO_UFIXED(REAL)/TO_SFIXED(REAL): round_fixed on three guard bits, saturation).
-- Expected values are derived from the package body
-- third_party/ieee-derived/2008/ieee/fixed_generic_pkg-body.vhdl (IEEE 1076-2019 G.4);
-- each check's comment cites the body lines of the algorithm and the derivation.
-- The body is the formal definition: a native value that differs from it is a bug.
library ieee;
use ieee.std_logic_1164.all;
use ieee.numeric_std.all;
use ieee.fixed_float_types.all;
use ieee.fixed_pkg.all;
entity e2_audit_fixed_arith_3b is
end entity;

architecture test of e2_audit_fixed_arith_3b is

begin
    process
        variable ok : boolean := true;
        procedure check (cond : boolean; msg : string) is
        begin
            assert cond report msg severity error;
            if not cond then ok := false; end if;
        end procedure;
        variable c35 : ufixed(3 downto -2);
        variable c36 : ufixed(3 downto -3);
        variable c37 : ufixed(3 downto -2);
        variable c38 : ufixed(3 downto -2);
        variable c39 : ufixed(3 downto -2);
        variable c40 : ufixed(3 downto -1);
        variable c41 : ufixed(3 downto -1);
        variable c42 : ufixed(3 downto -1);
        variable c43 : ufixed(3 downto -2);
        variable c44 : ufixed(3 downto -2);
        variable c45 : ufixed(3 downto -2);
        variable c46 : ufixed(3 downto -2);
        variable c47 : ufixed(3 downto -2);
        variable c48 : ufixed(1 downto -2);
        variable c49 : ufixed(1 downto -1);
        variable c50 : ufixed(0 downto -1);
        variable c51 : ufixed(0 downto -1);
        variable c52 : ufixed(2 downto -3);
        variable c53 : sfixed(3 downto -2);
        variable c54 : sfixed(3 downto -2);
        variable c55 : sfixed(0 downto -1);
        variable c56 : sfixed(3 downto -1);
        variable c57 : sfixed(3 downto -2);
        variable c58 : sfixed(3 downto -2);
        variable c59 : sfixed(3 downto -2);
        variable c60 : sfixed(3 downto -2);
        variable c61 : sfixed(3 downto -2);
        variable c62 : sfixed(3 downto -2);
        variable c63 : sfixed(3 downto -2);
        variable c64 : sfixed(3 downto -1);
        variable c65 : sfixed(3 downto -1);
        variable c66 : sfixed(3 downto -2);
        variable c67 : sfixed(0 downto -3);
        variable c68 : sfixed(1 downto -1);
        variable c69 : sfixed(1 downto -1);
    begin
        -- to_ufixed(1.5, 3, -2): body :2579-2635 truncated bits to 3 guard bits below right, then round_fixed(remainder = guard bits) :2626-2631; >= 2**(left+1) saturates -> 000110 (1.5)
        c35 := to_ufixed(1.5, 3, -2);
        check(std_logic_vector(c35) = "000110", "to_ufixed(1.5, 3, -2) got " & to_string(c35));
        -- to_ufixed(0.3125, 3, -3): body :2579-2635 truncated bits to 3 guard bits below right, then round_fixed(remainder = guard bits) :2626-2631; >= 2**(left+1) saturates -> 0000010 (0.25)
        c36 := to_ufixed(0.3125, 3, -3);
        check(std_logic_vector(c36) = "0000010", "to_ufixed(0.3125, 3, -3) got " & to_string(c36));
        -- to_ufixed(5.3, 3, -2): body :2579-2635 truncated bits to 3 guard bits below right, then round_fixed(remainder = guard bits) :2626-2631; >= 2**(left+1) saturates -> 010101 (5.25)
        c37 := to_ufixed(5.3, 3, -2);
        check(std_logic_vector(c37) = "010101", "to_ufixed(5.3, 3, -2) got " & to_string(c37));
        -- to_ufixed(0.125, 3, -2): body :2579-2635 truncated bits to 3 guard bits below right, then round_fixed(remainder = guard bits) :2626-2631; >= 2**(left+1) saturates -> 000000 (0.0)
        c38 := to_ufixed(0.125, 3, -2);
        check(std_logic_vector(c38) = "000000", "to_ufixed(0.125, 3, -2) got " & to_string(c38));
        -- to_ufixed(0.375, 3, -2): body :2579-2635 truncated bits to 3 guard bits below right, then round_fixed(remainder = guard bits) :2626-2631; >= 2**(left+1) saturates -> 000010 (0.5)
        c39 := to_ufixed(0.375, 3, -2);
        check(std_logic_vector(c39) = "000010", "to_ufixed(0.375, 3, -2) got " & to_string(c39));
        -- to_ufixed(0.2501, 3, -1): body :2579-2635 truncated bits to 3 guard bits below right, then round_fixed(remainder = guard bits) :2626-2631; >= 2**(left+1) saturates -> 00000 (0.0)
        c40 := to_ufixed(0.2501, 3, -1);
        check(std_logic_vector(c40) = "00000", "to_ufixed(0.2501, 3, -1) got " & to_string(c40));
        -- to_ufixed(0.2499, 3, -1): body :2579-2635 truncated bits to 3 guard bits below right, then round_fixed(remainder = guard bits) :2626-2631; >= 2**(left+1) saturates -> 00000 (0.0)
        c41 := to_ufixed(0.2499, 3, -1);
        check(std_logic_vector(c41) = "00000", "to_ufixed(0.2499, 3, -1) got " & to_string(c41));
        -- to_ufixed(0.7501, 3, -1): body :2579-2635 truncated bits to 3 guard bits below right, then round_fixed(remainder = guard bits) :2626-2631; >= 2**(left+1) saturates -> 00010 (1.0)
        c42 := to_ufixed(0.7501, 3, -1);
        check(std_logic_vector(c42) = "00010", "to_ufixed(0.7501, 3, -1) got " & to_string(c42));
        -- to_ufixed(0.625, 3, -2): body :2579-2635 truncated bits to 3 guard bits below right, then round_fixed(remainder = guard bits) :2626-2631; >= 2**(left+1) saturates -> 000010 (0.5)
        c43 := to_ufixed(0.625, 3, -2);
        check(std_logic_vector(c43) = "000010", "to_ufixed(0.625, 3, -2) got " & to_string(c43));
        -- to_ufixed(0.0625, 3, -2): body :2579-2635 truncated bits to 3 guard bits below right, then round_fixed(remainder = guard bits) :2626-2631; >= 2**(left+1) saturates -> 000000 (0.0)
        c44 := to_ufixed(0.0625, 3, -2);
        check(std_logic_vector(c44) = "000000", "to_ufixed(0.0625, 3, -2) got " & to_string(c44));
        -- to_ufixed(15.99, 3, -2): body :2579-2635 truncated bits to 3 guard bits below right, then round_fixed(remainder = guard bits) :2626-2631; >= 2**(left+1) saturates -> 111111 (15.75)
        c45 := to_ufixed(15.99, 3, -2);
        check(std_logic_vector(c45) = "111111", "to_ufixed(15.99, 3, -2) got " & to_string(c45));
        -- to_ufixed(16.0, 3, -2): body :2579-2635 truncated bits to 3 guard bits below right, then round_fixed(remainder = guard bits) :2626-2631; >= 2**(left+1) saturates -> 111111 (15.75)
        c46 := to_ufixed(16.0, 3, -2);
        check(std_logic_vector(c46) = "111111", "to_ufixed(16.0, 3, -2) got " & to_string(c46));
        -- to_ufixed(20.0, 3, -2): body :2579-2635 truncated bits to 3 guard bits below right, then round_fixed(remainder = guard bits) :2626-2631; >= 2**(left+1) saturates -> 111111 (15.75)
        c47 := to_ufixed(20.0, 3, -2);
        check(std_logic_vector(c47) = "111111", "to_ufixed(20.0, 3, -2) got " & to_string(c47));
        -- to_ufixed(2.75, 1, -2): body :2579-2635 truncated bits to 3 guard bits below right, then round_fixed(remainder = guard bits) :2626-2631; >= 2**(left+1) saturates -> 1011 (2.75)
        c48 := to_ufixed(2.75, 1, -2);
        check(std_logic_vector(c48) = "1011", "to_ufixed(2.75, 1, -2) got " & to_string(c48));
        -- to_ufixed(3.9, 1, -1): body :2579-2635 truncated bits to 3 guard bits below right, then round_fixed(remainder = guard bits) :2626-2631; >= 2**(left+1) saturates -> 111 (3.5)
        c49 := to_ufixed(3.9, 1, -1);
        check(std_logic_vector(c49) = "111", "to_ufixed(3.9, 1, -1) got " & to_string(c49));
        -- to_ufixed(0.51, 0, -1): body :2579-2635 truncated bits to 3 guard bits below right, then round_fixed(remainder = guard bits) :2626-2631; >= 2**(left+1) saturates -> 01 (0.5)
        c50 := to_ufixed(0.51, 0, -1);
        check(std_logic_vector(c50) = "01", "to_ufixed(0.51, 0, -1) got " & to_string(c50));
        -- to_ufixed(0.76, 0, -1): body :2579-2635 truncated bits to 3 guard bits below right, then round_fixed(remainder = guard bits) :2626-2631; >= 2**(left+1) saturates -> 10 (1.0)
        c51 := to_ufixed(0.76, 0, -1);
        check(std_logic_vector(c51) = "10", "to_ufixed(0.76, 0, -1) got " & to_string(c51));
        -- to_ufixed(1.0625, 2, -3): body :2579-2635 truncated bits to 3 guard bits below right, then round_fixed(remainder = guard bits) :2626-2631; >= 2**(left+1) saturates -> 001000 (1.0)
        c52 := to_ufixed(1.0625, 2, -3);
        check(std_logic_vector(c52) = "001000", "to_ufixed(1.0625, 2, -3) got " & to_string(c52));
        -- to_sfixed(1.5, 3, -2): body :2637-2694 abs value bits (3 guard bits), negated in two's complement when arg<0 (:2682), then round_fixed on the two's complement :2686-2691; |arg| out of (-2**left, 2**left) saturates -> 000110 (1.5)
        c53 := to_sfixed(1.5, 3, -2);
        check(std_logic_vector(c53) = "000110", "to_sfixed(1.5, 3, -2) got " & to_string(c53));
        -- to_sfixed(-1.5, 3, -2): body :2637-2694 abs value bits (3 guard bits), negated in two's complement when arg<0 (:2682), then round_fixed on the two's complement :2686-2691; |arg| out of (-2**left, 2**left) saturates -> 111010 (-1.5)
        c54 := to_sfixed(-1.5, 3, -2);
        check(std_logic_vector(c54) = "111010", "to_sfixed(-1.5, 3, -2) got " & to_string(c54));
        -- to_sfixed(-0.2501, 0, -1): body :2637-2694 abs value bits (3 guard bits), negated in two's complement when arg<0 (:2682), then round_fixed on the two's complement :2686-2691; |arg| out of (-2**left, 2**left) saturates -> 00 (0.0)
        c55 := to_sfixed(-0.2501, 0, -1);
        check(std_logic_vector(c55) = "00", "to_sfixed(-0.2501, 0, -1) got " & to_string(c55));
        -- to_sfixed(0.2501, 3, -1): body :2637-2694 abs value bits (3 guard bits), negated in two's complement when arg<0 (:2682), then round_fixed on the two's complement :2686-2691; |arg| out of (-2**left, 2**left) saturates -> 00000 (0.0)
        c56 := to_sfixed(0.2501, 3, -1);
        check(std_logic_vector(c56) = "00000", "to_sfixed(0.2501, 3, -1) got " & to_string(c56));
        -- to_sfixed(-0.375, 3, -2): body :2637-2694 abs value bits (3 guard bits), negated in two's complement when arg<0 (:2682), then round_fixed on the two's complement :2686-2691; |arg| out of (-2**left, 2**left) saturates -> 111110 (-0.5)
        c57 := to_sfixed(-0.375, 3, -2);
        check(std_logic_vector(c57) = "111110", "to_sfixed(-0.375, 3, -2) got " & to_string(c57));
        -- to_sfixed(-0.125, 3, -2): body :2637-2694 abs value bits (3 guard bits), negated in two's complement when arg<0 (:2682), then round_fixed on the two's complement :2686-2691; |arg| out of (-2**left, 2**left) saturates -> 000000 (0.0)
        c58 := to_sfixed(-0.125, 3, -2);
        check(std_logic_vector(c58) = "000000", "to_sfixed(-0.125, 3, -2) got " & to_string(c58));
        -- to_sfixed(0.125, 3, -2): body :2637-2694 abs value bits (3 guard bits), negated in two's complement when arg<0 (:2682), then round_fixed on the two's complement :2686-2691; |arg| out of (-2**left, 2**left) saturates -> 000000 (0.0)
        c59 := to_sfixed(0.125, 3, -2);
        check(std_logic_vector(c59) = "000000", "to_sfixed(0.125, 3, -2) got " & to_string(c59));
        -- to_sfixed(-8.0, 3, -2): body :2637-2694 abs value bits (3 guard bits), negated in two's complement when arg<0 (:2682), then round_fixed on the two's complement :2686-2691; |arg| out of (-2**left, 2**left) saturates -> 100000 (-8.0)
        c60 := to_sfixed(-8.0, 3, -2);
        check(std_logic_vector(c60) = "100000", "to_sfixed(-8.0, 3, -2) got " & to_string(c60));
        -- to_sfixed(8.0, 3, -2): body :2637-2694 abs value bits (3 guard bits), negated in two's complement when arg<0 (:2682), then round_fixed on the two's complement :2686-2691; |arg| out of (-2**left, 2**left) saturates -> 011111 (7.75)
        c61 := to_sfixed(8.0, 3, -2);
        check(std_logic_vector(c61) = "011111", "to_sfixed(8.0, 3, -2) got " & to_string(c61));
        -- to_sfixed(7.99, 3, -2): body :2637-2694 abs value bits (3 guard bits), negated in two's complement when arg<0 (:2682), then round_fixed on the two's complement :2686-2691; |arg| out of (-2**left, 2**left) saturates -> 011111 (7.75)
        c62 := to_sfixed(7.99, 3, -2);
        check(std_logic_vector(c62) = "011111", "to_sfixed(7.99, 3, -2) got " & to_string(c62));
        -- to_sfixed(-8.1, 3, -2): body :2637-2694 abs value bits (3 guard bits), negated in two's complement when arg<0 (:2682), then round_fixed on the two's complement :2686-2691; |arg| out of (-2**left, 2**left) saturates -> 100000 (-8.0)
        c63 := to_sfixed(-8.1, 3, -2);
        check(std_logic_vector(c63) = "100000", "to_sfixed(-8.1, 3, -2) got " & to_string(c63));
        -- to_sfixed(3.3, 3, -1): body :2637-2694 abs value bits (3 guard bits), negated in two's complement when arg<0 (:2682), then round_fixed on the two's complement :2686-2691; |arg| out of (-2**left, 2**left) saturates -> 00110 (3.0)
        c64 := to_sfixed(3.3, 3, -1);
        check(std_logic_vector(c64) = "00110", "to_sfixed(3.3, 3, -1) got " & to_string(c64));
        -- to_sfixed(-3.3, 3, -1): body :2637-2694 abs value bits (3 guard bits), negated in two's complement when arg<0 (:2682), then round_fixed on the two's complement :2686-2691; |arg| out of (-2**left, 2**left) saturates -> 11010 (-3.0)
        c65 := to_sfixed(-3.3, 3, -1);
        check(std_logic_vector(c65) = "11010", "to_sfixed(-3.3, 3, -1) got " & to_string(c65));
        -- to_sfixed(-0.0625, 3, -2): body :2637-2694 abs value bits (3 guard bits), negated in two's complement when arg<0 (:2682), then round_fixed on the two's complement :2686-2691; |arg| out of (-2**left, 2**left) saturates -> 000000 (0.0)
        c66 := to_sfixed(-0.0625, 3, -2);
        check(std_logic_vector(c66) = "000000", "to_sfixed(-0.0625, 3, -2) got " & to_string(c66));
        -- to_sfixed(0.9375, 0, -3): body :2637-2694 abs value bits (3 guard bits), negated in two's complement when arg<0 (:2682), then round_fixed on the two's complement :2686-2691; |arg| out of (-2**left, 2**left) saturates -> 0111 (0.875)
        c67 := to_sfixed(0.9375, 0, -3);
        check(std_logic_vector(c67) = "0111", "to_sfixed(0.9375, 0, -3) got " & to_string(c67));
        -- to_sfixed(-0.5001, 1, -1): body :2637-2694 abs value bits (3 guard bits), negated in two's complement when arg<0 (:2682), then round_fixed on the two's complement :2686-2691; |arg| out of (-2**left, 2**left) saturates -> 111 (-0.5)
        c68 := to_sfixed(-0.5001, 1, -1);
        check(std_logic_vector(c68) = "111", "to_sfixed(-0.5001, 1, -1) got " & to_string(c68));
        -- to_sfixed(-0.7501, 1, -1): body :2637-2694 abs value bits (3 guard bits), negated in two's complement when arg<0 (:2682), then round_fixed on the two's complement :2686-2691; |arg| out of (-2**left, 2**left) saturates -> 110 (-1.0)
        c69 := to_sfixed(-0.7501, 1, -1);
        check(std_logic_vector(c69) = "110", "to_sfixed(-0.7501, 1, -1) got " & to_string(c69));
        if ok then report "PASS"; end if;
        wait;
    end process;
end architecture;
