-- fsim: top=bf_vhdl_alias_view_late_index_types(sim) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- An alias view whose bounds are known only when it is elaborated names
-- elements by position in the object (IEEE 1076-2008 6.6.2, 8.4): for an
-- index type that is a user integer type, an integer subtype or an
-- enumeration type too; its index in an element alias is the written one
-- (6.6.2 c)), and a loop over its 'RANGE walks its own bounds (16.2.3).
entity bf_vhdl_alias_view_late_index_types is end;
architecture sim of bf_vhdl_alias_view_late_index_types is
  type color is (red, green, blue, black, white);
  type carr is array (color range <>) of integer;
  type idx is range 0 to 63;
  type uarr is array (idx range <>) of integer;
  subtype small is integer range 0 to 63;
  type sarr is array (small range <>) of integer;
  type iarr is array (integer range <>) of integer;

  -- A bound from a constant of the subprogram; the element alias's index
  -- is written (static).
  procedure by_length(w : inout iarr) is
    constant len : natural := w'length;
    alias xv : iarr(len - 1 downto 0) is w;
    alias lsb : integer is xv(0);
  begin
    assert lsb = 13 report "by_length read " & integer'image(lsb) severity failure;
    lsb := 91;
  end;

  procedure by_formal(w : inout iarr; vn : in integer) is
    alias aw : iarr(vn + 3 downto vn) is w;
    alias e : integer is aw(5);
  begin
    assert e = 10 report "by_formal read " & integer'image(e) severity failure;
    e := 92;
  end;

  procedure walk(w : inout iarr; vn : in integer; order : out integer; back : out integer) is
    alias aw : iarr(vn to vn + w'length - 1) is w;
  begin
    order := 0;
    for k in aw'range loop
      aw(k) := k;
      order := order * 10 + (k - vn);
    end loop;
    back := 0;
    for k in aw'reverse_range loop
      back := back * 10 + (k - vn);
    end loop;
    aw(vn) := 55;
  end;

  procedure on_subtype(w : inout sarr; vn : in small) is
    alias aw : sarr(vn + 3 downto vn) is w;
  begin
    assert aw(0) = 13 and aw(3) = 10 and aw(1) = 12
      report "on_subtype read " & integer'image(aw(0)) & integer'image(aw(3))
      severity failure;
    aw(0) := 98;
  end;

  procedure on_type(w : inout uarr; vn : in idx) is
    alias aw : uarr(vn to vn + 3) is w;
  begin
    assert aw(vn) = 10 and aw(vn + 2) = 12
      report "on_type read " & integer'image(aw(vn)) severity failure;
    aw(vn + 3) := 97;
  end;

  procedure on_enumeration(w : inout carr; lo : in color) is
    alias aw : carr(lo to color'succ(color'succ(lo))) is w;
  begin
    assert aw(lo) = 10 and aw(color'succ(lo)) = 11
      report "on_enumeration read " & integer'image(aw(lo))
        & integer'image(aw(color'succ(lo))) severity failure;
    aw(color'succ(lo)) := 92;
  end;

  procedure on_enumeration_down(w : inout carr; hi : in color) is
    alias aw : carr(hi downto color'pred(color'pred(hi))) is w;
  begin
    assert aw(hi) = 10 and aw(color'pred(hi)) = 11
      report "on_enumeration_down read " & integer'image(aw(hi)) severity failure;
    assert aw'left = hi and aw'right = color'pred(color'pred(hi)) and aw'length = 3
      and aw'low = color'pred(color'pred(hi)) and aw'high = hi and not aw'ascending
      report "on_enumeration_down bounds " & color'image(aw'left) & " "
        & color'image(aw'right) & integer'image(aw'length) severity failure;
    aw(color'pred(color'pred(hi))) := 93;
  end;
begin
  process
    variable u : iarr(0 to 3) := (10, 11, 12, 13);
    variable order, back : integer;
    variable s : sarr(0 to 3) := (10, 11, 12, 13);
    variable t : uarr(4 to 7) := (10, 11, 12, 13);
    variable c : carr(red to blue) := (10, 11, 12);
  begin
    by_length(u);
    assert u = (10, 11, 12, 91) report "by_length write" severity failure;
    u := (10, 11, 12, 13);
    by_formal(u, 2);
    assert u = (92, 11, 12, 13) report "by_formal write" severity failure;
    walk(u, 2, order, back);
    assert u = (55, 3, 4, 5) report "walk write" severity failure;
    assert order = 123 and back = 3210
      report "walk order " & integer'image(order) & " " & integer'image(back)
      severity failure;
    on_subtype(s, 0);
    assert s = (10, 11, 12, 98) report "on_subtype write" severity failure;
    on_type(t, 20);
    assert t = (10, 11, 12, 97) report "on_type write" severity failure;
    on_enumeration(c, green);
    assert c = (10, 92, 12) report "on_enumeration write" severity failure;
    c := (10, 11, 12);
    on_enumeration_down(c, white);
    assert c = (10, 11, 93) report "on_enumeration_down write" severity failure;
    report "PASS";
    wait;
  end process;
end;
