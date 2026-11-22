-- fsim: top=e2_audit_fixed_arith_3a2(test) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- BD2 E2 D-a2 audit of IEEE.FIXED_GENERIC_PKG (TO_UFIXED(NATURAL)/TO_SFIXED(INTEGER) with a positive right index (value scaled down by resize round)).
-- Expected values are derived from the package body
-- third_party/ieee-derived/2008/ieee/fixed_generic_pkg-body.vhdl (IEEE 1076-2019 G.4);
-- each check's comment cites the body lines of the algorithm and the derivation.
-- The body is the formal definition: a native value that differs from it is a bug.
library ieee;
use ieee.std_logic_1164.all;
use ieee.numeric_std.all;
use ieee.fixed_float_types.all;
use ieee.fixed_pkg.all;
entity e2_audit_fixed_arith_3a2 is
end entity;

architecture test of e2_audit_fixed_arith_3a2 is

begin
    process
        variable ok : boolean := true;
        procedure check (cond : boolean; msg : string) is
        begin
            assert cond report msg severity error;
            if not cond then ok := false; end if;
        end procedure;
        variable c25 : ufixed(5 downto 2);
        variable c26 : ufixed(6 downto 3);
        variable c27 : ufixed(5 downto 2);
        variable c28 : ufixed(4 downto 2);
        variable c29 : ufixed(4 downto 1);
        variable c30 : sfixed(5 downto 2);
        variable c31 : sfixed(5 downto 2);
        variable c32 : sfixed(5 downto 2);
        variable c33 : sfixed(4 downto 2);
        variable c34 : sfixed(4 downto 1);
    begin
        -- to_ufixed(3, 5, 2): body :2473-2518 sresult(left downto 0) then resize(left, right) rounds the dropped low bits (round_fixed :209-240) -> 0001 (4.0)
        c25 := to_ufixed(3, 5, 2);
        check(std_logic_vector(c25) = "0001", "to_ufixed(3, 5, 2) got " & to_string(c25));
        -- to_ufixed(9, 6, 3): body :2473-2518 sresult(left downto 0) then resize(left, right) rounds the dropped low bits (round_fixed :209-240) -> 0001 (8.0)
        c26 := to_ufixed(9, 6, 3);
        check(std_logic_vector(c26) = "0001", "to_ufixed(9, 6, 3) got " & to_string(c26));
        -- to_ufixed(6, 5, 2): body :2473-2518 sresult(left downto 0) then resize(left, right) rounds the dropped low bits (round_fixed :209-240) -> 0010 (8.0)
        c27 := to_ufixed(6, 5, 2);
        check(std_logic_vector(c27) = "0010", "to_ufixed(6, 5, 2) got " & to_string(c27));
        -- to_ufixed(2, 4, 2): body :2473-2518 sresult(left downto 0) then resize(left, right) rounds the dropped low bits (round_fixed :209-240) -> 000 (0.0)
        c28 := to_ufixed(2, 4, 2);
        check(std_logic_vector(c28) = "000", "to_ufixed(2, 4, 2) got " & to_string(c28));
        -- to_ufixed(5, 4, 1): body :2473-2518 sresult(left downto 0) then resize(left, right) rounds the dropped low bits (round_fixed :209-240) -> 0010 (4.0)
        c29 := to_ufixed(5, 4, 1);
        check(std_logic_vector(c29) = "0010", "to_ufixed(5, 4, 1) got " & to_string(c29));
        -- to_sfixed(-5, 5, 2): body :2520-2577 sresult then resize(left, right) rounds the dropped low bits (round_fixed :242-281) -> 1111 (-4.0)
        c30 := to_sfixed(-5, 5, 2);
        check(std_logic_vector(c30) = "1111", "to_sfixed(-5, 5, 2) got " & to_string(c30));
        -- to_sfixed(5, 5, 2): body :2520-2577 sresult then resize(left, right) rounds the dropped low bits (round_fixed :242-281) -> 0001 (4.0)
        c31 := to_sfixed(5, 5, 2);
        check(std_logic_vector(c31) = "0001", "to_sfixed(5, 5, 2) got " & to_string(c31));
        -- to_sfixed(-6, 5, 2): body :2520-2577 sresult then resize(left, right) rounds the dropped low bits (round_fixed :242-281) -> 1110 (-8.0)
        c32 := to_sfixed(-6, 5, 2);
        check(std_logic_vector(c32) = "1110", "to_sfixed(-6, 5, 2) got " & to_string(c32));
        -- to_sfixed(-2, 4, 2): body :2520-2577 sresult then resize(left, right) rounds the dropped low bits (round_fixed :242-281) -> 000 (0.0)
        c33 := to_sfixed(-2, 4, 2);
        check(std_logic_vector(c33) = "000", "to_sfixed(-2, 4, 2) got " & to_string(c33));
        -- to_sfixed(7, 4, 1): body :2520-2577 sresult then resize(left, right) rounds the dropped low bits (round_fixed :242-281) -> 0100 (8.0)
        c34 := to_sfixed(7, 4, 1);
        check(std_logic_vector(c34) = "0100", "to_sfixed(7, 4, 1) got " & to_string(c34));
        if ok then report "PASS"; end if;
        wait;
    end process;
end architecture;
