-- fsim: top=component_binding_lrm(sim) top=vhdl_component_bitvector_input_port_batch57(sim) top=constant_bounds_and_file_images(sim) top=vhdl_constant_slice_copyin_batch58(sim) top=vhdl_defaulted_call_index_20261025(test) top=vhdl_deferred_constant_bounds_batch58(sim) top=vhdl_dynamic_string_range_batch58(sim) top=vhdl_elaboration_shared_variable_read_1993(test) top=vhdl_enum_loop_nominal_context_batch58(sim) top=d8_expanded_operator_names(test) top=d8_extended_type_mark(test) top=d8_formal_conversion_generic_subtype(a) top=d8_formal_part_conversion(test) top=d8_formal_part_conversion_inout(test) top=formal_subelements(sim) top=vhdl_function_result_array_of_arrays_indexing(sim) top=vhdl_generate_condition_pure_function(sim) top=vhdl_guarded_and_real_ranges(a) top=vhdl_guarded_bus_port(sim) top=d8_ifgenerate_use_clause(test) std=1993
-- SPDX-License-Identifier: Apache-2.0
-- Topic file: 20 self-checking designs, each run as its own top (run_compliance.cmake).

-- ==== vhdl_component_binding_lrm ====
-- IEEE 1076-1993 5.2.1.2: default binding opens entity generics absent
-- from the component interface; an open generic with a default uses it.
entity binding_leaf is
  generic (g : integer := 23);
end entity;

architecture z_earlier of binding_leaf is
begin
  check_binding : process
  begin
    assert g = 23
      report "FAIL: open generic did not use its default" severity error;
    assert false
      report "FAIL: earlier architecture was selected" severity error;
    wait;
  end process;
end architecture z_earlier;

architecture a_latest of binding_leaf is
begin
  check_binding : process
  begin
    assert g = 23
      report "FAIL: open generic did not use its default" severity error;
    assert false report "PASS" severity note;
    wait;
  end process;
end architecture a_latest;

entity dormant_target is
end entity;

architecture unused of dormant_target is
begin
end architecture;

entity component_binding_lrm is
end entity;

architecture sim of component_binding_lrm is
  component binding_leaf
  end component;
  component dormant_component
  end component;
  for configured_binding : binding_leaf
    use entity work.binding_leaf;
  for all : dormant_component
    use entity work.dormant_target;
begin
  default_binding : binding_leaf;
  configured_binding : binding_leaf;
end architecture;


-- ==== vhdl_component_bitvector_input_port_batch57 ====

entity b57_bitvector_child is
  port (vector_in : in bit_vector);
end entity;

architecture rtl of b57_bitvector_child is
begin
  check_actual : process
    variable expected : bit_vector(31 downto 0)
      := B"01010010100101010010101001010100";
  begin
    assert vector_in'left = 31 and vector_in'right = 0
      report "FAIL unconstrained BIT_VECTOR port lost actual bounds"
      severity failure;
    for index in expected'range loop
      assert vector_in(index) = expected(index)
        report "FAIL BIT_VECTOR port element index "
          & integer'image(index)
        severity error;
    end loop;
    assert vector_in = expected
      report "FAIL unconstrained BIT_VECTOR port lost actual value"
      severity failure;
    assert false report "PASS" severity note;
    wait;
  end process;
end architecture;

entity vhdl_component_bitvector_input_port_batch57 is
end entity;

architecture sim of vhdl_component_bitvector_input_port_batch57 is
  subtype reg32 is bit_vector(31 downto 0);
  signal input_vector : reg32 := B"01010010100101010010101001010100";

  component b57_bitvector_child is
    port (vector_in : in bit_vector);
  end component;
  for u : b57_bitvector_child use entity work.b57_bitvector_child(rtl);
begin
  check_parent_value : process
  begin
    assert input_vector = B"01010010100101010010101001010100"
      report "FAIL parent BIT_VECTOR initializer is incorrect"
      severity failure;
    wait;
  end process;

  u : b57_bitvector_child port map (vector_in => input_vector);
end architecture;


