-- fsim-expect: FSIM-ELAB-VHACCESS-023 top=vhdl_access_qualified_allocator_bounds_20261126 std=2008
-- fsim-expect-text: does not satisfy the fixed access-subtype bounds
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2008 9.3.7, 9.3.2, 5.4.1, 5.3.2.2: the qualified expression
-- BIT_VECTOR'("1010") has the bounds 0 to 3 (NATURAL'LEFT upward); the
-- allocator creates an object of those bounds, and an access value of PTR
-- designates objects of BIT_VECTOR(3 downto 0) only. The bounds are static:
-- an error at elaboration. Vivado xsim 2025.2.1 accepts the design and
-- gives the object the designated bounds 0 to 3 relabelled (b(1) = '0');
-- that implicit conversion is not in the LRM, so this expectation is
-- LRM-derived.
entity vhdl_access_qualified_allocator_bounds_20261126 is
end entity;

architecture test of vhdl_access_qualified_allocator_bounds_20261126 is
    type ptr is access bit_vector(3 downto 0);
begin
    process
        variable p : ptr;
    begin
        p := new bit_vector'("1010");
        report "PASS";
        wait;
    end process;
end architecture;
