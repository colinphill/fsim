-- fsim-expect: FSIM-ELAB-VHARRAY-010 std=2008
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2008 6.4.2.4: a variable is of a constrained array subtype, in a
-- package body nested in a package body as anywhere (4.8, 4.9).
-- Vivado xsim 2025.2.1 rejects it too (xelab VRFC 10-1547).
package e5_nested_package_body_variable_unconstrained is
  procedure run_outer;
end package;

package body e5_nested_package_body_variable_unconstrained is
  package inner is
    procedure run;
  end package inner;

  package body inner is
    procedure run is
      variable v : bit_vector;
    begin
      null;
    end procedure;
  end package body inner;

  procedure run_outer is
  begin
    inner.run;
  end procedure;
end package body;

entity e5_nested_package_body_variable_unconstrained_tb is
end entity;

architecture a of e5_nested_package_body_variable_unconstrained_tb is
begin
  process
  begin
    work.e5_nested_package_body_variable_unconstrained.run_outer;
    wait;
  end process;
end architecture;
