-- fsim: top=vhdl_string_signal_index_batch56(sim) top=vhdl_string_slice_null_outside_batch57(sim) top=vhdl_string_type_conversion_string(test) top=vhdl_subprogram_forms(sim) top=vhdl_subprogram_instance_signature(sim) top=be_r5_vhdl_subtype_alias_variable_view(a) top=vhdl_subtype_attribute_bounds(sim) top=vhdl_subtype_attribute_value_functions(test) top=tables_cases_and_subtypes(sim) top=bf_vhdl_text_string_elements top=b57_textio_dynamic_field(test) top=b57_textio_dynamic_string_read(sim) top=b57_textio_ho_codecs(sim) top=b57_textio_radix_slices(test) top=bf_textio_read_object_part(test) top=bf_vhdl_textio_read_heap_field(sim) top=bf_vhdl_textio_read_string_slice(sim) top=bf_vhdl_textio_write_control_character(sim) top=d8_textio_line_function(test) top=d8_textio_swrite_concatenation(a) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- Topic file: 20 self-checking designs, each run as its own top (run_compliance.cmake).

-- ==== vhdl_string_signal_index_batch56 ====
-- Packed STRING signals preserve CHARACTER values and declared index direction.
entity vhdl_string_signal_index_batch56 is
end entity;
architecture sim of vhdl_string_signal_index_batch56 is
  signal ascending_value : string(4 to 6) := "A Z";
  signal descending_value : string(9 downto 7) := "Q R";
begin
  process
    variable index_value : integer := 5;
  begin
    assert ascending_value(4) = 'A' and ascending_value(index_value) = ' ' and
           ascending_value(6) = 'Z'
      report "ascending STRING signal index" severity failure;
    index_value := 8;
    assert descending_value(9) = 'Q' and descending_value(index_value) = ' ' and
           descending_value(7) = 'R'
      report "descending STRING signal index" severity failure;
    report "PASS";
    wait;
  end process;
end architecture;


-- ==== vhdl_string_slice_null_outside_batch57 ====
-- A null STRING slice outside the base range selects no bytes, but its
-- right-hand impure function is still evaluated exactly once.
entity vhdl_string_slice_null_outside_batch57 is
end entity;

architecture sim of vhdl_string_slice_null_outside_batch57 is
    type call_counter_t is protected
        procedure increment;
        impure function value return natural;
    end protected;

    type call_counter_t is protected body
        variable calls : natural := 0;

        procedure increment is
        begin
            calls := calls + 1;
        end procedure;

        impure function value return natural is
        begin
            return calls;
        end function;
    end protected body;

    shared variable rhs_calls : call_counter_t;

    impure function empty_rhs return string is
    begin
        rhs_calls.increment;
        return "";
    end function;
begin
    check : process is
        variable text : string(1 to 6) := "ABCDEF";
    begin
        text(9 to 8) := empty_rhs;

        assert rhs_calls.value = 1
            report "empty RHS for an out-of-range null slice was not evaluated once"
            severity failure;
        assert text = "ABCDEF"
            report "out-of-range null STRING slice changed the base value"
            severity failure;
        assert false report "PASS" severity note;
        wait;
    end process;
end architecture;


-- ==== vhdl_string_type_conversion_string ====
-- IEEE 1076-2008 9.3.6: STRING is closely related to itself; a type
-- conversion to the unconstrained STRING of a STRING value is that value,
-- with the operand's bounds, as an assignment source, a report message and
-- an operand. Values verified on Vivado xsim 2025.2.1.
entity vhdl_string_type_conversion_string is
end entity;

architecture test of vhdl_string_type_conversion_string is
begin
  process
    variable cs : string(1 to 1) := "q";
    variable s : string(1 to 1);
    variable n : string(1 to 3) := "abc";
  begin
    s := string(cs);
    assert s = "q" report "s = " & s severity failure;
    report string(n);
    report string(n(1 to 2));
    assert string(n) & "d" = "abcd" severity failure;
    assert string(n(2 to 3)) = "bc" severity failure;
    report "PASS";
    wait;
  end process;
end architecture;


-- ==== vhdl_subprogram_forms ====
-- IEEE 1076-2008: protected type bodies in the same region (5.6.3),
-- parameterless function calls (9.3.4), edge predicates as expressions
-- (16.7), runtime WAIT FOR durations (10.2), and output-port defaults
-- (6.5.6.3) being accepted.
library ieee;
use ieee.std_logic_1164.all;

entity vhdl_subprogram_forms_leaf is
  port (ready : out std_ulogic := '1');
end entity;

architecture rtl of vhdl_subprogram_forms_leaf is
begin
end architecture;

library ieee;
use ieee.std_logic_1164.all;

entity vhdl_subprogram_forms is
end entity;

