-- fsim-expect: FSIM-VHDL-ATTR-001 std=2008
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2019 7.2: each entity designator of an attribute specification
-- denotes a named entity of the specification's entity class.
entity k5_attribute_specification_class is
end entity;

architecture a of k5_attribute_specification_class is
  attribute note : string;
  constant width : integer := 8;
  attribute note of width : signal is "not a signal";
begin
end architecture;
