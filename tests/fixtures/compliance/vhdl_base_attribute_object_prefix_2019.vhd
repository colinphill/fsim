-- fsim: top=vhdl_base_attribute_object_prefix_2019(test) std=2019
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2019 16.2.2: the prefix of P'BASE may be "appropriate for an
-- object with type or subtype T": S'BASE of a signal S of the subtype WARM
-- denotes WARM's base type COLOR, and V'BASE of a variable of the subtype
-- SMALL denotes INTEGER.
entity vhdl_base_attribute_object_prefix_2019 is
end entity;

architecture test of vhdl_base_attribute_object_prefix_2019 is
  type color is (red, green, blue, white);
  subtype warm is color range green to blue;
  signal s : warm;
begin
  process
    subtype small is integer range 6 to 7;
    variable v : small;
  begin
    assert s'base'high = white report "s'base'high" severity failure;
    assert s'base'low = red report "s'base'low" severity failure;
    assert v'base'low = integer'low report "v'base'low" severity failure;
    report "PASS";
    wait;
  end process;
end architecture;
