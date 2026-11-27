-- fsim-expect-run: top=vhdl_process_late_static_slice_20261126 std=2008
-- fsim-expect-text: VHDL slice bounds lie outside the index range of its prefix
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2008 8.5: "It is an error if either of the bounds of the
-- discrete range does not belong to the index range of the prefixing
-- array, unless the slice is a null slice", a condition of the evaluation
-- of the slice name. The slice v(5 to 6) of BIT_VECTOR(0 to 3) follows the
-- process's first wait statement, so it is evaluated only when the process
-- resumes (10.2, 14.7.5): a run-time error after the report "before", not
-- an elaboration error (owner decision 11-26: only expressions evaluated by
-- elaboration or by a process before its first wait, if, case, loop or
-- call statement are reported before the run). Vivado xsim 2025.2.1
-- reports it at elaboration (VRFC 10-975), a data-flow analysis beyond the
-- LRM's evaluation order.
entity vhdl_process_late_static_slice_20261126 is
end entity;

architecture sim of vhdl_process_late_static_slice_20261126 is
begin
  process is
    variable v : bit_vector(0 to 3) := "1010";
    variable w : bit_vector(0 to 1);
  begin
    report "before";
    wait for 1 ns;
    w := v(5 to 6);
    report "after";
    wait;
  end process;
end architecture;
