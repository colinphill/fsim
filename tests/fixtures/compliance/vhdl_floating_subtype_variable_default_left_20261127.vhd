-- fsim: top=vhdl_floating_subtype_variable_default_left_20261127(sim) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2008 6.4.2.4, 6.4.2.3: the implicit default value of a variable
-- of a scalar subtype T is T'LEFT. A floating type with its own range
-- (5.2.5.1) and a floating subtype start at the left bound of their nearest
-- range, given by a literal or a constant, and so does each such element of
-- a record or array variable; REAL elements start at REAL'LEFT.
-- Verified on Vivado xsim 2025.2.1 (same values).
package vfsvdl_pkg is
  constant c : real := -2.5;
  type r is range -1.0 to 1.0;
  type rd is range 2.5 downto -3.0;
  subtype rs is real range c to 4.0;
  subtype rr is r range 0.5 downto -0.5;
  type rec is record
    x : r;
    y : integer;
    z : real;
    w : rs;
  end record;
  type arr is array (0 to 1) of r;
end package;

use work.vfsvdl_pkg.all;
entity vhdl_floating_subtype_variable_default_left_20261127 is
end entity;

architecture sim of vhdl_floating_subtype_variable_default_left_20261127 is
begin
  check : process
    variable v : r;
    variable vd : rd;
    variable vrs : rs;
    variable vrr : rr;
    variable vr : rec;
    variable va : arr;
  begin
    assert v = -1.0 report "FAIL: v=" & real'image(real(v)) severity failure;
    assert vd = 2.5 report "FAIL: vd=" & real'image(real(vd)) severity failure;
    assert vrs = -2.5 report "FAIL: vrs=" & real'image(vrs) severity failure;
    assert vrr = 0.5 report "FAIL: vrr=" & real'image(real(vrr)) severity failure;
    assert vr.x = -1.0 and vr.y = integer'left and vr.z = real'left
      and vr.w = -2.5
      report "FAIL: vr.x=" & real'image(real(vr.x)) & " vr.z="
        & real'image(vr.z) & " vr.w=" & real'image(vr.w)
      severity failure;
    assert va(0) = -1.0 and va(1) = -1.0
      report "FAIL: va(1)=" & real'image(real(va(1))) severity failure;
    report "PASS";
    wait;
  end process;
end architecture;
