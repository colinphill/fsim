-- fsim-expect: FSIM-ELAB-VHINIT-002 top=vhdl_array_length_variable_initializer std=2008
-- fsim-expect-text: does not have the length of the object's subtype
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2008 14.4.2.5, 10.6.2.1: the initial value of a variable of an
-- array subtype has the subtype's length.
-- Verified on Vivado xsim 2025.2.1: xvhdl accepts, xelab rejects it (VRFC 10-666
-- expression has 3 elements; expected 4).
entity vhdl_array_length_variable_initializer is
end entity;

architecture sim of vhdl_array_length_variable_initializer is
begin
  p : process is
    variable i : bit_vector(3 downto 0) := "101";
  begin
    report "PASS";
    wait;
  end process;
end architecture;
