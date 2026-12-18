-- fsim: top=bf_vhdl_alias_view_enumeration_function_bounds(sim) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- A view with bounds known only when it is elaborated, of an array whose
-- index type is an enumeration type, names elements by position (IEEE
-- 1076-2008 6.6.2, 8.4): in a function (a constant-class formal) too, its
-- own bounds as indexes, its attributes of the index type (16.2.3).
entity bf_vhdl_alias_view_enumeration_function_bounds is end;
architecture sim of bf_vhdl_alias_view_enumeration_function_bounds is
  type st is (s0, s1, s2, s3, s4, s5);
  type starr is array (st range <>) of integer;

  function in_function(w : starr; hi : st) return integer is
    alias aw : starr(hi downto st'pred(st'pred(hi))) is w;
  begin
    return aw(st'pred(hi)) * 100 + aw(aw'right);
  end;

  procedure own_bounds(w : inout starr; lo : in st) is
    alias aw : starr(lo to st'succ(st'succ(lo))) is w;
  begin
    assert aw'left = lo and aw'high = st'succ(st'succ(lo)) and aw'length = 3
      report "own_bounds attributes" severity failure;
    aw(aw'right) := 72;
    aw(aw'low) := 70;
  end;
begin
  process
    variable a : starr(s3 downto s1) := (10, 11, 12);
    variable b : starr(s1 to s3) := (10, 11, 12);
  begin
    assert in_function(a, s5) = 1112 and in_function(b, s4) = 1112
      report "in_function " & integer'image(in_function(a, s5)) & " "
        & integer'image(in_function(b, s4)) severity failure;
    own_bounds(b, s2);
    assert b = (70, 11, 72) report "own_bounds write" severity failure;
    report "PASS";
    wait;
  end process;
end;
