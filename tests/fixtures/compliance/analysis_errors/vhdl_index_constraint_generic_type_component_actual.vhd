-- fsim-expect: FSIM-VHDL-TYPE-006 std=2008
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2008 5.3.2.2, 6.3, 6.5.7.2: the actual of a component's formal
-- generic type is a subtype indication like any other; WORD_T is already
-- index constrained, so the named association is an error where the generic
-- map is analyzed. Vivado xsim 2025.2.1 also rejects it (VRFC 10-2904,
-- reported by xelab).
entity vhdl_index_constraint_generic_type_component_actual_child is
    generic (type data_t);
end entity;

architecture a of vhdl_index_constraint_generic_type_component_actual_child is
begin
end architecture;

entity vhdl_index_constraint_generic_type_component_actual is
end entity;

architecture a of vhdl_index_constraint_generic_type_component_actual is
    subtype word_t is bit_vector(3 downto 0);
    component vhdl_index_constraint_generic_type_component_actual_child is
        generic (type data_t);
    end component;
begin
    child: vhdl_index_constraint_generic_type_component_actual_child
        generic map (data_t => word_t(1 downto 0));
end architecture;
