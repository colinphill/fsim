-- fsim: top=e2_audit_fixed_arith_4c(test) std=2008
-- SPDX-License-Identifier: Apache-2.0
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
