-- fsim-expect: FSIM-VHDL-ELAB-001 std=2008
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2008 14.4.1: it is an error if a primary that denotes a shared
-- variable, or a method of the protected type of a shared variable, is
-- evaluated during the elaboration of a declarative item; the initial value
-- of the constant c calls the method get of the shared variable sv.
entity vhdl_elaboration_shared_variable_read is
end entity;

architecture a of vhdl_elaboration_shared_variable_read is
    type counter is protected
        impure function get return integer;
    end protected;
    type counter is protected body
        variable x : integer := 5;
        impure function get return integer is
        begin
            return x;
        end function;
    end protected body;
    shared variable sv : counter;
    constant c : integer := sv.get;
begin
end architecture;
-- Vivado xsim 2025.2.1 (11-25): accepted with no diagnostic; lax against IEEE 1076-2008 14.4.1.
-- fsim follows the LRM.
