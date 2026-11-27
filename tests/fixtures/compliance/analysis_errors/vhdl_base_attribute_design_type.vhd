-- fsim-expect: FSIM-VHDL-TYPE-001 std=2008
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2008 16.2.2, 12.3: P.NATURAL'BASE denotes the base type of the
-- package's own integer type NATURAL, not INTEGER, so P.NATURAL'BASE'LOW is
-- no value of INTEGER and INTEGER'IMAGE has no interpretation for it (12.5).
package vhdl_base_attribute_design_type_pkg is
  type natural is range 5 to 10;
end package;

use work.vhdl_base_attribute_design_type_pkg;

entity vhdl_base_attribute_design_type is
end entity;

architecture a of vhdl_base_attribute_design_type is
begin
  process
  begin
    report integer'image(vhdl_base_attribute_design_type_pkg.natural'base'low);
    wait;
  end process;
end architecture;
