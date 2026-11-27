-- fsim-expect: FSIM-ELAB-VHDLCASE-003 std=2008
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2008 10.9: each value of the expression's subtype is represented
-- once in the choices; a duplicate choice in a package body subprogram is
-- reported at analysis.
-- Vivado xsim 2025.2.1 rejects it too (xelab VRFC 10-3219).
package e5_package_body_case_duplicate is
  procedure run;
end package;

package body e5_package_body_case_duplicate is
  procedure run is
    variable v : integer := 1;
  begin
    case v is
      when 1 => null;
      when 1 => null;
      when others => null;
    end case;
  end procedure;
end package body;

entity e5_package_body_case_duplicate_tb is
end entity;

architecture a of e5_package_body_case_duplicate_tb is
begin
  process
  begin
    work.e5_package_body_case_duplicate.run;
    wait;
  end process;
end architecture;
