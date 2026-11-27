-- fsim-expect-run: top=vhdl_access_subtype_allocator_assignment std=2008
-- fsim-expect-text: does not satisfy its access subtype
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2008 5.4.1, 5.3.2.2, 9.3.7: an access value belongs to an access
-- subtype only if it is null or its designated object satisfies the
-- subtype's index constraint, which an array object does only with the same
-- index range. Assigning an access value designating a BIT_VECTOR(7 downto 0)
-- object to a variable of an access subtype constrained (3 downto 0) is an
-- error. Vivado xsim 2025.2.1 also fails at run time.
entity vhdl_access_subtype_allocator_assignment is
end entity;

architecture test of vhdl_access_subtype_allocator_assignment is
    type ptr is access bit_vector;
    subtype ptr4 is ptr(3 downto 0);
begin
    process
        variable p : ptr4;
    begin
        p := new bit_vector(7 downto 0);
        report "PASS";
        wait;
    end process;
end architecture;
