-- fsim-expect-run: top=bf_vhdl_null_slice_direction_one_element_prefix std=2008
-- fsim-expect-text: VHDL slice direction differs
-- fsim-expect-run: top=bf_vhdl_null_slice_direction_range_attribute_null std=2008
-- fsim-expect-text: VHDL slice direction differs
-- fsim-expect-run: top=bf_vhdl_null_slice_direction_runtime_bounds_null std=2008
-- fsim-expect-text: VHDL slice direction differs
-- fsim-expect-run: top=bf_vhdl_null_slice_direction_static_null std=2008
-- fsim-expect-text: VHDL slice direction differs
-- fsim-expect-run: top=bf_vhdl_null_slice_direction_string_null std=2008
-- fsim-expect-text: VHDL slice direction differs
-- fsim-expect-run: top=bf_vhdl_null_slice_target_length std=2008
-- fsim-expect-text: does not match its target's length
-- fsim-expect-run: top=bf_vhdl_null_target_length std=2008
-- fsim-expect-text: VHDL array length does not match its target's length
-- fsim-expect-run: top=bf_vhdl_out_actual_element_subtype_check std=2008
-- fsim-expect-text: VHDL value outside of the INTEGER subtype range 0 to 2 (value 3)
-- fsim-expect-run: top=bf_vhdl_physical_quotient_range std=2008
-- fsim-expect-text: 100000000000
-- fsim-expect-run: top=bf_vhdl_qualified_constrained_null_slice_length std=2008
-- fsim-expect-text: VHDL array length 0 does not match its target's length
-- fsim-expect-run: top=bf_vhdl_qualified_null_slice_length_check std=2008
-- fsim-expect-text: qualified expression value length does not match
-- fsim-expect-run: top=bf_vhdl_qualified_standard_subtype_runtime_slice_length std=2008
-- fsim-expect-text: does not match
-- fsim-expect-run: top=bf_vhdl_qualified_string_length_check std=2008
-- fsim-expect-text: vhdl2008_runtime_errors_3.vhd:346:18: fatal[FSIM-RUN-CHECK]: VHDL qualified expression value length does not match
-- fsim-expect-run: top=bf_vhdl_real_formal_range_check std=2008
-- fsim-expect-text: VHDL value outside of the REAL subtype range
-- fsim-expect-run: top=bf_vhdl_record_element_enumeration_check std=2008
-- fsim-expect-text: VHDL value outside of the
-- fsim-expect-run: top=bf_vhdl_runtime_string_index_beyond std=2008
-- fsim-expect-text: index outside of the index range of a STRING
-- fsim-expect-run: top=bf_vhdl_scalar_function_string_formal_length_check std=2008
-- fsim-expect-text: vhdl2008_runtime_errors_3.vhd:456:46: fatal[FSIM-RUN-CHECK]: VHDL actual length does not match its subtype's length 3
-- fsim-expect-run: top=bf_vhdl_signal_element_subtype_check std=2008
-- fsim-expect-text: VHDL value outside of the INTEGER subtype range 0 to 2 (value 3)
-- fsim-expect-run: top=bf_vhdl_string_formal_element_write_out_of_range std=2008
-- fsim-expect-text: index outside of the index range of a STRING
-- fsim-expect-run: top=bf_vhdl_unused_scalar_formal_subtype_check std=2008
-- fsim-expect-text: fatal[FSIM-RUN-CHECK]: VHDL value outside of the INTEGER subtype range 0 to 2147483647 (value -1)
-- SPDX-License-Identifier: Apache-2.0
-- Topic file: 20 run-time error designs, each run as its own case (run_runtime_error.cmake).

-- ==== bf_vhdl_null_slice_direction_one_element_prefix ====
-- A slice whose range runs the other way from its prefix's index range is
-- an error, a null one too (8.5), also when the prefix's own range has one
-- element or none: its direction is its declared subtype's.
entity bf_vhdl_null_slice_direction_one_element_prefix is
end entity;
architecture sim of bf_vhdl_null_slice_direction_one_element_prefix is
  function len(s : string) return integer is
  begin
    return s'length;
  end function;
begin
  process
    variable w : string(5 to 5) := "a";
  begin
    report "length " & integer'image(len(w(5 downto 6)));
    wait;
  end process;
end architecture;

