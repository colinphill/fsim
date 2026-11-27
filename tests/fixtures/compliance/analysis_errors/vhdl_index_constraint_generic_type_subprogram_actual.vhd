-- fsim-expect: FSIM-VHDL-TYPE-006 std=2008
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2008 4.4, 5.3.2.2, 6.3, 6.5.7.2: the actual of a generic-mapped
-- subprogram's formal generic type is a subtype indication like any other;
-- WORD_T is already index constrained, so the subprogram instantiation is an
-- error. Vivado xsim 2025.2.1 also rejects it (VRFC 10-2904,
-- reported by xelab).
entity vhdl_index_constraint_generic_type_subprogram_actual is
end entity;

architecture a of vhdl_index_constraint_generic_type_subprogram_actual is
    subtype word_t is bit_vector(3 downto 0);
    function id generic (type d) parameter (x : integer) return integer is
    begin
        return x;
    end function;
    function id2 is new id generic map (d => word_t(1 downto 0));
begin
    process
    begin
        report integer'image(id2(3));
        wait;
    end process;
end architecture;
