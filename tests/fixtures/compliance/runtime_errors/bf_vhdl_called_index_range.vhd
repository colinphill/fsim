-- fsim-expect-run: top=bf_vhdl_called_index_range std=2008
-- fsim-expect-text: VHDL array index range is outside its index subtype
-- SPDX-License-Identifier: Apache-2.0
-- The index range of a variable a call elaborates is compatible with the index subtype of its type
-- (IEEE 1076-2008 5.3.2.2, 14.4.2).
entity bf_vhdl_called_index_range is
end entity;

architecture test of bf_vhdl_called_index_range is
  type bits is array (natural range <>) of bit;
  function elements(first : integer) return integer is
    variable part : bits(first to 2);
  begin
    return part'length;
  end function;
begin
  process
  begin
    report integer'image(elements(0));
    report integer'image(elements(-1));
    wait;
  end process;
end architecture;