-- ==== bf_vhdl_null_slice_direction_range_attribute_null ====
-- A slice whose range runs the other way from its prefix's index range is
-- an error when it is evaluated, a null slice too (IEEE 1076-2008 8.5: only
-- the bounds of a null slice are exempt from the check).
entity bf_vhdl_null_slice_direction_range_attribute_null is end;
architecture sim of bf_vhdl_null_slice_direction_range_attribute_null is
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
    n := ln(vd(x'range));
    report "no error " & integer'image(n);
    wait;
  end process;
end architecture;

-- ==== bf_vhdl_null_slice_direction_runtime_bounds_null ====
-- A slice whose range runs the other way from its prefix's index range is
-- an error when it is evaluated, a null slice too (IEEE 1076-2008 8.5: only
-- the bounds of a null slice are exempt from the check).
entity bf_vhdl_null_slice_direction_runtime_bounds_null is end;
architecture sim of bf_vhdl_null_slice_direction_runtime_bounds_null is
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
    n := ln(vd(k to k - 1));
    report "no error " & integer'image(n);
    wait;
  end process;
end architecture;

-- ==== bf_vhdl_null_slice_direction_static_null ====
-- A slice whose range runs the other way from its prefix's index range is
-- an error when it is evaluated, a null slice too (IEEE 1076-2008 8.5: only
-- the bounds of a null slice are exempt from the check).
entity bf_vhdl_null_slice_direction_static_null is end;
architecture sim of bf_vhdl_null_slice_direction_static_null is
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
    n := ln(vd(1 to 0));
    report "no error " & integer'image(n);
    wait;
  end process;
end architecture;

-- ==== bf_vhdl_null_slice_direction_string_null ====
-- A slice whose range runs the other way from its prefix's index range is
-- an error when it is evaluated, a null slice too (IEEE 1076-2008 8.5: only
-- the bounds of a null slice are exempt from the check).
entity bf_vhdl_null_slice_direction_string_null is end;
architecture sim of bf_vhdl_null_slice_direction_string_null is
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
    n := sl(st(m downto m + 1));
    report "no error " & integer'image(n);
    wait;
  end process;
end architecture;

-- ==== bf_vhdl_null_slice_target_length ====
-- IEEE 1076-2008 10.6.2.1: a value with elements does not match a null slice.
entity bf_vhdl_null_slice_target_length is
end entity;

architecture sim of bf_vhdl_null_slice_target_length is
  function plain(v : bit_vector) return bit_vector is
  begin
    return v;
  end function;
begin
  process
    variable v : bit_vector(4 downto 0);
    variable w : bit_vector(7 downto 0);
  begin
    v(-1 downto 0) := plain(w);
    report "VIOLATION MISSED";
    wait;
  end process;
end architecture;

-- ==== bf_vhdl_null_target_length ====
-- IEEE 1076-2008 10.6.2.1: a value of three elements assigned to a null array
-- variable is an error, also when only the call of a function gives the value.
library ieee;
use ieee.std_logic_1164.all;
use ieee.numeric_std.all;
entity bf_vhdl_null_target_length is end entity;
architecture sim of bf_vhdl_null_target_length is
  function copy(t : unsigned) return unsigned is
    variable v : unsigned(t'length - 1 downto 0) := (others => '0');
  begin
    return v;
  end function;
begin
  process
    variable empty : unsigned(0 downto 1);
    variable three : unsigned(2 downto 0);
  begin
    empty := copy(empty);
    report "a null value fits";
    empty := copy(three);
    report "never reached";
    wait;
  end process;
end architecture;

-- ==== bf_vhdl_out_actual_element_subtype_check ====
-- IEEE 1076-2008 10.5.2.1, 10.6.2.1, 9.3.3: the value an out formal
-- gives an element of its actual (4.2.2.2)
-- belongs to the element's subtype.
entity bf_vhdl_out_actual_element_subtype_check is
end entity;

architecture sim of bf_vhdl_out_actual_element_subtype_check is
  type elements is array (0 to 3) of integer range 0 to 2;
  procedure give(v : out integer; n : integer) is
  begin
    v := n;
  end procedure;
  signal clock : bit := '0';
begin
  process
    variable k : integer := 2;
    variable a : elements;
  begin
    wait for 1 ns;
    k := k + 1;
    give(a(1), k);
    report "a value outside of the element's subtype was accepted";
    wait;
  end process;
end architecture;

-- ==== bf_vhdl_physical_quotient_range ====
-- A quotient of two TIME values outside the range of INTEGER cannot be assigned to an INTEGER (IEEE 1076-2008 5.2.3,
-- 9.3.6).
entity bf_vhdl_physical_quotient_range is end entity;
architecture sim of bf_vhdl_physical_quotient_range is
begin
  process
    variable a : time := 100 us;
    variable b : time := 1 fs;
    variable n : integer;
  begin
    n := a / b;
    report integer'image(n);
    wait;
  end process;
end architecture;

-- ==== bf_vhdl_qualified_constrained_null_slice_length ====
-- A qualified expression converts its operand to the subtype of its type
-- mark (IEEE 1076-2008 9.3.5): a null slice with run-time bounds qualified
-- by a constrained subtype of three elements is a length error.
entity bf_vhdl_qualified_constrained_null_slice_length is
end entity;

architecture sim of bf_vhdl_qualified_constrained_null_slice_length is
  subtype T is bit_vector;
  subtype T24 is bit_vector(2 to 4);
  function nl(s : T) return integer is
  begin
    return s'length;
  end function;
begin
  process
    variable v8 : T(1 to 8) := "10110100";
    variable k : integer := 3;
    variable m : integer := 2;
  begin
    report integer'image(nl(T24'(v8(k to m))));
    wait;
  end process;
end architecture;

-- ==== bf_vhdl_qualified_null_slice_length_check ====
-- A qualified expression of a constrained STRING subtype takes only a value
-- of its length (IEEE 1076-2008 9.3.5); a null slice by a static range
-- attribute has length 0.
entity bf_vhdl_qualified_null_slice_length_check is
end entity;

architecture sim of bf_vhdl_qualified_null_slice_length_check is
  subtype T24 is string(2 to 4);
  constant cn : string(3 to 2) := (others => 'q');
  procedure show(v : string) is
  begin
    report integer'image(v'left) & "," & integer'image(v'right) & " '" & v & "'";
  end procedure;
