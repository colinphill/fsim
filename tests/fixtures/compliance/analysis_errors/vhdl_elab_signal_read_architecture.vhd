-- fsim-expect: FSIM-VHDL-ELAB-001 std=2008
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2008 14.4.1 and NOTE 1: the value of an object a primary of an
-- expression of a declarative item denotes is defined when it is read; a
-- signal of the architecture has no value while its declarative part is
-- elaborated, so it cannot initialize a constant there.
entity vhdl_elab_signal_read_architecture is
end entity;

architecture a of vhdl_elab_signal_read_architecture is
  signal s : integer := 3;
  constant c : integer := s;
begin
end architecture;
-- Vivado xsim 2025.2.1 (11-25): only WARNING [VRFC 10-3813] (initialization depends on signal 's'),
-- then elaborates and runs; lax against IEEE 1076-2008 14.4.1. fsim follows the LRM.
