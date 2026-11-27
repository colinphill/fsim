-- fsim: top=vb3_package_alias_expanded_name(a) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2019 6.6.1, 6.6.2, 8.3: a nonobject alias of a package (a
-- library unit) is an alternate name of the package, so the alias's simple
-- name as the prefix of a selected name forms an expanded name that denotes
-- a declaration of the package; also through an alias of the alias, and
-- for an alias of STD.STANDARD in a type mark.
-- Run on Vivado xsim 2025.2.1 (xvhdl --2008): PASS.
package vb3_pkp is
    constant pc : integer := 11;
    function twice (x : integer) return integer;
end package;

package body vb3_pkp is
    function twice (x : integer) return integer is
    begin
        return 2 * x;
    end function;
end package body;

entity vb3_package_alias_expanded_name is
end entity;

architecture a of vb3_package_alias_expanded_name is
    alias k is work.vb3_pkp;
    alias kk is k;
    alias s is std.standard;
    constant c : s.integer := 3;
begin
    process
    begin
        assert k.pc = 11 severity failure;
        assert kk.pc = 11 severity failure;
        assert k.twice(k.pc) = 22 severity failure;
        assert c = 3 severity failure;
        report "PASS";
        wait;
    end process;
end architecture;
