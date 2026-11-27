-- fsim-expect: FSIM-ELAB-VHRANGE-003 top=e5_package_instance_constant_range std=2008
-- fsim-expect-text: the initial value of VHDL object 'k' is outside its subtype's range
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2008 4.9, 14.4.2.5, 5.2.1: the constant K of the generic-mapped
-- package is elaborated with N => 1; its value N - 2 = -1 does not belong to
-- NATURAL. The uninstantiated package is legal (N is not known when it is
-- analyzed); the error is reported when the design is elaborated, as for the
-- same constant in an architecture whose entity has the generic N. The
-- architecture names K through a use clause (the expanded name
-- work.<instance>.k alone does not make fsim load the instance; see the
-- E5 W3 report).
-- Vivado xsim 2025.2.1: xvhdl accepts it, xelab reports VRFC 10-1537
-- (value -1 is out of target constraint range 0 to 2147483647).
package e5_package_instance_constant_range_g is
  generic (N : integer := 2);
  constant k : natural := N - 2;
end package;

package e5_package_instance_constant_range_i is
  new work.e5_package_instance_constant_range_g generic map (N => 1);

use work.e5_package_instance_constant_range_i.all;

entity e5_package_instance_constant_range is
end entity;

architecture test of e5_package_instance_constant_range is
begin
  process
  begin
    report integer'image(k);
    wait;
  end process;
end architecture;
