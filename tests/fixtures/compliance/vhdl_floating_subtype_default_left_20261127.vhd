-- fsim: top=vhdl_floating_subtype_default_left_20261127(sim) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2008 6.4.2.3, 6.5.2, 14.7.3.2: the implicit default value of a
-- signal of a scalar subtype T is T'LEFT. A floating type with its own range
-- (5.2.5.1) and a floating subtype start at the left bound of their range,
-- not at REAL'LEFT, whether the object is a signal, a record or array
-- element, a port, or an out port's driver, whose default value is the
-- driving value of the actual it alone drives.
-- Verified on Vivado xsim 2025.2.1 (same values).
package vfsdl_pkg is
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

use work.vfsdl_pkg.all;
entity vfsdl_sub is
  generic (g : real := 3.25);
  port (
    pi  : in r;
    po  : out r;
    pg  : out real range g to 9.0;
    prs : out rs;
    pb  : out bit_vector(1 downto 0));
end entity;

architecture a of vfsdl_sub is
  signal sg : real range g downto -9.0;
begin
  process
  begin
    assert pi = -1.0 report "FAIL: pi=" & real'image(real(pi)) severity failure;
    assert sg = 1.5 report "FAIL: sg=" & real'image(sg) severity failure;
    wait;
  end process;
end architecture;

use work.vfsdl_pkg.all;
entity vhdl_floating_subtype_default_left_20261127 is
end entity;

architecture sim of vhdl_floating_subtype_default_left_20261127 is
  signal s : r;
  signal sd : rd;
  signal srs : rs;
  signal srr : rr;
  signal sr : rec;
  signal sa : arr;
  signal a2 : r;
  signal a3 : real := 5.0;
  signal a4 : rs := 3.0;
  signal a5 : bit_vector(1 downto 0) := "11";
begin
  u : entity work.vfsdl_sub
    generic map (g => 1.5)
    port map (pi => s, po => a2, pg => a3, prs => a4, pb => a5);

  check : process
  begin
    assert s = -1.0 report "FAIL: s=" & real'image(real(s)) severity failure;
    assert sd = 2.5 report "FAIL: sd=" & real'image(real(sd)) severity failure;
    assert srs = -2.5 report "FAIL: srs=" & real'image(srs) severity failure;
    assert srr = 0.5 report "FAIL: srr=" & real'image(real(srr)) severity failure;
    assert sr.x = -1.0 and sr.y = integer'left and sr.z = real'left
      and sr.w = -2.5
      report "FAIL: sr.x=" & real'image(real(sr.x)) & " sr.z="
        & real'image(sr.z) & " sr.w=" & real'image(sr.w)
      severity failure;
    assert sa(0) = -1.0 and sa(1) = -1.0
      report "FAIL: sa(1)=" & real'image(real(sa(1))) severity failure;
    -- Each actual is driven by its out port alone: its value is the port's
    -- default from initialization on.
    assert a2 = -1.0 report "FAIL: a2=" & real'image(real(a2)) severity failure;
    assert a3 = 1.5 report "FAIL: a3=" & real'image(a3) severity failure;
    assert a4 = -2.5 report "FAIL: a4=" & real'image(a4) severity failure;
    assert a5 = "00" report "FAIL: a5=" & to_string(a5) severity failure;
    report "PASS";
    wait;
  end process;
end architecture;
