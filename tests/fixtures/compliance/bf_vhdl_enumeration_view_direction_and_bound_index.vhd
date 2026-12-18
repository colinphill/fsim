-- fsim: top=bf_vhdl_enumeration_view_direction_and_bound_index(sim) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- A view of a signal with literal enumeration bounds keeps its own direction
-- (IEEE 1076-2008 6.6.2, 8.4). A bound of an enumeration-indexed object used
-- as an index or a slice bound names that element (16.2.3, 8.4, 8.5), for
-- any position. A bound of a BIT-indexed formal is a BIT (16.2.3). A view
-- bounded by SEVERITY_LEVEL literals of an inout formal is a view (6.6.2).
entity bf_vhdl_enumeration_view_direction_and_bound_index is end;
architecture sim of bf_vhdl_enumeration_view_direction_and_bound_index is
  type charr is array (character range <>) of integer;
  type st is (s0, s1, s2);
  type starr is array (st range <>) of integer;
  type bitarr is array (bit range <>) of integer;
  type sevarr is array (severity_level range <>) of integer;

  signal sc : charr('a' to 'b') := (10, 20);
  alias ac : charr('b' downto 'a') is sc;

  function total(w : starr) return integer is
    variable sum : integer := 0;
  begin
    for i in w'range loop
      sum := sum + w(i);
    end loop;
    return sum;
  end;

  function last(lo, hi : st) return integer is
    variable w : starr(lo to hi) := (others => 7);
  begin
    w(w'right) := 400;
    return total(w(w'left to w'right));
  end;

  function bounds(w : bitarr) return bit_vector is
  begin
    return w'left & w'right;
  end;

  procedure on_severity(w : inout sevarr; got : out integer) is
    alias aw : sevarr(note to error) is w;
  begin
    got := aw(error) * 10 + aw'length;
    aw(note) := 5;
  end;

  function by_literal(w : sevarr) return integer is
    alias aw : sevarr(warning to failure) is w;
  begin
    return aw(error);
  end;
begin
  process
    variable bv : bitarr('0' to '1');
    variable sv : sevarr(warning to failure) := (1, 2, 3);
    variable got : integer;
  begin
    assert ac('b') = 10 and ac('a') = 20
      report "signal view read " & integer'image(ac('b')) & " " & integer'image(ac('a'))
      severity failure;
    ac('b') <= 99;
    wait for 1 ns;
    assert sc = (99, 20) report "signal view write " & integer'image(sc('a')) severity failure;
    assert last(s1, s2) = 407 report "last " & integer'image(last(s1, s2)) severity failure;
    assert last(s0, s2) = 414 report "last s0 " & integer'image(last(s0, s2)) severity failure;
    assert bounds(bv) = "01" and bounds(bv)'length = 2
      report "bounds length " & integer'image(bounds(bv)'length) severity failure;
    on_severity(sv, got);
    assert got = 33 and sv = (5, 2, 3) report "on_severity " & integer'image(got) severity failure;
    assert by_literal(sv) = 2 report "by_literal " & integer'image(by_literal(sv)) severity failure;
    report "PASS";
    wait;
  end process;
end;
