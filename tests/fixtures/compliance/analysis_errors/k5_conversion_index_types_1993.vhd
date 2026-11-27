-- fsim-expect: FSIM-VHDL-CONV-002 std=1993
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-1993 7.3.5: array types are closely related only when their
-- index types at each position are the same or closely related; an
-- enumeration index type and an integer one are neither.
entity k5_conversion_index_types_1993 is
end entity;

architecture a of k5_conversion_index_types_1993 is
  type colour is (red, green);
  type by_colour is array (colour) of bit;
  type by_number is array (0 to 1) of bit;
begin
  process
    variable c : by_colour;
    variable n : by_number;
  begin
    n := by_number(c);
    wait;
  end process;
end architecture;
