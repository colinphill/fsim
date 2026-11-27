-- fsim-expect-run: top=vhdl_access_subtype_initializer std=2008
-- fsim-expect-text: does not satisfy its access subtype
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2008 5.4.1, 5.3.2.2, 6.4.2.3: the initial value of a variable
-- must belong to its subtype. A variable of an access subtype constrained
-- (3 downto 0), initialized with an access value designating a
-- BIT_VECTOR(0 to 3) object (same length, other index range), is an error.
-- Vivado xsim 2025.2.1 also fails at run time.
entity vhdl_access_subtype_initializer is
end entity;

architecture test of vhdl_access_subtype_initializer is
    type ptr is access bit_vector;
    subtype ptr4 is ptr(3 downto 0);
begin
    process
        variable p : ptr4 := new bit_vector'("1010");
    begin
        report "PASS";
        wait;
    end process;
end architecture;
