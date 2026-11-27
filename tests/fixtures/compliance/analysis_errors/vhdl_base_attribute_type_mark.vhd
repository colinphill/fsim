-- fsim-expect: FSIM-VHDL-SEM-113 std=2008
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2019 16.2.2: the attribute 'BASE "is allowed only as the
-- prefix of the name of another attribute"; it is no type mark of a
-- subtype indication (6.3).
entity vhdl_base_attribute_type_mark is
end entity;

architecture a of vhdl_base_attribute_type_mark is
  signal s : natural'base;
begin
end architecture;
