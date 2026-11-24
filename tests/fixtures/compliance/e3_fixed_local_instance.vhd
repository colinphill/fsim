-- fsim: top=e3_fixed_local_instance(test) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- BD2 E3 W3: native IEEE.FIXED_GENERIC_PKG subprograms called through LOCAL package
-- instances (IEEE 1076-2019 4.9) whose generics differ from the defaults. The
-- instance's generics are the defaults of the trailing formals of RESIZE, TO_INTEGER,
-- TO_UFIXED, so each result below differs between the two instances.
-- Expected values are derived from the package body
-- third_party/ieee-1076-2019/ieee/fixed_generic_pkg-body.vhdl (G.4); each check cites
-- the body lines of the algorithm it follows.
library ieee;
use ieee.std_logic_1164.all;
use ieee.fixed_float_types.all;

entity e3_fixed_local_instance is
end entity;

architecture test of e3_fixed_local_instance is
    -- Truncating, wrapping, silent.
    package my_trunc is new ieee.fixed_generic_pkg
        generic map (fixed_round_style => fixed_truncate,
            fixed_overflow_style => fixed_wrap,
            fixed_guard_bits => 3, no_warning => true);
    -- Rounding, saturating (the package defaults written out).
    package my_near is new ieee.fixed_generic_pkg
        generic map (fixed_round_style => fixed_round,
            fixed_overflow_style => fixed_saturate,
            fixed_guard_bits => 3, no_warning => false);
