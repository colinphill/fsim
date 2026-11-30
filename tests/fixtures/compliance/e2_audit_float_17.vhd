-- fsim: top=e2_audit_float_17(t) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2019 G.5 float_generic_pkg (ieee.float_pkg) at formats other than
-- binary32 (F-E2-181): float64, float128 and float(5 downto -10) values of the
-- operators, the named arithmetic (rem, mod, sqrt, reciprocal, dividebyp2,
-- mac, scalb, nextafter, copysign, maximum, minimum), the conversions
-- (to_float of REAL/INTEGER/SIGNED, resize, to_float32/64/128, to_integer,
-- to_real, logb), the constants and the relations. Every expected value is the
-- package body's (third_party/ieee-1076-2019/ieee/float_generic_pkg-body.vhdl),
-- confirmed on Vivado xsim 2025.2.1.
library ieee;
use ieee.std_logic_1164.all;
use ieee.numeric_std.all;
use ieee.float_pkg.all;

entity e2_audit_float_17 is
end entity e2_audit_float_17;

architecture t of e2_audit_float_17 is
begin
  process
    variable ok : boolean := true;
    variable a, b : float64;
    variable q, p : float128;
    variable s : float32;
    variable h : float(5 downto -10);
    variable i : integer;
    variable r : real;
    procedure check(name : string; got, want : std_ulogic_vector) is
    begin
      assert got = want
        report "float17: " & name & " got " & to_hstring(got) & " want " & to_hstring(want)
        severity error;
      ok := ok and got = want;
    end procedure;
    procedure check(name : string; got, want : integer) is
    begin
      assert got = want
        report "float17: " & name & " got " & integer'image(got) & " want " & integer'image(want)
        severity error;
      ok := ok and got = want;
    end procedure;
    procedure check(name : string; got, want : boolean) is
    begin
      assert got = want
        report "float17: " & name & " got " & boolean'image(got)
        severity error;
      ok := ok and got = want;
    end procedure;
  begin
    a := to_float(1.5, 11, 52);
    b := to_float(3.0, 11, 52);
    -- ---- float64 (11 downto -52) ----
    check("a", to_slv(a), x"3FF8000000000000");
    check("b", to_slv(b), x"4008000000000000");
    check("add", to_slv(a + b), x"4012000000000000");
    check("sub", to_slv(a - b), x"BFF8000000000000");
    check("mul", to_slv(a * b), x"4012000000000000");
    check("div", to_slv(a / b), x"3FE0000000000000");
    check("neg", to_slv(- a), x"BFF8000000000000");
    check("abs", to_slv(abs (a - b)), x"3FF8000000000000");
    check("rem", to_slv(to_float(7.5, 11, 52) rem to_float(2.0, 11, 52)), x"3FF8000000000000");
    check("mod", to_slv(to_float(-7.5, 11, 52) mod to_float(2.0, 11, 52)), x"3FE0000000000000");
    check("sqrt", to_slv(sqrt(to_float(2.0, 11, 52))), x"3FF6A09E667F3BCC");
    check("plus real", to_slv(a + 2.5), x"4010000000000000");
    check("times integer", to_slv(a * 3), x"4012000000000000");
    check("to_float integer", to_slv(to_float(-7, 11, 52)), x"C01C000000000000");
    check("to_float real", to_slv(to_float(0.1, 11, 52)), x"3FB999999999999A");
    check("to_float denormal", to_slv(to_float(1.0e-310, 11, 52)), x"000012688B70E62B");
    check("to_float signed", to_slv(to_float(signed'("10000000011"), 11, 52)), x"C08FE80000000000");
    check("reciprocal", to_slv(reciprocal(b)), x"3FD5555555555555");
    check("dividebyp2", to_slv(dividebyp2(b, to_float(4.0, 11, 52))), x"3FE8000000000000");
    check("mac", to_slv(mac(a, b, to_float(0.25, 11, 52))), x"4013000000000000");
    check("maximum", to_slv(maximum(a, b)), x"4008000000000000");
    check("minimum", to_slv(minimum(a, b)), x"3FF8000000000000");
    check("scalb", to_slv(scalb(a, 3)), x"4028000000000000");
    check("nextafter", to_slv(nextafter(a, b)), x"3FF8000000000001");
    check("copysign", to_slv(copysign(a, - b)), x"BFF8000000000000");
    check("qnanfp", to_slv(qnanfp(11, 52)), x"7FF0000000000001");
    check("pos_inffp", to_slv(pos_inffp(11, 52)), x"7FF0000000000000");
    check("neg_zerofp", to_slv(neg_zerofp(11, 52)), x"8000000000000000");
    check("overflow", to_slv(a * to_float(1.0e300, 11, 52) * to_float(1.0e300, 11, 52)), x"7FF0000000000000");
    check("to_float64", to_slv(to_float64(to_float(0.1, 8, 23))), x"3FB99999A0000000");
    s := to_float32(to_float(0.1, 11, 52));
    check("to_float32", to_slv(s), x"3DCCCCCD");
    s := resize(to_float(1.0e100, 11, 52), 8, 23);
    check("resize overflow", to_slv(s), x"7F800000");
    check("to_integer tie", to_integer(to_float(-2.5, 11, 52)), -2);
    check("to_integer", to_integer(to_float(123456.75, 11, 52)), 123457);
    r := to_real(to_float(0.1, 11, 52));
    check("to_real", r = 0.1, true);
    check("logb", logb(to_float(1000.0, 11, 52)), 9);
    check("eq", a = b, false);
    check("eq self", a = a, true);
    check("ne", a /= b, true);
    check("lt", a < b, true);
    check("lt reverse", b < a, false);
    check("le", a <= a, true);
    check("le reverse", b <= a, false);
    check("gt", b > a, true);
    check("ge", a >= b, false);
    check("lt negative", - b < - a, true);
    check("classfp normal", classfp(- a) = neg_normal, true);
    check("classfp denormal", classfp(to_float(1.0e-310, 11, 52)) = pos_denormal, true);
    check("isnan", isnan(qnanfp(11, 52)), true);
    check("isnan number", isnan(a), false);
    check("finite", finite(pos_inffp(11, 52)), true);
    -- ---- float128 (15 downto -112) ----
    q := to_float(1.5, 15, 112);
    p := to_float(3.0, 15, 112);
    check("q", to_slv(q), x"3FFF8000000000000000000000000000");
    check("q add", to_slv(q + p), x"40012000000000000000000000000000");
    check("q mul", to_slv(q * p), x"40012000000000000000000000000000");
    check("q div", to_slv(q / p), x"3FFE0000000000000000000000000000");
    check("q sub", to_slv(q - p), x"BFFF8000000000000000000000000000");
    check("q sqrt", to_slv(sqrt(to_float(2.0, 15, 112))), x"3FFF6A09E667F3BCC908B2FB1366EA95");
    check("q to_float integer", to_slv(to_float(123456789, 15, 112)), x"4019D6F3454000000000000000000000");
    check("to_float128", to_slv(to_float128(to_float(0.1, 11, 52))), x"3FFB999999999999A000000000000000");
    check("q to_float64", to_slv(to_float64(q / p)), x"3FE0000000000000");
    check("q to_integer", to_integer(q * p), 4);
    check("q lt", q < p, true);
    check("q eq", q = p, false);
    -- ---- float (5 downto -10) ----
    h := to_float(0.333, 5, 10);
    check("h", to_slv(h), x"3554");
    check("h add", to_slv(h + h), x"3954");
    check("h mul", to_slv(h * to_float(100.0, 5, 10)), x"502A");
    -- test_boundary (:2586-2600): 70000.0 is below 2**(bias+2), its
    -- exponent field all ones.
    check("h above", to_slv(to_float(70000.0, 5, 10)), x"7C46");
    check("h denormal", to_slv(to_float(1.0e-6, 5, 10)), x"0011");
    r := to_real(h);
    check("h to_real", r = 0.3330078125, true);
    if ok then
      report "PASS";
    end if;
    wait;
  end process;
end architecture t;
