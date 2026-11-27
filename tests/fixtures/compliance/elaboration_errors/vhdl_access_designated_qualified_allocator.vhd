-- fsim-expect: FSIM-ELAB-VHACCESS-023 top=vhdl_access_designated_qualified_allocator std=2008
-- fsim-expect-text: does not satisfy the fixed access-subtype bounds
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2008 9.3.7, 5.4.1, 5.3.2.2: an allocator with a qualified
-- expression creates an object constrained by the bounds of its initial
-- value (here 0 to 7); no implicit subtype conversion applies. The access
-- value does not belong to PTR, whose designated subtype is
-- BIT_VECTOR(3 downto 0). The bounds are static, so the design is in error
-- at elaboration (gate BD2 V54, owner decision 11-26; it used to fail when
-- the assignment ran). Vivado xsim 2025.2.1 rejects it at elaboration too
-- (xelab VRFC 10-666: expression has 8 elements; expected 4).
entity vhdl_access_designated_qualified_allocator is
end entity;

architecture test of vhdl_access_designated_qualified_allocator is
    type ptr is access bit_vector(3 downto 0);
begin
    process
        variable p : ptr;
    begin
        p := new bit_vector'("10101010");
        report "PASS";
        wait;
    end process;
end architecture;
