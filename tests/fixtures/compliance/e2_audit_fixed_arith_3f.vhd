-- fsim: top=e2_audit_fixed_arith_3f(test) std=2008
-- SPDX-License-Identifier: Apache-2.0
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
