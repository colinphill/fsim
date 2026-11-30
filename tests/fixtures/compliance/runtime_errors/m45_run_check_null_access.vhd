-- fsim-expect-run: top=m45_run_check_null_access std=2008
-- fsim-expect-text: m45_run_check_null_access.vhd:19:10: fatal[FSIM-RUN-CHECK]: VHDL access dereference used a null, stale, or foreign handle; process 'm45_run_check_null_access.p'
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2008 8.3: p.all of the null access value q is an error.
-- F-K-V174: one FSIM-RUN-CHECK diagnostic (it was FSIM-RUN-ASSERT-0001
-- with "SimIR process N, instruction M:"). Vivado xsim 2025.2.1 (xelab
-- --rangecheck): reaches PASS without a
-- report, a deviation from 8.3 that fsim does not follow.
entity m45_run_check_null_access is
end entity;
architecture a of m45_run_check_null_access is
  type ip is access integer;
begin
  p : process
    variable q : ip;
    variable k : integer;
  begin
    wait for 1 ns;
    k := q.all;
    report "PASS";
    wait;
  end process;
end architecture;
