-- fsim: top=be_r5_vhdl_fixed_to_float(a) top=e2_audit_fixed_arith_1(test) top=e2_audit_fixed_arith_1b(test) top=e2_audit_fixed_arith_1c(test) top=e2_audit_fixed_arith_2b(test) top=e2_audit_fixed_arith_2d(test) top=e2_audit_fixed_arith_3a(test) top=e2_audit_fixed_arith_3a2(test) top=e2_audit_fixed_arith_3b(test) top=e2_audit_fixed_arith_3c1(test) top=e2_audit_fixed_arith_3c2(test) top=e2_audit_fixed_arith_3c3(test) top=e2_audit_fixed_arith_3c4(test) top=e2_audit_fixed_arith_3c5(test) top=e2_audit_fixed_arith_3d(test) top=e2_audit_fixed_arith_3e(test) top=e2_audit_fixed_arith_3f(test) top=e2_audit_fixed_arith_4a(test) top=e2_audit_fixed_arith_4b(test) top=e2_audit_fixed_arith_4c(test) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- Topic file: 20 self-checking designs, each run as its own top (run_compliance.cmake).

-- ==== be_r5_vhdl_fixed_to_float ====
-- IEEE 1076-2019 16.10, float_generic_pkg to_float (UFIXED / SFIXED) with
-- size_res and with sizes: the fixed value rounded once to the float format
-- (gate BE R5, next-gate-found entry 167). Vivado xsim 2025.2.1 prints PASS.
library ieee;
use ieee.std_logic_1164.all;
use ieee.fixed_pkg.all;
use ieee.float_pkg.all;
entity be_r5_vhdl_fixed_to_float is end entity;
architecture a of be_r5_vhdl_fixed_to_float is
begin
  process
    variable uf : ufixed(3 downto -3) := to_ufixed(2.5, 3, -3);
    variable sf : sfixed(3 downto -3) := to_sfixed(-1.25, 3, -3);
    variable sz : sfixed(3 downto -3) := to_sfixed(0.0, 3, -3);
    variable f : float32;
  begin
    f := to_float(uf, f);
    assert to_real(f) = 2.5 report "ufixed size_res" severity failure;
    f := to_float(sf, f);
    assert to_real(f) = -1.25 report "sfixed size_res" severity failure;
    f := to_float(sf, 8, 23);
    assert to_real(f) = -1.25 report "sfixed sizes" severity failure;
    f := to_float(sz, f);
    assert to_real(f) = 0.0 report "zero" severity failure;
    report "PASS";
    wait;
  end process;
end architecture;


-- ==== e2_audit_fixed_arith_1 ====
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


