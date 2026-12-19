-- fsim: top=bf_vhdl_shaped_enumeration_bound_dimension_two(sim) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- 'LEFT(N), 'RIGHT(N), 'LOW(N) and 'HIGH(N) of an array are values of the
-- index type of dimension N (IEEE 1076-2008 16.2.3), also when only run
-- time gives that dimension's range: TO_STRING of an enumeration bound of
-- dimension 2 is the literal, not the bits of its position.
entity bf_vhdl_shaped_enumeration_bound_dimension_two is
end entity;

architecture sim of bf_vhdl_shaped_enumeration_bound_dimension_two is
  type col is (red, green, blue, black, white, c5, c6, c7);
  type m3 is array (integer range <>, col range <>) of integer;
  type bm is array (integer range <>, bit range <>) of integer;
  function f(a, b : col; l, h : integer) return string is
    variable x : m3(l to h, b downto a);
  begin
    return to_string(x'high(2)) & " " & to_string(x'left(2)) & " "
      & to_string(x'low(2)) & " " & to_string(x'right(2)) & " "
      & to_string(x'high(1));
  end function;
  function g(a, b : bit; l : integer) return string is
    variable y : bm(l to l + 1, a to b);
  begin
    return to_string(y'left(2)) & to_string(y'high(2));
  end function;
begin
  process
  begin
    assert f(green, c6, 3, 5) = "c6 c6 green green 5"
      report "col: " & f(green, c6, 3, 5) severity failure;
    assert g('0', '1', 2) = "01" report "bit: " & g('0', '1', 2) severity failure;
    report "PASS";
    wait;
  end process;
end architecture;
