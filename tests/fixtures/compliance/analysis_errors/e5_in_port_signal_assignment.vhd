-- fsim-expect: FSIM-ELAB-VHASSIGN-002 std=2008
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2008 6.5.2, 10.5.2.1: a port of mode in is not updated by a
-- signal assignment; the element of a record port of mode in neither.
-- Vivado xsim 2025.2.1 rejects it too (xvhdl VRFC 10-8825).
package e5_in_port_signal_assignment_types is
  type rec is record
    f : bit;
  end record;
end package;

use work.e5_in_port_signal_assignment_types.all;

entity e5_in_port_signal_assignment is
  port (p : in rec := (f => '0'));
end entity;

architecture a of e5_in_port_signal_assignment is
begin
  process
  begin
    p.f <= '1';
    wait;
  end process;
end architecture;
