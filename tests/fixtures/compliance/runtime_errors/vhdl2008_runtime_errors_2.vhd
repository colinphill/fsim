-- fsim-expect-run: top=bf_vhdl_constrained_string_actual_length_check std=2008
-- fsim-expect-text: vhdl2008_runtime_errors_2.vhd:60:5: fatal[FSIM-RUN-CHECK]: VHDL actual length does not match
-- fsim-expect-run: top=bf_vhdl_conversion_index_range std=2008
-- fsim-expect-text: VHDL array index range is outside its index subtype
-- fsim-expect-run: top=bf_vhdl_conversion_index_range_constant std=2008
-- fsim-expect-text: VHDL array index range is outside its index subtype
-- fsim-expect-run: top=bf_vhdl_conversion_result_element_range std=2008
-- fsim-expect-text: -1
-- fsim-expect-run: top=bf_vhdl_enumeration_out_formal_subtype_check std=2008
-- fsim-expect-text: fatal[FSIM-RUN-CHECK]: VHDL value outside of the
-- fsim-expect-run: top=bf_vhdl_enumeration_variable_subtype_check std=2008
-- fsim-expect-text: fatal[FSIM-RUN-CHECK]: VHDL value outside of the
-- fsim-expect-run: top=bf_vhdl_executed_call_length std=2008
-- fsim-expect-text: VHDL actual length does not match its formal's length
-- fsim-expect-run: top=bf_vhdl_folded_call_deferred_actual_out_of_range std=2008
-- fsim-expect-text: outside of the INTEGER subtype range 2 to 9
-- fsim-expect-run: top=bf_vhdl_folded_call_formal_subtype_check std=2008
-- fsim-expect-text: outside of the INTEGER subtype range 0 to 2147483647
-- fsim-expect-run: top=bf_vhdl_folded_call_result_subtype_check std=2008
-- fsim-expect-text: outside of the INTEGER subtype range 0 to 2147483647
-- fsim-expect-run: top=bf_vhdl_folded_call_static_slice_actual_bounds std=2008
-- fsim-expect-text: VHDL slice bounds lie outside the index range of its prefix
-- fsim-expect-run: top=bf_vhdl_length_decided_relation_slice_bounds std=2008
-- fsim-expect-text: VHDL slice bounds lie outside the index range of its prefix
-- fsim-expect-run: top=bf_vhdl_long_array_conversion_element_check std=2008
-- fsim-expect-text: VHDL value outside of the INTEGER subtype range 0 to 2 (value 3)
-- fsim-expect-run: top=bf_vhdl_matrix_assignment_shape std=2008
-- fsim-expect-text: length does not match
-- fsim-expect-run: top=bf_vhdl_null_compare_slice_direction_check std=2008
-- fsim-expect-text: vhdl2008_runtime_errors_2.vhd:442:5: fatal[FSIM-RUN-CHECK]: VHDL slice direction differs from the direction of the index range of its prefix
-- fsim-expect-run: top=bf_vhdl_null_compare_slice_index_check std=2008
-- fsim-expect-text: vhdl2008_runtime_errors_2.vhd:468:5: fatal[FSIM-RUN-CHECK]: VHDL array index 9 is outside the index range 1 to 8
-- fsim-expect-run: top=bf_vhdl_null_compare_string_slice_index_check std=2008
-- fsim-expect-text: vhdl2008_runtime_errors_2.vhd:494:43: fatal[FSIM-RUN-CHECK]: VHDL slice bounds lie outside the index range of its prefix
-- fsim-expect-run: top=bf_vhdl_null_slice_direction_call_result_null std=2008
-- fsim-expect-text: VHDL slice direction differs
-- fsim-expect-run: top=bf_vhdl_null_slice_direction_formal_null std=2008
-- fsim-expect-text: VHDL slice direction differs
-- fsim-expect-run: top=bf_vhdl_null_slice_direction_null_prefix std=2008
-- fsim-expect-text: VHDL slice direction differs
-- SPDX-License-Identifier: Apache-2.0
-- Topic file: 20 run-time error designs, each run as its own case (run_runtime_error.cmake).

