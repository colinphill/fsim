-- fsim: top=vhdl_dynamic_subtype_default_left_20261127(test) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2008 6.4.2.4, 14.4.2.1, 5.2.1: a variable declared without an
-- initial value takes the leftmost value of its subtype, T'LEFT, whose
-- bounds are evaluated when the subtype declaration, or the declaration of
-- the variable with its own range constraint, is elaborated (from a
-- variable or a formal here). Values verified on Vivado xsim 2025.2.1,
-- except g_inline: xsim returns 0 for a function variable with its own
-- dynamic range constraint, against 6.4.2.4 (its T'LEFT is lo).
entity vhdl_dynamic_subtype_default_left_20261127 is
end entity;

architecture test of vhdl_dynamic_subtype_default_left_20261127 is
  function g_inline(lo : integer) return integer is
    variable v : integer range lo to 10;
  begin
    return v;
  end function;
  function g_named(lo : integer) return integer is
    subtype s is integer range lo to 10;
    variable v : s;
  begin
    return v;
  end function;
begin
  process
    variable h : integer := 3;
    variable y : integer range h to 10;
    variable r : integer;
  begin
    assert y = 3 report "y = " & integer'image(y) severity failure;
    r := g_named(h);
    assert r = 3 report "g_named(h) = " & integer'image(r) severity failure;
    r := g_named(5);
    assert r = 5 report "g_named(5) = " & integer'image(r) severity failure;
    r := g_inline(h);
    assert r = 3 report "g_inline(h) = " & integer'image(r) severity failure;
    r := g_inline(5);
    assert r = 5 report "g_inline(5) = " & integer'image(r) severity failure;
    report "PASS";
    wait;
  end process;
end architecture;
