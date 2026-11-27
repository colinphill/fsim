-- fsim-expect: FSIM-VHDL-TYPE-006 std=2008
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2008 5.3.2.2, 6.3: an index constraint follows only a type mark
-- of an array type (or of an access type designating one); INT is an
-- integer type, constrained by a range constraint.
entity vhdl_index_constraint_scalar_type is
end entity;

architecture a of vhdl_index_constraint_scalar_type is
    type int is range 0 to 9;
    subtype s is int(0 to 3);
begin
end architecture;
