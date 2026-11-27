-- fsim-expect: FSIM-ELAB-VHARRAY-006 top=vhdl_array_length_logical_operator std=2008
-- fsim-expect-text: VHDL array assignment requires compatible nominal type and bounds
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2008 9.2.2, 10.6.2.1: the predefined "and" of two
-- BIT_VECTOR(2 downto 0) values has 3 elements, not the 4 of the target;
-- the value is never resized. Verified on Vivado xsim 2025.2.1: xvhdl
-- accepts, xelab rejects it (VRFC 10-666 expression has 3 elements;
-- expected 4).
entity vhdl_array_length_logical_operator is
end entity;

architecture sim of vhdl_array_length_logical_operator is
begin
  p : process is
    variable w3 : bit_vector(2 downto 0) := "101";
    variable v : bit_vector(3 downto 0);
  begin
    v := w3 and "011";
    report "PASS";
    wait;
  end process;
end architecture;
