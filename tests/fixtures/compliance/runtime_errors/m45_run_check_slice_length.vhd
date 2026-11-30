-- fsim-expect-run: top=m45_run_check_slice_length std=2008
-- fsim-expect-text: m45_run_check_slice_length.vhd:25:5: fatal[FSIM-RUN-CHECK]: VHDL STRING assignment length does not match the constrained target; process 'm45_run_check_slice_length.p'
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2008 10.6.2.1: the slice q.all(1 to 3) has 3 elements and the
-- target t has 2, an error when the assignment executes. F-K-V174: one
-- FSIM-RUN-CHECK diagnostic (it was a failure FSIM-HDL-REPORT line and a
-- FSIM-RUN-ASSERT-0001 line). The bound comes from a signal, so no tool
-- folds it. Vivado xsim 2025.2.1 (xelab --rangecheck): reaches PASS without a
-- report (with a static bound it reports "expression has 3 elements;
-- expected 2" at elaboration), a deviation from 10.6.2.1 that fsim does
-- not follow.
entity m45_run_check_slice_length is
end entity;
architecture a of m45_run_check_slice_length is
  type sp is access string;
  signal five : integer := 0;
begin
  five <= 5 after 1 ns;
  p : process
    variable q : sp;
    variable t : string(1 to 2);
  begin
    q := new string'("abc");
    wait for 2 ns;
    t := q.all(1 to five - 2);
    report "PASS";
    wait;
  end process;
end architecture;
