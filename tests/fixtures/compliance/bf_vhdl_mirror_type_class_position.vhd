-- fsim: top=bf_vhdl_mirror_type_class_position std=2019
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2019 16.2.2, 16.12: the position of the class a mirror's method
-- returns is an integer, however the call is written.
use std.reflection.all;

entity bf_vhdl_mirror_type_class_position is
end entity;

architecture sim of bf_vhdl_mirror_type_class_position is
begin
  process
    variable i : integer := 7;
    variable m : value_mirror := i'reflect;
    variable st : subtype_mirror := m.get_subtype_mirror;
    variable c : type_class;
  begin
    c := st.get_type_class;
    assert integer'image(type_class'pos(st.get_type_class)) = integer'image(type_class'pos(c))
      report "image " & integer'image(type_class'pos(st.get_type_class)) severity failure;
    assert integer'image(type_class'pos(st.get_type_class)) = "1" report "position" severity failure;
    assert to_string(type_class'pos(st.get_type_class)) = "1" report "to_string" severity failure;
    assert integer'image(type_class'pos(m.get_value_class) + 1) = "2" report "sum" severity failure;
    assert type_class'succ(st.get_type_class) = type_class'val(2) report "successor" severity failure;
    report "PASS";
    wait;
  end process;
end architecture;