begin
  process
    variable v8 : string(1 to 8) := "abcdefgh";
  begin
    show(T24'(v8(cn'range)));
    report "FAIL: no length error";
    wait;
  end process;
end architecture;

-- ==== bf_vhdl_qualified_standard_subtype_runtime_slice_length ====
-- Two subtypes of BIT_VECTOR are of one type: a slice of an object of one
-- qualified by a constrained subtype of the other is legal (9.3.5), and
-- converted to that subtype: of equal length it is assigned, of another
-- length it is the run-time length error.
entity bf_vhdl_qualified_standard_subtype_runtime_slice_length is
end entity;

architecture sim of bf_vhdl_qualified_standard_subtype_runtime_slice_length is
  subtype T is bit_vector;
  subtype T24 is bit_vector(2 to 4);
begin
  process
    variable v8 : T(1 to 8) := "10110100";
    variable r : T24;
    variable k : integer := 2;
    variable m : integer := 4;
  begin
    r := T24'(v8(k to m));
    assert r = "011" report "FAIL: equal length value" severity error;
    m := 3;
    r := T24'(v8(k to m));
    report "FAIL: no length error" severity error;
    wait;
  end process;
end architecture;

-- ==== bf_vhdl_qualified_string_length_check ====
-- IEEE 1076-2008 9.3.5: evaluating a qualified expression converts its
-- operand to the subtype the type mark denotes; s3'(s(x'range)) of a slice
-- two elements long, with s3 a STRING subtype three elements long, is an
-- error (KF-1217-55: the two elements were taken). The call with a slice
-- of the subtype's length runs first. xsim 2025.2 reports it when it
-- elaborates; nvc takes three elements from the prefix.
entity bf_vhdl_qualified_string_length_check is
end entity;

architecture sim of bf_vhdl_qualified_string_length_check is
  subtype s3 is string(1 to 3);
  function mk(l, r : integer) return string is
    variable a : string(l to r) := (others => '.');
  begin
    return a;
  end function;
  procedure q(s : string; x : string) is
  begin
    report "'" & s3'(s(x'range)) & "'";
  end procedure;
begin
  process
    variable va : string(1 to 5) := "abcde";
  begin
    q(va, mk(2, 4));
    q(va, mk(2, 3));
    report "not reached" severity failure;
    wait;
  end process;
end architecture;

-- ==== bf_vhdl_real_formal_range_check ====
-- An actual outside a REAL formal's range is an error (4.2.2.1, 14.6).
entity bf_vhdl_real_formal_range_check is
end entity;

architecture sim of bf_vhdl_real_formal_range_check is
  function fr(x : real range 0.0 to 1.0) return natural is
  begin
    return 9;
  end function;
begin
  process
    variable r : real := 0.5;
    variable n : natural;
  begin
    n := fr(r);
    report "in range: " & integer'image(n);
    r := 2.0;
    n := fr(r);
    report "FAIL: no range error " & integer'image(n) severity error;
    wait;
  end process;
end architecture;

