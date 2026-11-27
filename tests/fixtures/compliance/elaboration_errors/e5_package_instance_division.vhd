-- fsim-expect: FSIM-ELAB-VHOPER-002 top=e5_package_instance_division std=2008
-- fsim-expect-text: a VHDL division by the static value zero
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2008 4.9, 14.4.2.5, 9.2.7: the constant K of the generic-mapped
-- package is elaborated with N => 0, the actual written in the generic map;
-- the division 10 / 0 is an error. The uninstantiated package is legal (N
-- is not known when it is analyzed); the error is reported when the design
-- is elaborated.
-- Vivado xsim 2025.2.1: xvhdl accepts it, xelab reports VRFC 10-346
-- (attempt to divide by 0).
package e5_package_instance_division_g is
  generic (N : integer := 2);
  constant k : integer := 10 / N;
end package;

package e5_package_instance_division_i is
  new work.e5_package_instance_division_g generic map (N => 0);

entity e5_package_instance_division is
end entity;

architecture test of e5_package_instance_division is
begin
  process
  begin
    report integer'image(work.e5_package_instance_division_i.k);
    wait;
  end process;
end architecture;
