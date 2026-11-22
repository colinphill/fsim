-- fsim: top=e2_audit_float_2(t) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2019 G.5 float_generic_pkg (ieee.float_pkg, binary32): audit of the
-- native "+", "-", "*", "/" (add, subtract, multiply, divide) with run-time
-- operands against the package body (float_generic_pkg-body.vhdl, ":<line>"):
-- ordinary values, rounding ties, zeros, infinities, NaN results (the body's
-- qnanfp pattern 7F800001), denormals, overflow, mixed REAL/INTEGER operands and
-- metavalues. Operands are bit-string literals; the expected result of
-- ordinary values is the exact result rounded to nearest-even through the
-- guard/sticky algorithm of normalize :411-496 and check_round :197-233.
-- (part 1 of 3)
library ieee;
use ieee.std_logic_1164.all;
use ieee.float_pkg.all;

entity e2_audit_float_2 is
end entity e2_audit_float_2;

architecture t of e2_audit_float_2 is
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
    -- ==== add (+) :723-872 ====
    -- add 3+2
    -- ordinary exact sum -> 5.0 = 40A00000
    x := x"40400000";
    y := x"40000000";
    z := x + y;
    b := std_ulogic_vector(z);
    assert b = x"40A00000" report "float2: add 3+2 got " & to_hstring(b) severity error;
    ok := ok and b = x"40A00000";
    -- add 0.1f+0.2f
    -- exact sum 40265319*2**-27 needs 26 bits: dropped bits 11 (.75) > half -> round up -> 3E99999A
    x := x"3DCCCCCD";
    y := x"3E4CCCCD";
    z := x + y;
    b := std_ulogic_vector(z);
    assert b = x"3E99999A" report "float2: add 0.1f+0.2f got " & to_hstring(b) severity error;
    ok := ok and b = x"3E99999A";
    -- add 3+(-3)
    -- ufract = 0 -> sign := '0' (:857) -> +0
    x := x"40400000";
    y := x"C0400000";
    z := x + y;
    b := std_ulogic_vector(z);
    assert b = x"00000000" report "float2: add 3+(-3) got " & to_hstring(b) severity error;
    ok := ok and b = x"00000000";
    -- add -0+-0
    -- both neg_zero -> neg_zerofp (:770-772)
    x := x"80000000";
    y := x"80000000";
    z := x + y;
    b := std_ulogic_vector(z);
    assert b = x"80000000" report "float2: add -0+-0 got " & to_hstring(b) severity error;
    ok := ok and b = x"80000000";
    -- add +0+-0
    -- general path, ufract = 0 -> sign '0' -> +0
    x := x"00000000";
    y := x"80000000";
    z := x + y;
    b := std_ulogic_vector(z);
    assert b = x"00000000" report "float2: add +0+-0 got " & to_hstring(b) severity error;
    ok := ok and b = x"00000000";
    -- add inf+(-inf)
    -- pos_inf with neg_inf -> qnanfp (:757-763) -> 7F800001
    x := x"7F800000";
    y := x"FF800000";
    z := x + y;
    b := std_ulogic_vector(z);
    assert b = x"7F800001" report "float2: add inf+(-inf) got " & to_hstring(b) severity error;
    ok := ok and b = x"7F800001";
    -- add inf+1
    -- pos_inf operand -> pos_inffp (:764-766)
    x := x"7F800000";
    y := x"3F800000";
    z := x + y;
    b := std_ulogic_vector(z);
    assert b = x"7F800000" report "float2: add inf+1 got " & to_hstring(b) severity error;
    ok := ok and b = x"7F800000";
    -- add -inf+1
    -- neg_inf operand -> neg_inffp (:767-769)
    x := x"FF800000";
    y := x"3F800000";
    z := x + y;
    b := std_ulogic_vector(z);
    assert b = x"FF800000" report "float2: add -inf+1 got " & to_hstring(b) severity error;
    ok := ok and b = x"FF800000";
    -- add NaN+1
    -- nan operand -> qnanfp (:757-763) -> 7F800001
    x := x"7FC00000";
    y := x"3F800000";
    z := x + y;
    b := std_ulogic_vector(z);
    assert b = x"7F800001" report "float2: add NaN+1 got " & to_hstring(b) severity error;
    ok := ok and b = x"7F800001";
    -- add 1+qNaN
    -- quiet_nan operand -> qnanfp -> 7F800001
    x := x"3F800000";
    y := x"7F800001";
    z := x + y;
    b := std_ulogic_vector(z);
    assert b = x"7F800001" report "float2: add 1+qNaN got " & to_hstring(b) severity error;
    ok := ok and b = x"7F800001";
    -- add NaN+inf
    -- the NaN test precedes the infinity tests -> 7F800001
    x := x"7FC00000";
    y := x"7F800000";
    z := x + y;
    b := std_ulogic_vector(z);
    assert b = x"7F800001" report "float2: add NaN+inf got " & to_hstring(b) severity error;
    ok := ok and b = x"7F800001";
    -- add max+max
    -- exponent overflow in normalize :452-453 -> pos_inffp, sign from the operands
    x := x"7F7FFFFF";
    y := x"7F7FFFFF";
    z := x + y;
    b := std_ulogic_vector(z);
    assert b = x"7F800000" report "float2: add max+max got " & to_hstring(b) severity error;
    ok := ok and b = x"7F800000";
    -- add -max+-max
    -- -> neg infinity (sign applied at the end of normalize)
    x := x"FF7FFFFF";
    y := x"FF7FFFFF";
    z := x + y;
    b := std_ulogic_vector(z);
    assert b = x"FF800000" report "float2: add -max+-max got " & to_hstring(b) severity error;
    ok := ok and b = x"FF800000";
    -- add mind+mind
    -- denormal sum: ufract=16, exp=-149 -> denormal branch :443-451, shiftr 0 -> 00000002
    x := x"00000001";
    y := x"00000001";
    z := x + y;
    b := std_ulogic_vector(z);
    assert b = x"00000002" report "float2: add mind+mind got " & to_hstring(b) severity error;
    ok := ok and b = x"00000002";
    -- add maxdenorm+mind
    -- 2**23 ulps = smallest normal: ufract bit 26, exp=-127 not <= -128 -> normal field 01 -> 00800000
    x := x"007FFFFF";
    y := x"00000001";
    z := x + y;
    b := std_ulogic_vector(z);
    assert b = x"00800000" report "float2: add maxdenorm+mind got " & to_hstring(b) severity error;
    ok := ok and b = x"00800000";
    -- add 1+2**-24
    -- shiftx=24: fracts=4 (bit 2), remainder 100 and fract_in 0 -> tie, no round (check_round :197-241) -> 3F800000
    x := x"3F800000";
    y := x"33800000";
    z := x + y;
    b := std_ulogic_vector(z);
    assert b = x"3F800000" report "float2: add 1+2**-24 got " & to_hstring(b) severity error;
    ok := ok and b = x"3F800000";
    -- add 1+1.5*2**-24
    -- shiftx=24: fracts=6, remainder 110 -> round up -> 3F800001
    x := x"3F800000";
    y := x"33C00000";
    z := x + y;
    b := std_ulogic_vector(z);
    assert b = x"3F800001" report "float2: add 1+1.5*2**-24 got " & to_hstring(b) severity error;
    ok := ok and b = x"3F800001";
    -- add 1+2**-30
    -- shiftx 30 > fractr'high(27): fracts 0, sticky = or(fractr) = 1 -> remainder 000 + sticky: round bit 0 -> 3F800000
    x := x"3F800000";
    y := x"30800000";
    z := x + y;
    b := std_ulogic_vector(z);
    assert b = x"3F800000" report "float2: add 1+2**-30 got " & to_hstring(b) severity error;
    ok := ok and b = x"3F800000";
    -- ==== subtract (-) :874-892, add(l, -r) ====
    -- sub 5-3
    -- -> 2.0
    x := x"40A00000";
    y := x"40400000";
    z := x - y;
    b := std_ulogic_vector(z);
    assert b = x"40000000" report "float2: sub 5-3 got " & to_hstring(b) severity error;
    ok := ok and b = x"40000000";
    -- sub 3-3
    -- add(3,-3): ufract 0 -> +0
    x := x"40400000";
    y := x"40400000";
    z := x - y;
    b := std_ulogic_vector(z);
    assert b = x"00000000" report "float2: sub 3-3 got " & to_hstring(b) severity error;
    ok := ok and b = x"00000000";
    -- sub -0-+0
    -- negr = -(+0) = -0 (:707-721); add(-0,-0) -> -0
    x := x"80000000";
    y := x"00000000";
    z := x - y;
    b := std_ulogic_vector(z);
    assert b = x"80000000" report "float2: sub -0-+0 got " & to_hstring(b) severity error;
    ok := ok and b = x"80000000";
    -- sub +0-+0
    -- negr = -0; add(+0,-0) -> +0
    x := x"00000000";
    y := x"00000000";
    z := x - y;
    b := std_ulogic_vector(z);
    assert b = x"00000000" report "float2: sub +0-+0 got " & to_hstring(b) severity error;
    ok := ok and b = x"00000000";
    -- sub inf-inf
    -- add(inf,-inf) -> qnanfp 7F800001
    x := x"7F800000";
    y := x"7F800000";
    z := x - y;
    b := std_ulogic_vector(z);
    assert b = x"7F800001" report "float2: sub inf-inf got " & to_hstring(b) severity error;
    ok := ok and b = x"7F800001";
    -- sub 1-1.5*2**-25
    -- 1 - 0.75*2**-24 lies 0.25 ulp (2**-24 spacing below 1) from 3F7FFFFF and 0.75 ulp from 1.0 -> round to nearest -> 3F7FFFFF
    x := x"3F800000";
    y := x"33400000";
    z := x - y;
    b := std_ulogic_vector(z);
    assert b = x"3F7FFFFF" report "float2: sub 1-1.5*2**-25 got " & to_hstring(b) severity error;
    ok := ok and b = x"3F7FFFFF";
    -- sub 0-1
    -- add(0,-1) = -1
    x := x"00000000";
    y := x"3F800000";
    z := x - y;
    b := std_ulogic_vector(z);
    assert b = x"BF800000" report "float2: sub 0-1 got " & to_hstring(b) severity error;
    ok := ok and b = x"BF800000";
    -- ==== unary minus :707-721 ====
    -- neg 3.0
    -- to_01(arg,'X') then only the sign bit is inverted (:707-721): 40400000 -> C0400000
    x := x"40400000";
    z := -x;
    b := std_ulogic_vector(z);
    assert b = x"C0400000" report "float2: neg 3.0 got " & to_hstring(b) severity error;
    ok := ok and b = x"C0400000";
    -- neg -3.0
    -- to_01(arg,'X') then only the sign bit is inverted (:707-721): C0400000 -> 40400000
    x := x"C0400000";
    z := -x;
    b := std_ulogic_vector(z);
    assert b = x"40400000" report "float2: neg -3.0 got " & to_hstring(b) severity error;
    ok := ok and b = x"40400000";
    -- neg +0
    -- to_01(arg,'X') then only the sign bit is inverted (:707-721): 00000000 -> 80000000
    x := x"00000000";
    z := -x;
    b := std_ulogic_vector(z);
    assert b = x"80000000" report "float2: neg +0 got " & to_hstring(b) severity error;
    ok := ok and b = x"80000000";
    -- neg -0
    -- to_01(arg,'X') then only the sign bit is inverted (:707-721): 80000000 -> 00000000
    x := x"80000000";
    z := -x;
    b := std_ulogic_vector(z);
    assert b = x"00000000" report "float2: neg -0 got " & to_hstring(b) severity error;
    ok := ok and b = x"00000000";
    -- neg +inf
    -- to_01(arg,'X') then only the sign bit is inverted (:707-721): 7F800000 -> FF800000
    x := x"7F800000";
    z := -x;
    b := std_ulogic_vector(z);
    assert b = x"FF800000" report "float2: neg +inf got " & to_hstring(b) severity error;
    ok := ok and b = x"FF800000";
    -- neg NaN
    -- to_01(arg,'X') then only the sign bit is inverted (:707-721): 7FC00000 -> FFC00000
    x := x"7FC00000";
    z := -x;
    b := std_ulogic_vector(z);
    assert b = x"FFC00000" report "float2: neg NaN got " & to_hstring(b) severity error;
    ok := ok and b = x"FFC00000";
    -- neg mind
    -- to_01(arg,'X') then only the sign bit is inverted (:707-721): 00000001 -> 80000001
    x := x"00000001";
    z := -x;
    b := std_ulogic_vector(z);
    assert b = x"80000001" report "float2: neg mind got " & to_hstring(b) severity error;
    ok := ok and b = x"80000001";
    -- ==== multiply (*) :894-1000 ====
    -- mul 3*2
    -- -> 6.0 = 40C00000
    x := x"40400000";
    y := x"40000000";
    z := x * y;
    b := std_ulogic_vector(z);
    assert b = x"40C00000" report "float2: mul 3*2 got " & to_hstring(b) severity error;
    ok := ok and b = x"40C00000";
    -- mul -0*5
    -- zero product, sign := l xor r = '1' at the end of normalize -> 80000000
    x := x"80000000";
    y := x"40A00000";
    z := x * y;
    b := std_ulogic_vector(z);
    assert b = x"80000000" report "float2: mul -0*5 got " & to_hstring(b) severity error;
    ok := ok and b = x"80000000";
    -- mul -3*2
    -- -> -6.0
    x := x"C0400000";
    y := x"40000000";
    z := x * y;
    b := std_ulogic_vector(z);
    assert b = x"C0C00000" report "float2: mul -3*2 got " & to_hstring(b) severity error;
    ok := ok and b = x"C0C00000";
    -- mul inf*0
    -- inf * zero -> qnanfp (:930-936) -> 7F800001
    x := x"7F800000";
    y := x"00000000";
    z := x * y;
    b := std_ulogic_vector(z);
    assert b = x"7F800001" report "float2: mul inf*0 got " & to_hstring(b) severity error;
    ok := ok and b = x"7F800001";
    -- mul 0*inf
    -- zero * inf -> qnanfp -> 7F800001
    x := x"00000000";
    y := x"7F800000";
    z := x * y;
    b := std_ulogic_vector(z);
    assert b = x"7F800001" report "float2: mul 0*inf got " & to_hstring(b) severity error;
    ok := ok and b = x"7F800001";
    -- mul inf*-2
    -- x*inf = inf with sign l xor r (:937-943) -> FF800000
    x := x"7F800000";
    y := x"C0000000";
    z := x * y;
    b := std_ulogic_vector(z);
    assert b = x"FF800000" report "float2: mul inf*-2 got " & to_hstring(b) severity error;
    ok := ok and b = x"FF800000";
    -- mul -inf*-inf
    -- -> +inf
    x := x"FF800000";
    y := x"FF800000";
    z := x * y;
    b := std_ulogic_vector(z);
    assert b = x"7F800000" report "float2: mul -inf*-inf got " & to_hstring(b) severity error;
    ok := ok and b = x"7F800000";
    -- mul NaN*1
    -- -> qnanfp 7F800001 (:925-929)
    x := x"7FC00000";
    y := x"3F800000";
    z := x * y;
    b := std_ulogic_vector(z);
    assert b = x"7F800001" report "float2: mul NaN*1 got " & to_hstring(b) severity error;
    ok := ok and b = x"7F800001";
    -- mul max*2
    -- overflow -> +inf
    x := x"7F7FFFFF";
    y := x"40000000";
    z := x * y;
    b := std_ulogic_vector(z);
    assert b = x"7F800000" report "float2: mul max*2 got " & to_hstring(b) severity error;
    ok := ok and b = x"7F800000";
    if ok then
      report "PASS";
    end if;
    wait;
  end process;
end architecture t;
