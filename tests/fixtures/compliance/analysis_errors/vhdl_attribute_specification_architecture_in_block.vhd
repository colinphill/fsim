-- fsim-expect: FSIM-VHDL-SEM-118 std=2008
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2019 7.2: an attribute specification for an attribute of a
-- design unit appears immediately within the declarative part of that
-- design unit. A block statement's declarative part is not the
-- architecture's, so the specification of the architecture written there
-- is an error.
entity vhdl_attribute_specification_architecture_in_block is
end entity;

architecture a of vhdl_attribute_specification_architecture_in_block is
  attribute r : integer;
begin
  blk : block
    attribute r of a : architecture is 10;
  begin
  end block;
end architecture;
