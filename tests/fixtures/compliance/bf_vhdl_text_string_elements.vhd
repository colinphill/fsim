-- fsim: top=bf_vhdl_text_string_elements std=2008
-- SPDX-License-Identifier: Apache-2.0
-- A STRING held as text as a record or array element: in an aggregate, as the actual of an out or inout
-- formal, and as a READ target (IEEE 1076-2008 4.2.2.2, 8.3, 8.4, 9.3.3.1, 10.6.2.1, 16.4).
library std;
use std.textio.all;
entity bf_vhdl_text_string_elements is end entity;
architecture sim of bf_vhdl_text_string_elements is
  type node is record
    name : string(1 to 6);
    count : natural;
  end record;
  type open_node is record
    name : string;
    count : natural;
  end record;
  type nodes is array (natural range <>) of node;
  -- A null slice selects nothing, wherever its bounds lie (8.5).
  function null_slices(n : natural; s : string) return string is
    variable v : string(1 to s'length) := s;
    variable e : string(1 to 0);
  begin
    v(n to 4) := e;
    v(n to 4) := (others => 'x');
    v(n + 10 to n) := "";
    return v;
  end function;
  -- A string element of an array whose bounds only run time gives.
  function row_fill(n, k : natural) return string is
    variable r : nodes(0 to n + 1) := (others => ("......", 0));
    constant e : string := "ab";
  begin
    r(k).name(1 to n + 1) := (others => 'q');
    r(k).name(9 to n) := (others => 'x');
    r(k).name(n + 4 to 6) := (e'range => 'z');
    return r(0).name & r(1).name & r(2).name;
  end function;
  impure function twice(s : string) return string is
  begin
    return s & s;
  end function;
  procedure fill(variable s : out string; c : character) is
  begin
    s := (s'range => c);
  end procedure;
  procedure swap_ends(variable s : inout string) is
    variable first : character;
  begin
    first := s(s'left);
    s(s'left) := s(s'right);
    s(s'right) := first;
  end procedure;
begin
  process
    variable calls : natural := 0;
    variable v : node;
    variable o : open_node(name(1 to 6));
    variable a : nodes(0 to 2);
    variable i : integer := 123456;
    variable l : line;
    variable c : string(1 to 2) := "xy";
    variable good : boolean;
    procedure runtime_bounds(n : natural) is
      variable r : nodes(0 to n - 1);
      variable rl : line;
    begin
      r(1) := (l.all, 5);
      assert r(1).name = "line12" and r(1).count = 5 severity failure;
      fill(r(0).name, 'q');
      swap_ends(r(1).name);
      assert r(0).name = "qqqqqq" and r(1).name = "2ine1l" severity failure;
      write(rl, string'("window"));
      read(rl, r(0).name);
      assert r(0).name = "window" and r(1).count = 5 severity failure;
    end procedure;
    impure function next_index return natural is
    begin
      calls := calls + 1;
      return calls;
    end function;
  begin
    write(l, string'("line12"));
    v := (integer'image(i), 1);
    assert v.name = "123456" and v.count = 1 severity failure;
    v := (to_string(i + 1), 2);
    assert v.name = "123457" severity failure;
    v := (l.all, 3);
    assert v.name = "line12" and v = (l.all, 3) and v /= (l.all, 4) severity failure;
    v := (c & l(1 to 4), 4);
    assert v.name = "xyline" severity failure;
    v := (twice(c) & c, 5);
    assert v.name = "xyxyxy" severity failure;
    v := (justify(c, right, 6), 6);
    assert v.name = "    xy" severity failure;
    v := (count => 7, name => justify(justified => left, value => c, field => 6));
    assert v.name = "xy    " and v.count = 7 severity failure;
    o := (justify(string'("top"), left, 6), 8);
    assert o = (justify(string'("top"), left, 6), 8) and o.name = "top   " severity failure;
    a := ((l.all, 1), (twice("abc"), 2), ("pqrstu", 3));
    assert a(0).name = "line12" and a(1).name = "abcabc" and a(2).name = "pqrstu" severity failure;
    fill(a(next_index).name, 'z');
    assert calls = 1 and a(1).name = "zzzzzz" and a(1).count = 2 and a(2).name = "pqrstu" severity failure;
    swap_ends(a(next_index).name);
    assert calls = 2 and a(2).name = "uqrstp" and a(2).count = 3 severity failure;
    fill(v.name, 'w');
    assert v.name = "wwwwww" and v.count = 7 severity failure;
    runtime_bounds(2);
    deallocate(l);
    write(l, string'("first.second"));
    read(l, v.name);
    assert v.name = "first." and v.count = 7 severity failure;
    read(l, a(0).name, good);
    assert good and a(0).name = "second" and a(0).count = 1 severity failure;
    read(l, a(1).name, good);
    assert not good and a(1).count = 2 and a(0).name = "second" severity failure;
    -- OTHERS takes the length of a slice with run-time bounds (9.3.3.3).
    v := ("abcdef", 9);
    v.name(v.count - 7 to 4) := (others => 'q');
    assert v.name = "aqqqef" and v.count = 9 severity failure;
    v.name(v.count to 4) := (others => 'x');
    assert v.name = "aqqqef" severity failure;
    a(v.count - 8).name(v.count - 8 to 2) := (others => v.name(6));
    assert a(1).name = "ffzzzz" and a(1).count = 2 and a(0).name = "second"
      report a(1).name severity failure;
    assert null_slices(5, "abcdef") = "abcdef" and null_slices(9, "abcdef") = "abcdef"
      report null_slices(9, "abcdef") severity failure;
    c(v.count to 1) := (others => 'x');
    assert c = "xy" report c severity failure;
    deallocate(l);
    write(l, string'("line"));
    l(v.count to 2) := (others => 'x');
    assert l.all = "line" report l.all severity failure;
    assert row_fill(1, 1) = "......qq..zz......" report row_fill(1, 1) severity failure;
    report "PASS";
    wait;
  end process;
end architecture;
