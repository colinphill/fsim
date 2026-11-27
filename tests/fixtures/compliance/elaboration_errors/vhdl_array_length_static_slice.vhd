-- fsim-expect: FSIM-ELAB-VHARRAY-006 top=vhdl_array_length_static_slice std=2008
-- fsim-expect-text: VHDL array assignment requires compatible nominal type and bounds
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2008 8.5, 10.6.2.1: the slice w8(2 downto 0) has 3 elements, not
-- the 4 of the target. Verified on Vivado xsim 2025.2.1: xvhdl accepts,
-- xelab rejects it (VRFC 10-666 expression has 3 elements; expected 4).
entity vhdl_array_length_static_slice is
end entity;

architecture sim of vhdl_array_length_static_slice is
begin
  p : process is
    variable v : bit_vector(3 downto 0);
    variable w8 : bit_vector(7 downto 0) := x"A5";
  begin
    v := w8(2 downto 0);
    report "PASS";
    wait;
  end process;
end architecture;
