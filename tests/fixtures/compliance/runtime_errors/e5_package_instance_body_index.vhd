-- fsim-expect-run: top=e5_package_instance_body_index std=2008
-- fsim-expect-text: fatal[FSIM-RUN-CHECK]: VHDL index is outside the index range of its prefix
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2008 4.9, 14.2, 14.4.1, 8.4: the generic-mapped package of a
-- package instantiation is elaborated with its actuals; in the copy of the
-- package body, N is 1, so the variable is BIT_VECTOR(1 downto 0) and the
-- index 3 does not belong to its index range. The indexed name is in a
-- procedure body, which elaboration does not evaluate (14.4.2.2): the error
-- occurs when the procedure executes, at run time (owner decision 11-26;
-- before: FSIM-ELAB-VHARRAYSEL-003 at elaboration). Vivado xsim 2025.2.1
-- folds the call and reports it at elaboration (VRFC 10-923), a data-flow
-- analysis beyond the LRM.
package e5_package_instance_body_index_g is
  generic (N : integer := 2);
  procedure run;
end package;

package body e5_package_instance_body_index_g is
  procedure run is
    variable a : bit_vector(N downto 0);
    variable x : bit;
  begin
    x := a(3);
  end procedure;
end package body;

package e5_package_instance_body_index_i is
  new work.e5_package_instance_body_index_g generic map (N => 1);

entity e5_package_instance_body_index is
end entity;

architecture test of e5_package_instance_body_index is
begin
  process
  begin
    work.e5_package_instance_body_index_i.run;
    wait;
  end process;
end architecture;
