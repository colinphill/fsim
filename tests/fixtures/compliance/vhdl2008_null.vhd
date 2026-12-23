-- fsim: top=d8_nested_package_use(test) top=nested_component_configuration_batch56_cfg top=vhdl_nested_generate_parameter_hides_20261127(sim) top=vhdl_nested_open_array_aggregate_batch59(test) top=nested_package_instances(sim) top=bf_nine_valued_arena_elements(sim) top=vhdl_nine_state_access_objects_20261128(sim) top=vhdl_now_and_string_formals(sim) top=be_r5_vhdl_null_concatenation(a) top=be_r5_vhdl_null_element_dynamic_slice(a) top=be_r5_vhdl_null_element_index(a) top=be_r5_vhdl_null_element_index_inout_actual(a) top=be_vhdl_null_allocator_literal(a) top=be_vhdl_null_scalar_ranges(test) top=bf_vhdl_null_compare_value_range_prefix(sim) top=bf_vhdl_null_named_range(sim) top=bf_vhdl_null_named_range_slice_direction(sim) top=bf_vhdl_null_range_string_aggregate(sim) top=bf_vhdl_null_range_string_signal(sim) top=bf_vhdl_null_slice_other_direction(sim) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- Topic file: 20 self-checking designs, each run as its own top (run_compliance.cmake).

-- ==== d8_nested_package_use ====
-- IEEE 1076-2008 4.7, 12.4: a package declared in a package declarative part
-- is one of its declarations; `use work.outer.all` makes it visible, and
-- inside the outer package it is visible after its declaration.
package d8_outer is
    package inner is
        generic ( N : integer );
    end package;
    package inner_in_outer is new inner generic map ( 7 );
end package;

entity d8_nested_package_use is
end entity;

use work.d8_outer.all;

architecture test of d8_nested_package_use is
    package inner4 is new inner generic map ( 4 );
begin
    p1 : process is
    begin
        assert inner4.n = 4 severity failure;
        assert inner_in_outer.n = 7 severity failure;
        report "PASS";
        wait;
    end process;
end architecture;


-- ==== vhdl_nested_component_configuration_batch56 ====
-- IEEE 1076-2008 3.4.3: the block configuration nested under a component
-- binding configures instances in the selected architecture.
entity nested_configuration_leaf is
  port (result_out : out bit);
end entity;

architecture implementation of nested_configuration_leaf is
begin
  result_out <= '1';
end architecture;

entity nested_configuration_container is
  port (result_out : out bit);
end entity;

architecture structural of nested_configuration_container is
  component leaf_cell
    port (result_out : out bit);
  end component;
begin
  child : component leaf_cell port map (result_out);
end architecture;

entity nested_component_configuration_batch56 is
end entity;

architecture sim of nested_component_configuration_batch56 is
  component container_cell
    port (result_out : out bit);
  end component;
  signal observed : bit := '0';
begin
  configured : component container_cell port map (observed);

  check : process
  begin
    wait for 1 ns;
    assert observed = '1'
      report "FAIL: nested block configuration was not applied"
      severity error;
    assert false report "PASS" severity note;
    wait;
  end process;
end architecture;

configuration nested_component_configuration_batch56_cfg
  of nested_component_configuration_batch56 is
  for sim
    for configured : container_cell
      use entity work.nested_configuration_container(structural);
      for structural
        for child : leaf_cell
          use entity work.nested_configuration_leaf(implementation);
        end for;
      end for;
    end for;
  end for;
end configuration;


-- ==== vhdl_nested_generate_parameter_hides_20261127 ====
-- IEEE 1076-2008 11.8, 12.3: a for-generate nested in another may declare a
-- generate parameter with the name of the enclosing one; inside the inner
-- generate the simple name denotes the inner parameter (it hides the outer
-- one), outside it the outer. Outer i in 1 to 2, inner i in 10 to 11: the
-- inner bodies drive cells 10*o + i - 10 ... with the inner value, and an
-- if-generate in the inner body tests the inner value.
-- Verified on Vivado xsim 2025.2.1 (PASS).
entity vhdl_nested_generate_parameter_hides_20261127 is
end entity;

architecture sim of vhdl_nested_generate_parameter_hides_20261127 is
  type iv is array (0 to 7) of integer;
  signal cells : iv := (others => 0);
  signal outer_seen : iv := (others => 0);
begin
  outer : for i in 1 to 2 generate
    constant o : integer := i;
  begin
    outer_seen(i) <= i;
    inner : for i in 10 to 11 generate
    begin
      cells(2 * (o - 1) + (i - 10)) <= i;
      gi : if i = 11 generate
        cells(4 + 2 * (o - 1) + (i - 10)) <= o * 100 + i;
      end generate;
    end generate;
  end generate;

  check : process
  begin
    wait for 1 ns;
    assert cells(0) = 10 and cells(1) = 11 and cells(2) = 10 and cells(3) = 11
      report "FAIL: inner parameter values" severity failure;
    assert cells(4) = 0 and cells(5) = 111 and cells(6) = 0 and cells(7) = 211
      report "FAIL: inner if-generate" severity failure;
    assert outer_seen(1) = 1 and outer_seen(2) = 2
      report "FAIL: outer parameter values" severity failure;
    report "PASS";
    wait;
  end process;
end architecture;


-- ==== vhdl_nested_open_array_aggregate_batch59 ====
-- Exercise bounds and packed widths for open arrays with array-valued elements.
entity vhdl_nested_open_array_aggregate_batch59 is
end entity;

