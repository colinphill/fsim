-- fsim: top=e2_audit_fixed_arith_1b(test) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- BD2 E2 D-a2 audit of IEEE.FIXED_GENERIC_PKG (unary - and abs of sfixed assigned to variables of the body's result range).
-- Expected values are derived from the package body
-- third_party/ieee-derived/2008/ieee/fixed_generic_pkg-body.vhdl (IEEE 1076-2019 G.4);
-- each check's comment cites the body lines of the algorithm and the derivation.
-- The body is the formal definition: a native value that differs from it is a bug.
library ieee;
use ieee.std_logic_1164.all;
use ieee.numeric_std.all;
use ieee.fixed_float_types.all;
use ieee.fixed_pkg.all;
entity e2_audit_fixed_arith_1b is
end entity;

architecture test of e2_audit_fixed_arith_1b is

begin
    process
        variable ok : boolean := true;
        procedure check (cond : boolean; msg : string) is
        begin
            assert cond report msg severity error;
            if not cond then ok := false; end if;
        end procedure;
        variable sa : sfixed(3 downto -2);
        variable sc : sfixed(-1 downto -4);
        variable sd : sfixed(1 downto 1);
        variable se : sfixed(3 downto -2);
        variable sf : sfixed(3 downto -2);
        variable sg : sfixed(2 downto -3);
        variable neg_sa : sfixed(4 downto -2);
        variable abs_sa : sfixed(4 downto -2);
        variable neg_sc : sfixed(0 downto -4);
        variable abs_sc : sfixed(0 downto -4);
        variable neg_sd : sfixed(2 downto 1);
        variable abs_sd : sfixed(2 downto 1);
        variable neg_se : sfixed(4 downto -2);
        variable abs_se : sfixed(4 downto -2);
        variable neg_sf : sfixed(4 downto -2);
        variable abs_sf : sfixed(4 downto -2);
        variable neg_sg : sfixed(3 downto -3);
        variable abs_sg : sfixed(3 downto -3);
    begin
        sa := "010110";  -- value 5.5
        sc := "1011";  -- value -0.3125
        sd := "1";  -- value -2.0
        se := "100000";  -- value -8.0
        sf := "111111";  -- value -0.25
        sg := "011111";  -- value 3.875
        -- -sa: -(5.5); body :418-435: result (4 downto -2) grows one bit (ressns sign-extended, to_fixed(-ressns, 4, -2)); = 1101010
        neg_sa := -sa;
        check(std_logic_vector(neg_sa) = "1101010", "-sa got " & to_string(neg_sa));
        -- abs sa: abs(5.5); body :399-416: result (4 downto -2) grows one bit (abs of the most negative value is positive); = 0010110
        abs_sa := abs sa;
        check(std_logic_vector(abs_sa) = "0010110", "abs sa got " & to_string(abs_sa));
        -- -sc: -(-0.3125); body :418-435: result (0 downto -4) grows one bit (ressns sign-extended, to_fixed(-ressns, 0, -4)); = 00101
        neg_sc := -sc;
        check(std_logic_vector(neg_sc) = "00101", "-sc got " & to_string(neg_sc));
        -- abs sc: abs(-0.3125); body :399-416: result (0 downto -4) grows one bit (abs of the most negative value is positive); = 00101
        abs_sc := abs sc;
        check(std_logic_vector(abs_sc) = "00101", "abs sc got " & to_string(abs_sc));
        -- -sd: -(-2.0); body :418-435: result (2 downto 1) grows one bit (ressns sign-extended, to_fixed(-ressns, 2, 1)); = 01
        neg_sd := -sd;
        check(std_logic_vector(neg_sd) = "01", "-sd got " & to_string(neg_sd));
        -- abs sd: abs(-2.0); body :399-416: result (2 downto 1) grows one bit (abs of the most negative value is positive); = 01
        abs_sd := abs sd;
        check(std_logic_vector(abs_sd) = "01", "abs sd got " & to_string(abs_sd));
        -- -se: -(-8.0); body :418-435: result (4 downto -2) grows one bit (ressns sign-extended, to_fixed(-ressns, 4, -2)); = 0100000
        neg_se := -se;
        check(std_logic_vector(neg_se) = "0100000", "-se got " & to_string(neg_se));
        -- abs se: abs(-8.0); body :399-416: result (4 downto -2) grows one bit (abs of the most negative value is positive); = 0100000
        abs_se := abs se;
        check(std_logic_vector(abs_se) = "0100000", "abs se got " & to_string(abs_se));
        -- -sf: -(-0.25); body :418-435: result (4 downto -2) grows one bit (ressns sign-extended, to_fixed(-ressns, 4, -2)); = 0000001
        neg_sf := -sf;
        check(std_logic_vector(neg_sf) = "0000001", "-sf got " & to_string(neg_sf));
        -- abs sf: abs(-0.25); body :399-416: result (4 downto -2) grows one bit (abs of the most negative value is positive); = 0000001
        abs_sf := abs sf;
        check(std_logic_vector(abs_sf) = "0000001", "abs sf got " & to_string(abs_sf));
        -- -sg: -(3.875); body :418-435: result (3 downto -3) grows one bit (ressns sign-extended, to_fixed(-ressns, 3, -3)); = 1100001
        neg_sg := -sg;
        check(std_logic_vector(neg_sg) = "1100001", "-sg got " & to_string(neg_sg));
        -- abs sg: abs(3.875); body :399-416: result (3 downto -3) grows one bit (abs of the most negative value is positive); = 0011111
        abs_sg := abs sg;
        check(std_logic_vector(abs_sg) = "0011111", "abs sg got " & to_string(abs_sg));
        if ok then report "PASS"; end if;
        wait;
    end process;
end architecture;
