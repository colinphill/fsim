-- fsim: top=e2_audit_float_7(t) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2019 G.5 float_generic_pkg (ieee.float_pkg, binary32): audit of the
-- native relational operators and eq/ne/lt/le/gt/ge with run-time operands
-- against the package body (float_generic_pkg-body.vhdl, ":<line>"): eq :1834,
-- lt :1877, gt :1941, ne :2007, le :2028, ge :2049, Unordered :4888,
-- Classfp :585, mixed REAL/INTEGER overloads :3920-4085. Zeros compare equal,
-- -0 < +0 and +0 > -0 are false, any NaN/metavalue operand is unordered (all
-- relations false except "/=").
-- (part 3 of 3)
library ieee;
use ieee.std_logic_1164.all;
use ieee.float_pkg.all;

entity e2_audit_float_7 is
end entity e2_audit_float_7;

architecture t of e2_audit_float_7 is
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
    -- meta X <
    -- 'X' in the left operand: unordered
    m := x"3F800000";
    m(-5) := 'X';
    y := x"3F800000";
    bl := m < y;
    assert bl = false report "float7: meta X < got " & boolean'image(bl) severity error;
    ok := ok and bl = false;
    -- meta X >
    -- 'X' in the left operand: unordered
    m := x"3F800000";
    m(-5) := 'X';
    y := x"3F800000";
    bl := m > y;
    assert bl = false report "float7: meta X > got " & boolean'image(bl) severity error;
    ok := ok and bl = false;
    -- meta X <=
    -- 'X' in the left operand: unordered
    m := x"3F800000";
    m(-5) := 'X';
    y := x"3F800000";
    bl := m <= y;
    assert bl = false report "float7: meta X <= got " & boolean'image(bl) severity error;
    ok := ok and bl = false;
    -- meta X >=
    -- 'X' in the left operand: unordered
    m := x"3F800000";
    m(-5) := 'X';
    y := x"3F800000";
    bl := m >= y;
    assert bl = false report "float7: meta X >= got " & boolean'image(bl) severity error;
    ok := ok and bl = false;
    -- meta X /=
    -- 'X' in the left operand: unordered
    m := x"3F800000";
    m(-5) := 'X';
    y := x"3F800000";
    bl := m /= y;
    assert bl = true report "float7: meta X /= got " & boolean'image(bl) severity error;
    ok := ok and bl = true;
    -- meta U =
    -- 'U' in the left operand: unordered
    m := x"3F800000";
    m(-5) := 'U';
    y := x"3F800000";
    bl := m = y;
    assert bl = false report "float7: meta U = got " & boolean'image(bl) severity error;
    ok := ok and bl = false;
    -- meta U <
    -- 'U' in the left operand: unordered
    m := x"3F800000";
    m(-5) := 'U';
    y := x"3F800000";
    bl := m < y;
    assert bl = false report "float7: meta U < got " & boolean'image(bl) severity error;
    ok := ok and bl = false;
    -- meta U >
    -- 'U' in the left operand: unordered
    m := x"3F800000";
    m(-5) := 'U';
    y := x"3F800000";
    bl := m > y;
    assert bl = false report "float7: meta U > got " & boolean'image(bl) severity error;
    ok := ok and bl = false;
    -- meta U <=
    -- 'U' in the left operand: unordered
    m := x"3F800000";
    m(-5) := 'U';
    y := x"3F800000";
    bl := m <= y;
    assert bl = false report "float7: meta U <= got " & boolean'image(bl) severity error;
    ok := ok and bl = false;
    -- meta U >=
    -- 'U' in the left operand: unordered
    m := x"3F800000";
    m(-5) := 'U';
    y := x"3F800000";
    bl := m >= y;
    assert bl = false report "float7: meta U >= got " & boolean'image(bl) severity error;
    ok := ok and bl = false;
    -- meta U /=
    -- 'U' in the left operand: unordered
    m := x"3F800000";
    m(-5) := 'U';
    y := x"3F800000";
    bl := m /= y;
    assert bl = true report "float7: meta U /= got " & boolean'image(bl) severity error;
    ok := ok and bl = true;
    -- meta Z =
    -- 'Z' in the left operand: unordered
    m := x"3F800000";
    m(-5) := 'Z';
    y := x"3F800000";
    bl := m = y;
    assert bl = false report "float7: meta Z = got " & boolean'image(bl) severity error;
    ok := ok and bl = false;
    -- meta Z <
    -- 'Z' in the left operand: unordered
    m := x"3F800000";
    m(-5) := 'Z';
    y := x"3F800000";
    bl := m < y;
    assert bl = false report "float7: meta Z < got " & boolean'image(bl) severity error;
    ok := ok and bl = false;
    -- meta Z >
    -- 'Z' in the left operand: unordered
    m := x"3F800000";
    m(-5) := 'Z';
    y := x"3F800000";
    bl := m > y;
    assert bl = false report "float7: meta Z > got " & boolean'image(bl) severity error;
    ok := ok and bl = false;
    -- meta Z <=
    -- 'Z' in the left operand: unordered
    m := x"3F800000";
    m(-5) := 'Z';
    y := x"3F800000";
    bl := m <= y;
    assert bl = false report "float7: meta Z <= got " & boolean'image(bl) severity error;
    ok := ok and bl = false;
    -- meta Z >=
    -- 'Z' in the left operand: unordered
    m := x"3F800000";
    m(-5) := 'Z';
    y := x"3F800000";
    bl := m >= y;
    assert bl = false report "float7: meta Z >= got " & boolean'image(bl) severity error;
    ok := ok and bl = false;
    -- meta Z /=
    -- 'Z' in the left operand: unordered
    m := x"3F800000";
    m(-5) := 'Z';
    y := x"3F800000";
    bl := m /= y;
    assert bl = true report "float7: meta Z /= got " & boolean'image(bl) severity error;
    ok := ok and bl = true;
    -- meta W =
    -- 'W' in the left operand: unordered
    m := x"3F800000";
    m(-5) := 'W';
    y := x"3F800000";
    bl := m = y;
    assert bl = false report "float7: meta W = got " & boolean'image(bl) severity error;
    ok := ok and bl = false;
    -- meta W <
    -- 'W' in the left operand: unordered
    m := x"3F800000";
    m(-5) := 'W';
    y := x"3F800000";
    bl := m < y;
    assert bl = false report "float7: meta W < got " & boolean'image(bl) severity error;
    ok := ok and bl = false;
    -- meta W >
    -- 'W' in the left operand: unordered
    m := x"3F800000";
    m(-5) := 'W';
    y := x"3F800000";
    bl := m > y;
    assert bl = false report "float7: meta W > got " & boolean'image(bl) severity error;
    ok := ok and bl = false;
    -- meta W <=
    -- 'W' in the left operand: unordered
    m := x"3F800000";
    m(-5) := 'W';
    y := x"3F800000";
    bl := m <= y;
    assert bl = false report "float7: meta W <= got " & boolean'image(bl) severity error;
    ok := ok and bl = false;
    -- meta W >=
    -- 'W' in the left operand: unordered
    m := x"3F800000";
    m(-5) := 'W';
    y := x"3F800000";
    bl := m >= y;
    assert bl = false report "float7: meta W >= got " & boolean'image(bl) severity error;
    ok := ok and bl = false;
    -- meta W /=
    -- 'W' in the left operand: unordered
    m := x"3F800000";
    m(-5) := 'W';
    y := x"3F800000";
    bl := m /= y;
    assert bl = true report "float7: meta W /= got " & boolean'image(bl) severity error;
    ok := ok and bl = true;
    -- meta - =
    -- '-' in the left operand: unordered
    m := x"3F800000";
    m(-5) := '-';
    y := x"3F800000";
    bl := m = y;
    assert bl = false report "float7: meta - = got " & boolean'image(bl) severity error;
    ok := ok and bl = false;
    -- meta - <
    -- '-' in the left operand: unordered
    m := x"3F800000";
    m(-5) := '-';
    y := x"3F800000";
    bl := m < y;
    assert bl = false report "float7: meta - < got " & boolean'image(bl) severity error;
    ok := ok and bl = false;
    -- meta - >
    -- '-' in the left operand: unordered
    m := x"3F800000";
    m(-5) := '-';
    y := x"3F800000";
    bl := m > y;
    assert bl = false report "float7: meta - > got " & boolean'image(bl) severity error;
    ok := ok and bl = false;
    -- meta - <=
    -- '-' in the left operand: unordered
    m := x"3F800000";
    m(-5) := '-';
    y := x"3F800000";
    bl := m <= y;
    assert bl = false report "float7: meta - <= got " & boolean'image(bl) severity error;
    ok := ok and bl = false;
    -- meta - >=
    -- '-' in the left operand: unordered
    m := x"3F800000";
    m(-5) := '-';
    y := x"3F800000";
    bl := m >= y;
    assert bl = false report "float7: meta - >= got " & boolean'image(bl) severity error;
    ok := ok and bl = false;
    -- meta - /=
    -- '-' in the left operand: unordered
    m := x"3F800000";
    m(-5) := '-';
    y := x"3F800000";
    bl := m /= y;
    assert bl = true report "float7: meta - /= got " & boolean'image(bl) severity error;
    ok := ok and bl = true;
    -- meta right
    -- 'X' in the right operand: unordered -> '=' false
    x := x"3F800000";
    m := x"3F800000";
    m(2) := 'X';
    bl := x = m;
    assert bl = false report "float7: meta right got " & boolean'image(bl) severity error;
    ok := ok and bl = false;
    -- 'H'/'L' are read as '1'/'0' (Classfp via to_01, to_X01 in eq/lt/gt): ordinary values, not unordered
    -- H = 1.5
    -- m reads as 3FC00000: equal and ordered -> true
    m := x"3F800000";
    m(-1) := 'H';
    y := x"3FC00000";
    bl := m = y;
    assert bl = true report "float7: H = 1.5 got " & boolean'image(bl) severity error;
    ok := ok and bl = true;
    -- H /= 1.5
    -- -> false
    m := x"3F800000";
    m(-1) := 'H';
    y := x"3FC00000";
    bl := m /= y;
    assert bl = false report "float7: H /= 1.5 got " & boolean'image(bl) severity error;
    ok := ok and bl = false;
    -- H < 2.0
    -- m=1.5 < 2.0 -> true
    m := x"3F800000";
    m(-1) := 'H';
    y := x"3FC00000";
    x := x"40000000";
    bl := m < x;
    assert bl = true report "float7: H < 2.0 got " & boolean'image(bl) severity error;
    ok := ok and bl = true;
    -- H > 1.0
    -- 1.5 > 1.0 -> true
    m := x"3F800000";
    m(-1) := 'H';
    y := x"3FC00000";
    x := x"3F800000";
    bl := m > x;
    assert bl = true report "float7: H > 1.0 got " & boolean'image(bl) severity error;
    ok := ok and bl = true;
    -- L = 1.0
    -- m reads as 3F800000 -> true
    m := x"3FC00000";
    m(-1) := 'L';
    y := x"3F800000";
    bl := m = y;
    assert bl = true report "float7: L = 1.0 got " & boolean'image(bl) severity error;
    ok := ok and bl = true;
    -- L <= 1.0
    -- -> true
    m := x"3FC00000";
    m(-1) := 'L';
    y := x"3F800000";
    bl := m <= y;
    assert bl = true report "float7: L <= 1.0 got " & boolean'image(bl) severity error;
    ok := ok and bl = true;
    if ok then
      report "PASS";
    end if;
    wait;
  end process;
end architecture t;
