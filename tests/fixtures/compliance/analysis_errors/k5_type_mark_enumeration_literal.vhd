-- fsim-expect: FSIM-VHDL-NAME-006 std=2008
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2019 6.3: a type mark denotes a type or a subtype. The type
-- mark of the subtype declaration S denotes the enumeration literal RED.
entity k5_type_mark_enumeration_literal is
end entity;

architecture a of k5_type_mark_enumeration_literal is
  type color is (red, green);
  subtype s is red;
begin
end architecture;
