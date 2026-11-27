-- fsim-expect: FSIM-ELAB-VHASSIGN-003 std=2008
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2008 6.5.2, 10.6.2.1: a variable parameter of mode in is not
-- updated by a variable assignment.
-- Vivado xsim 2025.2.1 rejects it too (xvhdl VRFC 10-8825).
entity e5_in_mode_variable_parameter_assignment is
end entity;

architecture a of e5_in_mode_variable_parameter_assignment is
  procedure q(variable x : in integer) is
  begin
    x := 1;
  end procedure;
begin
  process
    variable v : integer;
  begin
    q(v);
    wait;
  end process;
end architecture;
