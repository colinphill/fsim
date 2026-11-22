-- fsim: top=e2_audit_fixed_arith_4d(test) std=2008
-- SPDX-License-Identifier: Apache-2.0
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
