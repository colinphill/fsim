-- fsim-expect: FSIM-ELAB-VHARRAY-006 top=vhdl_procedure_actual_length_20261128 std=2008 only
-- fsim-expect-text: does not have the formal's length
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2008 12.5, 4.2.2.1, 14.6: overload resolution does not read
-- array lengths, so p is the procedure called; the 3-element actual does not
-- belong to the 4-element formal subtype: a length mismatch, not a call
-- matching no overload. Verified on Vivado xsim 2025.2.1: xelab rejects it
-- (VRFC 10-666 expression has 3 elements; expected 4).
entity vhdl_procedure_actual_length_20261128 is
end entity;

architecture sim of vhdl_procedure_actual_length_20261128 is
  procedure p(x : bit_vector(3 downto 0)) is
  begin
    report to_string(x);
  end procedure;
begin
  process is
  begin
    p("101");
    report "PASS";
    wait;
  end process;
end architecture;
