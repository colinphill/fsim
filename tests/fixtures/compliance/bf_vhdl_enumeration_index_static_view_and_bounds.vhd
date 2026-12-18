-- fsim: top=bf_vhdl_enumeration_index_static_view_and_bounds(sim) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- A view with static bounds of a formal of an array type indexed by
-- CHARACTER or BOOLEAN names elements by position (IEEE 1076-2008 6.6.2,
-- 8.4). A bound attribute of an object indexed by BIT is a BIT (16.2.3):
-- one element when concatenated (9.2.5).
entity bf_vhdl_enumeration_index_static_view_and_bounds is end;
architecture sim of bf_vhdl_enumeration_index_static_view_and_bounds is
  type carr is array (character range <>) of integer;
  type barr is array (boolean range <>) of integer;
  type bitarr is array (bit range <>) of integer;

  procedure on_character(w : inout carr; got : out integer) is
    alias aw : carr('b' to 'c') is w;
  begin
    got := aw('c') * 10 + aw'length;
    aw('b') := 5;
  end;

  procedure on_boolean(w : inout barr; got : out integer) is
    alias aw : barr(false to true) is w;
  begin
    got := aw(true);
    aw(false) := 6;
  end;

  function bounds(b : bit) return bit_vector is
    variable w : bitarr(b to '1');
  begin
    return w'left & w'right;
  end;

  function left_image(b : bit) return string is
    variable w : bitarr(b to '1');
  begin
    return bit'image(w'left);
  end;
begin
  process
    variable c : carr('d' downto 'c') := (7, 8);
    variable bd : barr(true downto false) := (10, 11);
    variable got : integer;
  begin
    on_character(c, got);
    assert got = 82 and c = (5, 8)
      report "on_character " & integer'image(got) severity failure;
    on_boolean(bd, got);
    assert got = 11 and bd = (6, 11)
      report "on_boolean " & integer'image(got) severity failure;
    assert bounds('0') = "01" and bounds('0')'length = 2
      report "bounds length " & integer'image(bounds('0')'length) severity failure;
    assert left_image('1') = "'1'" report "left_image " & left_image('1') severity failure;
    report "PASS";
    wait;
  end process;
end;
