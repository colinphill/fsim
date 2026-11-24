-- fsim: top=k3_reflection_method_operators(a) std=2019
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2019 5.6.2, 9.3.4, 16.12: a method of a protected type (of a
-- STD.REFLECTION mirror's too) called with actuals, positional or named, or
-- without actuals where its formal has a default, is a function call in
-- every expression context: an operand of a predefined operator, the
-- expression of an assignment, a condition and an actual. A mirror of a
-- STD.STANDARD type has that type's class (BIT, BOOLEAN and CHARACTER are
-- enumeration types, REAL a floating type, TIME a physical type, 16.3), and
-- TO_STRING of a TYPE_CLASS value is its literal (5.7).
use std.reflection.all;

entity k3_reflection_method_operators is
end entity;

architecture a of k3_reflection_method_operators is
  type pair_t is record
    first  : integer;
    second : bit;
    third  : real;
    fourth : boolean;
    fifth  : time;
    sixth  : character;
  end record;
  type matrix_t is array (1 to 3, 0 to 4) of integer;

  type counter_t is protected
    procedure inc;
    impure function get return integer;
    impure function get (step : integer) return integer;
  end protected;
  type counter_t is protected body
    variable n : integer := 0;
    procedure inc is
    begin
      n := n + 1;
    end procedure;
    impure function get return integer is
    begin
      return n;
    end function;
    impure function get (step : integer) return integer is
    begin
      return n + step;
    end function;
  end protected body;

  shared variable c : counter_t;
  shared variable q : counter_t;

  function twice (x : index) return index is
  begin
    return 2 * x;
  end function;
begin
  process
    variable st  : subtype_mirror;
    variable rs  : record_subtype_mirror;
    variable asm : array_subtype_mirror;
    variable esm : enumeration_subtype_mirror;
    variable ev  : enumeration_value_mirror;
    variable ps  : physical_subtype_mirror;
    variable k   : index;
  begin
    -- Methods of a protected type, overloaded with and without actuals.
    c.inc;
    c.inc;
    q.inc;
    q.inc;
    assert c.get = 2 and q.get = 2 report "get" severity failure;
    assert c.get(1) = 3 report "get(1)" severity failure;
    assert c.get(step => 2) = 4 report "get(step => 2)" severity failure;

    -- LENGTH, LEFT, RIGHT and ASCENDING (idx : DIMENSION := 1).
    st := matrix_t'reflect;
    asm := st.to_array;
    assert asm.length(1) = 3 report "length(1)" severity failure;
    assert asm.length(idx => 2) = 5 report "length(idx => 2)" severity failure;
    assert asm.length = 3 report "length" severity failure;
    k := asm.length(2);
    assert k = 5 report "k := length(2)" severity failure;
    assert twice(asm.length(1)) = 6 report "actual" severity failure;
    if not asm.ascending(2) then
      report "ascending(2)" severity failure;
    end if;
    assert asm.left(2) = 0 and asm.right(2) = 4 report "left/right" severity failure;

    -- The classes of record elements of STD.STANDARD types.
    st := pair_t'reflect;
    rs := st.to_record;
    st := rs.element_subtype(0);
    assert st.get_type_class = class_integer report "integer class" severity failure;
    assert to_string(st.get_type_class) = "class_integer"
      report "to_string(class_integer)" severity failure;
    st := rs.element_subtype(element_idx => 1);
    assert st.get_type_class = class_enumeration report "bit class" severity failure;
    assert to_string(st.get_type_class) = "class_enumeration"
      report "to_string(class_enumeration)" severity failure;
    esm := st.to_enumeration;
    assert esm.length = 2 report "bit length" severity failure;
    ev := esm.enumeration_literal(1);
    assert ev.image = "'1'" report "bit literal image" severity failure;
    st := rs.element_subtype("third");
    assert st.get_type_class = class_floating report "real class" severity failure;
    st := rs.element_subtype(3);
    assert st.get_type_class = class_enumeration report "boolean class" severity failure;
    st := rs.element_subtype(4);
    assert st.get_type_class = class_physical report "time class" severity failure;
    ps := st.to_physical;
    assert ps.unit_name(2) = "ns" report "time unit_name" severity failure;
    assert ps.scale(2) = 1000000 report "time scale" severity failure;
    st := rs.element_subtype(5);
    assert st.get_type_class = class_enumeration report "character class" severity failure;
    report "PASS";
    wait;
  end process;
end architecture;