architecture sim of vhdl_subprogram_forms is
  type counter_t is protected
    procedure increment;
    impure function value return natural;
  end protected;

  type counter_t is protected body
    variable count : natural := 0;
    procedure increment is
    begin
      count := count + 1;
    end procedure;
    impure function value return natural is
    begin
      return count;
    end function;
  end protected body;

  signal clk : std_ulogic := '0';
  signal ready : std_ulogic;
  signal edges, others_seen : natural := 0;
  signal done : boolean := false;
begin
  leaf : entity work.vhdl_subprogram_forms_leaf port map (ready => ready);

  clk <= not clk after 5 ns when not done;

  count_edges : process (clk)
  begin
    if rising_edge(clk) then
      edges <= edges + 1;
    else
      others_seen <= others_seen + 1;
    end if;
  end process;

  stim : process
    variable base : natural := 40;
    variable period : time := 10 ns;
    impure function next_base return natural is
    begin
      base := base + 2;
      return base;
    end function;
    variable failures : natural := 0;
  begin
    if next_base /= 42 or next_base /= 44 then failures := failures + 1; end if;
    wait for period * 3;
    if now /= 30 ns then failures := failures + 1; end if;
    wait until rising_edge(clk);
    if now /= 35 ns or edges /= 3 then failures := failures + 1; end if;
    if failures = 0 then
      report "PASS";
    else
      report "FAIL " & integer'image(failures) severity error;
    end if;
    done <= true;
    wait;
  end process;
end architecture;


-- ==== vhdl_subprogram_instance_signature_20261127 ====
-- IEEE 1076-2019 4.4, 4.5.3: the signature of a subprogram instantiation
-- selects one of several overloaded uninstantiated subprograms the name
-- denotes: the one whose parameter and result base types are those the
-- signature's type marks denote, in order. Values from the LRM (not verified
-- on a commercial simulator: Vivado xsim 2025.2.1 analyzes this source, but
-- its xelab does not simulate generic subprograms, XSIM 43-4187).
library ieee;
use ieee.numeric_std.all;

package templates is
  function scaled generic (factor : integer := 2) parameter (x : integer) return integer;
  function scaled generic (factor : integer := 2) parameter (x : signed) return signed;
  subtype small is integer range 0 to 100;
  function widened generic (extra : integer := 1) parameter (x : integer; y : boolean) return integer;
  function widened generic (extra : integer := 1) parameter (x : integer; y : bit) return integer;
end package;

