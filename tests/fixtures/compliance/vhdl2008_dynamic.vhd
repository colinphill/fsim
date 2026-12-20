-- fsim: top=bf_vhdl_constant_call_values top=vhdl_batch59_constant_open_string_array_index(test) top=vhdl_constrained_constant_range_guard_batch59(test) top=vhdl_constrained_string_defaults_batch57(sim) top=d8_construct_label_prefix(test) top=vhdl_batch57_contextual_string_array_direction_20261013(test) top=bf_vhdl_control_character_concatenation(sim) top=bf_vhdl_conversion_of_result_formal_ordering(sim) top=d8_conversion_user_bit_vector_subtype(tb) top=vhdl_declared_true_false_literals_20261127(sim) top=bf_vhdl_default_of_captured_range_subelements(sim) top=bf_vhdl_delayed_weak_values top=m44_delayed_event_sensitivity(test) top=bf_vhdl_descending_index_aggregate_elements(sim) top=bf_vhdl_dynamic_member_element_write(sim) top=m29_dynamic_scalar_attribute_image(test) top=m44_dynamic_concatenation(t) top=m45_dynamic_index_static_prefix(t) top=vhdl_dynamic_slice_attributes_20261126(test) top=vhdl_dynamic_string_defaults_batch57(sim) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- Topic file: 20 self-checking designs, each run as its own top (run_compliance.cmake).

-- ==== bf_vhdl_constant_call_values ====
-- A constant of an unconstrained type takes its index range from the value its default expression
-- gives (IEEE 1076-2008 5.3.2.2), and the expression is evaluated once, when the declaration is
-- elaborated (14.4.2.5): the uses of the constant do not call its function again.
package bf_vhdl_constant_call_values_texts is
  function letters(first : natural) return string;
end package;
package body bf_vhdl_constant_call_values_texts is
  function letters(first : natural) return string is
    variable result : string(first to first + 2) := "xyz";
  begin
    return result;
  end function;
end package body;

use work.bf_vhdl_constant_call_values_texts.all;
entity bf_vhdl_constant_call_values_part is
  generic (given : string := letters(5); first : natural);
  port (text : in string);
end entity;
architecture test of bf_vhdl_constant_call_values_part is
  constant joined : string := given & letters(1);
begin
  process
  begin
    assert given'left = first and given'length = 3 and given = "xyz" report "a generic" severity failure;
    assert given(first) = 'x' and given(first + 2) = 'z' report "an element of a generic" severity failure;
    assert given(first + 1 to first + 2) = "yz" report "a slice of a generic" severity failure;
    assert text'left = 4 and text = "xyz" report "a port" severity failure;
    assert joined = "xyzxyz" and joined'length = 6 report "a concatenation" severity failure;
    wait;
  end process;
end architecture;

