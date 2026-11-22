-- fsim: top=e2_audit_fixed_arith_3c1(test) std=2008
-- SPDX-License-Identifier: Apache-2.0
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