-- ==== vhdl_constant_bounds_and_file_images ====
-- IEEE 1076-1993 3.2.1.1 and 4.3.1.1: an unconstrained constant takes its
-- index range from its value; 14.1: the bounds of a floating subtype; 4.3.1.2:
-- signal initial values of record and TIME types; 3.3: array attributes of
-- an access value's designated object; 3.4.1: typed files of records, arrays
-- and strings written and read back, including READ with a LENGTH.
entity constant_bounds_and_file_images is
end entity;

architecture sim of constant_bounds_and_file_images is
  constant bits : bit_vector := "0101";
  constant text : string := "abc";
  subtype unit_interval is real range 0.0 to 1.0;
  subtype falling is real range 20.0 downto 0.0;
  type entry is record
    count : integer;
    ratio : real;
    mark  : character;
    level : severity_level;
    delay : time;
  end record;
  constant seed : entry := (7, 0.5, ' ', warning, 3 ns);
  signal current : entry := seed;
  signal earlier : time := -5 ns;
  type entry_file is file of entry;
  type integer_list is array (natural range <>) of integer;
  type list_file is file of integer_list;
  subtype word is string(1 to 5);
  type word_file is file of word;
  type cells is array (1 to 6) of integer;
  type cells_access is access cells;
begin
  process
    file entries : entry_file;
    file lists : list_file;
    file words : word_file;
    variable e : entry;
    variable l : integer_list(0 to 7);
    variable n : natural;
    variable w : word;
    variable head : cells_access := new cells;
    variable failures : natural := 0;
  begin
    if bits'left /= 0 or bits'right /= 3 or not bits'ascending
      or bits'length /= 4 then
      failures := failures + 1;
    end if;
    if text'left /= 1 or text'right /= 3 then failures := failures + 1; end if;
    if unit_interval'high /= 1.0 or falling'left /= 20.0
      or falling'low /= 0.0 then
      failures := failures + 1;
    end if;
    if current.count /= 7 or current.ratio /= 0.5 or current.mark /= ' '
      or current.level /= warning or current.delay /= 3 ns then
      failures := failures + 1;
    end if;
    if earlier /= -5 ns then failures := failures + 1; end if;
    if head'low /= 1 or head'length /= 6 then failures := failures + 1; end if;

    file_open(entries, "entries.dat", write_mode);
    write(entries, seed);
    write(entries, (count => -12, ratio => 2.25, mark => 'q',
                    level => failure, delay => 2 us));
    file_close(entries);
    file_open(entries, "entries.dat", read_mode);
    read(entries, e);
    if e /= seed then failures := failures + 1; end if;
    read(entries, e);
    if e.count /= -12 or e.ratio /= 2.25 or e.mark /= 'q'
      or e.level /= failure or e.delay /= 2 us then
      failures := failures + 1;
    end if;
    if not endfile(entries) then failures := failures + 1; end if;
    file_close(entries);

    file_open(lists, "lists.dat", write_mode);
    write(lists, (4, -3, 2));
    file_close(lists);
    file_open(lists, "lists.dat", read_mode);
    read(lists, l, n);
    if n /= 3 or l(0) /= 4 or l(1) /= -3 or l(2) /= 2 then
      failures := failures + 1;
    end if;
    file_close(lists);

    file_open(words, "words.dat", write_mode);
    write(words, "hello");
    file_close(words);
    file_open(words, "words.dat", read_mode);
    read(words, w);
    if w /= "hello" then failures := failures + 1; end if;
    file_close(words);

    if failures = 0 then
      report "PASS";
    else
      report "FAIL count " & integer'image(failures) severity error;
    end if;
    wait;
  end process;
end architecture;


-- ==== vhdl_constant_slice_copyin_batch58 ====
entity vhdl_constant_slice_copyin_batch58 is end entity;
architecture sim of vhdl_constant_slice_copyin_batch58 is
  subtype bit_vector_4 is bit_vector(0 to 3);
  subtype bit_vector_8 is bit_vector(0 to 7);
  constant source : bit_vector_8 := B"1010_1100";

  procedure check_slice(constant value : in bit_vector_4;
                       constant expected : in bit_vector_4) is
  begin
    assert value = expected
      report "constant slice copy-in changed the selected elements"
      severity failure;
  end procedure;
