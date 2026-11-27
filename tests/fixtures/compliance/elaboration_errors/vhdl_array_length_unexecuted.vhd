-- fsim-expect: FSIM-ELAB-VHARRAY-006 top=vhdl_array_length_unexecuted std=2008
-- fsim-expect-text: VHDL array assignment requires compatible nominal type and bounds
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2008 10.6.2.1 (owner decision 11-26): a value of another static
-- length is an error at elaboration even when the statement never runs.
-- Verified on Vivado xsim 2025.2.1: xvhdl accepts, xelab rejects it (VRFC 10-666
-- expression has 3 elements; expected 4).
entity vhdl_array_length_unexecuted is
end entity;

architecture sim of vhdl_array_length_unexecuted is
begin
  p : process is
    variable v : bit_vector(3 downto 0);
  begin
    if now > 1 ms then
      v := "101";
    end if;
    report "PASS";
    wait;
  end process;
end architecture;
