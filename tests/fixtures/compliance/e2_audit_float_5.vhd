-- fsim: top=e2_audit_float_5(t) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2019 G.5 float_generic_pkg (ieee.float_pkg, binary32): audit of the
-- native relational operators and eq/ne/lt/le/gt/ge with run-time operands
-- against the package body (float_generic_pkg-body.vhdl, ":<line>"): eq :1834,
-- lt :1877, gt :1941, ne :2007, le :2028, ge :2049, Unordered :4888,
-- Classfp :585, mixed REAL/INTEGER overloads :3920-4085. Zeros compare equal,
-- -0 < +0 and +0 > -0 are false, any NaN/metavalue operand is unordered (all
-- relations false except "/=").
-- (part 1 of 3)
library ieee;
use ieee.std_logic_1164.all;
use ieee.float_pkg.all;

entity e2_audit_float_5 is
end entity e2_audit_float_5;

architecture t of e2_audit_float_5 is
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
    -- ==== equality eq :1834-1875 ====
    -- 1 = 1
    -- equal bit patterns
    x := x"3F800000";
    y := x"3F800000";
    bl := x = y;
    assert bl = true report "float5: 1 = 1 got " & boolean'image(bl) severity error;
    ok := ok and bl = true;
    -- 1 = 2
    -- different
    x := x"3F800000";
    y := x"40000000";
    bl := x = y;
    assert bl = false report "float5: 1 = 2 got " & boolean'image(bl) severity error;
    ok := ok and bl = false;
    -- +0 = -0
    -- both zero classes -> is_equal true (:1854)
    x := x"00000000";
    y := x"80000000";
    bl := x = y;
    assert bl = true report "float5: +0 = -0 got " & boolean'image(bl) severity error;
    ok := ok and bl = true;
    -- -0 = +0
    -- -> true
    x := x"80000000";
    y := x"00000000";
    bl := x = y;
    assert bl = true report "float5: -0 = +0 got " & boolean'image(bl) severity error;
    ok := ok and bl = true;
    -- NaN = NaN
    -- Unordered true -> is_equal and not is_unordered = false (:1874)
    x := x"7FC00000";
    y := x"7FC00000";
    bl := x = y;
    assert bl = false report "float5: NaN = NaN got " & boolean'image(bl) severity error;
    ok := ok and bl = false;
    -- inf = inf
    -- equal resized patterns, ordered
    x := x"7F800000";
    y := x"7F800000";
    bl := x = y;
    assert bl = true report "float5: inf = inf got " & boolean'image(bl) severity error;
    ok := ok and bl = true;
    -- -inf = inf
    -- different sign
    x := x"FF800000";
    y := x"7F800000";
    bl := x = y;
    assert bl = false report "float5: -inf = inf got " & boolean'image(bl) severity error;
    ok := ok and bl = false;
    -- mind = mind
    -- denormals compare by pattern
    x := x"00000001";
    y := x"00000001";
    bl := x = y;
    assert bl = true report "float5: mind = mind got " & boolean'image(bl) severity error;
    ok := ok and bl = true;
    -- mind = +0
    -- denormal vs zero
    x := x"00000001";
    y := x"00000000";
    bl := x = y;
    assert bl = false report "float5: mind = +0 got " & boolean'image(bl) severity error;
    ok := ok and bl = false;
    -- qNaN = 1
    -- unordered
    x := x"7F800001";
    y := x"3F800000";
    bl := x = y;
    assert bl = false report "float5: qNaN = 1 got " & boolean'image(bl) severity error;
    ok := ok and bl = false;
    -- ==== inequality ne :2007-2026 ====
    -- 1 /= 2
    -- not equal
    x := x"3F800000";
    y := x"40000000";
    bl := x /= y;
    assert bl = true report "float5: 1 /= 2 got " & boolean'image(bl) severity error;
    ok := ok and bl = true;
    -- 1 /= 1
    -- equal
    x := x"3F800000";
    y := x"3F800000";
    bl := x /= y;
    assert bl = false report "float5: 1 /= 1 got " & boolean'image(bl) severity error;
    ok := ok and bl = false;
    -- +0 /= -0
    -- zeros equal
    x := x"00000000";
    y := x"80000000";
    bl := x /= y;
    assert bl = false report "float5: +0 /= -0 got " & boolean'image(bl) severity error;
    ok := ok and bl = false;
    -- NaN /= NaN
    -- not (is_equal and not unordered) = true (:2025)
    x := x"7FC00000";
    y := x"7FC00000";
    bl := x /= y;
    assert bl = true report "float5: NaN /= NaN got " & boolean'image(bl) severity error;
    ok := ok and bl = true;
    -- NaN /= 1
    -- unordered -> true
    x := x"7FC00000";
    y := x"3F800000";
    bl := x /= y;
    assert bl = true report "float5: NaN /= 1 got " & boolean'image(bl) severity error;
    ok := ok and bl = true;
    -- 1 /= qNaN
    -- unordered -> true
    x := x"3F800000";
    y := x"7F800001";
    bl := x /= y;
    assert bl = true report "float5: 1 /= qNaN got " & boolean'image(bl) severity error;
    ok := ok and bl = true;
    -- inf /= inf
    -- equal
    x := x"7F800000";
    y := x"7F800000";
    bl := x /= y;
    assert bl = false report "float5: inf /= inf got " & boolean'image(bl) severity error;
    ok := ok and bl = false;
    -- ==== less than lt :1877-1939 ====
    -- 1 < 2
    -- same sign, exponent field smaller (:1917)
    x := x"3F800000";
    y := x"40000000";
    bl := x < y;
    assert bl = true report "float5: 1 < 2 got " & boolean'image(bl) severity error;
    ok := ok and bl = true;
    -- 2 < 1
    -- exponent larger
    x := x"40000000";
    y := x"3F800000";
    bl := x < y;
    assert bl = false report "float5: 2 < 1 got " & boolean'image(bl) severity error;
    ok := ok and bl = false;
    -- -1 < 1
    -- signs differ: '1' > '0' (:1928)
    x := x"BF800000";
    y := x"3F800000";
    bl := x < y;
    assert bl = true report "float5: -1 < 1 got " & boolean'image(bl) severity error;
    ok := ok and bl = true;
    -- 1 < -1
    -- signs differ: '0' > '1' false
    x := x"3F800000";
    y := x"BF800000";
    bl := x < y;
    assert bl = false report "float5: 1 < -1 got " & boolean'image(bl) severity error;
    ok := ok and bl = false;
    -- -2 < -1
    -- both negative: expl > expr (:1919)
    x := x"C0000000";
    y := x"BF800000";
    bl := x < y;
    assert bl = true report "float5: -2 < -1 got " & boolean'image(bl) severity error;
    ok := ok and bl = true;
    -- -1 < -2
    -- both negative, expl < expr
    x := x"BF800000";
    y := x"C0000000";
    bl := x < y;
    assert bl = false report "float5: -1 < -2 got " & boolean'image(bl) severity error;
    ok := ok and bl = false;
    -- -0 < +0
    -- neg_zero and pos_zero -> false (:1926)
    x := x"80000000";
    y := x"00000000";
    bl := x < y;
    assert bl = false report "float5: -0 < +0 got " & boolean'image(bl) severity error;
    ok := ok and bl = false;
    -- +0 < -0
    -- '0' > '1' false
    x := x"00000000";
    y := x"80000000";
    bl := x < y;
    assert bl = false report "float5: +0 < -0 got " & boolean'image(bl) severity error;
    ok := ok and bl = false;
    -- -0 < 1
    -- signs differ and not (neg_zero,pos_zero): '1' > '0' true
    x := x"80000000";
    y := x"3F800000";
    bl := x < y;
    assert bl = true report "float5: -0 < 1 got " & boolean'image(bl) severity error;
    ok := ok and bl = true;
    -- -1 < +0
    -- signs differ: true
    x := x"BF800000";
    y := x"00000000";
    bl := x < y;
    assert bl = true report "float5: -1 < +0 got " & boolean'image(bl) severity error;
    ok := ok and bl = true;
    -- +0 < 1
    -- same sign, exponent 0 < 127
    x := x"00000000";
    y := x"3F800000";
    bl := x < y;
    assert bl = true report "float5: +0 < 1 got " & boolean'image(bl) severity error;
    ok := ok and bl = true;
    -- +0 < -1
    -- signs differ
    x := x"00000000";
    y := x"BF800000";
    bl := x < y;
    assert bl = false report "float5: +0 < -1 got " & boolean'image(bl) severity error;
    ok := ok and bl = false;
    -- mind < minn
    -- exponent field 0 < 1
    x := x"00000001";
    y := x"00800000";
    bl := x < y;
    assert bl = true report "float5: mind < minn got " & boolean'image(bl) severity error;
    ok := ok and bl = true;
    -- minn < mind
    -- exponent larger
    x := x"00800000";
    y := x"00000001";
    bl := x < y;
    assert bl = false report "float5: minn < mind got " & boolean'image(bl) severity error;
    ok := ok and bl = false;
    -- max < inf
    -- exponent FE < FF
    x := x"7F7FFFFF";
    y := x"7F800000";
    bl := x < y;
    assert bl = true report "float5: max < inf got " & boolean'image(bl) severity error;
    ok := ok and bl = true;
    -- -inf < -max
    -- both negative: expl FF > FE
    x := x"FF800000";
    y := x"FF7FFFFF";
    bl := x < y;
    assert bl = true report "float5: -inf < -max got " & boolean'image(bl) severity error;
    ok := ok and bl = true;
    -- inf < inf
    -- equal
    x := x"7F800000";
    y := x"7F800000";
    bl := x < y;
    assert bl = false report "float5: inf < inf got " & boolean'image(bl) severity error;
    ok := ok and bl = false;
    -- NaN < 1
    -- unordered
    x := x"7FC00000";
    y := x"3F800000";
    bl := x < y;
    assert bl = false report "float5: NaN < 1 got " & boolean'image(bl) severity error;
    ok := ok and bl = false;
    -- 1 < NaN
    -- unordered
    x := x"3F800000";
    y := x"7FC00000";
    bl := x < y;
    assert bl = false report "float5: 1 < NaN got " & boolean'image(bl) severity error;
    ok := ok and bl = false;
    -- 1.25 < 1.5
    -- equal exponents, fraction 200000 < 400000 (:1911)
    x := x"3FA00000";
    y := x"3FC00000";
    bl := x < y;
    assert bl = true report "float5: 1.25 < 1.5 got " & boolean'image(bl) severity error;
    ok := ok and bl = true;
    -- 1.5 < 1.25
    -- fraction larger
    x := x"3FC00000";
    y := x"3FA00000";
    bl := x < y;
    assert bl = false report "float5: 1.5 < 1.25 got " & boolean'image(bl) severity error;
    ok := ok and bl = false;
    -- -1.25 < -1.5
    -- negative: fractl > fractr is false (:1913)
    x := x"BFA00000";
    y := x"BFC00000";
    bl := x < y;
    assert bl = false report "float5: -1.25 < -1.5 got " & boolean'image(bl) severity error;
    ok := ok and bl = false;
    -- -1.5 < -1.25
    -- negative: fractl > fractr
    x := x"BFC00000";
    y := x"BFA00000";
    bl := x < y;
    assert bl = true report "float5: -1.5 < -1.25 got " & boolean'image(bl) severity error;
    ok := ok and bl = true;
    -- -0 < -mind
    -- both negative: fractl 0 > fractr 1 false
    x := x"80000000";
    y := x"80000001";
    bl := x < y;
    assert bl = false report "float5: -0 < -mind got " & boolean'image(bl) severity error;
    ok := ok and bl = false;
    -- -mind < -0
    -- both negative: fractl 1 > fractr 0 true
    x := x"80000001";
    y := x"80000000";
    bl := x < y;
    assert bl = true report "float5: -mind < -0 got " & boolean'image(bl) severity error;
    ok := ok and bl = true;
    -- ==== greater than gt :1941-2005 ====
    -- 2 > 1
    -- exponent larger
    x := x"40000000";
    y := x"3F800000";
    bl := x > y;
    assert bl = true report "float5: 2 > 1 got " & boolean'image(bl) severity error;
    ok := ok and bl = true;
    -- 1 > 2
    -- exponent smaller
    x := x"3F800000";
    y := x"40000000";
    bl := x > y;
    assert bl = false report "float5: 1 > 2 got " & boolean'image(bl) severity error;
    ok := ok and bl = false;
    -- +0 > -0
    -- pos_zero and neg_zero -> false (:1991)
    x := x"00000000";
    y := x"80000000";
    bl := x > y;
    assert bl = false report "float5: +0 > -0 got " & boolean'image(bl) severity error;
    ok := ok and bl = false;
    -- -0 > +0
    -- signs differ, not (pos_zero,neg_zero): '1' < '0' false
    x := x"80000000";
    y := x"00000000";
    bl := x > y;
    assert bl = false report "float5: -0 > +0 got " & boolean'image(bl) severity error;
    ok := ok and bl = false;
    if ok then
      report "PASS";
    end if;
    wait;
  end process;
end architecture t;