-- ==== bf_vhdl_constrained_string_actual_length_check ====
-- IEEE 1076-2008 4.2.2.1, 14.6: the actual of a formal of a constrained
-- STRING subtype has that subtype's length; an actual whose length only
-- run time gives (an unconstrained formal's value) two elements long for
-- a formal three elements long is an error (KF-1217-55: the formal took
-- it with 'LENGTH 3). The call with an actual of its length runs first.
entity bf_vhdl_constrained_string_actual_length_check is
end entity;

architecture sim of bf_vhdl_constrained_string_actual_length_check is
  procedure show3(s : string(1 to 3)) is
  begin
    report "'" & s & "' " & integer'image(s'length);
  end procedure;
  procedure pass_on(s : string) is
  begin
    show3(s);
  end procedure;
begin
  process
  begin
    pass_on("xyz");
    pass_on("xy");
    report "not reached" severity failure;
    wait;
  end process;
end architecture;

-- ==== bf_vhdl_conversion_index_range ====
-- A conversion to an array type whose index range is not defined gives the result the operand's
-- bounds, which belong to the index subtype of the target type (IEEE 1076-2008 9.3.6).
entity bf_vhdl_conversion_index_range is
end entity;

architecture test of bf_vhdl_conversion_index_range is
  type integers is array (integer range <>) of integer;
  type naturals is array (natural range <>) of natural;
  function leftmost(v : naturals) return integer is
  begin
    return v'left;
  end function;
begin
  process
    variable legal : integers(0 to 3) := (1, 2, 3, 4);
    variable outside : integers(-1 to 2) := (1, 2, 3, 4);
  begin
    assert leftmost(naturals(legal)) = 0 report "a legal conversion" severity failure;
    report integer'image(leftmost(naturals(outside)));
    report "a conversion with the bound -1 was accepted";
    wait;
  end process;
end architecture;

-- ==== bf_vhdl_conversion_index_range_constant ====
-- A conversion to an array type whose index range is not defined gives the result the operand's
-- bounds, which belong to the index subtype of the target type (IEEE 1076-2008 9.3.6).
entity bf_vhdl_conversion_index_range_constant is
end entity;

architecture test of bf_vhdl_conversion_index_range_constant is
  type integers is array (integer range <>) of integer;
  type naturals is array (natural range <>) of natural;
  function leftmost(v : naturals) return integer is
  begin
    return v'left;
  end function;
begin
  process
    variable legal : integers(0 to 3) := (1, 2, 3, 4);
    constant outside : integers(-1 to 2) := (1, 2, 3, 4);
  begin
    assert leftmost(naturals(legal)) = 0 report "a legal conversion" severity failure;
    report integer'image(leftmost(naturals(outside)));
    report "a conversion with the bound -1 was accepted";
    wait;
  end process;
end architecture;

-- ==== bf_vhdl_conversion_result_element_range ====
-- IEEE 1076-2008 9.3.6: each element of an array conversion's result belongs to the target's element subtype, for an
-- operand whose length only run time gives too.
entity bf_vhdl_conversion_result_element_range is
end entity;

architecture sim of bf_vhdl_conversion_result_element_range is
  type integers is array (natural range <>) of integer;
  type naturals is array (natural range <>) of natural;

  function make(n : natural; last : integer) return integers is
    variable r : integers(1 to n) := (others => 1);
  begin
    r(n) := last;
    return r;
  end function;

  function total(v : naturals) return integer is
    variable t : integer := 0;
  begin
    for i in v'range loop
      t := t + v(i);
    end loop;
    return t;
  end function;
begin
  process
    variable n : natural := 20;
  begin
    assert total(naturals(make(n, 4))) = 23 severity failure;
    report integer'image(total(naturals(make(n, -1))));
    wait;
  end process;
end architecture;

-- ==== bf_vhdl_enumeration_out_formal_subtype_check ====
-- A value assigned to an out formal belongs to the formal's subtype (IEEE
-- 1076-2008 10.6.2.1, 4.2.2.2): `blue` is outside `col range red to
-- green`.
entity bf_vhdl_enumeration_out_formal_subtype_check is
end entity;

architecture sim of bf_vhdl_enumeration_out_formal_subtype_check is
  type col is (red, green, blue, black, white);
  subtype sc is col range red to green;
  procedure put(o : out sc; w : col) is
  begin
    o := w;
  end procedure;
begin
  process
    variable x : col;
  begin
    put(x, green);
    put(x, blue);
    report "stored " & col'image(x);
    report "PASS";
    wait;
  end process;
end architecture;

-- ==== bf_vhdl_enumeration_variable_subtype_check ====
-- A value assigned to a variable belongs to its subtype (IEEE 1076-2008
-- 10.6.2.1): `blue` is outside `col range red to green`, an error, not a
-- stored value.
entity bf_vhdl_enumeration_variable_subtype_check is
end entity;

