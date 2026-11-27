-- fsim-expect: FSIM-VHDL-ATTR-001 std=2008
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2019 7.2: the value of an attribute specification has the type
-- of the attribute declaration's type mark.
entity k5_attribute_value_type is
end entity;

architecture a of k5_attribute_value_type is
  attribute depth : integer;
  signal s : bit;
  attribute depth of s : signal is true;
begin
end architecture;
