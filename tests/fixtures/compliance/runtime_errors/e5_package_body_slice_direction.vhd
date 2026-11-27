-- fsim-expect-run: top=e5_package_body_slice_direction_tb std=2008
-- fsim-expect-text: VHDL slice bounds lie outside the index range of its prefix
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2008 8.5: it is an error if the direction of the discrete range
-- of a slice is not that of the prefix's index range; a(0 to 1) of
-- a : BIT_VECTOR(3 downto 0) is evaluated when the package body procedure
-- executes (run, at run time). A subprogram body is not evaluated by
-- elaboration (14.4.2.2) and 9.4.1 makes no error of the analysis; owner
-- decision 11-26 (before: rejected at compile, FSIM-ELAB-VHARRAYSEL-004).
-- Vivado xsim 2025.2.1 folds the call and reports it at elaboration
-- (VRFC 10-1378), a data-flow analysis beyond the LRM.
package e5_package_body_slice_direction is
  procedure run;
end package;

package body e5_package_body_slice_direction is
  procedure run is
    variable a : bit_vector(3 downto 0);
    variable b : bit_vector(1 downto 0);
  begin
    b := a(0 to 1);
  end procedure;
end package body;

entity e5_package_body_slice_direction_tb is
end entity;

architecture a of e5_package_body_slice_direction_tb is
begin
  process
  begin
    work.e5_package_body_slice_direction.run;
    wait;
  end process;
end architecture;
