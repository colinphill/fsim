-- fsim-expect-run: top=m45_run_check_function_and_length std=2008
-- fsim-expect-text: vhdl2008_runtime_errors_5.vhd:74:5: fatal[FSIM-RUN-CHECK]
-- fsim-expect-run: top=m45_run_check_function_concat_length std=2008
-- fsim-expect-text: vhdl2008_runtime_errors_5.vhd:110:5: fatal[FSIM-RUN-CHECK]
-- fsim-expect-run: top=m45_run_check_function_constrained_length std=2008
-- fsim-expect-text: vhdl2008_runtime_errors_5.vhd:136:5: fatal[FSIM-RUN-CHECK]
-- fsim-expect-run: top=m45_run_check_function_conversion_length std=2008
-- fsim-expect-text: vhdl2008_runtime_errors_5.vhd:180:5: fatal[FSIM-RUN-CHECK]
-- fsim-expect-run: top=m45_run_check_function_length std=2008
-- fsim-expect-text: vhdl2008_runtime_errors_5.vhd:210:5: fatal[FSIM-RUN-CHECK]: VHDL array length 5 does not match its target's length; process 'm45_run_check_function_length.p'
-- fsim-expect-run: top=m45_run_check_function_nested_length std=2008
-- fsim-expect-text: vhdl2008_runtime_errors_5.vhd:243:5: fatal[FSIM-RUN-CHECK]: VHDL array length 5 does not match its target's length; process 'm45_run_check_function_nested_length.p'
-- fsim-expect-run: top=m45_run_check_function_not_call_length std=2008
-- fsim-expect-text: vhdl2008_runtime_errors_5.vhd:279:5: fatal[FSIM-RUN-CHECK]
-- fsim-expect-run: top=m45_run_check_function_not_length std=2008
-- fsim-expect-text: vhdl2008_runtime_errors_5.vhd:315:5: fatal[FSIM-RUN-CHECK]
-- fsim-expect-run: top=m45_run_check_function_shaped_slice_length std=2008
-- fsim-expect-text: vhdl2008_runtime_errors_5.vhd:345:5: fatal[FSIM-RUN-CHECK]
-- fsim-expect-run: top=m45_run_check_function_shift_length std=2008
-- fsim-expect-text: vhdl2008_runtime_errors_5.vhd:381:5: fatal[FSIM-RUN-CHECK]
-- fsim-expect-run: top=m45_run_check_function_slice_length std=2008
-- fsim-expect-text: vhdl2008_runtime_errors_5.vhd:411:5: fatal[FSIM-RUN-CHECK]: VHDL array length
-- fsim-expect-run: top=m45_run_check_index_range std=2008
-- fsim-expect-text: vhdl2008_runtime_errors_5.vhd:438:5: fatal[FSIM-RUN-CHECK]: VHDL index is outside the index range of its prefix; process 'm45_run_check_index_range.p'
-- fsim-expect-run: top=m45_run_check_null_access std=2008
-- fsim-expect-text: vhdl2008_runtime_errors_5.vhd:460:10: fatal[FSIM-RUN-CHECK]: VHDL access dereference used a null, stale, or foreign handle; process 'm45_run_check_null_access.p'
-- fsim-expect-run: top=m45_run_check_numeric_dynamic_size std=2008
-- fsim-expect-text: vhdl2008_runtime_errors_5.vhd:488:5: fatal[FSIM-RUN-CHECK]: VHDL array length 8 does not match its target's length; process 'm45_run_check_numeric_dynamic_size.p'
-- fsim-expect-run: top=m45_run_check_slice_length std=2008
-- fsim-expect-text: vhdl2008_runtime_errors_5.vhd:516:5: fatal[FSIM-RUN-CHECK]: VHDL STRING assignment length does not match the constrained target; process 'm45_run_check_slice_length.p'
-- fsim-expect-run: top=m45_run_check_standard_subtype_conversion_length std=2008
-- fsim-expect-text: vhdl2008_runtime_errors_5.vhd:539:5: fatal[FSIM-RUN-CHECK]: VHDL array length 5 does not match its target's length
-- fsim-expect-run: top=m45_run_check_string_subtype_conversion_length std=2008
-- fsim-expect-text: vhdl2008_runtime_errors_5.vhd:572:5: fatal[FSIM-RUN-CHECK]: VHDL array length
-- fsim-expect-run: top=m45_run_check_value_range std=2008
-- fsim-expect-text: vhdl2008_runtime_errors_5.vhd:601:5: fatal[FSIM-RUN-CHECK]: VHDL value outside of the INTEGER subtype range 0 to 2147483647 (value -1); process 'm45_run_check_value_range.p'
-- fsim-expect-run: top=vhdl_access_part_write_index_range_20261126 std=2008
-- fsim-expect-text: fatal[FSIM-RUN-CHECK]: VHDL index is outside the index range of its prefix
-- fsim-expect-run: top=vhdl_access_part_write_slice_range_20261126 std=2008
-- fsim-expect-text: fatal[FSIM-RUN-CHECK]: VHDL index is outside the index range of its prefix
-- SPDX-License-Identifier: Apache-2.0
-- Topic file: 20 run-time error designs, each run as its own case (run_runtime_error.cmake).

