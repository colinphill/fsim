-- fsim: top=vhdl_string_ordering(sim) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2008 9.2.3: the predefined ordering of a one-dimensional array of
-- a discrete type (STRING, and a user array of CHARACTER) is lexicographic
-- from the left element, elements ordered by position, a proper prefix less
-- than the longer array; operands of equal and of different lengths.
-- Expected values from the LRM; not verified on another simulator.
entity vhdl_string_ordering is
end entity;

architecture sim of vhdl_string_ordering is
  type text is array (positive range <>) of character;
begin
  process
    variable a : string(1 to 2) := "ab";
    variable b : string(1 to 2) := "ac";
    variable c : string(1 to 1) := "a";
    variable d : string(5 downto 3) := "ab~";
    variable e : string(1 to 0);
    variable hi : string(1 to 1) := (1 => character'val(200));
    variable t1 : text(1 to 3) := "xyz";
    variable t2 : text(1 to 2) := "xz";
  begin
    assert a < b severity failure;
    assert not (b < a) severity failure;
    assert a <= b and b >= a and b > a severity failure;
    assert a <= a and a >= a and not (a > a) and not (a < a) severity failure;
    assert not (string'("ab") < string'("a")) severity failure;
    assert string'("a") < string'("ab") severity failure;
    assert c < a and a > c severity failure;
    assert a < d and d > a severity failure;
    assert e < c and e <= e and not (e < e) severity failure;
    assert a < hi severity failure;
    assert "abc" > a severity failure;
    assert t1 < t2 and not (t2 <= t1) severity failure;
    report "PASS";
    wait;
  end process;
end architecture;
