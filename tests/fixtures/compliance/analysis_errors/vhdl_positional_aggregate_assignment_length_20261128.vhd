-- fsim-expect: FSIM-ELAB-VHARRAY-006 std=2008 only
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2008 9.3.3.3, 10.6.2.1: a positional aggregate without others
-- has as many elements as associations; the 3-element value of the variable
-- assignment does not have the 4-element target's length.
-- Verified on Vivado xsim 2025.2.1: xelab rejects it (VRFC 10-666
-- expression has 3 elements; expected 4).
entity vhdl_positional_aggregate_assignment_length_20261128 is
end entity;

architecture sim of vhdl_positional_aggregate_assignment_length_20261128 is
begin
  process is
    variable v : bit_vector(3 downto 0);
  begin
    v := ('1', '0', '1');
    report to_string(v);
    report "PASS";
    wait;
  end process;
end architecture;
