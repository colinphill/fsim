-- fsim-expect: FSIM-ELAB-VHARRAY-006 top=vhdl_array_length_logic_variable std=2008
-- fsim-expect-text: VHDL array assignment requires compatible nominal type and bounds
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2008 10.6.2.1: as vhdl_array_length_string_variable, with a
-- STD_LOGIC_VECTOR(3 downto 0) target (never padded with '0').
-- Verified on Vivado xsim 2025.2.1: xvhdl accepts, xelab rejects it (VRFC 10-666
-- expression has 3 elements; expected 4).
library ieee; use ieee.std_logic_1164.all;
entity vhdl_array_length_logic_variable is
end entity;

architecture sim of vhdl_array_length_logic_variable is
begin
  p : process is
    variable l : std_logic_vector(3 downto 0);
  begin
    l := "101";
    report "PASS";
    wait;
  end process;
end architecture;
