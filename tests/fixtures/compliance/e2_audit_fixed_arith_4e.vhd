-- fsim: top=e2_audit_fixed_arith_4e(test) std=2008
-- SPDX-License-Identifier: Apache-2.0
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
