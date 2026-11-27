-- fsim-expect: FSIM-VHDL-TYPE-006 std=2008
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2008 5.3.2.2, 6.3: an index constraint follows only a type mark
-- of an unconstrained array type; FIXED_T is a constrained array type.
entity vhdl_index_constraint_constrained_array_type is
end entity;

architecture a of vhdl_index_constraint_constrained_array_type is
    type fixed_t is array (3 downto 0) of bit;
    subtype half_t is fixed_t(1 downto 0);
begin
end architecture;