architecture test of vhdl_nested_open_array_aggregate_batch59 is
    type row_t is array (natural range <>) of integer;
    type rows_t is array (natural range <>) of row_t;
    type bit_rows_t is array (natural range <>) of bit_vector;
    type string_rows_t is array (natural range <>) of string;
    type matrix_t is array (natural range <>, natural range <>) of integer;

    function make_bit_rows return bit_rows_t is
    begin
        return (X"4455", X"6677");
    end function;

    procedure check_bit_rows(constant value : in bit_rows_t) is
    begin
        assert value'left = 0 and value'right = 1 and value'ascending
            report "open bit-vector rows lost their outer index shape"
            severity failure;
        assert value(0)'left = 0 and value(0)'right = 15
                and value(0)'ascending
            report "function-returned bit-string row bounds were not positional"
            severity failure;
        assert value(0) = X"4455" and value(1) = X"6677"
            report "open bit-vector row widths or values were lost"
            severity failure;
    end procedure;

    signal rows : rows_t(0 to 1)(5 to 6) := (
        0 => (5 => 11, 6 => 12),
        1 => (5 => 21, 6 => 22)
    );
    -- Signal objects must constrain their array subelements (1076-2008 5.3.2.2).
    -- The function result and procedure formal above retain open row bounds.
    signal bit_rows : bit_rows_t(0 to 1)(15 downto 0) := (
        0 => X"4455",
        1 => X"6677"
    );
    signal strings : string_rows_t(0 to 1)(1 to 4) := (
        0 => "ABCD",
        1 => "WXYZ"
    );
    signal matrix : matrix_t(0 to 1, 5 to 6) := (
        (5 => 31, 6 => 32),
        (5 => 41, 6 => 42)
    );
begin
    check: process is
    begin
        rows <= (0 => (5 => 11, 6 => 12), 1 => (5 => 21, 6 => 22));
        bit_rows <= (X"4455", X"6677");
        strings <= (0 => "ABCD", 1 => "WXYZ");
        matrix <= ((5 => 31, 6 => 32), (5 => 41, 6 => 42));
        check_bit_rows(make_bit_rows);
        wait for 1 ns;
        assert rows = (0 => (5 => 11, 6 => 12), 1 => (5 => 21, 6 => 22))
            report "nested open array bounds or row values were lost"
            severity failure;
        assert bit_rows = (0 => X"4455", 1 => X"6677")
            report "open bit-vector element widths were not inferred from rows"
            severity failure;
        assert strings = (0 => "ABCD", 1 => "WXYZ")
            report "open string element widths were not contextually retained"
            severity failure;
        assert matrix = ((5 => 31, 6 => 32), (5 => 41, 6 => 42))
            report "multidimensional named row choices lost their bounds"
            severity failure;
        report "PASS";
        wait;
    end process;
end architecture;


-- ==== vhdl_nested_package_instances ====
-- IEEE 1076-2008 4.9: a package instance declared in a generic package is
-- elaborated once per instance of that package, with its generics. Names
-- through both instances (g1.nb.x) and through the inner one from the
-- outer package's body (nb.x) denote the enclosing instance's copy.
package inner_pkg is
  generic (m : integer);
  constant bc : integer := m * 3;
  signal bs : integer := m;
  function bf(x : integer) return integer;
  impure function read_bs return integer;
end package inner_pkg;

package body inner_pkg is
  function bf(x : integer) return integer is
  begin
    return x + m;
  end function;

  impure function read_bs return integer is
  begin
    return bs;
  end function;
end package body inner_pkg;

package outer_pkg is
  generic (n : integer);
  constant c : integer := n * 100;
  package nb is new work.inner_pkg generic map (m => n + 1);
  function f(x : integer) return integer;
  impure function nested_bs return integer;
end package outer_pkg;

package body outer_pkg is
  function f(x : integer) return integer is
  begin
    return n + x + nb.bc + nb.bf(1);
  end function;

  impure function nested_bs return integer is
  begin
    return nb.bs + nb.read_bs;
  end function;
end package body outer_pkg;

entity nested_package_instances is
end entity;

architecture sim of nested_package_instances is
  package g1 is new work.outer_pkg generic map (n => 1);
  package g2 is new work.outer_pkg generic map (n => 5);
begin
  process
  begin
    -- g1.nb has m = 2, g2.nb has m = 6.
    assert g1.c = 100 and g2.c = 500 report "FAIL c" severity failure;
    assert g1.nb.bc = 6 and g2.nb.bc = 18
      report "FAIL nb.bc " & integer'image(g1.nb.bc) & " "
        & integer'image(g2.nb.bc) severity failure;
    assert g1.nb.bf(0) = 2 and g2.nb.bf(0) = 6
      report "FAIL nb.bf" severity failure;
    -- f: n + x + nb.bc + nb.bf(1)
    assert g1.f(10) = 1 + 10 + 6 + 3 and g2.f(10) = 5 + 10 + 18 + 7
      report "FAIL f " & integer'image(g1.f(10)) & " "
        & integer'image(g2.f(10)) severity failure;
    assert g1.nb.bs = 2 and g2.nb.bs = 6
      report "FAIL nb.bs initial" severity failure;
    g1.nb.bs <= 77;
    wait for 1 ns;
    assert g1.nb.bs = 77 and g2.nb.bs = 6
      report "FAIL nb.bs " & integer'image(g1.nb.bs) & " "
        & integer'image(g2.nb.bs) severity failure;
    assert g1.nb.read_bs = 77 and g2.nb.read_bs = 6
      report "FAIL read_bs" severity failure;
    assert g1.nested_bs = 154 and g2.nested_bs = 12
      report "FAIL nested_bs " & integer'image(g1.nested_bs) & " "
        & integer'image(g2.nested_bs) severity failure;
    report "PASS";
    wait;
  end process;
