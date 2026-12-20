-- fsim: top=vhdl_issue57_formal_dependent_bounds_batch58(sim) top=vhdl_lexical_replacement_characters(sim) top=vhdl_mode_in_variable_defaults_batch58(sim) top=names_and_orderings(sim) top=vhdl_nested_unconstrained_actual_batch57(sim) top=d8_operator_call_length(test) top=be_r5_vhdl_others_aggregate_large_fill(a) top=physical_unit_range(a) top=vhdl_procedure_in_slice_copyin_batch58(sim) top=vhdl_procedure_local_file_lifetime_batch56(sim) top=qualified_aggregates_and_imports(sim) top=range_constraints(sim) top=vhdl_rank2_constant_shape_batch58(test) top=vhdl_rank2_integer_constant_order_batch58(test) top=vhdl_record_member_preservation_file_roundtrip(sim) top=vhdl_record_scalar_defaults_batch57(sim) top=resolution_functions(sim) top=vhdl_scalar_logic_chain_batch58(test) top=k4_standard_mark_before_use(a) top=vhdl_string_aggregate_constant_assignment_batch58(sim) std=1993
-- SPDX-License-Identifier: Apache-2.0
-- Topic file: 20 self-checking designs, each run as its own top (run_compliance.cmake).

-- ==== vhdl_issue57_formal_dependent_bounds_batch58 ====
-- A pure BIT_VECTOR function derives a local range from its unconstrained
-- formal and reports the resulting cardinality. A separate wide-element
-- array ensures array length counts elements, not their payload bits.
entity vhdl_issue57_formal_dependent_bounds_batch58 is
end entity;

