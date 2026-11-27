-- fsim-expect: FSIM-VHDL-TYPE-006 std=2008
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2008 5.3.2.2, 5.4.1, 6.3: the access subtype p4 already
-- constrains its designated subtype, so a further index constraint after
-- its type mark is an error.
entity vhdl_access_subtype_index_constraint_again is
end entity;

architecture a of vhdl_access_subtype_index_constraint_again is
    type ptr is access bit_vector;
    subtype p4 is ptr(3 downto 0);
begin
    process
        variable p : p4(7 downto 0);
    begin
        wait;
    end process;
end architecture;
