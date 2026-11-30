-- fsim-expect: FSIM-ELAB-VHINIT-002 std=2008 only
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2008 9.3.3.3, 14.4.2.5: a positional aggregate without others
-- has as many elements as associations; five elements do not belong to the
-- variable's 4-element subtype: a length mismatch of the initial value.
-- Verified on Vivado xsim 2025.2.1: xelab rejects it (VRFC 10-666
-- expression has 5 elements; expected 4).
entity vhdl_positional_aggregate_long_initializer_20261128 is
end entity;

architecture sim of vhdl_positional_aggregate_long_initializer_20261128 is
begin
  process is
    variable v : bit_vector(3 downto 0) := ('1', '0', '1', '1', '0');
  begin
    report to_string(v);
    report "PASS";
    wait;
  end process;
end architecture;
