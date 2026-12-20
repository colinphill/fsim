-- fsim-expect: FSIM-ELAB-VHARRAY-003 std=2008
-- fsim-expect-text: VHDL array constraint lies outside its index subtype
-- SPDX-License-Identifier: Apache-2.0
-- The index subtype of BIT_VECTOR is NATURAL, also where the vector is the element of an array type
-- (IEEE 1076-2008 5.3.2.2, 16.3).
entity bf_vhdl_standard_element_index_range is
end entity;

architecture test of bf_vhdl_standard_element_index_range is
  type rows is array (positive range <>) of bit_vector;
begin
  process
    variable table : rows(1 to 2)(-1 to 2);
  begin
    table(1)(0) := '1';
    wait;
  end process;
end architecture;
