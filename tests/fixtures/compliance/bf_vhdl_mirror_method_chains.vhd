-- fsim: top=bf_vhdl_mirror_method_chains std=2019
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2019 8.3, 9.3.4, 16.12: a name may call one method of a mirror after another; each is called on the
-- mirror the one before it returns. A record may have elements of a mirror type.
use std.reflection.all;

entity bf_vhdl_mirror_method_chains is
end entity;

architecture sim of bf_vhdl_mirror_method_chains is
  type color is (red, green, blue);
  type pair is record a : integer; b : color; end record;
  type colors is array (2 to 5) of color;
  type holder is record k : integer; m : value_mirror; end record;
  signal seen : type_class := class_file;
begin
  process
    variable c : color := blue;
    variable i : integer := 7;
    variable x : real := 1.5;
    variable r : pair := (7, green);
    variable a : colors := (red, blue, green, red);
    variable mc : value_mirror := c'reflect;
    variable mi : value_mirror := i'reflect;
    variable mx : value_mirror := x'reflect;
    variable mr : value_mirror := r'reflect;
    variable ma : value_mirror := a'reflect;
    variable h : holder;
    variable t : type_class;
    function code(t : type_class) return natural is
    begin
      case t is
        when class_enumeration => return 1;
        when class_record => return 2;
        when others => return 3;
      end case;
    end function;
  begin
    for pass in 1 to 2 loop
      t := mc.get_subtype_mirror.get_type_class;
      assert t = class_enumeration report "enumeration" severity failure;
      t := mr.get_subtype_mirror.all.get_type_class;
      assert t = class_record report "record" severity failure;
      assert mx.get_subtype_mirror.get_type_class = class_floating report "floating" severity failure;
      assert type_class'image(mi.get_subtype_mirror.get_type_class) = "class_integer"
        report type_class'image(mi.get_subtype_mirror.get_type_class) severity failure;
      assert mc.get_subtype_mirror.simple_name = "COLOR" or mc.get_subtype_mirror.simple_name = "color"
        report mc.get_subtype_mirror.simple_name severity failure;
      assert mr.get_subtype_mirror.to_record.length = 2 report "length" severity failure;
      assert ma.get_subtype_mirror.to_array.left = 2 report "left" severity failure;
      assert ma.get_subtype_mirror.to_array.right(1) = 5 report "right" severity failure;
      assert ma.get_subtype_mirror.to_array.element_subtype.get_type_class = class_enumeration
        report "element" severity failure;
      assert mc.to_enumeration.pos = 2 report "position" severity failure;
      assert mc.to_enumeration.image = "blue" report mc.to_enumeration.image severity failure;
      assert mi.to_integer.value = 7 report "value" severity failure;
      assert code(mr.get_subtype_mirror.get_type_class) = 2 report "case" severity failure;
      seen <= ma.get_subtype_mirror.get_type_class;
      h.k := pass;
      wait for 1 ns;
      assert seen = class_array report "signal" severity failure;
    end loop;
    report "PASS";
    wait;
  end process;
end architecture;
