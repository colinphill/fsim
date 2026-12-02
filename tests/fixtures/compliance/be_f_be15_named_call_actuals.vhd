-- fsim: top=be_f_be15_named_call_actuals(t) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2008 6.5.7.1, 4.2.2.1: a named association binds its actual to
-- the formal it names, in any order. Found F-BE-15: a call whose actuals
-- were static (literals, constants) folded at elaboration with its actuals
-- bound by position, so h(y => 1, a => 2) gave 12 instead of 21, silently.
-- Covers literal, variable and signal actuals, constants, concurrent
-- assignments, package, architecture and process functions, mixed
-- positional/named association, defaults and an extended formal.
-- Vivado xsim 2025.2.1 passes.
package be_f_be15_p is
  function hp(a : integer; y : integer) return integer;
end package;
package body be_f_be15_p is
  function hp(a : integer; y : integer) return integer is
  begin
    return a * 10 + y;
  end function;
end package body;

use work.be_f_be15_p.all;
entity be_f_be15_named_call_actuals is
end entity;

architecture t of be_f_be15_named_call_actuals is
  function h(a : integer; y : integer) return integer is
  begin
    return a * 10 + y;
  end function;
  function hv(a : integer; y : integer) return integer is
    variable r : integer;
  begin
    r := a * 10 + y;
    return r;
  end function;
  function hd(a : integer; y : integer := 7) return integer is
  begin
    return a * 10 + y;
  end function;
  function \Lf.q\(\A.x\ : integer; y : integer) return integer is
  begin
    return \A.x\ * 10 + y;
  end function;
  constant c : integer := h(y => 1, a => 2);
  signal s : integer := 0;
  signal one : integer := 1;
  signal two : integer := 2;
begin
  s <= h(y => 1, a => 2);
  process
    function hl(a : integer; y : integer) return integer is
    begin
      return a - y;
    end function;
    variable o, w : integer;
  begin
    o := 1;
    w := 2;
    wait for 1 ns;
    assert c = 21 report "FAIL: constant" severity failure;
    assert s = 21 report "FAIL: concurrent assignment" severity failure;
    assert h(y => 1, a => 2) = 21 report "FAIL: literals" severity failure;
    assert h(y => o, a => w) = 21 report "FAIL: variables" severity failure;
    assert h(y => one, a => two) = 21 report "FAIL: signals" severity failure;
    assert hv(y => 1, a => 2) = 21 report "FAIL: variable body" severity failure;
    assert hp(y => 1, a => 2) = 21 report "FAIL: package function" severity failure;
    assert hl(y => 1, a => 2) = 1 report "FAIL: process function" severity failure;
    assert hd(a => 2) = 27 report "FAIL: default" severity failure;
    assert hd(y => 3, a => 2) = 23 report "FAIL: default given" severity failure;
    assert h(2, y => 1) = 21 report "FAIL: mixed" severity failure;
    assert \Lf.q\(y => 1, \A.x\ => 2) = 21 report "FAIL: extended formal" severity failure;
    report "PASS";
    wait;
  end process;
end architecture;
