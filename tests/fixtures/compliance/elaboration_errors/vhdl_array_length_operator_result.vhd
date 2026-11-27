-- fsim-expect: FSIM-ELAB-VHARRAY-006 top=vhdl_array_length_operator_result std=2008
-- fsim-expect-text: VHDL array assignment requires compatible nominal type and bounds
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2008 10.6.2.1, 16.8.5.2 (NUMERIC_BIT "+"): the sum of an
-- UNSIGNED(2 downto 0) and a NATURAL has 3 elements, not the 4 of the
-- target; the value is never resized. Verified on Vivado xsim 2025.2.1:
-- xvhdl accepts, xelab rejects it (VRFC 10-666 expression has 3 elements;
-- expected 4).
library ieee; use ieee.numeric_bit.all;
entity vhdl_array_length_operator_result is
end entity;

architecture sim of vhdl_array_length_operator_result is
begin
  p : process is
    variable u3 : unsigned(2 downto 0) := "101";
    variable u4 : unsigned(3 downto 0);
  begin
    u4 := u3 + 1;
    report "PASS";
    wait;
  end process;
end architecture;
