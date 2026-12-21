-- fsim: top=vhdl_textio_and_element_names(sim) top=vhdl_textio_justify_2008_batch56(sim) top=vhdl_textio_read_overloads_20261013(sim) top=vhdl_textio_sread_2008_batch56(sim) top=vhdl_time_delay_length_ranges_20261126(rtl) top=vhdl_to_string_character_literal_array(sim) top=bf_vhdl_unassigned_out_line_formal_is_null(sim) top=bf_vhdl_unconstrained_alias_runtime_slice_relations(sim) top=bf_vhdl_unconstrained_output_parts top=bf_vhdl_unconstrained_port_record_element_actual(sim) top=bf_vhdl_unconstrained_wide_element_reads(sim) top=vhdl_batch59_unconstrained_integer_time_array_index(test) top=vhdl_unconstrained_constant_custom_index_range_batch58_20261013(test) top=vhdl_unconstrained_constant_custom_index_range_direction_20261013(sim) top=vhdl_unconstrained_function_result_procedure_batch58(sim) top=vhdl_unconstrained_string_object_function_bounds(test) top=bf_vhdl_unexecuted_call_lengths top=bf_vhdl_update_program_results(sim) top=v12_use_attr_extended(t) top=k3_use_instance_subtype std=2008
-- SPDX-License-Identifier: Apache-2.0
-- Topic file: 20 self-checking designs, each run as its own top (run_compliance.cmake).

-- ==== vhdl_textio_and_element_names ====
-- IEEE 1076-2008 16.4: TextIO WRITE of TIME with a unit, REAL with DIGITS,
-- enumeration and vector values, OUTPUT, DEALLOCATE of a LINE and LINE
-- formals of mode inout; 9.3.4: operator symbol function calls; 9.3.5:
-- qualified character literals; 16.2: attributes of indexed and selected
-- names; 14.7.3.2 and 11.3: 'EVENT and sensitivity of a signal element.
use std.textio.all;

entity vhdl_textio_and_element_names is
end entity;

architecture sim of vhdl_textio_and_element_names is
  type color is (red, green, blue);
  type rec is record
    x : bit_vector(1 to 3);
  end record;
  type row is array (1 to 2) of bit_vector(5 downto 2);

  signal vec : bit_vector(1 downto 0);
  signal wakeups : natural := 0;

  procedure tag(variable l : inout line; s : in string) is
  begin
    write(l, s);
  end procedure;
