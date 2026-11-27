-- fsim-expect: FSIM-ELAB-VHINIT-002 top=vhdl_initial_value_length_signal_20261126 std=2008
-- fsim-expect-text: does not have the length of the object's subtype
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2008 14.4.2.5, 10.6.2.1: the default value of a signal of the
-- array subtype BIT_VECTOR(3 downto 0) has its length; the 3-element string
-- literal is an error at elaboration, never folded and extended to 4 bits.
-- Verified on Vivado xsim 2025.2.1: xelab rejects it (VRFC 10-666
-- expression has 3 elements; expected 4).
entity vhdl_initial_value_length_signal_20261126 is
end entity;

architecture sim of vhdl_initial_value_length_signal_20261126 is
  signal s : bit_vector(3 downto 0) := "101";
begin
  p : process is
  begin
    report "s=" & to_string(s);
    wait;
  end process;
end architecture;
