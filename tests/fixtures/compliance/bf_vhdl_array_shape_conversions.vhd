-- fsim: top=bf_vhdl_array_shape_conversions std=2008
-- SPDX-License-Identifier: Apache-2.0
-- An array value converts to a subtype of the same lengths in every dimension
-- whatever its bounds and directions, element by element from the left; a
-- mismatch in a statement that is not executed is no error (IEEE 1076-2008
-- 9.3.6, 10.6.2.1).
entity bf_vhdl_array_shape_conversions is
end entity;

architecture test of bf_vhdl_array_shape_conversions is
  type grid is array (natural range <>, natural range <>) of integer;
  subtype two_by_three is grid(0 to 1, 0 to 2);
  subtype three_by_two is grid(0 to 2, 0 to 1);
  subtype moved is grid(5 downto 4, 7 to 9);
  type holder is record
    cells : two_by_three;
  end record;

  function corner (value : two_by_three) return integer is
  begin
    return value(1, 2);
  end function;
  function rebound (value : grid) return two_by_three is
  begin
    return value;
  end function;
  procedure fill (variable value : out two_by_three) is
  begin
    value := ((7, 8, 9), (10, 11, 12));
  end procedure;

  signal source : moved := ((1, 2, 3), (4, 5, 6));
  signal sink : two_by_three;
begin
  sink <= source;

  process
    variable here : two_by_three;
    variable there : moved;
    variable other : three_by_two := ((1, 2), (3, 4), (5, 6));
    variable kept : holder;
    variable never : boolean := false;
  begin
    there := ((1, 2, 3), (4, 5, 6));
    here := there;
    assert here(0, 2) = 3 and here(1, 0) = 4 report "assignment" severity failure;
    assert corner(there) = 6 report "actual" severity failure;
    assert rebound(there)(1, 1) = 5 report "result" severity failure;
    fill(there);
    assert there(5, 7) = 7 and there(4, 9) = 12 report "out actual" severity failure;
    kept := (cells => there);
    assert kept.cells(1, 2) = 12 report "element" severity failure;
    if never then
      here := other;
      kept := (cells => other);
    end if;
    wait for 1 ns;
    assert sink(0, 0) = 1 and sink(1, 2) = 6 report "signal" severity failure;
    report "PASS";
    wait;
  end process;
end architecture;
