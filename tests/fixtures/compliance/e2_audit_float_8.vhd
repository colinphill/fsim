-- fsim: top=e2_audit_float_8(t) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2019 G.5 float_generic_pkg (ieee.float_pkg, binary32): audit of the
-- native to_real and resize with run-time operands against the package body
-- (float_generic_pkg-body.vhdl, ":<line>"): to_real :3578-3628 (zeros and NaN
-- give 0.0, infinities give REAL'high/REAL'low, denormals scale by 2**-126),
-- resize :2385-2489 with the binary32 sizes (same size: bits copied unchanged).
library ieee;
use ieee.std_logic_1164.all;
use ieee.float_pkg.all;

entity e2_audit_float_8 is
end entity e2_audit_float_8;

architecture t of e2_audit_float_8 is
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
    -- ==== to_real ====
    -- to_real 1.0
    -- normal: sign*2**exp*(1+frac) (:3607-3616) = 1.0
    x := x"3F800000";
    r := to_real(x);
    assert r = 1.0 report "float8: to_real 1.0 got " & real'image(r) severity error;
    ok := ok and r = 1.0;
    -- to_real 3.0
    -- = 3.0
    x := x"40400000";
    r := to_real(x);
    assert r = 3.0 report "float8: to_real 3.0 got " & real'image(r) severity error;
    ok := ok and r = 3.0;
    -- to_real -2.5
    -- -2.5
    x := x"C0200000";
    r := to_real(x);
    assert r = -2.5 report "float8: to_real -2.5 got " & real'image(r) severity error;
    ok := ok and r = -2.5;
    -- to_real 0.1f
    -- 0x3DCCCCCD = 13421773 * 2**-27 (exact binary32 value)
    x := x"3DCCCCCD";
    r := to_real(x);
    assert r = 13421773.0 * 2.0**(-27) report "float8: to_real 0.1f got " & real'image(r) severity error;
    ok := ok and r = 13421773.0 * 2.0**(-27);
    -- to_real max
    -- 7F7FFFFF = (2**24-1) * 2**104
    x := x"7F7FFFFF";
    r := to_real(x);
    assert r = 16777215.0 * 2.0**104 report "float8: to_real max got " & real'image(r) severity error;
    ok := ok and r = 16777215.0 * 2.0**104;
    -- to_real min normal
    -- 00800000 = 2**-126
    x := x"00800000";
    r := to_real(x);
    assert r = 2.0**(-126) report "float8: to_real min normal got " & real'image(r) severity error;
    ok := ok and r = 2.0**(-126);
    -- to_real mind
    -- denormal: sign*2**(1-127)*frac = 2**-126 * 2**-23 (:3620-3624)
    x := x"00000001";
    r := to_real(x);
    assert r = 2.0**(-149) report "float8: to_real mind got " & real'image(r) severity error;
    ok := ok and r = 2.0**(-149);
    -- to_real denormal 00400000
    -- 2**-126 * 0.5 = 2**-127
    x := x"00400000";
    r := to_real(x);
    assert r = 2.0**(-127) report "float8: to_real denormal 00400000 got " & real'image(r) severity error;
    ok := ok and r = 2.0**(-127);
    -- to_real +0
    -- pos_zero -> 0.0 (:3596-3597)
    x := x"00000000";
    r := to_real(x);
    assert r = 0.0 report "float8: to_real +0 got " & real'image(r) severity error;
    ok := ok and r = 0.0;
    -- to_real -0
    -- neg_zero -> 0.0 (:3596-3597); compared by value
    x := x"80000000";
    r := to_real(x);
    assert r = 0.0 report "float8: to_real -0 got " & real'image(r) severity error;
    ok := ok and r = 0.0;
    -- to_real meta X
    -- metavalue bit: Classfp isx -> 0.0 (:3596-3597)
    x := x"3F800000";
    x(-5) := 'X';
    r := to_real(x);
    assert r = 0.0 report "float8: to_real meta X got " & real'image(r) severity error;
    ok := ok and r = 0.0;
    -- to_real meta U
    -- metavalue bit: Classfp isx -> 0.0 (:3596-3597)
    x := x"3F800000";
    x(-5) := 'U';
    r := to_real(x);
    assert r = 0.0 report "float8: to_real meta U got " & real'image(r) severity error;
    ok := ok and r = 0.0;
    -- to_real meta Z
    -- metavalue bit: Classfp isx -> 0.0 (:3596-3597)
    x := x"3F800000";
    x(-5) := 'Z';
    r := to_real(x);
    assert r = 0.0 report "float8: to_real meta Z got " & real'image(r) severity error;
    ok := ok and r = 0.0;
    -- to_real meta W
    -- metavalue bit: Classfp isx -> 0.0 (:3596-3597)
    x := x"3F800000";
    x(-5) := 'W';
    r := to_real(x);
    assert r = 0.0 report "float8: to_real meta W got " & real'image(r) severity error;
    ok := ok and r = 0.0;
    -- to_real meta -
    -- metavalue bit: Classfp isx -> 0.0 (:3596-3597)
    x := x"3F800000";
    x(-5) := '-';
    r := to_real(x);
    assert r = 0.0 report "float8: to_real meta - got " & real'image(r) severity error;
    ok := ok and r = 0.0;
    -- to_real H-bit
    -- 'H' reads as '1' (Classfp via to_01, to_X01 at :3613): 3F800000 with fraction MSB 'H' = 1.5
    x := x"3F800000";
    x(-1) := 'H';
    r := to_real(x);
    assert r = 1.5 report "float8: to_real H-bit got " & real'image(r) severity error;
    ok := ok and r = 1.5;
    -- to_real L-bit
    -- 'L' reads as '0': 3FC00000 with fraction MSB 'L' = 1.0
    x := x"3FC00000";
    x(-1) := 'L';
    r := to_real(x);
    assert r = 1.0 report "float8: to_real L-bit got " & real'image(r) severity error;
    ok := ok and r = 1.0;
    -- -0 and NaN round-trip through REAL: to_real gives +0.0/0.0, so to_float(to_real(x)) is +0
    -- to_float(to_real(-0))
    -- to_real(-0) = 0.0 (:3596-3597); to_float(0.0) = 00000000 (:2604)
    x := x"80000000";
    r := to_real(x);
    z := to_float(r, 8, 23);
    b := std_ulogic_vector(z);
    assert b = x"00000000" report "float8: to_float(to_real(-0)) got " & to_hstring(b) severity error;
    ok := ok and b = x"00000000";
    -- ==== resize with the binary32 sizes: same size and exponent width, so :2478-2488 copy the bits ====
    -- resize 3.0
    -- same size: result(exponent_width downto 0) := arg(...), fraction copied unchanged -> 40400000
    x := x"40400000";
    z := resize(x, 8, 23);
    b := std_ulogic_vector(z);
    assert b = x"40400000" report "float8: resize 3.0 got " & to_hstring(b) severity error;
    ok := ok and b = x"40400000";
    -- resize -0
    -- same size: result(exponent_width downto 0) := arg(...), fraction copied unchanged -> 80000000
    x := x"80000000";
    z := resize(x, 8, 23);
    b := std_ulogic_vector(z);
    assert b = x"80000000" report "float8: resize -0 got " & to_hstring(b) severity error;
    ok := ok and b = x"80000000";
    -- resize NaN
    -- same size: result(exponent_width downto 0) := arg(...), fraction copied unchanged -> 7FC00000
    x := x"7FC00000";
    z := resize(x, 8, 23);
    b := std_ulogic_vector(z);
    assert b = x"7FC00000" report "float8: resize NaN got " & to_hstring(b) severity error;
    ok := ok and b = x"7FC00000";
    -- resize qNaN
    -- same size: result(exponent_width downto 0) := arg(...), fraction copied unchanged -> 7F800001
    x := x"7F800001";
    z := resize(x, 8, 23);
    b := std_ulogic_vector(z);
    assert b = x"7F800001" report "float8: resize qNaN got " & to_hstring(b) severity error;
    ok := ok and b = x"7F800001";
    -- resize +inf
    -- same size: result(exponent_width downto 0) := arg(...), fraction copied unchanged -> 7F800000
    x := x"7F800000";
    z := resize(x, 8, 23);
    b := std_ulogic_vector(z);
    assert b = x"7F800000" report "float8: resize +inf got " & to_hstring(b) severity error;
    ok := ok and b = x"7F800000";
    -- resize mind
    -- same size: result(exponent_width downto 0) := arg(...), fraction copied unchanged -> 00000001
    x := x"00000001";
    z := resize(x, 8, 23);
    b := std_ulogic_vector(z);
    assert b = x"00000001" report "float8: resize mind got " & to_hstring(b) severity error;
    ok := ok and b = x"00000001";
    -- resize max
    -- same size: result(exponent_width downto 0) := arg(...), fraction copied unchanged -> 7F7FFFFF
    x := x"7F7FFFFF";
    z := resize(x, 8, 23);
    b := std_ulogic_vector(z);
    assert b = x"7F7FFFFF" report "float8: resize max got " & to_hstring(b) severity error;
    ok := ok and b = x"7F7FFFFF";
    -- resize meta bit
    -- same size copies metavalue bits unchanged (:2478-2488): result equals the argument bit for bit
    x := x"3F800000";
    x(-5) := 'X';
    z := resize(x, 8, 23);
    b := std_ulogic_vector(z);
    assert b = std_ulogic_vector(x) report "float8: resize meta bit got " & to_string(b) severity error;
    ok := ok and b = std_ulogic_vector(x);
    -- resize H bit
    -- 'H' is copied as 'H', not mapped (:2478-2488)
    x := x"3F800000";
    x(-1) := 'H';
    z := resize(x, 8, 23);
    b := std_ulogic_vector(z);
    assert b = std_ulogic_vector(x) report "float8: resize H bit got " & to_string(b) severity error;
    ok := ok and b = std_ulogic_vector(x);
    -- resize via size_res
    -- resize(arg, size_res) with a binary32 size_res -> same bits
    x := x"40400000";
    y := x"00000000";
    z := resize(x, y);
    b := std_ulogic_vector(z);
    assert b = x"40400000" report "float8: resize via size_res got " & to_hstring(b) severity error;
    ok := ok and b = x"40400000";
    if ok then
      report "PASS";
    end if;
    wait;
  end process;
end architecture t;
