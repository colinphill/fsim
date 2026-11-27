-- fsim-expect: FSIM-VHDL-TYPE-001 std=1993
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2019 16.2.2 (1076-1993 14.1): the prefix of 'BASE is a type or
-- subtype mark. `A'BASE` of the variable A has no interpretation, and so
-- neither has the attribute name `A'BASE'LEFT` whose prefix it is.
entity vhdl_attribute_base_of_object_prefix is
end entity;

architecture a of vhdl_attribute_base_of_object_prefix is
begin
  process
    type ii is range 1 to 1000;
    variable a : ii := 3;
  begin
    assert a'base'left /= 11 severity failure;
    wait;
  end process;
end architecture;