end architecture;


-- ==== bf_nine_valued_arena_elements ====
-- Arrays of std_ulogic values held as variables keep all nine values of
-- each element (IEEE 1076-2008 16.7 std_ulogic; 6.4.2.3 variables): reads,
-- writes and whole-array copies of 'U', weak and don't-care elements, in a
-- process variable and in a protected type's private variable.
library ieee;
use ieee.std_logic_1164.all;

package bf_nine_valued_arena_elements_pkg is
  subtype byte_t is std_logic_vector(7 downto 0);
  type byte_array is array (0 to 7) of byte_t;
  type store is protected
    procedure put(index : natural; value : byte_t);
    impure function get(index : natural) return byte_t;
  end protected;
end package;

package body bf_nine_valued_arena_elements_pkg is
  type store is protected body
    variable bytes : byte_array := (others => (others => 'U'));
    procedure put(index : natural; value : byte_t) is
    begin
      bytes(index) := value;
    end procedure;
    impure function get(index : natural) return byte_t is
    begin
      return bytes(index);
    end function;
  end protected body;
end package body;

library ieee;
use ieee.std_logic_1164.all;
use work.bf_nine_valued_arena_elements_pkg.all;

entity bf_nine_valued_arena_elements is
end entity;

architecture sim of bf_nine_valued_arena_elements is
  type bit_array is array (0 to 15) of std_logic;
  subtype wide_t is std_logic_vector(99 downto 0);
  type wide_array is array (0 to 3) of wide_t;
  shared variable shared_store : store;
  signal start : boolean := false;
begin
  start <= true after 1 ns;

  process
    variable bits : bit_array := (others => 'U');
    variable copy : bit_array;
    variable bytes : byte_array := (others => "UXLHWZ-1");
    variable element : std_logic;
    variable word : std_logic_vector(7 downto 0);
    variable wide : wide_array := (others => (others => 'U'));
    variable wide_word : wide_t;
    variable errors : natural := 0;
    procedure check(condition : boolean; what : natural) is
    begin
      if not condition then
        report "FAIL " & integer'image(what) severity error;
        errors := errors + 1;
      end if;
    end procedure;
  begin
    -- After initialization (IEEE 1076-2008 14.7.5.2): the work runs in a
    -- simulation cycle.
    wait until start;
    -- Initial 'U' elements read back as 'U'.
    for i in bits'range loop
      element := bits(i);
      check(element = 'U', 1);
    end loop;
    -- Each of the nine values written and read back.
    bits(0) := 'U'; bits(1) := 'X'; bits(2) := '0'; bits(3) := '1';
    bits(4) := 'Z'; bits(5) := 'W'; bits(6) := 'L'; bits(7) := 'H';
    bits(8) := '-';
    check(bits(0) = 'U', 2); check(bits(1) = 'X', 3);
    check(bits(2) = '0', 4); check(bits(3) = '1', 5);
    check(bits(4) = 'Z', 6); check(bits(5) = 'W', 7);
    check(bits(6) = 'L', 8); check(bits(7) = 'H', 9);
    check(bits(8) = '-', 10);
    -- A value moved through a variable keeps its kind.
    for i in 0 to 8 loop
      element := bits(i);
      bits(15 - i) := element;
    end loop;
    check(bits(15) = 'U' and bits(14) = 'X' and bits(10) = 'W' and bits(9) = 'L'
      and bits(8) = 'H' and bits(7) = 'H', 11);
    -- A whole-array copy keeps every element.
    copy := bits;
    for i in bits'range loop
      check(copy(i) = bits(i), 12);
    end loop;
    -- Vectors of nine values.
    word := bytes(3);
    check(word = "UXLHWZ-1", 13);
    bytes(5) := "HLWU-Z10";
    word := bytes(5);
    check(word = "HLWU-Z10", 14);
    check(bytes(5)(7) = 'H' and bytes(5)(4) = 'U', 15);
    -- Through a protected type.
    word := shared_store.get(2);
    check(word = "UUUUUUUU", 16);
    shared_store.put(2, "LHUW-XZ0");
    word := shared_store.get(2);
    check(word = "LHUW-XZ0", 17);
    -- Elements of more than 64 bits.
    wide_word := wide(2);
    check(wide_word(99) = 'U' and wide_word(0) = 'U' and wide_word(64) = 'U', 19);
    wide_word := (others => 'H');
    wide_word(70) := 'U';
    wide_word(3) := 'W';
    wide_word(65) := '-';
    wide(1) := wide_word;
    wide_word := (others => '0');
    wide_word := wide(1);
    check(wide_word(70) = 'U' and wide_word(3) = 'W' and wide_word(65) = '-'
      and wide_word(99) = 'H' and wide_word(0) = 'H', 20);
    wide(3)(80) := 'L';
    check(wide(3)(80) = 'L' and wide(3)(79) = 'U', 21);
    -- Strong values computed from weak ones.
    element := to_x01(bits(6));
    check(element = '0', 18);
    if errors = 0 then
      report "PASS";
    end if;
    wait;
  end process;
end architecture;


