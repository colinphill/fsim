-- fsim: top=e2_audit_fixed_arith_3c4(test) std=2008
-- SPDX-License-Identifier: Apache-2.0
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
