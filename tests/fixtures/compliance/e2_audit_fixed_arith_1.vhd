-- fsim: top=e2_audit_fixed_arith_1(test) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- BD2 E2 D-a2 audit of IEEE.FIXED_GENERIC_PKG (operators + - * unary - abs, mixed REAL/INTEGER operands, result ranges).
-- Expected values are derived from the package body
-- third_party/ieee-derived/2008/ieee/fixed_generic_pkg-body.vhdl (IEEE 1076-2019 G.4);
-- each check's comment cites the body lines of the algorithm and the derivation.
-- The body is the formal definition: a native value that differs from it is a bug.
library ieee;
use ieee.std_logic_1164.all;
use ieee.numeric_std.all;
use ieee.fixed_float_types.all;
use ieee.fixed_pkg.all;
entity e2_audit_fixed_arith_1 is
end entity;

architecture test of e2_audit_fixed_arith_1 is
    -- distinct names: with hi/lo overloaded on ufixed and sfixed fsim reports FSIM-ELAB-VHOVER-001
    -- for an operator-call argument (reported to the lead; not a value check)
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
        variable uc : ufixed(-1 downto -4);
        variable ud : ufixed(1 downto 1);
        variable ue : ufixed(3 downto -2);
        variable sa : sfixed(3 downto -2);
        variable sb : sfixed(2 downto -3);
        variable sc : sfixed(-1 downto -4);
        variable sd : sfixed(1 downto 1);
        variable se : sfixed(3 downto -2);
        variable sf : sfixed(3 downto -2);
        variable r1 : ufixed(4 downto -3);
        variable r2 : ufixed(4 downto -3);
        variable r3 : ufixed(6 downto -5);
        variable r4 : ufixed(4 downto -4);
        variable r5 : ufixed(4 downto -4);
        variable r6 : ufixed(3 downto -6);
        variable r7 : ufixed(4 downto -3);
        variable r8 : ufixed(4 downto -3);
        variable r9 : ufixed(6 downto -5);
        variable r10 : ufixed(4 downto -2);
        variable r11 : ufixed(4 downto -2);
        variable r12 : ufixed(5 downto -1);
        variable r13 : ufixed(4 downto -2);
        variable r14 : ufixed(4 downto -2);
        variable r15 : ufixed(7 downto -4);
        variable r16 : ufixed(4 downto -2);
        variable r17 : ufixed(4 downto -2);
        variable r18 : ufixed(7 downto -4);
        variable r19 : sfixed(4 downto -3);
        variable r20 : sfixed(4 downto -3);
        variable r21 : sfixed(6 downto -5);
        variable r22 : sfixed(4 downto -4);
        variable r23 : sfixed(4 downto -4);
        variable r24 : sfixed(3 downto -6);
        variable r25 : sfixed(4 downto -3);
        variable r26 : sfixed(4 downto -3);
        variable r27 : sfixed(6 downto -5);
        variable r28 : sfixed(4 downto -2);
        variable r29 : sfixed(4 downto -2);
        variable r30 : sfixed(5 downto -1);
        variable r31 : sfixed(4 downto -2);
        variable r32 : sfixed(4 downto -2);
        variable r33 : sfixed(7 downto -4);
        variable r34 : sfixed(4 downto -2);
        variable r35 : sfixed(4 downto -2);
        variable r36 : sfixed(7 downto -4);
        variable r37 : sfixed(4 downto -2);
        variable r38 : sfixed(4 downto -2);
        variable r39 : sfixed(7 downto -4);
        variable r40 : ufixed(4 downto -2);
        variable r41 : ufixed(4 downto -2);
        variable r42 : ufixed(7 downto -2);
        variable r43 : ufixed(7 downto -2);
        variable r44 : ufixed(3 downto -3);
        variable r45 : ufixed(3 downto -3);
        variable r46 : ufixed(2 downto 0);
        variable r47 : ufixed(2 downto 0);
        variable r48 : ufixed(3 downto 1);
        variable r49 : ufixed(3 downto 1);
        variable r50 : ufixed(4 downto -2);
        variable r51 : ufixed(4 downto -2);
        variable r52 : sfixed(4 downto -2);
        variable r53 : sfixed(7 downto -2);
        variable r54 : sfixed(3 downto -3);
        variable r55 : sfixed(7 downto -2);
        variable r56 : ufixed(4 downto -2);
        variable r57 : ufixed(7 downto -4);
        variable r58 : ufixed(0 downto -4);
        variable r59 : ufixed(5 downto -6);
        variable r60 : sfixed(4 downto -2);
        variable r61 : sfixed(7 downto -4);
        variable r62 : sfixed(0 downto -4);
        variable r63 : sfixed(5 downto -6);
        variable r64 : sfixed(4 downto -2);
    begin
        ua := "010110";  -- value 5.5
        ub := "100111";  -- value 4.875
        uc := "1011";  -- value 0.6875
        ud := "1";  -- value 2.0
        ue := "111111";  -- value 15.75
        sa := "010110";  -- value 5.5
        sb := "100111";  -- value -3.125
        sc := "1011";  -- value -0.3125
        sd := "0";  -- value 0.0
        se := "100000";  -- value -8.0
        sf := "111111";  -- value -0.25
        
        -- ua + ub: 5.5 + 4.875; body :437-460: operands resize to (4 downto -3) exactly, numeric_std "+" modulo 2**8; = 01010011
        r1 := ua + ub;
        check(std_logic_vector(r1) = "01010011" and hiu(ua + ub) = 4 and lou(ua + ub) = -3, "ua + ub got " & to_string(r1));
        -- ua - ub: 5.5 - 4.875; body :486-509: operands resize to (4 downto -3) exactly, numeric_std "-" modulo 2**8; = 00000101
        r2 := ua - ub;
        check(std_logic_vector(r2) = "00000101" and hiu(ua - ub) = 4 and lou(ua - ub) = -3, "ua - ub got " & to_string(r2));
        -- ua * ub: 5.5 * 4.875; body :534-554: lslv*rslv, result (6 downto -5) = (a+c+1 downto b+d); = 001101011010
        r3 := ua * ub;
        check(std_logic_vector(r3) = "001101011010" and hiu(ua * ub) = 6 and lou(ua * ub) = -5, "ua * ub got " & to_string(r3));
        -- ua + uc: 5.5 + 0.6875; body :437-460: operands resize to (4 downto -4) exactly, numeric_std "+" modulo 2**9; = 001100011
        r4 := ua + uc;
        check(std_logic_vector(r4) = "001100011" and hiu(ua + uc) = 4 and lou(ua + uc) = -4, "ua + uc got " & to_string(r4));
        -- ua - uc: 5.5 - 0.6875; body :486-509: operands resize to (4 downto -4) exactly, numeric_std "-" modulo 2**9; = 001001101
        r5 := ua - uc;
        check(std_logic_vector(r5) = "001001101" and hiu(ua - uc) = 4 and lou(ua - uc) = -4, "ua - uc got " & to_string(r5));
        -- ua * uc: 5.5 * 0.6875; body :534-554: lslv*rslv, result (3 downto -6) = (a+c+1 downto b+d); = 0011110010
        r6 := ua * uc;
        check(std_logic_vector(r6) = "0011110010" and hiu(ua * uc) = 3 and lou(ua * uc) = -6, "ua * uc got " & to_string(r6));
        -- ub + ue: 4.875 + 15.75; body :437-460: operands resize to (4 downto -3) exactly, numeric_std "+" modulo 2**8; = 10100101
        r7 := ub + ue;
        check(std_logic_vector(r7) = "10100101" and hiu(ub + ue) = 4 and lou(ub + ue) = -3, "ub + ue got " & to_string(r7));
        -- ub - ue: 4.875 - 15.75; body :486-509: operands resize to (4 downto -3) exactly, numeric_std "-" modulo 2**8; = 10101001
        r8 := ub - ue;
        check(std_logic_vector(r8) = "10101001" and hiu(ub - ue) = 4 and lou(ub - ue) = -3, "ub - ue got " & to_string(r8));
        -- ub * ue: 4.875 * 15.75; body :534-554: lslv*rslv, result (6 downto -5) = (a+c+1 downto b+d); = 100110011001
        r9 := ub * ue;
        check(std_logic_vector(r9) = "100110011001" and hiu(ub * ue) = 6 and lou(ub * ue) = -5, "ub * ue got " & to_string(r9));
        -- ud + ua: 2.0 + 5.5; body :437-460: operands resize to (4 downto -2) exactly, numeric_std "+" modulo 2**7; = 0011110
        r10 := ud + ua;
        check(std_logic_vector(r10) = "0011110" and hiu(ud + ua) = 4 and lou(ud + ua) = -2, "ud + ua got " & to_string(r10));
        -- ud - ua: 2.0 - 5.5; body :486-509: operands resize to (4 downto -2) exactly, numeric_std "-" modulo 2**7; = 1110010
        r11 := ud - ua;
        check(std_logic_vector(r11) = "1110010" and hiu(ud - ua) = 4 and lou(ud - ua) = -2, "ud - ua got " & to_string(r11));
        -- ud * ua: 2.0 * 5.5; body :534-554: lslv*rslv, result (5 downto -1) = (a+c+1 downto b+d); = 0010110
        r12 := ud * ua;
        check(std_logic_vector(r12) = "0010110" and hiu(ud * ua) = 5 and lou(ud * ua) = -1, "ud * ua got " & to_string(r12));
        -- ue + ue: 15.75 + 15.75; body :437-460: operands resize to (4 downto -2) exactly, numeric_std "+" modulo 2**7; = 1111110
        r13 := ue + ue;
        check(std_logic_vector(r13) = "1111110" and hiu(ue + ue) = 4 and lou(ue + ue) = -2, "ue + ue got " & to_string(r13));
        -- ue - ue: 15.75 - 15.75; body :486-509: operands resize to (4 downto -2) exactly, numeric_std "-" modulo 2**7; = 0000000
        r14 := ue - ue;
        check(std_logic_vector(r14) = "0000000" and hiu(ue - ue) = 4 and lou(ue - ue) = -2, "ue - ue got " & to_string(r14));
        -- ue * ue: 15.75 * 15.75; body :534-554: lslv*rslv, result (7 downto -4) = (a+c+1 downto b+d); = 111110000001
        r15 := ue * ue;
        check(std_logic_vector(r15) = "111110000001" and hiu(ue * ue) = 7 and lou(ue * ue) = -4, "ue * ue got " & to_string(r15));
        -- ua + ua: 5.5 + 5.5; body :437-460: operands resize to (4 downto -2) exactly, numeric_std "+" modulo 2**7; = 0101100
        r16 := ua + ua;
        check(std_logic_vector(r16) = "0101100" and hiu(ua + ua) = 4 and lou(ua + ua) = -2, "ua + ua got " & to_string(r16));
        -- ua - ua: 5.5 - 5.5; body :486-509: operands resize to (4 downto -2) exactly, numeric_std "-" modulo 2**7; = 0000000
        r17 := ua - ua;
        check(std_logic_vector(r17) = "0000000" and hiu(ua - ua) = 4 and lou(ua - ua) = -2, "ua - ua got " & to_string(r17));
        -- ua * ua: 5.5 * 5.5; body :534-554: lslv*rslv, result (7 downto -4) = (a+c+1 downto b+d); = 000111100100
        r18 := ua * ua;
        check(std_logic_vector(r18) = "000111100100" and hiu(ua * ua) = 7 and lou(ua * ua) = -4, "ua * ua got " & to_string(r18));
        -- sa + sb: 5.5 + -3.125; body :462-484: operands resize to (4 downto -3) exactly, numeric_std "+" modulo 2**8; = 00010011
        r19 := sa + sb;
        check(std_logic_vector(r19) = "00010011" and his(sa + sb) = 4 and los(sa + sb) = -3, "sa + sb got " & to_string(r19));
        -- sa - sb: 5.5 - -3.125; body :511-532: operands resize to (4 downto -3) exactly, numeric_std "-" modulo 2**8; = 01000101
        r20 := sa - sb;
        check(std_logic_vector(r20) = "01000101" and his(sa - sb) = 4 and los(sa - sb) = -3, "sa - sb got " & to_string(r20));
        -- sa * sb: 5.5 * -3.125; body :555-574: lslv*rslv, result (6 downto -5) = (a+c+1 downto b+d); = 110111011010
        r21 := sa * sb;
        check(std_logic_vector(r21) = "110111011010" and his(sa * sb) = 6 and los(sa * sb) = -5, "sa * sb got " & to_string(r21));
        -- sa + sc: 5.5 + -0.3125; body :462-484: operands resize to (4 downto -4) exactly, numeric_std "+" modulo 2**9; = 001010011
        r22 := sa + sc;
        check(std_logic_vector(r22) = "001010011" and his(sa + sc) = 4 and los(sa + sc) = -4, "sa + sc got " & to_string(r22));
        -- sa - sc: 5.5 - -0.3125; body :511-532: operands resize to (4 downto -4) exactly, numeric_std "-" modulo 2**9; = 001011101
        r23 := sa - sc;
        check(std_logic_vector(r23) = "001011101" and his(sa - sc) = 4 and los(sa - sc) = -4, "sa - sc got " & to_string(r23));
        -- sa * sc: 5.5 * -0.3125; body :555-574: lslv*rslv, result (3 downto -6) = (a+c+1 downto b+d); = 1110010010
        r24 := sa * sc;
        check(std_logic_vector(r24) = "1110010010" and his(sa * sc) = 3 and los(sa * sc) = -6, "sa * sc got " & to_string(r24));
        -- sb + se: -3.125 + -8.0; body :462-484: operands resize to (4 downto -3) exactly, numeric_std "+" modulo 2**8; = 10100111
        r25 := sb + se;
        check(std_logic_vector(r25) = "10100111" and his(sb + se) = 4 and los(sb + se) = -3, "sb + se got " & to_string(r25));
        -- sb - se: -3.125 - -8.0; body :511-532: operands resize to (4 downto -3) exactly, numeric_std "-" modulo 2**8; = 00100111
        r26 := sb - se;
        check(std_logic_vector(r26) = "00100111" and his(sb - se) = 4 and los(sb - se) = -3, "sb - se got " & to_string(r26));
        -- sb * se: -3.125 * -8.0; body :555-574: lslv*rslv, result (6 downto -5) = (a+c+1 downto b+d); = 001100100000
        r27 := sb * se;
        check(std_logic_vector(r27) = "001100100000" and his(sb * se) = 6 and los(sb * se) = -5, "sb * se got " & to_string(r27));
        -- sd + sa: 0.0 + 5.5; body :462-484: operands resize to (4 downto -2) exactly, numeric_std "+" modulo 2**7; = 0010110
        r28 := sd + sa;
        check(std_logic_vector(r28) = "0010110" and his(sd + sa) = 4 and los(sd + sa) = -2, "sd + sa got " & to_string(r28));
        -- sd - sa: 0.0 - 5.5; body :511-532: operands resize to (4 downto -2) exactly, numeric_std "-" modulo 2**7; = 1101010
        r29 := sd - sa;
        check(std_logic_vector(r29) = "1101010" and his(sd - sa) = 4 and los(sd - sa) = -2, "sd - sa got " & to_string(r29));
        -- sd * sa: 0.0 * 5.5; body :555-574: lslv*rslv, result (5 downto -1) = (a+c+1 downto b+d); = 0000000
        r30 := sd * sa;
        check(std_logic_vector(r30) = "0000000" and his(sd * sa) = 5 and los(sd * sa) = -1, "sd * sa got " & to_string(r30));
        -- se + se: -8.0 + -8.0; body :462-484: operands resize to (4 downto -2) exactly, numeric_std "+" modulo 2**7; = 1000000
        r31 := se + se;
        check(std_logic_vector(r31) = "1000000" and his(se + se) = 4 and los(se + se) = -2, "se + se got " & to_string(r31));
        -- se - se: -8.0 - -8.0; body :511-532: operands resize to (4 downto -2) exactly, numeric_std "-" modulo 2**7; = 0000000
        r32 := se - se;
        check(std_logic_vector(r32) = "0000000" and his(se - se) = 4 and los(se - se) = -2, "se - se got " & to_string(r32));
        -- se * se: -8.0 * -8.0; body :555-574: lslv*rslv, result (7 downto -4) = (a+c+1 downto b+d); = 010000000000
        r33 := se * se;
        check(std_logic_vector(r33) = "010000000000" and his(se * se) = 7 and los(se * se) = -4, "se * se got " & to_string(r33));
        -- sf + sa: -0.25 + 5.5; body :462-484: operands resize to (4 downto -2) exactly, numeric_std "+" modulo 2**7; = 0010101
        r34 := sf + sa;
        check(std_logic_vector(r34) = "0010101" and his(sf + sa) = 4 and los(sf + sa) = -2, "sf + sa got " & to_string(r34));
        -- sf - sa: -0.25 - 5.5; body :511-532: operands resize to (4 downto -2) exactly, numeric_std "-" modulo 2**7; = 1101001
        r35 := sf - sa;
        check(std_logic_vector(r35) = "1101001" and his(sf - sa) = 4 and los(sf - sa) = -2, "sf - sa got " & to_string(r35));
        -- sf * sa: -0.25 * 5.5; body :555-574: lslv*rslv, result (7 downto -4) = (a+c+1 downto b+d); = 111111101010
        r36 := sf * sa;
        check(std_logic_vector(r36) = "111111101010" and his(sf * sa) = 7 and los(sf * sa) = -4, "sf * sa got " & to_string(r36));
        -- se + sf: -8.0 + -0.25; body :462-484: operands resize to (4 downto -2) exactly, numeric_std "+" modulo 2**7; = 1011111
        r37 := se + sf;
        check(std_logic_vector(r37) = "1011111" and his(se + sf) = 4 and los(se + sf) = -2, "se + sf got " & to_string(r37));
        -- se - sf: -8.0 - -0.25; body :511-532: operands resize to (4 downto -2) exactly, numeric_std "-" modulo 2**7; = 1100001
        r38 := se - sf;
        check(std_logic_vector(r38) = "1100001" and his(se - sf) = 4 and los(se - sf) = -2, "se - sf got " & to_string(r38));
        -- se * sf: -8.0 * -0.25; body :555-574: lslv*rslv, result (7 downto -4) = (a+c+1 downto b+d); = 000000100000
        r39 := se * sf;
        check(std_logic_vector(r39) = "000000100000" and his(se * sf) = 7 and los(se * sf) = -4, "se * sf got " & to_string(r39));
        
        -- ua + 3: body 3906-3913: l + to_ufixed(3, l'high=3, 0) = 0011 on (3 downto 0); result (4 downto -2) = 0100010
        r40 := ua + 3;
        check(std_logic_vector(r40) = "0100010" and hiu(ua + 3) = 4 and lou(ua + 3) = -2, "ua + 3 got " & to_string(r40));
        -- 3 + ua: body 3914-3921/3980-3987 commutes to_ufixed(3, r'high, 0) + r; same value 0100010 (operands swapped, ranges symmetric)
        r41 := 3 + ua;
        check(std_logic_vector(r41) = "0100010" and hiu(3 + ua) = 4 and lou(3 + ua) = -2, "3 + ua got " & to_string(r41));
        -- ua * 3: body 3972-3979: l * to_ufixed(3, l'high=3, 0) = 0011 on (3 downto 0); result (7 downto -2) = 0001000010
        r42 := ua * 3;
        check(std_logic_vector(r42) = "0001000010" and hiu(ua * 3) = 7 and lou(ua * 3) = -2, "ua * 3 got " & to_string(r42));
        -- 3 * ua: body 3914-3921/3980-3987 commutes to_ufixed(3, r'high, 0) * r; same value 0001000010 (operands swapped, ranges symmetric)
        r43 := 3 * ua;
        check(std_logic_vector(r43) = "0001000010" and hiu(3 * ua) = 7 and lou(3 * ua) = -2, "3 * ua got " & to_string(r43));
        -- ub + 5: body 3906-3913: l + to_ufixed(5, l'high=2, 0) = 101 on (2 downto 0); result (3 downto -3) = 1001111
        r44 := ub + 5;
        check(std_logic_vector(r44) = "1001111" and hiu(ub + 5) = 3 and lou(ub + 5) = -3, "ub + 5 got " & to_string(r44));
        -- 5 + ub: body 3914-3921/3980-3987 commutes to_ufixed(5, r'high, 0) + r; same value 1001111 (operands swapped, ranges symmetric)
        r45 := 5 + ub;
        check(std_logic_vector(r45) = "1001111" and hiu(5 + ub) = 3 and lou(5 + ub) = -3, "5 + ub got " & to_string(r45));
        -- ud + 1: body 3906-3913: l + to_ufixed(1, l'high=1, 0) = 01 on (1 downto 0); result (2 downto 0) = 011
        r46 := ud + 1;
        check(std_logic_vector(r46) = "011" and hiu(ud + 1) = 2 and lou(ud + 1) = 0, "ud + 1 got " & to_string(r46));
        -- 1 + ud: body 3914-3921/3980-3987 commutes to_ufixed(1, r'high, 0) + r; same value 011 (operands swapped, ranges symmetric)
        r47 := 1 + ud;
        check(std_logic_vector(r47) = "011" and hiu(1 + ud) = 2 and lou(1 + ud) = 0, "1 + ud got " & to_string(r47));
        -- ud * 1: body 3972-3979: l * to_ufixed(1, l'high=1, 0) = 01 on (1 downto 0); result (3 downto 1) = 001
        r48 := ud * 1;
        check(std_logic_vector(r48) = "001" and hiu(ud * 1) = 3 and lou(ud * 1) = 1, "ud * 1 got " & to_string(r48));
        -- 1 * ud: body 3914-3921/3980-3987 commutes to_ufixed(1, r'high, 0) * r; same value 001 (operands swapped, ranges symmetric)
        r49 := 1 * ud;
        check(std_logic_vector(r49) = "001" and hiu(1 * ud) = 3 and lou(1 * ud) = 1, "1 * ud got " & to_string(r49));
        -- ua + 0: body 3906-3913: l + to_ufixed(0, l'high=3, 0) = 0000 on (3 downto 0); result (4 downto -2) = 0010110
        r50 := ua + 0;
        check(std_logic_vector(r50) = "0010110" and hiu(ua + 0) = 4 and lou(ua + 0) = -2, "ua + 0 got " & to_string(r50));
        -- 0 + ua: body 3914-3921/3980-3987 commutes to_ufixed(0, r'high, 0) + r; same value 0010110 (operands swapped, ranges symmetric)
        r51 := 0 + ua;
        check(std_logic_vector(r51) = "0010110" and hiu(0 + ua) = 4 and lou(0 + ua) = -2, "0 + ua got " & to_string(r51));
        -- sa + (-3): body integer overload: l + to_sfixed(-3, l'high=3, 0) = 1101 on (3 downto 0); result (4 downto -2) = 0001010
        r52 := sa + (-3);
        check(std_logic_vector(r52) = "0001010" and his(sa + (-3)) = 4 and los(sa + (-3)) = -2, "sa + (-3) got " & to_string(r52));
        -- sa * (-3): body integer overload: l * to_sfixed(-3, l'high=3, 0) = 1101 on (3 downto 0); result (7 downto -2) = 1110111110
        r53 := sa * (-3);
        check(std_logic_vector(r53) = "1110111110" and his(sa * (-3)) = 7 and los(sa * (-3)) = -2, "sa * (-3) got " & to_string(r53));
        -- sb + (-1): body integer overload: l + to_sfixed(-1, l'high=2, 0) = 111 on (2 downto 0); result (3 downto -3) = 1011111
        r54 := sb + (-1);
        check(std_logic_vector(r54) = "1011111" and his(sb + (-1)) = 3 and los(sb + (-1)) = -3, "sb + (-1) got " & to_string(r54));
        -- se * (-1): body integer overload: l * to_sfixed(-1, l'high=3, 0) = 1111 on (3 downto 0); result (7 downto -2) = 0000100000
        r55 := se * (-1);
        check(std_logic_vector(r55) = "0000100000" and his(se * (-1)) = 7 and los(se * (-1)) = -2, "se * (-1) got " & to_string(r55));
        
        -- ua + 1.25: body :3713/:3777: l + to_ufixed(1.25, l'high, l'low) = 000101; result = 0011011
        r56 := ua + 1.25;
        check(std_logic_vector(r56) = "0011011" and hiu(ua + 1.25) = 4 and lou(ua + 1.25) = -2, "ua + 1.25 got " & to_string(r56));
        -- ua * 0.5: body :3713/:3777: l * to_ufixed(0.5, l'high, l'low) = 000010; result = 000000101100
        r57 := ua * 0.5;
        check(std_logic_vector(r57) = "000000101100" and hiu(ua * 0.5) = 7 and lou(ua * 0.5) = -4, "ua * 0.5 got " & to_string(r57));
        -- uc + 0.25: body :3713/:3777: l + to_ufixed(0.25, l'high, l'low) = 0100; result = 01111
        r58 := uc + 0.25;
        check(std_logic_vector(r58) = "01111" and hiu(uc + 0.25) = 0 and lou(uc + 0.25) = -4, "uc + 0.25 got " & to_string(r58));
        -- ub * 2.0: body :3713/:3777: l * to_ufixed(2.0, l'high, l'low) = 010000; result = 001001110000
        r59 := ub * 2.0;
        check(std_logic_vector(r59) = "001001110000" and hiu(ub * 2.0) = 5 and lou(ub * 2.0) = -6, "ub * 2.0 got " & to_string(r59));
        -- sa + (-1.25): body :3737 / :3801: l + to_sfixed(-1.25, l'high, l'low) = 111011; result = 0010001
        r60 := sa + (-1.25);
        check(std_logic_vector(r60) = "0010001" and his(sa + (-1.25)) = 4 and los(sa + (-1.25)) = -2, "sa + (-1.25) got " & to_string(r60));
        -- sa * (0.5): body :3737 / :3801: l * to_sfixed(0.5, l'high, l'low) = 000010; result = 000000101100
        r61 := sa * (0.5);
        check(std_logic_vector(r61) = "000000101100" and his(sa * (0.5)) = 7 and los(sa * (0.5)) = -4, "sa * (0.5) got " & to_string(r61));
        -- sc + (-0.25): body :3737 / :3801: l + to_sfixed(-0.25, l'high, l'low) = 1100; result = 10111
        r62 := sc + (-0.25);
        check(std_logic_vector(r62) = "10111" and his(sc + (-0.25)) = 0 and los(sc + (-0.25)) = -4, "sc + (-0.25) got " & to_string(r62));
        -- sb * (-2.0): body :3737 / :3801: l * to_sfixed(-2.0, l'high, l'low) = 110000; result = 000110010000
        r63 := sb * (-2.0);
        check(std_logic_vector(r63) = "000110010000" and his(sb * (-2.0)) = 5 and los(sb * (-2.0)) = -6, "sb * (-2.0) got " & to_string(r63));
        -- se + (0.0): body :3737 / :3801: l + to_sfixed(0.0, l'high, l'low) = 000000; result = 1100000
        r64 := se + (0.0);
        check(std_logic_vector(r64) = "1100000" and his(se + (0.0)) = 4 and los(se + (0.0)) = -2, "se + (0.0) got " & to_string(r64));
        if ok then report "PASS"; end if;
        wait;
    end process;
end architecture;
