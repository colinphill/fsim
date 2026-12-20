-- fsim-expect: FSIM-ELAB-VHARRAY-003 std=2008
-- fsim-expect-text: VHDL array constraint lies outside its index subtype
-- SPDX-License-Identifier: Apache-2.0
-- The index range given to an element of a record is compatible with the element's own index
-- subtype (IEEE 1076-2008 5.3.2.2, 5.3.3).
entity bf_vhdl_element_index_subtype is
end entity;

architecture test of bf_vhdl_element_index_subtype is
  type bits is array (natural range <>) of bit;
  type holder is record
    part : bits;
  end record;
  signal s : holder(part(-1 to 2));
begin
end architecture;