begin
  test : process
  begin
    check_slice(source(0 to 3), B"1010");
    check_slice(source(4 to 7), B"1100");
    report "PASS" severity note;
    wait;
  end process;
end architecture;


-- ==== vhdl_defaulted_call_index_20261025 ====
-- When every formal of F has a default, F(i, j, k) whose context takes one
-- element of the array result is F()(i, j, k) (IEEE 1076-2008 8.4,
-- 4.2.2.1), also after the call's subtype was asked in another context.
entity vhdl_defaulted_call_index_20261025 is
end entity;

architecture test of vhdl_defaulted_call_index_20261025 is
    type cube is array (natural range <>, natural range <>, natural range <>)
        of integer;
    subtype cube3 is cube (1 to 3, 1 to 3, 1 to 3);

    function f (a, b : integer := 3) return cube3 is
    begin
        if a = 3 and b = 3 then
            return (others => (others => (1, 2, 3)));
        end if;
        return (others => (others => (10, 20, 30)));
    end function;
begin
    process
        type row is array (1 to 4) of integer;
        variable q : row;
    begin
        q(1) := f(3, 0)(1, 1, 2);
        q(2) := f(1, 1, 1);
        q(3) := f(2, 2, 3);
        q(4) := f(3, 3, 2);
        assert q = (20, 1, 3, 2) report "defaulted call index" severity failure;
        report "PASS" severity note;
        wait;
    end process;
end architecture;


-- ==== vhdl_deferred_constant_bounds_batch58 ====
-- A deferred unconstrained array constant takes its bounds from its completion.
package b58_deferred_constant_bounds_pkg is
    constant c : bit_vector;
    pure function f (
        i : bit_vector;
        l : integer range 1 to integer'high
    ) return bit_vector;
end package;

