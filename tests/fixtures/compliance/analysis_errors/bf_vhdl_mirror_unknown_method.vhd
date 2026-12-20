-- fsim-expect: FSIM-VHDL-NAME-009 std=2019 once
-- fsim-expect-text: is not the name of a method of the mirror its prefix denotes
-- SPDX-License-Identifier: Apache-2.0
-- A mirror has the methods STD.REFLECTION declares for its protected type and no others (IEEE
-- 1076-2019 8.3, 16.12): another name after the object is an error.
use std.reflection.all;
entity bf_vhdl_mirror_unknown_method is
end entity;

architecture a of bf_vhdl_mirror_unknown_method is
  type colour_t is (red, green, blue);
begin
  process
    variable c : colour_t := green;
    variable v : value_mirror;
    variable e : enumeration_value_mirror;
    variable s : enumeration_subtype_mirror;
  begin
    v := c'reflect;
    e := v.to_enumeration;
    s := e.get_subtype_mirror;
    s := e.get_colour_mirror;
    wait;
  end process;
end architecture;