-- ==== vhdl_nine_state_access_objects_20261128 ====
-- IEEE 1076-2019 9.3.7, 6.4.2.3, 16.7: an access value designates an
-- object of a nine-valued subtype (std_ulogic, a constrained
-- std_logic_vector subtype, a record with std_logic_vector and std_ulogic
-- elements). An allocator without an initial value gives the object its
-- subtype's default value ('U' for every std_ulogic element, INTEGER'LEFT
-- for an integer element); a qualified allocator gives it the value; reads
-- and writes through p.all, a selected element p.e and an indexed element
-- p.all(i) keep all nine values ('U' 'X' '0' '1' 'Z' 'W' 'L' 'H' '-');
-- DEALLOCATE sets the access variable to null, and a new allocation is a
-- new object. Vivado xsim 2025.2.1 passes every check.
library ieee;
use ieee.std_logic_1164.all;

entity vhdl_nine_state_access_objects_20261128 is
end entity;

architecture sim of vhdl_nine_state_access_objects_20261128 is
  type sl_ptr is access std_ulogic;
  subtype slv4 is std_logic_vector(3 downto 0);
  type slv4_ptr is access slv4;
  type rec_t is record
    n : integer;
    v : std_logic_vector(0 to 4);
    b : std_ulogic;
  end record;
  type rec_ptr is access rec_t;
begin
  process
    variable p, p2 : sl_ptr;
    variable q, q2 : slv4_ptr;
    variable r : rec_ptr;
  begin
    -- access std_ulogic
    p := new std_ulogic;
    assert p.all = 'U' report "FAIL: new std_ulogic default" severity failure;
    p.all := 'Z';
    assert p.all = 'Z' report "FAIL: p.all := 'Z'" severity failure;
    p2 := new std_ulogic'('H');
    assert p2.all = 'H' report "FAIL: new std_ulogic'('H')" severity failure;
    p.all := p2.all;
    assert p.all = 'H' report "FAIL: p.all := p2.all" severity failure;
    p2.all := '-';
    assert p.all = 'H' and p2.all = '-' report "FAIL: two objects" severity failure;
    deallocate(p);
    assert p = null report "FAIL: deallocate(p)" severity failure;
    p := new std_ulogic'('W');
    assert p.all = 'W' report "FAIL: reallocated p" severity failure;
    -- access std_logic_vector(3 downto 0)
    q := new slv4;
    assert q.all = "UUUU" report "FAIL: new slv default" severity failure;
    q.all := "01XZ";
    assert q.all = "01XZ" report "FAIL: q.all := 01XZ" severity failure;
    q.all(2) := 'L';
    assert q.all = "0LXZ" report "FAIL: q.all(2) := 'L'" severity failure;
    assert q(0) = 'Z' and q(3) = '0' report "FAIL: q(i) read" severity failure;
    q2 := new slv4'("WHL-");
    assert q2.all = "WHL-" report "FAIL: new slv4'(WHL-)" severity failure;
    assert to_string(q2.all) = "WHL-" report "FAIL: to_string(q2.all)" severity failure;
    deallocate(q2);
    assert q2 = null report "FAIL: deallocate(q2)" severity failure;
    q2 := new slv4'("1010");
    assert q2.all = "1010" and q.all = "0LXZ" report "FAIL: reallocated q2" severity failure;
    -- access to a record holding std_logic_vector and std_ulogic elements
    r := new rec_t;
    assert r.n = integer'left report "FAIL: new rec_t n default" severity failure;
    assert r.v = "UUUUU" report "FAIL: new rec_t v default" severity failure;
    assert r.b = 'U' report "FAIL: new rec_t b default" severity failure;
    r.all := rec_t'(n => 7, v => "0XZ1H", b => 'L');
    assert r.n = 7 and r.all.v = "0XZ1H" and r.b = 'L' report "FAIL: r.all := aggregate" severity failure;
    r.v(1) := 'W';
    r.b := '-';
    r.all.n := -3;
    assert r.all.v = "0WZ1H" report "FAIL: r.v(1) := 'W'" severity failure;
    assert r.all.b = '-' report "FAIL: r.b := '-'" severity failure;
    assert r.n = -3 report "FAIL: r.all.n := -3" severity failure;
    deallocate(r);
    assert r = null report "FAIL: deallocate(r)" severity failure;
    r := new rec_t'(n => 1, v => "LLHHZ", b => 'X');
    assert r.n = 1 and r.v = "LLHHZ" and r.b = 'X' report "FAIL: reallocated r" severity failure;
    report "p=" & std_ulogic'image(p.all) & " q=" & to_string(q.all)
      & " r.v=" & to_string(r.v);
    report "PASS";
    wait;
  end process;
end architecture;


-- ==== vhdl_now_and_string_formals ====
-- IEEE 1076-2008 16.3 (NOW) and 4.2.2.2: STRING-class procedure formals.
entity vhdl_now_and_string_formals is
end entity;