package body b58_deferred_constant_bounds_pkg is
    pure function f (
        i : bit_vector;
        l : integer range 1 to integer'high
    ) return bit_vector is
        variable v : bit_vector(i'length-1 downto 0);
    begin
        v := i;
        return v(l-1 downto 0);
    end function f;
    constant c : bit_vector := f(X"1F", 5);
end package body;

use work.b58_deferred_constant_bounds_pkg.all;
entity vhdl_deferred_constant_bounds_batch58 is
end entity;

use work.b58_deferred_constant_bounds_pkg.all;
architecture sim of vhdl_deferred_constant_bounds_batch58 is
begin
    check: process is
    begin
        assert not c'ascending
                and c'left = 4
                and c'right = 0
                and c'length = 5
                and c = "11111"
            report "deferred constant did not retain its completion bounds/value"
            severity failure;
        report "PASS";
        wait;
    end process;
end architecture;


-- ==== vhdl_dynamic_string_range_batch58 ====
-- Dynamic local and proven STRING actual ranges drive loop bounds.
entity vhdl_dynamic_string_range_batch58 is
end entity;

architecture sim of vhdl_dynamic_string_range_batch58 is
  function create_n(size : integer) return string is
    variable result : string(1 to size + 0);
    variable character_value : character := 'A';
  begin
    for index in result'range loop
      result(index) := character_value;
      if character_value /= 'Z' then
        character_value := character'succ(character_value);
      end if;
    end loop;
    return result;
  end function;

  function create_reverse_n(size : integer) return string is
    variable result : string(1 to size * 1);
    variable character_value : character := 'A';
  begin
    for index in result'reverse_range loop
      result(index) := character_value;
      if character_value /= 'Z' then
        character_value := character'succ(character_value);
      end if;
    end loop;
    return result;
  end function;

  function declared_bounds(value : string(1 to 2)) return integer is
  begin
    if value'left = 1 and value'right = 2 and value'ascending then
      return 1;
    end if;
    return 0;
  end function;

  function concat(in1 : string; in2 : string) return string is
    variable result : string(1 to in1'length + in2'length);
    variable destination_index : integer := result'left;
  begin
    for index in in1'range loop
      result(destination_index) := in1(index);
      destination_index := destination_index + 1;
    end loop;
    for index in in2'range loop
      result(destination_index) := in2(index);
      destination_index := destination_index + 1;
    end loop;
    return result;
  end function;
begin
  test : process
    constant descending_text : string(4 downto 3) := "AB";
    constant unconstrained_text : string := "D";
    variable requested_size : integer;
    variable dynamic_text : string(4 downto 2);
  begin
    requested_size := 5;
    dynamic_text := "XYZ";
    assert create_n(0) = ""
      report "zero-length dynamic STRING range was not null" severity failure;
    assert create_n(1) = "A" and create_n(2) = "AB"
        and create_n(5) = "ABCDE"
      report "dynamic local STRING range did not cover its bounds"
      severity failure;
    assert create_n(requested_size) = "ABCDE"
      report "runtime local STRING bound did not drive its range loop"
      severity failure;
    assert create_reverse_n(requested_size) = "EDCBA"
      report "runtime STRING reverse_range did not reverse its direction"
      severity failure;
    assert declared_bounds(descending_text) = 1
      report "constrained STRING formal inherited the actual's bounds"
      severity failure;
    assert concat("ab", "cde") = "abcde"
        and concat("WXYZ", "q") = "WXYZq"
        and concat(descending_text, "!") = "AB!"
        and concat(dynamic_text, "q") = "XYZq"
        and concat(unconstrained_text, "q") = "Dq"
      report "STRING formal ranges were not specialized by actual shape"
      severity failure;
    assert concat("", "x") = "x" and concat("x", "") = "x"
      report "null STRING actuals did not preserve empty formal ranges"
      severity failure;
    report "PASS" severity note;
    wait;
  end process;
end architecture;


-- ==== vhdl_elaboration_shared_variable_read_1993 ====
-- IEEE 1076-1993 12.3: the value of an object a primary of an expression
-- evaluated during the elaboration of a declarative item denotes must be
-- defined when it is read; VHDL-1993 has no rule against a shared variable
-- there (VHDL-2000 12.3 added one), and the variable declared and elaborated
-- earlier in the same declarative part has its initial value. Expected
-- values from the LRM; also run on Vivado xsim 2025.2.1 (prints PASS).
entity vhdl_elaboration_shared_variable_read_1993 is
end entity;

architecture test of vhdl_elaboration_shared_variable_read_1993 is
    shared variable sv : integer := 4;
    constant c : integer := sv + 1;
begin
    process
    begin
        assert c = 5 severity failure;
        report "PASS";
        wait;
    end process;
end architecture;


-- ==== vhdl_enum_loop_nominal_context_batch58 ====
-- Scoped enum identities resolve a common overloaded discrete-range type and type-prefix attributes.
entity vhdl_enum_loop_nominal_context_batch58 is
end entity;

architecture sim of vhdl_enum_loop_nominal_context_batch58 is
  type enum_left is (a, b);
  type enum_common is (b, c);
  type enum_right is (c, d);
begin
  test : process
    type colors is (red, green, blue);
    type color_pointer is access colors;
    variable pointer : color_pointer := new colors'(blue);
    variable count : integer := 0;
    variable encoded : integer := 0;
  begin
    for item in c downto b loop
      count := count + 1;
      encoded := encoded * 10 + enum_common'pos(item) + 1;
    end loop;
    assert count = 2 and encoded = 21
      report "overloaded range did not use the unique common enum type"
      severity failure;

    count := 0;
    for item in colors'succ(colors'low) to colors'high loop
      count := count + 1;
    end loop;
    assert count = 2
      report "enum type-prefix attributes did not form an ascending range"
      severity failure;

    count := 0;
    for item in colors'pred(colors'high) downto colors'low loop
      count := count + 1;
    end loop;
    assert count = 2
      report "enum type-prefix attributes did not form a descending range"
      severity failure;

    assert colors'pos(colors'high) = 2
        and colors'succ(colors'low) = green
        and colors'pred(pointer.all) = green
      report "enum attributes lost their nominal type or access value"
      severity failure;

    report "PASS"
      severity note;
    wait;
  end process;
