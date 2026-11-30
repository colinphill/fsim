-- fsim-expect: FSIM-ELAB-VHRANGE-003 top=vhdl_folded_package_instance_member_range_20261127 std=2008
-- fsim-expect-text: the initial value of VHDL object 'k' is outside its subtype's range
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2008 4.9, 14.2, 14.4.2.5, 13.5: the package instance i is
-- elaborated with its actual N => 1, so its copy of k (a NATURAL) has the
-- initial value -1, outside its subtype: an elaboration error. The
-- architecture names the member only by the expanded name work.i.k (no use
-- clause); the name is static and folded into a literal at analysis, and
-- the architecture still depends on i (13.5), so elaborating it elaborates
-- i (it used to print -1). Vivado xsim 2025.2.1 reports the out-of-range
-- initial value of k when it elaborates the design.
package vhdl_folded_package_instance_member_range_g is
  generic (N : integer := 2);
  constant k : natural := N - 2;
end package;

package vhdl_folded_package_instance_member_range_i is
  new work.vhdl_folded_package_instance_member_range_g generic map (N => 1);

entity vhdl_folded_package_instance_member_range_20261127 is
end entity;

architecture sim of vhdl_folded_package_instance_member_range_20261127 is
begin
  process
  begin
    report integer'image(work.vhdl_folded_package_instance_member_range_i.k);
    wait;
  end process;
end architecture;