architecture sim of vhdl_now_and_string_formals is
begin
  process
    variable failures : natural := 0;
    variable checks : natural := 0;

    procedure check(condition : boolean; message : string) is
    begin
      checks := checks + 1;
      if not condition then
        failures := failures + 1;
        report "check failed: " & message severity error;
      end if;
    end procedure;
  begin
    check(now = 0 ns, "time zero");
    wait for 3 ns;
    check(now = 3 ns, "after 3 ns: " & integer'image(now / 1 ns));
    wait for 4 ns;
    check(now > 5 ns and now < 8 ns, "after 7 ns");
    check(checks = 3, "string formal calls");
    if failures = 0 then
      report "PASS";
    else
      report "FAIL " & integer'image(failures) severity error;
    end if;
    wait;
  end process;
end architecture;


-- ==== be_r5_vhdl_null_concatenation ====
-- IEEE 1076-2008 9.2.5, 9.3.2, 15.8: a null string or bit string literal
-- as either operand of "&" yields the other operand, also as a subprogram
-- actual, an allocator value or a constant's initial value whose subtype
-- takes its bounds from it (gate BE R5, next-gate-found entry 64).
entity be_r5_vhdl_null_concatenation is end entity;
architecture a of be_r5_vhdl_null_concatenation is
  type bv_ptr is access bit_vector;
  type s_ptr is access string;
  function len(x : string) return integer is begin return x'length; end;
  function blen(x : bit_vector) return integer is begin return x'length; end;
begin
  process
    variable s : string(1 to 3) := "abc";
    variable b : bit_vector(3 downto 0) := "1010";
    variable c : bit_vector(3 downto 0);
    variable p : bv_ptr;
    variable q : s_ptr;
    constant k : bit_vector := b & "";
    constant k2 : bit_vector := "" & b;
    constant k3 : string := s & "";
    constant k4 : bit_vector := b & x"";
    variable ok : boolean := true;
  begin
    ok := ok and ("" & s) = "abc" and len("" & s) = 3;
    ok := ok and (s & "") = "abc" and len(s & "") = 3;
    ok := ok and blen(b & x"") = 4 and blen(x"" & b) = 4;
    p := new bit_vector'(x"");
    q := new string'("");
    ok := ok and p.all'length = 0 and q.all'length = 0;
    ok := ok and len("") = 0 and blen(b"") = 0;
    c := b & "";
    ok := ok and c = "1010";
    ok := ok and k'length = 4 and k = "1010" and k2'length = 4 and k2 = "1010"
      and k3'length = 3 and k3 = "abc" and k4'length = 4 and k4 = "1010";
    if ok then
      report "PASS";
    else
      report "FAIL" severity error;
    end if;
    wait;
  end process;
end architecture;


-- ==== be_r5_vhdl_null_element_dynamic_slice ====
-- IEEE 1076-2008 5.3.2.2, 8.5: a slice with run-time bounds of an element that
-- is a null array (`memp(i)(k * 4 + 3 downto k * 4)` with elements
-- std_logic_vector(W - 1 downto 0), W = 0, as Xilinx simprim X_RAMB18E1 under
-- its default widths) is an error only when it is evaluated; a case
-- alternative never taken elaborates and runs (gate BE R5). nvc 1.23.1 and
-- Vivado xsim 2025.2.1 print PASS.
library ieee;
use ieee.std_logic_1164.all;
entity be_r5_vhdl_null_element_dynamic_slice is
  generic (W : integer := 0);
end entity;
architecture a of be_r5_vhdl_null_element_dynamic_slice is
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
    rd(d, m, 0);
    assert d(1) = '1' report "FAIL" severity failure;
    report "PASS";
    wait;
  end process;
end architecture;


-- ==== be_r5_vhdl_null_element_index ====
-- IEEE 1076-2008 5.3.2.2, 8.4, 10.6.2.1: an element of an array whose
-- elements are null arrays (`std_logic_vector(W - 1 downto 0)` with W = 0, as
-- Xilinx simprim X_RAMB16BWE's parity memory has under its default DATA_WIDTH
-- generics) is a null array; assigning it to a one-element target is an error
-- only when the assignment executes, and a case alternative never taken
-- elaborates and runs (gate BE R5). nvc 1.23.1 and Vivado xsim 2025.2.1 print
-- "R11 '1' len 0".
library ieee;
use ieee.std_logic_1164.all;
entity be_r5_vhdl_null_element_index is
  generic (W : integer := 0);
end entity;
architecture a of be_r5_vhdl_null_element_index is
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
    rd(d, m, 0);
    assert d(1) = '1' and m(1)'length = 0 report "FAIL" severity failure;
    report "PASS";
    wait;
  end process;
end architecture;


-- ==== be_r5_vhdl_null_element_index_inout_actual ====
-- IEEE 1076-2008 8.4, 5.3.2.2: an index of an element that is a null array
-- (`memp(i)(0)`, elements std_logic_vector(W - 1 downto 0), W = 0) as the
-- actual of an inout formal is an error only when the call evaluates it; a
-- case alternative never taken elaborates and runs (Xilinx simprim X_RAMB*
-- prcd_write_ram_col(.., memp(p)(0)) under default widths, gate BE R5).
-- nvc 1.23.1 and Vivado xsim 2025.2.1 print PASS.
library ieee;
use ieee.std_logic_1164.all;
entity be_r5_vhdl_null_element_index_inout_actual is
  generic (W : integer := 0);
end entity;
architecture a of be_r5_vhdl_null_element_index_inout_actual is
  type par_t is array (3 downto 0) of std_logic_vector(W - 1 downto 0);
  procedure wr(constant dip : in std_logic; variable memp_proc : inout std_logic) is
  begin
    memp_proc := dip;
  end procedure;
begin
  process
    variable memp : par_t;
    variable i : integer := 2;
    variable sel : integer := 0;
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


-- ==== be_vhdl_null_allocator_literal ====
-- `new bit_vector'("")` designates a null array: a string literal of no
-- characters whose context leaves its range open has the index subtype's
-- 'LEFT, NATURAL'LEFT = 0, in its ascending direction (IEEE 1076-2008 9.3.2,
-- 9.3.3.3, 9.3.7), so 'LENGTH is 0. (Vivado xsim 2025.2.1 stops on the
-- read through r instead.)
entity be_vhdl_null_allocator_literal is
end entity;
architecture a of be_vhdl_null_allocator_literal is
begin
  process
    type bp is access bit_vector;
    variable r : bp;
  begin
    r := new bit_vector'("");
    if r'length = 0 and r'left = 0 and r'ascending then
      report "PASS";
    else
      report "FAIL";
    end if;
    wait;
  end process;
