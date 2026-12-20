-- fsim: top=bf_vhdl_nested_variable_parts std=2008
-- SPDX-License-Identifier: Apache-2.0
-- Parts of a variable below record elements of array elements as assignment targets, out and inout actuals and
-- READ targets: each index evaluated once, the other parts unchanged (IEEE 1076-2008 4.2.2.2, 8.3-8.5, 10.6.2.1).
library std;
use std.textio.all;
entity bf_vhdl_nested_variable_parts is end entity;
architecture sim of bf_vhdl_nested_variable_parts is
  type bin is record
    hits : natural;
    values : integer_vector(0 to 2);
  end record;
  type bins is array (natural range <>) of bin;
  type point is record
    count : natural;
    cross : bins(0 to 1);
    mask : bit_vector(3 downto 0);
  end record;
  type points is array (natural range <>) of point;
  constant blank : point := (0, (others => (0, (others => 0))), "0000");
  procedure set(variable v : out integer; n : integer) is
  begin
    v := n;
  end procedure;
  procedure add(variable v : inout integer; n : integer) is
  begin
    v := v + n;
  end procedure;
  procedure ones(variable v : out bit_vector) is
  begin
    v := (v'range => '1');
  end procedure;
begin
  process
    variable calls : natural := 0;
    impure function next_call(value : natural) return natural is
    begin
      calls := calls + 1;
      return value;
    end function;
    variable p, q : points(0 to 1) := (others => blank);
    variable i, j : natural := 1;
    variable l : line;
    procedure runtime_bounds(n : natural) is
      variable r : points(0 to n - 1) := (others => blank);
      variable t : line;
    begin
      r(i).cross(j).values(i) := 4;
      add(r(next_call(1)).cross(next_call(1)).values(next_call(1)), 5);
      set(r(0).cross(1).hits, 7);
      ones(r(i).mask);
      ones(r(0).mask(2 downto 1));
      write(t, string'("31 1010 8"));
      read(t, r(0).cross(i).values(2));
      read(t, r(i).mask);
      read(t, r(i).count);
      assert calls = 3 and r(1).cross(1).values = (0, 9, 0) and r(0).cross(1) = (7, (0, 0, 31)) severity failure;
      assert r(1).mask = "1010" and r(0).mask = "0110" and r(1).count = 8 and r(0).count = 0 severity failure;
    end procedure;
  begin
    p(i).cross(0).hits := 5;
    p(i).cross(j).values(i) := 6;
    p(i).mask(2 downto 1) := "11";
    p(0).cross(j).values := (1, 2, 3);
    p(i - 1).cross(j - 1).values(1 to 2) := (8, 9);
    assert p(1).cross(0) = (5, (0, 0, 0)) and p(1).cross(1) = (0, (0, 6, 0)) severity failure;
    assert p(1).mask = "0110" and p(0).cross(1) = (0, (1, 2, 3)) and p(0).cross(0) = (0, (0, 8, 9)) severity failure;
    p(next_call(1)).cross(next_call(1)).values(next_call(2)) := 11;
    assert calls = 3 and p(1).cross(1).values = (0, 6, 11) severity failure;
    calls := 0;
    q(1).cross(1).values := (1, 1, 1);
    add(q(next_call(1)).cross(next_call(1)).values(next_call(2)), 41);
    assert calls = 3 and q(1).cross(1).values = (1, 1, 42) severity failure;
    set(q(i).cross(0).hits, 12);
    set(q(1).cross(0).values(1), 13);
    assert q(1).cross(0) = (12, (0, 13, 0)) severity failure;
    ones(q(i).mask);
    ones(q(0).mask(2 downto 1));
    ones(q(i - 1).mask(i downto 0));
    assert q(1).mask = "1111" and q(0).mask = "0111" severity failure;
    -- The index of an out actual is the one at the call, though the procedure changes it.
    i := 0;
    set(p(i).cross(i).values(i), 77);
    add(i, 1);
    assert p(0).cross(0).values = (77, 8, 9) severity failure;
    write(l, string'("21 1001 22"));
    read(l, p(i).cross(i).values(0));
    read(l, p(i).mask);
    read(l, p(0).cross(i).hits);
    assert p(1).cross(1).values = (21, 6, 11) and p(1).mask = "1001" and p(0).cross(1).hits = 22 severity failure;
    calls := 0;
    runtime_bounds(2);
    report "PASS";
    wait;
  end process;
end architecture;