begin
  watch : process (vec(0)) is
  begin
    if now > 0 ns then
      wakeups <= wakeups + 1;
    end if;
  end process;

  drive : process is
  begin
    wait for 1 ns;
    vec <= "10";
    wait for 1 ns;
    vec <= "11";
    wait;
  end process;

  check : process is
    variable l : line;
    variable failures : natural := 0;
    variable r : rec;
    variable m : row;
    variable b : bit;
  begin
    write(l, 5 ns, right, 8, ns);
    if l.all /= "    5 ns" then failures := failures + 1; end if;
    deallocate(l);
    write(l, 1500 ns, left, 0, us);
    if l.all /= "1.5 us" then failures := failures + 1; end if;
    deallocate(l);
    write(l, 2.5, right, 0, 2);
    write(l, color'image(green));
    write(l, bit_vector'("1010"));
    if l.all /= "2.50green1010" then failures := failures + 1; end if;
    deallocate(l);
    tag(l, "ab");
    tag(l, "cd");
    if l.all /= "abcd" then failures := failures + 1; end if;
    deallocate(l);
    if "abs"(-4) /= 4 or not std.standard."<"(1, 2) then
      failures := failures + 1;
    end if;
    b := bit'('1');
    if b /= '1' then failures := failures + 1; end if;
    if r.x'length /= 3 or m(1)'left /= 5 then failures := failures + 1; end if;
    wait on vec;
    if vec(0)'event or not vec(1)'event then failures := failures + 1; end if;
    wait on vec;
    if not vec(0)'event or vec(1)'event then failures := failures + 1; end if;
    wait for 1 ns;
    if wakeups /= 1 then failures := failures + 1; end if;
    write(l, string'("textio "));
    write(l, time'image(1 ns));
    writeline(output, l);
    if failures = 0 then
      report "PASS";
    else
      report "FAIL " & integer'image(failures) severity error;
    end if;
    wait;
  end process;
end architecture;


-- ==== vhdl_textio_justify_2008_batch56 ====
-- IEEE 1076-2008 16.4 JUSTIFY pads strings on the selected side without
-- truncating values whose field width is smaller than their length.
use std.textio.all;

entity vhdl_textio_justify_2008_batch56 is
end entity;

architecture sim of vhdl_textio_justify_2008_batch56 is
begin
  test : process
  begin
    assert justify("hello", right, 7) = "  hello"
      report "RIGHT JUSTIFY did not pad to field width"
      severity failure;
    assert justify("hello", left, 0) = "hello"
      report "zero-width LEFT JUSTIFY changed the string"
      severity failure;
    assert justify("hello", left, 6) = "hello "
      report "LEFT JUSTIFY did not append one space"
      severity failure;
    assert justify("hello", right, 3) = "hello"
      report "JUSTIFY truncated a value wider than the field"
      severity failure;
    assert justify("", left, 3) = "   "
      report "JUSTIFY did not pad an empty string"
      severity failure;
    assert justify("hello") = "hello"
      report "default JUSTIFY parameters changed the value"
      severity failure;
    report "PASS";
    wait;
  end process;
  shadowed_side_test : process
    constant left : side := right;
  begin
    assert std.textio.justify(
               value => "hello", justified => left, field => 7)
        = "  hello"
      report "selected/named JUSTIFY used a local name as the enum literal"
      severity failure;
    wait;
  end process;
end architecture;


-- ==== vhdl_textio_read_overloads_20261013 ====
-- IEEE 1076-2008 16.4: TextIO READ overload behavior.
use std.textio.all;

entity vhdl_textio_read_overloads_20261013 is
end entity;

architecture sim of vhdl_textio_read_overloads_20261013 is
begin
  check : process is
    variable l : line;
    variable good : boolean;
    variable text_value : string(1 to 3);
    variable c : character;
    variable b : bit_vector(1 to 4) := "0000";
    variable boolean_value : boolean;
    variable integer_value : integer;
    variable r : real;
    variable failures : natural := 0;
  begin
    write(l, string'("  abc"));
    read(l, text_value, good);
    if not good or text_value /= "  a" or l.all /= "bc" then
      failures := failures + 1;
    end if;
    deallocate(l);

    write(l, string'(" xyz"));
    read(l, c, good);
    if not good or c /= ' ' or l.all /= "xyz" then
      failures := failures + 1;
    end if;
    deallocate(l);

    write(l, string'("TRUE suffix"));
    read(l, boolean_value, good);
    if not good or not boolean_value or l.all /= " suffix" then
      failures := failures + 1;
    end if;
    deallocate(l);

    write(l, string'("TRUEsuffix"));
    read(l, boolean_value, good);
    if good or l.all /= "" then
      failures := failures + 1;
    end if;
    deallocate(l);

    write(l, string'("  10_01tail"));
    read(l, b, good);
    if not good or b /= "1001" or l.all /= "tail" then
      failures := failures + 1;
    end if;
    deallocate(l);

    b := "0000";
    write(l, string'("1x"));
    read(l, b, good);
    if good or l.all /= "x" then
      failures := failures + 1;
    end if;
    deallocate(l);

    write(l, string'("10"));
    read(l, b, good);
    if good or l.all /= "" then
      failures := failures + 1;
    end if;
    deallocate(l);

    write(l, string'("1994.5E+0 "));
    read(l, r, good);
    if not good or r /= 1994.5 or l.all /= " " then
      failures := failures + 1;
    end if;
    deallocate(l);

    write(l, string'("1.2E-3 suffix"));
    read(l, r, good);
    if not good or abs(r - 0.0012) > 1.0E-15 or l.all /= " suffix" then
      failures := failures + 1;
    end if;
    deallocate(l);

    -- An integer literal is a REAL value without a fraction (nvc textio7).
    write(l, string'("12"));
    read(l, r, good);
    if not good or r /= 12.0 or l.all /= "" then
      failures := failures + 1;
    end if;
    deallocate(l);

    write(l, string'("1.2E+"));
    read(l, r, good);
    if good or l.all /= "" then
      failures := failures + 1;
    end if;
    deallocate(l);

    write(l, string'("ABC"));
    read(l, integer_value, good);
    if good or l.all /= "ABC" then
      failures := failures + 1;
    end if;
    deallocate(l);

    write(l, string'("12__3"));
    read(l, integer_value, good);
    if not good or integer_value /= 12 or l.all /= "__3" then
      failures := failures + 1;
    end if;
    deallocate(l);

    if failures = 0 then
      report "PASS";
    else
      report "FAIL " & integer'image(failures) severity error;
    end if;
    wait;
  end process;
end architecture;


-- ==== vhdl_textio_sread_2008_batch56 ====
-- IEEE 1076-2008 16.4: SREAD skips leading whitespace, leaves a terminating
-- separator unread, and returns the number of characters placed in VALUE.
use std.textio.all;

entity vhdl_textio_sread_2008_batch56 is
end entity;

architecture sim of vhdl_textio_sread_2008_batch56 is
begin
  check : process is
    variable l : line;
    variable value : string(1 to 3);
    variable count : natural := 0;
  begin
    l := new string'("  alphabet beta");
    sread(l, value, count);
    assert count = 3 and value = "alp" and l.all = "habet beta"
      report "SREAD did not skip spaces or stop at VALUE'length"
      severity failure;

    sread(l, value, count);
    assert count = 3 and value = "hab" and l.all = "et beta"
      report "SREAD did not leave the remainder of a long token"
      severity failure;

    sread(l, value, count);
    assert count = 2 and value(1 to 2) = "et" and l.all = " beta"
      report "SREAD consumed the whitespace terminating a token"
      severity failure;

    sread(l, value, count);
    assert count = 3 and value = "bet" and l.all = "a"
      report "SREAD did not skip the preserved leading separator"
      severity failure;

    sread(l, value, count);
    assert count = 1 and value(1) = 'a' and l.all = ""
      report "SREAD did not return a final token at end of LINE"
      severity failure;

    string_read(l, value, count);
    assert count = 0 and l.all = ""
      report "STRING_READ did not return zero on an empty LINE"
      severity failure;
    deallocate(l);

    report "PASS";
    wait;
  end process;
end architecture;


-- ==== vhdl_time_delay_length_ranges_20261126 ====
-- TIME includes negative values and DELAY_LENGTH is the non-negative
-- subtype of TIME (IEEE 1076-2008 16.3); the range of TIME itself is
-- implementation defined (5.2.4.2), so only its sign and order are checked.
-- A design type named TIME keeps its own range (12.3).
package user_time_pkg is
  type time is range 1 to 10;
end package;

use work.user_time_pkg;

entity vhdl_time_delay_length_ranges_20261126 is
end entity;

architecture rtl of vhdl_time_delay_length_ranges_20261126 is
  constant user_low : user_time_pkg.time := user_time_pkg.time'low;
begin
  process
  begin
    -- Compared with -1 fs: comparing TIME'LOW with 0 fs is F-K-V74
    -- (the fold overflows).
    assert time'low < -1 fs
      report "TIME'LOW is not negative" severity failure;
    assert time'high > 1 hr
      report "TIME'HIGH is too small" severity failure;
    assert delay_length'low = 0 fs
      report "DELAY_LENGTH'LOW is not 0 fs" severity failure;
    assert delay_length'high = time'high
      report "DELAY_LENGTH'HIGH differs from TIME'HIGH" severity failure;
    assert integer(user_low) = 1 and integer(user_time_pkg.time'high) = 10
      report "design TIME range wrong" severity failure;
    report "PASS";
    wait;
  end process;
end architecture;


-- ==== vhdl_to_string_character_literal_array ====
-- IEEE 1076-2008 5.3.2.4 and 16.3: in VHDL-2008 TO_STRING is implicitly
-- declared for a one-dimensional array type whose element type is a
-- character type that contains only character literals (BIT_VECTOR), not
-- for STRING (CHARACTER also has identifier literals such as NUL; STANDARD
-- declares no TO_STRING of STRING before 1076-2019). With no other such
-- array type visible, TO_STRING(x"A" & "01") and TO_STRING("0110") have the
-- one interpretation BIT_VECTOR (9.3.2, 12.5). Values confirmed on Vivado
-- xsim 2025.2.1.
entity vhdl_to_string_character_literal_array is
end entity;

architecture sim of vhdl_to_string_character_literal_array is
begin
  process
    variable failures : natural := 0;
  begin
    if to_string(x"A" & "01") /= "101001" then failures := failures + 1; end if;
    if to_string("0110") /= "0110" then failures := failures + 1; end if;
    if failures = 0 then
      report "PASS";
    else
      report "FAIL " & integer'image(failures) severity error;
    end if;
    wait;
  end process;
end architecture;


-- ==== bf_vhdl_unassigned_out_line_formal_is_null ====
-- A formal of an access type is passed by copy (IEEE 1076-2008 4.2.2.1);
-- one of mode out starts at its subtype's leftmost value, null (6.4.2.3),
-- and an unassigned one copies null back (14.6 b) 5)). LINE is such a type
-- like any other access type.
use std.textio.all;

entity bf_vhdl_unassigned_out_line_formal_is_null is
end entity;

architecture sim of bf_vhdl_unassigned_out_line_formal_is_null is
  type int_ptr is access integer;
  procedure give(n : integer; a : out int_ptr; l : out line) is
  begin
    if n = 1 then
      a := new integer'(3);
      l := new string'("hi");
    end if;
  end procedure;

  procedure seen_null(l : out line; was_null : out boolean) is
  begin
    was_null := l = null;
  end procedure;
begin
  process
    variable a : int_ptr;
    variable l : line;
    variable was_null : boolean;
  begin
    give(1, a, l);
    assert a /= null and l /= null and l.all = "hi" report "assigned" severity failure;
    give(0, a, l);
    assert a = null report "unassigned access formal kept its actual" severity failure;
    assert l = null report "unassigned out line kept its actual" severity failure;
    l := new string'("abc");
    seen_null(l, was_null);
    assert was_null report "an out line formal reads its actual inside" severity failure;
    assert l = null report "out line after the call kept its actual" severity failure;
    report "PASS";
    wait;
  end process;
end architecture;
-- nvc 1.x (12-19): keeps each actual (its known deviation from 14.6 b) 5)).


-- ==== bf_vhdl_unconstrained_alias_runtime_slice_relations ====
-- An alias whose subtype indication is unconstrained (or absent) has the
-- aliased object's index range (6.6.2): its slices whose bounds only run
-- time gives compare by their elements (9.2.3).
entity bf_vhdl_unconstrained_alias_runtime_slice_relations is end;
architecture sim of bf_vhdl_unconstrained_alias_runtime_slice_relations is
  constant c3 : bit_vector(1 to 3) := "101";
begin
  process
    variable vb : bit_vector(1 to 8) := "10110100";
    alias au : bit_vector is vb;
    alias an is vb;
    variable k : integer := 1; variable m : integer := 3; variable p : integer := 5; variable q : integer := 7;
  begin
    assert not (au(k to m) = au(p to q)) report "alias slices" severity failure;
    assert au(k to m) = c3 report "alias slice vs constant" severity failure;
    assert not (au(k to m + 5) = "011") report "lengths differ" severity failure;
    assert an(p to q) = "010" report "alias without subtype" severity failure;
    assert au(p to q) < au(k to m) report "ordering" severity failure;
    report "PASS";
    wait;
  end process;
end architecture;


-- ==== bf_vhdl_unconstrained_output_parts ====
-- IEEE 1076-2008 6.5.6.3, 5.3.2.2: an unconstrained out or inout port of a resolved array type takes its bounds from
-- the slice or element associated with it.
library ieee;
use ieee.std_logic_1164.all;

entity bf_vhdl_unconstrained_output_parts_inverter is
  port (i : in std_logic_vector; o : out std_logic_vector; n : out natural);
end entity;

architecture rtl of bf_vhdl_unconstrained_output_parts_inverter is
begin
  o <= not i;
  n <= o'length * 100 + o'left;
end architecture;

library ieee;
use ieee.std_logic_1164.all;

entity bf_vhdl_unconstrained_output_parts_driver is
  port (b : inout std_logic_vector; drive : in std_logic_vector(3 downto 0); seen : out std_logic_vector);
end entity;

architecture rtl of bf_vhdl_unconstrained_output_parts_driver is
begin
  b <= drive;
  seen <= b;
end architecture;

library ieee;
use ieee.std_logic_1164.all;

entity bf_vhdl_unconstrained_output_parts is
end entity;

architecture sim of bf_vhdl_unconstrained_output_parts is
  type words is array (0 to 1) of std_logic_vector(3 downto 0);
  signal x : std_logic_vector(7 downto 0) := x"0F";
  signal y, z : std_logic_vector(7 downto 0);
  signal m, s : words;
  signal n1, n2 : natural;
  signal a, b : std_logic_vector(3 downto 0) := "ZZZZ";
begin
  low : entity work.bf_vhdl_unconstrained_output_parts_inverter
    port map (i => x(5 downto 2), o => y(7 downto 4), n => n1);
  element : entity work.bf_vhdl_unconstrained_output_parts_inverter
    port map (i => x(3 downto 0), o => m(1), n => n2);
  left_driver : entity work.bf_vhdl_unconstrained_output_parts_driver
    port map (b => z(5 downto 2), drive => a, seen => s(0));
  right_driver : entity work.bf_vhdl_unconstrained_output_parts_driver
    port map (b => z(5 downto 2), drive => b, seen => s(1));
  process
  begin
    wait for 1 ns;
    assert y = "1100UUUU" and m(1) = "0000" and m(0) = "UUUU" report "outputs" severity failure;
    assert n1 = 407 and n2 = 403 report "bounds" severity failure;
    x <= x"C3"; a <= "10Z1"; b <= "0ZZ1";
    wait for 1 ns;
    assert y = "1111UUUU" and m(1) = "1100" report "changed outputs" severity failure;
    assert z = "UUX0Z1UU" and s(0) = "X0Z1" and s(1) = "X0Z1" report "resolved" severity failure;
    report "PASS";
    wait;
  end process;
end architecture;


-- ==== bf_vhdl_unconstrained_port_record_element_actual ====
-- An unconstrained array port associated in whole with an element of a
-- record signal takes that element's index ranges (IEEE 1076-2008 6.5.6.3,
-- 6.5.7.1), whether the record's type or an element constraint of the
-- signal's subtype constrains it (5.3.3, 6.3).
library ieee;
use ieee.std_logic_1164.all;

entity bf_vhdl_unconstrained_port_record_element_child is
  port (p : in std_logic_vector; q : out std_logic_vector;
        pl, pr, ql, qr : out integer);
end entity;

architecture sim of bf_vhdl_unconstrained_port_record_element_child is
begin
  q <= p;
  pl <= p'left;
  pr <= p'right;
  ql <= q'left;
  qr <= q'right;
end architecture;

library ieee;
use ieee.std_logic_1164.all;

entity bf_vhdl_unconstrained_port_record_element_actual is
end entity;

architecture sim of bf_vhdl_unconstrained_port_record_element_actual is
  type open_rec is record
    a : std_logic_vector;
    b : std_logic;
    c : std_logic_vector;
  end record;
  type fixed_rec is record
    a : std_logic_vector(5 downto 2);
    c : std_logic_vector(1 to 4);
  end record;
  constant k : integer := 2;
  signal r : open_rec(a(0 to k), c(k downto 0));
  signal f : fixed_rec;
  signal rpl, rpr, rql, rqr, fpl, fpr, fql, fqr : integer;
begin
  r.a <= "011";
  r.b <= '1';
  f.a <= "1100";
  u_open : entity work.bf_vhdl_unconstrained_port_record_element_child
    port map (p => r.a, q => r.c, pl => rpl, pr => rpr, ql => rql, qr => rqr);
  u_fixed : entity work.bf_vhdl_unconstrained_port_record_element_child
    port map (p => f.a, q => f.c, pl => fpl, pr => fpr, ql => fql, qr => fqr);

  process
  begin
    wait for 1 ns;
    assert r.c = "011" report "r.c = " & to_string(r.c) severity failure;
    assert (rpl, rpr, rql, rqr) = integer_vector'(0, 2, 2, 0)
      report "open ranges " & integer'image(rpl) & integer'image(rpr)
        & integer'image(rql) & integer'image(rqr) severity failure;
    assert f.c = "1100" report "f.c = " & to_string(f.c) severity failure;
    assert (fpl, fpr, fql, fqr) = integer_vector'(5, 2, 1, 4)
      report "fixed ranges " & integer'image(fpl) & integer'image(fpr)
        & integer'image(fql) & integer'image(fqr) severity failure;
    report "PASS";
    wait;
  end process;
end architecture;


-- ==== bf_vhdl_unconstrained_wide_element_reads ====
-- Also run alone (top bf_vhdl_unconstrained_wide_element_reads) by a kernel fast-path test in tests/fixtures/vhdl/; its counters
-- are this design's: keep it a top of its own here.
-- IEEE 1076-2008 4.2.2.1, 5.3.2.2, 8.4: a subprogram with an unconstrained
-- array formal reads elements of its actual by index, the formal taking
-- the actual's index range: arrays of 32-bit integers and of records with
-- std_logic fields, of more than 64 elements, ascending and descending,
-- with ranges that do not start at 0. fsim passes such an actual to a copy
-- of the subprogram for its shape as a packed value and reads an element as
-- a part of it (closure audit item 1(b)); the values must be the element
-- reads of the actual.
library ieee;
use ieee.std_logic_1164.all;

package bf_vhdl_unconstrained_wide_element_reads_pkg is
  type int_arr is array (natural range <>) of integer;
  type rec_t is record
    a : integer;
    s : string(1 to 4);
    v : std_logic_vector(15 downto 0);
  end record;
  type rec_arr is array (integer range <>) of rec_t;
  function sum_int(a : int_arr) return integer;
  function pick_int(a : int_arr; i : natural) return integer;
  function sum_rec(a : rec_arr) return integer;
  function pick_rec(a : rec_arr; i : integer) return rec_t;
  function weak_count(a : rec_arr) return natural;
end package;

package body bf_vhdl_unconstrained_wide_element_reads_pkg is
  function sum_int(a : int_arr) return integer is
    variable t : integer := 0;
  begin
    for i in a'range loop
      t := t + a(i) * (i mod 7 + 1);
    end loop;
    return t;
  end function;
  function pick_int(a : int_arr; i : natural) return integer is
  begin
    return a(i);
  end function;
  function sum_rec(a : rec_arr) return integer is
    variable t : integer := 0;
  begin
    for i in a'range loop
      t := t + a(i).a;
    end loop;
    return t;
  end function;
  function pick_rec(a : rec_arr; i : integer) return rec_t is
  begin
    return a(i);
  end function;
  function weak_count(a : rec_arr) return natural is
    variable n : natural := 0;
    variable e : rec_t;
  begin
    for i in a'range loop
      e := a(i);
      if e.v(3) = 'H' or e.v(3) = 'W' then
        n := n + 1;
      end if;
    end loop;
    return n;
  end function;
end package body;

library ieee;
use ieee.std_logic_1164.all;
use work.bf_vhdl_unconstrained_wide_element_reads_pkg.all;

entity bf_vhdl_unconstrained_wide_element_reads is
end entity;

architecture sim of bf_vhdl_unconstrained_wide_element_reads is
begin
  process
    variable ia : int_arr(5 to 204);
    variable ra : rec_arr(100 downto -99);
    variable expect : integer;
    variable e : rec_t;
  begin
    for i in ia'range loop
      ia(i) := i * 3 - 100;
    end loop;
    for i in ra'range loop
      ra(i).a := i;
      ra(i).s := "ab" & character'val(65 + abs i mod 26) & 'z';
      ra(i).v := (others => '0');
      if i mod 3 = 0 then
        ra(i).v(3) := 'H';
      elsif i mod 3 = 1 then
        ra(i).v(3) := 'W';
      end if;
    end loop;
    for k in 1 to 300 loop
      expect := 0;
      for i in ia'range loop
        expect := expect + ia(i) * (i mod 7 + 1);
      end loop;
      assert sum_int(ia) = expect report "sum_int " & integer'image(sum_int(ia)) severity failure;
      assert pick_int(ia, 5) = -85 and pick_int(ia, 204) = 512 and pick_int(ia, 100) = 200
        report "pick_int" severity failure;
      assert sum_rec(ra) = 100 report "sum_rec " & integer'image(sum_rec(ra)) severity failure;
      e := pick_rec(ra, -99);
      assert e.a = -99 and e.s = "abVz" and e.v(3) = 'H' report "pick_rec -99" severity failure;
      e := pick_rec(ra, 100);
      assert e.a = 100 and e.s = "abWz" and e.v(3) = 'W' report "pick_rec 100" severity failure;
      e := pick_rec(ra, 0);
      assert e.a = 0 and e.s = "abAz" and e.v(3) = 'H' report "pick_rec 0" severity failure;
      assert weak_count(ra) = 134 report "weak_count " & integer'image(weak_count(ra)) severity failure;
      ia(5 + k mod 200) := ia(5 + k mod 200) + 1;
      ia(5 + k mod 200) := ia(5 + k mod 200) - 1;
    end loop;
    report "PASS";
    wait;
  end process;
end architecture;


-- ==== vhdl_batch59_unconstrained_integer_time_array_index ====
entity vhdl_batch59_unconstrained_integer_time_array_index is
end entity;

architecture test of vhdl_batch59_unconstrained_integer_time_array_index is
    type integer_array_t is array (integer range <>) of integer;
    type time_array_t is array (integer range <>) of time;
    constant integer_values : integer_array_t := (11, -22, 33);
    constant time_values : time_array_t := (-1 fs, 37582 ns);
begin
    check: process
        variable integer_first : boolean := false;
        variable integer_middle : boolean := false;
        variable integer_last : boolean := false;
        variable time_first : boolean := false;
        variable time_last : boolean := false;
    begin
        for index in integer_values'range loop
            if integer_values(index) = 11 then
                integer_first := true;
            elsif integer_values(index) = -22 then
                integer_middle := true;
            elsif integer_values(index) = 33 then
                integer_last := true;
            end if;
        end loop;
        for index in time_values'range loop
            if time_values(index) = -1 fs then
                time_first := true;
            elsif time_values(index) = 37582 ns then
                time_last := true;
            end if;
        end loop;
        assert integer_first and integer_middle and integer_last
            report "integer constant array selection lost positional values"
            severity failure;
        assert time_first and time_last
            report "TIME constant array selection lost 64-bit positional values"
            severity failure;
        report "PASS";
        wait;
    end process;
end architecture;


-- ==== vhdl_unconstrained_constant_custom_index_range_batch58_20261013 ====
entity vhdl_unconstrained_constant_custom_index_range_batch58_20261013 is
end entity;

architecture test of vhdl_unconstrained_constant_custom_index_range_batch58_20261013 is
    type ascending_index_t is range 0 to 7;
    type descending_index_t is range 7 downto 0;
    type ascending_bits_t is array (ascending_index_t range <>) of bit;
    type descending_bits_t is array (descending_index_t range <>) of bit;
    subtype ascending_bits_full_t is ascending_bits_t(ascending_index_t);
    subtype descending_bits_full_t is descending_bits_t(descending_index_t);

    constant ascending_seed : ascending_bits_full_t := (others => '0');
    constant descending_seed : descending_bits_full_t := (others => '1');
    constant ascending_pattern : ascending_bits_full_t :=
        ('0', '0', '1', '1', '0', '1', '0', '0');
    constant descending_pattern : descending_bits_full_t :=
        ('1', '0', '0', '1', '0', '1', '0', '0');

    constant aggregate_ascending : ascending_bits_t :=
        (ascending_seed(1 to 3), ascending_seed(3 to 4));
    constant aggregate_descending : descending_bits_t :=
        (descending_seed(3 downto 1), descending_seed(4 downto 3));
    constant aggregate_null_left_ascending : ascending_bits_t :=
        (ascending_pattern(2 to 1), ascending_pattern(1 to 2));
    constant aggregate_null_right_ascending : ascending_bits_t :=
        (ascending_pattern(1 to 2), ascending_pattern(2 to 1));
    constant aggregate_null_left_descending : descending_bits_t :=
        (descending_pattern(1 downto 2), descending_pattern(2 downto 1));
    constant aggregate_null_right_descending : descending_bits_t :=
        (descending_pattern(2 downto 1), descending_pattern(1 downto 2));
    constant concat_ascending : ascending_bits_t :=
        ascending_seed(1 to 3) & ascending_seed(3 to 4);
    constant concat_descending : descending_bits_t :=
        descending_seed(3 downto 1) & descending_seed(4 downto 3);

    constant concat_null_left_ascending : ascending_bits_t :=
        ascending_seed(2 to 1) & ascending_seed(1 to 2);
    constant concat_null_left_descending : descending_bits_t :=
        descending_seed(1 downto 2) & descending_seed(2 downto 1);
    constant concat_null_right_ascending : ascending_bits_t :=
        ascending_seed(1 to 2) & ascending_seed(4 to 3);
    constant concat_null_right_descending : descending_bits_t :=
        descending_seed(2 downto 1) & descending_seed(1 downto 2);
    function array_left(value : ascending_bits_t) return ascending_index_t is
    begin
        return value'left;
    end function;
    function array_left(value : descending_bits_t) return descending_index_t is
    begin
        return value'left;
    end function;
    function array_right(value : ascending_bits_t) return ascending_index_t is
    begin
        return value'right;
    end function;
    function array_right(value : descending_bits_t) return descending_index_t is
    begin
        return value'right;
    end function;
begin
    check: process is
        type natural is range 11 to 15;
        type shadowed_index_t is array (natural range <>) of bit;
        constant shadowed_natural_index : shadowed_index_t := ('1', '0');
    begin
        assert shadowed_natural_index'left = 11
                and shadowed_natural_index'right = 12
                and shadowed_natural_index'ascending
            report "a local natural type was mistaken for STD.STANDARD.NATURAL"
            severity failure;
        assert aggregate_ascending'left = 0
                and aggregate_ascending'right = 4
                and aggregate_ascending'ascending
            report "aggregate bounds did not use the ascending index subtype"
            severity failure;
        assert aggregate_descending'left = 7
                and aggregate_descending'right = 3
                and not aggregate_descending'ascending
            report "aggregate bounds did not use the descending index subtype"
            severity failure;
        assert aggregate_null_left_ascending'left = 0
                and aggregate_null_left_ascending'right = 1
                and aggregate_null_left_ascending'ascending
                and array_left(aggregate_null_left_ascending) = 0
                and array_right(aggregate_null_left_ascending) = 1
                and aggregate_null_left_ascending(0) = ascending_pattern(1)
                and aggregate_null_left_ascending(1) = ascending_pattern(2)
            report "a null left ascending segment lost its bounds or values"
            severity failure;
        assert aggregate_null_right_ascending'left = 0
                and aggregate_null_right_ascending'right = 1
                and aggregate_null_right_ascending'ascending
                and array_left(aggregate_null_right_ascending) = 0
                and array_right(aggregate_null_right_ascending) = 1
                and aggregate_null_right_ascending(0) = ascending_pattern(1)
                and aggregate_null_right_ascending(1) = ascending_pattern(2)
            report "a null right ascending segment lost its bounds or values"
            severity failure;
        assert aggregate_null_left_descending'left = 7
                and aggregate_null_left_descending'right = 6
                and not aggregate_null_left_descending'ascending
                and array_left(aggregate_null_left_descending) = 7
                and array_right(aggregate_null_left_descending) = 6
                and aggregate_null_left_descending(7) = descending_pattern(2)
                and aggregate_null_left_descending(6) = descending_pattern(1)
            report "a null left descending segment lost its bounds or values"
            severity failure;
        assert aggregate_null_right_descending'left = 7
                and aggregate_null_right_descending'right = 6
                and not aggregate_null_right_descending'ascending
                and array_left(aggregate_null_right_descending) = 7
                and array_right(aggregate_null_right_descending) = 6
                and aggregate_null_right_descending(7) = descending_pattern(2)
                and aggregate_null_right_descending(6) = descending_pattern(1)
            report "a null right descending segment lost its bounds or values"
            severity failure;
        assert concat_ascending'left = 0
                and concat_ascending'right = 4
                and concat_ascending'ascending
            report "concatenation bounds did not use the ascending index subtype"
            severity failure;
        assert concat_descending'left = 7
                and concat_descending'right = 3
                and not concat_descending'ascending
            report "concatenation bounds did not use the descending index subtype"
            severity failure;
        assert concat_null_left_ascending'left = 0
                and concat_null_left_ascending'right = 1
                and concat_null_left_ascending'ascending
            report "a null left concatenation operand changed ascending bounds"
            severity failure;
        assert concat_null_left_descending'left = 7
                and concat_null_left_descending'right = 6
                and not concat_null_left_descending'ascending
            report "a null left concatenation operand changed descending bounds"
            severity failure;
        assert concat_null_right_ascending'left = 0
                and concat_null_right_ascending'right = 1
                and concat_null_right_ascending'ascending
            report "a null right concatenation operand changed ascending bounds"
            severity failure;
        assert concat_null_right_descending'left = 7
                and concat_null_right_descending'right = 6
                and not concat_null_right_descending'ascending
            report "a null right concatenation operand changed descending bounds"
            severity failure;
        assert array_left(aggregate_ascending) = 0
            and array_right(aggregate_ascending) = 4;
        assert array_left(aggregate_descending) = 7
            and array_right(aggregate_descending) = 3;
        assert array_left(concat_ascending) = 0
            and array_right(concat_ascending) = 4;
        assert array_left(concat_descending) = 7
            and array_right(concat_descending) = 3;
        assert array_left(concat_null_left_ascending) = 0
            and array_right(concat_null_left_ascending) = 1;
        assert array_left(concat_null_left_descending) = 7
            and array_right(concat_null_left_descending) = 6;
        report "PASS";
        wait;
    end process;
end architecture;


-- ==== vhdl_unconstrained_constant_custom_index_range_direction_20261013 ====
entity vhdl_unconstrained_constant_custom_index_range_direction_20261013 is
end entity;

architecture sim of vhdl_unconstrained_constant_custom_index_range_direction_20261013 is
    constant ascending_source : bit_vector(5 to 5) := "1";
    constant descending_source : bit_vector(5 downto 5) := "1";
    type descending_matrix_t is array (0 to 1, 5 downto 5) of bit;
    constant descending_matrix_source : descending_matrix_t :=
        (0 => (5 => '0'), 1 => (5 => '1'));
    subtype ascending_index_t is integer range ascending_source'range;
    subtype descending_index_t is integer range descending_source'range;
    subtype descending_second_index_t is integer range
        descending_matrix_source'range(2);
    subtype descending_type_index_t is integer range
        descending_matrix_t'range(2);
    type ascending_values_t is array (ascending_index_t range <>) of bit;
    type descending_values_t is array (descending_index_t range <>) of bit;
    type descending_second_values_t is array
        (descending_second_index_t range <>) of bit;
    type descending_type_values_t is array
        (descending_type_index_t range <>) of bit;
    type singleton_ascending_index_t is range 5 to 5;
    type singleton_descending_index_t is range 5 downto 5;
    type singleton_ascending_values_t is array
        (singleton_ascending_index_t range <>) of bit;
    type singleton_descending_values_t is array
        (singleton_descending_index_t range <>) of bit;
    constant ascending_value : ascending_values_t := "0";
    constant descending_value : descending_values_t := "1";
    constant descending_second_value : descending_second_values_t := "1";
    constant descending_type_value : descending_type_values_t := "0";
    constant singleton_ascending_value : singleton_ascending_values_t := "0";
    constant singleton_descending_value : singleton_descending_values_t := "1";
begin
    check : process is
    begin
        assert ascending_value'left = 5
            and ascending_value'right = 5
            and ascending_value'ascending
            and ascending_value(5) = '0'
            report "a one-element ascending custom index range lost direction"
            severity failure;
        assert descending_value'left = 5
            and descending_value'right = 5
            and not descending_value'ascending
            and descending_value(5) = '1'
            report "a one-element descending custom index range lost direction"
            severity failure;
        assert descending_second_value'left = 5
                and descending_second_value'right = 5
                and not descending_second_value'ascending
                and descending_second_value(5) = '1'
            report "a dimensioned descending custom index range lost direction"
            severity failure;
        assert descending_type_value'left = 5
                and descending_type_value'right = 5
                and not descending_type_value'ascending
                and descending_type_value(5) = '0'
            report "a dimensioned type-prefix range lost direction"
            severity failure;
        assert singleton_ascending_value'left = 5
                and singleton_ascending_value'right = 5
                and singleton_ascending_value'ascending
                and singleton_ascending_value(5) = '0'
            report "an explicit singleton ascending subtype changed direction"
            severity failure;
        assert singleton_descending_value'left = 5
                and singleton_descending_value'right = 5
                and not singleton_descending_value'ascending
                and singleton_descending_value(5) = '1'
            report "an explicit singleton descending subtype changed direction"
            severity failure;
        report "PASS";
        wait;
    end process;
end architecture;


-- ==== vhdl_unconstrained_function_result_procedure_batch58 ====
-- Keep unconstrained function results as direct actuals to unconstrained
-- procedure formals; no constrained object supplies a result width.
library ieee;
use ieee.std_logic_1164.all;

entity vhdl_unconstrained_function_result_procedure_batch58 is
end entity;

architecture sim of vhdl_unconstrained_function_result_procedure_batch58 is
  function vector_xor_scalar(
    value : std_logic_vector;
    scalar_value : std_logic
  ) return std_logic_vector is
  begin
    return value xor scalar_value;
  end function;

  function scalar_xor_vector(
    scalar_value : std_logic;
    value : std_logic_vector
  ) return std_logic_vector is
  begin
    return scalar_value xor value;
  end function;

  procedure check_result(
    actual : in std_logic_vector;
    expected : in std_logic_vector;
    expected_left : in integer;
    expected_right : in integer;
    case_name : in string
  ) is
  begin
    assert actual'length = expected'length
      report "FAIL " & case_name & " returned wrong length"
      severity failure;
    assert actual'left = expected_left and actual'right = expected_right
      report "FAIL " & case_name & " returned wrong bounds"
      severity failure;
    assert actual'left = expected'left and actual'right = expected'right
      report "FAIL " & case_name & " bounds disagree with expected value"
      severity failure;

    if actual'left = expected'left and actual'right = expected'right then
      for index in expected'range loop
        assert actual(index) = expected(index)
          report "FAIL " & case_name & " returned wrong element"
          severity failure;
      end loop;
    end if;
  end procedure;

  procedure consume_nested(
    actual : in std_logic_vector;
    expected : in std_logic_vector;
    expected_left : in integer;
    expected_right : in integer;
    case_name : in string
  ) is
  begin
    -- Re-pass the unconstrained formal without assigning it to a constrained
    -- intermediate object.
    check_result(actual, expected, expected_left, expected_right, case_name);
  end procedure;

  procedure check_unrelated_width(
    actual : in std_logic_vector;
    unrelated : in std_logic_vector;
    expected : in std_logic_vector
  ) is
  begin
    assert actual'length = 3
      report "FAIL function result was forced to an unrelated width"
      severity failure;
    assert unrelated'length = 5
      report "FAIL unrelated width control is not five elements"
      severity failure;
    assert actual'length /= unrelated'length
      report "FAIL unconstrained function result was coerced to other actual"
      severity failure;
    check_result(actual, expected, 1, 3, "unrelated-width result");
  end procedure;
  procedure check_array_overload(actual : in std_logic_vector) is
  begin
    assert actual'length = 1 and actual'left = 1 and actual'right = 1
      report "FAIL one-element function result lost its array bounds"
      severity failure;
    assert actual(1) = '1' severity failure;
  end procedure;

  procedure check_array_overload(actual : in std_logic) is
  begin
    assert false report "FAIL array result matched scalar overload"
      severity failure;
  end procedure;
begin
  exercise : process
    variable descending_three : std_logic_vector(5 downto 3);
    variable ascending_five : std_logic_vector(2 to 6);
    variable expected_three : std_logic_vector(1 to 3);
    variable expected_five : std_logic_vector(1 to 5);
    variable unrelated_five : std_logic_vector(1 to 5);
    variable scalar_value : std_logic;
    variable single_value : std_logic_vector(9 downto 9);
  begin
    descending_three := "101";
    ascending_five := "10110";
    scalar_value := '1';
    expected_three := "010";
    expected_five := "01001";
    unrelated_five := "00000";

    consume_nested(
      vector_xor_scalar(descending_three, scalar_value),
      expected_three, 1, 3, "descending vector xor scalar");
    consume_nested(
      scalar_xor_vector(scalar_value, descending_three),
      expected_three, 1, 3, "descending scalar xor vector");
    consume_nested(
      vector_xor_scalar(ascending_five, scalar_value),
      expected_five, 1, 5, "ascending vector xor scalar");
    consume_nested(
      scalar_xor_vector(scalar_value, ascending_five),
      expected_five, 1, 5, "ascending scalar xor vector");

    -- Change runtime inputs and verify a three-element result remains three
    -- elements when another unconstrained actual has five elements.
    descending_three := "011";
    scalar_value := '0';
    expected_three := "011";
    check_unrelated_width(
      vector_xor_scalar(descending_three, scalar_value),
      unrelated_five,
      expected_three);

    single_value := "1";
    check_array_overload(vector_xor_scalar(single_value, scalar_value));

    report "PASS" severity note;
    wait;
  end process;
end architecture;


-- ==== vhdl_unconstrained_string_object_function_bounds ====
-- IEEE 1076-2008 6.4.2.2: a constant of the unconstrained subtype STRING
-- takes the index range of its initial value;
-- a function's STRING result has the bounds of the value its return
-- statement gives (10.13), here 5 downto 2, not 1 to its length. 'IMAGE
-- results are indexed from 1 (16.2). Values verified on Vivado xsim
-- 2025.2.1.
entity vhdl_unconstrained_string_object_function_bounds is
end entity;

architecture test of vhdl_unconstrained_string_object_function_bounds is
  function f return string is
    variable r : string(5 downto 2) := "abcd";
  begin
    return r;
  end function;
begin
  process
    constant c : string := f;
    constant d : string := integer'image(42);
  begin
    assert c'left = 5 and c'right = 2 and not c'ascending
      report "c bounds " & integer'image(c'left) & " " & integer'image(c'right)
      severity failure;
    assert c(5) = 'a' and c(2) = 'd' and c = "abcd"
      report "c elements" severity failure;
    for i in c'range loop
      assert c(i) = character'val(character'pos('a') + 5 - i)
        report "c(" & integer'image(i) & ") = " & c(i) severity failure;
    end loop;
    assert d'left = 1 and d'right = 2 and d(1) = '4'
      report "d bounds" severity failure;
    report "PASS";
    wait;
  end process;
end architecture;


-- ==== bf_vhdl_unexecuted_call_lengths ====
-- Calls whose actual's length depends on a generic and does not match the constrained formal's
-- (IEEE 1076-2008 4.2.2.2, 5.3.2.2): the error is the call's execution, so a branch the generic
-- excludes is no error.
library ieee;
use ieee.std_logic_1164.all;
entity bf_vhdl_unexecuted_call_lengths is
  generic (width : positive := 5);
end entity;
architecture test of bf_vhdl_unexecuted_call_lengths is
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
    if width = 8 then
      take(data);
      take(data(width - 1 downto 0));
      give(data);
      total := total + count(data);
      total := total + count(data(width - 1 downto 0));
    else
      total := total + count(whole);
    end if;
    assert total = 8 report integer'image(total) severity error;
    report "PASS";
    wait;
  end process;
end architecture;


-- ==== bf_vhdl_update_program_results ====
-- IEEE 1076-2008 14.7.3.2, 14.7.3.3, 6.5.7.1: the update phase takes a
-- resolution function's result, a port conversion's result and a formal's
-- driving value from the program that computed it, also once its runs have
-- made that program worth compiling (KF-1219-12: two-state code kept the
-- result on its own stack, so signals kept stale values).
library ieee;
use ieee.std_logic_1164.all;

package bf_vhdl_update_program_results_pkg is
  type level is (low, mid, high);
  type levels is array (natural range <>) of level;
  function highest(v : levels) return level;
  subtype resolved_level is highest level;
  function inverted(v : bit_vector) return std_logic_vector;
end package;

package body bf_vhdl_update_program_results_pkg is
  function highest(v : levels) return level is
    variable top : level := low;
  begin
    for i in v'range loop
      if v(i) > top then
        top := v(i);
      end if;
    end loop;
    return top;
  end function;

  function inverted(v : bit_vector) return std_logic_vector is
  begin
    return to_stdlogicvector(not v);
  end function;
end package body;

library ieee;
use ieee.std_logic_1164.all;

entity bf_vhdl_update_program_results_source is
  port (go : in std_logic;
        y : out std_logic_vector(1 downto 0);
        b : out bit_vector(1 downto 0));
end entity;

architecture rtl of bf_vhdl_update_program_results_source is
begin
  y <= "10" when go = '1' else "01";
  b <= "10" when go = '1' else "01";
end architecture;

library ieee;
use ieee.std_logic_1164.all;
use work.bf_vhdl_update_program_results_pkg.all;

entity bf_vhdl_update_program_results is
end entity;

architecture sim of bf_vhdl_update_program_results is
  signal go : std_logic := '0';
  signal r, c : std_logic_vector(3 downto 0);
  signal s : resolved_level := low;
  signal p, q : level := low;
begin
  u : entity work.bf_vhdl_update_program_results_source
    port map (go => go, y => r(1 downto 0), inverted(b) => c(2 downto 1));
  r(1) <= 'Z';
  r(0) <= '1';
  r(3 downto 2) <= "10";
  c(2) <= 'Z';
  c(1) <= 'Z';
  c(3) <= '1';
  c(0) <= '0';
  s <= p;
  s <= q;

  check : process
    variable bad_r, bad_c, bad_s, events : natural := 0;
    variable want : level;
  begin
    wait for 1 ns;
    for i in 1 to 3000 loop
      go <= not go;
      p <= level'val(i mod 3);
      q <= level'val((i / 3) mod 3);
      wait for 0 ns;
      wait for 0 ns;
      if s'event then
        events := events + 1;
      end if;
      want := p;
      if q > p then
        want := q;
      end if;
      if s /= want then
        bad_s := bad_s + 1;
      end if;
      if not r'event or (go = '1' and r /= "101X") or (go = '0' and r /= "1001") then
        bad_r := bad_r + 1;
      end if;
      if not c'event or (go = '1' and c /= "1010") or (go = '0' and c /= "1100") then
        bad_c := bad_c + 1;
      end if;
      wait for 1 ns;
    end loop;
    report "stale element " & integer'image(bad_r) & " conversion " & integer'image(bad_c)
      & " resolution " & integer'image(bad_s) & " events " & integer'image(events);
    assert bad_r = 0 and bad_c = 0 and bad_s = 0 severity failure;
    report "PASS";
    wait;
  end process;
end architecture;


-- ==== be_h6_v12_use_attr_extended ====
-- IEEE 1076-2008 15.4.3, 7.3: extended entity, component, generic and port
-- names through binding and configuration (gate BE H6 LRM-risk probe
-- v12_use_attr_extended; found E1, the linker split extended names at '.'). Vivado xsim
-- 2025.2.1 passes.
-- use clause through an extended package name; attribute specification on an extended name (12.4, 7.2)
package \p.r\ is constant k : integer := 3; end package;
use work.\p.r\.all;
entity v12_use_attr_extended is end entity;
architecture t of v12_use_attr_extended is
  signal \s.t\ : integer := k;
  attribute w : integer;
  attribute w of \s.t\ : signal is 9;
begin
  process begin
    wait for 1 ns;
    if \s.t\ = 3 and \s.t\'w = 9 then report "PASS"; else report "FAIL" severity error; end if;
    wait;
  end process;
end architecture;


-- ==== k3_use_instance_subtype ====
-- IEEE 1076-2019 4.9, 6.3, 12.4: subtype declarations of an architecture
-- constrain subtypes that use clauses make visible: those of a package
-- instance (`L.P.all`) and one of a package (`L.P.X`); each derived range
-- lies within its base subtype's.
package k3_uis_generic_pkg is
  generic (LIMIT : natural);
  subtype level_t is integer range 0 to LIMIT;
  type mode_t is (idle, run, stop);
  subtype busy_mode_t is mode_t range run to stop;
end package;

package k3_uis_pkg is new work.k3_uis_generic_pkg generic map (LIMIT => 9);

package k3_uis_plain_pkg is
  subtype byte_t is integer range 0 to 255;
end package;

use work.k3_uis_pkg.all;
use work.k3_uis_plain_pkg.byte_t;
entity k3_use_instance_subtype is
end entity;

architecture sim of k3_use_instance_subtype is
  subtype low_level_t is level_t range 0 to 4;
  subtype final_mode_t is busy_mode_t range stop to stop;
  subtype nibble_t is byte_t range 0 to 15;
  signal level : low_level_t := 4;
  signal mode : final_mode_t := stop;
  signal nibble : nibble_t := 15;
begin
  check : process
  begin
    assert level_t'high = 9
      report "FAIL: level_t'high is not the instance's LIMIT"
      severity failure;
    assert low_level_t'high = 4 and level = 4
      report "FAIL: low_level_t"
      severity failure;
    assert final_mode_t'low = stop and mode = stop
        and busy_mode_t'low = run
      report "FAIL: final_mode_t"
      severity failure;
    assert nibble_t'high = 15 and byte_t'high = 255 and nibble = 15
      report "FAIL: nibble_t"
      severity failure;
    report "PASS";
    wait;
  end process;
end architecture;
