-- fsim-expect: FSIM-VHDL-NAME-003 std=1993
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-1993 6.3: an expanded name whose prefix denotes an entity
-- interface selects only a declaration that occurs immediately within that
-- entity interface; the architecture body's declarations are selectable
-- through the entity name only from VHDL-2008 on (1076-2008 8.3, 12.3).
-- Vivado xsim 2025.2.1 (xvhdl, VHDL-93): VRFC 10-2990 "'outer' is not
-- declared in 'vb3_entity_prefix_architecture_declaration_1993'".
entity vb3_entity_prefix_architecture_declaration_1993 is
end entity;

architecture t of vb3_entity_prefix_architecture_declaration_1993 is
    signal outer : bit := '1';
begin
    process
    begin
        assert vb3_entity_prefix_architecture_declaration_1993.outer = '1' severity failure;
        wait;
    end process;
end architecture;