-- ==== m45_run_check_function_and_length ====
-- IEEE 1076-2008 10.6.2.1: f returns b and b (9.2.2), whose result has the left operand's length: 5 elements, and the
-- target v has 4, an error when the assignment executes. FSIM-RUN-CHECK
-- names the assignment that makes the call, not `return` (F-K-V178).
-- The length comes from a signal, so no tool folds it. Vivado xsim
-- 2025.2.1 (xelab --rangecheck): "Array sizes do not match, left array
-- has 4 elements, right array has 5 elements".
entity m45_run_check_function_and_length is
end entity;
architecture a of m45_run_check_function_and_length is
  type word is array (natural range <>) of bit;
  type bits is array (natural range <>) of bit;
  signal four : integer := 0;
  function g(x : integer) return word is
    variable c : word(1 to x + 1);
  begin
    return c;
  end function;
  function f(x : integer) return word is
    variable b : word(1 to x + 1);
    variable u : bits(1 to x + 1);
  begin
    return b and b;
  end function;
begin
  four <= 4 after 1 ns;
  p : process
    variable v : word(3 downto 0);
  begin
    wait for 2 ns;
    v := f(four);
    report "PASS";
    wait;
  end process;
end architecture;

-- ==== m45_run_check_function_concat_length ====
-- IEEE 1076-2008 10.6.2.1: f returns a concatenation (9.2.5) of b and one element: 5 elements, and the
-- target v has 4, an error when the assignment executes. FSIM-RUN-CHECK
-- names the assignment that makes the call, not `return` (F-K-V178).
-- The length comes from a signal, so no tool folds it. Vivado xsim
-- 2025.2.1 (xelab --rangecheck): "Array sizes do not match, left array
-- has 4 elements, right array has 5 elements".
entity m45_run_check_function_concat_length is
end entity;
architecture a of m45_run_check_function_concat_length is
  type word is array (natural range <>) of bit;
  type bits is array (natural range <>) of bit;
  signal four : integer := 0;
  function g(x : integer) return word is
    variable c : word(1 to x + 1);
  begin
    return c;
  end function;
  function f(x : integer) return word is
    variable b : word(1 to x);
    variable u : bits(1 to x + 1);
  begin
    return b & '0';
  end function;
begin
  four <= 4 after 1 ns;
  p : process
    variable v : word(3 downto 0);
  begin
    wait for 2 ns;
    v := f(four);
    report "PASS";
    wait;
  end process;
end architecture;

