-- fsim-expect: FSIM-ELAB-091 std=2008
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2008 9.2.8: the right operand of ** with an integer left operand
-- is not negative; a locally static negative exponent in a package body
-- subprogram is reported at analysis.
-- Vivado xsim 2025.2.1 rejects it too (xelab VRFC 10-8941).
package e5_package_body_negative_exponent is
  procedure run;
end package;

package body e5_package_body_negative_exponent is
  procedure run is
    variable v : integer;
  begin
    v := 2 ** (-1);
  end procedure;
end package body;

entity e5_package_body_negative_exponent_tb is
end entity;

architecture a of e5_package_body_negative_exponent_tb is
begin
  process
  begin
    work.e5_package_body_negative_exponent.run;
    wait;
  end process;
end architecture;
