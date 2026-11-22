-- fsim: top=e2_audit_fixed_arith_3c2(test) std=2008
-- SPDX-License-Identifier: Apache-2.0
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
