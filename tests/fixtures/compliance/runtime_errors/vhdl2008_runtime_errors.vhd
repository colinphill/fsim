-- fsim-expect-run: top=be_r5_vhdl_long_slice_inout_actual_executed std=2008
-- fsim-expect-text: VHDL index lies outside the index range of its prefix
-- fsim-expect-run: top=be_r5_vhdl_null_element_dynamic_slice_executed std=2008
-- fsim-expect-text: VHDL index is outside the index range of its prefix
-- fsim-expect-run: top=be_r5_vhdl_null_element_index_executed std=2008
-- fsim-expect-text: does not match its target's length
-- fsim-expect-run: top=be_r5_vhdl_null_element_index_inout_actual_executed std=2008
-- fsim-expect-text: VHDL index lies outside the index range of its prefix
-- fsim-expect-run: top=be_r5_vhdl_out_slice_actual_out_of_range_executed std=2008
-- fsim-expect-text: is outside the index range 7 downto 0
-- fsim-expect-run: top=be_vhdl_allocator_index_subtype std=2008
-- fsim-expect-text: outside its index subtype
-- fsim-expect-run: top=bf_function_end_without_return std=2008
-- fsim-expect-text: fatal[FSIM-RUN-CHECK]: VHDL function 'bad' completed without executing a return statement
-- fsim-expect-run: top=bf_vhdl_alias_chain_slice_direction std=2008
-- fsim-expect-text: VHDL slice direction differs from the direction of the index range of its prefix
-- fsim-expect-run: top=bf_vhdl_alias_string_formal_element_mismatch std=2008
-- fsim-expect-text: does not have a matching element for each element
-- fsim-expect-run: top=bf_vhdl_array_aggregate_character_check std=2008
-- fsim-expect-text: VHDL value outside of the
-- fsim-expect-run: top=bf_vhdl_array_conversion_element_check std=2008
-- fsim-expect-text: VHDL value outside of the INTEGER subtype range 0 to 2 (value 3)
-- fsim-expect-run: top=bf_vhdl_array_element_real_check std=2008
-- fsim-expect-text: VHDL value outside of the REAL subtype range
-- fsim-expect-run: top=bf_vhdl_array_element_subtype_check std=2008
-- fsim-expect-text: VHDL value outside of the INTEGER subtype range 0 to 2 (value 3)
-- fsim-expect-run: top=bf_vhdl_bit_element_index_check_position std=2008
-- fsim-expect-text: vhdl2008_runtime_errors.vhd:437:7: fatal[FSIM-RUN-CHECK]: VHDL
-- fsim-expect-run: top=bf_vhdl_boolean_variable_subtype_check std=2008
-- fsim-expect-text: fatal[FSIM-RUN-CHECK]: VHDL value outside of the
-- fsim-expect-run: top=bf_vhdl_called_index_range std=2008
-- fsim-expect-text: VHDL array index range is outside its index subtype
-- fsim-expect-run: top=bf_vhdl_called_real_bound std=2008
-- fsim-expect-text: range
-- fsim-expect-run: top=bf_vhdl_case_selector_length std=2008
-- fsim-expect-text: the case expression does not have the length 2 of its choices
-- fsim-expect-run: top=bf_vhdl_case_vector_length std=2008
-- fsim-expect-text: the case expression does not have the length 2 of its choices
-- fsim-expect-run: top=bf_vhdl_character_variable_subtype_check std=2008
-- fsim-expect-text: fatal[FSIM-RUN-CHECK]: VHDL value outside of the
-- SPDX-License-Identifier: Apache-2.0
-- Topic file: 20 run-time error designs, each run as its own case (run_runtime_error.cmake).

-- ==== be_r5_vhdl_long_slice_inout_actual_executed ====
-- IEEE 1076-2008 8.5, 9.3.4: the call evaluates its inout actual, a slice of
-- static length 8 of a one-element prefix: a run-time error. nvc 1.23.1 fails
-- the call at run time ("index 7 outside of INTEGER range 0 downto 0");
-- Vivado xsim 2025.2.1 reports it at elaboration (VRFC 10-975), before the
-- statement runs (gate BE R5).
library ieee;
use ieee.std_logic_1164.all;
entity be_r5_vhdl_long_slice_inout_actual_executed is
  generic (W : integer := 1);
