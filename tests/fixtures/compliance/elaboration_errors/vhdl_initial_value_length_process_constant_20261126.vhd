-- fsim-expect: FSIM-ELAB-VHINIT-002 top=vhdl_initial_value_length_process_constant_20261126 std=2008
-- fsim-expect-text: does not have the length of the object's subtype
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2008 14.4.2.5, 10.6.2.1: the value of a process constant of the
-- array subtype BIT_VECTOR(3 downto 0) has its length; the value of the
-- 3-element constant b3 is an error at elaboration, never extended.
-- Verified on Vivado xsim 2025.2.1: xelab rejects it (VRFC 10-666
-- expression has 3 elements; expected 4).
entity vhdl_initial_value_length_process_constant_20261126 is
end entity;

architecture sim of vhdl_initial_value_length_process_constant_20261126 is
  constant b3 : bit_vector(2 downto 0) := "101";
begin
  p : process is
    constant c : bit_vector(3 downto 0) := b3;
  begin
    report "c=" & to_string(c);
    wait;
  end process;
end architecture;
