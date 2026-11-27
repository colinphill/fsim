-- fsim-expect: FSIM-VHDL-ELAB-001 std=1993
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-1993 12.3 and NOTE: a signal (here a port) cannot be passed as a
-- parameter to a function called during the elaboration of a declarative
-- item, here the bound of a constrained array subtype.
entity vhdl_elab_signal_read_port_function is
  port (p : in integer := 4);
end entity;

architecture a of vhdl_elab_signal_read_port_function is
  function twice(x : integer) return integer is
  begin
    return 2 * x;
  end function;
  subtype word is bit_vector(twice(p) - 1 downto 0);
begin
end architecture;
-- Vivado xsim 2025.2.1 (11-25): only WARNING [VRFC 10-3813] on 'p', then runs; lax against
-- IEEE 1076-1993 12.3. fsim follows the LRM.