-- ==== e2_audit_fixed_arith_1b ====
-- BD2 E2 D-a2 audit of IEEE.FIXED_GENERIC_PKG (unary - and abs of sfixed assigned to variables of the body's result range).
-- Expected values are derived from the package body
-- third_party/ieee-derived/2008/ieee/fixed_generic_pkg-body.vhdl (IEEE 1076-2019 G.4);
-- each check's comment cites the body lines of the algorithm and the derivation.
-- The body is the formal definition: a native value that differs from it is a bug.
library ieee;
use ieee.std_logic_1164.all;
use ieee.numeric_std.all;
use ieee.fixed_float_types.all;
use ieee.fixed_pkg.all;
entity e2_audit_fixed_arith_1b is
end entity;

architecture test of e2_audit_fixed_arith_1b is

begin
    process
        variable ok : boolean := true;
        procedure check (cond : boolean; msg : string) is
        begin
            assert cond report msg severity error;
            if not cond then ok := false; end if;
        end procedure;
        variable sa : sfixed(3 downto -2);
        variable sc : sfixed(-1 downto -4);
        variable sd : sfixed(1 downto 1);
        variable se : sfixed(3 downto -2);
        variable sf : sfixed(3 downto -2);
        variable sg : sfixed(2 downto -3);
        variable neg_sa : sfixed(4 downto -2);
        variable abs_sa : sfixed(4 downto -2);
        variable neg_sc : sfixed(0 downto -4);
        variable abs_sc : sfixed(0 downto -4);
        variable neg_sd : sfixed(2 downto 1);
        variable abs_sd : sfixed(2 downto 1);
        variable neg_se : sfixed(4 downto -2);
        variable abs_se : sfixed(4 downto -2);
        variable neg_sf : sfixed(4 downto -2);
        variable abs_sf : sfixed(4 downto -2);
        variable neg_sg : sfixed(3 downto -3);
        variable abs_sg : sfixed(3 downto -3);
    begin
        sa := "010110";  -- value 5.5
        sc := "1011";  -- value -0.3125
        sd := "1";  -- value -2.0
        se := "100000";  -- value -8.0
        sf := "111111";  -- value -0.25
        sg := "011111";  -- value 3.875
        -- -sa: -(5.5); body :418-435: result (4 downto -2) grows one bit (ressns sign-extended, to_fixed(-ressns, 4, -2)); = 1101010
        neg_sa := -sa;
        check(std_logic_vector(neg_sa) = "1101010", "-sa got " & to_string(neg_sa));
        -- abs sa: abs(5.5); body :399-416: result (4 downto -2) grows one bit (abs of the most negative value is positive); = 0010110
        abs_sa := abs sa;
        check(std_logic_vector(abs_sa) = "0010110", "abs sa got " & to_string(abs_sa));
        -- -sc: -(-0.3125); body :418-435: result (0 downto -4) grows one bit (ressns sign-extended, to_fixed(-ressns, 0, -4)); = 00101
        neg_sc := -sc;
        check(std_logic_vector(neg_sc) = "00101", "-sc got " & to_string(neg_sc));
        -- abs sc: abs(-0.3125); body :399-416: result (0 downto -4) grows one bit (abs of the most negative value is positive); = 00101
        abs_sc := abs sc;
        check(std_logic_vector(abs_sc) = "00101", "abs sc got " & to_string(abs_sc));
        -- -sd: -(-2.0); body :418-435: result (2 downto 1) grows one bit (ressns sign-extended, to_fixed(-ressns, 2, 1)); = 01
        neg_sd := -sd;
        check(std_logic_vector(neg_sd) = "01", "-sd got " & to_string(neg_sd));
        -- abs sd: abs(-2.0); body :399-416: result (2 downto 1) grows one bit (abs of the most negative value is positive); = 01
        abs_sd := abs sd;
        check(std_logic_vector(abs_sd) = "01", "abs sd got " & to_string(abs_sd));
        -- -se: -(-8.0); body :418-435: result (4 downto -2) grows one bit (ressns sign-extended, to_fixed(-ressns, 4, -2)); = 0100000
        neg_se := -se;
        check(std_logic_vector(neg_se) = "0100000", "-se got " & to_string(neg_se));
        -- abs se: abs(-8.0); body :399-416: result (4 downto -2) grows one bit (abs of the most negative value is positive); = 0100000
        abs_se := abs se;
        check(std_logic_vector(abs_se) = "0100000", "abs se got " & to_string(abs_se));
        -- -sf: -(-0.25); body :418-435: result (4 downto -2) grows one bit (ressns sign-extended, to_fixed(-ressns, 4, -2)); = 0000001
        neg_sf := -sf;
        check(std_logic_vector(neg_sf) = "0000001", "-sf got " & to_string(neg_sf));
        -- abs sf: abs(-0.25); body :399-416: result (4 downto -2) grows one bit (abs of the most negative value is positive); = 0000001
        abs_sf := abs sf;
        check(std_logic_vector(abs_sf) = "0000001", "abs sf got " & to_string(abs_sf));
        -- -sg: -(3.875); body :418-435: result (3 downto -3) grows one bit (ressns sign-extended, to_fixed(-ressns, 3, -3)); = 1100001
        neg_sg := -sg;
        check(std_logic_vector(neg_sg) = "1100001", "-sg got " & to_string(neg_sg));
        -- abs sg: abs(3.875); body :399-416: result (3 downto -3) grows one bit (abs of the most negative value is positive); = 0011111
        abs_sg := abs sg;
        check(std_logic_vector(abs_sg) = "0011111", "abs sg got " & to_string(abs_sg));
        if ok then report "PASS"; end if;
        wait;
    end process;
end architecture;


-- ==== e2_audit_fixed_arith_1c ====
-- BD2 E2 D-a2 audit of IEEE.FIXED_GENERIC_PKG (to_real of unary - and abs of sfixed (result must keep the growth bit)).
-- Expected values are derived from the package body
-- third_party/ieee-derived/2008/ieee/fixed_generic_pkg-body.vhdl (IEEE 1076-2019 G.4);
-- each check's comment cites the body lines of the algorithm and the derivation.
-- The body is the formal definition: a native value that differs from it is a bug.
library ieee;
use ieee.std_logic_1164.all;
use ieee.numeric_std.all;
use ieee.fixed_float_types.all;
use ieee.fixed_pkg.all;
entity e2_audit_fixed_arith_1c is
end entity;

architecture test of e2_audit_fixed_arith_1c is

begin
    process
        variable ok : boolean := true;
        procedure check (cond : boolean; msg : string) is
        begin
            assert cond report msg severity error;
            if not cond then ok := false; end if;
        end procedure;
        variable sa : sfixed(3 downto -2);
        variable sc : sfixed(-1 downto -4);
        variable sd : sfixed(1 downto 1);
        variable se : sfixed(3 downto -2);
        variable sf : sfixed(3 downto -2);
        variable sg : sfixed(2 downto -3);
    begin
        sa := "010110";  -- value 5.5
        sc := "1011";  -- value -0.3125
        sd := "1";  -- value -2.0
        se := "100000";  -- value -8.0
        sf := "111111";  -- value -0.25
        sg := "011111";  -- value 3.875
        -- to_real(-sa) = -5.5: body :418-435 grows one bit, so -(most negative) stays positive; to_real body :3144-3173
        check(to_real(-sa) = -5.5, "to_real(-sa) got " & real'image(to_real(-sa)));
        -- to_real(abs sa) = 5.5: body :399-416 grows one bit; to_real body :3144-3173
        check(to_real(abs sa) = 5.5, "to_real(abs sa) got " & real'image(to_real(abs sa)));
        -- to_real(-sc) = 0.3125: body :418-435 grows one bit, so -(most negative) stays positive; to_real body :3144-3173
        check(to_real(-sc) = 0.3125, "to_real(-sc) got " & real'image(to_real(-sc)));
        -- to_real(abs sc) = 0.3125: body :399-416 grows one bit; to_real body :3144-3173
        check(to_real(abs sc) = 0.3125, "to_real(abs sc) got " & real'image(to_real(abs sc)));
        -- to_real(-sd) = 2.0: body :418-435 grows one bit, so -(most negative) stays positive; to_real body :3144-3173
        check(to_real(-sd) = 2.0, "to_real(-sd) got " & real'image(to_real(-sd)));
        -- to_real(abs sd) = 2.0: body :399-416 grows one bit; to_real body :3144-3173
        check(to_real(abs sd) = 2.0, "to_real(abs sd) got " & real'image(to_real(abs sd)));
        -- to_real(-se) = 8.0: body :418-435 grows one bit, so -(most negative) stays positive; to_real body :3144-3173
        check(to_real(-se) = 8.0, "to_real(-se) got " & real'image(to_real(-se)));
        -- to_real(abs se) = 8.0: body :399-416 grows one bit; to_real body :3144-3173
        check(to_real(abs se) = 8.0, "to_real(abs se) got " & real'image(to_real(abs se)));
        -- to_real(-sf) = 0.25: body :418-435 grows one bit, so -(most negative) stays positive; to_real body :3144-3173
        check(to_real(-sf) = 0.25, "to_real(-sf) got " & real'image(to_real(-sf)));
        -- to_real(abs sf) = 0.25: body :399-416 grows one bit; to_real body :3144-3173
        check(to_real(abs sf) = 0.25, "to_real(abs sf) got " & real'image(to_real(abs sf)));
        -- to_real(-sg) = -3.875: body :418-435 grows one bit, so -(most negative) stays positive; to_real body :3144-3173
        check(to_real(-sg) = -3.875, "to_real(-sg) got " & real'image(to_real(-sg)));
        -- to_real(abs sg) = 3.875: body :399-416 grows one bit; to_real body :3144-3173
        check(to_real(abs sg) = 3.875, "to_real(abs sg) got " & real'image(to_real(abs sg)));
        if ok then report "PASS"; end if;
        wait;
    end process;
end architecture;


-- ==== e2_audit_fixed_arith_2b ====
-- BD2 E2 D-a2 audit of IEEE.FIXED_GENERIC_PKG (RESIZE with explicit overflow_style/round_style arguments (all four pairs, ufixed and sfixed) on the default instance).
-- Expected values are derived from the package body
-- third_party/ieee-derived/2008/ieee/fixed_generic_pkg-body.vhdl (IEEE 1076-2019 G.4);
-- each check's comment cites the body lines of the algorithm and the derivation.
-- The body is the formal definition: a native value that differs from it is a bug.
library ieee;
use ieee.std_logic_1164.all;
use ieee.numeric_std.all;
use ieee.fixed_float_types.all;
use ieee.fixed_pkg.all;
entity e2_audit_fixed_arith_2b is
end entity;

architecture test of e2_audit_fixed_arith_2b is

begin
    process
        variable ok : boolean := true;
        procedure check (cond : boolean; msg : string) is
        begin
            assert cond report msg severity error;
            if not cond then ok := false; end if;
        end procedure;
        variable u_rs : ufixed(3 downto -3);
        variable ru_rs_3_m1 : ufixed(3 downto -1);
        variable ru_rs_3_0 : ufixed(3 downto 0);
        variable ru_rs_1_m1 : ufixed(1 downto -1);
        variable s_rs : sfixed(3 downto -3);
        variable rs_rs_3_m1 : sfixed(3 downto -1);
        variable rs_rs_2_0 : sfixed(2 downto 0);
        variable rs_rs_3_0 : sfixed(3 downto 0);
        variable rs_rs_1_m1 : sfixed(1 downto -1);
        variable u_rw : ufixed(3 downto -3);
        variable ru_rw_3_m1 : ufixed(3 downto -1);
        variable ru_rw_3_0 : ufixed(3 downto 0);
        variable ru_rw_1_m1 : ufixed(1 downto -1);
        variable s_rw : sfixed(3 downto -3);
        variable rs_rw_3_m1 : sfixed(3 downto -1);
        variable rs_rw_2_0 : sfixed(2 downto 0);
        variable rs_rw_3_0 : sfixed(3 downto 0);
        variable rs_rw_1_m1 : sfixed(1 downto -1);
        variable u_ts : ufixed(3 downto -3);
        variable ru_ts_3_m1 : ufixed(3 downto -1);
        variable ru_ts_3_0 : ufixed(3 downto 0);
        variable ru_ts_1_m1 : ufixed(1 downto -1);
        variable s_ts : sfixed(3 downto -3);
        variable rs_ts_3_m1 : sfixed(3 downto -1);
        variable rs_ts_2_0 : sfixed(2 downto 0);
        variable rs_ts_3_0 : sfixed(3 downto 0);
        variable rs_ts_1_m1 : sfixed(1 downto -1);
        variable u_tw : ufixed(3 downto -3);
        variable ru_tw_3_m1 : ufixed(3 downto -1);
        variable ru_tw_3_0 : ufixed(3 downto 0);
        variable ru_tw_1_m1 : ufixed(1 downto -1);
        variable s_tw : sfixed(3 downto -3);
        variable rs_tw_3_m1 : sfixed(3 downto -1);
        variable rs_tw_2_0 : sfixed(2 downto 0);
        variable rs_tw_3_0 : sfixed(3 downto 0);
        variable rs_tw_1_m1 : sfixed(1 downto -1);
    begin
        -- === explicit arguments fixed_saturate, fixed_round: body resize :3330-3494 (parameters overflow_style, round_style)
        u_rs := "0101100";   -- 5.5
        -- ufixed 5.5 -> (3 downto -1) fixed_round/fixed_saturate: 01011 = 5.5
        ru_rs_3_m1 := resize(u_rs, 3, -1, fixed_saturate, fixed_round);
        check(std_logic_vector(ru_rs_3_m1) = "01011", "rs ufixed resize(5.5,3,-1) got " & to_string(ru_rs_3_m1));
        u_rs := "0001100";   -- 1.5
        -- ufixed 1.5 -> (3 downto -1) fixed_round/fixed_saturate: 00011 = 1.5
        ru_rs_3_m1 := resize(u_rs, 3, -1, fixed_saturate, fixed_round);
        check(std_logic_vector(ru_rs_3_m1) = "00011", "rs ufixed resize(1.5,3,-1) got " & to_string(ru_rs_3_m1));
        -- ufixed 1.5 -> (3 downto 0) fixed_round/fixed_saturate: 0010 = 2.0
        ru_rs_3_0 := resize(u_rs, 3, 0, fixed_saturate, fixed_round);
        check(std_logic_vector(ru_rs_3_0) = "0010", "rs ufixed resize(1.5,3,0) got " & to_string(ru_rs_3_0));
        u_rs := "1111111";   -- 15.875
        -- ufixed 15.875 -> (3 downto -1) fixed_round/fixed_saturate: 11111 = 15.5
        ru_rs_3_m1 := resize(u_rs, 3, -1, fixed_saturate, fixed_round);
        check(std_logic_vector(ru_rs_3_m1) = "11111", "rs ufixed resize(15.875,3,-1) got " & to_string(ru_rs_3_m1));
        -- ufixed 15.875 -> (1 downto -1) fixed_round/fixed_saturate: 111 = 3.5
        ru_rs_1_m1 := resize(u_rs, 1, -1, fixed_saturate, fixed_round);
        check(std_logic_vector(ru_rs_1_m1) = "111", "rs ufixed resize(15.875,1,-1) got " & to_string(ru_rs_1_m1));
        u_rs := "0101100";   -- 5.5
        -- ufixed 5.5 -> (1 downto -1) fixed_round/fixed_saturate: 111 = 3.5
        ru_rs_1_m1 := resize(u_rs, 1, -1, fixed_saturate, fixed_round);
        check(std_logic_vector(ru_rs_1_m1) = "111", "rs ufixed resize(5.5,1,-1) got " & to_string(ru_rs_1_m1));
        u_rs := "0000001";   -- 0.125
        -- ufixed 0.125 -> (3 downto -1) fixed_round/fixed_saturate: 00000 = 0.0
        ru_rs_3_m1 := resize(u_rs, 3, -1, fixed_saturate, fixed_round);
        check(std_logic_vector(ru_rs_3_m1) = "00000", "rs ufixed resize(0.125,3,-1) got " & to_string(ru_rs_3_m1));
        u_rs := "0000100";   -- 0.5
        -- ufixed 0.5 -> (3 downto 0) fixed_round/fixed_saturate: 0000 = 0.0
        ru_rs_3_0 := resize(u_rs, 3, 0, fixed_saturate, fixed_round);
        check(std_logic_vector(ru_rs_3_0) = "0000", "rs ufixed resize(0.5,3,0) got " & to_string(ru_rs_3_0));
        s_rs := "0101100";   -- 5.5
        -- sfixed 5.5 -> (3 downto -1) fixed_round/fixed_saturate: 01011 = 5.5
        rs_rs_3_m1 := resize(s_rs, 3, -1, fixed_saturate, fixed_round);
        check(std_logic_vector(rs_rs_3_m1) = "01011", "rs sfixed resize(5.5,3,-1) got " & to_string(rs_rs_3_m1));
        s_rs := "1010100";   -- -5.5
        -- sfixed -5.5 -> (3 downto -1) fixed_round/fixed_saturate: 10101 = -5.5
        rs_rs_3_m1 := resize(s_rs, 3, -1, fixed_saturate, fixed_round);
        check(std_logic_vector(rs_rs_3_m1) = "10101", "rs sfixed resize(-5.5,3,-1) got " & to_string(rs_rs_3_m1));
        s_rs := "1111111";   -- -0.125
        -- sfixed -0.125 -> (3 downto -1) fixed_round/fixed_saturate: 00000 = 0.0
        rs_rs_3_m1 := resize(s_rs, 3, -1, fixed_saturate, fixed_round);
        check(std_logic_vector(rs_rs_3_m1) = "00000", "rs sfixed resize(-0.125,3,-1) got " & to_string(rs_rs_3_m1));
        s_rs := "0111111";   -- 7.875
        -- sfixed 7.875 -> (3 downto -1) fixed_round/fixed_saturate: 01111 = 7.5
        rs_rs_3_m1 := resize(s_rs, 3, -1, fixed_saturate, fixed_round);
        check(std_logic_vector(rs_rs_3_m1) = "01111", "rs sfixed resize(7.875,3,-1) got " & to_string(rs_rs_3_m1));
        -- sfixed 7.875 -> (2 downto 0) fixed_round/fixed_saturate: 011 = 3.0
        rs_rs_2_0 := resize(s_rs, 2, 0, fixed_saturate, fixed_round);
        check(std_logic_vector(rs_rs_2_0) = "011", "rs sfixed resize(7.875,2,0) got " & to_string(rs_rs_2_0));
        s_rs := "1000000";   -- -8.0
        -- sfixed -8.0 -> (2 downto 0) fixed_round/fixed_saturate: 100 = -4.0
        rs_rs_2_0 := resize(s_rs, 2, 0, fixed_saturate, fixed_round);
        check(std_logic_vector(rs_rs_2_0) = "100", "rs sfixed resize(-8.0,2,0) got " & to_string(rs_rs_2_0));
        s_rs := "1111100";   -- -0.5
        -- sfixed -0.5 -> (3 downto 0) fixed_round/fixed_saturate: 0000 = 0.0
        rs_rs_3_0 := resize(s_rs, 3, 0, fixed_saturate, fixed_round);
        check(std_logic_vector(rs_rs_3_0) = "0000", "rs sfixed resize(-0.5,3,0) got " & to_string(rs_rs_3_0));
        s_rs := "0000100";   -- 0.5
        -- sfixed 0.5 -> (3 downto 0) fixed_round/fixed_saturate: 0000 = 0.0
        rs_rs_3_0 := resize(s_rs, 3, 0, fixed_saturate, fixed_round);
        check(std_logic_vector(rs_rs_3_0) = "0000", "rs sfixed resize(0.5,3,0) got " & to_string(rs_rs_3_0));
        s_rs := "1010100";   -- -5.5
        -- sfixed -5.5 -> (1 downto -1) fixed_round/fixed_saturate: 100 = -2.0
        rs_rs_1_m1 := resize(s_rs, 1, -1, fixed_saturate, fixed_round);
        check(std_logic_vector(rs_rs_1_m1) = "100", "rs sfixed resize(-5.5,1,-1) got " & to_string(rs_rs_1_m1));
        -- === explicit arguments fixed_wrap, fixed_round: body resize :3330-3494 (parameters overflow_style, round_style)
        u_rw := "0101100";   -- 5.5
        -- ufixed 5.5 -> (3 downto -1) fixed_round/fixed_wrap: 01011 = 5.5
        ru_rw_3_m1 := resize(u_rw, 3, -1, fixed_wrap, fixed_round);
        check(std_logic_vector(ru_rw_3_m1) = "01011", "rw ufixed resize(5.5,3,-1) got " & to_string(ru_rw_3_m1));
        u_rw := "0001100";   -- 1.5
        -- ufixed 1.5 -> (3 downto -1) fixed_round/fixed_wrap: 00011 = 1.5
        ru_rw_3_m1 := resize(u_rw, 3, -1, fixed_wrap, fixed_round);
        check(std_logic_vector(ru_rw_3_m1) = "00011", "rw ufixed resize(1.5,3,-1) got " & to_string(ru_rw_3_m1));
        -- ufixed 1.5 -> (3 downto 0) fixed_round/fixed_wrap: 0010 = 2.0
        ru_rw_3_0 := resize(u_rw, 3, 0, fixed_wrap, fixed_round);
        check(std_logic_vector(ru_rw_3_0) = "0010", "rw ufixed resize(1.5,3,0) got " & to_string(ru_rw_3_0));
        u_rw := "1111111";   -- 15.875
        -- ufixed 15.875 -> (3 downto -1) fixed_round/fixed_wrap: 00000 = 0.0
        ru_rw_3_m1 := resize(u_rw, 3, -1, fixed_wrap, fixed_round);
        check(std_logic_vector(ru_rw_3_m1) = "00000", "rw ufixed resize(15.875,3,-1) got " & to_string(ru_rw_3_m1));
        -- ufixed 15.875 -> (1 downto -1) fixed_round/fixed_wrap: 000 = 0.0
        ru_rw_1_m1 := resize(u_rw, 1, -1, fixed_wrap, fixed_round);
        check(std_logic_vector(ru_rw_1_m1) = "000", "rw ufixed resize(15.875,1,-1) got " & to_string(ru_rw_1_m1));
        u_rw := "0101100";   -- 5.5
        -- ufixed 5.5 -> (1 downto -1) fixed_round/fixed_wrap: 011 = 1.5
        ru_rw_1_m1 := resize(u_rw, 1, -1, fixed_wrap, fixed_round);
        check(std_logic_vector(ru_rw_1_m1) = "011", "rw ufixed resize(5.5,1,-1) got " & to_string(ru_rw_1_m1));
        u_rw := "0000001";   -- 0.125
        -- ufixed 0.125 -> (3 downto -1) fixed_round/fixed_wrap: 00000 = 0.0
        ru_rw_3_m1 := resize(u_rw, 3, -1, fixed_wrap, fixed_round);
        check(std_logic_vector(ru_rw_3_m1) = "00000", "rw ufixed resize(0.125,3,-1) got " & to_string(ru_rw_3_m1));
        u_rw := "0000100";   -- 0.5
        -- ufixed 0.5 -> (3 downto 0) fixed_round/fixed_wrap: 0000 = 0.0
        ru_rw_3_0 := resize(u_rw, 3, 0, fixed_wrap, fixed_round);
        check(std_logic_vector(ru_rw_3_0) = "0000", "rw ufixed resize(0.5,3,0) got " & to_string(ru_rw_3_0));
        s_rw := "0101100";   -- 5.5
        -- sfixed 5.5 -> (3 downto -1) fixed_round/fixed_wrap: 01011 = 5.5
        rs_rw_3_m1 := resize(s_rw, 3, -1, fixed_wrap, fixed_round);
        check(std_logic_vector(rs_rw_3_m1) = "01011", "rw sfixed resize(5.5,3,-1) got " & to_string(rs_rw_3_m1));
        s_rw := "1010100";   -- -5.5
        -- sfixed -5.5 -> (3 downto -1) fixed_round/fixed_wrap: 10101 = -5.5
        rs_rw_3_m1 := resize(s_rw, 3, -1, fixed_wrap, fixed_round);
        check(std_logic_vector(rs_rw_3_m1) = "10101", "rw sfixed resize(-5.5,3,-1) got " & to_string(rs_rw_3_m1));
        s_rw := "1111111";   -- -0.125
        -- sfixed -0.125 -> (3 downto -1) fixed_round/fixed_wrap: 00000 = 0.0
        rs_rw_3_m1 := resize(s_rw, 3, -1, fixed_wrap, fixed_round);
        check(std_logic_vector(rs_rw_3_m1) = "00000", "rw sfixed resize(-0.125,3,-1) got " & to_string(rs_rw_3_m1));
        s_rw := "0111111";   -- 7.875
        -- sfixed 7.875 -> (3 downto -1) fixed_round/fixed_wrap: 10000 = -8.0
        rs_rw_3_m1 := resize(s_rw, 3, -1, fixed_wrap, fixed_round);
        check(std_logic_vector(rs_rw_3_m1) = "10000", "rw sfixed resize(7.875,3,-1) got " & to_string(rs_rw_3_m1));
        -- sfixed 7.875 -> (2 downto 0) fixed_round/fixed_wrap: 000 = 0.0
        rs_rw_2_0 := resize(s_rw, 2, 0, fixed_wrap, fixed_round);
        check(std_logic_vector(rs_rw_2_0) = "000", "rw sfixed resize(7.875,2,0) got " & to_string(rs_rw_2_0));
        s_rw := "1000000";   -- -8.0
        -- sfixed -8.0 -> (2 downto 0) fixed_round/fixed_wrap: 000 = 0.0
        rs_rw_2_0 := resize(s_rw, 2, 0, fixed_wrap, fixed_round);
        check(std_logic_vector(rs_rw_2_0) = "000", "rw sfixed resize(-8.0,2,0) got " & to_string(rs_rw_2_0));
        s_rw := "1111100";   -- -0.5
        -- sfixed -0.5 -> (3 downto 0) fixed_round/fixed_wrap: 0000 = 0.0
        rs_rw_3_0 := resize(s_rw, 3, 0, fixed_wrap, fixed_round);
        check(std_logic_vector(rs_rw_3_0) = "0000", "rw sfixed resize(-0.5,3,0) got " & to_string(rs_rw_3_0));
        s_rw := "0000100";   -- 0.5
        -- sfixed 0.5 -> (3 downto 0) fixed_round/fixed_wrap: 0000 = 0.0
        rs_rw_3_0 := resize(s_rw, 3, 0, fixed_wrap, fixed_round);
        check(std_logic_vector(rs_rw_3_0) = "0000", "rw sfixed resize(0.5,3,0) got " & to_string(rs_rw_3_0));
        s_rw := "1010100";   -- -5.5
        -- sfixed -5.5 -> (1 downto -1) fixed_round/fixed_wrap: 101 = -1.5
        rs_rw_1_m1 := resize(s_rw, 1, -1, fixed_wrap, fixed_round);
        check(std_logic_vector(rs_rw_1_m1) = "101", "rw sfixed resize(-5.5,1,-1) got " & to_string(rs_rw_1_m1));
        -- === explicit arguments fixed_saturate, fixed_truncate: body resize :3330-3494 (parameters overflow_style, round_style)
        u_ts := "0101100";   -- 5.5
        -- ufixed 5.5 -> (3 downto -1) fixed_truncate/fixed_saturate: 01011 = 5.5
        ru_ts_3_m1 := resize(u_ts, 3, -1, fixed_saturate, fixed_truncate);
        check(std_logic_vector(ru_ts_3_m1) = "01011", "ts ufixed resize(5.5,3,-1) got " & to_string(ru_ts_3_m1));
        u_ts := "0001100";   -- 1.5
        -- ufixed 1.5 -> (3 downto -1) fixed_truncate/fixed_saturate: 00011 = 1.5
        ru_ts_3_m1 := resize(u_ts, 3, -1, fixed_saturate, fixed_truncate);
        check(std_logic_vector(ru_ts_3_m1) = "00011", "ts ufixed resize(1.5,3,-1) got " & to_string(ru_ts_3_m1));
        -- ufixed 1.5 -> (3 downto 0) fixed_truncate/fixed_saturate: 0001 = 1.0
        ru_ts_3_0 := resize(u_ts, 3, 0, fixed_saturate, fixed_truncate);
        check(std_logic_vector(ru_ts_3_0) = "0001", "ts ufixed resize(1.5,3,0) got " & to_string(ru_ts_3_0));
        u_ts := "1111111";   -- 15.875
        -- ufixed 15.875 -> (3 downto -1) fixed_truncate/fixed_saturate: 11111 = 15.5
        ru_ts_3_m1 := resize(u_ts, 3, -1, fixed_saturate, fixed_truncate);
        check(std_logic_vector(ru_ts_3_m1) = "11111", "ts ufixed resize(15.875,3,-1) got " & to_string(ru_ts_3_m1));
        -- ufixed 15.875 -> (1 downto -1) fixed_truncate/fixed_saturate: 111 = 3.5
        ru_ts_1_m1 := resize(u_ts, 1, -1, fixed_saturate, fixed_truncate);
        check(std_logic_vector(ru_ts_1_m1) = "111", "ts ufixed resize(15.875,1,-1) got " & to_string(ru_ts_1_m1));
        u_ts := "0101100";   -- 5.5
        -- ufixed 5.5 -> (1 downto -1) fixed_truncate/fixed_saturate: 111 = 3.5
        ru_ts_1_m1 := resize(u_ts, 1, -1, fixed_saturate, fixed_truncate);
        check(std_logic_vector(ru_ts_1_m1) = "111", "ts ufixed resize(5.5,1,-1) got " & to_string(ru_ts_1_m1));
        u_ts := "0000001";   -- 0.125
        -- ufixed 0.125 -> (3 downto -1) fixed_truncate/fixed_saturate: 00000 = 0.0
        ru_ts_3_m1 := resize(u_ts, 3, -1, fixed_saturate, fixed_truncate);
        check(std_logic_vector(ru_ts_3_m1) = "00000", "ts ufixed resize(0.125,3,-1) got " & to_string(ru_ts_3_m1));
        u_ts := "0000100";   -- 0.5
        -- ufixed 0.5 -> (3 downto 0) fixed_truncate/fixed_saturate: 0000 = 0.0
        ru_ts_3_0 := resize(u_ts, 3, 0, fixed_saturate, fixed_truncate);
        check(std_logic_vector(ru_ts_3_0) = "0000", "ts ufixed resize(0.5,3,0) got " & to_string(ru_ts_3_0));
        s_ts := "0101100";   -- 5.5
        -- sfixed 5.5 -> (3 downto -1) fixed_truncate/fixed_saturate: 01011 = 5.5
        rs_ts_3_m1 := resize(s_ts, 3, -1, fixed_saturate, fixed_truncate);
        check(std_logic_vector(rs_ts_3_m1) = "01011", "ts sfixed resize(5.5,3,-1) got " & to_string(rs_ts_3_m1));
        s_ts := "1010100";   -- -5.5
        -- sfixed -5.5 -> (3 downto -1) fixed_truncate/fixed_saturate: 10101 = -5.5
        rs_ts_3_m1 := resize(s_ts, 3, -1, fixed_saturate, fixed_truncate);
        check(std_logic_vector(rs_ts_3_m1) = "10101", "ts sfixed resize(-5.5,3,-1) got " & to_string(rs_ts_3_m1));
        s_ts := "1111111";   -- -0.125
        -- sfixed -0.125 -> (3 downto -1) fixed_truncate/fixed_saturate: 11111 = -0.5
        rs_ts_3_m1 := resize(s_ts, 3, -1, fixed_saturate, fixed_truncate);
        check(std_logic_vector(rs_ts_3_m1) = "11111", "ts sfixed resize(-0.125,3,-1) got " & to_string(rs_ts_3_m1));
        s_ts := "0111111";   -- 7.875
        -- sfixed 7.875 -> (3 downto -1) fixed_truncate/fixed_saturate: 01111 = 7.5
        rs_ts_3_m1 := resize(s_ts, 3, -1, fixed_saturate, fixed_truncate);
        check(std_logic_vector(rs_ts_3_m1) = "01111", "ts sfixed resize(7.875,3,-1) got " & to_string(rs_ts_3_m1));
        -- sfixed 7.875 -> (2 downto 0) fixed_truncate/fixed_saturate: 011 = 3.0
        rs_ts_2_0 := resize(s_ts, 2, 0, fixed_saturate, fixed_truncate);
        check(std_logic_vector(rs_ts_2_0) = "011", "ts sfixed resize(7.875,2,0) got " & to_string(rs_ts_2_0));
        s_ts := "1000000";   -- -8.0
        -- sfixed -8.0 -> (2 downto 0) fixed_truncate/fixed_saturate: 100 = -4.0
        rs_ts_2_0 := resize(s_ts, 2, 0, fixed_saturate, fixed_truncate);
        check(std_logic_vector(rs_ts_2_0) = "100", "ts sfixed resize(-8.0,2,0) got " & to_string(rs_ts_2_0));
        s_ts := "1111100";   -- -0.5
        -- sfixed -0.5 -> (3 downto 0) fixed_truncate/fixed_saturate: 1111 = -1.0
        rs_ts_3_0 := resize(s_ts, 3, 0, fixed_saturate, fixed_truncate);
        check(std_logic_vector(rs_ts_3_0) = "1111", "ts sfixed resize(-0.5,3,0) got " & to_string(rs_ts_3_0));
        s_ts := "0000100";   -- 0.5
        -- sfixed 0.5 -> (3 downto 0) fixed_truncate/fixed_saturate: 0000 = 0.0
        rs_ts_3_0 := resize(s_ts, 3, 0, fixed_saturate, fixed_truncate);
        check(std_logic_vector(rs_ts_3_0) = "0000", "ts sfixed resize(0.5,3,0) got " & to_string(rs_ts_3_0));
        s_ts := "1010100";   -- -5.5
        -- sfixed -5.5 -> (1 downto -1) fixed_truncate/fixed_saturate: 100 = -2.0
        rs_ts_1_m1 := resize(s_ts, 1, -1, fixed_saturate, fixed_truncate);
        check(std_logic_vector(rs_ts_1_m1) = "100", "ts sfixed resize(-5.5,1,-1) got " & to_string(rs_ts_1_m1));
        -- === explicit arguments fixed_wrap, fixed_truncate: body resize :3330-3494 (parameters overflow_style, round_style)
        u_tw := "0101100";   -- 5.5
        -- ufixed 5.5 -> (3 downto -1) fixed_truncate/fixed_wrap: 01011 = 5.5
        ru_tw_3_m1 := resize(u_tw, 3, -1, fixed_wrap, fixed_truncate);
        check(std_logic_vector(ru_tw_3_m1) = "01011", "tw ufixed resize(5.5,3,-1) got " & to_string(ru_tw_3_m1));
        u_tw := "0001100";   -- 1.5
        -- ufixed 1.5 -> (3 downto -1) fixed_truncate/fixed_wrap: 00011 = 1.5
        ru_tw_3_m1 := resize(u_tw, 3, -1, fixed_wrap, fixed_truncate);
        check(std_logic_vector(ru_tw_3_m1) = "00011", "tw ufixed resize(1.5,3,-1) got " & to_string(ru_tw_3_m1));
        -- ufixed 1.5 -> (3 downto 0) fixed_truncate/fixed_wrap: 0001 = 1.0
        ru_tw_3_0 := resize(u_tw, 3, 0, fixed_wrap, fixed_truncate);
        check(std_logic_vector(ru_tw_3_0) = "0001", "tw ufixed resize(1.5,3,0) got " & to_string(ru_tw_3_0));
        u_tw := "1111111";   -- 15.875
        -- ufixed 15.875 -> (3 downto -1) fixed_truncate/fixed_wrap: 11111 = 15.5
        ru_tw_3_m1 := resize(u_tw, 3, -1, fixed_wrap, fixed_truncate);
        check(std_logic_vector(ru_tw_3_m1) = "11111", "tw ufixed resize(15.875,3,-1) got " & to_string(ru_tw_3_m1));
        -- ufixed 15.875 -> (1 downto -1) fixed_truncate/fixed_wrap: 111 = 3.5
        ru_tw_1_m1 := resize(u_tw, 1, -1, fixed_wrap, fixed_truncate);
        check(std_logic_vector(ru_tw_1_m1) = "111", "tw ufixed resize(15.875,1,-1) got " & to_string(ru_tw_1_m1));
        u_tw := "0101100";   -- 5.5
        -- ufixed 5.5 -> (1 downto -1) fixed_truncate/fixed_wrap: 011 = 1.5
        ru_tw_1_m1 := resize(u_tw, 1, -1, fixed_wrap, fixed_truncate);
        check(std_logic_vector(ru_tw_1_m1) = "011", "tw ufixed resize(5.5,1,-1) got " & to_string(ru_tw_1_m1));
        u_tw := "0000001";   -- 0.125
        -- ufixed 0.125 -> (3 downto -1) fixed_truncate/fixed_wrap: 00000 = 0.0
        ru_tw_3_m1 := resize(u_tw, 3, -1, fixed_wrap, fixed_truncate);
        check(std_logic_vector(ru_tw_3_m1) = "00000", "tw ufixed resize(0.125,3,-1) got " & to_string(ru_tw_3_m1));
        u_tw := "0000100";   -- 0.5
        -- ufixed 0.5 -> (3 downto 0) fixed_truncate/fixed_wrap: 0000 = 0.0
        ru_tw_3_0 := resize(u_tw, 3, 0, fixed_wrap, fixed_truncate);
        check(std_logic_vector(ru_tw_3_0) = "0000", "tw ufixed resize(0.5,3,0) got " & to_string(ru_tw_3_0));
        s_tw := "0101100";   -- 5.5
        -- sfixed 5.5 -> (3 downto -1) fixed_truncate/fixed_wrap: 01011 = 5.5
        rs_tw_3_m1 := resize(s_tw, 3, -1, fixed_wrap, fixed_truncate);
        check(std_logic_vector(rs_tw_3_m1) = "01011", "tw sfixed resize(5.5,3,-1) got " & to_string(rs_tw_3_m1));
        s_tw := "1010100";   -- -5.5
        -- sfixed -5.5 -> (3 downto -1) fixed_truncate/fixed_wrap: 10101 = -5.5
        rs_tw_3_m1 := resize(s_tw, 3, -1, fixed_wrap, fixed_truncate);
        check(std_logic_vector(rs_tw_3_m1) = "10101", "tw sfixed resize(-5.5,3,-1) got " & to_string(rs_tw_3_m1));
        s_tw := "1111111";   -- -0.125
        -- sfixed -0.125 -> (3 downto -1) fixed_truncate/fixed_wrap: 11111 = -0.5
        rs_tw_3_m1 := resize(s_tw, 3, -1, fixed_wrap, fixed_truncate);
        check(std_logic_vector(rs_tw_3_m1) = "11111", "tw sfixed resize(-0.125,3,-1) got " & to_string(rs_tw_3_m1));
        s_tw := "0111111";   -- 7.875
        -- sfixed 7.875 -> (3 downto -1) fixed_truncate/fixed_wrap: 01111 = 7.5
        rs_tw_3_m1 := resize(s_tw, 3, -1, fixed_wrap, fixed_truncate);
        check(std_logic_vector(rs_tw_3_m1) = "01111", "tw sfixed resize(7.875,3,-1) got " & to_string(rs_tw_3_m1));
        -- sfixed 7.875 -> (2 downto 0) fixed_truncate/fixed_wrap: 111 = -1.0
        rs_tw_2_0 := resize(s_tw, 2, 0, fixed_wrap, fixed_truncate);
        check(std_logic_vector(rs_tw_2_0) = "111", "tw sfixed resize(7.875,2,0) got " & to_string(rs_tw_2_0));
        s_tw := "1000000";   -- -8.0
        -- sfixed -8.0 -> (2 downto 0) fixed_truncate/fixed_wrap: 000 = 0.0
        rs_tw_2_0 := resize(s_tw, 2, 0, fixed_wrap, fixed_truncate);
        check(std_logic_vector(rs_tw_2_0) = "000", "tw sfixed resize(-8.0,2,0) got " & to_string(rs_tw_2_0));
        s_tw := "1111100";   -- -0.5
        -- sfixed -0.5 -> (3 downto 0) fixed_truncate/fixed_wrap: 1111 = -1.0
        rs_tw_3_0 := resize(s_tw, 3, 0, fixed_wrap, fixed_truncate);
        check(std_logic_vector(rs_tw_3_0) = "1111", "tw sfixed resize(-0.5,3,0) got " & to_string(rs_tw_3_0));
        s_tw := "0000100";   -- 0.5
        -- sfixed 0.5 -> (3 downto 0) fixed_truncate/fixed_wrap: 0000 = 0.0
        rs_tw_3_0 := resize(s_tw, 3, 0, fixed_wrap, fixed_truncate);
        check(std_logic_vector(rs_tw_3_0) = "0000", "tw sfixed resize(0.5,3,0) got " & to_string(rs_tw_3_0));
        s_tw := "1010100";   -- -5.5
        -- sfixed -5.5 -> (1 downto -1) fixed_truncate/fixed_wrap: 101 = -1.5
        rs_tw_1_m1 := resize(s_tw, 1, -1, fixed_wrap, fixed_truncate);
        check(std_logic_vector(rs_tw_1_m1) = "101", "tw sfixed resize(-5.5,1,-1) got " & to_string(rs_tw_1_m1));
        if ok then report "PASS"; end if;
        wait;
    end process;
end architecture;


-- ==== e2_audit_fixed_arith_2d ====
-- BD2 E2 D-a2 audit of IEEE.FIXED_GENERIC_PKG (RESIZE of sfixed under the default fixed_pkg instance (fixed_round, fixed_saturate)).
-- Expected values are derived from the package body
-- third_party/ieee-derived/2008/ieee/fixed_generic_pkg-body.vhdl (IEEE 1076-2019 G.4);
-- each check's comment cites the body lines of the algorithm and the derivation.
-- The body is the formal definition: a native value that differs from it is a bug.
library ieee;
use ieee.std_logic_1164.all;
use ieee.numeric_std.all;
use ieee.fixed_float_types.all;
use ieee.fixed_pkg.all;
entity e2_audit_fixed_arith_2d is
end entity;

architecture test of e2_audit_fixed_arith_2d is

begin
    process
        variable ok : boolean := true;
        procedure check (cond : boolean; msg : string) is
        begin
            assert cond report msg severity error;
            if not cond then ok := false; end if;
        end procedure;
        variable s_dflt : sfixed(3 downto -3);
        variable rs_dflt_3_m1 : sfixed(3 downto -1);
        variable rs_dflt_2_0 : sfixed(2 downto 0);
        variable rs_dflt_3_0 : sfixed(3 downto 0);
        variable rs_dflt_1_m1 : sfixed(1 downto -1);
        variable rs_dflt_4_2 : sfixed(4 downto 2);
        variable rs_dflt_5_m5 : sfixed(5 downto -5);
        variable rs_dflt_m4_m6 : sfixed(-4 downto -6);
        variable rs_dflt_3_m2 : sfixed(3 downto -2);
    begin
        -- === sfixed under the default fixed_pkg instance: fixed_round, fixed_saturate; body resize :3395-3494, round_fixed :242-281, saturate :2922-2933
        s_dflt := "0101100";   -- 5.5
        -- sfixed 5.5 -> (3 downto -1) fixed_round/fixed_saturate: 01011 = 5.5
        rs_dflt_3_m1 := resize(s_dflt, 3, -1);
        check(std_logic_vector(rs_dflt_3_m1) = "01011", "dflt sfixed resize(5.5,3,-1) got " & to_string(rs_dflt_3_m1));
        s_dflt := "1010100";   -- -5.5
        -- sfixed -5.5 -> (3 downto -1) fixed_round/fixed_saturate: 10101 = -5.5
        rs_dflt_3_m1 := resize(s_dflt, 3, -1);
        check(std_logic_vector(rs_dflt_3_m1) = "10101", "dflt sfixed resize(-5.5,3,-1) got " & to_string(rs_dflt_3_m1));
        s_dflt := "1111111";   -- -0.125
        -- sfixed -0.125 -> (3 downto -1) fixed_round/fixed_saturate: 00000 = 0.0
        rs_dflt_3_m1 := resize(s_dflt, 3, -1);
        check(std_logic_vector(rs_dflt_3_m1) = "00000", "dflt sfixed resize(-0.125,3,-1) got " & to_string(rs_dflt_3_m1));
        s_dflt := "0111111";   -- 7.875
        -- sfixed 7.875 -> (3 downto -1) fixed_round/fixed_saturate: 01111 = 7.5
        rs_dflt_3_m1 := resize(s_dflt, 3, -1);
        check(std_logic_vector(rs_dflt_3_m1) = "01111", "dflt sfixed resize(7.875,3,-1) got " & to_string(rs_dflt_3_m1));
        -- sfixed 7.875 -> (2 downto 0) fixed_round/fixed_saturate: 011 = 3.0
        rs_dflt_2_0 := resize(s_dflt, 2, 0);
        check(std_logic_vector(rs_dflt_2_0) = "011", "dflt sfixed resize(7.875,2,0) got " & to_string(rs_dflt_2_0));
        s_dflt := "1000000";   -- -8.0
        -- sfixed -8.0 -> (2 downto 0) fixed_round/fixed_saturate: 100 = -4.0
        rs_dflt_2_0 := resize(s_dflt, 2, 0);
        check(std_logic_vector(rs_dflt_2_0) = "100", "dflt sfixed resize(-8.0,2,0) got " & to_string(rs_dflt_2_0));
        s_dflt := "1111100";   -- -0.5
        -- sfixed -0.5 -> (3 downto 0) fixed_round/fixed_saturate: 0000 = 0.0
        rs_dflt_3_0 := resize(s_dflt, 3, 0);
        check(std_logic_vector(rs_dflt_3_0) = "0000", "dflt sfixed resize(-0.5,3,0) got " & to_string(rs_dflt_3_0));
        s_dflt := "0000100";   -- 0.5
        -- sfixed 0.5 -> (3 downto 0) fixed_round/fixed_saturate: 0000 = 0.0
        rs_dflt_3_0 := resize(s_dflt, 3, 0);
        check(std_logic_vector(rs_dflt_3_0) = "0000", "dflt sfixed resize(0.5,3,0) got " & to_string(rs_dflt_3_0));
        s_dflt := "1010100";   -- -5.5
        -- sfixed -5.5 -> (1 downto -1) fixed_round/fixed_saturate: 100 = -2.0
        rs_dflt_1_m1 := resize(s_dflt, 1, -1);
        check(std_logic_vector(rs_dflt_1_m1) = "100", "dflt sfixed resize(-5.5,1,-1) got " & to_string(rs_dflt_1_m1));
        s_dflt := "0111111";   -- 7.875
        -- sfixed 7.875 -> (4 downto 2) fixed_round/fixed_saturate: 010 = 8.0
        rs_dflt_4_2 := resize(s_dflt, 4, 2);
        check(std_logic_vector(rs_dflt_4_2) = "010", "dflt sfixed resize(7.875,4,2) got " & to_string(rs_dflt_4_2));
        s_dflt := "1111111";   -- -0.125
        -- sfixed -0.125 -> (4 downto 2) fixed_round/fixed_saturate: 000 = 0.0
        rs_dflt_4_2 := resize(s_dflt, 4, 2);
        check(std_logic_vector(rs_dflt_4_2) = "000", "dflt sfixed resize(-0.125,4,2) got " & to_string(rs_dflt_4_2));
        s_dflt := "1000001";   -- -7.875
        -- sfixed -7.875 -> (5 downto -5) fixed_round/fixed_saturate: 11100000100 = -7.875
        rs_dflt_5_m5 := resize(s_dflt, 5, -5);
        check(std_logic_vector(rs_dflt_5_m5) = "11100000100", "dflt sfixed resize(-7.875,5,-5) got " & to_string(rs_dflt_5_m5));
        s_dflt := "0101100";   -- 5.5
        -- sfixed 5.5 -> (-4 downto -6) fixed_round/fixed_saturate: 011 = 0.046875
        rs_dflt_m4_m6 := resize(s_dflt, -4, -6);
        check(std_logic_vector(rs_dflt_m4_m6) = "011", "dflt sfixed resize(5.5,-4,-6) got " & to_string(rs_dflt_m4_m6));
        s_dflt := "1000000";   -- -8.0
        -- sfixed -8.0 -> (-4 downto -6) fixed_round/fixed_saturate: 100 = -0.0625
        rs_dflt_m4_m6 := resize(s_dflt, -4, -6);
        check(std_logic_vector(rs_dflt_m4_m6) = "100", "dflt sfixed resize(-8.0,-4,-6) got " & to_string(rs_dflt_m4_m6));
        s_dflt := "1111110";   -- -0.25
        -- sfixed -0.25 -> (3 downto -2) fixed_round/fixed_saturate: 111111 = -0.25
        rs_dflt_3_m2 := resize(s_dflt, 3, -2);
        check(std_logic_vector(rs_dflt_3_m2) = "111111", "dflt sfixed resize(-0.25,3,-2) got " & to_string(rs_dflt_3_m2));
        if ok then report "PASS"; end if;
        wait;
    end process;
end architecture;


-- ==== e2_audit_fixed_arith_3a ====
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


-- ==== e2_audit_fixed_arith_3a2 ====
-- BD2 E2 D-a2 audit of IEEE.FIXED_GENERIC_PKG (TO_UFIXED(NATURAL)/TO_SFIXED(INTEGER) with a positive right index (value scaled down by resize round)).
-- Expected values are derived from the package body
-- third_party/ieee-derived/2008/ieee/fixed_generic_pkg-body.vhdl (IEEE 1076-2019 G.4);
-- each check's comment cites the body lines of the algorithm and the derivation.
-- The body is the formal definition: a native value that differs from it is a bug.
library ieee;
use ieee.std_logic_1164.all;
use ieee.numeric_std.all;
use ieee.fixed_float_types.all;
use ieee.fixed_pkg.all;
entity e2_audit_fixed_arith_3a2 is
end entity;

architecture test of e2_audit_fixed_arith_3a2 is

begin
    process
        variable ok : boolean := true;
        procedure check (cond : boolean; msg : string) is
        begin
            assert cond report msg severity error;
            if not cond then ok := false; end if;
        end procedure;
        variable c25 : ufixed(5 downto 2);
        variable c26 : ufixed(6 downto 3);
        variable c27 : ufixed(5 downto 2);
        variable c28 : ufixed(4 downto 2);
        variable c29 : ufixed(4 downto 1);
        variable c30 : sfixed(5 downto 2);
        variable c31 : sfixed(5 downto 2);
        variable c32 : sfixed(5 downto 2);
        variable c33 : sfixed(4 downto 2);
        variable c34 : sfixed(4 downto 1);
    begin
        -- to_ufixed(3, 5, 2): body :2473-2518 sresult(left downto 0) then resize(left, right) rounds the dropped low bits (round_fixed :209-240) -> 0001 (4.0)
        c25 := to_ufixed(3, 5, 2);
        check(std_logic_vector(c25) = "0001", "to_ufixed(3, 5, 2) got " & to_string(c25));
        -- to_ufixed(9, 6, 3): body :2473-2518 sresult(left downto 0) then resize(left, right) rounds the dropped low bits (round_fixed :209-240) -> 0001 (8.0)
        c26 := to_ufixed(9, 6, 3);
        check(std_logic_vector(c26) = "0001", "to_ufixed(9, 6, 3) got " & to_string(c26));
        -- to_ufixed(6, 5, 2): body :2473-2518 sresult(left downto 0) then resize(left, right) rounds the dropped low bits (round_fixed :209-240) -> 0010 (8.0)
        c27 := to_ufixed(6, 5, 2);
        check(std_logic_vector(c27) = "0010", "to_ufixed(6, 5, 2) got " & to_string(c27));
        -- to_ufixed(2, 4, 2): body :2473-2518 sresult(left downto 0) then resize(left, right) rounds the dropped low bits (round_fixed :209-240) -> 000 (0.0)
        c28 := to_ufixed(2, 4, 2);
        check(std_logic_vector(c28) = "000", "to_ufixed(2, 4, 2) got " & to_string(c28));
        -- to_ufixed(5, 4, 1): body :2473-2518 sresult(left downto 0) then resize(left, right) rounds the dropped low bits (round_fixed :209-240) -> 0010 (4.0)
        c29 := to_ufixed(5, 4, 1);
        check(std_logic_vector(c29) = "0010", "to_ufixed(5, 4, 1) got " & to_string(c29));
        -- to_sfixed(-5, 5, 2): body :2520-2577 sresult then resize(left, right) rounds the dropped low bits (round_fixed :242-281) -> 1111 (-4.0)
        c30 := to_sfixed(-5, 5, 2);
        check(std_logic_vector(c30) = "1111", "to_sfixed(-5, 5, 2) got " & to_string(c30));
        -- to_sfixed(5, 5, 2): body :2520-2577 sresult then resize(left, right) rounds the dropped low bits (round_fixed :242-281) -> 0001 (4.0)
        c31 := to_sfixed(5, 5, 2);
        check(std_logic_vector(c31) = "0001", "to_sfixed(5, 5, 2) got " & to_string(c31));
        -- to_sfixed(-6, 5, 2): body :2520-2577 sresult then resize(left, right) rounds the dropped low bits (round_fixed :242-281) -> 1110 (-8.0)
        c32 := to_sfixed(-6, 5, 2);
        check(std_logic_vector(c32) = "1110", "to_sfixed(-6, 5, 2) got " & to_string(c32));
        -- to_sfixed(-2, 4, 2): body :2520-2577 sresult then resize(left, right) rounds the dropped low bits (round_fixed :242-281) -> 000 (0.0)
        c33 := to_sfixed(-2, 4, 2);
        check(std_logic_vector(c33) = "000", "to_sfixed(-2, 4, 2) got " & to_string(c33));
        -- to_sfixed(7, 4, 1): body :2520-2577 sresult then resize(left, right) rounds the dropped low bits (round_fixed :242-281) -> 0100 (8.0)
        c34 := to_sfixed(7, 4, 1);
        check(std_logic_vector(c34) = "0100", "to_sfixed(7, 4, 1) got " & to_string(c34));
        if ok then report "PASS"; end if;
        wait;
    end process;
end architecture;


-- ==== e2_audit_fixed_arith_3b ====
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


-- ==== e2_audit_fixed_arith_3c1 ====
-- BD2 E2 D-a2 audit of IEEE.FIXED_GENERIC_PKG (TO_UFIXED (UNSIGNED, left, right)).
-- Expected values are derived from the package body
-- third_party/ieee-derived/2008/ieee/fixed_generic_pkg-body.vhdl (IEEE 1076-2019 G.4);
-- each check's comment cites the body lines of the algorithm and the derivation.
-- The body is the formal definition: a native value that differs from it is a bug.
library ieee;
use ieee.std_logic_1164.all;
use ieee.numeric_std.all;
use ieee.fixed_float_types.all;
use ieee.fixed_pkg.all;
entity e2_audit_fixed_arith_3c1 is
end entity;

architecture test of e2_audit_fixed_arith_3c1 is

begin
    process
        variable ok : boolean := true;
        procedure check (cond : boolean; msg : string) is
        begin
            assert cond report msg severity error;
            if not cond then ok := false; end if;
        end procedure;
        variable un : unsigned(3 downto 0);
        variable sg : signed(3 downto 0);
        variable sv : std_ulogic_vector(3 downto 0);
        variable uf : ufixed(3 downto -2);
        variable sf : sfixed(3 downto -2);
        variable c70 : ufixed(5 downto -2);
        variable c71 : ufixed(2 downto 0);
        variable c72 : ufixed(3 downto 1);
        variable c73 : ufixed(3 downto 0);
        variable c74 : ufixed(7 downto 2);
        variable c75 : ufixed(1 downto -1);
        variable c76 : ufixed(4 downto 4);
    begin
        un := "1011"; sg := "1011"; sv := "1011"; uf := "010110"; sf := "101010";
        -- to_ufixed(un, 5, -2): body :2696-2718 resize(UNRESOLVED_ufixed(arg) of index (3 downto 0), left, right, round, saturate); value 11 -> 00101100 (11.0)
        c70 := to_ufixed(un, 5, -2);
        check(std_logic_vector(c70) = "00101100", "to_ufixed(un, 5, -2) got " & to_string(c70));
        -- to_ufixed(un, 2, 0): body :2696-2718 resize(UNRESOLVED_ufixed(arg) of index (3 downto 0), left, right, round, saturate); value 11 -> 111 (7.0)
        c71 := to_ufixed(un, 2, 0);
        check(std_logic_vector(c71) = "111", "to_ufixed(un, 2, 0) got " & to_string(c71));
        -- to_ufixed(un, 3, 1): body :2696-2718 resize(UNRESOLVED_ufixed(arg) of index (3 downto 0), left, right, round, saturate); value 11 -> 110 (12.0)
        c72 := to_ufixed(un, 3, 1);
        check(std_logic_vector(c72) = "110", "to_ufixed(un, 3, 1) got " & to_string(c72));
        -- to_ufixed(un, 3, 0): body :2696-2718 resize(UNRESOLVED_ufixed(arg) of index (3 downto 0), left, right, round, saturate); value 11 -> 1011 (11.0)
        c73 := to_ufixed(un, 3, 0);
        check(std_logic_vector(c73) = "1011", "to_ufixed(un, 3, 0) got " & to_string(c73));
        -- to_ufixed(un, 7, 2): body :2696-2718 resize(UNRESOLVED_ufixed(arg) of index (3 downto 0), left, right, round, saturate); value 11 -> 000011 (12.0)
        c74 := to_ufixed(un, 7, 2);
        check(std_logic_vector(c74) = "000011", "to_ufixed(un, 7, 2) got " & to_string(c74));
        -- to_ufixed(un, 1, -1): body :2696-2718 resize(UNRESOLVED_ufixed(arg) of index (3 downto 0), left, right, round, saturate); value 11 -> 111 (3.5)
        c75 := to_ufixed(un, 1, -1);
        check(std_logic_vector(c75) = "111", "to_ufixed(un, 1, -1) got " & to_string(c75));
        -- to_ufixed(un, 4, 4): body :2696-2718 resize(UNRESOLVED_ufixed(arg) of index (3 downto 0), left, right, round, saturate); value 11 -> 1 (16.0)
        c76 := to_ufixed(un, 4, 4);
        check(std_logic_vector(c76) = "1", "to_ufixed(un, 4, 4) got " & to_string(c76));
        if ok then report "PASS"; end if;
        wait;
    end process;
end architecture;


-- ==== e2_audit_fixed_arith_3c2 ====
-- BD2 E2 D-a2 audit of IEEE.FIXED_GENERIC_PKG (TO_SFIXED (SIGNED, left, right)).
-- Expected values are derived from the package body
-- third_party/ieee-derived/2008/ieee/fixed_generic_pkg-body.vhdl (IEEE 1076-2019 G.4);
-- each check's comment cites the body lines of the algorithm and the derivation.
-- The body is the formal definition: a native value that differs from it is a bug.
library ieee;
use ieee.std_logic_1164.all;
use ieee.numeric_std.all;
use ieee.fixed_float_types.all;
use ieee.fixed_pkg.all;
entity e2_audit_fixed_arith_3c2 is
end entity;

architecture test of e2_audit_fixed_arith_3c2 is

begin
    process
        variable ok : boolean := true;
        procedure check (cond : boolean; msg : string) is
        begin
            assert cond report msg severity error;
            if not cond then ok := false; end if;
        end procedure;
        variable un : unsigned(3 downto 0);
        variable sg : signed(3 downto 0);
        variable sv : std_ulogic_vector(3 downto 0);
        variable uf : ufixed(3 downto -2);
        variable sf : sfixed(3 downto -2);
        variable c77 : sfixed(5 downto -2);
        variable c78 : sfixed(2 downto 0);
        variable c79 : sfixed(3 downto 1);
        variable c80 : sfixed(3 downto 0);
        variable c81 : sfixed(1 downto -1);
    begin
        un := "1011"; sg := "1011"; sv := "1011"; uf := "010110"; sf := "101010";
        -- to_sfixed(sg, 5, -2): body :2733-2756 resize(UNRESOLVED_sfixed(arg) of index (3 downto 0), ...); value -5 -> 11101100 (-5.0)
        c77 := to_sfixed(sg, 5, -2);
        check(std_logic_vector(c77) = "11101100", "to_sfixed(sg, 5, -2) got " & to_string(c77));
        -- to_sfixed(sg, 2, 0): body :2733-2756 resize(UNRESOLVED_sfixed(arg) of index (3 downto 0), ...); value -5 -> 100 (-4.0)
        c78 := to_sfixed(sg, 2, 0);
        check(std_logic_vector(c78) = "100", "to_sfixed(sg, 2, 0) got " & to_string(c78));
        -- to_sfixed(sg, 3, 1): body :2733-2756 resize(UNRESOLVED_sfixed(arg) of index (3 downto 0), ...); value -5 -> 110 (-4.0)
        c79 := to_sfixed(sg, 3, 1);
        check(std_logic_vector(c79) = "110", "to_sfixed(sg, 3, 1) got " & to_string(c79));
        -- to_sfixed(sg, 3, 0): body :2733-2756 resize(UNRESOLVED_sfixed(arg) of index (3 downto 0), ...); value -5 -> 1011 (-5.0)
        c80 := to_sfixed(sg, 3, 0);
        check(std_logic_vector(c80) = "1011", "to_sfixed(sg, 3, 0) got " & to_string(c80));
        -- to_sfixed(sg, 1, -1): body :2733-2756 resize(UNRESOLVED_sfixed(arg) of index (3 downto 0), ...); value -5 -> 100 (-2.0)
        c81 := to_sfixed(sg, 1, -1);
        check(std_logic_vector(c81) = "100", "to_sfixed(sg, 1, -1) got " & to_string(c81));
        if ok then report "PASS"; end if;
        wait;
    end process;
end architecture;


-- ==== e2_audit_fixed_arith_3c3 ====
-- BD2 E2 D-a2 audit of IEEE.FIXED_GENERIC_PKG (TO_UFIXED/TO_SFIXED (STD_ULOGIC_VECTOR, left, right)).
-- Expected values are derived from the package body
-- third_party/ieee-derived/2008/ieee/fixed_generic_pkg-body.vhdl (IEEE 1076-2019 G.4);
-- each check's comment cites the body lines of the algorithm and the derivation.
-- The body is the formal definition: a native value that differs from it is a bug.
library ieee;
use ieee.std_logic_1164.all;
use ieee.numeric_std.all;
use ieee.fixed_float_types.all;
use ieee.fixed_pkg.all;
entity e2_audit_fixed_arith_3c3 is
end entity;

architecture test of e2_audit_fixed_arith_3c3 is

begin
    process
        variable ok : boolean := true;
        procedure check (cond : boolean; msg : string) is
        begin
            assert cond report msg severity error;
            if not cond then ok := false; end if;
        end procedure;
        variable un : unsigned(3 downto 0);
        variable sg : signed(3 downto 0);
        variable sv : std_ulogic_vector(3 downto 0);
        variable uf : ufixed(3 downto -2);
        variable sf : sfixed(3 downto -2);
        variable c82 : ufixed(1 downto -2);
        variable c83 : ufixed(3 downto 0);
        variable c84 : ufixed(0 downto -3);
        variable c85 : sfixed(1 downto -2);
        variable c86 : sfixed(3 downto 0);
    begin
        un := "1011"; sg := "1011"; sv := "1011"; uf := "010110"; sf := "101010";
        -- to_ufixed(sv, 1, -2): body :345-369 (SLV, left, right): bits assigned in place, no scaling -> 1011 (2.75)
        c82 := to_ufixed(sv, 1, -2);
        check(std_logic_vector(c82) = "1011", "to_ufixed(sv, 1, -2) got " & to_string(c82));
        -- to_ufixed(sv, 3, 0): body :345-369 (SLV, left, right): bits assigned in place, no scaling -> 1011 (11.0)
        c83 := to_ufixed(sv, 3, 0);
        check(std_logic_vector(c83) = "1011", "to_ufixed(sv, 3, 0) got " & to_string(c83));
        -- to_ufixed(sv, 0, -3): body :345-369 (SLV, left, right): bits assigned in place, no scaling -> 1011 (1.375)
        c84 := to_ufixed(sv, 0, -3);
        check(std_logic_vector(c84) = "1011", "to_ufixed(sv, 0, -3) got " & to_string(c84));
        -- to_sfixed(sv, 1, -2): body :371-395 same, signed -> 1011 (-1.25)
        c85 := to_sfixed(sv, 1, -2);
        check(std_logic_vector(c85) = "1011", "to_sfixed(sv, 1, -2) got " & to_string(c85));
        -- to_sfixed(sv, 3, 0): body :371-395 same, signed -> 1011 (-5.0)
        c86 := to_sfixed(sv, 3, 0);
        check(std_logic_vector(c86) = "1011", "to_sfixed(sv, 3, 0) got " & to_string(c86));
        if ok then report "PASS"; end if;
        wait;
    end process;
end architecture;


-- ==== e2_audit_fixed_arith_3c4 ====
-- BD2 E2 D-a2 audit of IEEE.FIXED_GENERIC_PKG (TO_UFIXED (UNSIGNED) and TO_SFIXED (SIGNED) without range).
-- Expected values are derived from the package body
-- third_party/ieee-derived/2008/ieee/fixed_generic_pkg-body.vhdl (IEEE 1076-2019 G.4);
-- each check's comment cites the body lines of the algorithm and the derivation.
-- The body is the formal definition: a native value that differs from it is a bug.
library ieee;
use ieee.std_logic_1164.all;
use ieee.numeric_std.all;
use ieee.fixed_float_types.all;
use ieee.fixed_pkg.all;
entity e2_audit_fixed_arith_3c4 is
end entity;

architecture test of e2_audit_fixed_arith_3c4 is

begin
    process
        variable ok : boolean := true;
        procedure check (cond : boolean; msg : string) is
        begin
            assert cond report msg severity error;
            if not cond then ok := false; end if;
        end procedure;
        variable un : unsigned(3 downto 0);
        variable sg : signed(3 downto 0);
        variable sv : std_ulogic_vector(3 downto 0);
        variable uf : ufixed(3 downto -2);
        variable sf : sfixed(3 downto -2);
        variable c87 : ufixed(3 downto 0);
        variable c88 : sfixed(3 downto 0);
    begin
        un := "1011"; sg := "1011"; sv := "1011"; uf := "010110"; sf := "101010";
        -- to_ufixed(un): body :2720-2731 index (length-1 downto 0) unscaled -> 1011 (11.0)
        c87 := to_ufixed(un);
        check(std_logic_vector(c87) = "1011", "to_ufixed(un) got " & to_string(c87));
        -- to_sfixed(sg): body :2757-2769 index (length-1 downto 0) unscaled -> 1011 (-5.0)
        c88 := to_sfixed(sg);
        check(std_logic_vector(c88) = "1011", "to_sfixed(sg) got " & to_string(c88));
        if ok then report "PASS"; end if;
        wait;
    end process;
end architecture;


-- ==== e2_audit_fixed_arith_3c5 ====
-- BD2 E2 D-a2 audit of IEEE.FIXED_GENERIC_PKG (TO_SFIXED (ufixed) and TO_UFIXED (sfixed)).
-- Expected values are derived from the package body
-- third_party/ieee-derived/2008/ieee/fixed_generic_pkg-body.vhdl (IEEE 1076-2019 G.4);
-- each check's comment cites the body lines of the algorithm and the derivation.
-- The body is the formal definition: a native value that differs from it is a bug.
library ieee;
use ieee.std_logic_1164.all;
use ieee.numeric_std.all;
use ieee.fixed_float_types.all;
use ieee.fixed_pkg.all;
entity e2_audit_fixed_arith_3c5 is
end entity;

architecture test of e2_audit_fixed_arith_3c5 is

begin
    process
        variable ok : boolean := true;
        procedure check (cond : boolean; msg : string) is
        begin
            assert cond report msg severity error;
            if not cond then ok := false; end if;
        end procedure;
        variable un : unsigned(3 downto 0);
        variable sg : signed(3 downto 0);
        variable sv : std_ulogic_vector(3 downto 0);
        variable uf : ufixed(3 downto -2);
        variable sf : sfixed(3 downto -2);
        variable c89 : sfixed(4 downto -2);
        variable c90 : ufixed(3 downto -2);
    begin
        un := "1011"; sg := "1011"; sv := "1011"; uf := "010110"; sf := "101010";
        -- to_sfixed(uf): body :2770-2783 ufixed(3 downto -2)=5.5 -> sfixed one bit wider, sign bit '0' -> 0010110 (5.5)
        c89 := to_sfixed(uf);
        check(std_logic_vector(c89) = "0010110", "to_sfixed(uf) got " & to_string(c89));
        -- to_ufixed(sfixed) (body :283-300) is local to the package body, not declared in fixed_generic_pkg:
        -- a user call is illegal (no visible function), so it is not audited here.
        if ok then report "PASS"; end if;
        wait;
    end process;
end architecture;


-- ==== e2_audit_fixed_arith_3d ====
-- BD2 E2 D-a2 audit of IEEE.FIXED_GENERIC_PKG (TO_REAL and TO_INTEGER (ufixed/sfixed), rounding, saturation, metavalue and 'H'/'L' bits).
-- Expected values are derived from the package body
-- third_party/ieee-derived/2008/ieee/fixed_generic_pkg-body.vhdl (IEEE 1076-2019 G.4);
-- each check's comment cites the body lines of the algorithm and the derivation.
-- The body is the formal definition: a native value that differs from it is a bug.
library ieee;
use ieee.std_logic_1164.all;
use ieee.numeric_std.all;
use ieee.fixed_float_types.all;
use ieee.fixed_pkg.all;
entity e2_audit_fixed_arith_3d is
end entity;

architecture test of e2_audit_fixed_arith_3d is

begin
    process
        variable ok : boolean := true;
        procedure check (cond : boolean; msg : string) is
        begin
            assert cond report msg severity error;
            if not cond then ok := false; end if;
        end procedure;
        variable v0 : ufixed(3 downto -2);
        variable v1 : ufixed(3 downto -2);
        variable v2 : ufixed(3 downto -2);
        variable v3 : ufixed(3 downto -2);
        variable v4 : sfixed(3 downto -2);
        variable v5 : sfixed(3 downto -2);
        variable v6 : sfixed(3 downto -2);
        variable v7 : sfixed(3 downto -2);
        variable v8 : sfixed(3 downto -2);
        variable v9 : sfixed(3 downto -2);
        variable v10 : ufixed(-1 downto -3);
        variable v11 : ufixed(-1 downto -3);
        variable v12 : ufixed(-1 downto -3);
        variable v13 : sfixed(-1 downto -3);
        variable v14 : sfixed(-1 downto -3);
        variable v15 : sfixed(-1 downto -3);
        variable v16 : ufixed(-2 downto -4);
        variable v17 : ufixed(0 downto -3);
        variable v18 : sfixed(0 downto -3);
        variable v19 : ufixed(3 downto -2);
        variable v20 : ufixed(3 downto -2);
        variable v21 : ufixed(3 downto -2);
        variable hl1 : ufixed(3 downto -2);
        variable hl2 : sfixed(3 downto -2);
        variable hx : ufixed(3 downto -2);
        variable hxs : sfixed(3 downto -2);
    begin
        v0 := "010110";
        -- to_real(v0): body :3115-3173 sum of 2**i over set bits = 5.5
        check(to_real(v0) = 5.5, "to_real(v0) got " & real'image(to_real(v0)));
        -- to_integer(v0): body :3175-: left=3 resize to (left+1 downto 0), default round_nearest/saturate = 6
        check(to_integer(v0) = 6, "to_integer(v0) got " & integer'image(to_integer(v0)));
        v1 := "000001";
        -- to_real(v1): body :3115-3173 sum of 2**i over set bits = 0.25
        check(to_real(v1) = 0.25, "to_real(v1) got " & real'image(to_real(v1)));
        -- to_integer(v1): body :3175-: left=3 resize to (left+1 downto 0), default round_nearest/saturate = 0
        check(to_integer(v1) = 0, "to_integer(v1) got " & integer'image(to_integer(v1)));
        v2 := "111111";
        -- to_real(v2): body :3115-3173 sum of 2**i over set bits = 15.75
        check(to_real(v2) = 15.75, "to_real(v2) got " & real'image(to_real(v2)));
        -- to_integer(v2): body :3175-: left=3 resize to (left+1 downto 0), default round_nearest/saturate = 16
        check(to_integer(v2) = 16, "to_integer(v2) got " & integer'image(to_integer(v2)));
        v3 := "000000";
        -- to_real(v3): body :3115-3173 sum of 2**i over set bits = 0.0
        check(to_real(v3) = 0.0, "to_real(v3) got " & real'image(to_real(v3)));
        -- to_integer(v3): body :3175-: left=3 resize to (left+1 downto 0), default round_nearest/saturate = 0
        check(to_integer(v3) = 0, "to_integer(v3) got " & integer'image(to_integer(v3)));
        v4 := "101010";
        -- to_real(v4): body :3115-3173 sum of 2**i over set bits = -5.5
        check(to_real(v4) = -5.5, "to_real(v4) got " & real'image(to_real(v4)));
        -- to_integer(v4): body :3206-: left=3 resize to (left+1 downto 0), default round_nearest/saturate = -6
        check(to_integer(v4) = -6, "to_integer(v4) got " & integer'image(to_integer(v4)));
        v5 := "101110";
        -- to_real(v5): body :3115-3173 sum of 2**i over set bits = -4.5
        check(to_real(v5) = -4.5, "to_real(v5) got " & real'image(to_real(v5)));
        -- to_integer(v5): body :3206-: left=3 resize to (left+1 downto 0), default round_nearest/saturate = -4
        check(to_integer(v5) = -4, "to_integer(v5) got " & integer'image(to_integer(v5)));
        v6 := "111111";
        -- to_real(v6): body :3115-3173 sum of 2**i over set bits = -0.25
        check(to_real(v6) = -0.25, "to_real(v6) got " & real'image(to_real(v6)));
        -- to_integer(v6): body :3206-: left=3 resize to (left+1 downto 0), default round_nearest/saturate = 0
        check(to_integer(v6) = 0, "to_integer(v6) got " & integer'image(to_integer(v6)));
        v7 := "100000";
        -- to_real(v7): body :3115-3173 sum of 2**i over set bits = -8.0
        check(to_real(v7) = -8.0, "to_real(v7) got " & real'image(to_real(v7)));
        -- to_integer(v7): body :3206-: left=3 resize to (left+1 downto 0), default round_nearest/saturate = -8
        check(to_integer(v7) = -8, "to_integer(v7) got " & integer'image(to_integer(v7)));
        v8 := "011111";
        -- to_real(v8): body :3115-3173 sum of 2**i over set bits = 7.75
        check(to_real(v8) = 7.75, "to_real(v8) got " & real'image(to_real(v8)));
        -- to_integer(v8): body :3206-: left=3 resize to (left+1 downto 0), default round_nearest/saturate = 8
        check(to_integer(v8) = 8, "to_integer(v8) got " & integer'image(to_integer(v8)));
        v9 := "110101";
        -- to_real(v9): body :3115-3173 sum of 2**i over set bits = -2.75
        check(to_real(v9) = -2.75, "to_real(v9) got " & real'image(to_real(v9)));
        -- to_integer(v9): body :3206-: left=3 resize to (left+1 downto 0), default round_nearest/saturate = -3
        check(to_integer(v9) = -3, "to_integer(v9) got " & integer'image(to_integer(v9)));
        v10 := "110";
        -- to_real(v10): body :3115-3173 sum of 2**i over set bits = 0.75
        check(to_real(v10) = 0.75, "to_real(v10) got " & real'image(to_real(v10)));
        -- to_integer(v10): body :3175-: left=-1 resize to (left+1 downto 0), default round_nearest/saturate = 1
        check(to_integer(v10) = 1, "to_integer(v10) got " & integer'image(to_integer(v10)));
        v11 := "100";
        -- to_real(v11): body :3115-3173 sum of 2**i over set bits = 0.5
        check(to_real(v11) = 0.5, "to_real(v11) got " & real'image(to_real(v11)));
        -- to_integer(v11): body :3175-: left=-1 resize to (left+1 downto 0), default round_nearest/saturate = 0
        check(to_integer(v11) = 0, "to_integer(v11) got " & integer'image(to_integer(v11)));
        v12 := "111";
        -- to_real(v12): body :3115-3173 sum of 2**i over set bits = 0.875
        check(to_real(v12) = 0.875, "to_real(v12) got " & real'image(to_real(v12)));
        -- to_integer(v12): body :3175-: left=-1 resize to (left+1 downto 0), default round_nearest/saturate = 1
        check(to_integer(v12) = 1, "to_integer(v12) got " & integer'image(to_integer(v12)));
        v13 := "100";
        -- to_real(v13): body :3115-3173 sum of 2**i over set bits = -0.5
        check(to_real(v13) = -0.5, "to_real(v13) got " & real'image(to_real(v13)));
        -- to_integer(v13): body :3206-: left=-1 resize to (left+1 downto 0), default round_nearest/saturate = 0
        check(to_integer(v13) = 0, "to_integer(v13) got " & integer'image(to_integer(v13)));
        v14 := "110";
        -- to_real(v14): body :3115-3173 sum of 2**i over set bits = -0.25
        check(to_real(v14) = -0.25, "to_real(v14) got " & real'image(to_real(v14)));
        -- to_integer(v14): body :3206-: left=-1 resize to (left+1 downto 0), default round_nearest/saturate = 0
        check(to_integer(v14) = 0, "to_integer(v14) got " & integer'image(to_integer(v14)));
        v15 := "111";
        -- to_real(v15): body :3115-3173 sum of 2**i over set bits = -0.125
        check(to_real(v15) = -0.125, "to_real(v15) got " & real'image(to_real(v15)));
        -- to_integer(v15): body :3206-: left=-1 resize to (left+1 downto 0), default round_nearest/saturate = 0
        check(to_integer(v15) = 0, "to_integer(v15) got " & integer'image(to_integer(v15)));
        v16 := "111";
        -- to_real(v16): body :3115-3173 sum of 2**i over set bits = 0.4375
        check(to_real(v16) = 0.4375, "to_real(v16) got " & real'image(to_real(v16)));
        -- to_integer(v16): body :3175-: left=-2 -> 0 when left < -1 = 0
        check(to_integer(v16) = 0, "to_integer(v16) got " & integer'image(to_integer(v16)));
        v17 := "1011";
        -- to_real(v17): body :3115-3173 sum of 2**i over set bits = 1.375
        check(to_real(v17) = 1.375, "to_real(v17) got " & real'image(to_real(v17)));
        -- to_integer(v17): body :3175-: left=0 resize to (left+1 downto 0), default round_nearest/saturate = 1
        check(to_integer(v17) = 1, "to_integer(v17) got " & integer'image(to_integer(v17)));
        v18 := "1011";
        -- to_real(v18): body :3115-3173 sum of 2**i over set bits = -0.625
        check(to_real(v18) = -0.625, "to_real(v18) got " & real'image(to_real(v18)));
        -- to_integer(v18): body :3206-: left=0 resize to (left+1 downto 0), default round_nearest/saturate = -1
        check(to_integer(v18) = -1, "to_integer(v18) got " & integer'image(to_integer(v18)));
        v19 := "001001";
        -- to_real(v19): body :3115-3173 sum of 2**i over set bits = 2.25
        check(to_real(v19) = 2.25, "to_real(v19) got " & real'image(to_real(v19)));
        -- to_integer(v19): body :3175-: left=3 resize to (left+1 downto 0), default round_nearest/saturate = 2
        check(to_integer(v19) = 2, "to_integer(v19) got " & integer'image(to_integer(v19)));
        v20 := "001010";
        -- to_real(v20): body :3115-3173 sum of 2**i over set bits = 2.5
        check(to_real(v20) = 2.5, "to_real(v20) got " & real'image(to_real(v20)));
        -- to_integer(v20): body :3175-: left=3 resize to (left+1 downto 0), default round_nearest/saturate = 2
        check(to_integer(v20) = 2, "to_integer(v20) got " & integer'image(to_integer(v20)));
        v21 := "001011";
        -- to_real(v21): body :3115-3173 sum of 2**i over set bits = 2.75
        check(to_real(v21) = 2.75, "to_real(v21) got " & real'image(to_real(v21)));
        -- to_integer(v21): body :3175-: left=3 resize to (left+1 downto 0), default round_nearest/saturate = 3
        check(to_integer(v21) = 3, "to_integer(v21) got " & integer'image(to_integer(v21)));
        hl1 := "01H0L1";
        -- to_real(hl1): body :3141 To_X01 maps 'H'->'1', 'L'->'0' (not metavalues), value 6.25
        check(to_real(hl1) = 6.25, "to_real(hl1) got " & real'image(to_real(hl1)));
        -- to_integer(hl1): body :3190 Is_X('H'/'L') = false; resize copies the bits; numeric_std to_integer maps 'H'/'L' through To_01 -> 6
        check(to_integer(hl1) = 6, "to_integer(hl1) got " & integer'image(to_integer(hl1)));
        hl2 := "11H0L1";
        -- to_real(hl2): body :3141 To_X01 maps 'H'->'1', 'L'->'0' (not metavalues), value -1.75
        check(to_real(hl2) = -1.75, "to_real(hl2) got " & real'image(to_real(hl2)));
        -- to_integer(hl2): body :3190 Is_X('H'/'L') = false; resize copies the bits; numeric_std to_integer maps 'H'/'L' through To_01 -> -2
        check(to_integer(hl2) = -2, "to_integer(hl2) got " & integer'image(to_integer(hl2)));
        hx := "01X010";
        -- to_real(hx): body :3124-3133 Is_X -> warning and return 0.0
        check(to_real(hx) = 0.0, "to_real(hx) got " & real'image(to_real(hx)));
        -- to_integer(hx): body :3190-3196 Is_X(arg) -> warning and return 0
        check(to_integer(hx) = 0, "to_integer(hx) got " & integer'image(to_integer(hx)));
        hxs := "0101Z0";
        -- to_real(hxs): body :3124-3133 Is_X -> warning and return 0.0
        check(to_real(hxs) = 0.0, "to_real(hxs) got " & real'image(to_real(hxs)));
        -- to_integer(hxs): body :3190-3196 Is_X(arg) -> warning and return 0
        check(to_integer(hxs) = 0, "to_integer(hxs) got " & integer'image(to_integer(hxs)));
        if ok then report "PASS"; end if;
        wait;
    end process;
end architecture;


-- ==== e2_audit_fixed_arith_3e ====
-- BD2 E2 D-a2 audit of IEEE.FIXED_GENERIC_PKG (TO_UNSIGNED/TO_SIGNED (ufixed/sfixed), SATURATE).
-- Expected values are derived from the package body
-- third_party/ieee-derived/2008/ieee/fixed_generic_pkg-body.vhdl (IEEE 1076-2019 G.4);
-- each check's comment cites the body lines of the algorithm and the derivation.
-- The body is the formal definition: a native value that differs from it is a bug.
library ieee;
use ieee.std_logic_1164.all;
use ieee.numeric_std.all;
use ieee.fixed_float_types.all;
use ieee.fixed_pkg.all;
entity e2_audit_fixed_arith_3e is
end entity;

architecture test of e2_audit_fixed_arith_3e is

begin
    process
        variable ok : boolean := true;
        procedure check (cond : boolean; msg : string) is
        begin
            assert cond report msg severity error;
            if not cond then ok := false; end if;
        end procedure;
        variable uf : ufixed(3 downto -2);
        variable sf : sfixed(3 downto -2);
        variable tu4 : unsigned(3 downto 0);
        variable tu3 : unsigned(2 downto 0);
        variable tu2 : unsigned(1 downto 0);
        variable tu8 : unsigned(7 downto 0);
        variable ts4 : signed(3 downto 0);
        variable ts3 : signed(2 downto 0);
        variable ts2 : signed(1 downto 0);
        variable ts8 : signed(7 downto 0);
    begin
        uf := "010110"; sf := "101010";
        -- to_unsigned(uf=5.5, 4): body :3061-3073 to_uns(resize(arg, size-1, 0, saturate, round)) -> 0110
        tu4 := to_unsigned(uf, 4);
        check(std_logic_vector(tu4) = "0110", "to_unsigned(5.5,4) got " & to_string(std_logic_vector(tu4)));
        -- to_unsigned(uf=5.5, 3): body :3061-3073 to_uns(resize(arg, size-1, 0, saturate, round)) -> 110
        tu3 := to_unsigned(uf, 3);
        check(std_logic_vector(tu3) = "110", "to_unsigned(5.5,3) got " & to_string(std_logic_vector(tu3)));
        -- to_unsigned(uf=5.5, 2): body :3061-3073 to_uns(resize(arg, size-1, 0, saturate, round)) -> 11
        tu2 := to_unsigned(uf, 2);
        check(std_logic_vector(tu2) = "11", "to_unsigned(5.5,2) got " & to_string(std_logic_vector(tu2)));
        -- to_unsigned(uf=5.5, 8): body :3061-3073 to_uns(resize(arg, size-1, 0, saturate, round)) -> 00000110
        tu8 := to_unsigned(uf, 8);
        check(std_logic_vector(tu8) = "00000110", "to_unsigned(5.5,8) got " & to_string(std_logic_vector(tu8)));
        -- to_signed(sf=-5.5, 4): body :3088-3100 to_s(resize(arg, size-1, 0, saturate, round)) -> 1010
        ts4 := to_signed(sf, 4);
        check(std_logic_vector(ts4) = "1010", "to_signed(-5.5,4) got " & to_string(std_logic_vector(ts4)));
        -- to_signed(sf=-5.5, 3): body :3088-3100 to_s(resize(arg, size-1, 0, saturate, round)) -> 100
        ts3 := to_signed(sf, 3);
        check(std_logic_vector(ts3) = "100", "to_signed(-5.5,3) got " & to_string(std_logic_vector(ts3)));
        -- to_signed(sf=-5.5, 2): body :3088-3100 to_s(resize(arg, size-1, 0, saturate, round)) -> 10
        ts2 := to_signed(sf, 2);
        check(std_logic_vector(ts2) = "10", "to_signed(-5.5,2) got " & to_string(std_logic_vector(ts2)));
        -- to_signed(sf=-5.5, 8): body :3088-3100 to_s(resize(arg, size-1, 0, saturate, round)) -> 11111010
        ts8 := to_signed(sf, 8);
        check(std_logic_vector(ts8) = "11111010", "to_signed(-5.5,8) got " & to_string(std_logic_vector(ts8)));
        if ok then report "PASS"; end if;
        wait;
    end process;
end architecture;


-- ==== e2_audit_fixed_arith_3f ====
-- BD2 E2 D-a2 audit of IEEE.FIXED_GENERIC_PKG (SATURATE (left, right), ufixed and sfixed).
-- Expected values are derived from the package body
-- third_party/ieee-derived/2008/ieee/fixed_generic_pkg-body.vhdl (IEEE 1076-2019 G.4);
-- each check's comment cites the body lines of the algorithm and the derivation.
-- The body is the formal definition: a native value that differs from it is a bug.
library ieee;
use ieee.std_logic_1164.all;
use ieee.numeric_std.all;
use ieee.fixed_float_types.all;
use ieee.fixed_pkg.all;
entity e2_audit_fixed_arith_3f is
end entity;

architecture test of e2_audit_fixed_arith_3f is

begin
    process
        variable ok : boolean := true;
        procedure check (cond : boolean; msg : string) is
        begin
            assert cond report msg severity error;
            if not cond then ok := false; end if;
        end procedure;
        variable su3_2 : ufixed(3 downto -2);
        variable ss3_2 : sfixed(3 downto -2);
        variable su0_0 : ufixed(0 downto 0);
        variable ss0_0 : sfixed(0 downto 0);
        variable su1_3 : ufixed(1 downto -3);
        variable ss1_3 : sfixed(1 downto -3);
    begin
        -- saturate(3, -2) ufixed: body :2910-2920 all ones
        su3_2 := saturate(3, -2);
        check(std_logic_vector(su3_2) = "111111", "saturate(3,-2) ufixed got " & to_string(su3_2));
        -- saturate(3, -2) sfixed: body :2922-2933 all ones with the sign bit '0'
        ss3_2 := saturate(3, -2);
        check(std_logic_vector(ss3_2) = "011111", "saturate(3,-2) sfixed got " & to_string(ss3_2));
        -- saturate(0, 0) ufixed: body :2910-2920 all ones
        su0_0 := saturate(0, 0);
        check(std_logic_vector(su0_0) = "1", "saturate(0,0) ufixed got " & to_string(su0_0));
        -- saturate(0, 0) sfixed: body :2922-2933 all ones with the sign bit '0'
        ss0_0 := saturate(0, 0);
        check(std_logic_vector(ss0_0) = "0", "saturate(0,0) sfixed got " & to_string(ss0_0));
        -- saturate(1, -3) ufixed: body :2910-2920 all ones
        su1_3 := saturate(1, -3);
        check(std_logic_vector(su1_3) = "11111", "saturate(1,-3) ufixed got " & to_string(su1_3));
        -- saturate(1, -3) sfixed: body :2922-2933 all ones with the sign bit '0'
        ss1_3 := saturate(1, -3);
        check(std_logic_vector(ss1_3) = "01111", "saturate(1,-3) sfixed got " & to_string(ss1_3));
        if ok then report "PASS"; end if;
        wait;
    end process;
end architecture;


-- ==== e2_audit_fixed_arith_4a ====
-- BD2 E2 D-a2 audit of IEEE.FIXED_GENERIC_PKG ("/" (divide with the default round_style and three guard bits), ufixed and sfixed).
-- Expected values are derived from the package body
-- third_party/ieee-derived/2008/ieee/fixed_generic_pkg-body.vhdl (IEEE 1076-2019 G.4);
-- each check's comment cites the body lines of the algorithm and the derivation.
-- The body is the formal definition: a native value that differs from it is a bug.
library ieee;
use ieee.std_logic_1164.all;
use ieee.numeric_std.all;
use ieee.fixed_float_types.all;
use ieee.fixed_pkg.all;
entity e2_audit_fixed_arith_4a is
end entity;

architecture test of e2_audit_fixed_arith_4a is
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
        variable uc : ufixed(1 downto 0);
        variable ud : ufixed(3 downto -2);
        variable ue : ufixed(0 downto 0);
        variable uf : ufixed(2 downto 0);
        variable ug : ufixed(1 downto -1);
        variable sa : sfixed(3 downto -2);
        variable sb : sfixed(2 downto -3);
        variable sc : sfixed(1 downto 0);
        variable sd : sfixed(3 downto -2);
        variable se : sfixed(0 downto 0);
        variable sf : sfixed(2 downto 0);
        variable sg : sfixed(1 downto -1);
        variable sh : sfixed(3 downto -2);
        variable r1 : ufixed(6 downto -5);
        variable r2 : ufixed(3 downto -4);
        variable r3 : ufixed(2 downto -5);
        variable r4 : ufixed(3 downto -5);
        variable r5 : ufixed(3 downto -5);
        variable r6 : ufixed(0 downto -3);
        variable r7 : ufixed(1 downto -2);
        variable r8 : ufixed(4 downto -4);
        variable r9 : ufixed(3 downto -5);
        variable r10 : ufixed(1 downto -3);
        variable r11 : ufixed(5 downto -6);
        variable r12 : ufixed(3 downto -4);
        variable r13 : sfixed(7 downto -4);
        variable r14 : sfixed(4 downto -3);
        variable r15 : sfixed(3 downto -4);
        variable r16 : sfixed(4 downto -4);
        variable r17 : sfixed(4 downto -4);
        variable r18 : sfixed(1 downto -2);
        variable r19 : sfixed(2 downto -1);
        variable r20 : sfixed(5 downto -3);
        variable r21 : sfixed(4 downto -3);
        variable r22 : sfixed(4 downto -4);
        variable r23 : sfixed(5 downto -3);
        variable r24 : sfixed(4 downto -4);
        variable r25 : sfixed(6 downto -5);
        variable r26 : sfixed(2 downto -2);
        variable r27 : sfixed(4 downto -1);
        variable ux1 : ufixed(1 downto 0);
        variable ux2 : ufixed(2 downto -1);
        variable ux3 : ufixed(3 downto -2);
        variable ux4 : ufixed(2 downto 0);
        variable ux5 : ufixed(3 downto -2);
        variable ux6 : ufixed(3 downto 0);
        variable ux7 : ufixed(1 downto -1);
        variable sx1 : sfixed(1 downto 0);
        variable sx2 : sfixed(2 downto 0);
        variable sx3 : sfixed(3 downto -2);
        variable sx4 : sfixed(2 downto -1);
        variable sx5 : sfixed(3 downto -2);
        variable r28 : ufixed(2 downto -3);
        variable r29 : ufixed(3 downto -5);
        variable r30 : ufixed(3 downto -5);
        variable r31 : ufixed(4 downto -2);
        variable r32 : sfixed(2 downto -2);
        variable r33 : sfixed(5 downto -4);
        variable r34 : sfixed(4 downto -4);
        variable r35 : ufixed(3 downto -6);
        variable r36 : sfixed(4 downto -5);
        variable r37 : ufixed(5 downto -6);
        variable r38 : sfixed(6 downto -5);
    begin
        ua := "010110";  -- 5.5
        ub := "001010";  -- 1.25
        uc := "11";  -- 3.0
        ud := "111111";  -- 15.75
        ue := "1";  -- 1.0
        uf := "101";  -- 5.0
        ug := "011";  -- 1.5
        sa := "010110";  -- 5.5
        sb := "101010";  -- -2.75
        sc := "11";  -- -1.0
        sd := "100000";  -- -8.0
        se := "1";  -- -1.0
        sf := "011";  -- 3.0
        sg := "101";  -- -1.5
        sh := "111111";  -- -0.25
        -- ua / ub: body :576-590 "/" = divide :592-674 (ufixed) / :634-674 (sfixed): numerator resized to the guard-bit width (truncate), integer quotient truncating toward zero, resize(round_style, wrap) with round_fixed ties-to-even on three guard bits; 5.5 / 1.25 -> 000010001101 = 4.40625, range (6 downto -5)
        r1 := ua / ub;
        check(std_logic_vector(r1) = "000010001101" and hiu(ua / ub) = 6 and lou(ua / ub) = -5, "ua / ub got " & to_string(r1));
        -- ua / uc: body :576-590 "/" = divide :592-674 (ufixed) / :634-674 (sfixed): numerator resized to the guard-bit width (truncate), integer quotient truncating toward zero, resize(round_style, wrap) with round_fixed ties-to-even on three guard bits; 5.5 / 3.0 -> 00011101 = 1.8125, range (3 downto -4)
        r2 := ua / uc;
        check(std_logic_vector(r2) = "00011101" and hiu(ua / uc) = 3 and lou(ua / uc) = -4, "ua / uc got " & to_string(r2));
        -- ub / uc: body :576-590 "/" = divide :592-674 (ufixed) / :634-674 (sfixed): numerator resized to the guard-bit width (truncate), integer quotient truncating toward zero, resize(round_style, wrap) with round_fixed ties-to-even on three guard bits; 1.25 / 3.0 -> 00001101 = 0.40625, range (2 downto -5)
        r3 := ub / uc;
        check(std_logic_vector(r3) = "00001101" and hiu(ub / uc) = 2 and lou(ub / uc) = -5, "ub / uc got " & to_string(r3));
        -- ud / uf: body :576-590 "/" = divide :592-674 (ufixed) / :634-674 (sfixed): numerator resized to the guard-bit width (truncate), integer quotient truncating toward zero, resize(round_style, wrap) with round_fixed ties-to-even on three guard bits; 15.75 / 5.0 -> 001100101 = 3.15625, range (3 downto -5)
        r4 := ud / uf;
        check(std_logic_vector(r4) = "001100101" and hiu(ud / uf) = 3 and lou(ud / uf) = -5, "ud / uf got " & to_string(r4));
        -- ua / uf: body :576-590 "/" = divide :592-674 (ufixed) / :634-674 (sfixed): numerator resized to the guard-bit width (truncate), integer quotient truncating toward zero, resize(round_style, wrap) with round_fixed ties-to-even on three guard bits; 5.5 / 5.0 -> 000100011 = 1.09375, range (3 downto -5)
        r5 := ua / uf;
        check(std_logic_vector(r5) = "000100011" and hiu(ua / uf) = 3 and lou(ua / uf) = -5, "ua / uf got " & to_string(r5));
        -- ue / uf: body :576-590 "/" = divide :592-674 (ufixed) / :634-674 (sfixed): numerator resized to the guard-bit width (truncate), integer quotient truncating toward zero, resize(round_style, wrap) with round_fixed ties-to-even on three guard bits; 1.0 / 5.0 -> 0010 = 0.25, range (0 downto -3)
        r6 := ue / uf;
        check(std_logic_vector(r6) = "0010" and hiu(ue / uf) = 0 and lou(ue / uf) = -3, "ue / uf got " & to_string(r6));
        -- ue / ug: body :576-590 "/" = divide :592-674 (ufixed) / :634-674 (sfixed): numerator resized to the guard-bit width (truncate), integer quotient truncating toward zero, resize(round_style, wrap) with round_fixed ties-to-even on three guard bits; 1.0 / 1.5 -> 0011 = 0.75, range (1 downto -2)
        r7 := ue / ug;
        check(std_logic_vector(r7) = "0011" and hiu(ue / ug) = 1 and lou(ue / ug) = -2, "ue / ug got " & to_string(r7));
        -- ud / ug: body :576-590 "/" = divide :592-674 (ufixed) / :634-674 (sfixed): numerator resized to the guard-bit width (truncate), integer quotient truncating toward zero, resize(round_style, wrap) with round_fixed ties-to-even on three guard bits; 15.75 / 1.5 -> 010101000 = 10.5, range (4 downto -4)
        r8 := ud / ug;
        check(std_logic_vector(r8) = "010101000" and hiu(ud / ug) = 4 and lou(ud / ug) = -4, "ud / ug got " & to_string(r8));
        -- ub / ug: body :576-590 "/" = divide :592-674 (ufixed) / :634-674 (sfixed): numerator resized to the guard-bit width (truncate), integer quotient truncating toward zero, resize(round_style, wrap) with round_fixed ties-to-even on three guard bits; 1.25 / 1.5 -> 000011011 = 0.84375, range (3 downto -5)
        r9 := ub / ug;
        check(std_logic_vector(r9) = "000011011" and hiu(ub / ug) = 3 and lou(ub / ug) = -5, "ub / ug got " & to_string(r9));
        -- uc / uf: body :576-590 "/" = divide :592-674 (ufixed) / :634-674 (sfixed): numerator resized to the guard-bit width (truncate), integer quotient truncating toward zero, resize(round_style, wrap) with round_fixed ties-to-even on three guard bits; 3.0 / 5.0 -> 00101 = 0.625, range (1 downto -3)
        r10 := uc / uf;
        check(std_logic_vector(r10) = "00101" and hiu(uc / uf) = 1 and lou(uc / uf) = -3, "uc / uf got " & to_string(r10));
        -- ua / ua: body :576-590 "/" = divide :592-674 (ufixed) / :634-674 (sfixed): numerator resized to the guard-bit width (truncate), integer quotient truncating toward zero, resize(round_style, wrap) with round_fixed ties-to-even on three guard bits; 5.5 / 5.5 -> 000001000000 = 1.0, range (5 downto -6)
        r11 := ua / ua;
        check(std_logic_vector(r11) = "000001000000" and hiu(ua / ua) = 5 and lou(ua / ua) = -6, "ua / ua got " & to_string(r11));
        -- ud / uc: body :576-590 "/" = divide :592-674 (ufixed) / :634-674 (sfixed): numerator resized to the guard-bit width (truncate), integer quotient truncating toward zero, resize(round_style, wrap) with round_fixed ties-to-even on three guard bits; 15.75 / 3.0 -> 01010100 = 5.25, range (3 downto -4)
        r12 := ud / uc;
        check(std_logic_vector(r12) = "01010100" and hiu(ud / uc) = 3 and lou(ud / uc) = -4, "ud / uc got " & to_string(r12));
        -- sa / sb: body :576-590 "/" = divide :592-674 (ufixed) / :634-674 (sfixed): numerator resized to the guard-bit width (truncate), integer quotient truncating toward zero, resize(round_style, wrap) with round_fixed ties-to-even on three guard bits; 5.5 / -2.75 -> 111111100000 = -2.0, range (7 downto -4)
        r13 := sa / sb;
        check(std_logic_vector(r13) = "111111100000" and his(sa / sb) = 7 and los(sa / sb) = -4, "sa / sb got " & to_string(r13));
        -- sa / sc: body :576-590 "/" = divide :592-674 (ufixed) / :634-674 (sfixed): numerator resized to the guard-bit width (truncate), integer quotient truncating toward zero, resize(round_style, wrap) with round_fixed ties-to-even on three guard bits; 5.5 / -1.0 -> 11010100 = -5.5, range (4 downto -3)
        r14 := sa / sc;
        check(std_logic_vector(r14) = "11010100" and his(sa / sc) = 4 and los(sa / sc) = -3, "sa / sc got " & to_string(r14));
        -- sb / sc: body :576-590 "/" = divide :592-674 (ufixed) / :634-674 (sfixed): numerator resized to the guard-bit width (truncate), integer quotient truncating toward zero, resize(round_style, wrap) with round_fixed ties-to-even on three guard bits; -2.75 / -1.0 -> 00101100 = 2.75, range (3 downto -4)
        r15 := sb / sc;
        check(std_logic_vector(r15) = "00101100" and his(sb / sc) = 3 and los(sb / sc) = -4, "sb / sc got " & to_string(r15));
        -- sd / sf: body :576-590 "/" = divide :592-674 (ufixed) / :634-674 (sfixed): numerator resized to the guard-bit width (truncate), integer quotient truncating toward zero, resize(round_style, wrap) with round_fixed ties-to-even on three guard bits; -8.0 / 3.0 -> 111010101 = -2.6875, range (4 downto -4)
        r16 := sd / sf;
        check(std_logic_vector(r16) = "111010101" and his(sd / sf) = 4 and los(sd / sf) = -4, "sd / sf got " & to_string(r16));
        -- sa / sf: body :576-590 "/" = divide :592-674 (ufixed) / :634-674 (sfixed): numerator resized to the guard-bit width (truncate), integer quotient truncating toward zero, resize(round_style, wrap) with round_fixed ties-to-even on three guard bits; 5.5 / 3.0 -> 000011101 = 1.8125, range (4 downto -4)
        r17 := sa / sf;
        check(std_logic_vector(r17) = "000011101" and his(sa / sf) = 4 and los(sa / sf) = -4, "sa / sf got " & to_string(r17));
        -- se / sf: body :576-590 "/" = divide :592-674 (ufixed) / :634-674 (sfixed): numerator resized to the guard-bit width (truncate), integer quotient truncating toward zero, resize(round_style, wrap) with round_fixed ties-to-even on three guard bits; -1.0 / 3.0 -> 1111 = -0.25, range (1 downto -2)
        r18 := se / sf;
        check(std_logic_vector(r18) = "1111" and his(se / sf) = 1 and los(se / sf) = -2, "se / sf got " & to_string(r18));
        -- se / sg: body :576-590 "/" = divide :592-674 (ufixed) / :634-674 (sfixed): numerator resized to the guard-bit width (truncate), integer quotient truncating toward zero, resize(round_style, wrap) with round_fixed ties-to-even on three guard bits; -1.0 / -1.5 -> 0001 = 0.5, range (2 downto -1)
        r19 := se / sg;
        check(std_logic_vector(r19) = "0001" and his(se / sg) = 2 and los(se / sg) = -1, "se / sg got " & to_string(r19));
        -- sh / sg: body :576-590 "/" = divide :592-674 (ufixed) / :634-674 (sfixed): numerator resized to the guard-bit width (truncate), integer quotient truncating toward zero, resize(round_style, wrap) with round_fixed ties-to-even on three guard bits; -0.25 / -1.5 -> 000000001 = 0.125, range (5 downto -3)
        r20 := sh / sg;
        check(std_logic_vector(r20) = "000000001" and his(sh / sg) = 5 and los(sh / sg) = -3, "sh / sg got " & to_string(r20));
        -- sd / sc: body :576-590 "/" = divide :592-674 (ufixed) / :634-674 (sfixed): numerator resized to the guard-bit width (truncate), integer quotient truncating toward zero, resize(round_style, wrap) with round_fixed ties-to-even on three guard bits; -8.0 / -1.0 -> 01000000 = 8.0, range (4 downto -3)
        r21 := sd / sc;
        check(std_logic_vector(r21) = "01000000" and his(sd / sc) = 4 and los(sd / sc) = -3, "sd / sc got " & to_string(r21));
        -- sb / sg: body :576-590 "/" = divide :592-674 (ufixed) / :634-674 (sfixed): numerator resized to the guard-bit width (truncate), integer quotient truncating toward zero, resize(round_style, wrap) with round_fixed ties-to-even on three guard bits; -2.75 / -1.5 -> 000011101 = 1.8125, range (4 downto -4)
        r22 := sb / sg;
        check(std_logic_vector(r22) = "000011101" and his(sb / sg) = 4 and los(sb / sg) = -4, "sb / sg got " & to_string(r22));
        -- sa / sg: body :576-590 "/" = divide :592-674 (ufixed) / :634-674 (sfixed): numerator resized to the guard-bit width (truncate), integer quotient truncating toward zero, resize(round_style, wrap) with round_fixed ties-to-even on three guard bits; 5.5 / -1.5 -> 111100011 = -3.625, range (5 downto -3)
        r23 := sa / sg;
        check(std_logic_vector(r23) = "111100011" and his(sa / sg) = 5 and los(sa / sg) = -3, "sa / sg got " & to_string(r23));
        -- sh / sf: body :576-590 "/" = divide :592-674 (ufixed) / :634-674 (sfixed): numerator resized to the guard-bit width (truncate), integer quotient truncating toward zero, resize(round_style, wrap) with round_fixed ties-to-even on three guard bits; -0.25 / 3.0 -> 111111111 = -0.0625, range (4 downto -4)
        r24 := sh / sf;
        check(std_logic_vector(r24) = "111111111" and his(sh / sf) = 4 and los(sh / sf) = -4, "sh / sf got " & to_string(r24));
        -- sd / sh: body :576-590 "/" = divide :592-674 (ufixed) / :634-674 (sfixed): numerator resized to the guard-bit width (truncate), integer quotient truncating toward zero, resize(round_style, wrap) with round_fixed ties-to-even on three guard bits; -8.0 / -0.25 -> 010000000000 = 32.0, range (6 downto -5)
        r25 := sd / sh;
        check(std_logic_vector(r25) = "010000000000" and his(sd / sh) = 6 and los(sd / sh) = -5, "sd / sh got " & to_string(r25));
        -- sc / sf: body :576-590 "/" = divide :592-674 (ufixed) / :634-674 (sfixed): numerator resized to the guard-bit width (truncate), integer quotient truncating toward zero, resize(round_style, wrap) with round_fixed ties-to-even on three guard bits; -1.0 / 3.0 -> 11111 = -0.25, range (2 downto -2)
        r26 := sc / sf;
        check(std_logic_vector(r26) = "11111" and his(sc / sf) = 2 and los(sc / sf) = -2, "sc / sf got " & to_string(r26));
        -- sf / sg: body :576-590 "/" = divide :592-674 (ufixed) / :634-674 (sfixed): numerator resized to the guard-bit width (truncate), integer quotient truncating toward zero, resize(round_style, wrap) with round_fixed ties-to-even on three guard bits; 3.0 / -1.5 -> 111100 = -2.0, range (4 downto -1)
        r27 := sf / sg;
        check(std_logic_vector(r27) = "111100" and his(sf / sg) = 4 and los(sf / sg) = -1, "sf / sg got " & to_string(r27));
        ux1 := "10";  -- 2.0
        ux2 := "0111";  -- 3.5
        ux3 := "111100";  -- 15.0
        ux4 := "111";  -- 7.0
        ux5 := "000100";  -- 1.0
        ux6 := "0100";  -- 4.0
        ux7 := "111";  -- 3.5
        sx1 := "10";  -- -2.0
        sx2 := "011";  -- 3.0
        sx3 := "010111";  -- 5.75
        sx4 := "1011";  -- -2.5
        sx5 := "111110";  -- -0.5
        -- ux1 / ux2: body :576-590 "/" = divide :592-674 (ufixed) / :634-674 (sfixed): numerator resized to the guard-bit width (truncate), integer quotient truncating toward zero, resize(round_style, wrap) with round_fixed ties-to-even on three guard bits; 2.0 / 3.5 -> 000100 = 0.5, range (2 downto -3)
        r28 := ux1 / ux2;
        check(std_logic_vector(r28) = "000100" and hiu(ux1 / ux2) = 2 and lou(ux1 / ux2) = -3, "ux1 / ux2 got " & to_string(r28));
        -- ux3 / ux4: body :576-590 "/" = divide :592-674 (ufixed) / :634-674 (sfixed): numerator resized to the guard-bit width (truncate), integer quotient truncating toward zero, resize(round_style, wrap) with round_fixed ties-to-even on three guard bits; 15.0 / 7.0 -> 001000100 = 2.125, range (3 downto -5)
        r29 := ux3 / ux4;
        check(std_logic_vector(r29) = "001000100" and hiu(ux3 / ux4) = 3 and lou(ux3 / ux4) = -5, "ux3 / ux4 got " & to_string(r29));
        -- ux5 / ux4: body :576-590 "/" = divide :592-674 (ufixed) / :634-674 (sfixed): numerator resized to the guard-bit width (truncate), integer quotient truncating toward zero, resize(round_style, wrap) with round_fixed ties-to-even on three guard bits; 1.0 / 7.0 -> 000000100 = 0.125, range (3 downto -5)
        r30 := ux5 / ux4;
        check(std_logic_vector(r30) = "000000100" and hiu(ux5 / ux4) = 3 and lou(ux5 / ux4) = -5, "ux5 / ux4 got " & to_string(r30));
        -- ux6 / ux7: body :576-590 "/" = divide :592-674 (ufixed) / :634-674 (sfixed): numerator resized to the guard-bit width (truncate), integer quotient truncating toward zero, resize(round_style, wrap) with round_fixed ties-to-even on three guard bits; 4.0 / 3.5 -> 0000100 = 1.0, range (4 downto -2)
        r31 := ux6 / ux7;
        check(std_logic_vector(r31) = "0000100" and hiu(ux6 / ux7) = 4 and lou(ux6 / ux7) = -2, "ux6 / ux7 got " & to_string(r31));
        -- sx1 / sx2: body :576-590 "/" = divide :592-674 (ufixed) / :634-674 (sfixed): numerator resized to the guard-bit width (truncate), integer quotient truncating toward zero, resize(round_style, wrap) with round_fixed ties-to-even on three guard bits; -2.0 / 3.0 -> 11101 = -0.75, range (2 downto -2)
        r32 := sx1 / sx2;
        check(std_logic_vector(r32) = "11101" and his(sx1 / sx2) = 2 and los(sx1 / sx2) = -2, "sx1 / sx2 got " & to_string(r32));
        -- sx3 / sx4: body :576-590 "/" = divide :592-674 (ufixed) / :634-674 (sfixed): numerator resized to the guard-bit width (truncate), integer quotient truncating toward zero, resize(round_style, wrap) with round_fixed ties-to-even on three guard bits; 5.75 / -2.5 -> 1111011011 = -2.3125, range (5 downto -4)
        r33 := sx3 / sx4;
        check(std_logic_vector(r33) = "1111011011" and his(sx3 / sx4) = 5 and los(sx3 / sx4) = -4, "sx3 / sx4 got " & to_string(r33));
        -- sx5 / sx2: body :576-590 "/" = divide :592-674 (ufixed) / :634-674 (sfixed): numerator resized to the guard-bit width (truncate), integer quotient truncating toward zero, resize(round_style, wrap) with round_fixed ties-to-even on three guard bits; -0.5 / 3.0 -> 111111101 = -0.1875, range (4 downto -4)
        r34 := sx5 / sx2;
        check(std_logic_vector(r34) = "111111101" and his(sx5 / sx2) = 4 and los(sx5 / sx2) = -4, "sx5 / sx2 got " & to_string(r34));
        -- --- mixed INTEGER/REAL operands (body :3809-3838, :4005-4035): the operand converts with to_*(arg, l'high, l'low) / to_*(arg, l'high, 0)
        -- ua / 2: body :576-590 "/" = divide :592-674 (ufixed) / :634-674 (sfixed): numerator resized to the guard-bit width (truncate), integer quotient truncating toward zero, resize(round_style, wrap) with round_fixed ties-to-even on three guard bits; l / to_ufixed(2, l'high, 0) -> 0010110000 = 2.75, range (3 downto -6)
        r35 := ua / 2;
        check(std_logic_vector(r35) = "0010110000" and hiu(ua / 2) = 3 and lou(ua / 2) = -6, "ua / 2 got " & to_string(r35));
        -- sa / (-2): body :576-590 "/" = divide :592-674 (ufixed) / :634-674 (sfixed): numerator resized to the guard-bit width (truncate), integer quotient truncating toward zero, resize(round_style, wrap) with round_fixed ties-to-even on three guard bits; l / to_sfixed(-2, l'high, 0) -> 1110101000 = -2.75, range (4 downto -5)
        r36 := sa / (-2);
        check(std_logic_vector(r36) = "1110101000" and his(sa / (-2)) = 4 and los(sa / (-2)) = -5, "sa / (-2) got " & to_string(r36));
        -- ua / 1.5: body :576-590 "/" = divide :592-674 (ufixed) / :634-674 (sfixed): numerator resized to the guard-bit width (truncate), integer quotient truncating toward zero, resize(round_style, wrap) with round_fixed ties-to-even on three guard bits; l / to_ufixed(1.5, l'high, l'low) -> 000011101011 = 3.671875, range (5 downto -6)
        r37 := ua / 1.5;
        check(std_logic_vector(r37) = "000011101011" and hiu(ua / 1.5) = 5 and lou(ua / 1.5) = -6, "ua / 1.5 got " & to_string(r37));
        -- sa / (-1.25): body :576-590 "/" = divide :592-674 (ufixed) / :634-674 (sfixed): numerator resized to the guard-bit width (truncate), integer quotient truncating toward zero, resize(round_style, wrap) with round_fixed ties-to-even on three guard bits; l / to_sfixed(-1.25, l'high, l'low) -> 111101110011 = -4.40625, range (6 downto -5)
        r38 := sa / (-1.25);
        check(std_logic_vector(r38) = "111101110011" and his(sa / (-1.25)) = 6 and los(sa / (-1.25)) = -5, "sa / (-1.25) got " & to_string(r38));
        if ok then report "PASS"; end if;
        wait;
    end process;
end architecture;


-- ==== e2_audit_fixed_arith_4b ====
-- BD2 E2 D-a2 audit of IEEE.FIXED_GENERIC_PKG (rem and mod operators, ufixed and sfixed (all sign combinations)).
-- Expected values are derived from the package body
-- third_party/ieee-derived/2008/ieee/fixed_generic_pkg-body.vhdl (IEEE 1076-2019 G.4);
-- each check's comment cites the body lines of the algorithm and the derivation.
-- The body is the formal definition: a native value that differs from it is a bug.
library ieee;
use ieee.std_logic_1164.all;
use ieee.numeric_std.all;
use ieee.fixed_float_types.all;
use ieee.fixed_pkg.all;
entity e2_audit_fixed_arith_4b is
end entity;

architecture test of e2_audit_fixed_arith_4b is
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
        variable uc : ufixed(3 downto 0);
        variable ud : ufixed(3 downto -2);
        variable ue : ufixed(1 downto -1);
        variable uf : ufixed(3 downto -1);
        variable sa : sfixed(3 downto -2);
        variable sa2 : sfixed(3 downto -2);
        variable sb : sfixed(2 downto -3);
        variable sb2 : sfixed(2 downto -3);
        variable sc : sfixed(3 downto 0);
        variable sc2 : sfixed(3 downto 0);
        variable sd : sfixed(3 downto -2);
        variable se : sfixed(1 downto -1);
        variable se2 : sfixed(1 downto -1);
        variable r39 : ufixed(2 downto -3);
        variable r40 : ufixed(2 downto -3);
        variable r41 : ufixed(3 downto -2);
        variable r42 : ufixed(3 downto -2);
        variable r43 : ufixed(2 downto -3);
        variable r44 : ufixed(2 downto -3);
        variable r45 : ufixed(2 downto -3);
        variable r46 : ufixed(2 downto -3);
        variable r47 : ufixed(1 downto -2);
        variable r48 : ufixed(1 downto -2);
        variable r49 : ufixed(1 downto -1);
        variable r50 : ufixed(1 downto -1);
        variable r51 : ufixed(1 downto -1);
        variable r52 : ufixed(1 downto -1);
        variable r53 : sfixed(2 downto -3);
        variable r54 : sfixed(2 downto -3);
        variable r55 : sfixed(2 downto -3);
        variable r56 : sfixed(2 downto -3);
        variable r57 : sfixed(2 downto -3);
        variable r58 : sfixed(2 downto -3);
        variable r59 : sfixed(2 downto -3);
        variable r60 : sfixed(2 downto -3);
        variable r61 : sfixed(3 downto -2);
        variable r62 : sfixed(3 downto -2);
        variable r63 : sfixed(3 downto -2);
        variable r64 : sfixed(3 downto -2);
        variable r65 : sfixed(3 downto -2);
        variable r66 : sfixed(3 downto -2);
        variable r67 : sfixed(3 downto -2);
        variable r68 : sfixed(3 downto -2);
        variable r69 : sfixed(2 downto -3);
        variable r70 : sfixed(2 downto -3);
        variable r71 : sfixed(2 downto -3);
        variable r72 : sfixed(2 downto -3);
        variable r73 : sfixed(1 downto -2);
        variable r74 : sfixed(1 downto -2);
        variable r75 : sfixed(1 downto -2);
        variable r76 : sfixed(1 downto -2);
        variable r77 : sfixed(1 downto -1);
        variable r78 : sfixed(1 downto -1);
        variable r79 : sfixed(1 downto -1);
        variable r80 : sfixed(1 downto -1);
    begin
        ua := "010110";  -- 5.5
        ub := "001010";  -- 1.25
        uc := "0101";  -- 5.0
        ud := "111111";  -- 15.75
        ue := "011";  -- 1.5
        uf := "01100";  -- 6.0
        sa := "010110";  -- 5.5
        sa2 := "101010";  -- -5.5
        sb := "001010";  -- 1.25
        sb2 := "110110";  -- -1.25
        sc := "0101";  -- 5.0
        sc2 := "1011";  -- -5.0
        sd := "100000";  -- -8.0
        se := "011";  -- 1.5
        se2 := "101";  -- -1.5
        -- ua rem ub: body :713-731 rem = remainder :732-788: ufixed integer remainder of the guard-bit-widened operands; low bits of l below r'low copied; result (min(a,c) downto min(b,d)); 5.5 rem 1.25 -> 000100 = 0.5, range (2 downto -3)
        r39 := ua rem ub;
        check(std_logic_vector(r39) = "000100", "ua rem ub got " & to_string(r39));
        -- ua mod ub: body :822-840 mod = modulo :841-852 = remainder; result (min(a,c) downto min(b,d)) -> 000100 = 0.5, range (2 downto -3)
        r40 := ua mod ub;
        check(std_logic_vector(r40) = "000100", "ua mod ub got " & to_string(r40));
        -- ua rem uc: body :713-731 rem = remainder :732-788: ufixed integer remainder of the guard-bit-widened operands; low bits of l below r'low copied; result (min(a,c) downto min(b,d)); 5.5 rem 5.0 -> 000010 = 0.5, range (3 downto -2)
        r41 := ua rem uc;
        check(std_logic_vector(r41) = "000010", "ua rem uc got " & to_string(r41));
        -- ua mod uc: body :822-840 mod = modulo :841-852 = remainder; result (min(a,c) downto min(b,d)) -> 000010 = 0.5, range (3 downto -2)
        r42 := ua mod uc;
        check(std_logic_vector(r42) = "000010", "ua mod uc got " & to_string(r42));
        -- ud rem ub: body :713-731 rem = remainder :732-788: ufixed integer remainder of the guard-bit-widened operands; low bits of l below r'low copied; result (min(a,c) downto min(b,d)); 15.75 rem 1.25 -> 000110 = 0.75, range (2 downto -3)
        r43 := ud rem ub;
        check(std_logic_vector(r43) = "000110", "ud rem ub got " & to_string(r43));
        -- ud mod ub: body :822-840 mod = modulo :841-852 = remainder; result (min(a,c) downto min(b,d)) -> 000110 = 0.75, range (2 downto -3)
        r44 := ud mod ub;
        check(std_logic_vector(r44) = "000110", "ud mod ub got " & to_string(r44));
        -- ub rem ua: body :713-731 rem = remainder :732-788: ufixed integer remainder of the guard-bit-widened operands; low bits of l below r'low copied; result (min(a,c) downto min(b,d)); 1.25 rem 5.5 -> 001010 = 1.25, range (2 downto -3)
        r45 := ub rem ua;
        check(std_logic_vector(r45) = "001010", "ub rem ua got " & to_string(r45));
        -- ub mod ua: body :822-840 mod = modulo :841-852 = remainder; result (min(a,c) downto min(b,d)) -> 001010 = 1.25, range (2 downto -3)
        r46 := ub mod ua;
        check(std_logic_vector(r46) = "001010", "ub mod ua got " & to_string(r46));
        -- ud rem ue: body :713-731 rem = remainder :732-788: ufixed integer remainder of the guard-bit-widened operands; low bits of l below r'low copied; result (min(a,c) downto min(b,d)); 15.75 rem 1.5 -> 0011 = 0.75, range (1 downto -2)
        r47 := ud rem ue;
        check(std_logic_vector(r47) = "0011", "ud rem ue got " & to_string(r47));
        -- ud mod ue: body :822-840 mod = modulo :841-852 = remainder; result (min(a,c) downto min(b,d)) -> 0011 = 0.75, range (1 downto -2)
        r48 := ud mod ue;
        check(std_logic_vector(r48) = "0011", "ud mod ue got " & to_string(r48));
        -- uf rem ue: body :713-731 rem = remainder :732-788: ufixed integer remainder of the guard-bit-widened operands; low bits of l below r'low copied; result (min(a,c) downto min(b,d)); 6.0 rem 1.5 -> 000 = 0.0, range (1 downto -1)
        r49 := uf rem ue;
        check(std_logic_vector(r49) = "000", "uf rem ue got " & to_string(r49));
        -- uf mod ue: body :822-840 mod = modulo :841-852 = remainder; result (min(a,c) downto min(b,d)) -> 000 = 0.0, range (1 downto -1)
        r50 := uf mod ue;
        check(std_logic_vector(r50) = "000", "uf mod ue got " & to_string(r50));
        -- uc rem ue: body :713-731 rem = remainder :732-788: ufixed integer remainder of the guard-bit-widened operands; low bits of l below r'low copied; result (min(a,c) downto min(b,d)); 5.0 rem 1.5 -> 001 = 0.5, range (1 downto -1)
        r51 := uc rem ue;
        check(std_logic_vector(r51) = "001", "uc rem ue got " & to_string(r51));
        -- uc mod ue: body :822-840 mod = modulo :841-852 = remainder; result (min(a,c) downto min(b,d)) -> 001 = 0.5, range (1 downto -1)
        r52 := uc mod ue;
        check(std_logic_vector(r52) = "001", "uc mod ue got " & to_string(r52));
        -- sa rem sb: body :789-820 remainder(sfixed): |l| rem |r| via ufixed, negated when l(high)='1'; sign follows the dividend; 11/2 rem 5/4 -> 000100 = 0.5, range (2 downto -3)
        r53 := sa rem sb;
        check(std_logic_vector(r53) = "000100", "sa rem sb got " & to_string(r53));
        -- sa mod sb: body :855-912 modulo(sfixed): dresult=|l| rem |r|; l<0,r>=0,dres/=0: r-dres; l<0,r<0: -dres; l>=0,r<0,dres/=0: dres+r; result (r'high downto min(b,d)); 11/2 mod 5/4 -> 000100 = 0.5, range (2 downto -3)
        r54 := sa mod sb;
        check(std_logic_vector(r54) = "000100", "sa mod sb got " & to_string(r54));
        -- sa2 rem sb: body :789-820 remainder(sfixed): |l| rem |r| via ufixed, negated when l(high)='1'; sign follows the dividend; -11/2 rem 5/4 -> 111100 = -0.5, range (2 downto -3)
        r55 := sa2 rem sb;
        check(std_logic_vector(r55) = "111100", "sa2 rem sb got " & to_string(r55));
        -- sa2 mod sb: body :855-912 modulo(sfixed): dresult=|l| rem |r|; l<0,r>=0,dres/=0: r-dres; l<0,r<0: -dres; l>=0,r<0,dres/=0: dres+r; result (r'high downto min(b,d)); -11/2 mod 5/4 -> 000110 = 0.75, range (2 downto -3)
        r56 := sa2 mod sb;
        check(std_logic_vector(r56) = "000110", "sa2 mod sb got " & to_string(r56));
        -- sa rem sb2: body :789-820 remainder(sfixed): |l| rem |r| via ufixed, negated when l(high)='1'; sign follows the dividend; 11/2 rem -5/4 -> 000100 = 0.5, range (2 downto -3)
        r57 := sa rem sb2;
        check(std_logic_vector(r57) = "000100", "sa rem sb2 got " & to_string(r57));
        -- sa mod sb2: body :855-912 modulo(sfixed): dresult=|l| rem |r|; l<0,r>=0,dres/=0: r-dres; l<0,r<0: -dres; l>=0,r<0,dres/=0: dres+r; result (r'high downto min(b,d)); 11/2 mod -5/4 -> 111010 = -0.75, range (2 downto -3)
        r58 := sa mod sb2;
        check(std_logic_vector(r58) = "111010", "sa mod sb2 got " & to_string(r58));
        -- sa2 rem sb2: body :789-820 remainder(sfixed): |l| rem |r| via ufixed, negated when l(high)='1'; sign follows the dividend; -11/2 rem -5/4 -> 111100 = -0.5, range (2 downto -3)
        r59 := sa2 rem sb2;
        check(std_logic_vector(r59) = "111100", "sa2 rem sb2 got " & to_string(r59));
        -- sa2 mod sb2: body :855-912 modulo(sfixed): dresult=|l| rem |r|; l<0,r>=0,dres/=0: r-dres; l<0,r<0: -dres; l>=0,r<0,dres/=0: dres+r; result (r'high downto min(b,d)); -11/2 mod -5/4 -> 111100 = -0.5, range (2 downto -3)
        r60 := sa2 mod sb2;
        check(std_logic_vector(r60) = "111100", "sa2 mod sb2 got " & to_string(r60));
        -- sa rem sc: body :789-820 remainder(sfixed): |l| rem |r| via ufixed, negated when l(high)='1'; sign follows the dividend; 11/2 rem 5 -> 000010 = 0.5, range (3 downto -2)
        r61 := sa rem sc;
        check(std_logic_vector(r61) = "000010", "sa rem sc got " & to_string(r61));
        -- sa mod sc: body :855-912 modulo(sfixed): dresult=|l| rem |r|; l<0,r>=0,dres/=0: r-dres; l<0,r<0: -dres; l>=0,r<0,dres/=0: dres+r; result (r'high downto min(b,d)); 11/2 mod 5 -> 000010 = 0.5, range (3 downto -2)
        r62 := sa mod sc;
        check(std_logic_vector(r62) = "000010", "sa mod sc got " & to_string(r62));
        -- sa2 rem sc: body :789-820 remainder(sfixed): |l| rem |r| via ufixed, negated when l(high)='1'; sign follows the dividend; -11/2 rem 5 -> 111110 = -0.5, range (3 downto -2)
        r63 := sa2 rem sc;
        check(std_logic_vector(r63) = "111110", "sa2 rem sc got " & to_string(r63));
        -- sa2 mod sc: body :855-912 modulo(sfixed): dresult=|l| rem |r|; l<0,r>=0,dres/=0: r-dres; l<0,r<0: -dres; l>=0,r<0,dres/=0: dres+r; result (r'high downto min(b,d)); -11/2 mod 5 -> 010010 = 4.5, range (3 downto -2)
        r64 := sa2 mod sc;
        check(std_logic_vector(r64) = "010010", "sa2 mod sc got " & to_string(r64));
        -- sa rem sc2: body :789-820 remainder(sfixed): |l| rem |r| via ufixed, negated when l(high)='1'; sign follows the dividend; 11/2 rem -5 -> 000010 = 0.5, range (3 downto -2)
        r65 := sa rem sc2;
        check(std_logic_vector(r65) = "000010", "sa rem sc2 got " & to_string(r65));
        -- sa mod sc2: body :855-912 modulo(sfixed): dresult=|l| rem |r|; l<0,r>=0,dres/=0: r-dres; l<0,r<0: -dres; l>=0,r<0,dres/=0: dres+r; result (r'high downto min(b,d)); 11/2 mod -5 -> 101110 = -4.5, range (3 downto -2)
        r66 := sa mod sc2;
        check(std_logic_vector(r66) = "101110", "sa mod sc2 got " & to_string(r66));
        -- sa2 rem sc2: body :789-820 remainder(sfixed): |l| rem |r| via ufixed, negated when l(high)='1'; sign follows the dividend; -11/2 rem -5 -> 111110 = -0.5, range (3 downto -2)
        r67 := sa2 rem sc2;
        check(std_logic_vector(r67) = "111110", "sa2 rem sc2 got " & to_string(r67));
        -- sa2 mod sc2: body :855-912 modulo(sfixed): dresult=|l| rem |r|; l<0,r>=0,dres/=0: r-dres; l<0,r<0: -dres; l>=0,r<0,dres/=0: dres+r; result (r'high downto min(b,d)); -11/2 mod -5 -> 111110 = -0.5, range (3 downto -2)
        r68 := sa2 mod sc2;
        check(std_logic_vector(r68) = "111110", "sa2 mod sc2 got " & to_string(r68));
        -- sd rem sb: body :789-820 remainder(sfixed): |l| rem |r| via ufixed, negated when l(high)='1'; sign follows the dividend; -8 rem 5/4 -> 111100 = -0.5, range (2 downto -3)
        r69 := sd rem sb;
        check(std_logic_vector(r69) = "111100", "sd rem sb got " & to_string(r69));
        -- sd mod sb: body :855-912 modulo(sfixed): dresult=|l| rem |r|; l<0,r>=0,dres/=0: r-dres; l<0,r<0: -dres; l>=0,r<0,dres/=0: dres+r; result (r'high downto min(b,d)); -8 mod 5/4 -> 000110 = 0.75, range (2 downto -3)
        r70 := sd mod sb;
        check(std_logic_vector(r70) = "000110", "sd mod sb got " & to_string(r70));
        -- sd rem sb2: body :789-820 remainder(sfixed): |l| rem |r| via ufixed, negated when l(high)='1'; sign follows the dividend; -8 rem -5/4 -> 111100 = -0.5, range (2 downto -3)
        r71 := sd rem sb2;
        check(std_logic_vector(r71) = "111100", "sd rem sb2 got " & to_string(r71));
        -- sd mod sb2: body :855-912 modulo(sfixed): dresult=|l| rem |r|; l<0,r>=0,dres/=0: r-dres; l<0,r<0: -dres; l>=0,r<0,dres/=0: dres+r; result (r'high downto min(b,d)); -8 mod -5/4 -> 111100 = -0.5, range (2 downto -3)
        r72 := sd mod sb2;
        check(std_logic_vector(r72) = "111100", "sd mod sb2 got " & to_string(r72));
        -- sa2 rem se: body :789-820 remainder(sfixed): |l| rem |r| via ufixed, negated when l(high)='1'; sign follows the dividend; -11/2 rem 3/2 -> 1100 = -1.0, range (1 downto -2)
        r73 := sa2 rem se;
        check(std_logic_vector(r73) = "1100", "sa2 rem se got " & to_string(r73));
        -- sa2 mod se: body :855-912 modulo(sfixed): dresult=|l| rem |r|; l<0,r>=0,dres/=0: r-dres; l<0,r<0: -dres; l>=0,r<0,dres/=0: dres+r; result (r'high downto min(b,d)); -11/2 mod 3/2 -> 0010 = 0.5, range (1 downto -2)
        r74 := sa2 mod se;
        check(std_logic_vector(r74) = "0010", "sa2 mod se got " & to_string(r74));
        -- sa rem se2: body :789-820 remainder(sfixed): |l| rem |r| via ufixed, negated when l(high)='1'; sign follows the dividend; 11/2 rem -3/2 -> 0100 = 1.0, range (1 downto -2)
        r75 := sa rem se2;
        check(std_logic_vector(r75) = "0100", "sa rem se2 got " & to_string(r75));
        -- sa mod se2: body :855-912 modulo(sfixed): dresult=|l| rem |r|; l<0,r>=0,dres/=0: r-dres; l<0,r<0: -dres; l>=0,r<0,dres/=0: dres+r; result (r'high downto min(b,d)); 11/2 mod -3/2 -> 1110 = -0.5, range (1 downto -2)
        r76 := sa mod se2;
        check(std_logic_vector(r76) = "1110", "sa mod se2 got " & to_string(r76));
        -- sc2 rem se2: body :789-820 remainder(sfixed): |l| rem |r| via ufixed, negated when l(high)='1'; sign follows the dividend; -5 rem -3/2 -> 111 = -0.5, range (1 downto -1)
        r77 := sc2 rem se2;
        check(std_logic_vector(r77) = "111", "sc2 rem se2 got " & to_string(r77));
        -- sc2 mod se2: body :855-912 modulo(sfixed): dresult=|l| rem |r|; l<0,r>=0,dres/=0: r-dres; l<0,r<0: -dres; l>=0,r<0,dres/=0: dres+r; result (r'high downto min(b,d)); -5 mod -3/2 -> 111 = -0.5, range (1 downto -1)
        r78 := sc2 mod se2;
        check(std_logic_vector(r78) = "111", "sc2 mod se2 got " & to_string(r78));
        -- sc2 rem se: body :789-820 remainder(sfixed): |l| rem |r| via ufixed, negated when l(high)='1'; sign follows the dividend; -5 rem 3/2 -> 111 = -0.5, range (1 downto -1)
        r79 := sc2 rem se;
        check(std_logic_vector(r79) = "111", "sc2 rem se got " & to_string(r79));
        -- sc2 mod se: body :855-912 modulo(sfixed): dresult=|l| rem |r|; l<0,r>=0,dres/=0: r-dres; l<0,r<0: -dres; l>=0,r<0,dres/=0: dres+r; result (r'high downto min(b,d)); -5 mod 3/2 -> 010 = 1.0, range (1 downto -1)
        r80 := sc2 mod se;
        check(std_logic_vector(r80) = "010", "sc2 mod se got " & to_string(r80));
        if ok then report "PASS"; end if;
        wait;
    end process;
end architecture;


-- ==== e2_audit_fixed_arith_4c ====
-- BD2 E2 D-a2 audit of IEEE.FIXED_GENERIC_PKG (divide() and reciprocal() function forms (default round_style, three guard bits)).
-- Expected values are derived from the package body
-- third_party/ieee-derived/2008/ieee/fixed_generic_pkg-body.vhdl (IEEE 1076-2019 G.4);
-- each check's comment cites the body lines of the algorithm and the derivation.
-- The body is the formal definition: a native value that differs from it is a bug.
library ieee;
use ieee.std_logic_1164.all;
use ieee.numeric_std.all;
use ieee.fixed_float_types.all;
use ieee.fixed_pkg.all;
entity e2_audit_fixed_arith_4c is
end entity;

architecture test of e2_audit_fixed_arith_4c is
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
        variable uc : ufixed(1 downto 0);
        variable uf : ufixed(2 downto 0);
        variable sa : sfixed(3 downto -2);
        variable sb : sfixed(2 downto -3);
        variable sc : sfixed(1 downto 0);
        variable sd : sfixed(1 downto -1);
        variable ue : ufixed(2 downto 0);
        variable r81 : ufixed(6 downto -5);
        variable r82 : ufixed(3 downto -4);
        variable r83 : ufixed(2 downto -6);
        variable r84 : ufixed(3 downto -5);
        variable r85 : sfixed(7 downto -4);
        variable r86 : sfixed(4 downto -3);
        variable r87 : sfixed(4 downto -4);
        variable r88 : sfixed(3 downto -4);
        variable r89 : ufixed(0 downto -3);
        variable r90 : ufixed(0 downto -2);
        variable r91 : ufixed(0 downto -3);
        variable r92 : sfixed(4 downto -2);
        variable r93 : sfixed(1 downto -1);
        variable r94 : sfixed(2 downto -1);
    begin
        ua := "010110";  -- 5.5
        ub := "001010";  -- 1.25
        uc := "11";  -- 3.0
        uf := "101";  -- 5.0
        sa := "010110";  -- 5.5
        sb := "101010";  -- -2.75
        sc := "11";  -- -1.0
        sd := "101";  -- -1.5
        ue := "100";  -- 4.0
        -- divide(ua, ub): body :592-632 divide(ufixed) result (a-d downto b-c-1); 5.5 / 1.25 -> 000010001101 = 4.40625, range (6 downto -5)
        r81 := divide(ua, ub);
        check(std_logic_vector(r81) = "000010001101" and hiu(divide(ua, ub)) = 6 and lou(divide(ua, ub)) = -5, "divide(ua, ub) got " & to_string(r81));
        -- divide(ua, uc): body :592-632 divide(ufixed) result (a-d downto b-c-1); 5.5 / 3.0 -> 00011101 = 1.8125, range (3 downto -4)
        r82 := divide(ua, uc);
        check(std_logic_vector(r82) = "00011101" and hiu(divide(ua, uc)) = 3 and lou(divide(ua, uc)) = -4, "divide(ua, uc) got " & to_string(r82));
        -- divide(ub, uf): body :592-632 divide(ufixed) result (a-d downto b-c-1); 1.25 / 5.0 -> 000010000 = 0.25, range (2 downto -6)
        r83 := divide(ub, uf);
        check(std_logic_vector(r83) = "000010000" and hiu(divide(ub, uf)) = 2 and lou(divide(ub, uf)) = -6, "divide(ub, uf) got " & to_string(r83));
        -- divide(ua, uf): body :592-632 divide(ufixed) result (a-d downto b-c-1); 5.5 / 5.0 -> 000100011 = 1.09375, range (3 downto -5)
        r84 := divide(ua, uf);
        check(std_logic_vector(r84) = "000100011" and hiu(divide(ua, uf)) = 3 and lou(divide(ua, uf)) = -5, "divide(ua, uf) got " & to_string(r84));
        -- divide(sa, sb): body :634-674 divide(sfixed) result (a-d+1 downto b-c); 5.5 / -2.75 -> 111111100000 = -2.0, range (7 downto -4)
        r85 := divide(sa, sb);
        check(std_logic_vector(r85) = "111111100000" and his(divide(sa, sb)) = 7 and los(divide(sa, sb)) = -4, "divide(sa, sb) got " & to_string(r85));
        -- divide(sa, sc): body :634-674 divide(sfixed) result (a-d+1 downto b-c); 5.5 / -1.0 -> 11010100 = -5.5, range (4 downto -3)
        r86 := divide(sa, sc);
        check(std_logic_vector(r86) = "11010100" and his(divide(sa, sc)) = 4 and los(divide(sa, sc)) = -3, "divide(sa, sc) got " & to_string(r86));
        -- divide(sb, sd): body :634-674 divide(sfixed) result (a-d+1 downto b-c); -2.75 / -1.5 -> 000011101 = 1.8125, range (4 downto -4)
        r87 := divide(sb, sd);
        check(std_logic_vector(r87) = "000011101" and his(divide(sb, sd)) = 4 and los(divide(sb, sd)) = -4, "divide(sb, sd) got " & to_string(r87));
        -- divide(sb, sc): body :634-674 divide(sfixed) result (a-d+1 downto b-c); -2.75 / -1.0 -> 00101100 = 2.75, range (3 downto -4)
        r88 := divide(sb, sc);
        check(std_logic_vector(r88) = "00101100" and his(divide(sb, sc)) = 3 and los(divide(sb, sc)) = -4, "divide(sb, sc) got " & to_string(r88));
        -- reciprocal(uf): body :676-689 reciprocal(ufixed) = divide("1", arg) result (-b downto -a-1) -> 0010 = 0.25, range (0 downto -3)
        r89 := reciprocal(uf);
        check(std_logic_vector(r89) = "0010" and hiu(reciprocal(uf)) = 0 and lou(reciprocal(uf)) = -3, "reciprocal(uf) got " & to_string(r89));
        -- reciprocal(uc): body :676-689 reciprocal(ufixed) = divide("1", arg) result (-b downto -a-1) -> 001 = 0.25, range (0 downto -2)
        r90 := reciprocal(uc);
        check(std_logic_vector(r90) = "001" and hiu(reciprocal(uc)) = 0 and lou(reciprocal(uc)) = -2, "reciprocal(uc) got " & to_string(r90));
        -- reciprocal(ue): body :676-689 reciprocal(ufixed) = divide("1", arg) result (-b downto -a-1) -> 0010 = 0.25, range (0 downto -3)
        r91 := reciprocal(ue);
        check(std_logic_vector(r91) = "0010" and hiu(reciprocal(ue)) = 0 and lou(reciprocal(ue)) = -3, "reciprocal(ue) got " & to_string(r91));
        -- reciprocal(sb): body :691-711 reciprocal(sfixed) = divide("01", arg) with the extra top bit removed (:707-709) -> 1111111 = -0.25, range (4 downto -2)
        r92 := reciprocal(sb);
        check(std_logic_vector(r92) = "1111111" and his(reciprocal(sb)) = 4 and los(reciprocal(sb)) = -2, "reciprocal(sb) got " & to_string(r92));
        -- reciprocal(sc): body :691-711 reciprocal(sfixed) = divide("01", arg) with the extra top bit removed (:707-709) -> 110 = -1.0, range (1 downto -1)
        r93 := reciprocal(sc);
        check(std_logic_vector(r93) = "110" and his(reciprocal(sc)) = 1 and los(reciprocal(sc)) = -1, "reciprocal(sc) got " & to_string(r93));
        -- reciprocal(sd): body :691-711 reciprocal(sfixed) = divide("01", arg) with the extra top bit removed (:707-709) -> 1111 = -0.5, range (2 downto -1)
        r94 := reciprocal(sd);
        check(std_logic_vector(r94) = "1111" and his(reciprocal(sd)) = 2 and los(reciprocal(sd)) = -1, "reciprocal(sd) got " & to_string(r94));
        if ok then report "PASS"; end if;
        wait;
    end process;
end architecture;
