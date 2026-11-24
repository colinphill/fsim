-- fsim: top=e3_float_local_instance(test) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- BD2 E3 W3: native IEEE.FLOAT_GENERIC_PKG operators called through LOCAL package
-- instances (IEEE 1076-2019 4.9) whose float_round_style, float_denormalize,
-- float_check_error and float_guard_bits differ from the defaults (the binary32
-- profile, float_exponent_width => 8 and float_fraction_width => 23, is the one the
-- native lowering implements). "+" and "*" call ADD and MULTIPLY whose trailing
-- formals default to the instance's generics, so each result differs between the
-- two instances. Expected values are derived from the package body
-- third_party/ieee-1076-2019/ieee/float_generic_pkg-body.vhdl (G.5); each check cites
-- the body lines of the algorithm it follows.
library ieee;
use ieee.std_logic_1164.all;
use ieee.fixed_float_types.all;

entity e3_float_local_instance is
end entity;

architecture test of e3_float_local_instance is
    package my_fx is new ieee.fixed_generic_pkg
        generic map (fixed_round_style => fixed_round,
            fixed_overflow_style => fixed_saturate,
            fixed_guard_bits => 3, no_warning => false);
    -- Truncating, no denormals, no error processing, 2 guard bits.
    package my_zero is new ieee.float_generic_pkg
        generic map (float_exponent_width => 8, float_fraction_width => 23,
            float_round_style => round_zero, float_denormalize => false,
            float_check_error => false, float_guard_bits => 2,
            no_warning => true, fixed_pkg => my_fx);
    -- The package defaults written out.
    package my_near is new ieee.float_generic_pkg
        generic map (float_exponent_width => 8, float_fraction_width => 23,
            float_round_style => round_nearest, float_denormalize => true,
            float_check_error => true, float_guard_bits => 3,
            no_warning => false, fixed_pkg => my_fx);
    -- The operators of each instance are directly visible, overloaded on its own FLOAT.
    use my_zero."+", my_zero."*";
    use my_near."+", my_near."*";
begin
    process
        variable ok : boolean := true;
        procedure check (cond : boolean; msg : string) is
        begin
            assert cond report msg severity error;
            if not cond then ok := false; end if;
        end procedure;
        -- 1.0 = 3F800000; 3 * 2**-25 = 33C00000 (0.75 ulp of 1.0);
        -- 2**-100 = 0D800000; 2**-40 = 2B800000.
        variable zone, zsmall, zp100, zp40, zsum, zprod : my_zero.float32;
        variable none, nsmall, np100, np40, nsum, nprod : my_near.float32;
    begin
        zone := x"3F800000";
        zsmall := x"33C00000";
        zp100 := x"0D800000";
        zp40 := x"2B800000";
        none := x"3F800000";
        nsmall := x"33C00000";
        np100 := x"0D800000";
        np40 := x"2B800000";

        -- my_zero: round_zero, no denormals, 2 guard bits.
        -- ADD (:705-875): the 0.75 ulp operand shifted right by 24 leaves the guard bits 11
        -- (:817-823); NORMALIZE (:393-476) calls CHECK_ROUND (:451-458; :179-221) with
        -- round_zero, which never rounds up (:216-217): the sum stays 1.0 = 3F800000.
        zsum := zone + zsmall;
        check(my_zero.to_slv(zsum) = x"3F800000", "zero 1.0 + 0.75ulp got "
            & to_string(my_zero.to_slv(zsum)));
        -- MULTIPLY (:876-982): 2**-100 * 2**-40 = 2**-140, below the smallest normal 2**-126;
        -- NORMALIZE with denormalize false returns zerofp (:425-433, :437-439) = 00000000.
        zprod := zp100 * zp40;
        check(my_zero.to_slv(zprod) = x"00000000", "zero 2**-100 * 2**-40 got "
            & to_string(my_zero.to_slv(zprod)));

        -- my_near: round_nearest, denormals, 3 guard bits.
        -- ADD: the guard bits are 110; CHECK_ROUND round_nearest (:194-207): the top bit is
        -- set and a further bit is set, so it rounds up: 1.0 + 1 ulp = 3F800001.
        nsum := none + nsmall;
        check(my_near.to_slv(nsum) = x"3F800001", "near 1.0 + 0.75ulp got "
            & to_string(my_near.to_slv(nsum)));
        -- MULTIPLY: NORMALIZE with denormalize true takes the denormal branch (:425-431,
        -- exp between -fraction_width-expon_base-1 and -expon_base-1), the exact product
        -- 2**-140 = 512 * 2**-149 has fraction field 000200 (sign 0, exponent 00): 00000200.
        nprod := np100 * np40;
        check(my_near.to_slv(nprod) = x"00000200", "near 2**-100 * 2**-40 got "
            & to_string(my_near.to_slv(nprod)));
        if ok then report "PASS"; end if;
        wait;
    end process;
end architecture;
