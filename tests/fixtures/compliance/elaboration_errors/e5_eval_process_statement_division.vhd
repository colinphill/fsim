-- fsim-expect: FSIM-ELAB-VHOPER-002 top=e5_eval_process_statement_division std=2008
-- fsim-expect-text: a VHDL division by the static value zero
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2008 14.7.5.2, 9.2.7, 5.2.3.1: at the initialization of the
-- simulation every process runs until it suspends, so the first statement
-- of the process statement part, before any wait, if, case or loop
-- statement, is certainly evaluated; with N => 0 the division 10 / N in it
-- is an error, reported when the design is elaborated. Before, fsim failed
-- at run time (FSIM-RUN-0001). Vivado xsim 2025.2.1: xelab reports the
-- division by zero.
entity e5_eval_process_statement_division_child is
  generic (N : integer := 2);
end entity;

architecture test of e5_eval_process_statement_division_child is
begin
  process
    variable k : integer;
  begin
    k := 10 / N;
    report "ran";
    wait;
  end process;
end architecture;

entity e5_eval_process_statement_division is
end entity;

architecture test of e5_eval_process_statement_division is
begin
  u : entity work.e5_eval_process_statement_division_child generic map (N => 0);
end architecture;
