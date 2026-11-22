-- fsim: top=e2_audit_fixed_arith_4a(test) std=2008
-- SPDX-License-Identifier: Apache-2.0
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
