-- fsim-expect: FSIM-VHDL-NAME-004 std=2008
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2019 12.3: two attribute declarations of one identifier
-- (basic identifiers ignore letter case, 15.4.2) immediately within the
-- same declarative region are homographs, which is an error.
entity vhdl_attribute_declaration_homograph is
end entity;

architecture a of vhdl_attribute_declaration_homograph is
  attribute weight : integer;
  attribute WEIGHT : bit;
begin
end architecture;
