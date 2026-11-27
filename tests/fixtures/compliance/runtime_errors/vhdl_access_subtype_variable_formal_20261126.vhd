-- fsim-expect-run: top=vhdl_access_subtype_variable_formal_20261126 std=2008
-- fsim-expect-text: does not satisfy its access subtype
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2008 4.2.2.2, 5.4.1, 5.3.2.2: the value of an actual of a
-- variable parameter of mode in belongs to the formal's subtype. U
-- designates an object of bounds 0 to 3, which an access value of SAP
-- (UAP(3 downto 0)) cannot designate, so the call is an error when it runs.
-- Expected values from the LRM; Vivado xsim 2025.2.1 performs no access
-- subtype check and prints the report.
entity vhdl_access_subtype_variable_formal_20261126 is
end entity;

architecture test of vhdl_access_subtype_variable_formal_20261126 is
    type uap is access bit_vector;
    subtype sap is uap(3 downto 0);
    procedure p(variable y : in sap) is
    begin
        report "PASS";
    end procedure;
begin
    process
        variable u : uap;
    begin
        u := new bit_vector'("1010");
        p(u);
        wait;
    end process;
end architecture;