package body templates is
  function scaled generic (factor : integer := 2) parameter (x : integer) return integer is
  begin
    return x * factor;
  end function;

  function scaled generic (factor : integer := 2) parameter (x : signed) return signed is
  begin
    return resize(x * to_signed(factor, x'length), x'length);
  end function;

  function widened generic (extra : integer := 1) parameter (x : integer; y : boolean) return integer is
  begin
    if y then
      return x + extra;
    end if;
    return x;
  end function;

  function widened generic (extra : integer := 1) parameter (x : integer; y : bit) return integer is
  begin
    return x + 10 * extra;
  end function;
end package body;

library ieee;
use ieee.numeric_std.all;
use work.templates.scaled;
use work.templates.widened;
use work.templates.small;

entity vhdl_subprogram_instance_signature is
end entity;

architecture sim of vhdl_subprogram_instance_signature is
  -- A subtype mark denotes its base type (4.5.3): SMALL selects the
  -- INTEGER profile.
  function scaled_q is new scaled [small return integer] generic map (factor => 4);
  function scaled_s is new scaled [signed return signed] generic map (factor => 3);
  function widened_b is new widened [integer, bit return integer] generic map (extra => 2);
begin
  process
    variable failures : natural := 0;
  begin
    if scaled_q(10) /= 40 then
      report "scaled_q(10) = " & integer'image(scaled_q(10)) severity error;
      failures := failures + 1;
    end if;
    if scaled_s(to_signed(1, 4)) /= to_signed(3, 4) then
      report "scaled_s wrong" severity error;
      failures := failures + 1;
    end if;
    if widened_b(1, '0') /= 21 then
      report "widened_b(1, '0') = " & integer'image(widened_b(1, '0')) severity error;
      failures := failures + 1;
    end if;
    if failures = 0 then
      report "PASS";
    else
      report "FAIL " & integer'image(failures) severity error;
    end if;
    wait;
  end process;
end architecture;


-- ==== be_r5_vhdl_subtype_alias_variable_view ====
-- IEEE 1076-2008 6.6.2: an alias of a variable through a subtype indication
-- has the subtype's index range over the variable's elements, matched by
-- position, and stays a view of the variable: a slice, element or whole
-- write through the alias writes the variable, and a write of the variable
-- is seen through the alias. The variable here is an unconstrained inout
-- formal whose bounds come from a slice actual known only at run time
-- (simprim X_RAMB prcd_write_ram, gate BE R5).
library ieee;
use ieee.std_logic_1164.all;
entity be_r5_vhdl_subtype_alias_variable_view is
end entity;
architecture a of be_r5_vhdl_subtype_alias_variable_view is
  procedure wr (variable m : inout std_logic_vector;
                constant d : in std_logic_vector) is
    alias md : std_logic_vector(m'length - 1 downto 0) is m;
    alias mu : std_logic_vector(0 to m'length - 1) is m;
  begin
    md(1 downto 0) := d;
    assert mu(m'length - 2 to m'length - 1) = d
      report "FAIL ascending view after slice write" severity failure;
    mu(0) := '1';
    assert md(m'length - 1) = '1' and m(m'left) = '1'
      report "FAIL element write through ascending view" severity failure;
    m(m'right) := 'Z';
    assert md(0) = 'Z' and mu(m'length - 1) = 'Z'
      report "FAIL variable write not seen through views" severity failure;
  end procedure;
begin
  process
    variable x : std_logic_vector(7 downto 0) := (others => '0');
    variable y : std_logic_vector(0 to 7) := (others => '0');
    variable k : integer := 2;
  begin
    wr(x(k + 3 downto k), "10");
    assert x = "00101Z00" report "FAIL descending actual: " & to_string(x)
      severity failure;
    wr(y(k to k + 3), "01");
    assert y = "00100Z00" report "FAIL ascending actual: " & to_string(y)
      severity failure;
    report "PASS";
    wait;
  end process;
end architecture;


-- ==== vhdl_subtype_attribute_bounds ====
-- IEEE 1076-2008 16.2.2: O'SUBTYPE is the fully constrained subtype of the
-- object O, a prefix of the attributes of a type or subtype ('HIGH, 'LEFT,
-- 'LENGTH). Expected values from the LRM; not verified on a
-- commercial simulator.
entity vhdl_subtype_attribute_bounds is
end entity;

architecture sim of vhdl_subtype_attribute_bounds is
begin
  process
    variable v : integer range 0 to 7 := 5;
    variable b : bit_vector(3 downto 0);
    variable x : integer;
  begin
    x := v'subtype'high;
    assert x = 7 severity failure;
    assert v'subtype'left = 0 and v'subtype'low = 0 severity failure;
    assert b'subtype'length = 4 and b'subtype'left = 3 severity failure;
    assert integer'image(v'subtype'high) = "7" severity failure;
    report "PASS";
    wait;
  end process;
end architecture;


-- ==== vhdl_subtype_attribute_value_functions ====
-- IEEE 1076-2008 16.2.2: O'SUBTYPE denotes the subtype of the object O, and
-- a value or position function of a subtype (T'IMAGE(X), T'VALUE(X),
-- T'POS(X), T'VAL(X), T'SUCC(X), T'PRED(X), T'LEFTOF(X), T'RIGHTOF(X)) takes
-- its parameter in parentheses after the attribute name: O'SUBTYPE'IMAGE(X)
-- is the image of X, not an element of a string. Expected values from the
-- LRM; also run on Vivado xsim 2025.2.1 (prints PASS).
entity vhdl_subtype_attribute_value_functions is
end entity;

architecture test of vhdl_subtype_attribute_value_functions is
    signal v : integer range 0 to 15 := 7;
    type colour is (red, green, blue);
begin
    process
        variable x : colour := green;
    begin
        wait for 1 ns;
        assert v'subtype'image(v) = "7" severity failure;
        assert v'subtype'image(3) = "3" severity failure;
        assert x'subtype'image(x) = "green" severity failure;
        assert x'subtype'value("blue") = blue severity failure;
        assert x'subtype'pos(x) = 1 severity failure;
        assert x'subtype'val(2) = blue severity failure;
        assert x'subtype'succ(x) = blue severity failure;
        assert x'subtype'pred(x) = red severity failure;
        assert x'subtype'leftof(x) = red severity failure;
        assert x'subtype'rightof(x) = blue severity failure;
        assert v'subtype'high = 15 severity failure;
        report "PASS";
        wait;
    end process;
end architecture;


-- ==== vhdl_tables_cases_and_subtypes ====
-- IEEE 1076-2008 10.9: case choices given by character literals of a BIT
-- selector; 9.3.3: a two-dimensional constant table indexed by character
-- literals; 16.2.3: 'LENGTH, 'LEFT and 'RIGHT of a STRING variable whose
-- bounds come from a subprogram formal; 16.2.2: 'SUBTYPE of an object as
-- a subtype indication.
entity tables_cases_and_subtypes is
end entity;

architecture sim of tables_cases_and_subtypes is
  type bit_table is array (bit, bit) of bit;
  constant and_table : bit_table := (('0', '0'), ('0', '1'));

  function bounds(constant size : in integer) return integer is
    variable result : string(1 to size);
  begin
    return result'length * 100 + result'left * 10 + result'right;
  end function;
begin
  process
    variable sel : bit := '1';
    variable k : integer := 0;
    variable word : bit_vector(3 downto 0) := "1010";
    variable copy : word'subtype;
    variable failures : natural := 0;
  begin
    case sel is
      when '0' => k := 1;
      when '1' => k := 2;
    end case;
    if k /= 2 then
      failures := failures + 1;
    end if;
    if and_table('1', '1') /= '1' or and_table('1', '0') /= '0' then
      failures := failures + 1;
    end if;
    if bounds(3) /= 313 then
      failures := failures + 1;
    end if;
    copy := word;
    if copy'length /= 4 or copy'left /= 3 or copy(3) /= '1' then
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


-- ==== bf_vhdl_text_string_elements ====
-- A STRING held as text as a record or array element: in an aggregate, as the actual of an out or inout
-- formal, and as a READ target (IEEE 1076-2008 4.2.2.2, 8.3, 8.4, 9.3.3.1, 10.6.2.1, 16.4).
library std;
use std.textio.all;
entity bf_vhdl_text_string_elements is end entity;
architecture sim of bf_vhdl_text_string_elements is
  type node is record
    name : string(1 to 6);
    count : natural;
  end record;
  type open_node is record
    name : string;
    count : natural;
  end record;
  type nodes is array (natural range <>) of node;
  -- A null slice selects nothing, wherever its bounds lie (8.5).
  function null_slices(n : natural; s : string) return string is
    variable v : string(1 to s'length) := s;
    variable e : string(1 to 0);
  begin
    v(n to 4) := e;
    v(n to 4) := (others => 'x');
    v(n + 10 to n) := "";
    return v;
  end function;
  -- A string element of an array whose bounds only run time gives.
  function row_fill(n, k : natural) return string is
    variable r : nodes(0 to n + 1) := (others => ("......", 0));
    constant e : string := "ab";
  begin
    r(k).name(1 to n + 1) := (others => 'q');
    r(k).name(9 to n) := (others => 'x');
    r(k).name(n + 4 to 6) := (e'range => 'z');
    return r(0).name & r(1).name & r(2).name;
  end function;
  impure function twice(s : string) return string is
  begin
    return s & s;
  end function;
  procedure fill(variable s : out string; c : character) is
  begin
    s := (s'range => c);
  end procedure;
  procedure swap_ends(variable s : inout string) is
    variable first : character;
  begin
    first := s(s'left);
    s(s'left) := s(s'right);
    s(s'right) := first;
  end procedure;
begin
  process
    variable calls : natural := 0;
    variable v : node;
    variable o : open_node(name(1 to 6));
    variable a : nodes(0 to 2);
    variable i : integer := 123456;
    variable l : line;
    variable c : string(1 to 2) := "xy";
    variable good : boolean;
    procedure runtime_bounds(n : natural) is
      variable r : nodes(0 to n - 1);
      variable rl : line;
    begin
      r(1) := (l.all, 5);
      assert r(1).name = "line12" and r(1).count = 5 severity failure;
      fill(r(0).name, 'q');
      swap_ends(r(1).name);
      assert r(0).name = "qqqqqq" and r(1).name = "2ine1l" severity failure;
      write(rl, string'("window"));
      read(rl, r(0).name);
      assert r(0).name = "window" and r(1).count = 5 severity failure;
    end procedure;
    impure function next_index return natural is
    begin
      calls := calls + 1;
      return calls;
    end function;
  begin
    write(l, string'("line12"));
    v := (integer'image(i), 1);
    assert v.name = "123456" and v.count = 1 severity failure;
    v := (to_string(i + 1), 2);
    assert v.name = "123457" severity failure;
    v := (l.all, 3);
    assert v.name = "line12" and v = (l.all, 3) and v /= (l.all, 4) severity failure;
    v := (c & l(1 to 4), 4);
    assert v.name = "xyline" severity failure;
    v := (twice(c) & c, 5);
    assert v.name = "xyxyxy" severity failure;
    v := (justify(c, right, 6), 6);
    assert v.name = "    xy" severity failure;
    v := (count => 7, name => justify(justified => left, value => c, field => 6));
    assert v.name = "xy    " and v.count = 7 severity failure;
    o := (justify(string'("top"), left, 6), 8);
    assert o = (justify(string'("top"), left, 6), 8) and o.name = "top   " severity failure;
    a := ((l.all, 1), (twice("abc"), 2), ("pqrstu", 3));
    assert a(0).name = "line12" and a(1).name = "abcabc" and a(2).name = "pqrstu" severity failure;
    fill(a(next_index).name, 'z');
    assert calls = 1 and a(1).name = "zzzzzz" and a(1).count = 2 and a(2).name = "pqrstu" severity failure;
    swap_ends(a(next_index).name);
    assert calls = 2 and a(2).name = "uqrstp" and a(2).count = 3 severity failure;
    fill(v.name, 'w');
    assert v.name = "wwwwww" and v.count = 7 severity failure;
    runtime_bounds(2);
    deallocate(l);
    write(l, string'("first.second"));
    read(l, v.name);
    assert v.name = "first." and v.count = 7 severity failure;
    read(l, a(0).name, good);
    assert good and a(0).name = "second" and a(0).count = 1 severity failure;
    read(l, a(1).name, good);
    assert not good and a(1).count = 2 and a(0).name = "second" severity failure;
    -- OTHERS takes the length of a slice with run-time bounds (9.3.3.3).
    v := ("abcdef", 9);
    v.name(v.count - 7 to 4) := (others => 'q');
    assert v.name = "aqqqef" and v.count = 9 severity failure;
    v.name(v.count to 4) := (others => 'x');
    assert v.name = "aqqqef" severity failure;
    a(v.count - 8).name(v.count - 8 to 2) := (others => v.name(6));
    assert a(1).name = "ffzzzz" and a(1).count = 2 and a(0).name = "second"
      report a(1).name severity failure;
    assert null_slices(5, "abcdef") = "abcdef" and null_slices(9, "abcdef") = "abcdef"
      report null_slices(9, "abcdef") severity failure;
    c(v.count to 1) := (others => 'x');
    assert c = "xy" report c severity failure;
    deallocate(l);
    write(l, string'("line"));
    l(v.count to 2) := (others => 'x');
    assert l.all = "line" report l.all severity failure;
    assert row_fill(1, 1) = "......qq..zz......" report row_fill(1, 1) severity failure;
    report "PASS";
    wait;
  end process;
end architecture;


-- ==== b57_textio_dynamic_field ====
library std;
use std.textio.all;

entity b57_textio_dynamic_field is
end entity;

architecture test of b57_textio_dynamic_field is
begin
    process is
        variable l : line;
        variable width : natural := 0;
    begin
        -- Keep the existing static-width operation as a control.
        write(l, string'("xy"), right, 4);
        assert l.all = "  xy"
            report "static TextIO string field changed" severity error;
        deallocate(l);

        width := 0;
        write(l, string'("xy"), right, width);
        assert l.all = "xy"
            report "dynamic zero-width string field is wrong" severity error;
        deallocate(l);

        width := 4;
        write(l, string'("xy"), right, width);
        assert l.all = "  xy"
            report "dynamic right-justified string field is wrong" severity error;
        deallocate(l);

        write(l, string'("xy"), left, width);
        assert l.all = "xy  "
            report "dynamic left-justified string field is wrong" severity error;
        deallocate(l);

        write(l, bit'('1'), right, width);
        assert l.all = "   1"
            report "dynamic BIT field is wrong" severity error;
        deallocate(l);

        write(l, bit_vector'("101"), right, width);
        assert l.all = " 101"
            report "dynamic BIT_VECTOR field is wrong" severity error;
        deallocate(l);

        write(l, integer'(23), right, width);
        assert l.all = "  23"
            report "dynamic INTEGER field is wrong" severity error;
        deallocate(l);

        width := 6;
        write(l, boolean'(true), left, width);
        assert l.all = "true  "
            report "dynamic BOOLEAN field is wrong" severity error;
        deallocate(l);

        width := 8;
        write(l, time'(1 ns), right, width);
        assert l.all = "    1 ns"
            report "dynamic TIME field is wrong" severity error;
        deallocate(l);

        report "PASS" severity note;
        wait;
    end process;
end architecture;


-- ==== b57_textio_dynamic_string_read ====
-- IEEE 1076-2008 16.4: READ into dynamically constrained and null STRINGs.
use std.textio.all;

entity b57_textio_dynamic_string_read is
end entity;

architecture sim of b57_textio_dynamic_string_read is
begin
  check : process is
    procedure check_length(
      size_value : natural;
      expected : string;
      remaining : string) is
      variable l : line;
      variable value : string(1 to size_value);
      variable good : boolean := false;
    begin
      l := new string'("abcdef");
      read(l, value, good);
      assert good
        report "READ rejected a STRING target with a run-time bound"
        severity failure;
      assert value = expected
        report "READ did not assign exactly the constrained characters"
        severity failure;
      assert l.all = remaining
        report "READ consumed characters beyond the target bound"
        severity failure;
      deallocate(l);
    end procedure;
    procedure check_short_read(size_value : natural) is
      variable l : line;
      variable value : string(1 to size_value);
      variable good : boolean := true;
    begin
      l := new string'("ab");
      read(l, value, good);
      assert not good
        report "READ accepted a LINE shorter than the dynamic target"
        severity failure;
      assert l.all = ""
        report "failed short READ did not consume its accepted prefix"
        severity failure;
      deallocate(l);
    end procedure;
    variable requested_length : natural := 0;
  begin
    requested_length := 3;
    check_length(requested_length, "abc", "def");
    requested_length := 6;
    check_length(requested_length, "abcdef", "");
    requested_length := 0;
    check_length(requested_length, "", "abcdef");
    requested_length := 3;
    check_short_read(requested_length);
    report "PASS";
    wait;
  end process;
end architecture;


-- ==== b57_textio_ho_codecs ====
-- IEEE 1076-2008 16.4: HREAD/OREAD consume valid radix prefixes even when
-- GOOD is false; an invalid next character remains on LINE.
use std.textio.all;

entity b57_textio_ho_codecs is
end entity;

architecture sim of b57_textio_ho_codecs is
begin
  check : process is
    variable l : line;
    variable good : boolean;
    variable bv4 : bit_vector(3 downto 0);
    variable bv6 : bit_vector(5 downto 0);
    variable bv8 : bit_vector(7 downto 0);
    variable bv11 : bit_vector(10 downto 0);
    variable bv13 : bit_vector(12 downto 0);
    variable bv16 : bit_vector(15 downto 0);
    variable failures : natural := 0;
  begin
    write(l, string'("0ABC"));
    hread(l, bv13, good);
    if not good or bv13 /= "0101010111100" or l.all /= "" then
      failures := failures + 1;
    end if;
    deallocate(l);

    write(l, string'("821"));
    hread(l, bv11, good);
    if good or l.all /= "" then
      failures := failures + 1;
    end if;
    deallocate(l);

    write(l, string'("A"));
    hread(l, bv8, good);
    if good or l.all /= "" then
      failures := failures + 1;
    end if;
    deallocate(l);

    write(l, string'("12_34tail"));
    hread(l, bv16, good);
    if not good or bv16 /= X"1234" or l.all /= "tail" then
      failures := failures + 1;
    end if;
    deallocate(l);

    write(l, string'("a"));
    hex_read(l, bv4, good);
    if not good or bv4 /= "1010" or l.all /= "" then
      failures := failures + 1;
    end if;
    deallocate(l);

    write(l, string'("A_F"));
    hread(l, bv4, good);
    if not good or bv4 /= "1010" or l.all /= "_F" then
      failures := failures + 1;
    end if;
    deallocate(l);

    write(l, string'("_A"));
    hread(l, bv4, good);
    if good or l.all /= "_A" then
      failures := failures + 1;
    end if;
    deallocate(l);

    write(l, string'("1__2"));
    hread(l, bv8, good);
    if good or l.all /= "_2" then
      failures := failures + 1;
    end if;
    deallocate(l);

    write(l, string'("  G1"));
    hread(l, bv8, good);
    if good or l.all /= "G1" then
      failures := failures + 1;
    end if;
    deallocate(l);

    write(l, string'("G1"));
    hread(l, bv8, good);
    if good or l.all /= "G1" then
      failures := failures + 1;
    end if;
    deallocate(l);

    write(l, string'("5_2next"));
    oread(l, bv6, good);
    if not good or bv6 /= "101010" or l.all /= "next" then
      failures := failures + 1;
    end if;
    deallocate(l);

    write(l, string'("07"));
    octal_read(l, bv4, good);
    if not good or bv4 /= "0111" or l.all /= "" then
      failures := failures + 1;
    end if;
    deallocate(l);

    write(l, string'("20"));
    oread(l, bv4, good);
    if good or l.all /= "" then
      failures := failures + 1;
    end if;
    deallocate(l);

    write(l, string'("2"));
    oread(l, bv6, good);
    if good or l.all /= "" then
      failures := failures + 1;
    end if;
    deallocate(l);

    hwrite(l, "1010", field => 5);
    if l.all /= "    A" then
      failures := failures + 1;
    end if;
    deallocate(l);

    bv4 := "1010";
    hwrite(l, "1010");
    if l.all /= "A" then
      failures := failures + 1;
    end if;
    deallocate(l);

    hwrite(l, bv4);
    if l.all /= "A" then
      failures := failures + 1;
    end if;
    deallocate(l);

    hwrite(l, X"abc", field => 5, justified => left);
    if l.all /= "ABC  " then
      failures := failures + 1;
    end if;
    deallocate(l);

    hex_write(l, "1100");
    if l.all /= "C" then
      failures := failures + 1;
    end if;
    deallocate(l);

    bv8 := "00000001";
    hwrite(l, bv8);
    if l.all /= "01" then
      failures := failures + 1;
    end if;
    hread(l, bv8, good);
    if not good or bv8 /= "00000001" or l.all /= "" then
      failures := failures + 1;
    end if;
    deallocate(l);

    owrite(l, "111111");
    if l.all /= "77" then
      failures := failures + 1;
    end if;
    deallocate(l);

    owrite(l, "101", field => 4, justified => left);
    if l.all /= "5   " then
      failures := failures + 1;
    end if;
    deallocate(l);

    octal_write(l, "010");
    if l.all /= "2" then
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


-- ==== b57_textio_radix_slices ====
use std.textio.all;

entity b57_textio_radix_slices is
end entity;

architecture test of b57_textio_radix_slices is
begin
    process is
        variable ascending_value  : bit_vector(1 to 8) := "10100101";
        variable descending_value : bit_vector(7 downto 0) := "10100101";
        variable line_value : line;
        variable good       : boolean;
    begin
        line_value := new string'("F");
        hread(line_value, ascending_value(1 to 4));
        assert ascending_value = "11110101";
        assert line_value.all = "";
        deallocate(line_value);

        line_value := new string'("C");
        hread(line_value, descending_value(7 downto 4), good);
        assert good;
        assert descending_value = "11000101";
        assert line_value.all = "";
        deallocate(line_value);

        line_value := new string'("4");
        oread(line_value, ascending_value(1 to 3), good);
        assert good;
        assert ascending_value = "10010101";
        assert line_value.all = "";
        deallocate(line_value);

        line_value := new string'("3");
        oread(line_value, descending_value(7 downto 5));
        assert descending_value = "01100101";
        assert line_value.all = "";
        deallocate(line_value);

        line_value := new string'("G");
        hread(line_value, ascending_value(1 to 4), good);
        assert not good;
        assert ascending_value = "10010101";
        assert line_value.all = "G";
        deallocate(line_value);

        line_value := new string'("8");
        oread(line_value, descending_value(7 downto 5), good);
        assert not good;
        assert descending_value = "01100101";
        assert line_value.all = "8";
        deallocate(line_value);

        report "PASS";
        wait;
    end process;
end architecture;


-- ==== bf_textio_read_object_part ====
-- IEEE 1076-2008 16.4, 8.1: TEXTIO READ into a part of an object (a record
-- element, an element at a run-time index, an element of such an element)
-- writes that part only; the rest of the object keeps its value. After a
-- failed read with GOOD the part's value is undefined (16.4) and is not
-- checked; the other parts still are.
-- Checked on nvc 1.23.1: PASS. Vivado xsim 2025.2.1: elaboration error in its own
-- TEXTIO body for the BOOLEAN READ (VRFC 10-3215 at textio.vhdl:98).
use std.textio.all;

entity bf_textio_read_object_part is
end entity;

architecture test of bf_textio_read_object_part is
  type t_r is record
    a : integer;
    r : real;
    b : boolean;
    c : character;
    t : time;
    z : integer;
  end record;
  type t_ra is array (natural range <>) of t_r;
  type t_e is record
    n : natural;
    m : natural;
  end record;
  type t_ev is array (natural range <>) of t_e;
  type t_s is record
    k  : natural;
    bv : t_ev(0 to 3);
    q  : natural;
  end record;
begin
  process
    variable v : t_r := (1, 1.5, false, 'x', 2 ns, 9);
    variable w : t_ra(0 to 2) := (others => (1, 1.5, false, 'x', 2 ns, 9));
    variable iv : integer_vector(0 to 3) := (1, 2, 3, 4);
    variable s : t_s := (5, (others => (3, 4)), 6);
    variable i : natural := 1;
    variable l : line;
    variable ok : boolean;
  begin
    write(l, string'("42 2.25 true q 7 ns 55 66 77 88 abc"));
    read(l, v.a);
    read(l, v.r);
    read(l, v.b);
    read(l, v.c);
    read(l, v.c);
    read(l, v.t);
    assert v.a = 42 and v.r = 2.25 and v.b and v.c = 'q' and v.t = 7 ns
      and v.z = 9 report "FAIL record elements" severity failure;
    read(l, iv(i));
    assert iv = (1, 55, 3, 4) report "FAIL element at a run-time index"
      severity failure;
    read(l, w(i).a);
    assert w(1).a = 66 and w(1).z = 9 and w(0).a = 1 and w(2).a = 1
      and w(1).t = 2 ns report "FAIL element of an element" severity failure;
    read(l, s.bv(i).m, ok);
    assert ok and s.bv(1).m = 77 and s.bv(1).n = 3 and s.bv(0).m = 4
      and s.k = 5 and s.q = 6 report "FAIL element of an indexed element"
      severity failure;
    read(l, w(2).z);
    assert w(2).z = 88 and w(2).a = 1 report "FAIL static index"
      severity failure;
    read(l, w(2).a, ok);
    assert not ok and w(2).z = 88 and w(2).t = 2 ns and w(1).a = 66
      report "FAIL failed read" severity failure;
    report "PASS";
    wait;
  end process;
end architecture;


-- ==== bf_vhdl_textio_read_heap_field ====
-- IEEE 1076-2008 16.4, 8.3: TEXTIO READ into a field reached through an
-- access value (`p.k`, `p.all.k`) writes the designated record's field;
-- the access value is unchanged.
use std.textio.all;

entity bf_vhdl_textio_read_heap_field is
end entity;

architecture sim of bf_vhdl_textio_read_heap_field is
  type rec is record
    k : integer;
    b : boolean;
  end record;
  type rec_ptr is access rec;
begin
  process
    variable p : rec_ptr;
    variable q : rec_ptr;
    variable l : line;
    variable ok : boolean := true;
  begin
    p := new rec'(1, false);
    q := p;
    write(l, string'("11 TRUE 25"));
    read(l, p.k);
    ok := ok and p.k = 11 and q.k = 11;
    read(l, p.b);
    ok := ok and p.b;
    read(l, p.all.k);
    ok := ok and q.k = 25;
    deallocate(l);
    deallocate(p);
    if ok then
      report "PASS";
    else
      report "FAIL";
    end if;
    wait;
  end process;
end architecture;


-- ==== bf_vhdl_textio_read_string_slice ====
-- IEEE 1076-2008 16.4, 8.5: TEXTIO READ into a slice of a STRING variable
-- reads the slice's length of characters into that slice; the rest of the
-- variable keeps its value.
use std.textio.all;

entity bf_vhdl_textio_read_string_slice is
end entity;

architecture sim of bf_vhdl_textio_read_string_slice is
begin
  process
    variable s5 : string(1 to 5) := "12345";
    variable d6 : string(6 downto 1) := "uvwxyz";
    variable l : line;
    variable good : boolean;
    variable i : integer := 2;
    variable j : integer := 3;
    variable ok : boolean := true;
  begin
    l := new string'("abcdefg");
    read(l, s5(2 to 4));
    ok := ok and s5 = "1abc5" and l.all = "defg";
    read(l, d6(4 downto 3), good);
    ok := ok and good and d6 = "uvdeyz" and l.all = "fg";
    -- A slice whose bounds only run time knows, and a null slice.
    read(l, s5(i to j));
    ok := ok and s5 = "1fgc5";
    read(l, s5(5 to 1));
    ok := ok and s5 = "1fgc5";
    deallocate(l);
    if ok then
      report "PASS";
    else
      report "FAIL s5=" & s5 & " d6=" & d6;
    end if;
    wait;
  end process;
end architecture;


-- ==== bf_vhdl_textio_write_control_character ====
-- WRITE of a CHARACTER appends the character itself (IEEE 1076-2008
-- 16.4), a control character too, never its image, justified in FIELD.
library std;
use std.textio.all;

entity bf_vhdl_textio_write_control_character is
end entity;

architecture sim of bf_vhdl_textio_write_control_character is
  function codes(s : string) return string is
    variable l : line;
  begin
    for i in s'range loop
      write(l, character'pos(s(i)));
      write(l, ' ');
    end loop;
    return l.all;
  end function;
  function fc(n : natural) return character is
  begin
    return character'val(n);
  end function;
begin
  process
    variable l : line;
    variable cs : character := character'val(1);
    variable k : natural := 2;
  begin
    write(l, cs);
    write(l, character'val(k));
    write(l, del);
    write(l, fc(128));
    write(l, fc(159));
    write(l, 'a');
    write(l, cs, right, 3);
    write(l, fc(7), left, 2);
    assert codes(l.all) = "1 2 127 128 159 97 32 32 1 7 32 "
      report "codes: " & codes(l.all) severity failure;
    report "PASS";
    wait;
  end process;
end architecture;


-- ==== d8_textio_line_function ====
-- IEEE 1076-2019 16.4 (STD.TEXTIO): a function may return LINE, and the
-- result is assigned to a LINE variable like any access value (5.4).
use std.textio.all;

entity d8_textio_line_function is
end entity;

architecture test of d8_textio_line_function is
  impure function mk return line is
  begin
    return new string'("abc");
  end function;
begin
  process
    variable l : line;
  begin
    l := mk;
    assert l.all = "abc" severity failure;
    assert l'length = 3 severity failure;
    report "PASS";
    wait;
  end process;
end architecture;


-- ==== d8_textio_swrite_concatenation ====
-- IEEE 1076-2019 16.4, 6.6.3, 9.2.5: STD.TEXTIO's SWRITE is an alias of
-- WRITE [LINE, STRING, SIDE, WIDTH]; a concatenation actual takes STRING
-- from that signature.
library ieee;
use ieee.std_logic_1164.all;
use std.textio.all;
entity d8_textio_swrite_concatenation is
end entity;
architecture a of d8_textio_swrite_concatenation is
  signal clk : std_ulogic := '1';
begin
  process
    variable l : line;
  begin
    wait for 1 ns;
    swrite(l, "clk: " & "x");
    assert l.all = "clk: x" severity failure;
    deallocate(l);
    swrite(l, "clk: " & to_string(clk));
    assert l.all = "clk: 1" severity failure;
    deallocate(l);
    report "PASS";
    wait;
  end process;
end architecture;
