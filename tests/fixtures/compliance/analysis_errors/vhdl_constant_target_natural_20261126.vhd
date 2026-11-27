-- fsim-expect: FSIM-ELAB-VHASSIGN-003 std=2008 once
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2008 10.6.2.1, 6.4.2.2: the target of a variable assignment
-- names a variable; a NATURAL constant whose value a function call gives
-- is not one. Vivado xsim 2025.2.1 rejects it (VRFC 10-2977).
entity vhdl_constant_target_natural_20261126 is
end entity;

architecture a of vhdl_constant_target_natural_20261126 is
    function f(x : integer) return integer is
    begin
        return x;
    end function;
begin
    process
        constant k : natural := f(2);
    begin
        k := k + 1;
        wait;
    end process;
end architecture;