end architecture;


-- ==== be_vhdl_null_scalar_ranges ====
-- IEEE 1076-2008 5.2.1: a range constraint that defines a null range is
-- compatible with any subtype of its type, so its bounds may lie outside the
-- base subtype (F-K-V31). A loop over a null range runs no iteration
-- (10.10), and 'LOW/'HIGH/'LEFT/'RIGHT/'ASCENDING of a null subtype are its
-- bounds and direction as written (16.2.2). (Vivado xsim 2025.2.1 prints
-- PASS.)
entity be_vhdl_null_scalar_ranges is
end entity;

architecture test of be_vhdl_null_scalar_ranges is
    subtype s1 is natural range -1 downto 0;
    subtype s2 is natural range 5 to -10;
    subtype s3 is bit range '1' to '0';
    subtype s4 is positive range 0 to -1;
    type e is (a, b, c);
    subtype s5 is e range c to a;
    subtype s6 is integer range 10 downto 11;
    type t_null is range 5 to 4;
    type arr is array (s4) of bit;
    constant empty : arr := (others => '0');
begin
    process is
        variable k : integer := 0;
    begin
        for i in s1 loop k := k + 1; end loop;
        for i in s2 loop k := k + 1; end loop;
        for i in s3 loop k := k + 1; end loop;
        for i in s4 loop k := k + 1; end loop;
        for i in s5 loop k := k + 1; end loop;
        for i in s6 loop k := k + 1; end loop;
        for i in t_null loop k := k + 1; end loop;
        if k = 0
            and s1'low = 0 and s1'high = -1
            and s2'left = 5 and s2'right = -10 and s2'ascending
            and s3'left = '1' and s3'right = '0'
            and s5'left = c and s5'right = a
            and s6'low = 11 and s6'high = 10 and not s6'ascending
            and empty'length = 0 then
            report "PASS" severity note;
        else
            report "FAIL" severity error;
        end if;
        wait;
    end process;
end architecture;


-- ==== bf_vhdl_null_compare_value_range_prefix ====
-- A slice compared with a null array (IEEE 1076-2008 9.2.3) whose prefix is
-- a constant of an unconstrained subtype, its range from its value
-- (5.3.2.2), or an alias whose range run time gives.
entity bf_vhdl_null_compare_value_range_prefix is
end entity;

architecture sim of bf_vhdl_null_compare_value_range_prefix is
  subtype T is bit_vector;
  type int_array is array (natural range <>) of integer;
  constant ku : T := bit'('1') & T'("10110100");
  constant ki : int_array := (5, 6, 7, 8, 9);
  constant cn : T(3 to 2) := (others => '1');
  constant cin : int_array(3 to 2) := (others => 1);
  constant c24 : T(2 to 4) := "011";
  function id(v : T) return T is
  begin
    return v;
  end function;
  procedure check(tag : string; got, want : boolean) is
  begin
    assert got = want report tag & ": got " & boolean'image(got) severity failure;
  end procedure;
