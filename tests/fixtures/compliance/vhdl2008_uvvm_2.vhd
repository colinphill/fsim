-- fsim: top=bf_uvvm_image_of_object_alias(t) top=bf_uvvm_indexed_element_member_write(test) top=bf_uvvm_logical_operators_runtime_bounds(t) top=bf_uvvm_loop_bound_minimum_length(t) top=bf_uvvm_null_concat_aggregate_element(t) top=bf_uvvm_null_vector_conversion_and_assignment(t) top=bf_uvvm_numeric_integer_expression_wide(test) top=bf_uvvm_others_aggregate_constant_choices(test) top=bf_uvvm_others_aggregate_runtime_bounds(t) top=bf_uvvm_out_formal_runtime_length_slice_actual(t) top=bf_uvvm_port_record_generic_constraints(t) top=bf_uvvm_port_subelement_unconstrained(t) top=bf_uvvm_protected_heap_shared_by_processes(t) top=bf_uvvm_protected_method_body_order(t) top=bf_uvvm_protected_package_object_order(t) top=bf_uvvm_protected_private_allocator_init(test) top=bf_uvvm_protected_record_access_member(t) top=bf_uvvm_protected_self_parameter(t) top=bf_uvvm_protected_string_private_variable(t) top=bf_uvvm_range_choice_aggregate_relation(t) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- Topic file: 20 self-checking designs, each run as its own top (run_compliance.cmake).

-- ==== bf_uvvm_image_of_object_alias ====
-- An object alias without a subtype indication denotes the aliased object
-- with its subtype (IEEE 1076-2008 6.6.2), so its image is the object's
-- (16.2.2, 5.7). UVVM adaptations_pkg: alias C_MAX_SB_INSTANCE_IDX is
-- C_MAX_QUEUE_INSTANCE_NUM; generic_sb_pkg: to_string(C_MAX_SB_INSTANCE_IDX).
-- nvc 1.23.1 passes. Vivado xsim 2025.2.1 passes without the TIME alias line;
-- with it, xelab stops with SIGSEGV (XSIM 43-3316).
package bf_uvvm_image_of_object_alias_pkg is
  constant C_MAX : positive := 100;
  constant C_STEP : time := 5 ns;
  constant C_FLAG : boolean := true;
  alias C_MAX_ALIAS is C_MAX;
  alias C_ALIAS_OF_ALIAS is C_MAX_ALIAS;
  alias C_STEP_ALIAS is C_STEP;
  alias C_FLAG_ALIAS is C_FLAG;
end package;
use work.bf_uvvm_image_of_object_alias_pkg.all;
entity bf_uvvm_image_of_object_alias is
end entity;
architecture t of bf_uvvm_image_of_object_alias is
  signal s : natural := 7;
  alias s_alias is s;
begin
  process
    constant C_TEXT : string := to_string(C_MAX_ALIAS);
  begin
    assert C_TEXT = "100" report "FAIL to_string " & C_TEXT severity failure;
    assert integer'image(C_ALIAS_OF_ALIAS) = "100" report "FAIL image" severity failure;
    assert to_string(C_STEP_ALIAS) = to_string(C_STEP) report "FAIL time " & to_string(C_STEP_ALIAS) severity failure;
    assert to_string(C_FLAG_ALIAS) = "true" report "FAIL boolean" severity failure;
    assert to_string(s_alias) = "7" report "FAIL signal" severity failure;
    report "PASS";
    wait;
  end process;
end architecture;


-- ==== bf_uvvm_indexed_element_member_write ====
-- IEEE 1076-2008 8.1, 8.3, 8.4: `v.bv(i).n` names element N of the element
-- of the record element BV at the run-time index I; BV is a static part of
-- V wherever it lies among V's elements. Writes through such a name (an
-- assignment, an out or inout actual, TEXTIO READ, a signal assignment, a
-- slice of such an element) change that subelement only. UVVM func_cov_pkg
-- get_bin_values: `v_new_bin_array(0).bin_vector(i).num_values := ...`.
-- Checked on nvc 1.23.1: PASS. Vivado xsim 2025.2.1: PASS. bd2-gate-release: HIR-001 (out, inout actuals).
use std.textio.all;

entity bf_uvvm_indexed_element_member_write is
end entity;

architecture test of bf_uvvm_indexed_element_member_write is
  type t_e is record
    n : natural;
    m : natural;
  end record;
  type t_ev is array (natural range <>) of t_e;
  type t_r is record
    k  : natural;
    bv : t_ev(0 to 3);
    vv : bit_vector(0 to 3);
    q  : natural;
  end record;
  type t_ra is array (natural range <>) of t_r;
  type t_vv is array (natural range <>) of bit_vector(0 to 3);
  type t_r2 is record
    a : t_vv(0 to 2);
    z : natural;
  end record;
  type t_cov is record
    bin_vector : t_ev(0 to 9);
    num_bins   : natural;
    proc_call  : string(1 to 4);
  end record;
  type t_cov_array is array (natural range <>) of t_cov;

  procedure set(variable x : out natural; c : natural) is
  begin
    x := c;
  end procedure;

  procedure inc(variable x : inout natural) is
  begin
    x := x + 1;
  end procedure;

  signal s : t_r;
