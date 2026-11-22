-- fsim: top=e2_audit_fixed_arith_2d(test) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- BD2 E2 D-a2 audit of IEEE.FIXED_GENERIC_PKG (RESIZE of sfixed under the default fixed_pkg instance (fixed_round, fixed_saturate)).
-- Expected values are derived from the package body
-- third_party/ieee-derived/2008/ieee/fixed_generic_pkg-body.vhdl (IEEE 1076-2019 G.4);
-- each check's comment cites the body lines of the algorithm and the derivation.
-- The body is the formal definition: a native value that differs from it is a bug.
library ieee;
use ieee.std_logic_1164.all;
use ieee.numeric_std.all;
use ieee.fixed_float_types.all;
use ieee.fixed_pkg.all;
entity e2_audit_fixed_arith_2d is
end entity;

architecture test of e2_audit_fixed_arith_2d is

begin
    process
        variable ok : boolean := true;
        procedure check (cond : boolean; msg : string) is
        begin
            assert cond report msg severity error;
            if not cond then ok := false; end if;
        end procedure;
        variable s_dflt : sfixed(3 downto -3);
        variable rs_dflt_3_m1 : sfixed(3 downto -1);
        variable rs_dflt_2_0 : sfixed(2 downto 0);
        variable rs_dflt_3_0 : sfixed(3 downto 0);
        variable rs_dflt_1_m1 : sfixed(1 downto -1);
        variable rs_dflt_4_2 : sfixed(4 downto 2);
        variable rs_dflt_5_m5 : sfixed(5 downto -5);
        variable rs_dflt_m4_m6 : sfixed(-4 downto -6);
        variable rs_dflt_3_m2 : sfixed(3 downto -2);
    begin
        -- === sfixed under the default fixed_pkg instance: fixed_round, fixed_saturate; body resize :3395-3494, round_fixed :242-281, saturate :2922-2933
        s_dflt := "0101100";   -- 5.5
        -- sfixed 5.5 -> (3 downto -1) fixed_round/fixed_saturate: 01011 = 5.5
        rs_dflt_3_m1 := resize(s_dflt, 3, -1);
        check(std_logic_vector(rs_dflt_3_m1) = "01011", "dflt sfixed resize(5.5,3,-1) got " & to_string(rs_dflt_3_m1));
        s_dflt := "1010100";   -- -5.5
        -- sfixed -5.5 -> (3 downto -1) fixed_round/fixed_saturate: 10101 = -5.5
        rs_dflt_3_m1 := resize(s_dflt, 3, -1);
        check(std_logic_vector(rs_dflt_3_m1) = "10101", "dflt sfixed resize(-5.5,3,-1) got " & to_string(rs_dflt_3_m1));
        s_dflt := "1111111";   -- -0.125
        -- sfixed -0.125 -> (3 downto -1) fixed_round/fixed_saturate: 00000 = 0.0
        rs_dflt_3_m1 := resize(s_dflt, 3, -1);
        check(std_logic_vector(rs_dflt_3_m1) = "00000", "dflt sfixed resize(-0.125,3,-1) got " & to_string(rs_dflt_3_m1));
        s_dflt := "0111111";   -- 7.875
        -- sfixed 7.875 -> (3 downto -1) fixed_round/fixed_saturate: 01111 = 7.5
        rs_dflt_3_m1 := resize(s_dflt, 3, -1);
        check(std_logic_vector(rs_dflt_3_m1) = "01111", "dflt sfixed resize(7.875,3,-1) got " & to_string(rs_dflt_3_m1));
        -- sfixed 7.875 -> (2 downto 0) fixed_round/fixed_saturate: 011 = 3.0
        rs_dflt_2_0 := resize(s_dflt, 2, 0);
        check(std_logic_vector(rs_dflt_2_0) = "011", "dflt sfixed resize(7.875,2,0) got " & to_string(rs_dflt_2_0));
        s_dflt := "1000000";   -- -8.0
        -- sfixed -8.0 -> (2 downto 0) fixed_round/fixed_saturate: 100 = -4.0
        rs_dflt_2_0 := resize(s_dflt, 2, 0);
        check(std_logic_vector(rs_dflt_2_0) = "100", "dflt sfixed resize(-8.0,2,0) got " & to_string(rs_dflt_2_0));
        s_dflt := "1111100";   -- -0.5
        -- sfixed -0.5 -> (3 downto 0) fixed_round/fixed_saturate: 0000 = 0.0
        rs_dflt_3_0 := resize(s_dflt, 3, 0);
        check(std_logic_vector(rs_dflt_3_0) = "0000", "dflt sfixed resize(-0.5,3,0) got " & to_string(rs_dflt_3_0));
        s_dflt := "0000100";   -- 0.5
        -- sfixed 0.5 -> (3 downto 0) fixed_round/fixed_saturate: 0000 = 0.0
        rs_dflt_3_0 := resize(s_dflt, 3, 0);
        check(std_logic_vector(rs_dflt_3_0) = "0000", "dflt sfixed resize(0.5,3,0) got " & to_string(rs_dflt_3_0));
        s_dflt := "1010100";   -- -5.5
        -- sfixed -5.5 -> (1 downto -1) fixed_round/fixed_saturate: 100 = -2.0
        rs_dflt_1_m1 := resize(s_dflt, 1, -1);
        check(std_logic_vector(rs_dflt_1_m1) = "100", "dflt sfixed resize(-5.5,1,-1) got " & to_string(rs_dflt_1_m1));
        s_dflt := "0111111";   -- 7.875
        -- sfixed 7.875 -> (4 downto 2) fixed_round/fixed_saturate: 010 = 8.0
        rs_dflt_4_2 := resize(s_dflt, 4, 2);
        check(std_logic_vector(rs_dflt_4_2) = "010", "dflt sfixed resize(7.875,4,2) got " & to_string(rs_dflt_4_2));
        s_dflt := "1111111";   -- -0.125
        -- sfixed -0.125 -> (4 downto 2) fixed_round/fixed_saturate: 000 = 0.0
        rs_dflt_4_2 := resize(s_dflt, 4, 2);
        check(std_logic_vector(rs_dflt_4_2) = "000", "dflt sfixed resize(-0.125,4,2) got " & to_string(rs_dflt_4_2));
        s_dflt := "1000001";   -- -7.875
        -- sfixed -7.875 -> (5 downto -5) fixed_round/fixed_saturate: 11100000100 = -7.875
        rs_dflt_5_m5 := resize(s_dflt, 5, -5);
        check(std_logic_vector(rs_dflt_5_m5) = "11100000100", "dflt sfixed resize(-7.875,5,-5) got " & to_string(rs_dflt_5_m5));
        s_dflt := "0101100";   -- 5.5
        -- sfixed 5.5 -> (-4 downto -6) fixed_round/fixed_saturate: 011 = 0.046875
        rs_dflt_m4_m6 := resize(s_dflt, -4, -6);
        check(std_logic_vector(rs_dflt_m4_m6) = "011", "dflt sfixed resize(5.5,-4,-6) got " & to_string(rs_dflt_m4_m6));
        s_dflt := "1000000";   -- -8.0
        -- sfixed -8.0 -> (-4 downto -6) fixed_round/fixed_saturate: 100 = -0.0625
        rs_dflt_m4_m6 := resize(s_dflt, -4, -6);
        check(std_logic_vector(rs_dflt_m4_m6) = "100", "dflt sfixed resize(-8.0,-4,-6) got " & to_string(rs_dflt_m4_m6));
        s_dflt := "1111110";   -- -0.25
        -- sfixed -0.25 -> (3 downto -2) fixed_round/fixed_saturate: 111111 = -0.25
        rs_dflt_3_m2 := resize(s_dflt, 3, -2);
        check(std_logic_vector(rs_dflt_3_m2) = "111111", "dflt sfixed resize(-0.25,3,-2) got " & to_string(rs_dflt_3_m2));
        if ok then report "PASS"; end if;
        wait;
    end process;
end architecture;