begin
  process
    procedure u(x : T) is
      alias ax : T(x'range) is x;
    begin
      check("ku(ax'range) = cn", ku(ax'range) = cn, false);
      check("ku(c24'range) /= cn", ku(c24'range) /= cn, true);
      check("ki(ax'range) = cin", ki(ax'range) = cin, false);
      check("ki(c24'range) /= cin", ki(c24'range) /= cin, true);
      check("ax(ax'range) = cn", ax(ax'range) = cn, false);
      check("ku(cn'range) = cn", ku(cn'range) = cn, true);
      check("id(x)(ax'range) /= cn", id(x)(ax'range) /= cn, true);
      check("cn = id(x)(x'range)", cn = id(x)(x'range), false);
    end procedure;
    variable x24 : T(2 to 4) := "101";
  begin
    u(x24);
    report "PASS";
    wait;
  end process;
end architecture;


-- ==== bf_vhdl_null_named_range ====
-- IEEE 1076-2008 16.2.3, 9.3.3.3: a range written as a name (`cs'range`, a
-- subtype name, `x'range`) has the direction of the range it names, also
-- when that range is null (`1 to 0`): an object declared with it is null,
-- and an aggregate whose one choice is such a range is the null string.
entity bf_vhdl_null_named_range is
  generic (n : natural := 0);
end entity;

architecture sim of bf_vhdl_null_named_range is
  subtype s0 is string(1 to n);
  subtype idx is integer range 1 to n;
  constant cs : string := "";
  constant cn : string(1 to n) := (others => 'c');
  signal y : string(cs'range);
  signal yb : bit_vector(cs'range);
  signal z : string(cn'range);
begin
  process
    variable a : string(1 to n) := (s0'range => 'a');
    variable b : string(1 to n) := (cn'range => 'b');
    variable c : string(1 to n) := (idx => 'c');
    variable d : s0 := (s0'reverse_range => 'd');
    variable e : string(idx) := (idx => 'e');
    variable ok : boolean := true;
  begin
    ok := ok and y'length = 0 and yb'length = 0 and z'length = 0;
    ok := ok and a = "" and b = "" and c = "" and d = "" and e = "";
    a := (a'range => 'x');
    ok := ok and a'length = 0;
    if ok then
      report "PASS";
    else
      report "FAIL";
    end if;
    wait;
  end process;
end architecture;


-- ==== bf_vhdl_null_named_range_slice_direction ====
-- An object or alias constrained by a range attribute or a subtype name of
-- a null range has that range's direction, which its bounds do not tell
-- (`3 to 2` is ascending, 5.2.1): its null slices in that direction are
-- legal (8.5). Includes a zero-width port of a generic width.
library ieee;
use ieee.std_logic_1164.all;
entity bf_vhdl_null_named_range_slice_direction_sub is
  generic (W : natural := 0);
  port (d : in std_logic_vector(W downto 1); length : out integer);
end entity;
architecture sim of bf_vhdl_null_named_range_slice_direction_sub is
  function len(v : std_logic_vector) return integer is
  begin
    return v'length;
  end function;
begin
  process
    variable v : std_logic_vector(d'range);
    variable n : integer := W;
  begin
    wait for 1 ns;
    v := d;
    length <= len(v(n downto 1));
    wait;
  end process;
end architecture;

library ieee;
use ieee.std_logic_1164.all;
entity bf_vhdl_null_named_range_slice_direction is
end entity;
architecture sim of bf_vhdl_null_named_range_slice_direction is
  function len(v : bit_vector) return integer is
  begin
    return v'length;
  end function;
  subtype nup is integer range 3 to 2;
  signal snu : bit_vector(3 to 2);
  signal snd : bit_vector(2 downto 3);
  signal w5 : bit_vector(snu'range);
  alias a10 : bit_vector(snd'range) is snu;
  signal z0 : std_logic_vector(0 downto 1);
  signal z4 : std_logic_vector(4 downto 1) := "1010";
  signal l0, l4 : integer := -1;
begin
  u0 : entity work.bf_vhdl_null_named_range_slice_direction_sub
    generic map (W => 0) port map (d => z0, length => l0);
  u4 : entity work.bf_vhdl_null_named_range_slice_direction_sub
    generic map (W => 4) port map (d => z4, length => l4);
  process
    variable p : integer := 2;
    variable q : integer := 4;
    variable vnu : bit_vector(3 to 2);
    variable w3 : bit_vector(nup);
    variable w7 : bit_vector(vnu'reverse_range);
  begin
    wait for 2 ns;
    assert len(w3(3 to 2)) = 0 report "static null slice of a subtype-name range" severity failure;
    assert len(w3(q to p)) = 0 report "run-time null slice of a subtype-name range" severity failure;
    assert len(w5(q to p)) = 0 report "null slice of a range-attribute signal" severity failure;
    assert len(w7(p downto q)) = 0 report "null slice of a reverse-range variable" severity failure;
    assert len(a10(p downto q)) = 0 report "null slice of a range-attribute alias" severity failure;
    assert l0 = 0 and l4 = 4 report "zero-width port: " & integer'image(l0) & " " & integer'image(l4) severity failure;
    report "PASS";
    wait;
  end process;
end architecture;


-- ==== bf_vhdl_null_range_string_aggregate ====
-- IEEE 1076-2008 9.3.3.3: an aggregate's index range in a constrained
-- context is the context's. A STRING aggregate (OTHERS, or a named range
-- choice) initializing an object of a null subtype (string(1 to n) with
-- generic n = 0) is the null string; so is one assigned to it later.
entity bf_vhdl_null_range_string_aggregate is
  generic (n : natural := 0);
end entity;

architecture sim of bf_vhdl_null_range_string_aggregate is
begin
  process
    constant es : string(1 to n) := (others => 'x');
    variable vs : string(1 to n) := (others => ' ');
    variable ok : boolean := true;
    variable s3 : string(1 to n + 3) := (others => 'y');
  begin
    ok := ok and es'length = 0 and vs'length = 0;
    ok := ok and es = "" and vs = es;
    vs := (others => 'z');
    ok := ok and vs'length = 0;
    ok := ok and s3 = "yyy";
    if ok then
      report "PASS";
    else
      report "FAIL es'length=" & integer'image(es'length) & " s3=" & s3;
    end if;
    wait;
  end process;
end architecture;


-- ==== bf_vhdl_null_range_string_signal ====
-- IEEE 1076-2008 9.3.3.3, 14.4.2.5: a signal of a null STRING subtype
-- (string(1 to n), generic n = 0) initialized by an OTHERS aggregate is the
-- null string.
entity bf_vhdl_null_range_string_signal is
  generic (n : natural := 0);
end entity;

architecture sim of bf_vhdl_null_range_string_signal is
  signal ss : string(1 to n) := (others => 'y');
  signal tt : string(1 to n + 2) := (others => 'z');
begin
  process
  begin
    if ss'length = 0 and ss = "" and tt = "zz" and ("[" & ss & "]") = "[]" then
      report "PASS";
    else
      report "FAIL";
    end if;
    wait;
  end process;
end architecture;


-- ==== bf_vhdl_null_slice_other_direction ====
-- A null slice of a STRING (IEEE 1076-2008 8.5) is empty and has the null
-- range's bounds, whatever those bounds are, with no element between them
-- taken. Its range runs the prefix's way: one running the other way is an
-- error, a null slice too (8.5; owner Q-R31-1, runtime_errors/
-- bf_vhdl_null_slice_direction_*).
use std.textio.all;

entity bf_vhdl_null_slice_other_direction is
end entity;

architecture sim of bf_vhdl_null_slice_other_direction is
  function mkn(n : integer; l : integer) return string is
    variable r : string(n to n + l - 1) := (others => 'z');
  begin
    return r;
  end function;
  -- A null range may end anywhere past its left bound (5.2.1): its bounds
  -- are the ones written, in every place that holds the string.
  function part(s : string; l, r : integer) return string is
  begin
    return s(l to r);
  end function;
  function part_down(s : string; l, r : integer) return string is
  begin
    return s(l downto r);
  end function;
  -- 9.3.2: a null literal ends left of its index subtype's left bound; with
  -- no value there, it runs from the next value to that bound.
  type color is (red, green, blue);
  type by_color is array (color range <>) of bit;
  subtype down is integer range 9 downto 0;
  type by_down is array (down range <>) of bit;
  procedure null_color(b : by_color) is
  begin
    assert b'length = 0 and b'left = green and b'right = red
      report "null literal indexed by an enumeration" severity failure;
  end procedure;
  procedure null_down(b : by_down) is
  begin
    assert b'length = 0 and b'left = 9 and b'right = 10
      report "null literal with a descending index" severity failure;
  end procedure;
begin
  process
    variable failures : natural := 0;
    procedure expect(tag : string; s : string; left, right : integer) is
    begin
      if s'length /= 0 or s'left /= left or s'right /= right then
        report tag & ": got " & integer'image(s'left) & ","
          & integer'image(s'right) & " length " & integer'image(s'length)
          & " '" & s & "', expected " & integer'image(left) & ","
          & integer'image(right) & " length 0" severity error;
        failures := failures + 1;
      end if;
    end procedure;
    procedure p(tag : string; s : string) is
      variable x : string(s'range);
      variable bigd : string(1 to 60) := (others => '-');
      constant k : string := bigd(x'range);
    begin
      expect(tag & " bigd(x'range)", bigd(x'range), s'left, s'right);
      expect(tag & " bigd(s'range)", bigd(s'range), s'left, s'right);
      expect(tag & " constant", k, s'left, s'right);
      expect(tag & " concatenated", bigd(x'range) & "", 1, 0);
    end procedure;
    variable vn : string(5 to 4);
    -- The bounds a string is held with: 'LEFT, 'RIGHT, 'LOW, 'HIGH,
    -- 'REVERSE_RANGE.
    procedure held(tag : string; s : string; left, right : integer) is
      variable low : integer := left;
      variable high : integer := right;
      variable first : integer := right;
      constant copy : string := s;
      constant same : string := string'(s);
    begin
      if s'ascending = false then
        low := right;
        high := left;
      end if;
      for i in s'reverse_range loop
        first := i;
        exit;
      end loop;
      if s'left /= left or s'right /= right or s'low /= low
        or s'high /= high or first /= right
        or copy'left /= left or copy'right /= right
        or same'left /= left or same'right /= right then
        report tag & ": got " & integer'image(s'left) & ","
          & integer'image(s'right) & ", low " & integer'image(s'low)
          & ", high " & integer'image(s'high) & ", constants "
          & integer'image(copy'left) & "," & integer'image(copy'right) & " "
          & integer'image(same'left) & "," & integer'image(same'right)
          & ", expected " & integer'image(left) & ","
          & integer'image(right) severity error;
        failures := failures + 1;
      end if;
    end procedure;
    variable up : string(1 to 9) := "abcdefghi";
    variable down : string(9 downto 1) := "abcdefghi";
    variable l : line;
    variable two : integer := 2;
    variable calls : integer := 0;
    impure function next_bound(b : integer) return integer is
    begin
      calls := calls + 1;
      return b;
    end function;
    procedure right_bounds is
      constant qualified : string := string'(part(up, 4, 6));
      constant qualified_down : string := string'(part_down(down, 6, 4));
      constant qualified_null : string := string'(part(up, 6, two));
    begin
      held("qualified constant", qualified, 4, 6);
      held("qualified descending constant", qualified_down, 6, 4);
      held("qualified null constant", qualified_null, 6, 2);
      held("null slice", up(6 to two), 6, 2);
      held("null descending slice", down(two downto 7), 2, 7);
      held("null result", part(up, 6, two), 6, 2);
      held("null descending result", part_down(down, two, 7), 2, 7);
      held("slice", up(two to 5), 2, 5);
      held("descending slice", down(5 downto two), 5, 2);
      held("null minimum", minimum(part(up, 6, two), up(1 to 3)), 6, 2);
      l := new string'(up(6 to two));
      held("null designated string", l.all, 6, 2);
      deallocate(l);
      l := new string(7 to two);
      held("null allocated subtype", l.all, 7, 2);
      deallocate(l);
      l := new string'(part_down(down, 5, two));
      held("designated string", l.all, 5, 2);
      deallocate(l);
      held("bounds with a call", up(next_bound(3) to next_bound(5)), 3, 5);
      if calls /= 2 then
        report "a slice's bounds were evaluated " & integer'image(calls)
          & " times in all, expected 2" severity error;
        failures := failures + 1;
      end if;
    end procedure;
  begin
    null_color("");
    null_down("");
    p("function result", mkn(5, 0));
    p("variable", vn);
    p("function result again", mkn(30, 0));
    right_bounds;
    assert failures = 0 report "FAIL" severity failure;
    report "PASS";
    wait;
  end process;
end architecture;