architecture sim of bf_vhdl_enumeration_variable_subtype_check is
  type col is (red, green, blue, black, white);
  subtype sc is col range red to green;
begin
  process
    variable x : sc;
    variable w : col := green;
  begin
    x := w;
    w := blue;
    x := w;
    report "stored " & col'image(x);
    report "PASS";
    wait;
  end process;
end architecture;

-- ==== bf_vhdl_executed_call_length ====
-- A call whose actual's length depends on a generic and does not match the constrained formal's
-- is an error when it is executed (IEEE 1076-2008 4.2.2.2, 5.3.2.2).
library ieee;
use ieee.std_logic_1164.all;
entity bf_vhdl_executed_call_length is
  generic (width : positive := 5);
end entity;
architecture test of bf_vhdl_executed_call_length is
  signal calls : natural := 0;
  procedure take(value : in std_logic_vector(7 downto 0)) is
  begin
    assert value'length = 8 severity failure;
  end procedure;
  procedure give(variable value : out std_logic_vector(7 downto 0)) is
  begin
    value := x"A5";
  end procedure;
  function count(value : std_logic_vector(7 downto 0)) return natural is
  begin
    return value'length;
  end function;
begin
  process is
    variable data : std_logic_vector(width - 1 downto 0) := (others => '1');
    variable whole : std_logic_vector(7 downto 0);
    variable total : natural := 0;
  begin
    whole := (others => '0');
    whole(width - 1 downto 0) := data;
    take(whole);
    if width = 5 then
      take(data);
    end if;
    report "PASS";
    wait;
  end process;
end architecture;

-- ==== bf_vhdl_folded_call_deferred_actual_out_of_range ====
--
-- A call whose value does not depend on its actual's value is still an
-- error when the actual does not belong to the formal's subtype (IEEE
-- 1076-2008 4.2.2.2, 14.6): `fr(n)` with fr(x : integer range 2 to 9)
-- returning 7 is not 7 when n is 10, also inside a larger expression.
-- (nvc reports it; xsim 2025.2.1 skips the check and prints READ 126.)
entity bf_vhdl_folded_call_deferred_actual_out_of_range is
end entity;

architecture sim of bf_vhdl_folded_call_deferred_actual_out_of_range is
  function fr(x : integer range 2 to 9) return integer is
  begin
    return 7;
  end function;
begin
  process
    variable n : integer := 2;
    variable acc : integer := 0;
  begin
    for i in 2 to 10 loop
      n := i;
      acc := acc + 2 * fr(n);
      report "READ " & integer'image(acc);
    end loop;
    wait;
  end process;
end architecture;

-- ==== bf_vhdl_folded_call_formal_subtype_check ====
--
-- An actual that does not belong to its formal's subtype is an error
-- (IEEE 1076-2008 4.2.2.2, 14.6), also when the call's actual is a
-- constant and the function's value could be computed during elaboration:
-- `fn(cm1)` with fn(x : NATURAL) is not fn's body's value -1 + 1.
entity bf_vhdl_folded_call_formal_subtype_check is
end entity;

architecture sim of bf_vhdl_folded_call_formal_subtype_check is
  constant cm1 : integer := -1;

  function fn(x : natural) return integer is
  begin
    return x + 1;
  end function;
begin
  process
  begin
    report "fn(cm1) = " & integer'image(fn(cm1));
    report "FAIL: no subtype error" severity failure;
    wait;
  end process;
end architecture;

-- ==== bf_vhdl_folded_call_result_subtype_check ====
--
-- A function's value must belong to its result subtype (IEEE 1076-2008
-- 10.13), also when the call's actuals are constants and its value could
-- be computed during elaboration: `fneg(cm1)` returning NATURAL is an
-- error, not -1.
entity bf_vhdl_folded_call_result_subtype_check is
end entity;

architecture sim of bf_vhdl_folded_call_result_subtype_check is
  constant cm1 : integer := -1;

  function fneg(x : integer) return natural is
  begin
    return x;
  end function;
begin
  process
  begin
    report "fneg(cm1) = " & integer'image(fneg(cm1));
    report "FAIL: no subtype error" severity failure;
    wait;
  end process;
end architecture;

-- ==== bf_vhdl_folded_call_static_slice_actual_bounds ====
--
-- A call whose value its actual's length decides is still a call: its
-- actual, a slice with static bounds, is evaluated, and a slice whose
-- bounds lie outside its prefix's index range is an error (IEEE 1076-2008
-- 8.5), not a value folded from the slice's length.
entity bf_vhdl_folded_call_static_slice_actual_bounds is
end entity;

