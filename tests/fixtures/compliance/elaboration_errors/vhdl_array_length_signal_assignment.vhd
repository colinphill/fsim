-- fsim-expect: FSIM-ELAB-VHARRAY-006 top=vhdl_array_length_signal_assignment std=2008
-- fsim-expect-text: VHDL array assignment requires compatible nominal type and bounds
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2008 10.5.2.1, 10.6.2.1: the waveform value of a signal
-- assignment to an array signal has the signal's length.
-- Verified on Vivado xsim 2025.2.1: xvhdl accepts, xelab rejects it (VRFC 10-666
-- expression has 3 elements; expected 4).
entity vhdl_array_length_signal_assignment is
end entity;

architecture sim of vhdl_array_length_signal_assignment is
  signal s : bit_vector(3 downto 0);
begin
  p : process is
  begin
    s <= "101";
    report "PASS";
    wait;
  end process;
end architecture;
