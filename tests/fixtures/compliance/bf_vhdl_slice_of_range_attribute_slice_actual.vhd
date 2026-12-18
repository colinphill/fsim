-- fsim: top=bf_vhdl_slice_of_range_attribute_slice_actual(sim) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- A slice of a slice by a range attribute, passed to a formal or assigned
-- (IEEE 1076-2008 8.5): its bounds are positions in the inner slice's index
-- range, which the attribute's prefix gives when it is evaluated.
entity bf_vhdl_slice_of_range_attribute_slice_actual is
end entity;

architecture sim of bf_vhdl_slice_of_range_attribute_slice_actual is
  subtype T is bit_vector;
  type int_array is array (natural range <>) of integer;
  constant c24 : T(2 to 4) := "011";
  function img(v : T) return string is
  begin
    return integer'image(v'left) & "," & integer'image(v'right) & " " & to_string(v);
  end function;
  function img(v : int_array) return string is
    variable r : string(1 to 64);
    variable n : natural := 0;
  begin
    for i in v'range loop
      n := n + 1;
      r(n) := character'val(character'pos('0') + v(i));
    end loop;
    return integer'image(v'left) & "," & integer'image(v'right) & " " & r(1 to n);
  end function;
  procedure check(tag, got, want : string) is
  begin
    assert got = want report tag & ": got " & got & ", want " & want severity failure;
  end procedure;
begin
  process
    variable v8 : T(1 to 8) := "10110100";
    variable i8 : int_array(1 to 8) := (1, 0, 1, 1, 0, 1, 0, 0);
    procedure u(f : T; x : T; fi : int_array) is
      alias af : T(f'range) is f;
      variable tu : T(1 to 8) := (others => '0');
    begin
      check("f(x'range)(3 to 3)", img(f(x'range)(3 to 3)), "3,3 1");
      check("af(x'range)(3 to 3)", img(af(x'range)(3 to 3)), "3,3 1");
      check("v8(x'range)(3 to 4)", img(v8(x'range)(3 to 4)), "3,4 11");
      check("fi(x'range)(3 to 4)", img(fi(x'range)(3 to 4)), "3,4 11");
      check("f(x'reverse_range)", img(f(x'range)(x'left to x'left)), "2,2 0");
      tu(c24'range) := af(c24'range);
      check("tu(c24'range) := af(c24'range)", img(tu), "1,8 00110000");
    end procedure;
    variable x24 : T(2 to 4);
  begin
    u(v8, x24, i8);
    report "PASS";
    wait;
  end process;
end architecture;
