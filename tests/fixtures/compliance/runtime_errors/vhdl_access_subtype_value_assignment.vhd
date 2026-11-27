-- fsim-expect-run: top=vhdl_access_subtype_value_assignment std=2008
-- fsim-expect-text: does not satisfy its access subtype
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2008 5.4.1, 5.3.2.2: an access value belongs to an access
-- subtype only if it is null or its designated object satisfies the
-- subtype's index constraint. Assigning a value of subtype PTR8 (an object
-- of index range 7 downto 0) to a variable of subtype PTR4 (3 downto 0) is
-- an error. Vivado xsim 2025.2.1 also fails at run time.
entity vhdl_access_subtype_value_assignment is
end entity;

architecture test of vhdl_access_subtype_value_assignment is
    type ptr is access bit_vector;
    subtype ptr4 is ptr(3 downto 0);
    subtype ptr8 is ptr(7 downto 0);
begin
    process
        variable p : ptr4;
        variable q : ptr8 := new bit_vector(7 downto 0);
    begin
        p := q;
        report "PASS";
        wait;
    end process;
end architecture;
