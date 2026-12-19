-- fsim: top=bf_vhdl_mirror_method_attribute_operands(a) std=2019
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2019 5.7, 9.2.3, 9.3.4, 16.12: a mirror's method called without
-- actuals is a function call where it is the operand of TO_STRING, 'IMAGE or
-- 'LENGTH too; the type of the mirror its name begins with is not the
-- operand's. The text one returns is indexed from 1. So is a method of a user's protected type (5.6.2).
use std.reflection.all;

entity bf_vhdl_mirror_method_attribute_operands is
end entity;

architecture a of bf_vhdl_mirror_method_attribute_operands is
  type arr_t is array (1 to 3) of integer;
  type counter_t is protected
    impure function get return integer;
    impure function txt return string;
  end protected;
  type counter_t is protected body
    impure function get return integer is
    begin
      return 7;
    end function;
    impure function txt return string is
    begin
      return "abcde";
    end function;
  end protected body;
  shared variable c : counter_t;
begin
  process
    variable st  : subtype_mirror;
    variable asm : array_subtype_mirror;
    variable n   : natural;
  begin
    st := arr_t'reflect;
    asm := st.to_array;
    assert to_string(st.get_type_class) = "class_array" report "left" severity failure;
    assert "class_array" = to_string(st.get_type_class) report "right" severity failure;
    assert to_string(st.get_type_class) /= "class_record" report "other" severity failure;
    assert to_string(st.get_type_class) < "class_b" report "less" severity failure;
    assert type_class'image(st.get_type_class) = "class_array" report "image" severity failure;
    assert to_string(asm.length) = "3" report "number" severity failure;
    assert asm.simple_name'length = 5 report "name length" severity failure;
    n := st.simple_name'length;
    assert n = 5 report "mirror name length" severity failure;
    assert asm.simple_name'left = 1 and asm.simple_name'right = 5
      report "name bounds" severity failure;
    assert asm.simple_name'low = 1 and asm.simple_name'high = 5
      report "name low and high" severity failure;
    assert asm.simple_name'ascending report "name direction" severity failure;
    assert to_string(c.get) = "7" report "method" severity failure;
    assert integer'image(c.get) = "7" report "method image" severity failure;
    assert c.txt'length = 5 and c.txt = "abcde" report "method text" severity failure;
    report "PASS" severity note;
    wait;
  end process;
end architecture;