architecture sim of bf_vhdl_folded_call_static_slice_actual_bounds is
  subtype s3 is string(1 to 3);

  function l3(s : s3) return natural is
  begin
    return s'length;
  end function;
begin
  process
    variable v5 : string(1 to 5) := "abcde";
  begin
    report "in range: " & integer'image(l3(v5(2 to 4)));
    wait for 1 ns;
    report "outside: " & integer'image(l3(v5(4 to 6)));
    report "missed error" severity failure;
    wait;
  end process;
end architecture;

-- ==== bf_vhdl_length_decided_relation_slice_bounds ====
--
-- A relation whose result its operands' lengths decide (a slice against a
-- null array, 9.2.3) still evaluates its operands, and a slice whose range
-- (here another object's, by 'RANGE) lies outside its prefix's index range
-- is an error (IEEE 1076-2008 8.5).
entity bf_vhdl_length_decided_relation_slice_bounds is
end entity;

architecture sim of bf_vhdl_length_decided_relation_slice_bounds is
  type ia is array (natural range <>) of integer;
  constant ci : ia := (0, 1, 2, 3);
begin
  process
    variable vi : ia(3 to 6) := (3, 4, 5, 6);
    variable x35 : string(3 to 5) := "xyz";
    variable x24 : string(2 to 4) := "XYZ";
  begin
    report "in range: " & boolean'image(vi(x35'range) = ci(3 to 2));
    wait for 1 ns;
    report "outside: " & boolean'image(vi(x24'range) = ci(3 to 2));
    report "missed error" severity failure;
    wait;
  end process;
end architecture;

-- ==== bf_vhdl_long_array_conversion_element_check ====
-- IEEE 1076-2008 9.3.6: an element of an array conversion's result, here of 64 elements, belongs to the target's
-- element subtype.
entity bf_vhdl_long_array_conversion_element_check is
end entity;

architecture sim of bf_vhdl_long_array_conversion_element_check is
  type plain is array (0 to 63) of integer;
  type limited is array (0 to 63) of integer range 0 to 2;
begin
  process
    variable k : integer := 2;
    variable p : plain := (others => 1);
    variable a : limited;
  begin
    wait for 1 ns;
    a := limited(p);
    k := k + 1;
    p(1) := k;
    a := limited(p);
    report "a value outside of the element's subtype was accepted";
    wait;
  end process;
end architecture;

-- ==== bf_vhdl_matrix_assignment_shape ====
-- The value of an assignment has the length of the target in each dimension,
-- not only as many elements (IEEE 1076-2008 10.6.2.1).
entity bf_vhdl_matrix_assignment_shape is
end entity;

architecture test of bf_vhdl_matrix_assignment_shape is
  type grid is array (natural range <>, natural range <>) of integer;
  subtype two_by_three is grid(0 to 1, 0 to 2);
  subtype three_by_two is grid(0 to 2, 0 to 1);
begin
  process
    variable source : three_by_two := ((1, 2), (3, 4), (5, 6));
    variable target : two_by_three;
    variable run : boolean := true;
  begin
    if run then
      target := source;
    end if;
    report integer'image(target(1, 2));
    wait;
  end process;
end architecture;

-- ==== bf_vhdl_null_compare_slice_direction_check ====
-- A slice that is not null has both bounds in its prefix's index range and
-- its prefix's direction (IEEE 1076-2008 8.5), compared with a null array
-- too: evaluating `b8(x'range) = bn` with x 4 downto 2 is an error.
entity bf_vhdl_null_compare_slice_direction_check is
end entity;

architecture sim of bf_vhdl_null_compare_slice_direction_check is
  constant b8 : bit_vector(1 to 8) := "10110100";
  constant bn : bit_vector(3 to 2) := (others => '0');
  constant s8 : string(1 to 8) := "abcdefgh";

  procedure compare(x : bit_vector; y : string) is
  begin
    report "unexpected: " & boolean'image(b8(x'range) = bn);
  end procedure;
begin
  process
    variable vx : bit_vector(4 downto 2);
    variable vy : string(4 downto 2);
  begin
    compare(vx, vy);
    wait;
  end process;
end architecture;

-- ==== bf_vhdl_null_compare_slice_index_check ====
-- A slice that is not null has both bounds in its prefix's index range and
-- its prefix's direction (IEEE 1076-2008 8.5), compared with a null array
-- too: evaluating `b8(x'range) = bn` with x 7 to 9 is an error.
entity bf_vhdl_null_compare_slice_index_check is
end entity;

