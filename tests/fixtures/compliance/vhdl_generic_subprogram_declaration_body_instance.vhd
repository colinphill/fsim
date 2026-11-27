-- fsim: top=vhdl_generic_subprogram_declaration_body_instance(test) std=2019
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2019 4.2.1, 4.4, 4.10: an uninstantiated subprogram declared
-- and then given its body in the same declarative part (of an architecture,
-- of a package body) is one uninstantiated subprogram, which a subprogram
-- instantiation after the body names. Vivado xsim 2025.2.1 analyzes it
-- without error (xvhdl); xelab does not elaborate generic subprograms
-- (XSIM 43-4187), so the printed values are derived from the LRM and not
-- verified on a commercial simulator: pick_int(9) = 9, f = 4.
package vhdl_generic_subprogram_declaration_body_instance_pkg is
    function f return integer;
end package;

package body vhdl_generic_subprogram_declaration_body_instance_pkg is
    function pick generic (type tt) parameter (x : tt) return tt;
    function pick generic (type tt) parameter (x : tt) return tt is
    begin
        return x;
    end function;
    function pick_int is new pick generic map (tt => integer);
    function f return integer is
    begin
        return pick_int(4);
    end function;
end package body;

use work.vhdl_generic_subprogram_declaration_body_instance_pkg.all;

entity vhdl_generic_subprogram_declaration_body_instance is
end entity;

architecture test of vhdl_generic_subprogram_declaration_body_instance is
    function pick generic (type tt) parameter (x : tt) return tt;
    function pick generic (type tt) parameter (x : tt) return tt is
    begin
        return x;
    end function;
    function pick_int is new pick generic map (tt => integer);
begin
    process
    begin
        report "pick_int(9) = " & integer'image(pick_int(9)) & ", f = " & integer'image(f);
        assert pick_int(9) = 9 and f = 4 severity failure;
        report "PASS";
        wait;
    end process;
end architecture;
