-- fsim-expect-run: top=m45_run_check_division_by_zero std=2008
-- fsim-expect-text: m45_run_check_division_by_zero.vhd:21:5: fatal[FSIM-RUN-CHECK]: VHDL integer division by zero; process 'm45_run_check_division_by_zero.p'
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2008 9.2.7: division of an integer by zero is an error.
-- F-K-V174: one FSIM-RUN-CHECK diagnostic (it was FSIM-RUN-0001). The
-- divisor comes from a signal, so no tool folds it. Vivado xsim 2025.2.1
-- (xelab --rangecheck): reaches PASS without a
-- report (with a static divisor it reports "attempt to divide by 0" at
-- elaboration), a deviation from 9.2.7 that fsim does not follow.
entity m45_run_check_division_by_zero is
end entity;
architecture a of m45_run_check_division_by_zero is
  signal zero : integer := 1;
begin
  zero <= 0 after 1 ns;
  p : process
    variable n : integer := 7;
    variable r : integer;
  begin
    wait for 2 ns;
    r := n / zero;
    report "PASS";
    wait;
  end process;
end architecture;
