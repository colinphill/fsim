-- fsim-expect: FSIM-VHDL-NAME-009 std=2019 once
-- fsim-expect-text: is not the name of a method of the mirror its prefix denotes
-- SPDX-License-Identifier: Apache-2.0
-- A name in the middle of a mirror's name is the name of one of its methods too (IEEE 1076-2019 8.3,
-- 16.12).
use std.reflection.all;

entity bf_vhdl_mirror_unknown_inner_method is
end entity;

architecture test of bf_vhdl_mirror_unknown_inner_method is
begin
  process
    variable mirror : integer_value_mirror;
    variable n : integer := 1;
  begin
    mirror := n'reflect.to_integer;
    report mirror.get_subtype.simple_name;
    wait;
  end process;
end architecture;
