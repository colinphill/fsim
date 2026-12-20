-- fsim-expect-run: top=bf_vhdl_conversion_index_range_constant std=2008
-- fsim-expect-text: VHDL array index range is outside its index subtype
-- SPDX-License-Identifier: Apache-2.0
-- A conversion to an array type whose index range is not defined gives the result the operand's
-- bounds, which belong to the index subtype of the target type (IEEE 1076-2008 9.3.6).
entity bf_vhdl_conversion_index_range_constant is
end entity;

architecture test of bf_vhdl_conversion_index_range_constant is
  type integers is array (integer range <>) of integer;
  type naturals is array (natural range <>) of natural;
  function leftmost(v : naturals) return integer is
  begin
    return v'left;
  end function;
begin
  process
    variable legal : integers(0 to 3) := (1, 2, 3, 4);
    constant outside : integers(-1 to 2) := (1, 2, 3, 4);
  begin
    assert leftmost(naturals(legal)) = 0 report "a legal conversion" severity failure;
    report integer'image(leftmost(naturals(outside)));
    report "a conversion with the bound -1 was accepted";
    wait;
  end process;
end architecture;
