-- fsim: top=vhdl_string_ordering_formals(sim) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2008 9.2.3: the predefined ordering of STRING is lexicographic
-- from the left element, CHARACTER elements ordered by position, a proper
-- prefix less than the longer string; here on unconstrained STRING formals
-- whose actuals are slices of run-time length (4.2.2.2: the formals take the
-- actuals' bounds). 9.2.5: A & B of such formals is their concatenation.
-- Expected values from the LRM; not verified on another simulator.
entity vhdl_string_ordering_formals is
end entity;

architecture sim of vhdl_string_ordering_formals is
  function less(a : string; b : string) return boolean is
  begin
    return a < b;
  end function;
  function less_equal(a : string; b : string) return boolean is
  begin
    return a <= b;
  end function;
  function greater(a : string; b : string) return boolean is
  begin
    return a > b;
  end function;
  function at_least(a : string; b : string) return boolean is
  begin
    return a >= b;
  end function;
  function cat(a : string; b : string) return string is
  begin
    return a & b;
  end function;
begin
  process
    variable n : integer := 3;
    variable v : string(1 to 6) := "abcdef";
  begin
    -- "abc" < "bcd"
    assert less(v(1 to n), v(2 to n + 1)) severity failure;
    assert not less(v(2 to n + 1), v(1 to n)) severity failure;
    -- "ab" < "abc": a proper prefix is less
    assert less(v(1 to n - 1), v(1 to n)) severity failure;
    assert not less(v(1 to n), v(1 to n - 1)) severity failure;
    -- equal values
    assert not less(v(1 to n), v(1 to n)) severity failure;
    assert less_equal(v(1 to n), v(1 to n)) severity failure;
    assert at_least(v(1 to n), v(1 to n)) severity failure;
    -- "c" > "abcdef"
    assert greater(v(n to n), v(1 to 6)) severity failure;
    assert not greater(v(1 to n), v(1 to n)) severity failure;
    -- a null string is less than any other string
    assert less(v(n + 1 to n), v(1 to 1)) severity failure;
    assert less_equal(v(n + 1 to n), v(n + 1 to n)) severity failure;
    -- against a literal and a static object
    assert less(v(1 to n), "abd") severity failure;
    assert at_least("abcdef", v(1 to n)) severity failure;
    assert cat(v(1 to n), v(n to 5)) = "abccde" severity failure;
    assert cat(v(1 to n), v(n to 5))'length = 6 severity failure;
    report "PASS";
    wait;
  end process;
end architecture;