end architecture;


-- ==== d8_expanded_operator_names ====
-- IEEE 1076-1993 6.3 / 2.3: an expanded name selects an operator (unary,
-- binary, or implicitly declared) from its package; an alias with a
-- signature (4.3.3) of such an operator denotes it.
package d8_ops is
    type state is (idle, busy);
    function "-" (a, b : bit_vector) return bit_vector;
    function "-" (a : bit_vector) return bit_vector;
end package;

package body d8_ops is
    function "-" (a, b : bit_vector) return bit_vector is
    begin
        return a;
    end function;
    function "-" (a : bit_vector) return bit_vector is
    begin
        return not a;
    end function;
end package body;

entity d8_expanded_operator_names is
end entity;

architecture test of d8_expanded_operator_names is
    alias "=" is work.d8_ops."=" [work.d8_ops.state, work.d8_ops.state return boolean];
begin
    process
        variable v : bit_vector(1 downto 0) := "01";
        variable st : work.d8_ops.state := work.d8_ops.busy;
        variable r : bit_vector(1 downto 0);
    begin
        r := work.d8_ops."-"(v);
        assert r = "10" severity failure;
        r := work.d8_ops."-"(v, v);
        assert r = "01" severity failure;
        assert work.d8_ops."="(st, work.d8_ops.busy) severity failure;
        assert st = work.d8_ops.busy severity failure;
        report "PASS";
        wait;
    end process;
end architecture;


-- ==== d8_extended_type_mark ====
-- IEEE 1076-1993 13.3.2: an extended identifier is distinct from every basic
-- identifier; a type mark written as an extended identifier denotes the type
-- declared with that extended identifier (10.3).
entity d8_extended_type_mark is
end entity;

architecture test of d8_extended_type_mark is
    type \T\ is (a, b);
    subtype \S\ is \T\;
    constant e : \T\ := b;
    constant f : \S\ := a;
begin
    process
    begin
        assert e = b and f = a severity failure;
        assert \T\'pos(e) = 1 severity failure;
        report "PASS";
        wait;
    end process;
end architecture;


-- ==== d8_formal_conversion_generic_subtype ====
-- IEEE 1076-1993 4.3.2.2: a formal designator may be a type conversion of
-- the formal port. The subtype of the signal that stands for the converted
-- port is that of the port, whose bounds may use a generic of the
-- component (4.5): the generic is visible there and not in the
-- architecture that holds the association.
entity d8_fc_leaf is
  generic (width : natural := 4);
  port (q : out bit_vector(0 to width - 1));
end entity;

architecture a of d8_fc_leaf is
begin
  q <= (others => '1');
end architecture;

entity d8_formal_conversion_generic_subtype is
end entity;

architecture a of d8_formal_conversion_generic_subtype is
  type word is array (natural range <>) of bit;
  component d8_fc_leaf is
    generic (width : natural := 4);
    port (q : out bit_vector(0 to width - 1));
  end component;
  signal s : word(0 to 3);
begin
  u : d8_fc_leaf generic map (width => 4) port map (word(q) => s);

  process
  begin
    wait for 1 ns;
    assert s = "1111" severity failure;
    report "PASS";
    wait;
  end process;
end architecture;


-- ==== d8_formal_part_conversion ====
-- IEEE 1076-1993 4.3.2.2: a formal part is a formal designator, a function
-- name or type mark applied to one, and a formal designator may be a part
-- (an element) of a formal; the actual has the type of that part or of the
-- conversion's result.
entity d8_formal_part_conversion is
end entity;

architecture test of d8_formal_part_conversion is
    function f1 (i : integer) return real is
    begin
        return real(i) * 2.0;
    end function;
    procedure p1 (a : in integer; b : out integer) is
    begin
        b := a;
    end procedure;
    procedure pv (bv : out bit_vector(1 downto 0)) is
    begin
        bv := "10";
    end procedure;
begin
    process
        variable x : real := 1.0;
        variable s0, s1 : bit;
    begin
        p1 (10, f1(b) => x);
        assert x = 20.0 severity failure;
        pv (bv(1) => s1, bv(0) => s0);
        assert s1 = '1' and s0 = '0' severity failure;
        report "PASS";
        wait;
    end process;
