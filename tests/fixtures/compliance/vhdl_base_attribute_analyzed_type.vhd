-- fsim: top=vhdl_base_attribute_analyzed_type(test) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2008 16.2.2: T'BASE denotes the base type of T, as the prefix
-- of another attribute (T'BASE'LEFT). The base type is that of the type or
-- subtype the prefix denotes (12.3, 12.4), whatever its simple name: the
-- design's own NATURAL (an integer type, 5.2.3.1: its anonymous base type
-- has a range that includes 5 to 10) is not STD.STANDARD's, whose base is
-- INTEGER. The base type of an enumeration or floating subtype is its
-- type, so 'LOW, 'HIGH, 'SUCC and 'POS of the base give the whole type's
-- values. Names are written through a package that is not made directly
-- visible (its operators are named by expanded names, 4.5.2).
package vhdl_base_attribute_analyzed_type_pkg is
  type natural is range 5 to 10;
  subtype small is natural range 6 to 7;
  type color is (red, green, blue, white);
  subtype warm is color range green to blue;
  type level is range 1.5 to 9.5;
  subtype mid is level range 2.0 to 3.0;
end package;

use work.vhdl_base_attribute_analyzed_type_pkg;

entity vhdl_base_attribute_analyzed_type is
end entity;

architecture test of vhdl_base_attribute_analyzed_type is
begin
  process
    variable c : vhdl_base_attribute_analyzed_type_pkg.color;
  begin
    assert vhdl_base_attribute_analyzed_type_pkg.natural'pos(
        vhdl_base_attribute_analyzed_type_pkg.natural'base'low) <= 5
      and vhdl_base_attribute_analyzed_type_pkg.natural'pos(
        vhdl_base_attribute_analyzed_type_pkg.natural'base'high) >= 10
      report "base of the design NATURAL" severity failure;
    assert vhdl_base_attribute_analyzed_type_pkg.natural'pos(
        vhdl_base_attribute_analyzed_type_pkg.small'base'low) <= 5
      and vhdl_base_attribute_analyzed_type_pkg.natural'pos(
        vhdl_base_attribute_analyzed_type_pkg.small'base'high) >= 10
      report "base of a subtype of the design NATURAL" severity failure;
    assert natural'base'low = integer'low and positive'base'high = integer'high
      report "base of STD.STANDARD NATURAL and POSITIVE" severity failure;
    c := vhdl_base_attribute_analyzed_type_pkg.warm'base'low;
    assert vhdl_base_attribute_analyzed_type_pkg.color'pos(c) = 0
      report "warm'base'low" severity failure;
    c := vhdl_base_attribute_analyzed_type_pkg.warm'base'high;
    assert vhdl_base_attribute_analyzed_type_pkg.color'pos(c) = 3
      report "warm'base'high" severity failure;
    c := vhdl_base_attribute_analyzed_type_pkg.warm'base'succ(
      vhdl_base_attribute_analyzed_type_pkg.blue);
    assert vhdl_base_attribute_analyzed_type_pkg.color'pos(c) = 3
      report "warm'base'succ" severity failure;
    assert vhdl_base_attribute_analyzed_type_pkg.warm'base'pos(
      vhdl_base_attribute_analyzed_type_pkg.white) = 3
      report "warm'base'pos" severity failure;
    assert vhdl_base_attribute_analyzed_type_pkg.">="(
        vhdl_base_attribute_analyzed_type_pkg.mid'base'high, 9.5)
      report "base of a floating subtype" severity failure;
    report "PASS";
    wait;
  end process;
end architecture;
