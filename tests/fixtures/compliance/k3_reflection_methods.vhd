-- fsim: top=k3_reflection_methods(a) std=2019
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2019 16.2.2, 16.12: T'REFLECT yields a subtype mirror of T and
-- O'REFLECT a value mirror of O's value; the mirror methods (STD.REFLECTION)
-- are chosen by the mirror's type, whatever their spelling's letter case.
use std.reflection.all;
entity k3_reflection_methods is
end entity;

architecture a of k3_reflection_methods is
  type pair_t is record
    first  : integer;
    second : bit;
  end record;
  type arr_t is array (1 to 3) of integer;
  type dist_t is range 0 to 1000 units um; mm = 1000 um; end units;
  type colour_t is (red, green, blue);
  subtype small_t is integer range 2 to 9;
begin
  process
    variable p   : pair_t := (5, '1');
    variable c   : colour_t := green;
    variable n   : small_t := 7;
    variable st  : subtype_mirror;
    variable vm  : value_mirror;
    variable rs  : record_subtype_mirror;
    variable rv  : record_value_mirror;
    variable asm : array_subtype_mirror;
    variable ps  : physical_subtype_mirror;
    variable iv  : integer_value_mirror;
    variable ism : integer_subtype_mirror;
    variable ev  : enumeration_value_mirror;
    variable esm : enumeration_subtype_mirror;
    variable k   : index;  -- LENGTH returns INDEX, a type of its own (16.12)
  begin
    st := pair_t'reflect;
    rs := st.to_record;
    assert rs.simple_name = "pair_t" report "simple_name" severity failure;
    assert rs.Element_Name(1) = "second" report "element_name" severity failure;
    assert rs.length = 2 report "record length" severity failure;
    st := rs.element_subtype(0);
    assert st.get_type_class = class_integer
      report "record element_subtype" severity failure;

    vm := p'reflect;
    rv := vm.to_record;
    vm := rv.get(0);
    iv := vm.TO_INTEGER;
    assert iv.value = 5 report "record get" severity failure;

    st := arr_t'reflect;
    asm := st.to_array;
    assert asm.dimensions = 1 report "dimensions" severity failure;
    k := asm.length(1);
    assert k = 3 report "array length" severity failure;
    st := asm.element_subtype;
    assert st.get_type_class = class_integer
      report "array element_subtype" severity failure;

    st := dist_t'reflect;
    ps := st.to_physical;
    assert ps.unit_name(1) = "mm" report "unit_name" severity failure;
    assert ps.scale(1) = 1000 report "scale" severity failure;

    st := small_t'reflect;
    ism := st.to_integer;
    iv := ism.left;
    assert iv.value = 2 report "left" severity failure;
    iv := ism.right;
    assert iv.value = 9 report "right" severity failure;
    assert ism.ascending report "ascending" severity failure;
    vm := n'reflect;
    iv := vm.to_integer;
    assert iv.value = 7 report "integer value" severity failure;

    vm := c'reflect;
    ev := vm.to_enumeration;
    assert ev.pos = 1 report "enumeration pos" severity failure;
    assert ev.image = "green" report "enumeration image" severity failure;
    esm := ev.get_enumeration_subtype_mirror;
    assert esm.simple_name = "colour_t" report "enumeration subtype" severity failure;
    report "PASS";
    wait;
  end process;
end architecture;
