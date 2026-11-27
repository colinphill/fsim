-- fsim-expect: FSIM-VHDL-TYPE-001 std=1993
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-1993 7.1, 1076-2019 9.1: the only names that are primaries
-- denote objects or values. The name of the enclosing entity (or
-- architecture) denotes a design unit, so it has no interpretation at
-- compile time (12.5).
entity k4_design_unit_primary is
  type small_int is range 0 to 7;
end entity;

architecture a of k4_design_unit_primary is
  signal s_int : small_int := k4_design_unit_primary;
begin
end architecture;
