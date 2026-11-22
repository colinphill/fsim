-- fsim: top=e2_audit_fixed_arith_2b(test) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- BD2 E2 D-a2 audit of IEEE.FIXED_GENERIC_PKG (RESIZE with explicit overflow_style/round_style arguments (all four pairs, ufixed and sfixed) on the default instance).
-- Expected values are derived from the package body
-- third_party/ieee-derived/2008/ieee/fixed_generic_pkg-body.vhdl (IEEE 1076-2019 G.4);
-- each check's comment cites the body lines of the algorithm and the derivation.
-- The body is the formal definition: a native value that differs from it is a bug.
library ieee;
use ieee.std_logic_1164.all;
use ieee.numeric_std.all;
use ieee.fixed_float_types.all;
use ieee.fixed_pkg.all;
entity e2_audit_fixed_arith_2b is
end entity;

architecture test of e2_audit_fixed_arith_2b is

begin
    process
        variable ok : boolean := true;
        procedure check (cond : boolean; msg : string) is
        begin
            assert cond report msg severity error;
            if not cond then ok := false; end if;
        end procedure;
        variable u_rs : ufixed(3 downto -3);
        variable ru_rs_3_m1 : ufixed(3 downto -1);
        variable ru_rs_3_0 : ufixed(3 downto 0);
        variable ru_rs_1_m1 : ufixed(1 downto -1);
        variable s_rs : sfixed(3 downto -3);
        variable rs_rs_3_m1 : sfixed(3 downto -1);
        variable rs_rs_2_0 : sfixed(2 downto 0);
        variable rs_rs_3_0 : sfixed(3 downto 0);
        variable rs_rs_1_m1 : sfixed(1 downto -1);
        variable u_rw : ufixed(3 downto -3);
        variable ru_rw_3_m1 : ufixed(3 downto -1);
        variable ru_rw_3_0 : ufixed(3 downto 0);
        variable ru_rw_1_m1 : ufixed(1 downto -1);
        variable s_rw : sfixed(3 downto -3);
        variable rs_rw_3_m1 : sfixed(3 downto -1);
        variable rs_rw_2_0 : sfixed(2 downto 0);
        variable rs_rw_3_0 : sfixed(3 downto 0);
        variable rs_rw_1_m1 : sfixed(1 downto -1);
        variable u_ts : ufixed(3 downto -3);
        variable ru_ts_3_m1 : ufixed(3 downto -1);
        variable ru_ts_3_0 : ufixed(3 downto 0);
        variable ru_ts_1_m1 : ufixed(1 downto -1);
        variable s_ts : sfixed(3 downto -3);
        variable rs_ts_3_m1 : sfixed(3 downto -1);
        variable rs_ts_2_0 : sfixed(2 downto 0);
        variable rs_ts_3_0 : sfixed(3 downto 0);
        variable rs_ts_1_m1 : sfixed(1 downto -1);
        variable u_tw : ufixed(3 downto -3);
        variable ru_tw_3_m1 : ufixed(3 downto -1);
        variable ru_tw_3_0 : ufixed(3 downto 0);
        variable ru_tw_1_m1 : ufixed(1 downto -1);
        variable s_tw : sfixed(3 downto -3);
        variable rs_tw_3_m1 : sfixed(3 downto -1);
        variable rs_tw_2_0 : sfixed(2 downto 0);
        variable rs_tw_3_0 : sfixed(3 downto 0);
        variable rs_tw_1_m1 : sfixed(1 downto -1);
    begin
        -- === explicit arguments fixed_saturate, fixed_round: body resize :3330-3494 (parameters overflow_style, round_style)
        u_rs := "0101100";   -- 5.5
        -- ufixed 5.5 -> (3 downto -1) fixed_round/fixed_saturate: 01011 = 5.5
        ru_rs_3_m1 := resize(u_rs, 3, -1, fixed_saturate, fixed_round);
        check(std_logic_vector(ru_rs_3_m1) = "01011", "rs ufixed resize(5.5,3,-1) got " & to_string(ru_rs_3_m1));
        u_rs := "0001100";   -- 1.5
        -- ufixed 1.5 -> (3 downto -1) fixed_round/fixed_saturate: 00011 = 1.5
        ru_rs_3_m1 := resize(u_rs, 3, -1, fixed_saturate, fixed_round);
        check(std_logic_vector(ru_rs_3_m1) = "00011", "rs ufixed resize(1.5,3,-1) got " & to_string(ru_rs_3_m1));
        -- ufixed 1.5 -> (3 downto 0) fixed_round/fixed_saturate: 0010 = 2.0
        ru_rs_3_0 := resize(u_rs, 3, 0, fixed_saturate, fixed_round);
        check(std_logic_vector(ru_rs_3_0) = "0010", "rs ufixed resize(1.5,3,0) got " & to_string(ru_rs_3_0));
        u_rs := "1111111";   -- 15.875
        -- ufixed 15.875 -> (3 downto -1) fixed_round/fixed_saturate: 11111 = 15.5
        ru_rs_3_m1 := resize(u_rs, 3, -1, fixed_saturate, fixed_round);
        check(std_logic_vector(ru_rs_3_m1) = "11111", "rs ufixed resize(15.875,3,-1) got " & to_string(ru_rs_3_m1));
        -- ufixed 15.875 -> (1 downto -1) fixed_round/fixed_saturate: 111 = 3.5
        ru_rs_1_m1 := resize(u_rs, 1, -1, fixed_saturate, fixed_round);
        check(std_logic_vector(ru_rs_1_m1) = "111", "rs ufixed resize(15.875,1,-1) got " & to_string(ru_rs_1_m1));
        u_rs := "0101100";   -- 5.5
        -- ufixed 5.5 -> (1 downto -1) fixed_round/fixed_saturate: 111 = 3.5
        ru_rs_1_m1 := resize(u_rs, 1, -1, fixed_saturate, fixed_round);
        check(std_logic_vector(ru_rs_1_m1) = "111", "rs ufixed resize(5.5,1,-1) got " & to_string(ru_rs_1_m1));
        u_rs := "0000001";   -- 0.125
        -- ufixed 0.125 -> (3 downto -1) fixed_round/fixed_saturate: 00000 = 0.0
        ru_rs_3_m1 := resize(u_rs, 3, -1, fixed_saturate, fixed_round);
        check(std_logic_vector(ru_rs_3_m1) = "00000", "rs ufixed resize(0.125,3,-1) got " & to_string(ru_rs_3_m1));
        u_rs := "0000100";   -- 0.5
        -- ufixed 0.5 -> (3 downto 0) fixed_round/fixed_saturate: 0000 = 0.0
        ru_rs_3_0 := resize(u_rs, 3, 0, fixed_saturate, fixed_round);
        check(std_logic_vector(ru_rs_3_0) = "0000", "rs ufixed resize(0.5,3,0) got " & to_string(ru_rs_3_0));
        s_rs := "0101100";   -- 5.5
        -- sfixed 5.5 -> (3 downto -1) fixed_round/fixed_saturate: 01011 = 5.5
        rs_rs_3_m1 := resize(s_rs, 3, -1, fixed_saturate, fixed_round);
        check(std_logic_vector(rs_rs_3_m1) = "01011", "rs sfixed resize(5.5,3,-1) got " & to_string(rs_rs_3_m1));
        s_rs := "1010100";   -- -5.5
        -- sfixed -5.5 -> (3 downto -1) fixed_round/fixed_saturate: 10101 = -5.5
        rs_rs_3_m1 := resize(s_rs, 3, -1, fixed_saturate, fixed_round);
        check(std_logic_vector(rs_rs_3_m1) = "10101", "rs sfixed resize(-5.5,3,-1) got " & to_string(rs_rs_3_m1));
        s_rs := "1111111";   -- -0.125
        -- sfixed -0.125 -> (3 downto -1) fixed_round/fixed_saturate: 00000 = 0.0
        rs_rs_3_m1 := resize(s_rs, 3, -1, fixed_saturate, fixed_round);
        check(std_logic_vector(rs_rs_3_m1) = "00000", "rs sfixed resize(-0.125,3,-1) got " & to_string(rs_rs_3_m1));
        s_rs := "0111111";   -- 7.875
        -- sfixed 7.875 -> (3 downto -1) fixed_round/fixed_saturate: 01111 = 7.5
        rs_rs_3_m1 := resize(s_rs, 3, -1, fixed_saturate, fixed_round);
        check(std_logic_vector(rs_rs_3_m1) = "01111", "rs sfixed resize(7.875,3,-1) got " & to_string(rs_rs_3_m1));
        -- sfixed 7.875 -> (2 downto 0) fixed_round/fixed_saturate: 011 = 3.0
        rs_rs_2_0 := resize(s_rs, 2, 0, fixed_saturate, fixed_round);
        check(std_logic_vector(rs_rs_2_0) = "011", "rs sfixed resize(7.875,2,0) got " & to_string(rs_rs_2_0));
        s_rs := "1000000";   -- -8.0
        -- sfixed -8.0 -> (2 downto 0) fixed_round/fixed_saturate: 100 = -4.0
        rs_rs_2_0 := resize(s_rs, 2, 0, fixed_saturate, fixed_round);
        check(std_logic_vector(rs_rs_2_0) = "100", "rs sfixed resize(-8.0,2,0) got " & to_string(rs_rs_2_0));
        s_rs := "1111100";   -- -0.5
        -- sfixed -0.5 -> (3 downto 0) fixed_round/fixed_saturate: 0000 = 0.0
        rs_rs_3_0 := resize(s_rs, 3, 0, fixed_saturate, fixed_round);
        check(std_logic_vector(rs_rs_3_0) = "0000", "rs sfixed resize(-0.5,3,0) got " & to_string(rs_rs_3_0));
        s_rs := "0000100";   -- 0.5
        -- sfixed 0.5 -> (3 downto 0) fixed_round/fixed_saturate: 0000 = 0.0
        rs_rs_3_0 := resize(s_rs, 3, 0, fixed_saturate, fixed_round);
        check(std_logic_vector(rs_rs_3_0) = "0000", "rs sfixed resize(0.5,3,0) got " & to_string(rs_rs_3_0));
        s_rs := "1010100";   -- -5.5
        -- sfixed -5.5 -> (1 downto -1) fixed_round/fixed_saturate: 100 = -2.0
        rs_rs_1_m1 := resize(s_rs, 1, -1, fixed_saturate, fixed_round);
        check(std_logic_vector(rs_rs_1_m1) = "100", "rs sfixed resize(-5.5,1,-1) got " & to_string(rs_rs_1_m1));
        -- === explicit arguments fixed_wrap, fixed_round: body resize :3330-3494 (parameters overflow_style, round_style)
        u_rw := "0101100";   -- 5.5
        -- ufixed 5.5 -> (3 downto -1) fixed_round/fixed_wrap: 01011 = 5.5
        ru_rw_3_m1 := resize(u_rw, 3, -1, fixed_wrap, fixed_round);
        check(std_logic_vector(ru_rw_3_m1) = "01011", "rw ufixed resize(5.5,3,-1) got " & to_string(ru_rw_3_m1));
        u_rw := "0001100";   -- 1.5
        -- ufixed 1.5 -> (3 downto -1) fixed_round/fixed_wrap: 00011 = 1.5
        ru_rw_3_m1 := resize(u_rw, 3, -1, fixed_wrap, fixed_round);
        check(std_logic_vector(ru_rw_3_m1) = "00011", "rw ufixed resize(1.5,3,-1) got " & to_string(ru_rw_3_m1));
        -- ufixed 1.5 -> (3 downto 0) fixed_round/fixed_wrap: 0010 = 2.0
        ru_rw_3_0 := resize(u_rw, 3, 0, fixed_wrap, fixed_round);
        check(std_logic_vector(ru_rw_3_0) = "0010", "rw ufixed resize(1.5,3,0) got " & to_string(ru_rw_3_0));
        u_rw := "1111111";   -- 15.875
        -- ufixed 15.875 -> (3 downto -1) fixed_round/fixed_wrap: 00000 = 0.0
        ru_rw_3_m1 := resize(u_rw, 3, -1, fixed_wrap, fixed_round);
        check(std_logic_vector(ru_rw_3_m1) = "00000", "rw ufixed resize(15.875,3,-1) got " & to_string(ru_rw_3_m1));
        -- ufixed 15.875 -> (1 downto -1) fixed_round/fixed_wrap: 000 = 0.0
        ru_rw_1_m1 := resize(u_rw, 1, -1, fixed_wrap, fixed_round);
        check(std_logic_vector(ru_rw_1_m1) = "000", "rw ufixed resize(15.875,1,-1) got " & to_string(ru_rw_1_m1));
        u_rw := "0101100";   -- 5.5
        -- ufixed 5.5 -> (1 downto -1) fixed_round/fixed_wrap: 011 = 1.5
        ru_rw_1_m1 := resize(u_rw, 1, -1, fixed_wrap, fixed_round);
        check(std_logic_vector(ru_rw_1_m1) = "011", "rw ufixed resize(5.5,1,-1) got " & to_string(ru_rw_1_m1));
        u_rw := "0000001";   -- 0.125
        -- ufixed 0.125 -> (3 downto -1) fixed_round/fixed_wrap: 00000 = 0.0
        ru_rw_3_m1 := resize(u_rw, 3, -1, fixed_wrap, fixed_round);
        check(std_logic_vector(ru_rw_3_m1) = "00000", "rw ufixed resize(0.125,3,-1) got " & to_string(ru_rw_3_m1));
        u_rw := "0000100";   -- 0.5
        -- ufixed 0.5 -> (3 downto 0) fixed_round/fixed_wrap: 0000 = 0.0
        ru_rw_3_0 := resize(u_rw, 3, 0, fixed_wrap, fixed_round);
        check(std_logic_vector(ru_rw_3_0) = "0000", "rw ufixed resize(0.5,3,0) got " & to_string(ru_rw_3_0));
        s_rw := "0101100";   -- 5.5
        -- sfixed 5.5 -> (3 downto -1) fixed_round/fixed_wrap: 01011 = 5.5
        rs_rw_3_m1 := resize(s_rw, 3, -1, fixed_wrap, fixed_round);
        check(std_logic_vector(rs_rw_3_m1) = "01011", "rw sfixed resize(5.5,3,-1) got " & to_string(rs_rw_3_m1));
        s_rw := "1010100";   -- -5.5
        -- sfixed -5.5 -> (3 downto -1) fixed_round/fixed_wrap: 10101 = -5.5
        rs_rw_3_m1 := resize(s_rw, 3, -1, fixed_wrap, fixed_round);
        check(std_logic_vector(rs_rw_3_m1) = "10101", "rw sfixed resize(-5.5,3,-1) got " & to_string(rs_rw_3_m1));
        s_rw := "1111111";   -- -0.125
        -- sfixed -0.125 -> (3 downto -1) fixed_round/fixed_wrap: 00000 = 0.0
        rs_rw_3_m1 := resize(s_rw, 3, -1, fixed_wrap, fixed_round);
        check(std_logic_vector(rs_rw_3_m1) = "00000", "rw sfixed resize(-0.125,3,-1) got " & to_string(rs_rw_3_m1));
        s_rw := "0111111";   -- 7.875
        -- sfixed 7.875 -> (3 downto -1) fixed_round/fixed_wrap: 10000 = -8.0
        rs_rw_3_m1 := resize(s_rw, 3, -1, fixed_wrap, fixed_round);
        check(std_logic_vector(rs_rw_3_m1) = "10000", "rw sfixed resize(7.875,3,-1) got " & to_string(rs_rw_3_m1));
        -- sfixed 7.875 -> (2 downto 0) fixed_round/fixed_wrap: 000 = 0.0
        rs_rw_2_0 := resize(s_rw, 2, 0, fixed_wrap, fixed_round);
        check(std_logic_vector(rs_rw_2_0) = "000", "rw sfixed resize(7.875,2,0) got " & to_string(rs_rw_2_0));
        s_rw := "1000000";   -- -8.0
        -- sfixed -8.0 -> (2 downto 0) fixed_round/fixed_wrap: 000 = 0.0
        rs_rw_2_0 := resize(s_rw, 2, 0, fixed_wrap, fixed_round);
        check(std_logic_vector(rs_rw_2_0) = "000", "rw sfixed resize(-8.0,2,0) got " & to_string(rs_rw_2_0));
        s_rw := "1111100";   -- -0.5
        -- sfixed -0.5 -> (3 downto 0) fixed_round/fixed_wrap: 0000 = 0.0
        rs_rw_3_0 := resize(s_rw, 3, 0, fixed_wrap, fixed_round);
        check(std_logic_vector(rs_rw_3_0) = "0000", "rw sfixed resize(-0.5,3,0) got " & to_string(rs_rw_3_0));
        s_rw := "0000100";   -- 0.5
        -- sfixed 0.5 -> (3 downto 0) fixed_round/fixed_wrap: 0000 = 0.0
        rs_rw_3_0 := resize(s_rw, 3, 0, fixed_wrap, fixed_round);
        check(std_logic_vector(rs_rw_3_0) = "0000", "rw sfixed resize(0.5,3,0) got " & to_string(rs_rw_3_0));
        s_rw := "1010100";   -- -5.5
        -- sfixed -5.5 -> (1 downto -1) fixed_round/fixed_wrap: 101 = -1.5
        rs_rw_1_m1 := resize(s_rw, 1, -1, fixed_wrap, fixed_round);
        check(std_logic_vector(rs_rw_1_m1) = "101", "rw sfixed resize(-5.5,1,-1) got " & to_string(rs_rw_1_m1));
        -- === explicit arguments fixed_saturate, fixed_truncate: body resize :3330-3494 (parameters overflow_style, round_style)
        u_ts := "0101100";   -- 5.5
        -- ufixed 5.5 -> (3 downto -1) fixed_truncate/fixed_saturate: 01011 = 5.5
        ru_ts_3_m1 := resize(u_ts, 3, -1, fixed_saturate, fixed_truncate);
        check(std_logic_vector(ru_ts_3_m1) = "01011", "ts ufixed resize(5.5,3,-1) got " & to_string(ru_ts_3_m1));
        u_ts := "0001100";   -- 1.5
        -- ufixed 1.5 -> (3 downto -1) fixed_truncate/fixed_saturate: 00011 = 1.5
        ru_ts_3_m1 := resize(u_ts, 3, -1, fixed_saturate, fixed_truncate);
        check(std_logic_vector(ru_ts_3_m1) = "00011", "ts ufixed resize(1.5,3,-1) got " & to_string(ru_ts_3_m1));
        -- ufixed 1.5 -> (3 downto 0) fixed_truncate/fixed_saturate: 0001 = 1.0
        ru_ts_3_0 := resize(u_ts, 3, 0, fixed_saturate, fixed_truncate);
        check(std_logic_vector(ru_ts_3_0) = "0001", "ts ufixed resize(1.5,3,0) got " & to_string(ru_ts_3_0));
        u_ts := "1111111";   -- 15.875
        -- ufixed 15.875 -> (3 downto -1) fixed_truncate/fixed_saturate: 11111 = 15.5
        ru_ts_3_m1 := resize(u_ts, 3, -1, fixed_saturate, fixed_truncate);
        check(std_logic_vector(ru_ts_3_m1) = "11111", "ts ufixed resize(15.875,3,-1) got " & to_string(ru_ts_3_m1));
        -- ufixed 15.875 -> (1 downto -1) fixed_truncate/fixed_saturate: 111 = 3.5
        ru_ts_1_m1 := resize(u_ts, 1, -1, fixed_saturate, fixed_truncate);
        check(std_logic_vector(ru_ts_1_m1) = "111", "ts ufixed resize(15.875,1,-1) got " & to_string(ru_ts_1_m1));
        u_ts := "0101100";   -- 5.5
        -- ufixed 5.5 -> (1 downto -1) fixed_truncate/fixed_saturate: 111 = 3.5
        ru_ts_1_m1 := resize(u_ts, 1, -1, fixed_saturate, fixed_truncate);
        check(std_logic_vector(ru_ts_1_m1) = "111", "ts ufixed resize(5.5,1,-1) got " & to_string(ru_ts_1_m1));
        u_ts := "0000001";   -- 0.125
        -- ufixed 0.125 -> (3 downto -1) fixed_truncate/fixed_saturate: 00000 = 0.0
        ru_ts_3_m1 := resize(u_ts, 3, -1, fixed_saturate, fixed_truncate);
        check(std_logic_vector(ru_ts_3_m1) = "00000", "ts ufixed resize(0.125,3,-1) got " & to_string(ru_ts_3_m1));
        u_ts := "0000100";   -- 0.5
        -- ufixed 0.5 -> (3 downto 0) fixed_truncate/fixed_saturate: 0000 = 0.0
        ru_ts_3_0 := resize(u_ts, 3, 0, fixed_saturate, fixed_truncate);
        check(std_logic_vector(ru_ts_3_0) = "0000", "ts ufixed resize(0.5,3,0) got " & to_string(ru_ts_3_0));
        s_ts := "0101100";   -- 5.5
        -- sfixed 5.5 -> (3 downto -1) fixed_truncate/fixed_saturate: 01011 = 5.5
        rs_ts_3_m1 := resize(s_ts, 3, -1, fixed_saturate, fixed_truncate);
        check(std_logic_vector(rs_ts_3_m1) = "01011", "ts sfixed resize(5.5,3,-1) got " & to_string(rs_ts_3_m1));
        s_ts := "1010100";   -- -5.5
        -- sfixed -5.5 -> (3 downto -1) fixed_truncate/fixed_saturate: 10101 = -5.5
        rs_ts_3_m1 := resize(s_ts, 3, -1, fixed_saturate, fixed_truncate);
        check(std_logic_vector(rs_ts_3_m1) = "10101", "ts sfixed resize(-5.5,3,-1) got " & to_string(rs_ts_3_m1));
        s_ts := "1111111";   -- -0.125
        -- sfixed -0.125 -> (3 downto -1) fixed_truncate/fixed_saturate: 11111 = -0.5
        rs_ts_3_m1 := resize(s_ts, 3, -1, fixed_saturate, fixed_truncate);
        check(std_logic_vector(rs_ts_3_m1) = "11111", "ts sfixed resize(-0.125,3,-1) got " & to_string(rs_ts_3_m1));
        s_ts := "0111111";   -- 7.875
        -- sfixed 7.875 -> (3 downto -1) fixed_truncate/fixed_saturate: 01111 = 7.5
        rs_ts_3_m1 := resize(s_ts, 3, -1, fixed_saturate, fixed_truncate);
        check(std_logic_vector(rs_ts_3_m1) = "01111", "ts sfixed resize(7.875,3,-1) got " & to_string(rs_ts_3_m1));
        -- sfixed 7.875 -> (2 downto 0) fixed_truncate/fixed_saturate: 011 = 3.0
        rs_ts_2_0 := resize(s_ts, 2, 0, fixed_saturate, fixed_truncate);
        check(std_logic_vector(rs_ts_2_0) = "011", "ts sfixed resize(7.875,2,0) got " & to_string(rs_ts_2_0));
        s_ts := "1000000";   -- -8.0
        -- sfixed -8.0 -> (2 downto 0) fixed_truncate/fixed_saturate: 100 = -4.0
        rs_ts_2_0 := resize(s_ts, 2, 0, fixed_saturate, fixed_truncate);
        check(std_logic_vector(rs_ts_2_0) = "100", "ts sfixed resize(-8.0,2,0) got " & to_string(rs_ts_2_0));
        s_ts := "1111100";   -- -0.5
        -- sfixed -0.5 -> (3 downto 0) fixed_truncate/fixed_saturate: 1111 = -1.0
        rs_ts_3_0 := resize(s_ts, 3, 0, fixed_saturate, fixed_truncate);
        check(std_logic_vector(rs_ts_3_0) = "1111", "ts sfixed resize(-0.5,3,0) got " & to_string(rs_ts_3_0));
        s_ts := "0000100";   -- 0.5
        -- sfixed 0.5 -> (3 downto 0) fixed_truncate/fixed_saturate: 0000 = 0.0
        rs_ts_3_0 := resize(s_ts, 3, 0, fixed_saturate, fixed_truncate);
        check(std_logic_vector(rs_ts_3_0) = "0000", "ts sfixed resize(0.5,3,0) got " & to_string(rs_ts_3_0));
        s_ts := "1010100";   -- -5.5
        -- sfixed -5.5 -> (1 downto -1) fixed_truncate/fixed_saturate: 100 = -2.0
        rs_ts_1_m1 := resize(s_ts, 1, -1, fixed_saturate, fixed_truncate);
        check(std_logic_vector(rs_ts_1_m1) = "100", "ts sfixed resize(-5.5,1,-1) got " & to_string(rs_ts_1_m1));
        -- === explicit arguments fixed_wrap, fixed_truncate: body resize :3330-3494 (parameters overflow_style, round_style)
        u_tw := "0101100";   -- 5.5
        -- ufixed 5.5 -> (3 downto -1) fixed_truncate/fixed_wrap: 01011 = 5.5
        ru_tw_3_m1 := resize(u_tw, 3, -1, fixed_wrap, fixed_truncate);
        check(std_logic_vector(ru_tw_3_m1) = "01011", "tw ufixed resize(5.5,3,-1) got " & to_string(ru_tw_3_m1));
        u_tw := "0001100";   -- 1.5
        -- ufixed 1.5 -> (3 downto -1) fixed_truncate/fixed_wrap: 00011 = 1.5
        ru_tw_3_m1 := resize(u_tw, 3, -1, fixed_wrap, fixed_truncate);
        check(std_logic_vector(ru_tw_3_m1) = "00011", "tw ufixed resize(1.5,3,-1) got " & to_string(ru_tw_3_m1));
        -- ufixed 1.5 -> (3 downto 0) fixed_truncate/fixed_wrap: 0001 = 1.0
        ru_tw_3_0 := resize(u_tw, 3, 0, fixed_wrap, fixed_truncate);
        check(std_logic_vector(ru_tw_3_0) = "0001", "tw ufixed resize(1.5,3,0) got " & to_string(ru_tw_3_0));
        u_tw := "1111111";   -- 15.875
        -- ufixed 15.875 -> (3 downto -1) fixed_truncate/fixed_wrap: 11111 = 15.5
        ru_tw_3_m1 := resize(u_tw, 3, -1, fixed_wrap, fixed_truncate);
        check(std_logic_vector(ru_tw_3_m1) = "11111", "tw ufixed resize(15.875,3,-1) got " & to_string(ru_tw_3_m1));
        -- ufixed 15.875 -> (1 downto -1) fixed_truncate/fixed_wrap: 111 = 3.5
        ru_tw_1_m1 := resize(u_tw, 1, -1, fixed_wrap, fixed_truncate);
        check(std_logic_vector(ru_tw_1_m1) = "111", "tw ufixed resize(15.875,1,-1) got " & to_string(ru_tw_1_m1));
        u_tw := "0101100";   -- 5.5
        -- ufixed 5.5 -> (1 downto -1) fixed_truncate/fixed_wrap: 011 = 1.5
        ru_tw_1_m1 := resize(u_tw, 1, -1, fixed_wrap, fixed_truncate);
        check(std_logic_vector(ru_tw_1_m1) = "011", "tw ufixed resize(5.5,1,-1) got " & to_string(ru_tw_1_m1));
        u_tw := "0000001";   -- 0.125
        -- ufixed 0.125 -> (3 downto -1) fixed_truncate/fixed_wrap: 00000 = 0.0
        ru_tw_3_m1 := resize(u_tw, 3, -1, fixed_wrap, fixed_truncate);
        check(std_logic_vector(ru_tw_3_m1) = "00000", "tw ufixed resize(0.125,3,-1) got " & to_string(ru_tw_3_m1));
        u_tw := "0000100";   -- 0.5
        -- ufixed 0.5 -> (3 downto 0) fixed_truncate/fixed_wrap: 0000 = 0.0
        ru_tw_3_0 := resize(u_tw, 3, 0, fixed_wrap, fixed_truncate);
        check(std_logic_vector(ru_tw_3_0) = "0000", "tw ufixed resize(0.5,3,0) got " & to_string(ru_tw_3_0));
        s_tw := "0101100";   -- 5.5
        -- sfixed 5.5 -> (3 downto -1) fixed_truncate/fixed_wrap: 01011 = 5.5
        rs_tw_3_m1 := resize(s_tw, 3, -1, fixed_wrap, fixed_truncate);
        check(std_logic_vector(rs_tw_3_m1) = "01011", "tw sfixed resize(5.5,3,-1) got " & to_string(rs_tw_3_m1));
        s_tw := "1010100";   -- -5.5
        -- sfixed -5.5 -> (3 downto -1) fixed_truncate/fixed_wrap: 10101 = -5.5
        rs_tw_3_m1 := resize(s_tw, 3, -1, fixed_wrap, fixed_truncate);
        check(std_logic_vector(rs_tw_3_m1) = "10101", "tw sfixed resize(-5.5,3,-1) got " & to_string(rs_tw_3_m1));
        s_tw := "1111111";   -- -0.125
        -- sfixed -0.125 -> (3 downto -1) fixed_truncate/fixed_wrap: 11111 = -0.5
        rs_tw_3_m1 := resize(s_tw, 3, -1, fixed_wrap, fixed_truncate);
        check(std_logic_vector(rs_tw_3_m1) = "11111", "tw sfixed resize(-0.125,3,-1) got " & to_string(rs_tw_3_m1));
        s_tw := "0111111";   -- 7.875
        -- sfixed 7.875 -> (3 downto -1) fixed_truncate/fixed_wrap: 01111 = 7.5
        rs_tw_3_m1 := resize(s_tw, 3, -1, fixed_wrap, fixed_truncate);
        check(std_logic_vector(rs_tw_3_m1) = "01111", "tw sfixed resize(7.875,3,-1) got " & to_string(rs_tw_3_m1));
        -- sfixed 7.875 -> (2 downto 0) fixed_truncate/fixed_wrap: 111 = -1.0
        rs_tw_2_0 := resize(s_tw, 2, 0, fixed_wrap, fixed_truncate);
        check(std_logic_vector(rs_tw_2_0) = "111", "tw sfixed resize(7.875,2,0) got " & to_string(rs_tw_2_0));
        s_tw := "1000000";   -- -8.0
        -- sfixed -8.0 -> (2 downto 0) fixed_truncate/fixed_wrap: 000 = 0.0
        rs_tw_2_0 := resize(s_tw, 2, 0, fixed_wrap, fixed_truncate);
        check(std_logic_vector(rs_tw_2_0) = "000", "tw sfixed resize(-8.0,2,0) got " & to_string(rs_tw_2_0));
        s_tw := "1111100";   -- -0.5
        -- sfixed -0.5 -> (3 downto 0) fixed_truncate/fixed_wrap: 1111 = -1.0
        rs_tw_3_0 := resize(s_tw, 3, 0, fixed_wrap, fixed_truncate);
        check(std_logic_vector(rs_tw_3_0) = "1111", "tw sfixed resize(-0.5,3,0) got " & to_string(rs_tw_3_0));
        s_tw := "0000100";   -- 0.5
        -- sfixed 0.5 -> (3 downto 0) fixed_truncate/fixed_wrap: 0000 = 0.0
        rs_tw_3_0 := resize(s_tw, 3, 0, fixed_wrap, fixed_truncate);
        check(std_logic_vector(rs_tw_3_0) = "0000", "tw sfixed resize(0.5,3,0) got " & to_string(rs_tw_3_0));
        s_tw := "1010100";   -- -5.5
        -- sfixed -5.5 -> (1 downto -1) fixed_truncate/fixed_wrap: 101 = -1.5
        rs_tw_1_m1 := resize(s_tw, 1, -1, fixed_wrap, fixed_truncate);
        check(std_logic_vector(rs_tw_1_m1) = "101", "tw sfixed resize(-5.5,1,-1) got " & to_string(rs_tw_1_m1));
        if ok then report "PASS"; end if;
        wait;
    end process;
end architecture;