-- ==== m45_run_check_function_constrained_length ====
-- IEEE 1076-2008 10.13: "the expression ... is first evaluated and
-- converted to the result subtype ... An error occurs at the place of the
-- return statement if the conversion fails." The return type nibble is
-- constrained, so the 5-element value fails its conversion (9.3.6) at
-- `return b;` itself, not at the assignment that makes the call (contrast
-- F-K-V178, where an unconstrained return type leaves the check to the
-- assignment). The length comes from a signal, so no tool folds it. Vivado
-- xsim 2025.2.1 (xelab --rangecheck) makes no check here and prints PASS,
-- contrary to 10.13; fsim follows the LRM.
entity m45_run_check_function_constrained_length is
end entity;
architecture a of m45_run_check_function_constrained_length is
  subtype nibble is bit_vector(3 downto 0);
  signal five : integer := 0;
  function f(x : integer) return nibble is
    variable b : bit_vector(1 to x);
  begin
    b := (others => '1');
    -- the failing conversion
    return b;
  end function;
begin
  five <= 5 after 1 ns;
  p : process
    variable v : nibble;
  begin
    wait for 2 ns;
    v := f(five);
    report "PASS";
    wait;
  end process;
end architecture;

-- ==== m45_run_check_function_conversion_length ====
-- IEEE 1076-2008 10.6.2.1: f returns a type conversion (9.3.6) of u to the closely related type word: 5 elements, and the
-- target v has 4, an error when the assignment executes. FSIM-RUN-CHECK
-- names the assignment that makes the call, not `return` (F-K-V178).
-- The length comes from a signal, so no tool folds it. Vivado xsim
-- 2025.2.1 (xelab --rangecheck): "Array sizes do not match, left array
-- has 4 elements, right array has 5 elements".
entity m45_run_check_function_conversion_length is
end entity;
architecture a of m45_run_check_function_conversion_length is
  type word is array (natural range <>) of bit;
  type bits is array (natural range <>) of bit;
  signal four : integer := 0;
  function g(x : integer) return word is
    variable c : word(1 to x + 1);
  begin
    return c;
  end function;
  function f(x : integer) return word is
    variable b : word(1 to x + 1);
    variable u : bits(1 to x + 1);
  begin
    return word(u);
  end function;
begin
  four <= 4 after 1 ns;
  p : process
    variable v : word(3 downto 0);
  begin
    wait for 2 ns;
    v := f(four);
    report "PASS";
    wait;
  end process;
end architecture;

-- ==== m45_run_check_function_length ====
-- IEEE 1076-2008 10.6.2.1: the function result has 5 elements and the
-- target v has 4, an error when the assignment executes. fsim converts the
-- result to the target's length as the function returns; FSIM-RUN-CHECK
-- names the assignment `v := f(five);` that makes the call (F-K-V178), not
-- `return b;`. The
-- length comes from a signal, so no tool folds it. Vivado xsim 2025.2.1
-- (xelab --rangecheck): "Array sizes do not
-- match, left array has 4 elements, right array has 5 elements".
entity m45_run_check_function_length is
end entity;
architecture a of m45_run_check_function_length is
  signal five : integer := 0;
  function f(x : integer) return bit_vector is
    variable b : bit_vector(1 to x);
  begin
    return b;
  end function;
begin
  five <= 5 after 1 ns;
  p : process
    variable v : bit_vector(3 downto 0);
  begin
    wait for 2 ns;
    v := f(five);
    report "PASS";
    wait;
  end process;
end architecture;