end entity;
architecture a of be_r5_vhdl_long_slice_inout_actual_executed is
  type mem_t is array (3 downto 0) of std_logic_vector(W - 1 downto 0);
  procedure wr(constant di : in std_logic_vector; variable mem_proc : inout std_logic_vector) is
    alias mem_proc_tmp : std_logic_vector(mem_proc'length - 1 downto 0) is mem_proc;
  begin
    mem_proc_tmp(0) := di(di'low);
  end procedure;
begin
  process
    variable mem : mem_t := (others => (others => '0'));
    variable p : integer := 2;
    variable k : integer := 0;
    variable a_width : integer := 0;
  begin
    if a_width >= W then
      wr("1", mem(p));
    else
      wr("11111111", mem(p)((k * 8) + 7 downto (k * 8)));
    end if;
    assert mem(2) = "1" report "FAIL" severity failure;
    report "PASS";
    wait;
  end process;
end architecture;

-- ==== be_r5_vhdl_null_element_dynamic_slice_executed ====
-- IEEE 1076-2008 8.5: a slice that is not null of an element that is a null
-- array (bounds 3 downto 0 of std_logic_vector(-1 downto 0)) is an error when
-- it is evaluated. nvc 1.23.1: "index 3 outside of INTEGER range -1 downto 0";
-- Vivado xsim 2025.2.1: "Index 3 out of bound -1 downto 0" (gate BE R5).
library ieee;
use ieee.std_logic_1164.all;
entity be_r5_vhdl_null_element_dynamic_slice_executed is
  generic (W : integer := 0);
end entity;
architecture a of be_r5_vhdl_null_element_dynamic_slice_executed is
  type par_t is array (3 downto 0) of std_logic_vector(W - 1 downto 0);
  procedure rd(variable d : inout std_logic_vector(7 downto 0);
               constant memp : in par_t; constant sel : in integer) is
    variable i, k : integer;
  begin
    i := 2; k := 0;
    case sel is
      when 4 => d(3 downto 0) := memp(i)((k * 4) + 3 downto k * 4);
      when others => d(1) := '1';
    end case;
  end procedure;
begin
  process
    variable d : std_logic_vector(7 downto 0) := (others => '0');
    variable m : par_t;
  begin
    rd(d, m, 4);
    assert d(1) = '1' report "FAIL" severity failure;
    report "PASS";
    wait;
  end process;
end architecture;

-- ==== be_r5_vhdl_null_element_index_executed ====
-- IEEE 1076-2008 8.4, 10.6.2.1: an element of an array of null arrays has no
-- elements; assigning it to a one-element target fails when the assignment
-- executes. nvc 1.23.1: "value length 0 does not match target length 1" at
-- run time (with a locally static element range nvc reports it at analysis);
-- Vivado xsim 2025.2.1 accepts it (xsim deviation, gate BE R5).
library ieee;
use ieee.std_logic_1164.all;
entity be_r5_vhdl_null_element_index_executed is
  generic (W : integer := 0);
end entity;
architecture a of be_r5_vhdl_null_element_index_executed is
  type par_t is array (3 downto 0) of std_logic_vector(W - 1 downto 0);
  procedure rd(variable d : inout std_logic_vector(7 downto 0);
               constant memp : in par_t; constant sel : in integer) is
    variable i : integer;
  begin
    case sel is
      when 8 => i := 2;
                d(0 downto 0) := memp(i);
      when others => d(1) := '1';
    end case;
  end procedure;
begin
  process
    variable d : std_logic_vector(7 downto 0) := (others => '0');
    variable m : par_t;
  begin
    rd(d, m, 8);
    report "after";
    wait;
  end process;
end architecture;

-- ==== be_r5_vhdl_null_element_index_inout_actual_executed ====
-- IEEE 1076-2008 8.4, 5.3.2.2: the call evaluates its inout actual
-- `memp(i)(0)`, an index of a null array: a run-time error. nvc 1.23.1:
-- "index 0 outside of NATURAL range -1 downto 0" (gate BE R5).
library ieee;
use ieee.std_logic_1164.all;
entity be_r5_vhdl_null_element_index_inout_actual_executed is
  generic (W : integer := 0);
end entity;
architecture a of be_r5_vhdl_null_element_index_inout_actual_executed is
  type par_t is array (3 downto 0) of std_logic_vector(W - 1 downto 0);
  procedure wr(constant dip : in std_logic; variable memp_proc : inout std_logic) is
  begin
    memp_proc := dip;
  end procedure;
begin
  process
    variable memp : par_t;
    variable i : integer := 2;
    variable sel : integer := 1;
    variable d : std_logic := '0';
  begin
    case sel is
      when 1 => wr('1', memp(i)(0));
      when others => d := '1';
    end case;
    assert d = '1' report "FAIL" severity failure;
    report "PASS";
    wait;
  end process;
end architecture;

-- ==== be_r5_vhdl_out_slice_actual_out_of_range_executed ====
-- IEEE 1076-2008 8.5, 4.2.2.3: a slice actual of an OUT variable formal whose
-- bounds are known only at run time (`x(k downto k - 1)`, k = 9) is not read
-- by the call, yet its range must belong to the prefix's index range: the
-- call fails at run time and writes nothing (an out-of-range bit is not
-- silently dropped on the copy back). nvc 1.23.1: "index 9 outside of
-- INTEGER range 7 downto 0" at run time; Vivado xsim 2025.2.1 reports it at
-- elaboration (VRFC 10-975), before the statement runs. In range, both write
-- the slice (gate BE R5).
entity be_r5_vhdl_out_slice_actual_out_of_range_executed is
end entity;
architecture a of be_r5_vhdl_out_slice_actual_out_of_range_executed is
  procedure p (variable o : out bit_vector) is
  begin
    for i in o'range loop
      o(i) := '1';
    end loop;
  end procedure;
begin
  process
    variable x : bit_vector(7 downto 0) := (others => '0');
    variable k : integer := 7;
  begin
    p(x(k downto k - 1));
    assert x = "11000000" report "FAIL in range" severity failure;
    k := 9;
    p(x(k downto k - 1));
    report "FAIL out of range slice written";
    wait;
  end process;
end architecture;

-- ==== be_vhdl_allocator_index_subtype ====
-- An allocator's index constraint shall be compatible with the index subtype
-- of the designated array type (IEEE 1076-2008 5.3.2.2, 9.3.7): -2 is not a
-- NATURAL, BIT_VECTOR's index subtype (16.3). Checked when the allocator is
-- evaluated, in the process.
entity be_vhdl_allocator_index_subtype is
end entity;
architecture a of be_vhdl_allocator_index_subtype is
begin
  process
    type bp is access bit_vector;
    variable q : bp;
  begin
    q := new bit_vector(-2 to 0);
    report "allocated " & integer'image(q'length);
    wait;
  end process;
end architecture;

-- ==== bf_function_end_without_return ====
-- IEEE 1076-2008 10.13: "It is an error if execution of a function completes
-- by any means other than the execution of a return statement." bad(2)
-- reaches the end of its body after bad(3) returned (F-BF-25). nvc 1.23.1:
-- "function BAD did not return a value"; Vivado xsim 2025.2.1: "Function
-- bad ended without a return value".
package bf_function_end_without_return_p is
  function bad(a : integer) return integer;
end package;

package body bf_function_end_without_return_p is
  function bad(a : integer) return integer is
  begin
    if a > 2 then
      return a;
    end if;
  end function;
end package body;

use work.bf_function_end_without_return_p.all;

entity bf_function_end_without_return is
end entity;

architecture test of bf_function_end_without_return is
begin
  process
  begin
    report "first " & integer'image(bad(3));
    report "second " & integer'image(bad(2));
    report "after";
    wait;
  end process;
end architecture;

-- ==== bf_vhdl_alias_chain_slice_direction ====
-- A slice has the direction of its prefix, also where the prefix is an alias of an alias whose
-- first subtype changes the direction (IEEE 1076-2008 8.5, 6.6.2).
entity bf_vhdl_alias_chain_slice_direction is
end entity;

architecture test of bf_vhdl_alias_chain_slice_direction is
  subtype ascending_index is integer range 0 to 7;
  signal descending : bit_vector(7 downto 0) := "10110001";
  alias ascending : bit_vector(ascending_index) is descending;
  alias again is ascending;
begin
  process
  begin
    report to_string(again(4 downto 2));
    wait;
  end process;
end architecture;

-- ==== bf_vhdl_alias_string_formal_element_mismatch ====
-- IEEE 1076-2008 6.6.2 c) 2), 14.4.2.6: the elaboration of an object alias
-- whose subtype indication is a constrained array subtype checks that it has
-- a matching element for each element of the object; it is an error if it
-- does not. A STRING formal of a subprogram whose one body serves all its
-- calls is checked at each call by its actual's length: f(s, 2) aliases a
-- 3-character actual as string(1 to 2). A view of the formal's own length
-- (`string(1 to v'length)`) always matches. (Audit r43 P2: no check, READ b.)
-- nvc 1.16: "value length 3 does not match alias A length 2"; Vivado xsim
-- 2025.2.1 VRFC 10-8738 at elaboration.
entity bf_vhdl_alias_string_formal_element_mismatch is
end entity;

