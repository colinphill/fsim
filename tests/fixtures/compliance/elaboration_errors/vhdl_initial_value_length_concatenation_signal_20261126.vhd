-- fsim-expect: FSIM-ELAB-VHINIT-002 top=vhdl_initial_value_length_concatenation_signal_20261126 std=2008
-- fsim-expect-text: does not have the length of the object's subtype
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2008 14.4.2.5, 9.2.5: the default value "1" & "01" of a signal
-- of subtype BIT_VECTOR(3 downto 0) is a 3-element array; the implicit
-- subtype conversion never extends it, so the elaboration of the signal
-- declaration is an error, as for a literal of that length.
-- Verified on Vivado xsim 2025.2.1: xelab rejects it (VRFC 10-666).
entity vhdl_initial_value_length_concatenation_signal_20261126 is
end entity;

architecture sim of vhdl_initial_value_length_concatenation_signal_20261126 is
  signal s : bit_vector(3 downto 0) := "1" & "01";
begin
  p : process is
  begin
    report "s=" & to_string(s);
    wait;
  end process;
end architecture;