-- ==== m45_run_check_function_nested_length ====
-- IEEE 1076-2008 10.6.2.1, 4.2.1: g returns the value f returns, 5
-- elements; g's result type is unconstrained, so neither `return` checks a
-- length, and the target v has 4, an error when the assignment executes.
-- FSIM-RUN-CHECK names the assignment that makes the outer call (F-K-V178).
-- The length comes from a signal, so no tool folds it. Vivado xsim 2025.2.1
-- (xelab --rangecheck): "Array sizes do not match, left array has 4
-- elements, right array has 5 elements".
entity m45_run_check_function_nested_length is
end entity;
architecture a of m45_run_check_function_nested_length is
  signal five : integer := 0;
  function f(x : integer) return bit_vector is
    variable b : bit_vector(1 to x);
  begin
    return b;
  end function;
  function g(x : integer) return bit_vector is
  begin
    return f(x);
  end function;
begin
  five <= 5 after 1 ns;
  p : process
    variable v : bit_vector(3 downto 0);
  begin
    wait for 2 ns;
    v := g(five);
    report "PASS";
    wait;
  end process;
end architecture;

-- ==== m45_run_check_function_not_call_length ====
-- IEEE 1076-2008 10.6.2.1: f returns not g(x) (9.2.2): the call's result has the length of g's value: 5 elements, and the
-- target v has 4, an error when the assignment executes. FSIM-RUN-CHECK
-- names the assignment that makes the call, not `return` (F-K-V178).
-- The length comes from a signal, so no tool folds it. Vivado xsim
-- 2025.2.1 (xelab --rangecheck): "Array sizes do not match, left array
-- has 4 elements, right array has 5 elements".
entity m45_run_check_function_not_call_length is
end entity;
architecture a of m45_run_check_function_not_call_length is
  type word is array (natural range <>) of bit;
  type bits is array (natural range <>) of bit;
  signal four : integer := 0;
  function g(x : integer) return word is
    variable c : word(1 to x + 1);
  begin
    return c;
  end function;
  function f(x : integer) return word is
    variable b : word(1 to x + 1);
    variable u : bits(1 to x + 1);
  begin
    return not g(x);
  end function;
begin
  four <= 4 after 1 ns;
  p : process
    variable v : word(3 downto 0);
  begin
    wait for 2 ns;
    v := f(four);
    report "PASS";
    wait;
  end process;
end architecture;

-- ==== m45_run_check_function_not_length ====
-- IEEE 1076-2008 10.6.2.1: f returns not b (9.2.2), whose result has b's length: 5 elements, and the
-- target v has 4, an error when the assignment executes. FSIM-RUN-CHECK
-- names the assignment that makes the call, not `return` (F-K-V178).
-- The length comes from a signal, so no tool folds it. Vivado xsim
-- 2025.2.1 (xelab --rangecheck): "Array sizes do not match, left array
-- has 4 elements, right array has 5 elements".
entity m45_run_check_function_not_length is
end entity;
architecture a of m45_run_check_function_not_length is
  type word is array (natural range <>) of bit;
  type bits is array (natural range <>) of bit;
  signal four : integer := 0;
  function g(x : integer) return word is
    variable c : word(1 to x + 1);
  begin
    return c;
  end function;
  function f(x : integer) return word is
    variable b : word(1 to x + 1);
    variable u : bits(1 to x + 1);
  begin
    return not b;
  end function;
begin
  four <= 4 after 1 ns;
  p : process
    variable v : word(3 downto 0);
  begin
    wait for 2 ns;
    v := f(four);
    report "PASS";
    wait;
  end process;
end architecture;

-- ==== m45_run_check_function_shaped_slice_length ====
-- IEEE 1076-2008 10.6.2.1, 8.5: the function returns a slice of 5 elements
-- of an array whose length is known only when the function runs, and the
-- target v has 4: an error when the assignment executes. The slice's
-- bounds are inside b's, so `return b(1 to x);` checks nothing that fails;
-- FSIM-RUN-CHECK names the assignment that makes the call (F-K-V178). The
-- length comes from a signal, so no tool folds it. Vivado xsim 2025.2.1
-- (xelab --rangecheck): "Array sizes do not match, left array has 4
-- elements, right array has 5 elements".
entity m45_run_check_function_shaped_slice_length is
end entity;
architecture a of m45_run_check_function_shaped_slice_length is
  signal five : integer := 0;
  function f(x : integer) return bit_vector is
    variable b : bit_vector(1 to x + 4);
  begin
    return b(1 to x);
  end function;
