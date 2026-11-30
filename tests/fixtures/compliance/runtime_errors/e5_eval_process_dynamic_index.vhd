-- fsim-expect-run: top=e5_eval_process_dynamic_index std=2008
-- fsim-expect-text: fatal[FSIM-RUN-CHECK]: VHDL index is outside the index range of its prefix
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2008 8.4: the index value 3 of a(i) does not belong to the
-- index range 1 downto 0 of a (N => 1), an error when the indexed name is
-- evaluated: at run time, after the report "before". The index is the
-- value of a variable, not a static expression; nothing is reported before
-- the run (owner decision 11-26). Vivado xsim 2025.2.1 folds the variable's
-- value and reports it at elaboration (VRFC 10-923), a data-flow analysis
-- beyond the LRM's static expressions (9.4).
entity e5_eval_process_dynamic_index_child is
  generic (N : integer := 2);
end entity;

architecture test of e5_eval_process_dynamic_index_child is
begin
  process
    variable a : bit_vector(N downto 0);
    variable x : bit;
    variable i : integer := 3;
  begin
    report "before";
    x := a(i);
    report "after";
    wait;
  end process;
end architecture;

entity e5_eval_process_dynamic_index is
end entity;

architecture test of e5_eval_process_dynamic_index is
begin
  u : entity work.e5_eval_process_dynamic_index_child generic map (N => 1);
end architecture;
