-- fsim-expect: FSIM-VHDL-TYPE-005 std=2008
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2019 5.2.1, 6.3: the bounds of a range constraint in a subtype
-- indication are of the base type of the type mark, and a range is a
-- range of a scalar type. BIT_VECTOR is an array type: it is constrained
-- by an index constraint, BIT_VECTOR(0 TO 3), not by RANGE 0 TO 3.
entity k5_array_range_constraint is
end entity;

architecture a of k5_array_range_constraint is
  subtype s is bit_vector range 0 to 3;
begin
end architecture;
