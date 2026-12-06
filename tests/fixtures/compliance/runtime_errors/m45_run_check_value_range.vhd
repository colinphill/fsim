-- fsim-expect-run: top=m45_run_check_value_range std=2008
-- fsim-expect-text: m45_run_check_value_range.vhd:18:5: fatal[FSIM-RUN-CHECK]: VHDL value outside of the INTEGER subtype range 0 to 2147483647 (value -1); process 'm45_run_check_value_range.p'
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2008 14.7.3, 10.6.2.1: n - 1 = -1 does not belong to NATURAL,
-- an error when the assignment executes. F-K-V174: every VHDL run-time
-- check fails with one FSIM-RUN-CHECK diagnostic at the statement that made
-- the check (it was FSIM-RUN-0001 "SimIR process N, instruction M: ..."
-- with no location). Vivado xsim 2025.2.1 (xelab --rangecheck): "runtime
-- range check value -1 is out of valid range 0 to 2147483647".
entity m45_run_check_value_range is
end entity;
architecture a of m45_run_check_value_range is
begin
  p : process
    variable n : natural := 0;
  begin
    wait for 1 ns;
    n := n - 1;
    report "PASS";
    wait;
  end process;
end architecture;
