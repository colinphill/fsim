-- fsim-expect: FSIM-ELAB-VHOPER-002 top=e5_eval_process_constant_division std=2008
-- fsim-expect-text: a VHDL division by the static value zero
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2008 14.5.5 a), 14.4.2.5 b), 9.2.7, 5.2.3.1: a process
-- declarative part is elaborated with the process statement, before
-- simulation starts (14.7.5.2); with N => 0 the initial value 10 / N of the
-- process constant K is an error of the elaboration. Before, fsim ran the
-- other process first and failed at run time (FSIM-RUN-0001). Vivado xsim
-- 2025.2.1: xelab reports the division by zero.
entity e5_eval_process_constant_division_child is
  generic (N : integer := 2);
end entity;

architecture test of e5_eval_process_constant_division_child is
begin
  process
    constant k : integer := 10 / N;
  begin
    report integer'image(k);
    wait;
  end process;
end architecture;

entity e5_eval_process_constant_division is
end entity;

architecture test of e5_eval_process_constant_division is
begin
  process
  begin
    report "other";
    wait;
  end process;
  u : entity work.e5_eval_process_constant_division_child generic map (N => 0);
end architecture;
