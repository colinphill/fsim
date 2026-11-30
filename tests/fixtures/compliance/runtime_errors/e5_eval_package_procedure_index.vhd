-- fsim-expect-run: top=e5_eval_package_procedure_index std=2008
-- fsim-expect-text: fatal[FSIM-RUN-CHECK]: VHDL index is outside the index range of its prefix
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2008 4.9, 8.4, 14.6: in the generic-mapped package (N => 1)
-- the procedure RUN indexes BIT_VECTOR(1 downto 0) with its parameter; the
-- call run(3) evaluates a(3), an error when the call executes, at run time
-- after the report "before". A subprogram body is not evaluated by
-- elaboration (14.4.2.2). Vivado xsim 2025.2.1 folds the call's actual
-- into the body and reports it at elaboration (VRFC 10-923), a data-flow
-- analysis beyond the LRM.
package e5_eval_package_procedure_index_g is
  generic (N : integer := 2);
  procedure run(i : integer);
end package;

package body e5_eval_package_procedure_index_g is
  procedure run(i : integer) is
    variable a : bit_vector(N downto 0);
    variable x : bit;
  begin
    report "before";
    x := a(i);
    report "after";
  end procedure;
end package body;

package e5_eval_package_procedure_index_i is
  new work.e5_eval_package_procedure_index_g generic map (N => 1);

entity e5_eval_package_procedure_index is
end entity;

architecture test of e5_eval_package_procedure_index is
begin
  process
  begin
    work.e5_eval_package_procedure_index_i.run(3);
    wait;
  end process;
end architecture;
