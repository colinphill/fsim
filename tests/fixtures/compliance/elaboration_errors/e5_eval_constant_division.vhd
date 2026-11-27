-- fsim-expect: FSIM-ELAB-VHOPER-002 top=e5_eval_constant_division std=2008
-- fsim-expect-text: a VHDL division by the static value zero
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2008 14.4.1, 14.4.2.5 b), 9.2.7, 5.2.3.1: the elaboration of
-- the constant declaration of the architecture evaluates 10 / N; with
-- N => 0 the division cannot deliver a result, an error. The architecture
-- is legal when analyzed (N is not known); the error is reported when the
-- design is elaborated. Before, fsim failed only when the process read K
-- (FSIM-RUN-0001). Vivado xsim 2025.2.1: xelab reports the division by zero.
entity e5_eval_constant_division_child is
  generic (N : integer := 2);
end entity;

architecture test of e5_eval_constant_division_child is
  constant k : integer := 10 / N;
begin
  process
  begin
    report integer'image(k);
    wait;
  end process;
end architecture;

entity e5_eval_constant_division is
end entity;

architecture test of e5_eval_constant_division is
begin
  u : entity work.e5_eval_constant_division_child generic map (N => 0);
end architecture;