begin
  five <= 5 after 1 ns;
  p : process
    variable v : bit_vector(3 downto 0);
  begin
    wait for 2 ns;
    v := f(five);
    report "PASS";
    wait;
  end process;
end architecture;

-- ==== m45_run_check_function_shift_length ====
-- IEEE 1076-2008 10.6.2.1: f returns b sll 1 (9.2.4), whose result has b's length: 5 elements, and the
-- target v has 4, an error when the assignment executes. FSIM-RUN-CHECK
-- names the assignment that makes the call, not `return` (F-K-V178).
-- The length comes from a signal, so no tool folds it. Vivado xsim
-- 2025.2.1 (xelab --rangecheck): "Array sizes do not match, left array
-- has 4 elements, right array has 5 elements".
entity m45_run_check_function_shift_length is
end entity;
architecture a of m45_run_check_function_shift_length is
  type word is array (natural range <>) of bit;
  type bits is array (natural range <>) of bit;
  signal four : integer := 0;
  function g(x : integer) return word is
    variable c : word(1 to x + 1);
  begin
    return c;
  end function;
  function f(x : integer) return word is
    variable b : word(1 to x + 1);
    variable u : bits(1 to x + 1);
  begin
    return b sll 1;
  end function;
begin
  four <= 4 after 1 ns;
  p : process
    variable v : word(3 downto 0);
  begin
    wait for 2 ns;
    v := f(four);
    report "PASS";
    wait;
  end process;
end architecture;

-- ==== m45_run_check_function_slice_length ====
-- IEEE 1076-2008 10.6.2.1, 8.5: the function returns a slice of 5
-- elements and the target v has 4, an error when the assignment executes;
-- the slice's bounds are inside b's, so `return b(1 to x);` checks nothing
-- that fails. FSIM-RUN-CHECK names the assignment that makes the call
-- (F-K-V178), whatever form the returned value has. The length comes from a
-- signal, so no tool folds it. Vivado xsim 2025.2.1 (xelab --rangecheck):
-- "Array sizes do not match, left array has 4 elements, right array has 5
-- elements".
entity m45_run_check_function_slice_length is
end entity;
architecture a of m45_run_check_function_slice_length is
  signal five : integer := 0;
  function f(x : integer) return bit_vector is
    variable b : bit_vector(1 to 8);
  begin
    return b(1 to x);
  end function;
begin
  five <= 5 after 1 ns;
  p : process
    variable v : bit_vector(3 downto 0);
  begin
    wait for 2 ns;
    v := f(five);
    report "PASS";
    wait;
  end process;
end architecture;

