-- fsim: top=vhdl_alias_package_variable_index_1993(test) std=1993
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-1993 4.3.3.1, 6.3, 6.4: an object alias of an expanded name of a
-- package shared variable (`alias a is pkg.v`) denotes that whole variable,
-- so an indexed name through the alias writes the element of the package's
-- variable. Expected values from the LRM; also run on Vivado xsim 2025.2.1
-- (prints PASS).
package vhdl_alias_package_variable_index_1993_pkg is
    shared variable v : bit_vector(3 downto 0) := "0000";
end package;

use work.vhdl_alias_package_variable_index_1993_pkg;

entity vhdl_alias_package_variable_index_1993 is
end entity;

architecture test of vhdl_alias_package_variable_index_1993 is
begin
    process
        alias a is vhdl_alias_package_variable_index_1993_pkg.v;
    begin
        a(2) := '1';
        assert vhdl_alias_package_variable_index_1993_pkg.v = "0100" severity failure;
        assert a(2) = '1' severity failure;
        report "PASS";
        wait;
    end process;
end architecture;