end architecture;


-- ==== d8_formal_part_conversion_inout ====
-- IEEE 1076-1993 4.3.2.2: for an INOUT formal the formal part is a function
-- name applied to the formal and the actual part may apply another function
-- to its designator (`F1(b) => F2(x)`): F1 converts the formal to the type of
-- x, F2 converts x to the type of the formal, so the actual written has the
-- formal's type, not F1's result type.
entity d8_formal_part_conversion_inout is
end entity;

architecture test of d8_formal_part_conversion_inout is
    procedure p1 (a : in integer; b : inout integer) is
    begin
        b := a;
    end procedure;
    function f1 (i1 : in integer) return real is
    begin
        return real(i1) * 2.0;
    end function;
    function f2 (i2 : in real) return integer is
    begin
        return integer(i2);
    end function;
begin
    process
        variable x : real := 1.0;
    begin
        p1 (10, f1(b) => f2(x));
        assert x = 20.0 severity failure;
        report "PASS";
        wait;
    end process;
end architecture;


-- ==== vhdl_formal_subelements ====
-- IEEE 1076-1993 4.3.2.2: individual association of formal subelements
-- (`d(7) => x, d(6 downto 0) => y`, `r.f => z`) for input ports; and the
-- VHDL-2008 slice form of an aggregate range choice, used by the parser to
-- combine the parts.
package formal_subelements_pkg is
  type pair_t is record
    high : bit;
    low  : bit_vector(2 downto 0);
  end record;
end package;

use work.formal_subelements_pkg.all;
entity formal_subelements_cell is
  port (
    d : in bit_vector(7 downto 0);
    p : in pair_t;
    q : out bit_vector(7 downto 0);
    s : out bit_vector(3 downto 0)
  );
end entity;

architecture rtl of formal_subelements_cell is
begin
  q <= d;
  s <= p.high & p.low;
end architecture;

use work.formal_subelements_pkg.all;
entity formal_subelements is
end entity;

architecture sim of formal_subelements is
  signal top_bit : bit := '1';
  signal rest : bit_vector(6 downto 0) := "0000101";
  signal flag : bit := '0';
  signal field : bit_vector(2 downto 0) := "110";
  signal word : bit_vector(7 downto 0);
  signal packed : bit_vector(3 downto 0);
begin
  cell : entity work.formal_subelements_cell
    port map (
      d(7) => top_bit,
      d(6 downto 0) => rest,
      p.high => flag,
      p.low => field,
      q => word,
      s => packed
    );

  process
  begin
    wait for 1 ns;
    if word = "10000101" and packed = "0110" then
      report "PASS";
    else
      report "FAIL" severity error;
    end if;
    wait;
  end process;
end architecture;


-- ==== vhdl_function_result_array_of_arrays_indexing_20261013 ====
-- IEEE 1076-1993 6.1: each parenthesized selector group applies to one
-- array level; chained groups select nested array element subtypes in turn.
entity vhdl_function_result_array_of_arrays_indexing is
end entity;

architecture sim of vhdl_function_result_array_of_arrays_indexing is
  type row_t is array (1 to 2) of integer;
  type matrix_t is array (1 to 2) of row_t;
  constant matrix_value : matrix_t := ((11, 12), (21, 22));

  function F(A : integer) return matrix_t is
  begin
    return matrix_value;
  end function;
begin
  process
    variable row_index : integer := 1;
    variable column_index : integer := 2;
  begin
    if F(0)(row_index)(column_index) /= 12 then
      report "FAIL function result array-of-arrays indexing" severity error;
    else
      report "PASS";
    end if;
    wait;
  end process;
end architecture;


-- ==== vhdl_generate_condition_pure_function ====
-- IEEE 1076-1993 9.7, 7.4.2 (2019 11.8, 9.4.3 i): the condition of an if
-- generate statement is globally static; a call of a pure function without
-- actual parameters (its name alone, 7.3.3) is globally static. Expected
-- values from the LRM; not verified on a commercial simulator.
entity vhdl_generate_condition_pure_function is
end entity;