architecture sim of vhdl_issue57_formal_dependent_bounds_batch58 is
    function copied_length(value : bit_vector) return natural is
        variable copy_value : bit_vector(value'length - 1 downto 0);
    begin
        copy_value := value;
        return copy_value'length;
    end function;

    type wide_element_array_batch58 is array (natural range <>) of integer;
    signal wide_values : wide_element_array_batch58(4 to 5);

    constant short_length : natural := copied_length("101");
    constant byte_length : natural := copied_length(X"1F");
begin
    check : process
    begin
        assert short_length = 3
            report "FAIL dependent BIT_VECTOR range lost actual length 3"
            severity failure;
        assert byte_length = 8
            report "FAIL dependent BIT_VECTOR range lost actual length 8"
            severity failure;
        assert wide_values'length = 2
            report "FAIL wide-element array length counted payload bits"
            severity failure;
        report "PASS" severity note;
        wait;
    end process;
end architecture;


-- ==== vhdl_lexical_replacement_characters ====
entity vhdl_lexical_replacement_characters is
end entity;

architecture sim of vhdl_lexical_replacement_characters is
  subtype byte is bit_vector(0 to 7);

  constant ordinary_string : string :=
      "double ""quote""; percent %; pipe |; bang !";
  constant ordinary_percent_pair : string := "%%";
  constant empty_replacement_string : string := %%;
  constant one_percent : string := %%%%;
  constant replacement_string : string := %outer %% percent; pipe |; bang !%;

  constant ordinary_hex_bits : bit_vector := X"FF";
  constant replacement_hex_bits : bit_vector := X%FF%;
  constant ordinary_octal_bits : bit_vector := o"17";
  constant replacement_octal_bits : bit_vector := o%17%;
  constant ordinary_binary_bits : bit_vector := b"10_01";
  constant replacement_binary_bits : bit_vector := b%10_01%;

  constant pipe_choices : byte := byte'(0 | 1 | 2 | 3 | 4 | 5 | 6 | 7 => '1');
  constant exclamation_choices : byte := byte'(0 ! 1 ! 2 ! 3 ! 4 ! 5 ! 6 ! 7 => '1');
begin
  test : process
  begin
    assert ordinary_string = "double ""quote""; percent %; pipe |; bang !"
      report "ordinary quote strings retain doubled quotes and their contents"
      severity failure;
    assert ordinary_percent_pair = "%%"
      report "percent signs inside ordinary quote strings are unchanged"
      severity failure;
    assert empty_replacement_string = ""
      report "replacement delimiters form an empty string"
      severity failure;
    assert one_percent = "%"
      report "a doubled replacement delimiter encodes one percent sign"
      severity failure;
    assert replacement_string = "outer % percent; pipe |; bang !"
      report "replacement strings decode only doubled percent signs"
      severity failure;

    assert ordinary_hex_bits = replacement_hex_bits
      report "percent delimiters preserve hexadecimal bit-string values"
      severity failure;
    assert ordinary_octal_bits = replacement_octal_bits
      report "percent delimiters preserve octal bit-string values"
      severity failure;
    assert ordinary_binary_bits = replacement_binary_bits
      report "percent delimiters preserve binary bit-string values"
      severity failure;
    assert pipe_choices = exclamation_choices
      report "exclamation marks replace vertical-bar aggregate delimiters"
      severity failure;
    report "PASS";
    wait;
  end process;
end architecture;


-- ==== vhdl_mode_in_variable_defaults_batch58 ====
-- Omitted and OPEN variable-class IN actuals use defaults; explicit variables remain actuals.
entity vhdl_mode_in_variable_defaults_batch58 is
end entity;

architecture sim of vhdl_mode_in_variable_defaults_batch58 is
begin
  process
    variable observed_left : integer := -1;
    variable observed_right : integer := -1;
    variable supplied : integer := 13;

    procedure capture(
      variable left_value : in integer := 7;
      variable right_value : in integer := 9) is
    begin
      observed_left := left_value;
      observed_right := right_value;
    end procedure;
  begin
    capture;
    assert observed_left = 7 and observed_right = 9
      report "omitted variable IN defaults were not used" severity error;

    capture(left_value => open);
    assert observed_left = 7 and observed_right = 9
      report "OPEN variable IN default was not used" severity error;

    capture(left_value => supplied);
    assert observed_left = 13 and observed_right = 9
      report "explicit variable actual or remaining default was lost" severity error;

    capture(right_value => supplied, left_value => open);
    assert observed_left = 7 and observed_right = 13
      report "named OPEN/default association was not preserved" severity error;

    report "PASS";
    wait;
  end process;
end architecture;


-- ==== vhdl_names_and_orderings ====
-- IEEE 1076-1993 1.1.2: constants in an entity declarative part; 2.1.1.2:
-- signal parameters of functions; 7.2.2: ordering of discrete arrays,
-- lexicographic from the left element; 3.2.1: index ranges and integer
-- type ranges given by range attributes; 6.4: indexed names of selected
-- record elements; 6.5: slices of slices; 14.1: 'ACTIVE of a signal
-- element.
entity names_and_orderings is
  constant base : integer := 10;
end entity;

architecture sim of names_and_orderings is
  type int_arr is array (1 to 3) of integer;
  type flags is array (1 to 3) of boolean;
  type rec is record
    re1 : flags;
    n : integer;
  end record;
  subtype word is bit_vector(0 to 7);
  type by_word is array (integer range word'range) of bit;
  type small is range word'range;
  signal s : bit_vector(0 to 3) := "0000";

  function doubled(signal v : bit_vector) return natural is
    variable count : natural := 0;
  begin
    for i in v'range loop
      if v(i) = '1' then
        count := count + 2;
      end if;
    end loop;
    return count;
  end function;
begin
  process
    variable a : int_arr := (1, -2, 3);
    variable b : int_arr := (1, 2, 0);
    variable r : rec := ((true, false, true), 5);
    variable bits : bit_vector(1 to 10) := "0011001100";
    variable w : by_word;
    variable k : small := 3;
    variable failures : natural := 0;
  begin
    if base /= 10 or not (a < b) or a >= b or not (a <= a) then
      failures := failures + 1;
    end if;
    if w'left /= 0 or w'right /= 7 or k /= 3 then
      failures := failures + 1;
    end if;
    if not r.re1(1) or r.re1(2) or bits(1 to 8)(3 to 6)(4 to 5) /= "10" then
      failures := failures + 1;
    end if;
    s <= "0110";
    wait for 0 ns;
    if not s(0)'active or doubled(s) /= 4 then
      failures := failures + 1;
    end if;
    if failures = 0 then
      report "PASS";
    else
      report "FAIL count " & integer'image(failures) severity error;
    end if;
    wait;
  end process;
end architecture;


-- ==== vhdl_nested_unconstrained_actual_batch57 ====
-- An unconstrained BIT_VECTOR formal keeps its actual bounds through a nested
-- function call used by a second unconstrained formal.
package vhdl_nested_unconstrained_actual_batch57_pkg is
    procedure wait_until(signal sig : in bit_vector; val : bit_vector);
end package;

package body vhdl_nested_unconstrained_actual_batch57_pkg is
    function identity(x : bit_vector) return bit_vector is
    begin
        return x;
    end function;

    procedure wait_until(signal sig : in bit_vector; val : bit_vector) is
    begin
        wait until sig = identity(val);
    end procedure;
end package body;

entity vhdl_nested_unconstrained_actual_batch57 is
end entity;

use work.vhdl_nested_unconstrained_actual_batch57_pkg.all;

architecture sim of vhdl_nested_unconstrained_actual_batch57 is
    signal value : bit_vector(7 downto 0);
begin
    value <= X"10" after 1 ns, X"BC" after 2 ns;

    check : process is
    begin
        wait_until(value, X"10");
        assert now = 1 ns severity failure;
        wait_until(value, X"BC");
        assert now = 2 ns severity failure;
        assert false report "PASS" severity note;
        wait;
    end process;
end architecture;


-- ==== d8_operator_call_length ====
-- IEEE 1076-1993 6.1, 14.1: the prefix of 'LENGTH may be a function call,
-- including the call of an operator of a package written in functional
-- notation; the length of a null-array result is 0 (NUMERIC_STD "+").
library ieee;
use ieee.numeric_std.all;

entity d8_operator_call_length is
end entity;

architecture test of d8_operator_call_length is
begin
  process
    procedure check (left, right : in unsigned) is
    begin
      assert "+"(left, right)'length = 0 severity failure;
    end procedure;
    variable x : unsigned(1 to 0);
  begin
    check(x, x);
    report "PASS";
    wait;
  end process;
end architecture;


-- ==== be_r5_vhdl_others_aggregate_large_fill ====
-- IEEE 1076-1993 7.3.2.2, 8.5 (VHDL-93: a shared variable of any type):
-- `(others => v)` assigned to large arrays sets every element, with a
-- dynamic element value, a negative one, and
-- std_logic_vector elements of 7, 100 and 192 bits whose bits straddle
-- 64-bit words (including the weak 'W', 'L', 'H'); FMF s27kl0641 `Mem := (OTHERS =>
-- MaxData)` on 8M elements (gate BE R5). nvc 1.23.1 and Vivado xsim
-- 2025.2.1 print PASS.
library ieee;
use ieee.std_logic_1164.all;
entity be_r5_vhdl_others_aggregate_large_fill is
end entity;
architecture a of be_r5_vhdl_others_aggregate_large_fill is
  type int_arr is array (0 to 4095) of integer range -1 to 300;
  type slv7_arr is array (0 to 999) of std_logic_vector(6 downto 0);
  type slv100_arr is array (0 to 299) of std_logic_vector(99 downto 0);
  type slv192_arr is array (0 to 99) of std_logic_vector(191 downto 0);
  shared variable mem : int_arr := (others => 255);
begin
  process
    variable s : slv7_arr := (others => "10Z0XLH");
    variable v : integer := 17;
    variable w100 : slv100_arr := (others => (others => 'H'));
    variable w192 : slv192_arr := (others => (others => '0'));
    variable e100 : std_logic_vector(99 downto 0);
    variable e192 : std_logic_vector(191 downto 0);
    variable bad : natural := 0;
  begin
    for i in mem'range loop
      if mem(i) /= 255 then bad := bad + 1; end if;
    end loop;
    for i in s'range loop
      if s(i) /= "10Z0XLH" then bad := bad + 1; end if;
    end loop;
    assert bad = 0 report "FAIL initial " & integer'image(bad) severity failure;
    mem(3) := 7; mem(4095) := 0; s(5) := "0000000"; s(999) := "1111111";
    wait for 1 ns;
    v := v + 283;
    mem := (others => v);
    s := (others => "1H0LZXW");
    for i in mem'range loop
      if mem(i) /= 300 then bad := bad + 1; end if;
    end loop;
    for i in s'range loop
      if s(i) /= "1H0LZXW" then bad := bad + 1; end if;
    end loop;
    assert bad = 0 report "FAIL dynamic " & integer'image(bad) severity failure;
    e100 := (99 => 'W', 50 => 'X', 0 => '1', others => 'L');
    e192 := (191 => '1', 128 => 'Z', 64 => '1', 63 => 'U', others => '0');
    w100(7) := (others => '1');
    w100 := (others => e100);
    w192 := (others => e192);
    for i in w100'range loop
      if w100(i) /= e100 then bad := bad + 1; end if;
    end loop;
    for i in w192'range loop
      if w192(i) /= e192 then bad := bad + 1; end if;
    end loop;
    assert bad = 0 report "FAIL wide " & integer'image(bad) severity failure;
    mem := (others => -1);
    for i in mem'range loop
      if mem(i) /= -1 then bad := bad + 1; end if;
    end loop;
    assert bad = 0 report "FAIL negative " & integer'image(bad) severity failure;
    report "PASS";
    wait;
  end process;
end architecture;


-- ==== physical_unit_range ====
-- IEEE 1076-1993 3.1.3: the position numbers of unit names need not lie
-- within the range constraint of the physical type.
entity physical_unit_range is
end entity;

architecture a of physical_unit_range is
  type span is range 1 to 6
    units
      prim;
      sec1 = 6 prim;
      sec2 = 36 sec1;
    end units;
begin
  process
  begin
    assert span'pos(1 sec1) = 6 report "unit position" severity failure;
    report "PASS";
    wait;
  end process;
end architecture;


-- ==== vhdl_procedure_in_slice_copyin_batch58 ====
-- Constrained IN formals copy in variable and constant array slices.
entity vhdl_procedure_in_slice_copyin_batch58 is
end entity;

architecture sim of vhdl_procedure_in_slice_copyin_batch58 is
  subtype bit_vector_4 is bit_vector(0 to 3);
  subtype bit_vector_4_desc is bit_vector(3 downto 0);
  subtype bit_vector_8 is bit_vector(0 to 7);
  constant constant_source : bit_vector_8 := B"1010_1100";
  signal variable_result : boolean := false;
  signal constant_result : boolean := false;
  signal descending_result : boolean := false;
  signal alias_result : boolean := false;
  signal reversed_result : boolean := false;

  procedure check_variable(
    variable value : in bit_vector_4;
    signal result : out boolean) is
  begin
    result <= value = B"1010";
  end procedure;

  procedure check_constant(
    constant value : in bit_vector_4;
    signal result : out boolean) is
  begin
    result <= value = B"1010";
  end procedure;

  procedure check_descending(
    variable value : in bit_vector_4_desc;
    signal result : out boolean) is
  begin
    result <= value = B"1010";
  end procedure;
begin
  test : process
    variable variable_source : bit_vector_8 := B"1010_1100";
    variable descending_source : bit_vector(7 downto 0)
      := B"1010_1100";
    alias variable_source_alias : bit_vector_8 is variable_source;
  begin
    check_variable(variable_source(0 to 3), variable_result);
    check_constant(constant_source(0 to 3), constant_result);
    check_descending(descending_source(7 downto 4), descending_result);
    check_variable(variable_source_alias(0 to 3), alias_result);
    check_variable(descending_source(7 downto 4), reversed_result);
    wait for 1 ns;
    assert variable_result and constant_result and descending_result
      and alias_result and reversed_result
      report "variable or constant IN slice was not copied in"
      severity failure;
    report "PASS: VHDL variable and constant IN slice copy-in"
      severity note;
    wait;
  end process;
  done : process
  begin
    wait for 1 ns;
    report "PASS" severity note;
    wait;
  end process;
end architecture;


-- ==== vhdl_procedure_local_file_lifetime_batch56 ====
-- IEEE 1076-1993 4.3, 14.3: local file objects open and close per call.
library std;
use std.textio.all;

entity vhdl_procedure_local_file_lifetime_batch56 is
end entity;

architecture sim of vhdl_procedure_local_file_lifetime_batch56 is
  procedure write_record is
    file output_file : text open write_mode is "procedure-local-file.dat";
    variable output_line : line;
  begin
    write(output_line, string'("local"));
    writeline(output_file, output_line);
    return;
    assert false
      report "procedure-local file close epilogue was bypassed"
      severity failure;
  end procedure;

  procedure check_record is
    file input_file : text open read_mode is "procedure-local-file.dat";
    variable input_line : line;
    variable value : string(1 to 5);
    variable good : boolean;
  begin
    readline(input_file, input_line);
    read(input_line, value, good);
    assert good and value = "local"
      report "procedure-local file read returned the wrong value"
      severity failure;
    assert endfile(input_file)
      report "procedure-local file did not reach EOF after one line"
      severity failure;
  end procedure;
begin
  check : process
  begin
    write_record;
    check_record;
    write_record;
    check_record;
    report "PASS";
    wait;
  end process;
end architecture;


-- ==== vhdl_qualified_aggregates_and_imports ====
-- IEEE 1076-1993 10.4: use clauses naming a whole library, a package, and
-- the contents of a package made visible by an earlier use clause; 7.3.2:
-- aggregates of CHARACTER and TIME arrays and qualified aggregates of
-- process-local types; 7.2.2: lexicographic ordering of discrete arrays of
-- different lengths, including aggregate operands; 3.3: a record with an
-- access-typed element.
package qai_pkg is
  constant offset : integer := 7;
  type time_vector is array (natural range <>) of time;
end package;

use work.all;
use qai_pkg.all;

entity qualified_aggregates_and_imports is
end entity;

use work.qai_pkg;

architecture sim of qualified_aggregates_and_imports is
  type chars is array (1 to 3) of character;
  type int_array is array (integer range <>) of integer;
  type int_ptr is access integer;
  type holder is record
    n : natural;
    p : int_ptr;
  end record;
begin
  process
    type nibble is array (3 downto 0) of bit;
    type triple is record
      x : bit;
      y : integer;
      z : boolean;
    end record;
    variable c : chars := ('a', 'b', 'c');
    variable t : time_vector(0 to 3) := (1 ns, 2 ns, 3 ns, 4 ns);
    variable n : nibble;
    variable r : triple;
    variable x : int_array(1 to 3) := (1, 2, 3);
    variable h : holder;
    variable failures : natural := 0;
  begin
    if c(2) /= 'b' or t(3) /= 4 ns or qai_pkg.offset /= offset then
      failures := failures + 1;
    end if;
    n := nibble'('1', '1', '1', '0');
    r := triple'(bit'('0'), 1, true);
    if n(3) /= '1' or n(0) /= '0' or r.y /= 1 or not r.z then
      failures := failures + 1;
    end if;
    if not (x >= (1, 1, 1)) or not (x < (1, 2, 3, 4)) or x < (1, 2)
      or not ((0, 9) < x) then
      failures := failures + 1;
    end if;
    if h.n /= 0 or h.p /= null then
      failures := failures + 1;
    end if;
    h.p := new integer'(5);
    if h.p.all /= 5 then
      failures := failures + 1;
    end if;
    if failures = 0 then
      report "PASS";
    else
      report "FAIL count " & integer'image(failures) severity error;
    end if;
    wait;
  end process;
end architecture;


-- ==== vhdl_range_constraints ====
-- IEEE 1076-1993 3.2.1.1 and 4.2: index constraints given by a range
-- attribute, a discrete subtype name or `T range L to R`; attributes and
-- locals of unconstrained formals inside subprograms; the optional reserved
-- word COMPONENT in a component instantiation (9.6).
entity range_leaf is
  port (d : in bit_vector(0 to 5); q : out natural);
end entity;

architecture rtl of range_leaf is
begin
  process (d)
    variable count : natural;
  begin
    count := 0;
    for i in d'range loop
      if d(i) = '1' then
        count := count + 1;
      end if;
    end loop;
    q <= count + d'length;
  end process;
end architecture;

entity range_constraints is
end entity;

architecture sim of range_constraints is
  function reverse(vec : bit_vector) return bit_vector is
    variable result : bit_vector(vec'range);
  begin
    for i in vec'range loop
      result(i) := vec(vec'left + vec'right - i);
    end loop;
    return result;
  end function;

  function rotate(vec : bit_vector) return bit_vector is
    variable tmp : bit_vector(vec'reverse_range);
    variable result : bit_vector(vec'range);
  begin
    tmp := vec;
    for i in tmp'range loop
      result(i) := tmp(i);
    end loop;
    assert tmp'left = vec'right report "reverse_range left" severity error;
    return result;
  end function;

  function ones(vec : bit_vector) return natural is
    variable n : natural := 0;
  begin
    for i in vec'reverse_range loop
      if vec(i) = '1' then
        n := n + 1;
      end if;
    end loop;
    return n;
  end function;

  subtype nibble_index is integer range 7 downto 4;
  type bit_memory is array (integer range <>) of bit;
  subtype upper_nibble is bit_memory(nibble_index);
  subtype window is bit_memory(integer range 2 to 5);

  component range_leaf is
    port (d : in bit_vector(0 to 5); q : out natural);
  end component;

  signal up   : bit_vector(0 to 3) := "1000";
  signal down : bit_vector(3 downto 0) := "1000";
  signal wide : bit_vector(0 to 5) := "101101";
  signal leaf_q : natural;
begin
  leaf : component range_leaf port map (d => wide, q => leaf_q);

  process
    variable m : upper_nibble;
    variable w : window;
    variable copy : bit_vector(up'range);
    variable failures : natural := 0;
  begin
    if reverse(up) /= "0001" then
      report "FAIL: reverse ascending" severity error;
      failures := failures + 1;
    end if;
    if reverse(down) /= "0001" then
      report "FAIL: reverse descending" severity error;
      failures := failures + 1;
    end if;
    if rotate(down) /= "0001" then
      report "FAIL: reverse_range copy" severity error;
      failures := failures + 1;
    end if;
    if ones(wide) /= 4 then
      report "FAIL: reverse_range loop" severity error;
      failures := failures + 1;
    end if;
    if m'left /= 7 or m'right /= 4 or m'length /= 4 then
      report "FAIL: subtype name constraint" severity error;
      failures := failures + 1;
    end if;
    if w'left /= 2 or w'right /= 5 or not w'ascending then
      report "FAIL: type range constraint" severity error;
      failures := failures + 1;
    end if;
    copy := up;
    if not copy'ascending or copy(0) /= '1' then
      report "FAIL: signal range constraint" severity error;
      failures := failures + 1;
    end if;
    wait for 1 ns;
    if leaf_q /= 10 then
      report "FAIL: component instance" severity error;
      failures := failures + 1;
    end if;
    if failures = 0 then
      report "PASS";
    else
      report "FAIL count " & integer'image(failures) severity error;
    end if;
    wait;
  end process;
end architecture;


-- ==== vhdl_rank2_constant_shape_batch58 ====
entity vhdl_rank2_constant_shape_batch58 is
end entity;

architecture test of vhdl_rank2_constant_shape_batch58 is
    type integer_matrix is array (natural range <>, natural range <>) of integer;
    constant values : integer_matrix := (
        (0, 3, 4, 5),
        (6, 7, 8, 9));
begin
    process is
    begin
        assert values'length(1) = 2;
        assert values'length(2) = 4;
        assert values(0, 0) = 0;
        assert values(0, 1) = 3;
        assert values(0, 3) = 5;
        assert values(1, 0) = 6;
        assert values(1, 1) = 7;
        assert values(1, 2) = 8;
        report "PASS";
        wait;
    end process;
end architecture;


-- ==== vhdl_rank2_integer_constant_order_batch58 ====
entity vhdl_rank2_integer_constant_order_batch58 is
end entity;

architecture test of vhdl_rank2_integer_constant_order_batch58 is
    type integer_matrix is array (integer range <>, integer range <>) of integer;
    constant descending_rows : integer_matrix(7 downto 6, 4 to 5) :=
        ((11, 12), (21, 22));
    constant ascending_rows : integer_matrix(-2 to -1, 9 downto 8) :=
        ((31, 32), (41, 42));
begin
    process is
    begin
        assert descending_rows(7, 4) = 11;
        assert descending_rows(7, 5) = 12;
        assert descending_rows(6, 4) = 21;
        assert descending_rows(6, 5) = 22;
        assert ascending_rows(-2, 9) = 31;
        assert ascending_rows(-2, 8) = 32;
        assert ascending_rows(-1, 9) = 41;
        assert ascending_rows(-1, 8) = 42;
        report "PASS";
        wait;
    end process;
end architecture;


-- ==== vhdl_record_member_preservation_file_roundtrip_20261013 ====
-- A STRING record member assignment must preserve earlier fields, and a
-- typed file must round-trip the whole record including NUL and spaces.
entity vhdl_record_member_preservation_file_roundtrip is
end entity;

architecture sim of vhdl_record_member_preservation_file_roundtrip is
  subtype fixed_text is string(1 to 4);

  type record_t is record
    number : natural;
    text   : fixed_text;
  end record;
  type record_file is file of record_t;
begin
  test : process
    file output_file : record_file;
    file input_file : record_file;
    variable value : record_t;
    variable with_nul : record_t :=
      (number => 3, text => (character'val(0), ' ', ' ', 'X'));
    variable actual : record_t;
  begin
    file_open(output_file, "record-member-roundtrip.dat", write_mode);
    value.number := 1;
    value.text := "  X ";
    assert value.number = 1
      report "STRING member assignment changed another record field"
      severity failure;
    write(output_file, value);
    value.number := 2;
    value.text := " A  ";
    assert value.number = 2
      report "STRING member assignment changed another record field"
      severity failure;
    write(output_file, value);
    write(output_file, with_nul);
    file_close(output_file);

    file_open(input_file, "record-member-roundtrip.dat", read_mode);
    read(input_file, actual);
    assert actual.number = 1
      report "typed-file record number did not round-trip"
      severity failure;
    assert actual.text = "  X "
      report "typed-file record STRING with leading and trailing spaces did not round-trip"
      severity failure;
    read(input_file, actual);
    assert actual.number = 2
      report "typed-file record number did not round-trip"
      severity failure;
    assert actual.text = " A  "
      report "typed-file record STRING with leading and trailing spaces did not round-trip"
      severity failure;
    read(input_file, actual);
    assert actual.number = 3
      report "typed-file record number did not round-trip"
      severity failure;
    assert actual.text = (character'val(0), ' ', ' ', 'X')
      report "typed-file record STRING with NUL and spaces did not round-trip"
      severity failure;
    assert endfile(input_file)
      report "typed-file record file has an unexpected extra element"
      severity failure;
    file_close(input_file);
    report "PASS";
    wait;
  end process;
end architecture;


-- ==== vhdl_record_scalar_defaults_batch57 ====
entity vhdl_record_scalar_defaults_batch57 is end;
architecture sim of vhdl_record_scalar_defaults_batch57 is
  type month_t is (jan, feb);
  type date_t is record
    day : integer range 0 to 31;
    month : month_t;
    year : integer range 4000 downto 0;
  end record;
  type dates_t is array (1 to 2) of date_t;
  signal value : date_t;
  signal dates : dates_t;
begin
  process
    variable local_value : date_t;
    variable local_dates : dates_t;
  begin
    assert value.day = 0 and value.month = jan and value.year = 4000
      report "FAIL signal record scalar defaults" severity failure;
    assert local_value.day = 0 and local_value.month = jan
      and local_value.year = 4000
      report "FAIL local record scalar defaults" severity failure;
    for index in dates'range loop
      assert dates(index).day = 0 and dates(index).year = 4000
        report "FAIL signal record array scalar defaults" severity failure;
      assert local_dates(index).day = 0 and local_dates(index).year = 4000
        report "FAIL local record array scalar defaults" severity failure;
    end loop;
    report "PASS";
    wait;
  end process;
end;


-- ==== vhdl_resolution_functions ====
-- IEEE 1076-1993 2.4 and 12.6.1: a resolution function computes a resolved
-- signal's value from the array of its drivers' values, indexed from the
-- low bound of the formal's index subtype; the initial value is the
-- resolution of the drivers' initial values. 4.3.1.2: objects without an
-- initial value start at their subtype's leftmost value (REAL'LEFT,
-- NATURAL'LEFT in records). 3.1.3: physical literals of a user type.
entity resolution_functions is
end entity;

architecture sim of resolution_functions is
  type int_vec is array (natural range <>) of integer;
  function sum(v : int_vec) return integer is
    variable s : integer := 0;
  begin
    for i in v'range loop
      s := s + v(i);
    end loop;
    return s;
  end function;
  subtype summed is sum integer;

  type flag_vec is array (positive range <>) of bit;
  function any_set(v : flag_vec) return bit is
  begin
    for i in v'range loop
      if v(i) = '1' then
        return '1';
      end if;
    end loop;
    return '0';
  end function;
  subtype wired is any_set bit;

  type pair is record
    x, y : natural;
  end record;
  type pair_vec is array (natural range <>) of pair;
  function first(v : pair_vec) return pair is
  begin
    return v(v'low);
  end function;
  subtype first_pair is first pair;

  type current is range -2147483647 to 2147483647
    units
      na;
      ua = 1000 na;
      ma = 1000 ua;
    end units;
  constant one_ma : current := 1 ma;
  constant letter : character := 's';

  signal total : summed := 0;
  signal flag : wired;
  signal p : first_pair;
  signal r : real;
  signal c : current := one_ma;
  signal ch : character := letter;
begin
  total <= 3;
  flag <= '0';
  p <= (1, 2);

  process
    variable failures : natural := 0;
    variable v : real;
    variable q : pair;
  begin
    if p.x /= 0 or p.y /= 0 or v /= real'left or r /= real'left
      or q.x /= 0 then
      failures := failures + 1;
    end if;
    if c /= 1000000 na or ch /= 's' then
      failures := failures + 1;
    end if;
    total <= 4;
    flag <= '1';
    wait for 1 ns;
    if total /= 7 or flag /= '1' or p.x /= 1 or p.y /= 2 then
      failures := failures + 1;
    end if;
    total <= 10;
    flag <= '0';
    wait for 1 ns;
    if total /= 13 or flag /= '0' then
      failures := failures + 1;
    end if;
    if failures = 0 then
      report "PASS";
    else
      report "FAIL count " & integer'image(failures) severity error;
    end if;
    wait;
  end process;
end architecture;


-- ==== vhdl_scalar_logic_chain_batch58 ====
library ieee;
use ieee.std_logic_1164.all;

entity vhdl_scalar_logic_chain_batch58 is
end entity;

architecture test of vhdl_scalar_logic_chain_batch58 is
  signal real_sum, imag_sum : std_ulogic_vector(21 downto 17) := "00000";
  signal real_flag, imag_flag : std_ulogic := '0';
  signal overflow : std_ulogic;
begin
  overflow <= real_flag or imag_flag
    or (real_sum(21) xor real_sum(20))
    or (real_sum(21) xor real_sum(19))
    or (real_sum(21) xor real_sum(18))
    or (real_sum(21) xor real_sum(17))
    or (imag_sum(21) xor imag_sum(20))
    or (imag_sum(21) xor imag_sum(19))
    or (imag_sum(21) xor imag_sum(18))
    or (imag_sum(21) xor imag_sum(17)) after 3 ns;

  exercise : process
  begin
    wait for 4 ns;
    assert overflow = '0' severity failure;
    real_sum <= "10000";
    wait for 4 ns;
    assert overflow = '1' severity failure;
    real_sum <= "11111";
    wait for 4 ns;
    assert overflow = '0' severity failure;
    real_flag <= '1';
    wait for 4 ns;
    assert overflow = '1' severity failure;
    real_flag <= '0';
    imag_sum <= "01111";
    wait for 4 ns;
    assert overflow = '1' severity failure;
    report "PASS" severity note;
    wait;
  end process;
end architecture;


-- ==== k4_standard_mark_before_use ====
-- IEEE 1076-1993 10.4, 1076-2019 12.4: the scope of a use clause begins at
-- the clause. The marks BIT written before `use work.k4_smbu_pkg.all`
-- denote STD.STANDARD.BIT (the package's BIT is not yet visible there), so
-- the objects, the function result and their literals are STANDARD BITs.
package k4_smbu_pkg is
  type BIT is ('0', '1');
end package;

entity k4_standard_mark_before_use is
end entity;

architecture a of k4_standard_mark_before_use is
  constant c : BIT := '1';
  signal s : BIT := '0';
  function f return BIT is
  begin
    return '1';
  end function;
  use work.k4_smbu_pkg.all;
begin
  check : process
  begin
    assert c = f report "c /= f" severity failure;
    assert s = std.standard.bit'('0') report "s /= '0'" severity failure;
    assert std.standard.bit'image(c) = "'1'" report "c is not a STANDARD BIT"
      severity failure;
    report "PASS";
    wait;
  end process;
end architecture;


-- ==== vhdl_string_aggregate_constant_assignment_batch58 ====
entity vhdl_string_aggregate_constant_assignment_batch58 is
end entity;

architecture sim of vhdl_string_aggregate_constant_assignment_batch58 is
  subtype text8 is string(1 to 8);
  constant aggregate_text : text8 :=
    ('A', 'B', 'C', 'D', 'E', 'F', 'G', 'H');
begin
  check_assignments : process
    variable direct_target : text8 := "12345678";
    variable formal_target : text8 := "12345678";
    variable initialized_target : text8 := aggregate_text;

    procedure copy_text(target : out text8) is
    begin
      target := aggregate_text;
    end procedure;
  begin
    direct_target := aggregate_text;
    assert direct_target = "ABCDEFGH"
      report "FAIL direct STRING assignment lost aggregate characters"
      severity failure;

    copy_text(formal_target);
    assert formal_target = "ABCDEFGH"
      report "FAIL procedure STRING assignment lost aggregate characters"
      severity failure;
    assert initialized_target = "ABCDEFGH"
      report "FAIL declaration STRING initialization changed"
      severity failure;

    assert false report "PASS" severity note;
    wait;
  end process;
end architecture;
