-- fsim: top=e2_audit_float_16(t) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2019 G.5 float_generic_pkg (ieee.float_pkg, binary32): audit of
-- the trailing arguments round_style, guard, check_error and denormalize of
-- the native subprograms against the package body
-- (third_party/ieee-derived/2008/ieee/float_generic_pkg-body.vhdl, cited as
-- ":<line>"): add :806-870, multiply :982-986, divide :1240-1261, normalize :411-494 with
-- check_round :197-239 (round_nearest, round_inf, round_neginf, round_zero),
-- guard bits, check_error false (an all-ones exponent is a normal number,
-- Classfp :585) and denormalize false (no denormal results, :450-460).
library ieee;
use ieee.std_logic_1164.all;
use ieee.fixed_float_types.all;  -- round_nearest .. round_zero (12.4: not re-exported by float_pkg)
use ieee.float_pkg.all;

entity e2_audit_float_16 is
end entity e2_audit_float_16;

architecture t of e2_audit_float_16 is
begin
  process
    variable ok : boolean := true;
    variable x, y : float32;
    variable r    : real;
    variable i    : integer;

    procedure chk (constant tag  : in string;
                   constant got  : in float32;
                   constant want : in std_ulogic_vector(31 downto 0)) is
    begin
      assert std_ulogic_vector(got) = want
        report "float16: " & tag & " got " & to_hstring(std_ulogic_vector(got))
          & " want " & to_hstring(want) severity error;
      ok := ok and std_ulogic_vector(got) = want;
    end procedure chk;

    procedure chki (constant tag  : in string;
                    constant got  : in integer;
                    constant want : in integer) is
    begin
      assert got = want
        report "float16: " & tag & " got " & integer'image(got)
          & " want " & integer'image(want) severity error;
      ok := ok and got = want;
    end procedure chki;
  begin
    -- ---- add: 1.0 + 2**-24 is the tie between 3F800000 and 3F800001.
    -- Three guard bits: ufract = 2**26 + 4, remainder 100, sticky 0
    -- (:816-844, :411-494): nearest keeps the even 3F800000 (:197-239),
    -- round_inf rounds the positive value up (:197-239), round_neginf and
    -- round_zero truncate (:197-239).
    x := x"3F800000";
    y := x"33800000";
    chk("add nearest", add(x, y, round_style => round_nearest), x"3F800000");
    chk("add inf", add(x, y, round_style => round_inf), x"3F800001");
    chk("add neginf", add(x, y, round_style => round_neginf), x"3F800000");
    chk("add zero", add(x, y, round_style => round_zero), x"3F800000");
    -- the same for the negative pair: round_neginf rounds the magnitude up
    x := x"BF800000";
    y := x"B3800000";
    chk("add neg nearest", add(x, y, round_style => round_nearest), x"BF800000");
    chk("add neg inf", add(x, y, round_style => round_inf), x"BF800000");
    chk("add neg neginf", add(x, y, round_style => round_neginf), x"BF800001");
    chk("add neg zero", add(x, y, round_style => round_zero), x"BF800000");
    -- guard => 0: fractr = 2**23 shifted by 24 leaves 0, the sticky bit
    -- (smallfract, :841) is or-ed into the least significant bit (:844) and
    -- normalize with nguard 0 cannot round (:411-494): 2**23 + 1 -> 3F800001,
    -- whatever the round_style says
    x := x"3F800000";
    y := x"33800000";
    chk("add guard 0", add(x, y, guard => 0), x"3F800001");
    chk("add guard 0 zero", add(x, y, round_zero, 0), x"3F800001");
    -- ---- multiply: (1 + 2**-23)**2 = 1 + 2**-22 + 2**-46: sfract =
    -- 2**26 + 16, sticky 1, remainder 000 (:982-986): nearest and round_zero
    -- 3F800002, round_inf (sticky counts, :197-239) 3F800003
    x := x"3F800001";
    y := x"3F800001";
    chk("mul nearest", multiply(x, y, round_style => round_nearest), x"3F800002");
    chk("mul inf", multiply(x, y, round_style => round_inf), x"3F800003");
    chk("mul neginf", multiply(x, y, round_style => round_neginf), x"3F800002");
    chk("mul zero", multiply(x, y, round_style => round_zero), x"3F800002");
    x := x"BF800001";
    chk("mul neg nearest", multiply(x, y, round_style => round_nearest), x"BF800002");
    chk("mul neg inf", multiply(x, y, round_style => round_inf), x"BF800002");
    chk("mul neg neginf", multiply(x, y, round_style => round_neginf), x"BF800003");
    chk("mul neg zero", multiply(x, y, round_style => round_zero), x"BF800002");
    -- ---- divide: 1/3 = 0.0101..01|1010.. : nearest rounds up (the guard
    -- bits 101 and the sticky '1', :1240-1261), round_zero and round_neginf
    -- truncate, round_inf rounds up
    x := x"3F800000";
    y := x"40400000";
    chk("div nearest", divide(x, y, round_style => round_nearest), x"3EAAAAAB");
    chk("div inf", divide(x, y, round_style => round_inf), x"3EAAAAAB");
    chk("div neginf", divide(x, y, round_style => round_neginf), x"3EAAAAAA");
    chk("div zero", divide(x, y, round_style => round_zero), x"3EAAAAAA");
    -- ---- denormalize: 2**-100 * 2**-30 = 2**-130, rexpon -131 (:982)
    x := x"0D800000";
    y := x"30800000";
    chk("mul denormalize true", multiply(x, y), x"00080000");
    chk("mul denormalize true arg", multiply(x, y, denormalize => true), x"00080000");
    -- exp < -expon_base-1 without denormalize is a zero (:442-452)
    chk("mul denormalize false", multiply(x, y, denormalize => false), x"00000000");
    -- ---- check_error false: 7FC00000 is the normal number 1.5 * 2**128 and
    -- the product overflows to the infinity (:452); the default is a
    -- NaN operand and the quiet NaN of qnanfp
    x := x"7FC00000";
    y := x"3F800000";
    chk("mul nan check", multiply(x, y), x"7F800001");
    chk("mul nan no check", multiply(x, y, check_error => false), x"7F800000");
    -- +inf + -inf: with check_error false both are +-2**128, equal
    -- exponents, ufract 0 gives the sign '0' (:844-870) and a zero (:442)
    x := x"7F800000";
    y := x"FF800000";
    chk("add inf check", add(x, y), x"7F800001");
    chk("add inf no check", add(x, y, check_error => false), x"00000000");
    -- classfp with check_error false: an all-ones exponent is pos_normal
    x := x"7F800000";
    assert classfp(x) = pos_inf report "float16: classfp default" severity error;
    ok := ok and classfp(x) = pos_inf;
    assert classfp(x, false) = pos_normal
      report "float16: classfp no check" severity error;
    ok := ok and classfp(x, false) = pos_normal;
    -- ---- to_integer: round_style (:3155-3226, base < -1 :3189). 2.5: base 1, round bit 1,
    -- nothing below it -> nearest ties to even 2, round_inf (round bit and
    -- not sign) 3, round_neginf 2, round_zero 2
    x := x"40200000";
    chki("int 2.5 nearest", to_integer(x, round_nearest), 2);
    chki("int 2.5 inf", to_integer(x, round_inf), 3);
    chki("int 2.5 neginf", to_integer(x, round_neginf), 2);
    chki("int 2.5 zero", to_integer(x, round_zero), 2);
    x := x"C0200000";
    chki("int -2.5 nearest", to_integer(x, round_nearest), -2);
    chki("int -2.5 inf", to_integer(x, round_inf), -2);
    chki("int -2.5 neginf", to_integer(x, round_neginf), -3);
    chki("int -2.5 zero", to_integer(x, round_zero), -2);
    -- 2.7: round bit and bits below it set
    x := x"402CCCCD";
    chki("int 2.7 nearest", to_integer(x, round_nearest), 3);
    chki("int 2.7 inf", to_integer(x, round_inf), 3);
    chki("int 2.7 neginf", to_integer(x, round_neginf), 2);
    chki("int 2.7 zero", to_integer(x, round_zero), 2);
    -- 2.25: the round bit is 0, round_inf tests only that bit (:3211)
    x := x"40100000";
    chki("int 2.25 inf", to_integer(x, round_inf), 2);
    -- 0.5 (base -1, hidden bit is the round bit) and 0.3 (base < -1: 0)
    x := x"3F000000";
    chki("int 0.5 nearest", to_integer(x, round_nearest), 0);
    chki("int 0.5 inf", to_integer(x, round_inf), 1);
    chki("int 0.5 zero", to_integer(x, round_zero), 0);
    x := x"3E99999A";
    chki("int 0.3 inf", to_integer(x, round_inf), 0);
    -- ---- to_float (INTEGER): 2**24 + 1 is the tie between 4B800000 and
    -- 4B800001 (:2725)
    chk("int2f nearest", to_float(16777217, 8, 23, round_style => round_nearest), x"4B800000");
    chk("int2f inf", to_float(16777217, 8, 23, round_style => round_inf), x"4B800001");
    chk("int2f neginf", to_float(16777217, 8, 23, round_style => round_neginf), x"4B800000");
    chk("int2f zero", to_float(16777217, 8, 23, round_style => round_zero), x"4B800000");
    chk("int2f neg inf", to_float(-16777217, 8, 23, round_style => round_inf), x"CB800000");
    chk("int2f neg neginf", to_float(-16777217, 8, 23, round_style => round_neginf), x"CB800001");
    -- ---- to_float (REAL): 1 + 2**-24 is the tie between 3F800000 and
    -- 3F800001 (:2610-2640)
    r := 1.000000059604644775390625;
    chk("real2f nearest", to_float(r, 8, 23, round_style => round_nearest), x"3F800000");
    chk("real2f inf", to_float(r, 8, 23, round_style => round_inf), x"3F800001");
    chk("real2f neginf", to_float(r, 8, 23, round_style => round_neginf), x"3F800000");
    chk("real2f zero", to_float(r, 8, 23, round_style => round_zero), x"3F800000");
    r := -1.000000059604644775390625;
    chk("real2f neg inf", to_float(r, 8, 23, round_style => round_inf), x"BF800000");
    chk("real2f neg neginf", to_float(r, 8, 23, round_style => round_neginf), x"BF800001");
    -- denormalize: 1.5 * 2**-127 is the denormal 00600000 by default; with
    -- denormalize false test_boundary calls it normal (:142-190) and the
    -- exponent field 0 holds the fraction 0.5 (:2580-2640): 00400000
    r := 2.0 ** (-127);
    r := r * 1.5;
    chk("real2f denormal", to_float(r, 8, 23), x"00600000");
    chk("real2f denormalize false", to_float(r, 8, 23, denormalize => false), x"00400000");
    -- resize to the same size ignores every style argument (:2462-2480)
    x := x"3F800001";
    chk("resize zero", resize(x, 8, 23, round_style => round_zero), x"3F800001");
    if ok then
      report "PASS";
    end if;
    wait;
  end process;
end architecture t;
