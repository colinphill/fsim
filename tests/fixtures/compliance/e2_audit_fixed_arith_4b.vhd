-- fsim: top=e2_audit_fixed_arith_4b(test) std=2008
-- SPDX-License-Identifier: Apache-2.0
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