use work.bf_vhdl_constant_call_values_texts.all;
entity bf_vhdl_constant_call_values is
end entity;
architecture test of bf_vhdl_constant_call_values is
  type counter is protected
    impure function next_value return integer;
  end protected;
  type counter is protected body
    variable count : integer := 0;
    impure function next_value return integer is
    begin
      count := count + 1;
      return count;
    end function;
  end protected body;
  shared variable calls : counter;

  impure function run_text return string is
  begin
    return "run " & integer'image(calls.next_value);
  end function;
  impure function bits return bit_vector is
    variable result : bit_vector(3 to 2 + calls.next_value) := (others => '1');
  begin
    return result;
  end function;
  function between(l, r : natural) return string is
    variable result : string(l to r) := (others => 'x');
  begin
    return result;
  end function;
  function empty return string is
  begin
    return "";
  end function;

  constant once : string := run_text;
  constant vector : bit_vector := bits;
  constant again : string := run_text;
  constant ranged : string := between(2, 4);
  constant copied : string := ranged;
  constant nothing : string := empty;
  constant text : string := letters(ranged'left + 5);
  signal sized : string(ranged'range);
  signal placed : string(4 to 6) := letters(1);
  alias named : string is text;
  alias renamed : string(1 to 3) is text;

  procedure expect_range(value : string; l, r : integer) is
  begin
    assert value'left = l and value'right = r report "an actual's range" severity failure;
  end procedure;
begin
  first : entity work.bf_vhdl_constant_call_values_part generic map (first => 5) port map (placed);
  second : entity work.bf_vhdl_constant_call_values_part generic map (text, 7) port map (text => placed);

  process
    variable steps : integer := 0;
  begin
    assert once = "run 1" and once = "run 1" report once severity failure;
    assert vector'left = 3 and vector'right = 4 and vector = "11" report "bits" severity failure;
    assert again = "run 3" report again severity failure;
    assert ranged'left = 2 and ranged'right = 4 and ranged'length = 3 report "ranged" severity failure;
    assert ranged(4) = 'x' and ranged = "xxx" report "ranged's value" severity failure;
    assert copied'left = 2 and copied = ranged report "copied" severity failure;
    assert nothing'length = 0 and nothing = "" report "nothing" severity failure;
    assert sized'left = 2 and sized'right = 4 report "sized" severity failure;
    assert text'left = 7 and text(8) = 'y' and text(8 to 9) = "yz" report "text" severity failure;
    assert named'left = 7 and named(9) = 'z' report "named" severity failure;
    assert renamed(2) = 'y' report "renamed" severity failure;
    for i in text'reverse_range loop
      assert text(i) = renamed(i - 6) report "an element" severity failure;
      steps := steps + i;
    end loop;
    assert steps = 24 report "the range" severity failure;
    expect_range(text, 7, 9);
    expect_range(ranged, 2, 4);
    expect_range(text(8 to 9), 8, 9);
    assert calls.next_value = 4 report "the functions ran again" severity failure;
    wait for 1 ns;
    report "PASS";
    wait;
  end process;
end architecture;


-- ==== vhdl_batch59_constant_open_string_array_index ====
entity vhdl_batch59_constant_open_string_array_index is
end entity;

architecture test of vhdl_batch59_constant_open_string_array_index is
    type string_array_t is array (natural range <>) of string;
    constant values : string_array_t(4 downto 3) := (
        4 => "TEST 0",
        3 => "TEST 1"
    );
begin
    check: process is
    begin
        assert values(4) = "TEST 0"
            report "first nested string value or bounds were lost"
            severity failure;
        assert values(3) = "TEST 1"
            report "second nested string value or bounds were lost"
            severity failure;
        report "PASS";
        wait;
    end process;
end architecture;


-- ==== vhdl_constrained_constant_range_guard_batch59 ====
-- Constrained array declarations retain their declared bounds when a constant
-- value is positional; genuinely unconstrained INTEGER-indexed constants
-- still start at INTEGER'LEFT.
entity vhdl_constrained_constant_range_guard_batch59 is
end entity;

architecture test of vhdl_constrained_constant_range_guard_batch59 is
    type fixed_numbers_t is array (1 to 3) of integer;
    type descending_numbers_t is array (4 downto 2) of integer;
    type unconstrained_numbers_t is array (integer range <>) of integer;
    subtype descending_subtype_t is unconstrained_numbers_t(7 downto 5);
    type empty_numbers_t is array (2 to 1) of integer;

    constant fixed_values : fixed_numbers_t := (11, 12, 13);
    constant descending_values : descending_numbers_t := (21, 22, 23);
    constant descending_subtype_values : descending_subtype_t := (24, 25, 26);
    constant empty_values : empty_numbers_t := (others => 0);
    constant inferred_integer_values : unconstrained_numbers_t := (31, 32, 33);
begin
    check : process is
        variable fixed_sum : integer := 0;
        variable descending_sum : integer := 0;
        variable descending_subtype_sum : integer := 0;
        variable fixed_count : natural := 0;
        variable descending_count : natural := 0;
        variable descending_subtype_count : natural := 0;
        variable empty_count : natural := 0;
    begin
        assert fixed_values'left = 1
                and fixed_values'right = 3
                and fixed_values'ascending
                and fixed_values'length = 3
            report "a fixed declared array lost its ascending range"
            severity failure;
        assert descending_values'left = 4
                and descending_values'right = 2
                and not descending_values'ascending
                and descending_values'length = 3
            report "a fixed declared array lost its descending range"
            severity failure;
        assert descending_subtype_values'left = 7
                and descending_subtype_values'right = 5
                and not descending_subtype_values'ascending
                and descending_subtype_values'length = 3
            report "a constrained array subtype lost its descending range"
            severity failure;
        assert empty_values'left = 2
                and empty_values'right = 1
                and empty_values'ascending
                and empty_values'length = 0
            report "a declared null array lost its range or direction"
            severity failure;

        for index in fixed_values'range loop
            fixed_sum := fixed_sum + fixed_values(index);
            fixed_count := fixed_count + 1;
        end loop;
        for index in descending_values'range loop
            descending_sum := descending_sum + descending_values(index);
            descending_count := descending_count + 1;
        end loop;
        for index in descending_subtype_values'range loop
            descending_subtype_sum
                := descending_subtype_sum + descending_subtype_values(index);
            descending_subtype_count := descending_subtype_count + 1;
        end loop;
        for index in empty_values'range loop
            empty_count := empty_count + 1;
        end loop;

        assert fixed_sum = 36 and fixed_count = 3
            report "the fixed declared range drove the wrong loop bounds"
            severity failure;
        assert descending_sum = 66 and descending_count = 3
            report "the descending subtype drove the wrong loop bounds"
            severity failure;
        assert descending_subtype_sum = 75
                and descending_subtype_count = 3
            report "the constrained subtype drove the wrong loop bounds"
            severity failure;
        assert empty_count = 0
            report "a null declared range executed a loop iteration"
            severity failure;
        assert inferred_integer_values'left = integer'left
                and inferred_integer_values'right = integer'left + 2
                and inferred_integer_values'ascending
                and inferred_integer_values(integer'left) = 31
                and inferred_integer_values(integer'left + 2) = 33
            report "an unconstrained INTEGER-indexed constant changed its default bounds"
            severity failure;

        report "PASS";
        wait;
    end process;
end architecture;


-- ==== vhdl_constrained_string_defaults_batch57 ====
-- Fixed STRING objects retain their bounds and default each CHARACTER to NUL.
entity vhdl_constrained_string_defaults_batch57 is
end entity;

architecture sim of vhdl_constrained_string_defaults_batch57 is
  subtype aliased_text_t is string(10 to 12);
  signal aliased_global : aliased_text_t := "XYZ";
begin
  process
    variable ascending_text : string(4 to 6);
    variable descending_text : string(9 downto 7);
    variable null_text : string(1 to 0);
    variable aliased_local : aliased_text_t;
  begin
    assert ascending_text'left = 4 and ascending_text'right = 6
      and ascending_text'length = 3
      and ascending_text(4) = NUL and ascending_text(5) = NUL
      and ascending_text(6) = NUL
      report "FAIL ascending fixed STRING default" severity failure;
    assert descending_text'left = 9 and descending_text'right = 7
      and descending_text'length = 3
      and descending_text(9) = NUL and descending_text(8) = NUL
      and descending_text(7) = NUL
      report "FAIL descending fixed STRING default" severity failure;
    assert null_text'left = 1 and null_text'right = 0
      and null_text'length = 0
      report "FAIL null fixed STRING bounds" severity failure;
    assert aliased_local'left = 10 and aliased_local'right = 12
      and aliased_local'length = 3
      and aliased_local(10) = NUL and aliased_local(12) = NUL
      report "FAIL aliased fixed STRING default" severity failure;
    assert aliased_global(10) = 'X' and aliased_global(11) = 'Y'
      and aliased_global(12) = 'Z'
      report "FAIL aliased global STRING indexing" severity failure;
    aliased_local := aliased_text_t'("abc");
    assert aliased_local(10) = 'a' and aliased_local(11) = 'b'
      and aliased_local(12) = 'c'
      report "FAIL qualified local STRING bytes" severity failure;
    aliased_global <= aliased_text_t'("ABC");
    wait for 0 ns;
    assert aliased_global(10) = 'A' and aliased_global(11) = 'B'
      and aliased_global(12) = 'C'
      report "FAIL qualified signal STRING bytes" severity failure;
    report "PASS";
    wait;
  end process;
end architecture;


-- ==== d8_construct_label_prefix ====
-- IEEE 1076-2019 8.3: an expanded name whose prefix is the label of a
-- process, block or generate statement is allowed within that construct.
entity d8_construct_label_prefix is
end entity;

architecture test of d8_construct_label_prefix is
  signal s : integer := 0;
begin
  P1 : process
    variable v : integer := 1;
  begin
    P1.v := 5;
    s <= P1.v;
    wait for 1 ns;
    assert s = 5 severity failure;
    report "PASS";
    wait;
  end process;

  B1 : block
    constant d : integer := 3;
    signal t : integer := B1.d;
  begin
    process
    begin
      wait for 1 ns;
      assert t = 3 severity failure;
      wait;
    end process;
  end block;

  G1 : if true generate
    constant c : integer := 4;
    signal u : integer := G1.c;
  begin
    process
    begin
      wait for 1 ns;
      assert u = 4 severity failure;
      wait;
    end process;
  end generate;
end architecture;


-- ==== vhdl_batch57_contextual_string_array_direction_20261013 ====
entity vhdl_batch57_contextual_string_array_direction_20261013 is
end entity;

architecture test of vhdl_batch57_contextual_string_array_direction_20261013 is
    type Character_Vector_T is array (natural range <>) of character;
    type Row_T is array (1 to 2) of character;
    type Rows_T is array (1 to 2) of Row_T;
begin
    check: process is
        variable bits : bit_vector(0 to 1);
        variable characters : Character_Vector_T(0 to 1);
        variable one_character : Character_Vector_T(5 to 5);
        variable rows : Rows_T;
    begin
        bits := (0 to 1 => "01");
        characters := (0 to 1 => "AB");
        -- This literal has Row_T, the element type of Rows_T. Its descending
        -- choice repeats one row; it does not supply a Rows_T array segment.
        rows := (2 downto 1 => "CD");
        one_character := (5 to 5 => "Z");
        assert bits(0) = '0' and bits(1) = '1'
            report "BIT_VECTOR literal association lost its element values"
            severity failure;
        assert characters(0) = 'A' and characters(1) = 'B'
            report "user CHARACTER-array literal association lost its values"
            severity failure;
        assert one_character'left = 5 and one_character'right = 5
            and one_character(5) = 'Z'
            report "one-element CHARACTER range lost its context"
            severity failure;
        assert rows(1) = "CD" and rows(2) = "CD"
            report "array-element string literal was not repeated"
            severity failure;

        report "PASS";
        wait;
    end process;
end architecture;


-- ==== bf_vhdl_control_character_concatenation ====
-- A CHARACTER operand of a concatenation is one element of the result
-- (IEEE 1076-2008 9.2.5), a control character too: `character'val(1)`
-- became its image "soh", so a STRING(1 to 3) initialized from three
-- characters failed its length check.
entity bf_vhdl_control_character_concatenation is
end entity;

architecture sim of bf_vhdl_control_character_concatenation is
  function len(s : string) return natural is
  begin
    return s'length;
  end function;
begin
  process
    variable errors : natural := 0;
    variable h3 : string(1 to 3)
      := character'val(65) & character'val(0) & character'val(66);
    variable k : integer := 1;
    variable c : character := character'val(10);
    variable s : string(1 to 4);

    procedure check(what : string; got, want : integer) is
    begin
      if got /= want then
        report what & ": got " & integer'image(got) & ", expected "
          & integer'image(want) severity error;
        errors := errors + 1;
      end if;
    end procedure;
  begin
    check("h3 1", character'pos(h3(1)), 65);
    check("h3 2", character'pos(h3(2)), 0);
    check("h3 3", character'pos(h3(3)), 66);
    check("run-time code length", len(character'val(65) & character'val(k)), 2);
    s := "[" & character'val(k) & c & "]";
    check("s 2", character'pos(s(2)), 1);
    check("s 3", character'pos(s(3)), 10);
    check("s 4", character'pos(s(4)), character'pos(']'));
    s := "a" & character'val(127) & character'val(159) & "b";
    check("del", character'pos(s(2)), 127);
    check("c159", character'pos(s(3)), 159);
    if errors = 0 then
      report "PASS";
    end if;
    wait;
  end process;
end architecture;


-- ==== bf_vhdl_conversion_of_result_formal_ordering ====
-- A conversion (9.3.6) of an unconstrained STRING formal whose actual is a
-- function result, or of a slice of it, is a STRING value with the
-- operand's elements and bounds, also as an operand of an ordering
-- relation (9.2.3).
entity bf_vhdl_conversion_of_result_formal_ordering is
end entity;

architecture sim of bf_vhdl_conversion_of_result_formal_ordering is
  function mk(l, r : integer) return string is
    variable a : string(l to r) := (others => '.');
  begin
    return a;
  end function;
  function id(s : string) return string is
  begin
    return s;
  end function;
  function len(s : string) return integer is
  begin
    return s'length;
  end function;
begin
  process
    type mystr is array (positive range <>) of character;
    variable ok : boolean := true;
    procedure check(tag : string; got, want : boolean) is
    begin
      if got /= want then
        report tag & ": got " & boolean'image(got) severity error;
        ok := false;
      end if;
    end procedure;
    procedure u(tag : string; s : string; x : string) is
      variable sv : string(s'range) := s;
    begin
      check(tag & " whole <", string(s) < "c", true);
      check(tag & " whole >=", string(s) >= "abd", false);
      check(tag & " slice <", string(s(2 to 4)) < "c", true);
      check(tag & " slice > reversed", "c" > string(s(2 to 4)), true);
      check(tag & " range slice <", string(sv(x'range)) < "c", true);
      check(tag & " range slice <= itself", string(sv(x'range)) <= string(sv(x'range)), true);
      check(tag & " range slice < itself", string(sv(x'range)) < string(sv(x'range)), false);
      check(tag & " concatenation <", string(s(2 to 4)) & "" < "bcc", false);
      check(tag & " length", len(string(sv(x'range))) = 3, true);
      check(tag & " other type", mystr(sv(x'range)) = mystr'("bcd"), true);
    end procedure;
    variable va : string(1 to 5) := "abcde";
    variable vx : string(2 to 4);
  begin
    u("results", id("abcde"), mk(2, 4));
    u("variables", va, vx);
    u("first result", id("abcde"), vx);
    u("second result", va, mk(2, 4));
    if ok then
      report "PASS";
    end if;
    wait;
  end process;
end architecture;


-- ==== d8_conversion_user_bit_vector_subtype ====
-- IEEE 1076-2019 9.3.6: a slice of an object of a user subtype of BIT_VECTOR
-- is an array of BIT, closely related to a NUMERIC_BIT UNSIGNED of the same
-- length.
library ieee;
use ieee.numeric_bit.all;

entity d8_conversion_user_bit_vector_subtype is
end entity;

architecture tb of d8_conversion_user_bit_vector_subtype is
    subtype t_vec is bit_vector(33 downto 0);
begin
    process
        variable x : t_vec := (33 downto 32 => "10", others => '0');
        variable n : natural;
    begin
        n := to_integer(unsigned(x(33 downto 32)));
        assert n = 2 severity failure;
        report "PASS";
        wait;
    end process;
end architecture;


-- ==== vhdl_declared_true_false_literals_20261127 ====
-- IEEE 1076-2008 5.2.2.1, 12.3, 12.5: TRUE and FALSE are enumeration
-- literals, not reserved words. The type my_bool declares literals of the
-- same designators, which overload BOOLEAN's; the context type selects one.
-- my_bool's TRUE has position 0 and its FALSE position 1, so s starts at
-- position 0 and s2 at 1, the comparisons and the assignments use my_bool's
-- literals, and BOOLEAN's literals keep their own values (signals used to
-- start at BOOLEAN's positions, 1 and 0, and the comparisons and
-- assignments were rejected). Vivado xsim 2025.2.1 passes every check.
entity vhdl_declared_true_false_literals_20261127 is
end entity;

architecture sim of vhdl_declared_true_false_literals_20261127 is
  type my_bool is (true, false);
  signal s : my_bool := true;
  signal s2 : my_bool := false;
  constant c : my_bool := true;
  signal b : boolean := true;
begin
  process
    variable v : my_bool := false;
  begin
    assert my_bool'pos(s) = 0 and my_bool'pos(s2) = 1
      report "FAIL: signal initial positions " & integer'image(my_bool'pos(s))
        & integer'image(my_bool'pos(s2)) severity failure;
    assert my_bool'pos(c) = 0 and my_bool'pos(v) = 1
      report "FAIL: constant/variable positions " & integer'image(my_bool'pos(c))
        & integer'image(my_bool'pos(v)) severity failure;
    assert b report "FAIL: BOOLEAN initial value" severity failure;
    assert s = true report "FAIL: s = true" severity failure;
    assert not (s2 = true) report "FAIL: s2 = true" severity failure;
    v := true;
    assert my_bool'pos(v) = 0
      report "FAIL: variable assignment " & integer'image(my_bool'pos(v))
      severity failure;
    s2 <= true;
    b <= false;
    wait for 1 ns;
    assert my_bool'pos(s2) = 0
      report "FAIL: signal assignment " & integer'image(my_bool'pos(s2))
      severity failure;
    assert not b report "FAIL: BOOLEAN assignment" severity failure;
    report "PASS";
    wait;
  end process;
end architecture;


-- ==== bf_vhdl_default_of_captured_range_subelements ====
-- An object without an initial value starts at its subtype's leftmost value
-- (IEEE 1076-2008 6.4.2.3), each scalar subelement at its own subtype's:
-- a REAL subtype whose bounds are a generic, a conversion or an expression
-- of them (9.3.6, 6.5.6.2), and records and arrays whose element subtype's
-- range is known only when the enclosing function's declarations are
-- elaborated (14.4.2).
entity bf_vhdl_default_of_captured_range_subelements is
  generic (lo : integer := 3; hi : integer := 8; rg : real := 2.5);
end entity;

architecture sim of bf_vhdl_default_of_captured_range_subelements is
  subtype half is real range real(lo) + 0.5 to real(hi);
  subtype down is real range real(hi) downto real(lo);
  subtype gen is real range rg to 9.0;

  procedure leave(n : integer; r : out half; d : out down) is
  begin
    if n = 1 then r := real(hi); d := real(lo); end if;
  end procedure;

  function composite(a, b : integer) return integer is
    subtype loc is integer range a to b;
    subtype rloc is real range real(b) downto real(a);
    type pair is record
      tag : boolean;
      x : loc;
      y : integer range b downto a;
      r : rloc;
    end record;
    type locs is array (0 to 4) of loc;
    type pairs is array (1 to 3) of pair;
    type reals is array (0 to 2) of rloc;
    variable v : locs;
    variable p : pair;
    variable ps : pairs;
    variable rs : reals;
    variable sum : integer := 0;
  begin
    for i in v'range loop sum := sum + v(i); end loop;
    assert p.tag = false and p.x = a and p.y = b and p.r = real(b)
      report "record default" severity failure;
    for i in ps'range loop
      assert ps(i).x = a and ps(i).y = b and ps(i).r = real(b)
        report "array of records default" severity failure;
    end loop;
    for i in rs'range loop
      assert rs(i) = real(b) report "real array default" severity failure;
    end loop;
    return sum;
  end function;
begin
  process
    variable h : half;
    variable d : down;
    variable g : gen;
    variable r : integer;
  begin
    assert h = 3.5 and d = 8.0 and g = 2.5
      report "REAL locals " & real'image(h) & " " & real'image(d) & " " & real'image(g)
      severity failure;
    h := 7.0; d := 4.0;
    leave(0, h, d);
    assert h = 3.5 and d = 8.0
      report "REAL out formals " & real'image(h) & " " & real'image(d) severity failure;
    r := composite(3, 8);
    assert r = 15 report "composite(3, 8) = " & integer'image(r) severity failure;
    r := composite(-7, -2);
    assert r = -35 report "composite(-7, -2) = " & integer'image(r) severity failure;
    report "PASS";
    wait;
  end process;
end architecture;


-- ==== bf_vhdl_delayed_weak_values ====
-- S'DELAYED(T) has the values S had T before, weak ones included ('H', 'L', 'W'), and an event
-- when only the strength changes (IEEE 1076-2008 16.2.4).
library ieee;
use ieee.std_logic_1164.all;
entity bf_vhdl_delayed_weak_values is end entity;
architecture test of bf_vhdl_delayed_weak_values is
  signal wide : std_ulogic_vector(99 downto 0) := (others => '0');
  signal few : std_ulogic_vector(9 downto 0) := (others => '0');
  signal bit_one : std_logic := '0';
  signal wide_later : std_ulogic_vector(99 downto 0);
  signal few_later : std_ulogic_vector(9 downto 0);
  signal one_later : std_logic;
  signal events : natural := 0;
begin
  wide_later <= wide'delayed(2 ns);
  few_later <= few'delayed(2 ns);
  one_later <= bit_one'delayed(2 ns);
  process (one_later) is
  begin
    if now > 2 ns then
      events <= events + 1;
    end if;
  end process;
  process is
    procedure step(value : std_ulogic; total : natural) is
    begin
      wide(80) <= value;
      few(3) <= value;
      bit_one <= value;
      wait for 3 ns;
      assert wide_later(80) = value and few_later(3) = value and one_later = value
        report "delayed " & std_ulogic'image(value) & " is "
          & std_ulogic'image(wide_later(80)) & std_ulogic'image(few_later(3))
          & std_ulogic'image(one_later) severity error;
      assert events = total report "events " & integer'image(events) severity error;
    end procedure;
  begin
    wait for 3 ns;
    step('1', 1);
    step('H', 2);
    step('W', 3);
    step('L', 4);
    step('0', 5);
    step('-', 6);
    report "PASS";
    wait;
  end process;
end architecture;


-- ==== m44_delayed_event_sensitivity ====
-- S'DELAYED(T) is an implicit signal (IEEE 1076-2008 16.2.3): a wait on it,
-- or a wait until a condition naming it, has the implicit signal in its
-- sensitivity set, not S (10.2, 11.3), so it resumes in the cycle the
-- implicit signal is updated, one delta after S for T = 0 ns, where
-- S'DELAYED(0 ns)'EVENT is TRUE and S'DELAYED(0 ns) = S (14.7.3.1). The
-- values were checked on Vivado xsim 2025.2.1.
entity m44_delayed_event_sensitivity is
end entity;

architecture test of m44_delayed_event_sensitivity is
  signal clk : natural := 0;
  signal until_ticks, on_ticks, on_events : natural := 0;
begin
  clk <= clk + 1 after 1 ns when clk < 4;

  waits_until : process
  begin
    wait until clk'delayed(0 ns)'event;
    assert clk'delayed(0 ns) = clk
      report "delayed differs at the event of the delayed signal" severity error;
    until_ticks <= until_ticks + 1;
  end process;

  waits_on : process
  begin
    wait on clk'delayed(0 ns);
    assert clk'delayed(0 ns) = clk
      report "delayed differs after a wait on it" severity error;
    on_ticks <= on_ticks + 1;
    if clk'delayed(0 ns)'event then
      on_events <= on_events + 1;
    end if;
  end process;

  check : process
  begin
    wait for 10 ns;
    assert until_ticks = 4
      report "until ticks " & integer'image(until_ticks) severity error;
    assert on_ticks = 4
      report "on ticks " & integer'image(on_ticks) severity error;
    assert on_events = 4
      report "on events " & integer'image(on_events) severity error;
    report "PASS";
    wait;
  end process;
end architecture;


-- ==== bf_vhdl_descending_index_aggregate_elements ====
-- IEEE 1076-2008 9.3.3.3: a choice of a named array aggregate names the
-- element at that index, also when the array type's index subtype is
-- descending, and whatever the context constrains.
entity bf_vhdl_descending_index_aggregate_elements is
end entity;

architecture sim of bf_vhdl_descending_index_aggregate_elements is
  subtype down8 is integer range 7 downto 0;
  type dvec is array (down8 range <>) of character;
  subtype dv4 is dvec(3 downto 0);
  subtype uv4 is dvec(0 to 3);
  type col is (red, orange, yellow, green, blue);
  subtype dcol is col range blue downto red;
  type cvec is array (dcol range <>) of integer;
  subtype cv3 is cvec(green downto orange);
  type cfix is array (dcol range green downto orange) of integer;
  type full is array (dcol) of integer;
  type grid is array (down8 range <>, dcol range <>) of integer;
  subtype g22 is grid(1 downto 0, orange downto red);
  type rec is record v : dv4; n : integer; end record;

  constant kd : dv4 := (0 => 'a', 1 => 'b', 2 => 'c', 3 => 'd');
  constant ku : uv4 := (0 => 'a', 1 => 'b', 2 => 'c', 3 => 'd');
  constant kf : dvec := (0 => 'a', 1 => 'b', 2 => 'c', 3 => 'd');
  constant ks : dvec := (5 => 'f', 3 => 'd', 4 => 'e');
  constant kr : dvec := (2 to 3 => 'x', 1 => 'y', 0 => 'z');
  constant kc : cv3 := (orange => 1, yellow => 2, green => 3);
  constant ko : cvec := (orange => 1, yellow => 2, green => 3);
  constant kx : cfix := (orange => 1, yellow => 2, green => 3);
  constant kl : full := (red => 0, orange => 1, yellow => 2, green => 3, blue => 4);
  constant krec : rec := (v => (0 => 'a', 1 => 'b', 2 => 'c', 3 => 'd'), n => 1);
  signal s : dv4 := (0 => 'a', 1 => 'b', 2 => 'c', 3 => 'd');

  -- Each element with its index: the range's direction is not in it.
  function t(x : dvec) return string is
    variable r : string(1 to 2 * x'length);
    variable k : positive := 1;
  begin
    for i in 0 to 7 loop
      if (x'ascending and i >= x'left and i <= x'right)
        or (not x'ascending and i <= x'left and i >= x'right) then
        r(k) := character'val(character'pos('0') + i);
        r(k + 1) := x(i);
        k := k + 2;
      end if;
    end loop;
    return r;
  end function;

  function f return dvec is
  begin
    return (0 => 'a', 1 => 'b', 2 => 'c', 3 => 'd');
  end function;

  procedure check(what, got, want : string) is
  begin
    assert got = want report what & ": " & got & ", not " & want severity failure;
  end procedure;
begin
  process
    constant all4 : string := "0a1b2c3d";
    variable d : dv4;
    variable u : uv4;
    variable c : cv3;
    variable g : g22;
    variable r : rec;
  begin
    check("constant", t(kd), all4);
    check("ascending constant", t(ku), all4);
    check("unconstrained constant", t(kf), all4);
    check("its left", integer'image(kf'left) & integer'image(kf'right), "30");
    check("mixed order", t(ks), "3d4e5f");
    check("range choice", t(kr), "0z1y2x3x");
    check("signal", t(s), all4);
    check("record constant", t(krec.v), all4);
    d := (0 => 'a', 1 => 'b', 2 => 'c', 3 => 'd');
    check("variable", t(d), all4);
    d := (3 => 'd', 1 => 'b', 2 => 'c', 0 => 'a');
    check("variable, mixed order", t(d), all4);
    d := (0 => 'a', others => 'o');
    check("others", t(d), "0a1o2o3o");
    d := dvec'(0 => 'a', 1 => 'b', 2 => 'c', 3 => 'd');
    check("qualified", t(d), all4);
    d := f;
    check("function result", t(d), all4);
    u := (0 => 'a', 1 => 'b', 2 => 'c', 3 => 'd');
    check("formal", t((0 => 'a', 1 => 'b', 2 => 'c', 3 => 'd')), all4);
    check("formal 'left of a function", integer'image(f'length), "4");
    r := (v => (0 => 'a', 1 => 'b', 2 => 'c', 3 => 'd'), n => 2);
    check("record variable", t(r.v), all4);
    d := (others => '-');
    d(2 downto 1) := (1 => 'p', 2 => 'q');
    check("slice target", t(d), "0-1p2q3-");
    c := (orange => 1, yellow => 2, green => 3);
    assert c(orange) = 1 and c(yellow) = 2 and c(green) = 3 report "enumeration variable" severity failure;
    assert kc(orange) = 1 and kc(green) = 3 report "enumeration constant" severity failure;
    assert ko(orange) = 1 and ko(green) = 3 and ko'left = green report "open enumeration constant" severity failure;
    assert kx(orange) = 1 and kx(green) = 3 report "constrained array type" severity failure;
    assert kl(red) = 0 and kl(orange) = 1 and kl(blue) = 4 report "whole index subtype" severity failure;
    g := (0 => (red => 1, orange => 2), 1 => (red => 11, orange => 12));
    assert g(0, red) = 1 and g(0, orange) = 2 and g(1, red) = 11 and g(1, orange) = 12
      report "two dimensions" severity failure;
    s <= (0 => 'p', 1 => 'q', 2 => 'r', 3 => 's');
    wait for 1 ns;
    check("signal assignment", t(s), "0p1q2r3s");
    report "PASS";
    wait;
  end process;
end architecture;


-- ==== bf_vhdl_dynamic_member_element_write ====
-- IEEE 1076-2008 8.4, 10.5.2.1, 10.6.2.1: an indexed name of a record
-- element of an array element, both indices known only at run time
-- (`rs(k).v(j + 1)`), denotes that one element of the field: a variable and
-- a signal assignment write it and leave the rest of the field.
library ieee;
use ieee.std_logic_1164.all;

entity bf_vhdl_dynamic_member_element_write is
end entity;

architecture sim of bf_vhdl_dynamic_member_element_write is
  type rec is record
    a : integer;
    v : std_logic_vector(9 downto 0);
  end record;
  type rarr is array (natural range <>) of rec;
  signal ss : rarr(3 to 12) := (others => (0, "0000000000"));
begin
  process
    variable rs : rarr(3 to 12) := (others => (0, "0000000001"));
    variable j : integer := 1;
    variable k : integer := 6;
  begin
    rs(k).v(j + 1) := '1';
    rs(3 + j + 3).v(2) := '1';
    rs(3 + j + 4).v(j + 1) := '1';
    rs(9).v(j + 1) := '1';
    assert rs(6).v = "0000000101" and rs(7).v = "0000000101"
      and rs(8).v = "0000000101" and rs(9).v = "0000000101"
      and rs(10).v = "0000000001"
      report "variable: " & to_string(rs(6).v) & " " & to_string(rs(8).v) severity failure;
    ss(k).v(j + 1) <= '1';
    ss(k + 1).v(j + 3) <= '1';
    wait for 1 ns;
    assert ss(6).v = "0000000100" and ss(7).v = "0000010000" and ss(8).v = "0000000000"
      report "signal: " & to_string(ss(6).v) & " " & to_string(ss(7).v) severity failure;
    report "PASS";
    wait;
  end process;
end architecture;


-- ==== m29_dynamic_scalar_attribute_image ====
-- IEEE 1076-2019 5.2.1, 14.4.2.2, 16.2.2: an integer subtype declared with
-- a range of variables has the bounds the elaboration of its declaration
-- computes. 'LOW, 'HIGH, 'LEFT and 'RIGHT of it, and 'POS of such a value,
-- are INTEGER values like any other: operands of INTEGER'IMAGE, of the
-- subtype's own 'IMAGE, of TO_STRING, of an arithmetic operator and of a
-- conversion to INTEGER. Values verified on Vivado xsim 2025.2.1.
entity m29_dynamic_scalar_attribute_image is
end entity;

architecture test of m29_dynamic_scalar_attribute_image is
begin
    process
        variable lo : integer := 5;
        variable hi : integer := 9;
        subtype ds is integer range lo to hi;
        subtype dd is integer range hi downto lo;
    begin
        report "ds'low=" & integer'image(ds'low) & " ds'high=" & integer'image(ds'high)
            & " dd'low=" & integer'image(dd'low) & " dd'left=" & integer'image(dd'left)
            & " dd'right=" & integer'image(dd'right);
        assert integer'image(ds'low) = "5" report "ds'low" severity failure;
        assert integer'image(ds'high) = "9" report "ds'high" severity failure;
        assert integer'image(dd'low) = "5" report "dd'low" severity failure;
        assert integer'image(dd'left) = "9" report "dd'left" severity failure;
        assert integer'image(dd'right) = "5" report "dd'right" severity failure;
        assert ds'image(ds'low) = "5" report "ds'image" severity failure;
        assert to_string(ds'high) = "9" report "to_string" severity failure;
        assert integer'image(ds'low + 0) = "5" report "ds'low + 0" severity failure;
        assert integer'image(integer(ds'high)) = "9" report "integer(ds'high)" severity failure;
        assert integer'image(ds'pos(ds'high)) = "9" report "ds'pos" severity failure;
        report "PASS";
        wait;
    end process;
end architecture;


-- ==== m44_dynamic_concatenation ====
-- IEEE 1076-2008 8.5 and 9.2.5: slices whose bounds are known only at run
-- time of objects of static length, concatenated into a value of the
-- objects' length (F-K-V142 R4d): the bound from a loop parameter, a
-- subprogram argument and the length of a STRING argument; ascending and
-- descending prefixes, null slices at either end, assignment and equality.
-- Confirmed on Vivado xsim 2025.2.1.
library ieee;
use ieee.std_logic_1164.all;

entity m44_dynamic_concatenation is
end entity m44_dynamic_concatenation;

architecture t of m44_dynamic_concatenation is
  constant x : bit_vector(0 to 3) := "1101";
begin
  process
    variable failures : natural := 0;

    procedure check(name : string; got, expected : bit_vector) is
    begin
      if got /= expected then
        report name & " = " & to_string(got) & ", expected "
          & to_string(expected) severity error;
        failures := failures + 1;
      end if;
    end procedure;

    procedure check(name : string; got, expected : std_logic_vector) is
    begin
      if got /= expected then
        report name & " = " & to_string(got) & ", expected "
          & to_string(expected) severity error;
        failures := failures + 1;
      end if;
    end procedure;

    -- Rotation by an argument.
    procedure rotate(n : natural; expected : bit_vector) is
      variable y : bit_vector(0 to 3);
    begin
      y := x(n to 3) & x(0 to n - 1);
      check("rotate " & integer'image(n), y, expected);
    end procedure;

    -- Rotation by the length of a STRING argument, of a descending
    -- STD_LOGIC_VECTOR.
    procedure rotate_string(s : string; expected, left : std_logic_vector) is
      variable v : std_logic_vector(7 downto 0) := "1011001X";
      variable z : std_logic_vector(7 downto 0);
    begin
      z := v(s'length - 1 downto 0) & v(7 downto s'length);
      check("rotate_string " & s, z, expected);
      z := v(7 - s'length downto 0) & v(7 downto 8 - s'length);
      check("rotate_string left " & s, z, left);
    end procedure;
    variable y : bit_vector(0 to 3);
    variable w : bit_vector(0 to 5);
    variable eq : natural := 0;
  begin
    for n in 0 to 4 loop
      y := x(n to 3) & x(0 to n - 1);
      case n is
        when 0 => check("loop 0", y, "1101");
        when 1 => check("loop 1", y, "1011");
        when 2 => check("loop 2", y, "0111");
        when 3 => check("loop 3", y, "1110");
        when others => check("loop 4", y, "1101");
      end case;
      if x(0 to n - 1) & x(n to 3) = x then
        eq := eq + 1;
      end if;
      -- A dynamic slice between static operands.
      w := '0' & x(n to 3) & x(0 to n - 1) & '0';
      check("framed " & integer'image(n), w, '0' & y & '0');
    end loop;
    if eq /= 5 then
      report "equality count " & integer'image(eq) severity error;
      failures := failures + 1;
    end if;
    rotate(0, "1101");
    rotate(2, "0111");
    rotate(4, "1101");
    rotate_string("a", "X1011001", "011001X1");
    rotate_string("abc", "01X10110", "1001X101");
    rotate_string("abcdefg", "011001X1", "X1011001");
    if failures = 0 then
      report "PASS";
    else
      report "FAIL" severity error;
    end if;
    wait;
  end process;
end architecture t;


-- ==== m45_dynamic_index_static_prefix ====
-- IEEE 1076-2008 14.7.2 and 8.1: a signal assignment statement drives the
-- longest static prefix of its target. The target s(3 downto 0)(i), indexed
-- by a signal, has the longest static prefix s(3 downto 0): its process has
-- drivers for those elements only, so another process may drive s(7 downto
-- 4) of an unresolved bit_vector (F-K-V32: no multiple-driver error), and a
-- resolved std_logic_vector resolves each element from the processes that
-- drive it (14.7.3.2): the 'U' defaults of the indexed process do not reach
-- s(7 downto 4). Also an ascending range and a slice of a vector array whose
-- element is selected at run time. Confirmed on Vivado xsim 2025.2.1.
library ieee;
use ieee.std_logic_1164.all;

entity m45_dynamic_index_static_prefix is
end entity m45_dynamic_index_static_prefix;

architecture t of m45_dynamic_index_static_prefix is
  type memory is array (0 to 3) of std_logic_vector(7 downto 0);
  signal b : bit_vector(7 downto 0);
  signal s : std_logic_vector(7 downto 0);
  signal a : bit_vector(0 to 7);
  signal m : memory;
  signal i : integer := 0;
  signal j : integer := 6;
  signal k : integer := 2;
begin
  bit_low : process begin b(3 downto 0)(i) <= '1'; wait; end process;
  bit_high : process begin b(7 downto 4) <= "1010"; wait; end process;
  logic_low : process (i) begin s(3 downto 0)(i) <= '1'; end process;
  logic_high : process begin s(7 downto 4) <= "1010"; wait; end process;
  up_high : process (j) begin a(4 to 7)(j) <= '1'; end process;
  up_low : process begin a(0 to 3) <= "0110"; wait; end process;
  middle : process (k) begin m(1 to 2)(k) <= x"A5"; end process;
  last : process begin m(3) <= x"3C"; wait; end process;
  first : process begin m(0) <= x"0F"; wait; end process;

  check : process
    variable failures : natural := 0;
  begin
    wait for 1 ns;
    if b /= "10100001" then
      report "b = " & to_string(b) & ", expected 10100001" severity error;
      failures := failures + 1;
    end if;
    if s /= "1010UUU1" then
      report "s = " & to_string(s) & ", expected 1010UUU1" severity error;
      failures := failures + 1;
    end if;
    if a /= "01100010" then
      report "a = " & to_string(a) & ", expected 01100010" severity error;
      failures := failures + 1;
    end if;
    if m(0) /= x"0F" or m(1) /= "UUUUUUUU" or m(2) /= x"A5"
      or m(3) /= x"3C" then
      report "m = " & to_string(m(0)) & " " & to_string(m(1)) & " "
        & to_string(m(2)) & " " & to_string(m(3)) severity error;
      failures := failures + 1;
    end if;
    if failures = 0 then
      report "PASS";
    else
      report "FAIL" severity error;
    end if;
    wait;
  end process;
end architecture t;


-- ==== vhdl_dynamic_slice_attributes_20261126 ====
-- IEEE 1076-2008 8.5, 16.2.3: the index range of a slice name is its
-- discrete range, whose bounds may be known only at run time; 'LEFT,
-- 'RIGHT, 'LOW, 'HIGH, 'LENGTH and 'ASCENDING of the slice are computed
-- from its bounds and written direction when the name is evaluated, and a
-- null slice has length 0. Values verified on Vivado xsim 2025.2.1.
entity vhdl_dynamic_slice_attributes_20261126 is
end entity;

architecture test of vhdl_dynamic_slice_attributes_20261126 is
begin
  process
    variable v : bit_vector(0 to 15) := (others => '0');
    variable w : bit_vector(15 downto 0) := (others => '0');
    variable hi : integer := 3;
    variable lo : integer := 1;
    variable n : integer;
  begin
    n := v(0 to hi)'length;
    report "n=" & integer'image(n);
    assert n = 4 report "wrong ascending slice length" severity failure;
    report "len=" & integer'image(v(lo to hi)'length);
    assert v(lo to hi)'length = 3 severity failure;
    report "left=" & integer'image(v(lo to hi)'left)
      & " right=" & integer'image(v(lo to hi)'right)
      & " low=" & integer'image(v(lo to hi)'low)
      & " high=" & integer'image(v(lo to hi)'high);
    assert v(lo to hi)'left = 1 and v(lo to hi)'right = 3 severity failure;
    assert v(lo to hi)'low = 1 and v(lo to hi)'high = 3 severity failure;
    assert v(lo to hi)'ascending severity failure;
    report "dleft=" & integer'image(w(hi downto lo)'left)
      & " dright=" & integer'image(w(hi downto lo)'right)
      & " dlow=" & integer'image(w(hi downto lo)'low)
      & " dhigh=" & integer'image(w(hi downto lo)'high)
      & " dlen=" & integer'image(w(hi downto lo)'length);
    assert w(hi downto lo)'left = 3 and w(hi downto lo)'right = 1
      severity failure;
    assert w(hi downto lo)'low = 1 and w(hi downto lo)'high = 3
      severity failure;
    assert w(hi downto lo)'length = 3 severity failure;
    assert not w(hi downto lo)'ascending severity failure;
    -- A null slice (hi to lo with hi > lo) has length 0.
    report "null=" & integer'image(v(hi to lo)'length)
      & " nleft=" & integer'image(v(hi to lo)'left);
    assert v(hi to lo)'length = 0 and v(hi to lo)'left = 3
      severity failure;
    report "PASS";
    wait;
  end process;
