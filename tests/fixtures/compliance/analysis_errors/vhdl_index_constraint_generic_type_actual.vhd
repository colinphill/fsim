-- fsim-expect: FSIM-VHDL-TYPE-006 std=2008
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2008 5.3.2.2, 6.3, 6.5.7.2: the subtype indication of a generic
-- type actual is a subtype indication like any other; WORD_T is already
-- index constrained, so the actual is an error where the generic map is
-- analyzed. Vivado xsim 2025.2.1 also rejects it (VRFC 10-2904, "'word_t'
-- already imposes an index constraint", reported by xelab).
entity vhdl_index_constraint_generic_type_actual_child is
    generic (type data_t);
end entity;

architecture a of vhdl_index_constraint_generic_type_actual_child is
begin
end architecture;

entity vhdl_index_constraint_generic_type_actual is
end entity;

architecture a of vhdl_index_constraint_generic_type_actual is
    subtype word_t is bit_vector(3 downto 0);
begin
    child: entity work.vhdl_index_constraint_generic_type_actual_child
        generic map (word_t(1 downto 0));
end architecture;
