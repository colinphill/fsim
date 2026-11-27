-- fsim-expect: FSIM-VHDL-NAME-001 std=2008
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2019 8.6, 12.3, 12.4 (1076-1993 10.3, 10.4): the prefix of an
-- attribute name is a name resolved by visibility where it is written. The
-- use clause `use work.vhdl_apunv_pkg.all` makes the declarations of the
-- package potentially visible, not the package's own simple name; only
-- `use work.vhdl_apunv_pkg;` or the expanded name `work.vhdl_apunv_pkg`
-- would make the prefix denote the package. The bare prefix is not
-- visible, as `vhdl_apunv_pkg.c` would not be.
-- Expected outcome from the LRM; not verified on a commercial simulator.
package vhdl_apunv_pkg is
  constant c : integer := 3;
  attribute r : integer;
  attribute r of vhdl_apunv_pkg : package is 7;
end package;

use work.vhdl_apunv_pkg.all;
entity vhdl_attribute_prefix_unit_not_visible is
end entity;

architecture a of vhdl_attribute_prefix_unit_not_visible is
begin
  process
  begin
    assert vhdl_apunv_pkg'r = 7 report "r /= 7" severity failure;
    wait;
  end process;
end architecture;