end architecture;


-- ==== vhdl_dynamic_string_defaults_batch57 ====
-- Formal-bound STRING locals preserve their runtime extent and NUL defaults.
use std.textio.all;

entity vhdl_dynamic_string_defaults_batch57 is
end entity;

architecture sim of vhdl_dynamic_string_defaults_batch57 is
  procedure check_ascending(
    right_bound : positive;
    expected_length : natural
  ) is
    variable value : string(2 to right_bound);
  begin
    assert value'length = expected_length
      report "FAIL ascending dynamic STRING extent" severity failure;
    if expected_length = 0 then
      assert value = ""
        report "FAIL ascending dynamic null STRING" severity failure;
    else
      for index in value'range loop
        assert value(index) = NUL
          report "FAIL ascending dynamic STRING element default"
          severity failure;
      end loop;
      assert value(value'left) = NUL
        and value(value'right) = NUL
        report "FAIL ascending dynamic STRING default" severity failure;
    end if;
  end procedure;

  procedure check_descending(
    right_bound : positive;
    expected_length : natural
  ) is
    variable value : string(4 downto right_bound);
  begin
    assert value'length = expected_length
      report "FAIL descending dynamic STRING extent" severity failure;
    if expected_length = 0 then
      assert value = ""
        report "FAIL descending dynamic null STRING" severity failure;
    else
      for index in value'range loop
        assert value(index) = NUL
          report "FAIL descending dynamic STRING element default"
          severity failure;
      end loop;
      assert value(value'left) = NUL
        and value(value'right) = NUL
        report "FAIL descending dynamic STRING default" severity failure;
    end if;
  end procedure;

  procedure check_extreme_null_ranges(
    ascending_left : positive;
    ascending_right : positive;
    descending_left : positive;
    descending_right : positive
  ) is
    variable ascending_value : string(ascending_left to ascending_right);
    variable descending_value : string(descending_left downto descending_right);
  begin
    assert ascending_value'length = 0 and ascending_value = ""
      report "FAIL ascending extreme null STRING" severity failure;
    assert descending_value'length = 0 and descending_value = ""
      report "FAIL descending extreme null STRING" severity failure;
  end procedure;

  procedure check_initialized_ascending(
    right_bound : positive;
    expected_value : string
  ) is
    variable value : string(2 to right_bound) := expected_value;
  begin
    assert value = expected_value
      report "FAIL ascending initialized dynamic STRING" severity failure;
  end procedure;

  procedure check_initialized_descending(
    right_bound : positive;
    expected_value : string
  ) is
    variable value : string(4 downto right_bound) := expected_value;
  begin
    assert value = expected_value
      report "FAIL descending initialized dynamic STRING" severity failure;
  end procedure;

  procedure check_read_after_assignment(
    right_bound : positive;
    source_value : string;
    expected_read : string;
    remaining : string
  ) is
    variable line_value : line;
    variable value : string(2 to right_bound);
    variable good : boolean := false;
  begin
    value := source_value;
    line_value := new string'("abcdef");
    read(line_value, value, good);
    assert good and value = expected_read and line_value.all = remaining
      report "FAIL READ used the wrong constrained STRING length"
      severity failure;
    deallocate(line_value);
  end procedure;
begin
  process
  begin
    check_ascending(4, 3);
    check_ascending(6, 5);
    check_ascending(1, 0);
    check_descending(2, 3);
    check_descending(1, 4);
    check_descending(5, 0);
    check_extreme_null_ranges(
      positive'high, positive'low, positive'low, positive'high);
    check_initialized_ascending(4, "abc");
    check_initialized_ascending(6, "hello");
    check_initialized_ascending(1, "");
    check_initialized_descending(2, "abc");
    check_initialized_descending(1, "wxyz");
    check_initialized_descending(5, "");
    check_read_after_assignment(4, "xyz", "abc", "def");
    check_read_after_assignment(6, "hello", "abcde", "f");
    report "PASS";
    wait;
  end process;
end architecture;