-- ==== bf_vhdl_record_element_enumeration_check ====
-- IEEE 1076-2008 10.5.2.1, 10.6.2.1, 9.3.3: a record element of an
-- enumeration subtype
-- belongs to the element's subtype.
entity bf_vhdl_record_element_enumeration_check is
end entity;

architecture sim of bf_vhdl_record_element_enumeration_check is
  type color is (red, orange, yellow, green, blue);
  subtype warm is color range red to yellow;
  type pair is record
    f : warm;
    n : integer;
  end record;
  signal clock : bit := '0';
begin
  process
    variable k : integer := 2;
    variable r : pair;
  begin
    wait for 1 ns;
    k := k + 1;
    r.f := color'val(k);
    report "a value outside of the element's subtype was accepted";
    wait;
  end process;
end architecture;

-- ==== bf_vhdl_runtime_string_index_beyond ====
-- IEEE 1076-2008 8.4: the index of an indexed name shall belong to the
-- prefix's index range. An unconstrained STRING formal has its actual's
-- range (4.2.2.2): index 8 of an actual "abc" indexed 5 to 7 lies past its
-- right bound, one position beyond its length, and is an error.
entity bf_vhdl_runtime_string_index_beyond is
end entity;

architecture t of bf_vhdl_runtime_string_index_beyond is
  function at(v : string; i : integer) return character is
  begin
    return v(i);
  end;
begin
  process
    variable s : string(5 to 7) := "abc";
    variable c : character;
  begin
    c := at(s, 7);
    assert c = 'c' severity failure;
    c := at(s, 8);
    report "index 8 was read: " & c;
    wait;
  end process;
end architecture;

-- ==== bf_vhdl_scalar_function_string_formal_length_check ====
-- The actual of a constrained STRING formal has the formal's length (IEEE
-- 1076-2008 4.2.2.1, 14.6), also when the function returns a scalar that
-- only the formal's subtype gives (`return s'length`): the call was folded
-- to 3 without checking the actual.
entity bf_vhdl_scalar_function_string_formal_length_check is
end entity;

architecture sim of bf_vhdl_scalar_function_string_formal_length_check is
  subtype s3 is string(1 to 3);
  function n3(s : s3) return integer is
  begin
    return s'length;
  end function;
begin
  process
    variable vc : string(1 to 5) := "abcde";
    variable i : integer := 2;
  begin
    report "unexpected: " & integer'image(n3(vc(1 to i)));
    wait;
  end process;
end architecture;

-- ==== bf_vhdl_signal_element_subtype_check ====
-- IEEE 1076-2008 10.5.2.1, 10.6.2.1, 9.3.3: a signal array element
-- belongs to the element's subtype.
entity bf_vhdl_signal_element_subtype_check is
end entity;

architecture sim of bf_vhdl_signal_element_subtype_check is
  type elements is array (0 to 3) of integer range 0 to 2;
  signal s : elements;
  signal clock : bit := '0';
begin
  process
    variable k : integer := 2;
  begin
    wait for 1 ns;
    k := k + 1;
    s(1) <= k;
    wait for 1 ns;
    report "a value outside of the element's subtype was accepted";
    wait;
  end process;
end architecture;

-- ==== bf_vhdl_string_formal_element_write_out_of_range ====
-- IEEE 1076-2008 8.4: the index of an indexed name must belong to the
-- index range of its prefix; an element of a STRING formal written outside
-- it is an error when the assignment executes (audit r47 P2: the write was
-- dropped and the run went on).
entity bf_vhdl_string_formal_element_write_out_of_range is end;
architecture sim of bf_vhdl_string_formal_element_write_out_of_range is
  procedure put(w : inout string; i : integer) is
  begin
    w(i) := 'x';
  end;
begin
  process
    variable u : string(1 to 2) := "ab";
  begin
    put(u, 2);
    assert u = "ax" report "in range" severity failure;
    put(u, 5);
    report "not reached";
    wait;
  end process;
end;

-- ==== bf_vhdl_unused_scalar_formal_subtype_check ====
-- Each actual belongs to its formal's subtype (IEEE 1076-2008 4.2.2.2,
-- 14.6), also when the function body never reads the formal: a call whose
-- result did not depend on the actual was folded without the check.
entity bf_vhdl_unused_scalar_formal_subtype_check is
end entity;

architecture sim of bf_vhdl_unused_scalar_formal_subtype_check is
  function f(x : natural) return integer is
  begin
    return 5;
  end function;
begin
  process
    variable i : integer := -1;
  begin
    report "unexpected: " & integer'image(f(i));
    wait;
  end process;
end architecture;
