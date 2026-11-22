-- fsim: top=e2_audit_fixed_arith_3c3(test) std=2008
-- SPDX-License-Identifier: Apache-2.0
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
