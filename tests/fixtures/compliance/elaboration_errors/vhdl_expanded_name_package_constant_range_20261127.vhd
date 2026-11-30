-- fsim-expect: FSIM-ELAB-PKG-006 top=vhdl_expanded_name_package_constant_range_20261127 std=2008
-- fsim-expect-text: VHDL package constant 'k' violates its scalar subtype
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2008 14.2, 14.4.2.5, 13.5: a design that names a member of a
-- package depends on the package, and the package is elaborated before the
-- design entity, whether a use clause or an expanded name (8.3) makes the
-- member visible. The constant k of NATURAL takes the value of f, -1, which
-- is outside its subtype: an elaboration error. The architecture names k
-- only as work.<package>.k (it used to print -1; a use clause gave the
-- error). Vivado xsim 2025.2.1 rejects the value of k at elaboration.
package vhdl_expanded_name_package_constant_range_p is
  function f return integer;
  constant k : natural := f;
end package;

package body vhdl_expanded_name_package_constant_range_p is
  function f return integer is
  begin
    return -1;
  end function;
end package body;

entity vhdl_expanded_name_package_constant_range_20261127 is
end entity;

architecture sim of vhdl_expanded_name_package_constant_range_20261127 is
begin
  process
  begin
    report integer'image(work.vhdl_expanded_name_package_constant_range_p.k);
    wait;
  end process;
end architecture;
