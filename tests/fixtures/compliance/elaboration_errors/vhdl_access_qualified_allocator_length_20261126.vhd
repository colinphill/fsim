-- fsim-expect: FSIM-ELAB-VHACCESS-023 top=vhdl_access_qualified_allocator_length_20261126 std=2008
-- fsim-expect-text: does not have the length of its type mark's subtype
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2008 9.3.5, 9.3.7: the qualified expression S30'(V5) converts
-- a five-element value to S30 = BIT_VECTOR(3 downto 0), which has four
-- elements; an array is never resized, and both lengths are static, so the
-- design is in error at elaboration, also for an access type whose
-- designated subtype is unconstrained. Vivado xsim 2025.2.1 rejects it at
-- elaboration too (xelab VRFC 10-666: expression has 5 elements; expected
-- 4).
entity vhdl_access_qualified_allocator_length_20261126 is
end entity;

architecture test of vhdl_access_qualified_allocator_length_20261126 is
    type uap is access bit_vector;
    subtype s30 is bit_vector(3 downto 0);
begin
    process
        variable u : uap;
        variable v5 : bit_vector(4 downto 0) := "10101";
    begin
        u := new s30'(v5);
        report "PASS";
        wait;
    end process;
end architecture;
