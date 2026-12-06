-- fsim: top=bf_uvvm_real_times_physical(test) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2008 9.2.7: "*" of a physical value and a REAL, and "/" of a
-- physical value by a REAL, have the physical type. Here the REAL is known
-- only at run time and the result is negative, negative zero, or not a
-- whole number of primary units. UVVM's clock_generator_vvc waits for a sum
-- of such TIME products (its jitter).
-- The value is Tp'Val(INTEGER(REAL(Tp'Pos(P)) * F)) (9.2.7), and the
-- conversion rounds to the nearest integer (9.3.6). A value exactly half way
-- may round either way, so this fixture checks no such value.
-- Checked on nvc 1.23.1: PASS. Vivado xsim 2025.2.1: FAIL "rounding of
-- 1.8 um" (xsim truncates toward zero: 0.6 um gives 0 um).
entity bf_uvvm_real_times_physical is
end entity;

architecture test of bf_uvvm_real_times_physical is
  type distance is range -1000000 to 1000000
    units
      um;
      mm = 1000 um;
    end units;
begin
  process
    variable r : real := 0.25;
    variable h : real := 0.5;
    variable z : real := 0.0;
    variable two : time := 2 ns;
    variable d : distance := 3 um;
    variable t : time;
    variable x : distance;
  begin
    t := (r - 0.5) * two;
    assert t = -500 ps report "FAIL negative product" severity failure;
    t := two * (r - 0.75);
    assert t = -1 ns report "FAIL negative product, REAL on the right"
      severity failure;
    t := two / (r - 0.5);
    assert t = -8 ns report "FAIL negative quotient" severity failure;
    t := (z * (-1.0)) * two;
    assert t = 0 fs report "FAIL negative zero product" severity failure;
    t := r * two;
    assert t = 500 ps report "FAIL positive product" severity failure;
    t := two - (r - 0.5) * two + (h - 0.75) * two;
    assert t = 2 ns report "FAIL sum of products" severity failure;
    x := (h + 0.1) * d;
    assert x = 2 um report "FAIL rounding of 1.8 um" severity failure;
    x := d * (0.1 - h);
    assert x = -1 um report "FAIL rounding of -1.2 um" severity failure;
    x := d * (-h - 0.1);
    assert x = -2 um report "FAIL rounding of -1.8 um" severity failure;
    x := d / 4.0;
    assert x = 1 um report "FAIL rounding of 0.75 um" severity failure;
    x := (0.1 * h) * d;
    assert x = 0 um report "FAIL rounding of 0.15 um" severity failure;
    x := d * (r - 1.0) * 1000.0;
    -- The products associate left: -2.25 um rounds to -2 um first.
    assert x = -2000 um report "FAIL product of products" severity failure;
    report "PASS";
    wait;
  end process;
end architecture;
