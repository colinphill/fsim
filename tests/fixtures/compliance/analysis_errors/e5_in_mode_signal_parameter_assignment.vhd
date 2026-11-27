-- fsim-expect: FSIM-ELAB-VHASSIGN-002 std=2008
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2008 6.5.2, 10.5.2.1: a signal parameter of mode in is not
-- updated by a signal assignment.
-- Vivado xsim 2025.2.1 rejects it too (xvhdl VRFC 10-8825).
entity e5_in_mode_signal_parameter_assignment is
end entity;

architecture a of e5_in_mode_signal_parameter_assignment is
  signal s : bit;
  procedure q(signal x : in bit) is
  begin
    x <= '1';
  end procedure;
begin
  process
  begin
    q(s);
    wait;
  end process;
end architecture;
