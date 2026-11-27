-- fsim-expect: FSIM-VHDL-TYPE-006 std=2008
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2008 5.3.2.2, 5.4.1, 6.3: an index constraint after the type mark
-- of an access type applies to its designated subtype, which must then be an
-- unconstrained array subtype; the designated subtype of ptr is already
-- BIT_VECTOR(3 downto 0).
entity vhdl_access_index_constraint_constrained is
end entity;

architecture a of vhdl_access_index_constraint_constrained is
    type ptr is access bit_vector(3 downto 0);
    subtype p8 is ptr(7 downto 0);
begin
end architecture;
