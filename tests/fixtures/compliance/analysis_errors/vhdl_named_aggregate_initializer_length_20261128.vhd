-- fsim-expect: FSIM-ELAB-VHINIT-002 std=2008 only
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2008 9.3.3.3, 14.4.2.5: a named aggregate without others has
-- the index range of its choices (0 to 2); three elements do not belong to
-- the signal's 4-element subtype: a length mismatch of the initial value.
-- Verified on Vivado xsim 2025.2.1: xelab rejects it (VRFC 10-666
-- expression has 3 elements; expected 4).
entity vhdl_named_aggregate_initializer_length_20261128 is
end entity;

architecture sim of vhdl_named_aggregate_initializer_length_20261128 is
  signal s : bit_vector(3 downto 0) := (0 => '1', 1 => '0', 2 => '1');
begin
  process is
  begin
    report to_string(s);
    report "PASS";
    wait;
  end process;
end architecture;
