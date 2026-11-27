-- fsim-expect: FSIM-ELAB-VHDLCASE-005 std=2008
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2008 10.9: the choices of a case statement cover every value of
-- the expression's subtype; in a protected type body method of a package body
-- the missing others choice is reported at analysis.
-- Vivado xsim 2025.2.1 rejects it too (xelab VRFC 10-8554).
package e5_protected_body_case_coverage is
  type pt is protected
    procedure run;
  end protected;
end package;

package body e5_protected_body_case_coverage is
  type pt is protected body

    procedure run is
      variable v : integer := 1;
    begin
      case v is
        when 1 => null;
      end case;
    end procedure;
  end protected body;
end package body;

entity e5_protected_body_case_coverage_tb is
end entity;

architecture a of e5_protected_body_case_coverage_tb is
begin
  process
    variable o : work.e5_protected_body_case_coverage.pt;
  begin
    o.run;
    wait;
  end process;
end architecture;
