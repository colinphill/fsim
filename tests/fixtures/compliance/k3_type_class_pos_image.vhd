-- fsim: top=k3_type_class_pos_image(a) std=2019
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2019 16.2.2, 16.12: T'POS of a value of STD.REFLECTION's
-- enumeration type TYPE_CLASS is the literal's position (5.2.2.1:
-- CLASS_ENUMERATION is 0, CLASS_PROTECTED 8), a universal integer that
-- INTEGER'IMAGE images in decimal.
use std.reflection.all;
entity k3_type_class_pos_image is
end entity;

architecture a of k3_type_class_pos_image is
  type pair_t is record
    first  : integer;
    second : bit;
  end record;
begin
  process
    variable x  : type_class := class_physical;
    variable st : subtype_mirror;
  begin
    assert integer'image(type_class'pos(x)) = "3"
      report "type_class'pos image" severity failure;
    assert type_class'pos(class_protected) = 8
      report "type_class'pos literal" severity failure;
    st := pair_t'reflect;
    x := st.get_type_class;
    assert integer'image(type_class'pos(x)) = "4"
      report "type_class'pos of get_type_class" severity failure;
    assert type_class'image(x) = "class_record"
      report "type_class'image" severity failure;
    assert to_string(type_class'val(5)) = "class_array"
      report "type_class'val" severity failure;
    report "PASS";
    wait;
  end process;
end architecture;
