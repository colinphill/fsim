-- fsim-expect: FSIM-VHDL-SEM-099 std=2008
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2019 7.2: the attribute designator of an attribute
-- specification denotes an attribute declaration visible at the
-- specification. Here the use clause makes the constant k of the package
-- visible, and no attribute k is declared: k denotes no attribute.
package vhdl_attribute_specification_designator_not_attribute_pkg is
  constant k : integer := 1;
end package;

use work.vhdl_attribute_specification_designator_not_attribute_pkg.all;

entity vhdl_attribute_specification_designator_not_attribute is
end entity;

architecture a of vhdl_attribute_specification_designator_not_attribute is
  signal s : bit;
  attribute k of s : signal is 1;
begin
end architecture;
