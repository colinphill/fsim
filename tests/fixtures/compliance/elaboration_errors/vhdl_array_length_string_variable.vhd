-- fsim-expect: FSIM-ELAB-VHARRAY-006 top=vhdl_array_length_string_variable std=2008
-- fsim-expect-text: VHDL array assignment requires compatible nominal type and bounds
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2008 10.6.2.1: the value of a variable assignment to an array
-- target has the target's length. A string literal of 3 elements assigned to
-- a BIT_VECTOR(3 downto 0) is an error at elaboration, never resized.
-- Verified on Vivado xsim 2025.2.1: xvhdl accepts, xelab rejects it (VRFC 10-666
-- expression has 3 elements; expected 4).
entity vhdl_array_length_string_variable is
end entity;

architecture sim of vhdl_array_length_string_variable is
begin
  p : process is
    variable v : bit_vector(3 downto 0);
  begin
    v := "101";
    report "PASS";
    wait;
  end process;
end architecture;
