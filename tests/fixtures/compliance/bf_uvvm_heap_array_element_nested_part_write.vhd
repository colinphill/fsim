-- fsim: top=bf_uvvm_heap_array_element_nested_part_write(t) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2008 8.3, 8.4, 10.6.2.1: a variable assignment to a part, at any
-- depth, of an element of an array an access value designates (implicit
-- dereference, `p(i).m(j).values(k)`) writes that part of the designated
-- object and nothing else; the indices may be static or run-time values.
-- The UVVM shape: the generic queue and scoreboard keep arrays of records
-- of arrays in heap objects whose bounds the allocator gave.
entity bf_uvvm_heap_array_element_nested_part_write is
end entity;

architecture t of bf_uvvm_heap_array_element_nested_part_write is
  type t_inner is record
    values : integer_vector(0 to 3);
    tag : integer;
  end record;
  type t_inner_array is array (natural range <>) of t_inner;
  type t_outer is record
    m : t_inner_array(0 to 2);
    n : integer;
  end record;
  type t_outer_array is array (natural range <>) of t_outer;
  type t_ptr is access t_outer_array;
begin
  process
    variable p : t_ptr := new t_outer_array(0 to 1);
    variable i : integer := 1;
    variable j : integer := 3;
    variable k : integer := 0;
  begin
    -- Run-time indices.
    p(i).m(i).values := (1, 2, 3, 4);
    p(i).m(i).values(j) := 40;
    p(i).m(i).tag := 7;
    p(k).m(i + 1).tag := 8;
    assert p(1).m(1).values = (1, 2, 3, 40) report "FAIL run-time values" severity failure;
    assert p(i).m(i).tag = 7 and p(0).m(2).tag = 8 report "FAIL run-time tags" severity failure;

    -- Static indices.
    p(1).m(2).values := (5, 6, 7, 8);
    p(1).m(2).values(2) := 70;
    p(0).m(0).tag := 9;
    p(0).m(1) := ((11, 12, 13, 14), 15);
    assert p(i).m(i + 1).values = (5, 6, 70, 8) report "FAIL static values" severity failure;
    assert p(k).m(k).tag = 9 report "FAIL static tag" severity failure;
    assert p(0).m(1).values(3) = 14 and p(0).m(1).tag = 15 report "FAIL static element" severity failure;

    -- Mixed, and the object's other parts untouched.
    p(1).m(k).values(j - 1) := 33;
    p(i).n := 21;
    assert p(1).m(0).values(2) = 33 and p(1).n = 21 report "FAIL mixed" severity failure;
    assert p(1).m(0).values(0) = integer'left and p(1).m(0).tag = integer'left
      report "FAIL untouched element" severity failure;
    assert p(0).n = integer'left and p(0).m(2).values(0) = integer'left
      report "FAIL untouched object" severity failure;
    assert p(1).m(1).values = (1, 2, 3, 40) and p(1).m(1).tag = 7
      report "FAIL earlier writes kept" severity failure;
    report "PASS";
    wait;
  end process;
end architecture;
