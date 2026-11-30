-- fsim: top=vhdl_extended_identifier_hiding_20261128(sim) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2019 15.4.3: an extended identifier is distinct from every
-- basic identifier, so \s\ and s are two identifiers even though one is
-- written with the letters of the other. Each declaration keeps its own
-- identifier: an inner declaration of s hides only s, and an inner
-- declaration of \s\ hides only \s\ (12.3); a name denotes the declaration
-- of the identifier it writes (12.4). Forms: a process variable s hiding a
-- package constant s made visible by a use clause while the architecture
-- declares \s\ first (signal and constant), an inner \a\ beside an outer a
-- (and the reverse), a package \u\ beside an architecture u, a loop
-- parameter \i\ beside a constant i, a subprogram parameter \x\ beside a
-- constant x. One assertion per form. Vivado xsim 2025.2.1 passes every
-- check.
package vhdl_extended_identifier_hiding_basic_20261128 is
  constant s : bit := '1';
  constant t : integer := 40;
end package;

package vhdl_extended_identifier_hiding_ext_20261128 is
  constant \u\ : integer := 7;
end package;

use work.vhdl_extended_identifier_hiding_basic_20261128.all;
use work.vhdl_extended_identifier_hiding_ext_20261128.all;

entity vhdl_extended_identifier_hiding_20261128 is
end entity;

architecture sim of vhdl_extended_identifier_hiding_20261128 is
  signal \s\ : bit := '1';
  constant \t\ : integer := 50;
  signal a : bit := '0';
  signal \b\ : bit := '1';
  signal u : integer := 3;
  constant i : integer := 1;
  constant x : integer := 7;
  function scaled(\x\ : integer) return integer is
  begin
    return \x\ * 100 + x;
  end function;
begin
  process
    variable s : bit := '0';
    variable t : integer := 60;
    variable \a\ : bit := '1';
    variable b : bit := '0';
    variable sum : integer := 0;
  begin
    \a\ := '1';
    wait for 1 ns;
    -- the process variable s hides the package constant s; \s\ is the
    -- architecture signal
    assert s = '0' report "FAIL: variable s" severity failure;
    assert \s\ = '1' report "FAIL: signal \s\" severity failure;
    assert t = 60 report "FAIL: variable t" severity failure;
    assert \t\ = 50 report "FAIL: constant \t\" severity failure;
    -- inner \a\ beside outer a, inner b beside outer \b\
    assert a = '0' report "FAIL: signal a" severity failure;
    assert \a\ = '1' report "FAIL: variable \a\" severity failure;
    assert b = '0' report "FAIL: variable b" severity failure;
    assert \b\ = '1' report "FAIL: signal \b\" severity failure;
    -- a package \u\ beside the architecture u
    assert u = 3 report "FAIL: signal u" severity failure;
    assert \u\ = 7 report "FAIL: package \u\" severity failure;
    assert work.vhdl_extended_identifier_hiding_ext_20261128.\u\ = 7
      report "FAIL: selected \u\" severity failure;
    -- a loop parameter \i\ beside the constant i
    for \i\ in 1 to 3 loop
      sum := sum + \i\ * 10 + i;
    end loop;
    assert sum = 63 report "FAIL: loop parameter \i\" severity failure;
    -- a subprogram parameter \x\ beside the constant x
    assert scaled(2) = 207 report "FAIL: parameter \x\" severity failure;
    report "s=" & bit'image(s) & bit'image(\s\) & " t=" & integer'image(t)
      & integer'image(\t\) & " a=" & bit'image(a) & bit'image(\a\)
      & " b=" & bit'image(b) & bit'image(\b\) & " u=" & integer'image(u)
      & integer'image(\u\) & " sum=" & integer'image(sum)
      & " scaled=" & integer'image(scaled(2));
    report "PASS";
    wait;
  end process;
end architecture;
