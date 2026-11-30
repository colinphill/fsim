-- fsim-expect: FSIM-ELAB-VHARRAY-006 std=2008 only
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2008 9.3.3.3, 4.2.2.1, 14.6: a positional aggregate without
-- others has as many elements as associations; the 3-element actual does
-- not belong to the 4-element formal subtype: a length mismatch, not an
-- index without a value. Verified on Vivado xsim 2025.2.1: xelab rejects it
-- (VRFC 10-666 expression has 3 elements; expected 4).
entity vhdl_positional_aggregate_actual_length_20261128 is
end entity;

architecture sim of vhdl_positional_aggregate_actual_length_20261128 is
  procedure p(x : bit_vector(3 downto 0)) is
  begin
    report to_string(x);
  end procedure;
begin
  process is
  begin
    p(('1', '0', '1'));
    report "PASS";
    wait;
  end process;
end architecture;