architecture sim of bf_vhdl_null_compare_slice_index_check is
  constant b8 : bit_vector(1 to 8) := "10110100";
  constant bn : bit_vector(3 to 2) := (others => '0');
  constant s8 : string(1 to 8) := "abcdefgh";

  procedure compare(x : bit_vector; y : string) is
  begin
    report "unexpected: " & boolean'image(b8(x'range) = bn);
  end procedure;
begin
  process
    variable vx : bit_vector(7 to 9);
    variable vy : string(7 to 9);
  begin
    compare(vx, vy);
    wait;
  end process;
end architecture;

-- ==== bf_vhdl_null_compare_string_slice_index_check ====
-- A slice that is not null has both bounds in its prefix's index range and
-- its prefix's direction (IEEE 1076-2008 8.5), compared with a null array
-- too: evaluating `s8(y'range) = ""` with x 7 to 9 is an error.
entity bf_vhdl_null_compare_string_slice_index_check is
end entity;

architecture sim of bf_vhdl_null_compare_string_slice_index_check is
  constant b8 : bit_vector(1 to 8) := "10110100";
  constant bn : bit_vector(3 to 2) := (others => '0');
  constant s8 : string(1 to 8) := "abcdefgh";

  procedure compare(x : bit_vector; y : string) is
  begin
    report "unexpected: " & boolean'image(s8(y'range) = "");
  end procedure;
begin
  process
    variable vx : bit_vector(7 to 9);
    variable vy : string(7 to 9);
  begin
    compare(vx, vy);
    wait;
  end process;
end architecture;

-- ==== bf_vhdl_null_slice_direction_call_result_null ====
-- A slice whose range runs the other way from its prefix's index range is
-- an error when it is evaluated, a null slice too (IEEE 1076-2008 8.5: only
-- the bounds of a null slice are exempt from the check).
entity bf_vhdl_null_slice_direction_call_result_null is end;
architecture sim of bf_vhdl_null_slice_direction_call_result_null is
  function id(s : bit_vector) return bit_vector is begin return s; end;
  function ln(s : bit_vector) return integer is begin return s'length; end;
  function sl(s : string) return integer is begin return s'length; end;
  
begin
  process
    variable vd : bit_vector(8 downto 1) := "10110100";
    variable st : string(1 to 5) := "abcde";
    variable k : integer := 1; variable m : integer := 3; variable n : integer;
    variable x : bit_vector(5 to 4);
  begin
    wait for 1 ns;
    n := ln(id(vd)(k to k - 1));
    report "no error " & integer'image(n);
    wait;
  end process;
end architecture;

-- ==== bf_vhdl_null_slice_direction_formal_null ====
-- A slice whose range runs the other way from its prefix's index range is
-- an error when it is evaluated, a null slice too (IEEE 1076-2008 8.5: only
-- the bounds of a null slice are exempt from the check).
entity bf_vhdl_null_slice_direction_formal_null is end;
architecture sim of bf_vhdl_null_slice_direction_formal_null is
  function id(s : bit_vector) return bit_vector is begin return s; end;
  function ln(s : bit_vector) return integer is begin return s'length; end;
  function sl(s : string) return integer is begin return s'length; end;
  procedure p(s : bit_vector; r : out integer) is begin r := ln(s(s'low to s'low - 1)); end;
begin
  process
    variable vd : bit_vector(8 downto 1) := "10110100";
    variable st : string(1 to 5) := "abcde";
    variable k : integer := 1; variable m : integer := 3; variable n : integer;
    variable x : bit_vector(5 to 4);
  begin
    wait for 1 ns;
    p(vd, n);
    report "no error " & integer'image(n);
    wait;
  end process;
end architecture;

-- ==== bf_vhdl_null_slice_direction_null_prefix ====
-- A slice whose range runs the other way from its prefix's index range is
-- an error, a null one too (8.5), also when the prefix's own range has one
-- element or none: its direction is its declared subtype's.
entity bf_vhdl_null_slice_direction_null_prefix is
end entity;
architecture sim of bf_vhdl_null_slice_direction_null_prefix is
  function len(s : string) return integer is
  begin
    return s'length;
  end function;
begin
  process
    variable w : string(1 to 0);
  begin
    report "length " & integer'image(len(w(0 downto 1)));
    wait;
  end process;
end architecture;
