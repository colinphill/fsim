-- fsim-expect-run: top=e5_package_body_divide_by_zero_tb std=2008
-- fsim-expect-text: VHDL integer division by zero
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2008 9.2.7, 5.2.3.1: 1 / 0 in the package body procedure is an
-- error of the evaluation of the division, when the procedure executes
-- (run, at run time). A subprogram body is not evaluated by elaboration
-- (14.4.2.2) and 9.4.1 makes no error of the analysis; owner decision
-- 11-26 (before: rejected at compile, FSIM-ELAB-VHOPER-002). Vivado xsim
-- 2025.2.1 folds the call and reports it at elaboration (VRFC 10-346), a
-- data-flow analysis beyond the LRM.
package e5_package_body_divide_by_zero is
  procedure run;
end package;

package body e5_package_body_divide_by_zero is
  procedure run is
    variable v : integer;
  begin
    v := 1 / 0;
  end procedure;
end package body;

entity e5_package_body_divide_by_zero_tb is
end entity;

architecture a of e5_package_body_divide_by_zero_tb is
begin
  process
  begin
    work.e5_package_body_divide_by_zero.run;
    wait;
  end process;
end architecture;
