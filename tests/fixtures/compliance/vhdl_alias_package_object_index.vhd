-- fsim: top=vhdl_alias_package_object_index(test) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2008 6.6.2, 8.3, 12.3: an object alias of an expanded name of a
-- package signal (`alias a is pkg.s`) denotes that whole signal, so an
-- indexed name through the alias (8.4) writes the element of the package's
-- signal; an expanded name and an alias of a package signal denote the
-- package's object even where a declaration of the architecture with the
-- same simple name hides it from direct visibility. Expected values from the
-- LRM; also run on Vivado xsim 2025.2.1 (prints PASS).
package vhdl_alias_package_object_index_pkg is
    signal s : bit_vector(3 downto 0) := "0000";
    signal t : bit_vector(3 downto 0) := "0000";
    signal h : bit_vector(3 downto 0) := "0000";
end package;

use work.vhdl_alias_package_object_index_pkg;

entity vhdl_alias_package_object_index is
end entity;

architecture test of vhdl_alias_package_object_index is
    -- A homograph of the package's h (12.3: it hides only direct visibility).
    signal h : bit_vector(3 downto 0) := "1111";
    alias at is vhdl_alias_package_object_index_pkg.t;
    alias ah is work.vhdl_alias_package_object_index_pkg.h;
begin
    at(2) <= '1';
    ah <= "0101";
    process
        alias a is vhdl_alias_package_object_index_pkg.s;
    begin
        a(1) <= '1';
        wait for 1 ns;
        assert vhdl_alias_package_object_index_pkg.s = "0010" severity failure;
        assert a = "0010" severity failure;
        assert vhdl_alias_package_object_index_pkg.t = "0100" severity failure;
        assert at(2) = '1' severity failure;
        assert work.vhdl_alias_package_object_index_pkg.h = "0101" severity failure;
        assert ah = "0101" severity failure;
        assert h = "1111" severity failure;
        report "PASS";
        wait;
    end process;
end architecture;
