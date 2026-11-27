-- fsim-expect: FSIM-ELAB-VHASSIGN-003 std=2008 once
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2008 10.6.2.1, 6.4.2.2: the target of a variable assignment
-- names a variable; a BOOLEAN constant is not one. Vivado xsim 2025.2.1
-- rejects it (VRFC 10-2977).
entity vhdl_constant_target_boolean_20261126 is
end entity;

architecture a of vhdl_constant_target_boolean_20261126 is
begin
    process
        constant done : boolean := true;
    begin
        done := false;
        wait;
    end process;
end architecture;
