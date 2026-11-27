-- fsim-expect: FSIM-ELAB-VHARRAY-006 top=vhdl_array_length_object_variable std=2008
-- fsim-expect-text: VHDL array assignment requires compatible nominal type and bounds
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2008 10.6.2.1: the value of a variable of the statically
-- constrained subtype BIT_VECTOR(2 downto 0) does not have the length of the
-- BIT_VECTOR(3 downto 0) target.
-- Verified on Vivado xsim 2025.2.1: xvhdl accepts, xelab rejects it (VRFC 10-666
-- expression has 3 elements; expected 4).
entity vhdl_array_length_object_variable is
end entity;

architecture sim of vhdl_array_length_object_variable is
begin
  p : process is
    variable w : bit_vector(2 downto 0) := "101";
    variable v : bit_vector(3 downto 0);
  begin
    v := w;
    report "PASS";
    wait;
  end process;
end architecture;
