-- fsim-expect: FSIM-ELAB-VHACCESS-023 top=vhdl_access_qualified_allocator_type_mark_20261126 std=2008
-- fsim-expect-text: explicit VHDL allocator bounds do not match the designated subtype
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2008 9.3.5, 9.3.7, 5.4.1: the qualified expression S14'("1010")
-- converts its operand to S14 = BIT_VECTOR(1 to 4), so the allocator
-- creates an object of bounds 1 to 4, which an access value of PTR
-- (designated subtype BIT_VECTOR(3 downto 0)) cannot designate. The bounds
-- are static: an error at elaboration. Vivado xsim 2025.2.1 accepts the
-- design and keeps the bounds 1 to 4 for the object (not in the LRM), so
-- this expectation is LRM-derived.
entity vhdl_access_qualified_allocator_type_mark_20261126 is
end entity;

architecture test of vhdl_access_qualified_allocator_type_mark_20261126 is
    type ptr is access bit_vector(3 downto 0);
    subtype s14 is bit_vector(1 to 4);
begin
    process
        variable p : ptr;
    begin
        p := new s14'("1010");
        report "PASS";
        wait;
    end process;
end architecture;
