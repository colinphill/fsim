-- fsim: top=e2_audit_float_1(t) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2019 G.5 float_generic_pkg (ieee.float_pkg, binary32): audit of the
-- native constants and conversions against the package body
-- (third_party/ieee-derived/2008/ieee/float_generic_pkg-body.vhdl, cited as
-- ":<line>"): zerofp/neg_zerofp/nanfp/qnanfp/pos_inffp/neg_inffp, to_float from
-- INTEGER (static and run-time operand) and from REAL (run-time operand).
library ieee;
use ieee.std_logic_1164.all;
use ieee.float_pkg.all;

entity e2_audit_float_1 is
end entity e2_audit_float_1;

architecture t of e2_audit_float_1 is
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
    -- ---- constants (body :4934-5011) ----
    -- zerofp
    -- body :4934-4943 all '0' -> 00000000
    z := zerofp(8, 23);
    b := std_ulogic_vector(z);
    assert b = x"00000000" report "float1: zerofp got " & to_hstring(b) severity error;
    ok := ok and b = x"00000000";
    -- neg_zerofp
    -- body :5002-5011 sign bit only -> 80000000
    z := neg_zerofp(8, 23);
    b := std_ulogic_vector(z);
    assert b = x"80000000" report "float1: neg_zerofp got " & to_hstring(b) severity error;
    ok := ok and b = x"80000000";
    -- pos_inffp
    -- body :4978-4988 exponent all '1' -> 7F800000
    z := pos_inffp(8, 23);
    b := std_ulogic_vector(z);
    assert b = x"7F800000" report "float1: pos_inffp got " & to_hstring(b) severity error;
    ok := ok and b = x"7F800000";
    -- neg_inffp
    -- body :4990-5000 sign+exponent all '1' -> FF800000
    z := neg_inffp(8, 23);
    b := std_ulogic_vector(z);
    assert b = x"FF800000" report "float1: neg_inffp got " & to_hstring(b) severity error;
    ok := ok and b = x"FF800000";
    -- nanfp
    -- body :4945-4961 exponent all '1' and result(-1) := '1' (fraction MSB, bit 22) -> 7FC00000
    z := nanfp(8, 23);
    b := std_ulogic_vector(z);
    assert b = x"7FC00000" report "float1: nanfp got " & to_hstring(b) severity error;
    ok := ok and b = x"7FC00000";
    -- qnanfp
    -- body :4963-4976 exponent all '1' and result(-fraction_width) := '1' (fraction LSB, bit 0) -> 7F800001
    z := qnanfp(8, 23);
    b := std_ulogic_vector(z);
    assert b = x"7F800001" report "float1: qnanfp got " & to_hstring(b) severity error;
    ok := ok and b = x"7F800001";
    -- ---- to_float (INTEGER) :2659-2757, static operands ----
    -- to_float(0)
    -- 0 -> zerofp (:2687-2689)
    z := to_float(0, 8, 23);
    b := std_ulogic_vector(z);
    assert b = x"00000000" report "float1: to_float(0) got " & to_hstring(b) severity error;
    ok := ok and b = x"00000000";
    -- to_float(1)
    -- shift=log2(1)=0, expon=to_signed(-1,8)=11111111, top flipped 01111111; fraction loop is a null range -> 3F800000
    z := to_float(1, 8, 23);
    b := std_ulogic_vector(z);
    assert b = x"3F800000" report "float1: to_float(1) got " & to_hstring(b) severity error;
    ok := ok and b = x"3F800000";
    -- to_float(-1)
    -- sign bit set (:2680-2685) -> BF800000
    z := to_float(-1, 8, 23);
    b := std_ulogic_vector(z);
    assert b = x"BF800000" report "float1: to_float(-1) got " & to_hstring(b) severity error;
    ok := ok and b = x"BF800000";
    -- to_float(5)
    -- 5 = 1.01b*2**2: expon=1 -> field 10000001, fraction loop sets fract(21) -> 40A00000
    z := to_float(5, 8, 23);
    b := std_ulogic_vector(z);
    assert b = x"40A00000" report "float1: to_float(5) got " & to_hstring(b) severity error;
    ok := ok and b = x"40A00000";
    -- to_float(2**24+1)
    -- loop leaves arg_int=1, shiftr=1: roundfrac=2**0=1 (:2722); equal and fract(0)='0' -> no round (tie to even, :2725-2726) -> 4B800000
    z := to_float(16777217, 8, 23);
    b := std_ulogic_vector(z);
    assert b = x"4B800000" report "float1: to_float(2**24+1) got " & to_hstring(b) severity error;
    ok := ok and b = x"4B800000";
    -- to_float(2**24+2)
    -- exactly representable, remainder 0 -> 4B800001
    z := to_float(16777218, 8, 23);
    b := std_ulogic_vector(z);
    assert b = x"4B800001" report "float1: to_float(2**24+2) got " & to_hstring(b) severity error;
    ok := ok and b = x"4B800001";
    -- to_float(2**24+3)
    -- arg_int=1 with fract(0)='1': equal and fract(0)='1' -> round up (:2725-2726, fp_round :243-256) -> 2**24+4 = 4B800002
    z := to_float(16777219, 8, 23);
    b := std_ulogic_vector(z);
    assert b = x"4B800002" report "float1: to_float(2**24+3) got " & to_hstring(b) severity error;
    ok := ok and b = x"4B800002";
    -- to_float(2**31-1)
    -- remainder 127 > roundfrac 64 -> round up; fraction all ones -> fp_round expon+1, fraction 0 -> 2**31 = 4F000000
    z := to_float(2147483647, 8, 23);
    b := std_ulogic_vector(z);
    assert b = x"4F000000" report "float1: to_float(2**31-1) got " & to_hstring(b) severity error;
    ok := ok and b = x"4F000000";
    -- to_float(-(2**31-1))
    -- as above with sign -> CF000000
    z := to_float(-2147483647, 8, 23);
    b := std_ulogic_vector(z);
    assert b = x"CF000000" report "float1: to_float(-(2**31-1)) got " & to_hstring(b) severity error;
    ok := ok and b = x"CF000000";
    -- to_float(123456789)
    -- 27 significant bits; the 3 dropped bits are 101 > half -> round up -> 123456792 = 4CEB79A3
    z := to_float(123456789, 8, 23);
    b := std_ulogic_vector(z);
    assert b = x"4CEB79A3" report "float1: to_float(123456789) got " & to_hstring(b) severity error;
    ok := ok and b = x"4CEB79A3";
    -- ---- to_float (INTEGER) :2659-2757, run-time operand ----
    -- to_float(var 16777217)
    -- same algorithm as the static case -> 4B800000
    i := 16777217;
    z := to_float(i, 8, 23);
    b := std_ulogic_vector(z);
    assert b = x"4B800000" report "float1: to_float(var 16777217) got " & to_hstring(b) severity error;
    ok := ok and b = x"4B800000";
    -- to_float(var 16777219)
    -- -> 4B800002
    i := 16777219;
    z := to_float(i, 8, 23);
    b := std_ulogic_vector(z);
    assert b = x"4B800002" report "float1: to_float(var 16777219) got " & to_hstring(b) severity error;
    ok := ok and b = x"4B800002";
    -- to_float(var -7)
    -- -7 = -1.11b*2**2: field 10000001, fraction 110.. -> C0E00000
    i := -7;
    z := to_float(i, 8, 23);
    b := std_ulogic_vector(z);
    assert b = x"C0E00000" report "float1: to_float(var -7) got " & to_hstring(b) severity error;
    ok := ok and b = x"C0E00000";
    -- ---- to_float (REAL) :2569-2657, run-time operand ----
    -- to_float(1.0)
    -- -> 3F800000
    r := 1.0;
    z := to_float(r, 8, 23);
    b := std_ulogic_vector(z);
    assert b = x"3F800000" report "float1: to_float(1.0) got " & to_hstring(b) severity error;
    ok := ok and b = x"3F800000";
    -- to_float(-2.5)
    -- -1.01b*2**1 -> sign 1, field 10000000, fraction 010.. -> C0200000
    r := -2.5;
    z := to_float(r, 8, 23);
    b := std_ulogic_vector(z);
    assert b = x"C0200000" report "float1: to_float(-2.5) got " & to_hstring(b) severity error;
    ok := ok and b = x"C0200000";
    -- to_float(0.1)
    -- 0.1 = 1.6*2**-4, 1.6 = 1.1001 1001 ...b: after 23 fraction bits the remainder 1100.. > roundfrac (:2630) -> round up -> 3DCCCCCD
    r := 0.1;
    z := to_float(r, 8, 23);
    b := std_ulogic_vector(z);
    assert b = x"3DCCCCCD" report "float1: to_float(0.1) got " & to_hstring(b) severity error;
    ok := ok and b = x"3DCCCCCD";
    -- to_float(16777217.0)
    -- frac = 2**-24 = roundfrac and fract(0)='0' -> no round (:2630) -> 4B800000
    r := 16777217.0;
    z := to_float(r, 8, 23);
    b := std_ulogic_vector(z);
    assert b = x"4B800000" report "float1: to_float(16777217.0) got " & to_hstring(b) severity error;
    ok := ok and b = x"4B800000";
    -- to_float(16777219.0)
    -- frac = 2**-24 = roundfrac and fract(0)='1' -> round up -> 4B800002
    r := 16777219.0;
    z := to_float(r, 8, 23);
    b := std_ulogic_vector(z);
    assert b = x"4B800002" report "float1: to_float(16777219.0) got " & to_hstring(b) severity error;
    ok := ok and b = x"4B800002";
    -- to_float(1+2**-24)
    -- frac = roundfrac, fract(0)='0' -> tie, no round -> 3F800000
    r := 1.0 + 2.0**(-24);
    z := to_float(r, 8, 23);
    b := std_ulogic_vector(z);
    assert b = x"3F800000" report "float1: to_float(1+2**-24) got " & to_hstring(b) severity error;
    ok := ok and b = x"3F800000";
    -- to_float(1+2**-24+2**-40)
    -- frac > roundfrac -> round up -> 3F800001
    r := 1.0 + 2.0**(-24) + 2.0**(-40);
    z := to_float(r, 8, 23);
    b := std_ulogic_vector(z);
    assert b = x"3F800001" report "float1: to_float(1+2**-24+2**-40) got " & to_hstring(b) severity error;
    ok := ok and b = x"3F800001";
    -- to_float(2**-126)
    -- test_boundary :166-190: log2=-126 is not < exp_min(-126) -> normal; expon=to_signed(-127,8), top flipped = 00000001 -> 00800000
    r := 2.0**(-126);
    z := to_float(r, 8, 23);
    b := std_ulogic_vector(z);
    assert b = x"00800000" report "float1: to_float(2**-126) got " & to_hstring(b) severity error;
    ok := ok and b = x"00800000";
    -- to_float(max denormal)
    -- (2**23-1)*2**-149: log2=-127 < exp_min and >= exp_ext_min(-149) -> denormal (:170-171); frac=arg*2**126 -> all fraction bits -> 007FFFFF
    r := 8388607.0 * 2.0**(-149);
    z := to_float(r, 8, 23);
    b := std_ulogic_vector(z);
    assert b = x"007FFFFF" report "float1: to_float(max denormal) got " & to_hstring(b) severity error;
    ok := ok and b = x"007FFFFF";
    -- to_float(2**-149)
    -- log2=-149 is not < exp_ext_min -> denormal, fract(0)='1' -> 00000001
    r := 2.0**(-149);
    z := to_float(r, 8, 23);
    b := std_ulogic_vector(z);
    assert b = x"00000001" report "float1: to_float(2**-149) got " & to_hstring(b) severity error;
    ok := ok and b = x"00000001";
    -- to_float(1.5*2**-149)
    -- denormal tie: frac=roundfrac=2**-24, fract(0)='1' -> round up -> 00000002
    r := 1.5 * 2.0**(-149);
    z := to_float(r, 8, 23);
    b := std_ulogic_vector(z);
    assert b = x"00000002" report "float1: to_float(1.5*2**-149) got " & to_hstring(b) severity error;
    ok := ok and b = x"00000002";
    -- to_float(2**-150)
    -- log2=-150 < exp_ext_min(-149) -> btype zero (:168-169) -> 00000000
    r := 2.0**(-150);
    z := to_float(r, 8, 23);
    b := std_ulogic_vector(z);
    assert b = x"00000000" report "float1: to_float(2**-150) got " & to_hstring(b) severity error;
    ok := ok and b = x"00000000";
    -- to_float(0.75*2**-149)
    -- log2=-150 < exp_ext_min(-149) -> zero: the body does not round to nearest below the smallest denormal (IEEE round-to-nearest would give 00000001) -> 00000000
    r := 0.75 * 2.0**(-149);
    z := to_float(r, 8, 23);
    b := std_ulogic_vector(z);
    assert b = x"00000000" report "float1: to_float(0.75*2**-149) got " & to_hstring(b) severity error;
    ok := ok and b = x"00000000";
    -- to_float(1.0e-45)
    -- 1.0e-45 = 0.71*2**-149, log2=-150 -> zero by the same rule -> 00000000
    r := 1.0e-45;
    z := to_float(r, 8, 23);
    b := std_ulogic_vector(z);
    assert b = x"00000000" report "float1: to_float(1.0e-45) got " & to_hstring(b) severity error;
    ok := ok and b = x"00000000";
    -- to_float(max finite)
    -- (2**24-1)*2**104: log2=127 -> field FE, fraction all ones -> 7F7FFFFF
    r := 16777215.0 * 2.0**104;
    z := to_float(r, 8, 23);
    b := std_ulogic_vector(z);
    assert b = x"7F7FFFFF" report "float1: to_float(max finite) got " & to_hstring(b) severity error;
    ok := ok and b = x"7F7FFFFF";
    -- to_float(2**128)
    -- test_boundary :181-182 gives infinity only when log2 > expon_base+1 = 128; log2 = 128 is normal: expon=to_signed(127,8), top flipped -> field FF, fraction 0 -> 7F800000
    r := 2.0**128;
    z := to_float(r, 8, 23);
    b := std_ulogic_vector(z);
    assert b = x"7F800000" report "float1: to_float(2**128) got " & to_hstring(b) severity error;
    ok := ok and b = x"7F800000";
    -- to_float(1.5*2**128)
    -- log2=128 is normal as above, frac=0.5 -> fraction MSB set: field FF, fraction 400000 -> 7FC00000 (the body yields a NaN pattern, not infinity)
    r := 1.5 * 2.0**128;
    z := to_float(r, 8, 23);
    b := std_ulogic_vector(z);
    assert b = x"7FC00000" report "float1: to_float(1.5*2**128) got " & to_hstring(b) severity error;
    ok := ok and b = x"7FC00000";
    -- to_float(2**129)
    -- log2=129 > 128 -> infinity (:181-182) -> 7F800000
    r := 2.0**129;
    z := to_float(r, 8, 23);
    b := std_ulogic_vector(z);
    assert b = x"7F800000" report "float1: to_float(2**129) got " & to_hstring(b) severity error;
    ok := ok and b = x"7F800000";
    -- to_float(-2**129)
    -- -> FF800000 (sign set at :2593)
    r := -2.0**129;
    z := to_float(r, 8, 23);
    b := std_ulogic_vector(z);
    assert b = x"FF800000" report "float1: to_float(-2**129) got " & to_hstring(b) severity error;
    ok := ok and b = x"FF800000";
    -- to_float(0.0)
    -- arg = 0.0 -> btype zero (:161-162), sign '0' -> 00000000
    r := 0.0;
    z := to_float(r, 8, 23);
    b := std_ulogic_vector(z);
    assert b = x"00000000" report "float1: to_float(0.0) got " & to_hstring(b) severity error;
    ok := ok and b = x"00000000";
    -- to_float(-0.0)
    -- the sign test is arg_real < 0.0 (:2592), false for -0.0, so the sign bit stays '0' -> 00000000
    r := 0.0;
    r := -r;
    z := to_float(r, 8, 23);
    b := std_ulogic_vector(z);
    assert b = x"00000000" report "float1: to_float(-0.0) got " & to_hstring(b) severity error;
    ok := ok and b = x"00000000";
    if ok then
      report "PASS";
    end if;
    wait;
  end process;
end architecture t;
