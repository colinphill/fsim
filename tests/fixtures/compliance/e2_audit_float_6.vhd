-- fsim: top=e2_audit_float_6(t) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2019 G.5 float_generic_pkg (ieee.float_pkg, binary32): audit of the
-- native relational operators and eq/ne/lt/le/gt/ge with run-time operands
-- against the package body (float_generic_pkg-body.vhdl, ":<line>"): eq :1834,
-- lt :1877, gt :1941, ne :2007, le :2028, ge :2049, Unordered :4888,
-- Classfp :585, mixed REAL/INTEGER overloads :3920-4085. Zeros compare equal,
-- -0 < +0 and +0 > -0 are false, any NaN/metavalue operand is unordered (all
-- relations false except "/=").
-- (part 2 of 3)
library ieee;
use ieee.std_logic_1164.all;
use ieee.float_pkg.all;

entity e2_audit_float_6 is
end entity e2_audit_float_6;

architecture t of e2_audit_float_6 is
begin
  process
    variable ok : boolean := true;
    variable x, y, z, m : float32;
    variable r  : real;
    variable i  : integer;
    variable bl : boolean;
    variable u  : std_ulogic;
    variable b  : std_ulogic_vector(31 downto 0);
  begin
    -- 1 > -0
    -- signs differ: '0' < '1' true
    x := x"3F800000";
    y := x"80000000";
    bl := x > y;
    assert bl = true report "float6: 1 > -0 got " & boolean'image(bl) severity error;
    ok := ok and bl = true;
    -- -0 > -1
    -- both negative: expl 0 < expr 127 (:1984)
    x := x"80000000";
    y := x"BF800000";
    bl := x > y;
    assert bl = true report "float6: -0 > -1 got " & boolean'image(bl) severity error;
    ok := ok and bl = true;
    -- NaN > NaN
    -- unordered
    x := x"7FC00000";
    y := x"7FC00000";
    bl := x > y;
    assert bl = false report "float6: NaN > NaN got " & boolean'image(bl) severity error;
    ok := ok and bl = false;
    -- 1 > qNaN
    -- unordered
    x := x"3F800000";
    y := x"7F800001";
    bl := x > y;
    assert bl = false report "float6: 1 > qNaN got " & boolean'image(bl) severity error;
    ok := ok and bl = false;
    -- inf > max
    -- exponent FF > FE
    x := x"7F800000";
    y := x"7F7FFFFF";
    bl := x > y;
    assert bl = true report "float6: inf > max got " & boolean'image(bl) severity error;
    ok := ok and bl = true;
    -- -max > -inf
    -- both negative: expl FE < FF
    x := x"FF7FFFFF";
    y := x"FF800000";
    bl := x > y;
    assert bl = true report "float6: -max > -inf got " & boolean'image(bl) severity error;
    ok := ok and bl = true;
    -- 1.5 > 1.25
    -- fraction larger
    x := x"3FC00000";
    y := x"3FA00000";
    bl := x > y;
    assert bl = true report "float6: 1.5 > 1.25 got " & boolean'image(bl) severity error;
    ok := ok and bl = true;
    -- -1.5 > -1.25
    -- negative: fractl < fractr false
    x := x"BFC00000";
    y := x"BFA00000";
    bl := x > y;
    assert bl = false report "float6: -1.5 > -1.25 got " & boolean'image(bl) severity error;
    ok := ok and bl = false;
    -- mind > +0
    -- exponents equal (0), fractl 1 > fractr 0
    x := x"00000001";
    y := x"00000000";
    bl := x > y;
    assert bl = true report "float6: mind > +0 got " & boolean'image(bl) severity error;
    ok := ok and bl = true;
    -- ==== less or equal le :2028-2047 (not gt and not unordered) ====
    -- 1 <= 1
    -- not gt
    x := x"3F800000";
    y := x"3F800000";
    bl := x <= y;
    assert bl = true report "float6: 1 <= 1 got " & boolean'image(bl) severity error;
    ok := ok and bl = true;
    -- 1 <= 2
    -- not gt
    x := x"3F800000";
    y := x"40000000";
    bl := x <= y;
    assert bl = true report "float6: 1 <= 2 got " & boolean'image(bl) severity error;
    ok := ok and bl = true;
    -- 2 <= 1
    -- gt
    x := x"40000000";
    y := x"3F800000";
    bl := x <= y;
    assert bl = false report "float6: 2 <= 1 got " & boolean'image(bl) severity error;
    ok := ok and bl = false;
    -- +0 <= -0
    -- gt(+0,-0) false -> true
    x := x"00000000";
    y := x"80000000";
    bl := x <= y;
    assert bl = true report "float6: +0 <= -0 got " & boolean'image(bl) severity error;
    ok := ok and bl = true;
    -- -0 <= +0
    -- gt(-0,+0) false -> true
    x := x"80000000";
    y := x"00000000";
    bl := x <= y;
    assert bl = true report "float6: -0 <= +0 got " & boolean'image(bl) severity error;
    ok := ok and bl = true;
    -- NaN <= 1
    -- unordered
    x := x"7FC00000";
    y := x"3F800000";
    bl := x <= y;
    assert bl = false report "float6: NaN <= 1 got " & boolean'image(bl) severity error;
    ok := ok and bl = false;
    -- 1 <= NaN
    -- unordered
    x := x"3F800000";
    y := x"7FC00000";
    bl := x <= y;
    assert bl = false report "float6: 1 <= NaN got " & boolean'image(bl) severity error;
    ok := ok and bl = false;
    -- inf <= inf
    -- not gt
    x := x"7F800000";
    y := x"7F800000";
    bl := x <= y;
    assert bl = true report "float6: inf <= inf got " & boolean'image(bl) severity error;
    ok := ok and bl = true;
    -- ==== greater or equal ge :2049-2068 (not lt and not unordered) ====
    -- 1 >= 1
    -- not lt
    x := x"3F800000";
    y := x"3F800000";
    bl := x >= y;
    assert bl = true report "float6: 1 >= 1 got " & boolean'image(bl) severity error;
    ok := ok and bl = true;
    -- 2 >= 1
    -- not lt
    x := x"40000000";
    y := x"3F800000";
    bl := x >= y;
    assert bl = true report "float6: 2 >= 1 got " & boolean'image(bl) severity error;
    ok := ok and bl = true;
    -- 1 >= 2
    -- lt
    x := x"3F800000";
    y := x"40000000";
    bl := x >= y;
    assert bl = false report "float6: 1 >= 2 got " & boolean'image(bl) severity error;
    ok := ok and bl = false;
    -- +0 >= -0
    -- lt(+0,-0) false -> true
    x := x"00000000";
    y := x"80000000";
    bl := x >= y;
    assert bl = true report "float6: +0 >= -0 got " & boolean'image(bl) severity error;
    ok := ok and bl = true;
    -- -0 >= +0
    -- lt(-0,+0) false -> true
    x := x"80000000";
    y := x"00000000";
    bl := x >= y;
    assert bl = true report "float6: -0 >= +0 got " & boolean'image(bl) severity error;
    ok := ok and bl = true;
    -- NaN >= NaN
    -- unordered
    x := x"7FC00000";
    y := x"7FC00000";
    bl := x >= y;
    assert bl = false report "float6: NaN >= NaN got " & boolean'image(bl) severity error;
    ok := ok and bl = false;
    -- -inf >= inf
    -- lt
    x := x"FF800000";
    y := x"7F800000";
    bl := x >= y;
    assert bl = false report "float6: -inf >= inf got " & boolean'image(bl) severity error;
    ok := ok and bl = false;
    -- inf >= NaN
    -- unordered
    x := x"7F800000";
    y := x"7FC00000";
    bl := x >= y;
    assert bl = false report "float6: inf >= NaN got " & boolean'image(bl) severity error;
    ok := ok and bl = false;
    -- ==== function forms eq/ne/lt/le/gt/ge (same bodies, default check_error/denormalize) ====
    -- 3 = 3 (function)
    -- function form of the operator (:2315-2343 call eq/ne/lt/le/gt/ge)
    x := x"40400000";
    y := x"40400000";
    bl := eq(x, y);
    assert bl = true report "float6: 3 = 3 (function) got " & boolean'image(bl) severity error;
    ok := ok and bl = true;
    -- 3 /= 3 (function)
    -- function form of the operator (:2315-2343 call eq/ne/lt/le/gt/ge)
    x := x"40400000";
    y := x"40400000";
    bl := ne(x, y);
    assert bl = false report "float6: 3 /= 3 (function) got " & boolean'image(bl) severity error;
    ok := ok and bl = false;
    -- 2 < 3 (function)
    -- function form of the operator (:2315-2343 call eq/ne/lt/le/gt/ge)
    x := x"40000000";
    y := x"40400000";
    bl := lt(x, y);
    assert bl = true report "float6: 2 < 3 (function) got " & boolean'image(bl) severity error;
    ok := ok and bl = true;
    -- 3 <= 2 (function)
    -- function form of the operator (:2315-2343 call eq/ne/lt/le/gt/ge)
    x := x"40400000";
    y := x"40000000";
    bl := le(x, y);
    assert bl = false report "float6: 3 <= 2 (function) got " & boolean'image(bl) severity error;
    ok := ok and bl = false;
    -- 3 > 2 (function)
    -- function form of the operator (:2315-2343 call eq/ne/lt/le/gt/ge)
    x := x"40400000";
    y := x"40000000";
    bl := gt(x, y);
    assert bl = true report "float6: 3 > 2 (function) got " & boolean'image(bl) severity error;
    ok := ok and bl = true;
    -- 2 >= 3 (function)
    -- function form of the operator (:2315-2343 call eq/ne/lt/le/gt/ge)
    x := x"40000000";
    y := x"40400000";
    bl := ge(x, y);
    assert bl = false report "float6: 2 >= 3 (function) got " & boolean'image(bl) severity error;
    ok := ok and bl = false;
    -- NaN = NaN (function)
    -- function form of the operator (:2315-2343 call eq/ne/lt/le/gt/ge)
    x := x"7FC00000";
    y := x"7FC00000";
    bl := eq(x, y);
    assert bl = false report "float6: NaN = NaN (function) got " & boolean'image(bl) severity error;
    ok := ok and bl = false;
    -- NaN /= NaN (function)
    -- function form of the operator (:2315-2343 call eq/ne/lt/le/gt/ge)
    x := x"7FC00000";
    y := x"7FC00000";
    bl := ne(x, y);
    assert bl = true report "float6: NaN /= NaN (function) got " & boolean'image(bl) severity error;
    ok := ok and bl = true;
    -- -0 < +0 (function)
    -- function form of the operator (:2315-2343 call eq/ne/lt/le/gt/ge)
    x := x"80000000";
    y := x"00000000";
    bl := lt(x, y);
    assert bl = false report "float6: -0 < +0 (function) got " & boolean'image(bl) severity error;
    ok := ok and bl = false;
    -- -0 <= +0 (function)
    -- function form of the operator (:2315-2343 call eq/ne/lt/le/gt/ge)
    x := x"80000000";
    y := x"00000000";
    bl := le(x, y);
    assert bl = true report "float6: -0 <= +0 (function) got " & boolean'image(bl) severity error;
    ok := ok and bl = true;
    -- ==== mixed FLOAT/REAL and FLOAT/INTEGER operators :3920-4085 (compare eq/ne/lt/le/gt/ge(l, to_float(r, l'high, -l'low))) ====
    -- x = 3.0 for all of these
    -- x = 3.0
    -- eq(x, 3.0) :3920
    x := x"40400000";
    bl := x = 3.0;
    assert bl = true report "float6: x = 3.0 got " & boolean'image(bl) severity error;
    ok := ok and bl = true;
    -- x /= 3.0
    -- ne :3927
    x := x"40400000";
    bl := x /= 3.0;
    assert bl = false report "float6: x /= 3.0 got " & boolean'image(bl) severity error;
    ok := ok and bl = false;
    -- x < 3
    -- lt(x, 3) :4039
    x := x"40400000";
    bl := x < 3;
    assert bl = false report "float6: x < 3 got " & boolean'image(bl) severity error;
    ok := ok and bl = false;
    -- x <= 3
    -- le :4025
    x := x"40400000";
    bl := x <= 3;
    assert bl = true report "float6: x <= 3 got " & boolean'image(bl) severity error;
    ok := ok and bl = true;
    -- x > 2.5
    -- gt(x, 2.5) :3948
    x := x"40400000";
    bl := x > 2.5;
    assert bl = true report "float6: x > 2.5 got " & boolean'image(bl) severity error;
    ok := ok and bl = true;
    -- x >= 3.5
    -- ge :3934
    x := x"40400000";
    bl := x >= 3.5;
    assert bl = false report "float6: x >= 3.5 got " & boolean'image(bl) severity error;
    ok := ok and bl = false;
    -- 3 = x
    -- eq(3, x) :4046
    x := x"40400000";
    bl := 3 = x;
    assert bl = true report "float6: 3 = x got " & boolean'image(bl) severity error;
    ok := ok and bl = true;
    -- 2 < x
    -- lt(2, x) :4081
    x := x"40400000";
    bl := 2 < x;
    assert bl = true report "float6: 2 < x got " & boolean'image(bl) severity error;
    ok := ok and bl = true;
    -- 4 <= x
    -- le :4067
    x := x"40400000";
    bl := 4 <= x;
    assert bl = false report "float6: 4 <= x got " & boolean'image(bl) severity error;
    ok := ok and bl = false;
    -- 2.5 >= x
    -- ge(2.5, x) :3976
    x := x"40400000";
    bl := 2.5 >= x;
    assert bl = false report "float6: 2.5 >= x got " & boolean'image(bl) severity error;
    ok := ok and bl = false;
    -- 3.0 /= x
    -- ne(3.0, x) :3969
    x := x"40400000";
    bl := 3.0 /= x;
    assert bl = false report "float6: 3.0 /= x got " & boolean'image(bl) severity error;
    ok := ok and bl = false;
    -- ==== metavalues: Classfp isx -> Unordered true -> all relations false, /= true (:4888-4902) ====
    -- meta X =
    -- 'X' in the left operand: unordered
    m := x"3F800000";
    m(-5) := 'X';
    y := x"3F800000";
    bl := m = y;
    assert bl = false report "float6: meta X = got " & boolean'image(bl) severity error;
    ok := ok and bl = false;
    if ok then
      report "PASS";
    end if;
    wait;
  end process;
end architecture t;