begin
  process
    variable v : t_r;
    variable w : t_ra(0 to 1);
    variable r2 : t_r2;
    variable c : t_cov_array(0 to 0);
    variable i : natural := 1;
    variable j : natural := 1;
    variable l : line;
  begin
    v.bv(i).n := 2;
    assert v.bv(1).n = 2 and v.bv(1).m = 0 and v.bv(2).n = 0 and v.q = 0
      report "FAIL assignment" severity failure;
    set(v.bv(i).m, 3);
    assert v.bv(1).n = 2 and v.bv(1).m = 3 and v.bv(2).n = 0
      report "FAIL out actual" severity failure;
    inc(v.bv(i).n);
    assert v.bv(1).n = 3 and v.bv(1).m = 3
      report "FAIL inout actual" severity failure;
    w(0).bv(i).n := 4;
    w(1).bv(i).m := 5;
    assert w(0).bv(1).n = 4 and w(0).bv(1).m = 0 and w(1).bv(1).n = 0
      and w(1).bv(1).m = 5 and w(0).q = 0 and w(1).k = 0
      report "FAIL element of an element at a static index" severity failure;
    w(0).bv(i) := (n => 8, m => 9);
    assert w(0).bv(1).n = 8 and w(0).bv(1).m = 9 and w(0).q = 0
      report "FAIL whole element" severity failure;
    r2.a(i)(j to j + 1) := "11";
    assert r2.a(1) = "0110" and r2.z = 0
      report "FAIL slice at run-time bounds" severity failure;
    write(l, string'("7"));
    read(l, v.bv(i).m);
    assert v.bv(1).n = 3 and v.bv(1).m = 7 and v.q = 0
      report "FAIL TEXTIO READ" severity failure;
    for k in 0 to 3 loop
      c(0).bin_vector(k).n := k + 10;
      c(0).bin_vector(k).m := k + 20;
    end loop;
    c(0).num_bins := 4;
    for k in 0 to 3 loop
      assert c(0).bin_vector(k).n = k + 10 and c(0).bin_vector(k).m = k + 20
        report "FAIL copy loop " & integer'image(k) severity failure;
    end loop;
    s.bv(i).n <= 6;
    wait for 1 ns;
    assert s.bv(1).n = 6 and s.bv(1).m = 0 and s.q = 0
      report "FAIL signal" severity failure;
    report "PASS";
    wait;
  end process;
end architecture;


-- ==== bf_uvvm_logical_operators_runtime_bounds ====
-- IEEE 1076-2008 9.2.2: the binary logical operators and NOT of
-- one-dimensional arrays whose lengths are known only when the subprogram
-- runs (bounds from variables): elements match by position from the left,
-- whatever the directions; the result has the left operand's index range;
-- an operand of static length mixes with one of run-time length. STD_ULOGIC
-- elements follow the STD_LOGIC_1164 tables, BIT and BOOLEAN 9.2.2. NOT of
-- an inout formal whose actual has run-time bounds writes the actual.
-- nvc 1.23.1 PASS; Vivado xsim 2025.2.1 PASS.
library ieee;
use ieee.std_logic_1164.all;

entity bf_uvvm_logical_operators_runtime_bounds is
end entity;

architecture t of bf_uvvm_logical_operators_runtime_bounds is
  type t_bools is array (natural range <>) of boolean;

  procedure flip(variable d : inout std_logic_vector) is
  begin
    d := not d;
  end procedure;

  procedure run(constant n : in natural; variable r : out string) is
    variable nn : natural := n;
    variable a : std_logic_vector(nn - 1 downto 0) := (others => '0');
    variable b : std_logic_vector(0 to nn - 1) := (others => '0');
    variable c : std_logic_vector(nn - 1 downto 0);
    variable x : bit_vector(nn - 1 downto 0) := (others => '0');
    variable y : bit_vector(nn - 1 downto 0);
    variable p, q : t_bools(1 to nn) := (others => false);
  begin
    a(nn - 1) := '1';
    a(0) := 'H';
    b(0) := '1';
    b(nn - 1) := 'X';
    c := a and b;
    r(1 to nn) := to_string(c);
    c := a or b;
    r(nn + 1 to 2 * nn) := to_string(c);
    c := a xor "1010";
    r(2 * nn + 1 to 3 * nn) := to_string(c);
    c := not (a nand b) nor a;
    r(3 * nn + 1 to 4 * nn) := to_string(c);
    c := a xnor b;
    r(4 * nn + 1 to 5 * nn) := to_string(c);
    flip(c);
    r(5 * nn + 1 to 6 * nn) := to_string(c);
    x(1) := '1';
    y := not x;
    y := y xor x;
    r(6 * nn + 1 to 7 * nn) := to_string(y);
    p(2) := true;
    q := p or not p;
    r(7 * nn + 1 to 8 * nn) := "FFFF";
    for i in q'range loop
      if q(i) then
        r(7 * nn + i) := 'T';
      end if;
    end loop;
  end procedure;
begin
  process
    variable r : string(1 to 32);
  begin
    run(4, r);
    assert r = "100X" & "1001" & "0011" & "0110" & "111X" & "000X" & "1111"
               & "TTTT"
      report "FAIL: " & r severity failure;
    report "PASS";
    wait;
  end process;
end architecture;


-- ==== bf_uvvm_loop_bound_minimum_length ====
-- A for loop's range bound may be any expression of the parameter's type
-- evaluated when the loop is entered (IEEE 1076-2008 10.10); here the
-- implicit MINIMUM/MAXIMUM of INTEGER (5.2.6) of a variable and the 'LENGTH
-- of an unconstrained formal (a universal_integer, converted, 9.3.6). UVVM
-- string_methods_pkg wrap_lines():
-- for i in (v_last_string_wrap + 1) to minimum(v_max_string_wrap + 1, C_TEXT_LINES_STR_WIDTH) loop
-- nvc 1.23.1 and Vivado xsim 2025.2.1 pass.
package bf_uvvm_loop_bound_minimum_length_p is
  function count_after(s : string; first : natural) return natural;
  function count_up_to(s : string; first : natural) return natural;
end package;

package body bf_uvvm_loop_bound_minimum_length_p is
  function count_after(s : string; first : natural) return natural is
    constant C : string(1 to s'length) := s;
    variable v_last : natural := first;
    variable n : natural := 0;
  begin
    for i in (v_last + 1) to minimum(v_last + 3, C'length) loop
      n := n + 1;
    end loop;
    return n;
  end function;

  function count_up_to(s : string; first : natural) return natural is
    variable n : natural := 0;
  begin
    for i in 1 to maximum(first, s'length) loop
      n := n + 1;
    end loop;
    return n;
  end function;
end package body;

use work.bf_uvvm_loop_bound_minimum_length_p.all;
entity bf_uvvm_loop_bound_minimum_length is
end entity;

architecture t of bf_uvvm_loop_bound_minimum_length is
begin
  process
  begin
    assert count_after("abcdef", 1) = 3 report "FAIL: minimum, room" severity failure;
    assert count_after("abc", 2) = 1 report "FAIL: minimum, length" severity failure;
    assert count_after("ab", 2) = 0 report "FAIL: null range" severity failure;
    assert count_up_to("abc", 5) = 5 report "FAIL: maximum, variable" severity failure;
    assert count_up_to("abcdefg", 2) = 7 report "FAIL: maximum, length" severity failure;
    report "PASS";
    wait;
  end process;
end architecture;


-- ==== bf_uvvm_null_concat_aggregate_element ====
-- IEEE 1076-2008 9.2.5: a concatenation whose left operand is a null array
-- ("") and whose right operand is an element is the one-element array of
-- that element; further concatenations extend it. As an element of an array
-- aggregate (9.3.3.3) it has the aggregate's element subtype as context.
-- UVVM adaptations_pkg: C_MSG_ID_INDENT, `others => "" & NUL & NUL & NUL & NUL`.
-- nvc 1.23.1 and Vivado xsim 2025.2.1 pass.
package bf_uvvm_null_concat_aggregate_element_p is
  type t_id is (ID_A, ID_B, ID_C);
  type t_indent is array (t_id'left to t_id'right) of string(1 to 4);
  constant C_INDENT : t_indent := (
    ID_A   => "  ..",
    ID_B   => "->" & NUL & NUL,
    others => "" & NUL & NUL & NUL & NUL
  );
end package;

use work.bf_uvvm_null_concat_aggregate_element_p.all;
entity bf_uvvm_null_concat_aggregate_element is
end entity;

architecture t of bf_uvvm_null_concat_aggregate_element is
  type t_pair is array (0 to 1) of string(1 to 2);
begin
  process
    variable v : t_pair;
  begin
    assert C_INDENT(ID_A) = "  .." and C_INDENT(ID_B) = "->" & NUL & NUL
      report "FAIL: named elements" severity failure;
    assert C_INDENT(ID_C) = (1 to 4 => NUL) report "FAIL: others element" severity failure;
    v := (0 => "ab", others => "" & 'x' & NUL);
    assert v(1)(1) = 'x' and v(1)(2) = NUL report "FAIL: process aggregate" severity failure;
    report "PASS";
    wait;
  end process;
end architecture;


-- ==== bf_uvvm_null_vector_conversion_and_assignment ====
-- IEEE 1076-2008 16.7, 10.6.2.1, 5.3.2.2: STD_LOGIC_1164's TO_BITVECTOR,
-- TO_STDLOGICVECTOR and TO_STDULOGICVECTOR of a null array are null arrays
-- (the package body's result has the argument's length), and a null value
-- assigned to a variable whose bounds are known only when the subprogram
-- runs is legal when that variable is null too. The UVVM uart_bfm_pkg shape
-- with a configured NUM_DATA_BITS of 0: `v : std_logic_vector(
-- config.num_data_bits - 1 downto 0)` assigned from the unconstrained
-- formal, and TO_BITVECTOR of that formal.
library ieee;
use ieee.std_logic_1164.all;

entity bf_uvvm_null_vector_conversion_and_assignment is
end entity;

architecture t of bf_uvvm_null_vector_conversion_and_assignment is
  procedure convert(constant data : in std_logic_vector; constant bits : in natural;
                    variable lengths : out integer_vector(0 to 5); variable seen : out bit_vector(0 to 7)) is
    variable v : std_logic_vector(bits - 1 downto 0);
    variable b : bit_vector(0 to bits - 1);
    variable u : std_ulogic_vector(1 to bits);
  begin
    seen := (others => '0');
    v := data;
    b := to_bitvector(data);
    u := to_stdulogicvector(to_bitvector(v));
    lengths := (v'length, b'length, u'length, to_bitvector(data)'length,
                to_stdlogicvector(b)'length, to_stdulogicvector(b)'length);
    for i in b'range loop
      seen(i) := b(i);
    end loop;
  end procedure;
begin
  process
    variable lengths : integer_vector(0 to 5);
    variable seen : bit_vector(0 to 7);
    constant empty : std_logic_vector(3 downto 4) := (others => '0');
    variable nb : bit_vector(0 to -1);
    variable nl : std_logic_vector(1 to 0);
  begin
    convert("01HL", 4, lengths, seen);
    assert lengths = (4, 4, 4, 4, 4, 4) report "FAIL non-null lengths" severity failure;
    assert seen(0 to 3) = "0110" report "FAIL non-null values" severity failure;

    convert("", 0, lengths, seen);
    assert lengths = (0, 0, 0, 0, 0, 0) report "FAIL null lengths" severity failure;
    assert seen = x"00" report "FAIL null values" severity failure;

    convert(empty, 0, lengths, seen);
    assert lengths = (0, 0, 0, 0, 0, 0) report "FAIL null constant lengths" severity failure;

    nb := to_bitvector(std_logic_vector'(""));
    nl := to_stdlogicvector(nb);
    assert nb'length = 0 and nl'length = 0 report "FAIL static null" severity failure;
    assert to_bitvector(empty)'length = 0 and to_stdulogicvector(nb)'length = 0
      report "FAIL static null lengths" severity failure;
    report "PASS";
    wait;
  end process;
end architecture;


-- ==== bf_uvvm_numeric_integer_expression_wide ====
-- IEEE 1076-2008 16.8.5.3: the NUMERIC_STD operators of a vector and an
-- INTEGER or NATURAL convert the integer's value to the operation's length
-- (TO_UNSIGNED, TO_SIGNED). Here the integer is an expression (a sum, a
-- negation) and the operation is wider than 64 bits. UVVM func_cov_pkg
-- create_bin_range: `v_div_range * (i + 1) - 1` with a 33-bit v_div_range,
-- a 66-bit product.
-- Checked on nvc 1.23.1: PASS. Vivado xsim 2025.2.1: PASS.
library ieee;
use ieee.std_logic_1164.all;
use ieee.numeric_std.all;

entity bf_uvvm_numeric_integer_expression_wide is
end entity;

architecture test of bf_uvvm_numeric_integer_expression_wide is
begin
  process
    variable k : natural := 1;
    variable n : integer := -3;
    variable v : unsigned(32 downto 0) := to_unsigned(63, 33);
    variable s : signed(65 downto 0) := to_signed(10, 66);
    variable r : integer;
  begin
    assert v * (k + 1) = to_unsigned(126, 66) report "FAIL product of a sum" severity failure;
    assert v * (k + 1) - 1 = to_unsigned(125, 66) report "FAIL product minus one" severity failure;
    assert s + (-2) = to_signed(8, 66) report "FAIL plus a negation" severity failure;
    assert s - (n * 2) = to_signed(16, 66) report "FAIL minus a product" severity failure;
    assert s * (n + 1) = to_signed(-20, 132) report "FAIL signed product of a sum" severity failure;
    for i in 0 to 3 loop
      r := to_integer(resize(to_signed(2, 34) + signed(resize(v * (i + 1) - 1, 34)), 32));
      assert r = 2 + 63 * (i + 1) - 1 report "FAIL bin bound " & integer'image(i) severity failure;
    end loop;
    report "PASS";
    wait;
  end process;
end architecture;


-- ==== bf_uvvm_others_aggregate_constant_choices ====
-- IEEE 1076-2008 9.3.3.3: an array aggregate with an others choice, whose
-- target's index range is known only at run time, and whose named choices
-- are simple names of locally static constants. A choice that is one simple
-- name could also name a record element (9.3.3.2); in an array aggregate it
-- is an index choice like any other.
-- Checked on nvc 1.23.1: PASS. Vivado xsim 2025.2.1: PASS.
library ieee;
use ieee.std_logic_1164.all;

entity bf_uvvm_others_aggregate_constant_choices is
end entity;

architecture test of bf_uvvm_others_aggregate_constant_choices is
  constant k : natural := 2;
  constant j : natural := 4;

  procedure p(constant n : in natural) is
    variable nn : natural := n;
    variable v : std_logic_vector(nn - 1 downto 0) := (k => '1', others => '0');
    variable w : integer_vector(1 to nn);
  begin
    assert v = "00100" report "FAIL initial value: " & to_string(v)
      severity failure;
    v := (j => 'H', k => 'X', others => 'W');
    assert v = "HWXWW" report "FAIL assignment: " & to_string(v)
      severity failure;
    w := (k => 7, j => 9, others => 0);
    assert w = (0, 7, 0, 9, 0) report "FAIL integers" severity failure;
  end procedure;
begin
  process
  begin
    p(5);
    report "PASS";
    wait;
  end process;
end architecture;


-- ==== bf_uvvm_others_aggregate_runtime_bounds ====
-- IEEE 1076-2008 9.3.3.1, 9.3.3.3, 10.6.2.1: an array aggregate with an
-- others choice and named choices, or positional elements, initializes or
-- is assigned to a variable whose bounds are known only when the
-- subprogram runs. The aggregate takes the target's index range: a named
-- choice names its index, a positional element counts from the target's
-- left bound in the target's direction, and others fills the rest. The
-- named choices are locally static, as a choice of an aggregate with more
-- than one association must be (9.3.3.3).
library ieee;
use ieee.std_logic_1164.all;

entity bf_uvvm_others_aggregate_runtime_bounds is
end entity;

architecture t of bf_uvvm_others_aggregate_runtime_bounds is
  procedure p(constant n : in natural; variable r : out string) is
    variable nn : natural := n;
    variable v_down : std_logic_vector(nn - 1 downto 0) := (0 => '1', others => '0');
    variable v_up : std_logic_vector(1 to nn) := ('1', 'Z', others => 'L');
    variable v_ints : integer_vector(nn downto 1);
  begin
    assert v_down = "00001" report "FAIL init named: " & to_string(v_down) severity failure;
    assert v_up = "1ZLLL" report "FAIL init positional: " & to_string(v_up) severity failure;
    v_down := (4 => 'H', 2 | 1 => 'X', others => 'W');
    assert v_down = "HWXXW" report "FAIL named: " & to_string(v_down) severity failure;
    v_down := ('1', '0', others => 'Z');
    assert v_down = "10ZZZ" report "FAIL positional descending: " & to_string(v_down) severity failure;
    v_ints := (1 => 11, 5 => 55, others => -1);
    assert v_ints = (55, -1, -1, -1, 11) report "FAIL integers" severity failure;
    r := to_string(v_up);
  end procedure;
begin
  process
    variable r : string(1 to 5);
  begin
    p(5, r);
    assert r = "1ZLLL" report "FAIL result: " & r severity failure;
    report "PASS";
    wait;
  end process;
end architecture;


-- ==== bf_uvvm_out_formal_runtime_length_slice_actual ====
-- IEEE 1076-2008 4.2.2.2, 8.5, 10.6.2.1: an out or inout variable formal of
-- an unconstrained array type takes the index range of its slice actual,
-- here a slice whose bounds and length are known only when the call runs,
-- and its value is copied back into that slice, leaving the rest of the
-- variable as it was. The UVVM uart_rx_vvc shape: `uart_receive(data_value
-- => v_read_data(v_num_data_bits - 1 downto 0), ...)`, the BFM writing
-- `data_value := (data_value'range => 'X')` and then the received bits.
library ieee;
use ieee.std_logic_1164.all;

entity bf_uvvm_out_formal_runtime_length_slice_actual is
end entity;

architecture t of bf_uvvm_out_formal_runtime_length_slice_actual is
  type t_cfg is record
    num_data_bits : natural range 5 to 8;
  end record;

  procedure receive(variable data_value : out std_logic_vector; constant config : in t_cfg;
                    variable seen_left, seen_length : out integer) is
    variable v : std_logic_vector(config.num_data_bits - 1 downto 0);
  begin
    seen_left := data_value'left;
    seen_length := data_value'length;
    data_value := (data_value'range => 'X');
    for i in 0 to config.num_data_bits - 1 loop
      v(i) := '1' when i mod 2 = 0 else '0';
    end loop;
    data_value := v;
  end procedure;

  procedure update(variable data : inout bit_vector; constant fill : in bit) is
  begin
    for i in data'range loop
      data(i) := fill xor data(i);
    end loop;
  end procedure;
begin
  process
    variable v_read_data : std_logic_vector(7 downto 0) := (others => 'U');
    variable v_num_data_bits : natural := 5;
    variable cfg : t_cfg := (num_data_bits => 5);
    variable l, n : integer;
    variable b : bit_vector(0 to 9) := "0011001100";
    variable lo, hi : natural := 2;
  begin
    receive(v_read_data(v_num_data_bits - 1 downto 0), cfg, l, n);
    assert l = 4 and n = 5 report "FAIL formal range" severity failure;
    assert v_read_data = "UUU10101" report "FAIL five bits " & to_string(v_read_data) severity failure;

    v_num_data_bits := 8;
    cfg := (num_data_bits => 8);
    receive(v_read_data(v_num_data_bits - 1 downto 0), cfg, l, n);
    assert l = 7 and n = 8 and v_read_data = "01010101" report "FAIL eight bits" severity failure;

    hi := 6;
    update(b(lo to hi), '1');
    assert b = "0000110100" report "FAIL inout slice " & to_string(b) severity failure;
    report "PASS";
    wait;
  end process;
end architecture;


-- ==== bf_uvvm_port_record_generic_constraints ====
-- A port of a record type with unconstrained array elements, constrained in
-- the port declaration by the entity's generics, associated element by
-- element (IEEE 1076-2008 6.5.6.3, 6.5.7.1): the element constraints are
-- those the instance's generic map gives (6.5.6.2, 14.3.2), not the
-- generics' defaults. UVVM sbi_vvc: sbi_vvc_master_if : inout
-- t_sbi_if(addr(GC_ADDR_WIDTH - 1 downto 0), ...) := init_sbi_if_signals(..),
-- mapped as sbi_vvc_master_if.addr => addr, ... with GC_ADDR_WIDTH => 3.
-- nvc 1.23.1 and Vivado xsim 2025.2.1 pass.
library ieee;
use ieee.std_logic_1164.all;
use ieee.numeric_std.all;
package bf_uvvm_port_record_generic_constraints_pkg is
  type t_if is record
    cs    : std_logic;
    addr  : unsigned;
    wdata : std_logic_vector;
    rdata : std_logic_vector;
  end record;
  function init_if(aw, dw : natural) return t_if;
end package;
package body bf_uvvm_port_record_generic_constraints_pkg is
  function init_if(aw, dw : natural) return t_if is
    variable r : t_if(addr(aw - 1 downto 0), wdata(dw - 1 downto 0),
                      rdata(dw - 1 downto 0));
  begin
    r.cs := '0';
    r.addr := (others => '0');
    r.wdata := (others => '0');
    r.rdata := (others => 'Z');
    return r;
  end function;
end package body;
library ieee;
use ieee.std_logic_1164.all;
use ieee.numeric_std.all;
use work.bf_uvvm_port_record_generic_constraints_pkg.all;
entity bf_uvvm_port_record_generic_constraints_vvc is
  generic (AW : natural := 8; DW : natural := 32);
  port (clk : in std_logic;
        m : inout t_if(addr(AW - 1 downto 0), wdata(DW - 1 downto 0),
                       rdata(DW - 1 downto 0)) := init_if(AW, DW));
end entity;
architecture a of bf_uvvm_port_record_generic_constraints_vvc is
begin
  process
  begin
    assert m.addr'length = AW and m.wdata'length = DW and m.rdata'length = DW
      report "FAIL lengths" severity failure;
    m <= init_if(AW, DW);
    wait for 1 ns;
    m.cs <= '1';
    m.addr <= "101";
    m.wdata <= "1" & x"5A";
    wait for 1 ns;
    assert m.rdata = "0" & x"C3"
      report "FAIL rdata " & to_string(m.rdata) severity failure;
    wait;
  end process;
end architecture;
library ieee;
use ieee.std_logic_1164.all;
use ieee.numeric_std.all;
entity bf_uvvm_port_record_generic_constraints is
end entity;
architecture t of bf_uvvm_port_record_generic_constraints is
  signal clk, cs : std_logic;
  signal addr : unsigned(2 downto 0);
  signal wdata, rdata : std_logic_vector(8 downto 0);
begin
  u : entity work.bf_uvvm_port_record_generic_constraints_vvc
    generic map (AW => 3, DW => 9)
    port map (clk => clk, m.cs => cs, m.addr => addr, m.wdata => wdata,
              m.rdata => rdata);
  rdata <= "0" & x"C3";
  process
  begin
    wait for 3 ns;
    assert cs = '1' and addr = "101" and wdata = "101011010"
      report "FAIL actuals cs=" & to_string(cs) & " addr=" & to_string(addr)
        & " wdata=" & to_string(wdata) severity failure;
    report "PASS";
    wait;
  end process;
end architecture;


-- ==== bf_uvvm_port_subelement_unconstrained ====
-- An unconstrained array port associated by its subelements takes its index
-- range from the formal's choices (IEEE 1076-2008 6.5.6.3, 6.5.7.1): ei_in(0)
-- => x gives ei_in the range 0 to 0 of the index subtype NATURAL of
-- STD_ULOGIC_VECTOR, which STD_LOGIC_VECTOR is a subtype of (16.7). UVVM
-- error_injection_sl: port map(ei_in(0) => ei_in, ei_out(0) => ei_out).
-- nvc 1.23.1 and Vivado xsim 2025.2.1 pass.
library ieee;
use ieee.std_logic_1164.all;
entity bf_uvvm_port_subelement_unconstrained_inner is
  port (ei_in : in std_logic_vector; ei_out : out std_logic_vector);
end entity;
architecture a of bf_uvvm_port_subelement_unconstrained_inner is
begin
  ei_out <= ei_in;
  process
  begin
    wait for 1 ns;
    assert ei_in'length = 1 and ei_in'left = 0 and ei_out'length = 1
      report "FAIL range" severity failure;
    wait;
  end process;
end architecture;
library ieee;
use ieee.std_logic_1164.all;
entity bf_uvvm_port_subelement_unconstrained is
end entity;
architecture t of bf_uvvm_port_subelement_unconstrained is
  signal i, o : std_logic := '0';
begin
  u : entity work.bf_uvvm_port_subelement_unconstrained_inner
    port map (ei_in(0) => i, ei_out(0) => o);
  process
  begin
    i <= '1';
    wait for 2 ns;
    assert o = '1' report "FAIL value" severity failure;
    report "PASS";
    wait;
  end process;
end architecture;


-- ==== bf_uvvm_protected_heap_shared_by_processes ====
-- IEEE 1076-2008 5.4, 5.6.2: an access value a private variable of a shared
-- protected object holds designates the same object whichever process calls
-- the object's methods. Process a allocates through one method; process b
-- updates and reads the designated object through others, and allocates a
-- second object that process a then reads (UVVM ti_protected_types_pkg's
-- activity registry). nvc 1.23.1 PASS; Vivado xsim 2025.2.1 fails
-- "FAIL first length" (process b does not see process a's object).
package bf_uvvm_heap_registry_pkg is
  type t_registry is protected
    impure function add(n : natural) return natural;
    procedure set(idx : natural; e : natural; v : boolean);
    impure function get(idx : natural; e : natural) return boolean;
    impure function length(idx : natural) return natural;
  end protected;
end package;

package body bf_uvvm_heap_registry_pkg is
  type t_registry is protected body
    type t_bools is array (natural range <>) of boolean;
    type t_bools_ptr is access t_bools;
    type t_state is record
      activity : t_bools_ptr;
      last : integer;
    end record;
    type t_item is record
      id : natural;
      state : t_state;
    end record;
    type t_items is array (natural range <>) of t_item;
    variable items : t_items(0 to 3);
    variable last_idx : integer := -1;

    impure function add(n : natural) return natural is
    begin
      last_idx := last_idx + 1;
      items(last_idx).id := n;
      items(last_idx).state.activity := new t_bools(0 to n - 1);
      items(last_idx).state.activity.all := (0 to n - 1 => false);
      return last_idx;
    end function;

    procedure set(idx : natural; e : natural; v : boolean) is
    begin
      items(idx).state.activity(e) := v;
    end procedure;

    impure function get(idx : natural; e : natural) return boolean is
    begin
      return items(idx).state.activity(e);
    end function;

    impure function length(idx : natural) return natural is
    begin
      return items(idx).state.activity'length;
    end function;
  end protected body;
end package body;

use work.bf_uvvm_heap_registry_pkg.all;
package bf_uvvm_heap_registry_inst_pkg is
  shared variable registry : t_registry;
end package;

use work.bf_uvvm_heap_registry_inst_pkg.all;
entity bf_uvvm_protected_heap_shared_by_processes is
end entity;

architecture t of bf_uvvm_protected_heap_shared_by_processes is
  signal first : integer := -1;
  signal second : integer := -1;
begin
  a : process
  begin
    first <= registry.add(3);
    wait until second >= 0;
    assert registry.length(second) = 5 report "FAIL second length" severity failure;
    assert registry.get(second, 4) and not registry.get(second, 0)
      report "FAIL second value" severity failure;
    assert registry.get(first, 2) and not registry.get(first, 1)
      report "FAIL first value seen by a" severity failure;
    report "PASS";
    wait;
  end process;

  b : process
    variable idx : natural;
  begin
    wait until first >= 0;
    assert registry.length(first) = 3 report "FAIL first length" severity failure;
    registry.set(first, 2, true);
    assert registry.get(first, 2) and not registry.get(first, 1)
      report "FAIL first value" severity failure;
    idx := registry.add(5);
    registry.set(idx, 4, true);
    second <= idx;
    wait;
  end process;
end architecture;


-- ==== bf_uvvm_protected_method_body_order ====
-- A method of a protected type declaration is visible in the whole protected
-- type body (IEEE 1076-2008 5.6.2, 12.3), so a method body may call a sibling
-- method whose subprogram body comes later in the protected body; the call
-- denotes the method, completed by that body (5.6.3, 4.10). UVVM
-- hierarchy_linked_list_pkg: initialize_hierarchy calls insert_in_tree,
-- whose body follows it.
-- nvc 1.23.1 passes. Vivado xsim 2025.2.1 stops with a kernel FATAL_ERROR
-- on the record with an unconstrained element (UVVM does not support xsim
-- 2025.2.1).
package bf_uvvm_pmbo_types is
  type t_alert_level is (NO_ALERT, NOTE, WARNING, ERROR, FAILURE);
  type t_attention is (REGARD, EXPECT, IGNORE);
  type t_alert_counters is array (NOTE to t_alert_level'right) of natural;
  type t_attention_counters is array (t_attention'left to t_attention'right) of natural;
  type t_alert_attention_counters is array (NOTE to t_alert_level'right) of t_attention_counters;
  type t_level_print is array (NOTE to t_alert_level'right) of boolean;
  type t_hierarchy_node is record
    name                     : string;
    alert_attention_counters : t_alert_attention_counters;
    alert_stop_limit         : t_alert_counters;
    alert_level_print        : t_level_print;
  end record;
end package;

use work.bf_uvvm_pmbo_types.all;
package bf_uvvm_pmbo_list is
  type t_list is protected
    procedure initialize(stop_limit : t_alert_counters);
    procedure insert_in_tree(hierarchy_node : t_hierarchy_node; parent_scope : string);
    procedure bump(level : t_alert_level; attention : t_attention);
    procedure set_top_level_stop_limit(level : t_alert_level; value : natural);
    impure function count(level : t_alert_level; attention : t_attention) return natural;
    impure function stop_limit(level : t_alert_level) return natural;
    impure function top_name return string;
  end protected;
end package;

package body bf_uvvm_pmbo_list is
  type t_list is protected body
    type t_element;
    type t_element_ptr is access t_element;
    type t_element is record
      first_child  : t_element_ptr;
      next_sibling : t_element_ptr;
      parent       : t_element_ptr;
      element_data : t_hierarchy_node;
      hierarchy_level : natural;
    end record;
    variable priv_top_element_ptr : t_element_ptr;
    variable priv_num_elements    : natural := 0;
    variable priv_initialized     : boolean := false;

    procedure initialize(stop_limit : t_alert_counters) is
      variable v_base_scope : string(1 to 6) := "TB seq";
      variable v_base_node  : t_hierarchy_node(name(1 to 6)) := (
        v_base_scope,
        (others => (others => 0)),
        stop_limit,
        (others => true));
    begin
      if not priv_initialized then
        insert_in_tree(v_base_node, "");
        priv_initialized := true;
      end if;
    end procedure;

    procedure insert_in_tree(hierarchy_node : t_hierarchy_node; parent_scope : string) is
    begin
      if priv_top_element_ptr = null then
        priv_top_element_ptr := new t_element'(first_child => null, next_sibling => null,
          parent => null, element_data => hierarchy_node, hierarchy_level => 0);
      end if;
      priv_num_elements := priv_num_elements + 1;
    end procedure;

    procedure bump(level : t_alert_level; attention : t_attention) is
      variable v_current_ptr : t_element_ptr := priv_top_element_ptr;
    begin
      while v_current_ptr /= null loop
        null;
        v_current_ptr := v_current_ptr.parent;
      end loop;
    end procedure;

    procedure set_top_level_stop_limit(level : t_alert_level; value : natural) is
    begin
      null;
    end procedure;

    impure function count(level : t_alert_level; attention : t_attention) return natural is
    begin
      return priv_top_element_ptr.element_data.alert_attention_counters(level)(attention);
    end function;

    impure function stop_limit(level : t_alert_level) return natural is
    begin
      return priv_top_element_ptr.element_data.alert_stop_limit(level);
    end function;

    impure function top_name return string is
    begin
      return priv_top_element_ptr.element_data.name;
    end function;
  end protected body;
end package body;

use work.bf_uvvm_pmbo_types.all;
use work.bf_uvvm_pmbo_list.all;
entity bf_uvvm_protected_method_body_order is
end entity;
architecture t of bf_uvvm_protected_method_body_order is
  shared variable tree : t_list;
begin
  process
  begin
    tree.initialize((others => 0));
    tree.bump(ERROR, REGARD);
    tree.bump(ERROR, IGNORE);
    tree.bump(ERROR, IGNORE);
    tree.set_top_level_stop_limit(ERROR, 5);
    assert tree.count(ERROR, REGARD) = 0 report "FAIL regard" severity failure;
    assert tree.stop_limit(ERROR) = 0 report "FAIL limit" severity failure;
    assert tree.top_name = "TB seq" report "FAIL name [" & tree.top_name & "]" severity failure;
    report "PASS";
    wait;
  end process;
end architecture;


-- ==== bf_uvvm_protected_package_object_order ====
-- A package signal's initial value is evaluated when the package is
-- elaborated (IEEE 1076-2008 14.4.2.5, 14.2); the function it calls may name
-- a method of a shared variable of another package elaborated before it, in
-- a branch the evaluation does not take (14.4.1 forbids only evaluating such
-- a call). The packages are named so that the user's sorts first. UVVM
-- vvc_methods_pkg: signal VVCT : ... := set_vvc_target_defaults(...), whose
-- alert() names the protected priv_global_hierarchy_tree.
-- nvc 1.23.1 and Vivado xsim 2025.2.1 pass.
package zz_bf_uvvm_ppoo_counter is
  type t_counter is protected
    procedure bump;
    impure function count return natural;
  end protected;
end package;

package body zz_bf_uvvm_ppoo_counter is
  type t_counter is protected body
    variable priv_count : natural := 0;
    procedure bump is
    begin
      priv_count := priv_count + 1;
    end procedure;
    impure function count return natural is
    begin
      return priv_count;
    end function;
  end protected body;
end package body;

use work.zz_bf_uvvm_ppoo_counter.all;
package zz_bf_uvvm_ppoo_tree is
  shared variable shared_counter : t_counter;
end package;

use work.zz_bf_uvvm_ppoo_counter.all;
use work.zz_bf_uvvm_ppoo_tree.all;
package zz_bf_uvvm_ppoo_methods is
  procedure alert(msg : string);
  impure function make(n : string) return integer;
end package;

package body zz_bf_uvvm_ppoo_methods is
  procedure alert(msg : string) is
  begin
    if shared_counter.count > 0 then
      report msg;
    end if;
    shared_counter.bump;
  end procedure;

  impure function make(n : string) return integer is
  begin
    if n'length > 100 then
      alert("too long");
    end if;
    return n'length;
  end function;
end package body;

use work.zz_bf_uvvm_ppoo_methods.all;
package aa_bf_uvvm_ppoo_user is
  signal S : integer := make("abc");
end package;

use work.aa_bf_uvvm_ppoo_user.all;
use work.zz_bf_uvvm_ppoo_methods.all;
use work.zz_bf_uvvm_ppoo_tree.all;
entity bf_uvvm_protected_package_object_order is
end entity;

architecture t of bf_uvvm_protected_package_object_order is
begin
  process
  begin
    assert S = 3 report "FAIL: initial value " & integer'image(S) severity failure;
    alert("first");
    alert("second");
    assert shared_counter.count = 2
      report "FAIL: count " & integer'image(shared_counter.count) severity failure;
    report "PASS";
    wait;
  end process;
end architecture;


-- ==== bf_uvvm_protected_private_allocator_init ====
-- IEEE 1076-2008 5.6.2, 6.4.2.4: the initial value of a protected object's
-- private variable may hold an allocator (UVVM rand_pkg:
-- `(ran_incl => new t_null_range_int_vec, ...)`). Its designated object
-- belongs to the object's heap, so the methods dereference and replace it,
-- whichever process calls them.
-- Checked on nvc 1.23.1: PASS. Vivado xsim 2025.2.1: PASS.
package bf_uvvm_private_allocator_pkg is
  type t_vec is array (natural range <>) of integer;
  type t_vec_ptr is access t_vec;
  subtype t_null_vec is t_vec(1 to 0);
  type t_rec is record
    ran  : t_vec_ptr;
    flag : boolean;
  end record;
  type t_gen is protected
    procedure add(v : integer);
    impure function len return natural;
    impure function last return integer;
  end protected;
end package;

package body bf_uvvm_private_allocator_pkg is
  type t_gen is protected body
    variable priv : t_rec := (ran => new t_null_vec, flag => false);
    variable plain : t_vec_ptr := new t_vec'(1 => 42);

    procedure add(v : integer) is
      variable old : t_vec_ptr := priv.ran;
    begin
      priv.ran := new t_vec'(old.all & v);
      deallocate(old);
    end procedure;

    impure function len return natural is
    begin
      return priv.ran'length;
    end function;

    impure function last return integer is
    begin
      if priv.ran'length = 0 then
        return plain(1);
      end if;
      return priv.ran(priv.ran'high);
    end function;
  end protected body;
end package body;

use work.bf_uvvm_private_allocator_pkg.all;

entity bf_uvvm_protected_private_allocator_init is
end entity;

architecture test of bf_uvvm_protected_private_allocator_init is
  shared variable g : t_gen;
  signal a_done : boolean := false;
begin
  a : process
  begin
    assert g.len = 0 report "FAIL first length" severity failure;
    assert g.last = 42 report "FAIL plain initial object" severity failure;
    g.add(5);
    assert g.len = 1 report "FAIL length after add" severity failure;
    a_done <= true;
    wait;
  end process;

  b : process
  begin
    wait until a_done;
    g.add(7);
    assert g.len = 2 report "FAIL length in the other process" severity failure;
    assert g.last = 7 report "FAIL last in the other process" severity failure;
    report "PASS";
    wait;
  end process;
end architecture;


-- ==== bf_uvvm_protected_record_access_member ====
-- An access value held by a member of a record that is an element of an
-- array (`entries(idx).state.activity`) denotes the designated array when it
-- is the prefix of an attribute or an indexed name (IEEE 1076-2008 8.1,
-- 8.4, 16.2.3): its 'RANGE is that of the allocated object, known only at
-- run time. UVVM ti_protected_types_pkg priv_get_vvc_activity:
-- for i in priv_registered_vvc(vvc_idx).vvc_state.activity'range loop.
-- nvc 1.23.1 passes. Vivado xsim 2025.2.1 analyzes and elaborates it; its
-- kernel then stops with FATAL_ERROR (an exceptional condition) at time 0.
package bf_uvvm_protected_record_access_member_pkg is
  type t_activity is (INACTIVE, ACTIVE);
  type t_activity_array is array (natural range <>) of t_activity;
  type t_activity_array_ptr is access t_activity_array;
  type t_state is record
    activity : t_activity_array_ptr;
    n : natural;
  end record;
  type t_entry is record
    state : t_state;
  end record;
  type t_entries is array (natural range <>) of t_entry;
  type t_reg is protected
    procedure add(k : natural);
    impure function any_active(idx : natural) return boolean;
    impure function count return natural;
    impure function high_of(idx : natural) return natural;
  end protected;
end package;
package body bf_uvvm_protected_record_access_member_pkg is
  type t_reg is protected body
    variable entries : t_entries(0 to 3);
    variable last : integer := -1;
    procedure add(k : natural) is
    begin
      last := last + 1;
      entries(last).state.activity := new t_activity_array(0 to k - 1);
      entries(last).state.n := k;
      for j in 0 to k - 1 loop
        entries(last).state.activity(j) := INACTIVE;
      end loop;
      entries(last).state.activity(k - 1) := ACTIVE;
    end procedure;
    impure function any_active(idx : natural) return boolean is
    begin
      for i in entries(idx).state.activity'range loop
        if entries(idx).state.activity(i) = ACTIVE then
          return true;
        end if;
      end loop;
      return false;
    end function;
    impure function count return natural is
      variable c : natural := 0;
    begin
      for idx in 0 to last loop
        for sub in entries(idx).state.activity'range loop
          c := c + 1;
        end loop;
      end loop;
      return c;
    end function;
    impure function high_of(idx : natural) return natural is
    begin
      return entries(idx).state.activity'high;
    end function;
  end protected body;
end package body;
use work.bf_uvvm_protected_record_access_member_pkg.all;
entity bf_uvvm_protected_record_access_member is
end entity;
architecture t of bf_uvvm_protected_record_access_member is
  shared variable reg : t_reg;
begin
  process
  begin
    reg.add(2);
    reg.add(3);
    assert reg.any_active(0) and reg.any_active(1)
      report "FAIL active" severity failure;
    assert reg.count = 5
      report "FAIL count " & integer'image(reg.count) severity failure;
    assert reg.high_of(1) = 2
      report "FAIL high " & integer'image(reg.high_of(1)) severity failure;
    report "PASS";
    wait;
  end process;
end architecture;


-- ==== bf_uvvm_protected_self_parameter ====
-- IEEE 1076-2008 5.6.2: only a method (a subprogram declared in the protected
-- type declaration) is barred from access and file parameters; a subprogram
-- declared only in the protected type body may take an access parameter, and
-- a method may take a parameter of a protected type, including its own,
-- whose name is visible from `is` (12.3). Within the body the type's name
-- denotes the protected type: the body declares no second named entity
-- (5.6.1, 5.6.3; 12.3 homographs), so Merge's body conforms to its
-- declaration (4.10). UVVM 2026.10.27 func_cov_pkg (add_cross) and
-- generic_queue_pkg / rand_pkg use both; nvc issue589 is the first.
-- fsim reported FSIM-FE-VHSTD-003 and FSIM-FE-VHDECL-005.
-- nvc 1.23.1 passes. Vivado xsim 2025.2.1 deviates: on an access-free variant
-- it gives 3 for Left.Merge(Right) (Other.Get read from Left, not Right; the
-- LRM gives 3 + 4 = 7), and on this fixture its kernel stops with a fatal
-- error; the LRM values are kept. (The cell is allocated on first use: xsim
-- also does not run an allocator initializer of a protected body variable.)
package bf_uvvm_protected_self_p is
  type Counter is protected
    procedure Add(N : integer);
    procedure Merge(variable Other : inout Counter);
    impure function Get return integer;
  end protected Counter;
end package;

package body bf_uvvm_protected_self_p is
  type Int_Ptr is access integer;
  type Counter is protected body
    variable Value : Int_Ptr;
    procedure Bump(variable Cell : inout Int_Ptr; N : integer) is
    begin
      if Cell = null then
        Cell := new integer'(0);
      end if;
      Cell.all := Cell.all + N;
    end procedure;
    procedure Add(N : integer) is
    begin
      Bump(Value, N);
    end procedure;
    procedure Merge(variable Other : inout Counter) is
    begin
      Bump(Value, Other.Get);
    end procedure;
    impure function Get return integer is
    begin
      if Value = null then
        return 0;
      end if;
      return Value.all;
    end function;
  end protected body Counter;
end package body;

use work.bf_uvvm_protected_self_p.all;
entity bf_uvvm_protected_self_parameter is
end entity;

architecture t of bf_uvvm_protected_self_parameter is
  shared variable Left, Right : Counter;
begin
  process
  begin
    Left.Add(3);
    Right.Add(4);
    Left.Merge(Right);
    assert Left.Get = 7 report "FAIL: merge" severity failure;
    assert Right.Get = 4 report "FAIL: other changed" severity failure;
    Right.Merge(Left);
    assert Right.Get = 11 report "FAIL: reverse merge" severity failure;
    report "PASS";
    wait;
  end process;
end architecture;


-- ==== bf_uvvm_protected_string_private_variable ====
-- A private variable of a protected type may be of a STRING subtype (IEEE
-- 1076-2008 5.6.3): it is initialized from its declaration and read and
-- assigned by the methods, here of a protected type of a generic package
-- instance (4.9). UVVM generic_sb_pkg: variable priv_scope :
-- string(1 to C_LOG_SCOPE_WIDTH) := (1 to 4 => "?_SB", others => NUL) and
-- priv_scope := pad_string(scope, NUL, C_LOG_SCOPE_WIDTH); an aggregate assigned in a
-- method (priv_scope := (others => NUL)) takes the variable's index range (9.3.3.3).
-- nvc 1.23.1 and Vivado xsim 2025.2.1 pass.
package bf_uvvm_psv_generic is
  generic (type t_elem; constant C_W : natural);
  type t_sb is protected
    procedure set_scope(constant scope : in string);
    procedure clear_scope;
    impure function get_scope return string;
  end protected;
end package;
package body bf_uvvm_psv_generic is
  function pad_string(val : string; char : character; width : natural) return string is
    constant C_VAL_NORMALISED : string(1 to val'length) := val;
    variable v_result : string(1 to maximum(1, width));
  begin
    if width = 0 then return "";
    elsif width <= C_VAL_NORMALISED'length then return C_VAL_NORMALISED(1 to width);
    else
      v_result := (others => char);
      v_result(1 to C_VAL_NORMALISED'length) := C_VAL_NORMALISED;
    end if;
    return v_result;
  end function;
  type t_sb is protected body
    variable priv_scope : string(1 to C_W) := (1 to 4 => "?_SB", others => NUL);
    procedure set_scope(constant scope : in string) is
    begin
      priv_scope := pad_string(scope, NUL, C_W);
    end procedure;
    procedure clear_scope is
    begin
      priv_scope := (others => NUL);
    end procedure;
    impure function get_scope return string is
    begin
      return priv_scope;
    end function;
  end protected body;
end package body;
package bf_uvvm_psv_instance is new work.bf_uvvm_psv_generic generic map (t_elem => integer, C_W => 8);
use work.bf_uvvm_psv_instance.all;
entity bf_uvvm_protected_string_private_variable is
end entity;
architecture t of bf_uvvm_protected_string_private_variable is
  shared variable sb : t_sb;
begin
  process
    variable s : string(1 to 8);
  begin
    s := sb.get_scope;
    assert s(1 to 4) = "?_SB" and s(5) = NUL report "FAIL initial" severity failure;
    sb.set_scope("ABC");
    s := sb.get_scope;
    assert s(1 to 3) = "ABC" and s(4) = NUL report "FAIL" severity failure;
    sb.set_scope("ABCDEFGHIJ");
    assert sb.get_scope = "ABCDEFGH" report "FAIL truncated" severity failure;
    sb.clear_scope;
    assert sb.get_scope = (1 to 8 => NUL) report "FAIL cleared" severity failure;
    report "PASS";
    wait;
  end process;
end architecture;


-- ==== bf_uvvm_range_choice_aggregate_relation ====
-- IEEE 1076-2008 9.3.3.3, 9.2.3, 10.6.2.1: an aggregate whose one choice
-- is a range known only when the subprogram runs, `(1 to nn => true)`, has
-- that index range; it is compared with, and assigned to, a variable of
-- run-time bounds. Equality compares the elements by position when the
-- lengths match, and is FALSE when they do not. nvc 1.23.1 PASS; Vivado
-- xsim 2025.2.1 stops with an internal kernel exception.
entity bf_uvvm_range_choice_aggregate_relation is
end entity;

architecture t of bf_uvvm_range_choice_aggregate_relation is
  procedure p(constant n : in natural) is
    variable nn : natural := n;
    variable q : boolean_vector(1 to nn) := (others => true);
    variable s : bit_vector(nn downto 1) := (others => '1');
  begin
    assert q = (1 to nn => true) report "FAIL q" severity failure;
    assert s = (nn downto 1 => '1') report "FAIL s" severity failure;
    assert (1 to nn => true) = q report "FAIL reversed operands" severity failure;
    assert q /= (1 to nn - 1 => true) report "FAIL shorter" severity failure;
    assert s /= (nn - 1 downto 0 => '0') report "FAIL elements" severity failure;
    q := (1 to nn => false);
    assert not q(1) and not q(nn) report "FAIL assigned" severity failure;
    s := (nn + 2 downto 3 => '0');
    assert s = (1 to nn => '0') report "FAIL assigned descending" severity failure;
  end procedure;
begin
  process
  begin
    p(4);
    report "PASS";
    wait;
  end process;
end architecture;
