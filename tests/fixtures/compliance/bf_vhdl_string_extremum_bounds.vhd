-- fsim: top=bf_vhdl_string_extremum_bounds std=2008
-- SPDX-License-Identifier: Apache-2.0
-- MAXIMUM and MINIMUM return the value of one of their operands (IEEE 1076-2008 5.3.2.4), with that
-- operand's index range, when they are given two STRING values.
entity bf_vhdl_string_extremum_bounds is
end entity;

architecture test of bf_vhdl_string_extremum_bounds is
  procedure check(s, text : string; left, right : integer; ascending : boolean) is
  begin
    assert s = text and s'left = left and s'right = right and s'ascending = ascending
      report s & integer'image(s'left) & " " & integer'image(s'right) severity failure;
  end procedure;
begin
  process
    variable s : string(1 to 5) := "hello";
    variable d : string(9 downto 5) := "world";
    variable n : integer := 2;
  begin
    n := n + 1;
    check(maximum(s(1 to 2), s(3 to 5)), "llo", 3, 5, true);
    check(maximum(s(1 to n - 1), s(n to 5)), "llo", 3, 5, true);
    check(minimum(s(1 to n - 1), s(n to 5)), "he", 1, 2, true);
    check(minimum(s(1 to 2), s(2 to 5)), "ello", 2, 5, true);
    check(maximum(s(3 to 2), s(5 to 5)), "o", 5, 5, true);
    check(maximum(s, d), "world", 9, 5, false);
    check(minimum(d, s), "hello", 1, 5, true);
    check(maximum(d(7 downto 5), s(n to 5)), "rld", 7, 5, false);
    check(minimum(maximum(s, d), d(8 downto 5)), "orld", 8, 5, false);
    report "PASS";
    wait;
  end process;
end architecture;
