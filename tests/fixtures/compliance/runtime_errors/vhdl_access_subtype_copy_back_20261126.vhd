-- fsim-expect-run: top=vhdl_access_subtype_copy_back_20261126 std=2008
-- fsim-expect-text: does not satisfy its access subtype
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2008 4.2.2.2, 5.4.1, 10.6.2.1: the value of an out formal is
-- copied back to the actual, which keeps the subtype of its declaration.
-- Y designates an object of bounds 0 to 3, which an access value of SAP
-- (UAP(3 downto 0)) cannot designate, so the copy back is an error when
-- the call returns. Expected values from the LRM; Vivado xsim 2025.2.1
-- performs no access subtype check and prints the report.
entity vhdl_access_subtype_copy_back_20261126 is
end entity;

architecture test of vhdl_access_subtype_copy_back_20261126 is
    type uap is access bit_vector;
    subtype sap is uap(3 downto 0);
    procedure p(variable y : out uap) is
    begin
        y := new bit_vector'("1010");
    end procedure;
begin
    process
        variable u : sap;
    begin
        p(u);
        report "PASS";
        wait;
    end process;
end architecture;
