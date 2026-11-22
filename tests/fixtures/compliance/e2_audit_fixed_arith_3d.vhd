-- fsim: top=e2_audit_fixed_arith_3d(test) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- BD2 E2 D-a2 audit of IEEE.FIXED_GENERIC_PKG (TO_REAL and TO_INTEGER (ufixed/sfixed), rounding, saturation, metavalue and 'H'/'L' bits).
-- Expected values are derived from the package body
-- third_party/ieee-derived/2008/ieee/fixed_generic_pkg-body.vhdl (IEEE 1076-2019 G.4);
-- each check's comment cites the body lines of the algorithm and the derivation.
-- The body is the formal definition: a native value that differs from it is a bug.
library ieee;
use ieee.std_logic_1164.all;
use ieee.numeric_std.all;
use ieee.fixed_float_types.all;
use ieee.fixed_pkg.all;
entity e2_audit_fixed_arith_3d is
end entity;

architecture test of e2_audit_fixed_arith_3d is

begin
    process
        variable ok : boolean := true;
        procedure check (cond : boolean; msg : string) is
        begin
            assert cond report msg severity error;
            if not cond then ok := false; end if;
        end procedure;
        variable v0 : ufixed(3 downto -2);
        variable v1 : ufixed(3 downto -2);
        variable v2 : ufixed(3 downto -2);
        variable v3 : ufixed(3 downto -2);
        variable v4 : sfixed(3 downto -2);
        variable v5 : sfixed(3 downto -2);
        variable v6 : sfixed(3 downto -2);
        variable v7 : sfixed(3 downto -2);
        variable v8 : sfixed(3 downto -2);
        variable v9 : sfixed(3 downto -2);
        variable v10 : ufixed(-1 downto -3);
        variable v11 : ufixed(-1 downto -3);
        variable v12 : ufixed(-1 downto -3);
        variable v13 : sfixed(-1 downto -3);
        variable v14 : sfixed(-1 downto -3);
        variable v15 : sfixed(-1 downto -3);
        variable v16 : ufixed(-2 downto -4);
        variable v17 : ufixed(0 downto -3);
        variable v18 : sfixed(0 downto -3);
        variable v19 : ufixed(3 downto -2);
        variable v20 : ufixed(3 downto -2);
        variable v21 : ufixed(3 downto -2);
        variable hl1 : ufixed(3 downto -2);
        variable hl2 : sfixed(3 downto -2);
        variable hx : ufixed(3 downto -2);
        variable hxs : sfixed(3 downto -2);
    begin
        v0 := "010110";
        -- to_real(v0): body :3115-3173 sum of 2**i over set bits = 5.5
        check(to_real(v0) = 5.5, "to_real(v0) got " & real'image(to_real(v0)));
        -- to_integer(v0): body :3175-: left=3 resize to (left+1 downto 0), default round_nearest/saturate = 6
        check(to_integer(v0) = 6, "to_integer(v0) got " & integer'image(to_integer(v0)));
        v1 := "000001";
        -- to_real(v1): body :3115-3173 sum of 2**i over set bits = 0.25
        check(to_real(v1) = 0.25, "to_real(v1) got " & real'image(to_real(v1)));
        -- to_integer(v1): body :3175-: left=3 resize to (left+1 downto 0), default round_nearest/saturate = 0
        check(to_integer(v1) = 0, "to_integer(v1) got " & integer'image(to_integer(v1)));
        v2 := "111111";
        -- to_real(v2): body :3115-3173 sum of 2**i over set bits = 15.75
        check(to_real(v2) = 15.75, "to_real(v2) got " & real'image(to_real(v2)));
        -- to_integer(v2): body :3175-: left=3 resize to (left+1 downto 0), default round_nearest/saturate = 16
        check(to_integer(v2) = 16, "to_integer(v2) got " & integer'image(to_integer(v2)));
        v3 := "000000";
        -- to_real(v3): body :3115-3173 sum of 2**i over set bits = 0.0
        check(to_real(v3) = 0.0, "to_real(v3) got " & real'image(to_real(v3)));
        -- to_integer(v3): body :3175-: left=3 resize to (left+1 downto 0), default round_nearest/saturate = 0
        check(to_integer(v3) = 0, "to_integer(v3) got " & integer'image(to_integer(v3)));
        v4 := "101010";
        -- to_real(v4): body :3115-3173 sum of 2**i over set bits = -5.5
        check(to_real(v4) = -5.5, "to_real(v4) got " & real'image(to_real(v4)));
        -- to_integer(v4): body :3206-: left=3 resize to (left+1 downto 0), default round_nearest/saturate = -6
        check(to_integer(v4) = -6, "to_integer(v4) got " & integer'image(to_integer(v4)));
        v5 := "101110";
        -- to_real(v5): body :3115-3173 sum of 2**i over set bits = -4.5
        check(to_real(v5) = -4.5, "to_real(v5) got " & real'image(to_real(v5)));
        -- to_integer(v5): body :3206-: left=3 resize to (left+1 downto 0), default round_nearest/saturate = -4
        check(to_integer(v5) = -4, "to_integer(v5) got " & integer'image(to_integer(v5)));
        v6 := "111111";
        -- to_real(v6): body :3115-3173 sum of 2**i over set bits = -0.25
        check(to_real(v6) = -0.25, "to_real(v6) got " & real'image(to_real(v6)));
        -- to_integer(v6): body :3206-: left=3 resize to (left+1 downto 0), default round_nearest/saturate = 0
        check(to_integer(v6) = 0, "to_integer(v6) got " & integer'image(to_integer(v6)));
        v7 := "100000";
        -- to_real(v7): body :3115-3173 sum of 2**i over set bits = -8.0
        check(to_real(v7) = -8.0, "to_real(v7) got " & real'image(to_real(v7)));
        -- to_integer(v7): body :3206-: left=3 resize to (left+1 downto 0), default round_nearest/saturate = -8
        check(to_integer(v7) = -8, "to_integer(v7) got " & integer'image(to_integer(v7)));
        v8 := "011111";
        -- to_real(v8): body :3115-3173 sum of 2**i over set bits = 7.75
        check(to_real(v8) = 7.75, "to_real(v8) got " & real'image(to_real(v8)));
        -- to_integer(v8): body :3206-: left=3 resize to (left+1 downto 0), default round_nearest/saturate = 8
        check(to_integer(v8) = 8, "to_integer(v8) got " & integer'image(to_integer(v8)));
        v9 := "110101";
        -- to_real(v9): body :3115-3173 sum of 2**i over set bits = -2.75
        check(to_real(v9) = -2.75, "to_real(v9) got " & real'image(to_real(v9)));
        -- to_integer(v9): body :3206-: left=3 resize to (left+1 downto 0), default round_nearest/saturate = -3
        check(to_integer(v9) = -3, "to_integer(v9) got " & integer'image(to_integer(v9)));
        v10 := "110";
        -- to_real(v10): body :3115-3173 sum of 2**i over set bits = 0.75
        check(to_real(v10) = 0.75, "to_real(v10) got " & real'image(to_real(v10)));
        -- to_integer(v10): body :3175-: left=-1 resize to (left+1 downto 0), default round_nearest/saturate = 1
        check(to_integer(v10) = 1, "to_integer(v10) got " & integer'image(to_integer(v10)));
        v11 := "100";
        -- to_real(v11): body :3115-3173 sum of 2**i over set bits = 0.5
        check(to_real(v11) = 0.5, "to_real(v11) got " & real'image(to_real(v11)));
        -- to_integer(v11): body :3175-: left=-1 resize to (left+1 downto 0), default round_nearest/saturate = 0
        check(to_integer(v11) = 0, "to_integer(v11) got " & integer'image(to_integer(v11)));
        v12 := "111";
        -- to_real(v12): body :3115-3173 sum of 2**i over set bits = 0.875
        check(to_real(v12) = 0.875, "to_real(v12) got " & real'image(to_real(v12)));
        -- to_integer(v12): body :3175-: left=-1 resize to (left+1 downto 0), default round_nearest/saturate = 1
        check(to_integer(v12) = 1, "to_integer(v12) got " & integer'image(to_integer(v12)));
        v13 := "100";
        -- to_real(v13): body :3115-3173 sum of 2**i over set bits = -0.5
        check(to_real(v13) = -0.5, "to_real(v13) got " & real'image(to_real(v13)));
        -- to_integer(v13): body :3206-: left=-1 resize to (left+1 downto 0), default round_nearest/saturate = 0
        check(to_integer(v13) = 0, "to_integer(v13) got " & integer'image(to_integer(v13)));
        v14 := "110";
        -- to_real(v14): body :3115-3173 sum of 2**i over set bits = -0.25
        check(to_real(v14) = -0.25, "to_real(v14) got " & real'image(to_real(v14)));
        -- to_integer(v14): body :3206-: left=-1 resize to (left+1 downto 0), default round_nearest/saturate = 0
        check(to_integer(v14) = 0, "to_integer(v14) got " & integer'image(to_integer(v14)));
        v15 := "111";
        -- to_real(v15): body :3115-3173 sum of 2**i over set bits = -0.125
        check(to_real(v15) = -0.125, "to_real(v15) got " & real'image(to_real(v15)));
        -- to_integer(v15): body :3206-: left=-1 resize to (left+1 downto 0), default round_nearest/saturate = 0
        check(to_integer(v15) = 0, "to_integer(v15) got " & integer'image(to_integer(v15)));
        v16 := "111";
        -- to_real(v16): body :3115-3173 sum of 2**i over set bits = 0.4375
        check(to_real(v16) = 0.4375, "to_real(v16) got " & real'image(to_real(v16)));
        -- to_integer(v16): body :3175-: left=-2 -> 0 when left < -1 = 0
        check(to_integer(v16) = 0, "to_integer(v16) got " & integer'image(to_integer(v16)));
        v17 := "1011";
        -- to_real(v17): body :3115-3173 sum of 2**i over set bits = 1.375
        check(to_real(v17) = 1.375, "to_real(v17) got " & real'image(to_real(v17)));
        -- to_integer(v17): body :3175-: left=0 resize to (left+1 downto 0), default round_nearest/saturate = 1
        check(to_integer(v17) = 1, "to_integer(v17) got " & integer'image(to_integer(v17)));
        v18 := "1011";
        -- to_real(v18): body :3115-3173 sum of 2**i over set bits = -0.625
        check(to_real(v18) = -0.625, "to_real(v18) got " & real'image(to_real(v18)));
        -- to_integer(v18): body :3206-: left=0 resize to (left+1 downto 0), default round_nearest/saturate = -1
        check(to_integer(v18) = -1, "to_integer(v18) got " & integer'image(to_integer(v18)));
        v19 := "001001";
        -- to_real(v19): body :3115-3173 sum of 2**i over set bits = 2.25
        check(to_real(v19) = 2.25, "to_real(v19) got " & real'image(to_real(v19)));
        -- to_integer(v19): body :3175-: left=3 resize to (left+1 downto 0), default round_nearest/saturate = 2
        check(to_integer(v19) = 2, "to_integer(v19) got " & integer'image(to_integer(v19)));
        v20 := "001010";
        -- to_real(v20): body :3115-3173 sum of 2**i over set bits = 2.5
        check(to_real(v20) = 2.5, "to_real(v20) got " & real'image(to_real(v20)));
        -- to_integer(v20): body :3175-: left=3 resize to (left+1 downto 0), default round_nearest/saturate = 2
        check(to_integer(v20) = 2, "to_integer(v20) got " & integer'image(to_integer(v20)));
        v21 := "001011";
        -- to_real(v21): body :3115-3173 sum of 2**i over set bits = 2.75
        check(to_real(v21) = 2.75, "to_real(v21) got " & real'image(to_real(v21)));
        -- to_integer(v21): body :3175-: left=3 resize to (left+1 downto 0), default round_nearest/saturate = 3
        check(to_integer(v21) = 3, "to_integer(v21) got " & integer'image(to_integer(v21)));
        hl1 := "01H0L1";
        -- to_real(hl1): body :3141 To_X01 maps 'H'->'1', 'L'->'0' (not metavalues), value 6.25
        check(to_real(hl1) = 6.25, "to_real(hl1) got " & real'image(to_real(hl1)));
        -- to_integer(hl1): body :3190 Is_X('H'/'L') = false; resize copies the bits; numeric_std to_integer maps 'H'/'L' through To_01 -> 6
        check(to_integer(hl1) = 6, "to_integer(hl1) got " & integer'image(to_integer(hl1)));
        hl2 := "11H0L1";
        -- to_real(hl2): body :3141 To_X01 maps 'H'->'1', 'L'->'0' (not metavalues), value -1.75
        check(to_real(hl2) = -1.75, "to_real(hl2) got " & real'image(to_real(hl2)));
        -- to_integer(hl2): body :3190 Is_X('H'/'L') = false; resize copies the bits; numeric_std to_integer maps 'H'/'L' through To_01 -> -2
        check(to_integer(hl2) = -2, "to_integer(hl2) got " & integer'image(to_integer(hl2)));
        hx := "01X010";
        -- to_real(hx): body :3124-3133 Is_X -> warning and return 0.0
        check(to_real(hx) = 0.0, "to_real(hx) got " & real'image(to_real(hx)));
        -- to_integer(hx): body :3190-3196 Is_X(arg) -> warning and return 0
        check(to_integer(hx) = 0, "to_integer(hx) got " & integer'image(to_integer(hx)));
        hxs := "0101Z0";
        -- to_real(hxs): body :3124-3133 Is_X -> warning and return 0.0
        check(to_real(hxs) = 0.0, "to_real(hxs) got " & real'image(to_real(hxs)));
        -- to_integer(hxs): body :3190-3196 Is_X(arg) -> warning and return 0
        check(to_integer(hxs) = 0, "to_integer(hxs) got " & integer'image(to_integer(hxs)));
        if ok then report "PASS"; end if;
        wait;
    end process;
end architecture;