architecture test of bf_vhdl_alias_string_formal_element_mismatch is
  function whole(v : string; i : integer) return character is
    alias a : string(1 to v'length) is v;
    alias d : string(v'length - 1 downto 0) is v;
  begin
    return a(i);
  end function;

  function len(v : string) return integer is
    alias a : string(1 to v'length) is v;
    alias d : string(v'length - 1 downto 0) is v;
  begin
    return a'length + d'length;
  end function;

  function f(v : string; i : integer) return character is
    alias a : string(1 to 2) is v;
  begin
    return a(i);
  end function;
begin
  process
    variable s : string(1 to 3) := "abc";
    variable two : string(1 to 2) := "xy";
    variable n : integer := 2;
  begin
    assert whole(s, n) = 'b' and len("") = 0 and len(s) = 6 severity failure;
    assert f(two, n) = 'y' severity failure;
    report "READ " & f(s, n);
    wait;
  end process;
end architecture;

-- ==== bf_vhdl_array_aggregate_character_check ====
-- IEEE 1076-2008 10.5.2.1, 10.6.2.1, 9.3.3: an aggregate's element of a
-- CHARACTER subtype
-- belongs to the element's subtype.
entity bf_vhdl_array_aggregate_character_check is
end entity;

architecture sim of bf_vhdl_array_aggregate_character_check is
  type elements is array (0 to 3) of character range 'a' to 'c';
  signal clock : bit := '0';
begin
  process
    variable k : integer := 2;
    variable a : elements;
  begin
    wait for 1 ns;
    k := k + 1;
    a := (1 => character'val(97 + k), others => 'a');
    report "a value outside of the element's subtype was accepted";
    wait;
  end process;
end architecture;

-- ==== bf_vhdl_array_conversion_element_check ====
-- IEEE 1076-2008 9.3.6: an element of an array conversion's result, here of 4 elements, belongs to the target's
-- element subtype.
entity bf_vhdl_array_conversion_element_check is
end entity;

architecture sim of bf_vhdl_array_conversion_element_check is
  type plain is array (0 to 3) of integer;
  type limited is array (0 to 3) of integer range 0 to 2;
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

-- ==== bf_vhdl_array_element_real_check ====
-- IEEE 1076-2008 10.5.2.1, 10.6.2.1, 9.3.3: an element of a REAL subtype
-- belongs to the element's subtype.
entity bf_vhdl_array_element_real_check is
end entity;

architecture sim of bf_vhdl_array_element_real_check is
  type elements is array (0 to 3) of real range 0.0 to 2.0;
  signal clock : bit := '0';
begin
  process
    variable k : integer := 2;
    variable a : elements;
  begin
    wait for 1 ns;
    k := k + 1;
    a(1) := real(k);
    report "a value outside of the element's subtype was accepted";
    wait;
  end process;
end architecture;

-- ==== bf_vhdl_array_element_subtype_check ====
-- IEEE 1076-2008 10.5.2.1, 10.6.2.1, 9.3.3: a variable array element at an index
-- only run time gives
-- belongs to the element's subtype.
entity bf_vhdl_array_element_subtype_check is
end entity;

architecture sim of bf_vhdl_array_element_subtype_check is
  type elements is array (0 to 3) of integer range 0 to 2;
  signal clock : bit := '0';
begin
  process
    variable k : integer := 2;
    variable a : elements;
  begin
    wait for 1 ns;
    k := k + 1;
    a(k - 2) := k;
    report "a value outside of the element's subtype was accepted";
    wait;
  end process;
end architecture;

-- ==== bf_vhdl_bit_element_index_check_position ====
-- IEEE 1076-2008 8.4: v(n) with n = 200 outside the actual's index range
-- 199 downto 5 is an error, reported as a VHDL index check at the
-- statement that reads it: a function whose unconstrained std_logic_vector
-- formal a program copy holds as a packed register (audit r25 F4: an
-- internal error with no position).
library ieee; use ieee.std_logic_1164.all;
entity bf_vhdl_bit_element_index_check_position is end;
architecture sim of bf_vhdl_bit_element_index_check_position is
  function nth(v : std_logic_vector; n : integer) return std_logic is
    variable r : std_logic := '0';
  begin
    for k in 1 to 2 loop
      r := v(n); -- the read
    end loop;
    return r;
  end;
begin
  process
    variable w : std_logic_vector(199 downto 5);
    variable s : std_logic;
  begin
    for i in w'range loop w(i) := std_logic'val(i mod 9); end loop;
    s := nth(w, 10); report "ok " & std_logic'image(s);
    s := nth(w, 200);
    report "unreachable " & std_logic'image(s);
    wait;
  end process;
end;

-- ==== bf_vhdl_boolean_variable_subtype_check ====
-- A BOOLEAN subtype's range holds for an assignment (IEEE 1076-2008
-- 10.6.2.1): TRUE is outside `boolean range false to false`.
entity bf_vhdl_boolean_variable_subtype_check is
end entity;

architecture sim of bf_vhdl_boolean_variable_subtype_check is
begin
  process
    variable x : boolean range false to false;
    variable w : boolean := false;
  begin
    x := w;
    w := true;
    x := w;
    report "stored " & boolean'image(x);
    report "PASS";
    wait;
  end process;
end architecture;

-- ==== bf_vhdl_called_index_range ====
-- The index range of a variable a call elaborates is compatible with the index subtype of its type
-- (IEEE 1076-2008 5.3.2.2, 14.4.2).
entity bf_vhdl_called_index_range is
end entity;

architecture test of bf_vhdl_called_index_range is
  type bits is array (natural range <>) of bit;
  function elements(first : integer) return integer is
    variable part : bits(first to 2);
  begin
    return part'length;
  end function;
begin
  process
  begin
    report integer'image(elements(0));
    report integer'image(elements(-1));
    wait;
  end process;
end architecture;

-- ==== bf_vhdl_called_real_bound ====
-- A value assigned to a variable lies in the range of its subtype, also where a function call gives
-- a REAL bound (IEEE 1076-2008 10.6.2.1, 5.2.5.1).
entity bf_vhdl_called_real_bound is
end entity;

architecture test of bf_vhdl_called_real_bound is
  function above(x : real) return real is
  begin
    return x + 1.0;
  end function;
  subtype level is real range above(2.0) to 90.0;
begin
  process
    variable held : level := 4.0;
  begin
    held := 2.5;
    report "the value was accepted";
    wait;
  end process;
end architecture;

-- ==== bf_vhdl_case_selector_length ====
-- It is an error when the value of a case expression whose subtype is not
-- locally static has another length than the choices (IEEE 1076-2008 10.9).
entity bf_vhdl_case_selector_length is end entity;

architecture test of bf_vhdl_case_selector_length is
  function of_text(v : string) return natural is
  begin
    case v is
      when "ab" => return 1;
      when others => return 3;
    end case;
  end function;
begin
  process
    variable text : string(1 to 3) := "abc";
  begin
    wait for 1 ns;
    report integer'image(of_text(text(1 to 2)));
    report integer'image(of_text(text));
    wait;
  end process;
end architecture;

-- ==== bf_vhdl_case_vector_length ====
-- It is an error when the value of a case expression whose subtype is not
-- locally static has another length than the choices (IEEE 1076-2008 10.9).
entity bf_vhdl_case_vector_length is end entity;

architecture test of bf_vhdl_case_vector_length is
  function of_text(v : bit_vector) return natural is
  begin
    case v is
      when "01" => return 1;
      when others => return 3;
    end case;
  end function;
begin
  process
    variable text : bit_vector(1 to 3) := "010";
  begin
    wait for 1 ns;
    report integer'image(of_text(text(1 to 2)));
    report integer'image(of_text(text));
    wait;
  end process;
end architecture;

-- ==== bf_vhdl_character_variable_subtype_check ====
-- A CHARACTER subtype's range holds for a subprogram's variable too (IEEE
-- 1076-2008 10.6.2.1): 'x' is outside 'a' to 'f'.
entity bf_vhdl_character_variable_subtype_check is
end entity;

architecture sim of bf_vhdl_character_variable_subtype_check is
  function keep(w : character) return character is
    variable x : character range 'a' to 'f';
  begin
    x := w;
    return x;
  end function;
begin
  process
  begin
    report "kept " & keep('b');
    report "kept " & keep('x');
    report "PASS";
    wait;
  end process;
end architecture;