architecture sim of vhdl_generate_condition_pure_function is
  function get_true return boolean is
  begin
    return true;
  end function;

  signal hit : bit := '0';
begin
  g : if get_true generate
    hit <= '1';
  end generate;

  process is
  begin
    wait for 1 ns;
    assert hit = '1' severity failure;
    report "PASS";
    wait;
  end process;
end architecture;


-- ==== vhdl_guarded_and_real_ranges ====
-- IEEE 1076-2008 6.4.2.3 and 11.6: guarded bus and register signals driven
-- by guarded concurrent assignments; a register signal whose drivers are
-- all disconnected keeps its value; 5.2.5: assignments within a REAL
-- subtype's range; 4.8: a deferred constant named after its full
-- declaration.
package vhdl_guarded_and_real_ranges_pkg is
  constant scale : integer;
  constant offset : integer;
end package;

package body vhdl_guarded_and_real_ranges_pkg is
  constant scale : integer := 3;
  constant offset : integer := scale + 1;
end package body;

use work.vhdl_guarded_and_real_ranges_pkg.all;
entity vhdl_guarded_and_real_ranges is
end entity;

architecture a of vhdl_guarded_and_real_ranges is
  type bits is array (natural range <>) of bit;
  function any_one (drivers : bits) return bit is
  begin
    for i in drivers'range loop
      if drivers(i) = '1' then
        return '1';
      end if;
    end loop;
    return '0';
  end function;
  subtype unit_interval is real range 0.0 to 1.0;
  signal enable : boolean := true;
  signal source : bit := '1';
  signal shared_line : any_one bit bus;
  signal held : any_one bit register;
begin
  driver : block (enable)
  begin
    shared_line <= guarded source;
    held <= guarded source;
  end block;

  process
    variable fraction : unit_interval := 0.25;
  begin
    wait for 1 ns;
    assert shared_line = '1' and held = '1' report "connected" severity error;
    enable <= false;
    wait for 1 ns;
    assert held = '1' report "register keeps its value" severity error;
    fraction := fraction * 4.0;
    assert fraction = 1.0 report "upper bound" severity error;
    fraction := fraction - 1.0;
    assert fraction = 0.0 report "lower bound" severity error;
    assert scale = 3 and offset = 4 report "deferred constants" severity error;
    report "PASS";
    wait;
  end process;
end architecture;


-- ==== vhdl_guarded_bus_port ====
-- IEEE 1076-2008 6.5.2 and 6.4.2.3: an interface signal port may carry the
-- bus guarded-signal kind after its resolved subtype indication.
package vhdl_guarded_bus_port_pkg is
  type bit_values is array (natural range <>) of bit;
  function any_set (values : bit_values) return bit;
  subtype resolved_bit is any_set bit;
end package;

package body vhdl_guarded_bus_port_pkg is
  function any_set (values : bit_values) return bit is
  begin
    for i in values'range loop
      if values(i) = '1' then
        return '1';
      end if;
    end loop;
    return '0';
  end function;
end package body;

use work.vhdl_guarded_bus_port_pkg.all;
entity vhdl_guarded_bus_port is
  port (value : out resolved_bit bus);
end entity;

architecture sim of vhdl_guarded_bus_port is
begin
  value <= '1';

  process
  begin
    report "PASS";
    wait;
  end process;
end architecture;


-- ==== d8_ifgenerate_use_clause ====
-- IEEE 1076-1993 11.8, 12.4: a use clause in the declarative part of an
-- if-generate statement is in force for the declarations after it. The
-- clause names all declarations of the package: a clause naming only the
-- package would not make its "=" visible (12.4).
package d8_gen_pkg is
    type stats_type is range 0 to 9;
end package;

entity d8_ifgenerate_use_clause is
end entity;

architecture test of d8_ifgenerate_use_clause is
begin
    g : if true generate
        use work.d8_gen_pkg.all;
        signal s : stats_type := 3;
    begin
        p1 : process is
        begin
            assert s = 3 severity failure;
            report "PASS";
            wait;
        end process;
    end generate;
end architecture;