begin
    process
        variable ok : boolean := true;
        procedure check (cond : boolean; msg : string) is
        begin
            assert cond report msg severity error;
            if not cond then ok := false; end if;
        end procedure;
        -- 5.75 = 0101.11, -2.25 = 1101.11, 9.5 = 1001.10, 5.5 = 00101.1
        variable ta : my_trunc.ufixed(3 downto -2) := "010111";
        variable ts : my_trunc.sfixed(3 downto -2) := "110111";
        variable tb : my_trunc.ufixed(3 downto -2) := "100110";
        variable tc : my_trunc.sfixed(4 downto -1) := "001011";
        variable tr1 : my_trunc.ufixed(3 downto 0);
        variable tr4 : my_trunc.ufixed(2 downto 0);
        variable tr5 : my_trunc.sfixed(2 downto 0);
        variable tr6 : my_trunc.ufixed(3 downto 0);
        variable tr7 : my_trunc.ufixed(3 downto 0);
        variable na : my_near.ufixed(3 downto -2) := "010111";
        variable ns : my_near.sfixed(3 downto -2) := "110111";
        variable nb : my_near.ufixed(3 downto -2) := "100110";
        variable nc : my_near.sfixed(4 downto -1) := "001011";
        variable nr1 : my_near.ufixed(3 downto 0);
        variable nr4 : my_near.ufixed(2 downto 0);
        variable nr5 : my_near.sfixed(2 downto 0);
        variable nr7 : my_near.ufixed(3 downto 0);
    begin
        -- my_trunc: fixed_truncate, fixed_wrap.
        -- RESIZE (ufixed) body :3312-3375: arghigh 3, arglow -2, left 3, right 0: the final
        -- branch (:3357-3363) copies invec(3 downto 0) = 0101 and sets needs_rounding only
        -- for fixed_round, so the result is 0101.
        tr1 := my_trunc.resize(ta, 3, 0);
        check(std_logic_vector(tr1) = "0101", "trunc resize 5.75 got " & my_trunc.to_string(tr1));
        -- TO_INTEGER (ufixed) :3157-3186 resizes to (4 downto 0) with the instance styles:
        -- 00101 = 5.
        check(my_trunc.to_integer(ta) = 5, "trunc to_integer 5.75 got "
            & integer'image(my_trunc.to_integer(ta)));
        -- TO_INTEGER (sfixed) :3188-3216; RESIZE (sfixed) :3377-3472, final branch
        -- (:3451-3462): result(3 downto 0) = 1101, no rounding, sign extension of bit 4:
        -- 11101 = -3.
        check(my_trunc.to_integer(ts) = -3, "trunc to_integer -2.25 got "
            & integer'image(my_trunc.to_integer(ts)));
        -- RESIZE (ufixed) to (2 downto 0) of 9.5: arghigh 3 > left 2 (:3341-3354); the style
        -- is fixed_wrap, so no saturation; result(2 downto 0) = invec(2 downto 0) = 001.
        tr4 := my_trunc.resize(tb, 2, 0);
        check(std_logic_vector(tr4) = "001", "trunc resize 9.5 wrap got " & my_trunc.to_string(tr4));
        -- RESIZE (sfixed) to (2 downto 0) of 5.5 (00101.1): arghigh 4 > left 2, sign 0,
        -- reduced = or(invec(3 downto 2)) = 1 (:3420-3426) but fixed_wrap does not saturate:
        -- right 0 > arglow -1: result = invec(2 downto 0) = 101, no rounding.
        tr5 := my_trunc.resize(tc, 2, 0);
        check(std_logic_vector(tr5) = "101", "trunc resize 5.5 wrap got " & my_trunc.to_string(tr5));
        -- TO_UFIXED (NATURAL) :2455-2500 of 20 = 10100 into 4 integer bits: the loop leaves
        -- argx = 1 /= 0 (:2482), fixed_wrap does not return saturate (:2487-2489), the 4 bits
        -- 0100 are resized unchanged: 0100.
        tr6 := my_trunc.to_ufixed(20, 3, 0);
        check(std_logic_vector(tr6) = "0100", "trunc to_ufixed 20 got " & my_trunc.to_string(tr6));
        -- TO_UFIXED (REAL) :2561-2617 of 2.8125 with 3 guard bits: Xresult = 0010.110
        -- (2 + 0.5 + 0.25, the remaining 0.0625 is lost); round_style fixed_truncate takes
        -- Xresult(3 downto 0) = 0010 (:2607-2614).
        tr7 := my_trunc.to_ufixed(2.8125, 3, 0);
        check(std_logic_vector(tr7) = "0010", "trunc to_ufixed 2.8125 got " & my_trunc.to_string(tr7));

        -- my_near: fixed_round, fixed_saturate.
        -- RESIZE (ufixed) :3357-3363 with needs_rounding; round_fixed (:191-221): the
        -- remainder 11 has its top bit set and a further 1, so rounds = true, round_up of
        -- 0101 is 0110.
        nr1 := my_near.resize(na, 3, 0);
        check(std_logic_vector(nr1) = "0110", "near resize 5.75 got " & my_near.to_string(nr1));
        -- TO_INTEGER (ufixed): resize to (4 downto 0), 00110 = 6.
        check(my_near.to_integer(na) = 6, "near to_integer 5.75 got "
            & integer'image(my_near.to_integer(na)));
        -- TO_INTEGER (sfixed): result 11101 then round_fixed (sfixed, :224-260): remainder
        -- 11 rounds (arg(low) = 1), round_up gives 11110 = -2.
        check(my_near.to_integer(ns) = -2, "near to_integer -2.25 got "
            & integer'image(my_near.to_integer(ns)));
        -- RESIZE (ufixed) 9.5 to (2 downto 0): fixed_saturate and or(invec(3 downto 3)) = 1
        -- (:3341-3346) give saturate (2, 0) = 111.
        nr4 := my_near.resize(nb, 2, 0);
        check(std_logic_vector(nr4) = "111", "near resize 9.5 saturate got " & my_near.to_string(nr4));
        -- RESIZE (sfixed) 5.5 to (2 downto 0): saturate positive (:3420-3426) = 011.
        nr5 := my_near.resize(nc, 2, 0);
        check(std_logic_vector(nr5) = "011", "near resize 5.5 saturate got " & my_near.to_string(nr5));
        -- TO_UFIXED (REAL) 2.8125: Xresult = 0010.110, guard_bits > 0 and fixed_round:
        -- round_fixed (0010, remainder 110) rounds (top bit set, a further 1): 0011.
        nr7 := my_near.to_ufixed(2.8125, 3, 0);
        check(std_logic_vector(nr7) = "0011", "near to_ufixed 2.8125 got " & my_near.to_string(nr7));
        if ok then report "PASS"; end if;
        wait;
    end process;
end architecture;
