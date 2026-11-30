-- fsim-expect-run: top=e5_eval_guarded_executed_index std=2008
-- fsim-expect-text: fatal[FSIM-RUN-CHECK]: VHDL index is outside the index range of its prefix
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2008 8.4, 10.8, 14.7.5.2: with N => 1 the index 3 of a(3) does
-- not belong to the index range 1 downto 0 of a. The indexed name is in an
-- if statement of the process, which elaboration does not evaluate: the
-- error occurs when the assignment is executed, at run time after the
-- report "before" (owner decision 11-26: only expressions elaboration
-- evaluates and statements before a process's first wait, if, case or
-- loop statement are checked before the run). Vivado xsim 2025.2.1
-- evaluates the condition N >= 1 and reports the index at elaboration
-- (VRFC 10-923), a data-flow analysis beyond the LRM.
entity e5_eval_guarded_executed_index_child is
  generic (N : integer := 2);
end entity;

architecture test of e5_eval_guarded_executed_index_child is
begin
  process
    variable a : bit_vector(N downto 0);
    variable x : bit;
  begin
    report "before";
    if N >= 1 then
      x := a(3);
    end if;
    report "after";
    wait;
  end process;
end architecture;

entity e5_eval_guarded_executed_index is
end entity;

architecture test of e5_eval_guarded_executed_index is
begin
  u : entity work.e5_eval_guarded_executed_index_child generic map (N => 1);
end architecture;
