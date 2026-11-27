-- fsim-expect: FSIM-VHDL-ELAB-001 std=2008
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2008 14.4.1 NOTE 1: a signal of a block cannot be referenced in
-- expressions of the declarative items of a process statement within it:
-- the variable's initial value is evaluated during elaboration, before any
-- signal has a value.
entity vhdl_elab_signal_read_process is
end entity;

architecture a of vhdl_elab_signal_read_process is
  signal s : integer := 3;
begin
  process
    variable v : integer := s;
  begin
    report integer'image(v);
    wait;
  end process;
end architecture;
-- Vivado xsim 2025.2.1 (11-25): accepted with no diagnostic (runs, prints 3); lax against
-- IEEE 1076-2008 14.4.1 NOTE 1. fsim follows the LRM.