-- ==== m45_run_check_index_range ====
-- IEEE 1076-2008 8.4: the index value 5 does not belong to the index range
-- 3 downto 0 of v, an error when the name is evaluated. F-K-V174: an index
-- check is named as one (it was "VHDL integer subtype range check failed").
-- The index comes from a signal, so no tool folds it. Vivado xsim 2025.2.1
-- (xelab --rangecheck): reaches PASS without a
-- report (with a static index it reports "index 5 is out of array
-- constraint 3 downto 0" at elaboration), a deviation from 8.4 that fsim
-- does not follow.
entity m45_run_check_index_range is
end entity;
architecture a of m45_run_check_index_range is
  signal five : integer := 0;
begin
  five <= 5 after 1 ns;
  p : process
    variable v : bit_vector(3 downto 0);
    variable k : integer;
  begin
    wait for 2 ns;
    k := five;
    v(k) := '1';
    report "PASS";
    wait;
  end process;
end architecture;

-- ==== m45_run_check_null_access ====
-- IEEE 1076-2008 8.3: p.all of the null access value q is an error.
-- F-K-V174: one FSIM-RUN-CHECK diagnostic (it was FSIM-RUN-ASSERT-0001
-- with "SimIR process N, instruction M:"). Vivado xsim 2025.2.1 (xelab
-- --rangecheck): reaches PASS without a
-- report, a deviation from 8.3 that fsim does not follow.
entity m45_run_check_null_access is
end entity;
architecture a of m45_run_check_null_access is
  type ip is access integer;
begin
  p : process
    variable q : ip;
    variable k : integer;
  begin
    wait for 1 ns;
    k := q.all;
    report "PASS";
    wait;
  end process;
end architecture;

-- ==== m45_run_check_numeric_dynamic_size ====
-- IEEE 1076-2008 16.8.5.3, 10.6.2.1: RESIZE (A8, FIVE + 3) has 8 elements
-- and the target u4 has 4, an error when the assignment executes; the
-- size comes from a signal, so it is known only then (F-K-V179). The
-- check names the assignment (F-K-V178). Vivado xsim 2025.2.1 (xelab
-- --rangecheck) reports the mismatch at run time.
library ieee;
use ieee.std_logic_1164.all;
use ieee.numeric_std.all;

entity m45_run_check_numeric_dynamic_size is
end entity;

architecture a of m45_run_check_numeric_dynamic_size is
  signal five : integer := 0;
begin
  five <= 5 after 1 ns;
  p : process
    variable a8 : unsigned(7 downto 0) := x"A5";
    variable u4 : unsigned(3 downto 0);
  begin
    wait for 2 ns;
    u4 := resize(a8, five + 3);
    report "PASS";
    wait;
  end process;
end architecture a;

-- ==== m45_run_check_slice_length ====
-- IEEE 1076-2008 10.6.2.1: the slice q.all(1 to 3) has 3 elements and the
-- target t has 2, an error when the assignment executes. F-K-V174: one
-- FSIM-RUN-CHECK diagnostic (it was a failure FSIM-HDL-REPORT line and a
-- FSIM-RUN-ASSERT-0001 line). The bound comes from a signal, so no tool
-- folds it. Vivado xsim 2025.2.1 (xelab --rangecheck): reaches PASS without a
-- report (with a static bound it reports "expression has 3 elements;
-- expected 2" at elaboration), a deviation from 10.6.2.1 that fsim does
-- not follow.
entity m45_run_check_slice_length is
end entity;
architecture a of m45_run_check_slice_length is
  type sp is access string;
  signal five : integer := 0;
begin
  five <= 5 after 1 ns;
  p : process
    variable q : sp;
    variable t : string(1 to 2);
  begin
    q := new string'("abc");
    wait for 2 ns;
    t := q.all(1 to five - 2);
    report "PASS";
    wait;
  end process;
end architecture;

-- ==== m45_run_check_standard_subtype_conversion_length ====
-- IEEE 1076-2008 9.3.6: a conversion to a constrained subtype of a
-- STD.STANDARD array type checks that each element of the operand has a
-- matching element of the subtype. b4(u) of a 5-element array fails where
-- the conversion is evaluated, in the `return` (F-K-V180). The length comes
-- from a signal, so no tool folds it. Vivado xsim 2025.2.1 (xelab
-- --rangecheck): "Array sizes do not match, left array has 4 elements,
-- right array has 5 elements".
entity m45_run_check_standard_subtype_conversion_length is
end entity;
architecture a of m45_run_check_standard_subtype_conversion_length is
  type bits is array (natural range <>) of bit;
  subtype b4 is bit_vector(1 to 4);
  signal four : integer := 0;
  function f(x : integer) return bit_vector is
    variable u : bits(1 to x + 1) := (others => '1');
  begin
    return b4(u);
  end function;
begin
  four <= 4 after 1 ns;
  p : process
    variable v : bit_vector(1 to 4);
  begin
    wait for 2 ns;
    v := f(four);
    report "PASS";
    wait;
  end process;
end architecture;

-- ==== m45_run_check_string_subtype_conversion_length ====
-- IEEE 1076-2008 9.3.6: a conversion to a constrained array subtype checks
-- "that for each element of the operand there is a matching element of the
-- target subtype". str4(c) of a 5-element array of CHARACTER fails where
-- the conversion is evaluated, in the `return` (F-K-V180). The length comes
-- from a signal, so no tool folds it. Vivado xsim 2025.2.1 (xelab
-- --rangecheck): "Array sizes do not match, left array has 4 elements,
-- right array has 5 elements".
entity m45_run_check_string_subtype_conversion_length is
end entity;
architecture a of m45_run_check_string_subtype_conversion_length is
  type chars is array (positive range <>) of character;
  subtype str4 is string(1 to 4);
  signal four : integer := 0;
  function f(x : integer) return string is
    variable c : chars(1 to x + 1) := (others => 'a');
  begin
    -- The conversion's own check, not the caller's.
    c(1) := 'b';
    return str4(c);
  end function;
begin
  four <= 4 after 1 ns;
  p : process
    variable s : string(1 to 4);
  begin
    wait for 2 ns;
    s := f(four);
    report "PASS";
    wait;
  end process;
end architecture;

-- ==== m45_run_check_value_range ====
-- IEEE 1076-2008 14.7.3, 10.6.2.1: n - 1 = -1 does not belong to NATURAL,
-- an error when the assignment executes. F-K-V174: every VHDL run-time
-- check fails with one FSIM-RUN-CHECK diagnostic at the statement that made
-- the check (it was FSIM-RUN-0001 "SimIR process N, instruction M: ..."
-- with no location). Vivado xsim 2025.2.1 (xelab --rangecheck): "runtime
-- range check value -1 is out of valid range 0 to 2147483647".
entity m45_run_check_value_range is
end entity;
architecture a of m45_run_check_value_range is
begin
  p : process
    variable n : natural := 0;
  begin
    wait for 1 ns;
    n := n - 1;
    report "PASS";
    wait;
  end process;
end architecture;

-- ==== vhdl_access_part_write_index_range_20261126 ====
-- IEEE 1076-2008 8.4, 10.6.2.1: an index of an element written through an
-- access value must belong to the index range of the designated object.
-- Vivado xsim 2025.2.1 stops with an out-of-bound index error.
entity vhdl_access_part_write_index_range_20261126 is
end entity;

architecture sim of vhdl_access_part_write_index_range_20261126 is
    type a4 is array (0 to 3) of integer;
    type pa4 is access a4;
begin
    process
        variable p : pa4 := new a4'(1, 2, 3, 4);
        variable j : integer := 0;
    begin
        wait for 1 ns;
        for k in 1 to 4 loop
            j := j + 1;
        end loop;
        p(j) := 7;
        report "an out-of-range element was written" severity failure;
        wait;
    end process;
end architecture;

-- ==== vhdl_access_part_write_slice_range_20261126 ====
-- IEEE 1076-2008 8.5, 10.6.2.1: the bounds of a slice written through an
-- access value must belong to the index range of the designated object.
-- Vivado xsim 2025.2.1 stops with an out-of-bound slice error.
entity vhdl_access_part_write_slice_range_20261126 is
end entity;

architecture sim of vhdl_access_part_write_slice_range_20261126 is
    type a4 is array (0 to 3) of integer;
    type pa4 is access a4;
begin
    process
        variable p : pa4 := new a4'(1, 2, 3, 4);
        variable j : integer := 0;
    begin
        wait for 1 ns;
        for k in 1 to 3 loop
            j := j + 1;
        end loop;
        p(j to j + 1) := (7, 8);
        report "an out-of-range slice was written" severity failure;
        wait;
    end process;
end architecture;
