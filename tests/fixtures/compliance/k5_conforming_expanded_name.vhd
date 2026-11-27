-- fsim: top=k5_conforming_expanded_name(a) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2019 4.10, its two allowed variations of lexical conformance:
-- a simple name replaced by an expanded name whose suffix it is, when both
-- denote the same declaration (also within the prefix of a selected name,
-- Note 1), and a numeric literal replaced by one of the same value. Each
-- body (and the full declaration of the deferred constant, 4.8) writes the
-- declaration's subtype through an expanded name or a default expression
-- through another literal of the same value, so it conforms and completes
-- the declaration.
-- Expected values predicted from the LRM; not run on xsim (unverified).
package k5_ce_pkg is
  subtype word is integer range 0 to 1000;
  constant base : word;
  function bump (n : word := 16) return word;
  procedure scale (n : in word; factor : in real := 1.0E1;
                   variable r : out real);
  function pick generic (type T) parameter (x : T; n : word := 2#1010#)
    return word;
end package;
package body k5_ce_pkg is
  constant base : work.k5_ce_pkg.word := 7;
  function bump (n : work.k5_ce_pkg.word := 16#10#)
    return work.k5_ce_pkg.word is
  begin
    return n + base;
  end function;
  procedure scale (n : in work.k5_ce_pkg.word; factor : in real := 10.0;
                   variable r : out real) is
  begin
    r := real(n) * factor;
  end procedure;
  function pick generic (type T) parameter (x : T; n : work.k5_ce_pkg.word := 10)
    return word is
  begin
    return n;
  end function;
end package body;
use work.k5_ce_pkg.all;
entity k5_conforming_expanded_name is end entity;
architecture a of k5_conforming_expanded_name is
  function pick_b is new pick generic map (T => boolean);
begin
  process
    variable r : real;
  begin
    assert base = 7 severity failure;
    assert bump = 23 severity failure;
    assert bump(1) = 8 severity failure;
    scale(3, r => r);
    assert r = 30.0 severity failure;
    assert pick_b(true) = 10 severity failure;
    assert pick_b(false, 4) = 4 severity failure;
    report "PASS";
    wait;
  end process;
end architecture;
