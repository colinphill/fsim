-- fsim: top=vhdl_alias_unconstrained_formal(a) top=m45_architecture_local_package_objects(t) top=bf_vhdl_array_conversion_element_ranges top=bf_vhdl_array_extrema top=bf_vhdl_array_shape_conversions top=d8_array_range_segment(test) top=m40_array_of_string_variable(test) top=m41_array_of_string_constant(test) top=vhdl_array_length_matching(sim) top=vhdl_array_ordering_prefix(a) top=vhdl_batch57_array_segment_context_20261013(test) top=vhdl_batch57_array_valued_range_choice_20261013(test) top=vhdl_assertion_sensitivity(a) top=bf_vhdl_assigned_value_side_effects top=bf_vhdl_attribute_first_dimension top=bf_vhdl_attribute_prefix_sensitivity top=e2_attribute_use_visibility(rtl) top=vhdl_attribute_entity_name_lists(sim) top=vhdl_base_attribute_analyzed_type(test) top=be1_vhdl_nested_generate_scope(a) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- Topic file: 20 self-checking designs, each run as its own top (run_compliance.cmake).

-- ==== vhdl_alias_unconstrained_formal ====
-- IEEE 1076-2008 6.6.2: an object alias of a formal of an unconstrained
-- array type, with no subtype indication or with the unconstrained type mark,
-- views the object with the object's own index ranges (c) 1), 2)); an
-- attribute of the alias is that of the object (d)), and an element of the
-- alias is the matching element of the object (e)). The formal's index range
-- is its actual's (4.2.2.2, 5.3.2.2): a string literal actual of BIT_VECTOR
-- has NATURAL'LEFT to NATURAL'LEFT + 3 ascending, 0 to 3 (9.3.2).
entity vhdl_alias_unconstrained_formal is
end entity;

architecture a of vhdl_alias_unconstrained_formal is
  -- the number of '1' elements, counted through each alias
  function ones(a : bit_vector) return integer is
    alias c is a;
    alias d : bit_vector is a;
    variable n : integer := 0;
  begin
    for i in c'range loop
      if c(i) = '1' then
        n := n + 1;
      end if;
    end loop;
    for i in d'range loop
      if d(i) = '1' then
        n := n + 10;
      end if;
    end loop;
    for i in c'reverse_range loop
      if d(i) = '1' then
        n := n + 100;
      end if;
    end loop;
    return n;
  end function;

  -- the bounds and length of the formal, read through its aliases
  function shape(a : bit_vector) return integer is
    alias c is a;
    alias d : bit_vector is a;
  begin
    assert c'length = a'length and d'length = a'length severity failure;
    assert c'left = a'left and d'right = a'right severity failure;
    assert c'ascending = a'ascending and d'ascending = a'ascending
      severity failure;
    return c'left * 100 + c'right * 10 + d'length;
  end function;

  procedure fill(variable v : out bit_vector) is
    alias c is v;
  begin
    for i in c'range loop
      c(i) := '1';
    end loop;
  end procedure;

  constant word : bit_vector(7 downto 0) := "01101001";
begin
  process
    variable w : bit_vector(3 downto 0) := "0000";
  begin
    assert ones("0110") = 222 severity failure;
    assert ones(word) = 444 severity failure;
    assert ones(word(7 downto 4)) = 222 severity failure;
    -- "0110": 0 to 3, length 4.
    assert shape("0110") = 34 severity failure;
    -- word(6 downto 4): 6 downto 4, length 3.
    assert shape(word(6 downto 4)) = 643 severity failure;
    fill(w);
    assert w = "1111" severity failure;
    report "PASS";
    wait;
  end process;
end architecture;


-- ==== m45_architecture_local_package_objects ====
-- IEEE 1076-2008 4.7, 14.4.2.1, 14.5.2: a package declared in an
-- architecture or block declarative part is elaborated with that region,
-- so its signals and shared variables are objects of each elaboration of
-- the region: each instance of the leaf has its own lp.ps and lp.sv, and
-- a block's local package its own. F-K-V156 (with F-K-V149). Vivado xsim
-- 2025.2.1 does not simulate a package declared in an architecture
-- ("not supported yet"), so the values follow the LRM text.
entity m45_architecture_local_package_objects_leaf is
  generic (seed : integer);
  port (o_ps : out bit; o_count : out integer);
end entity;

architecture a of m45_architecture_local_package_objects_leaf is
  package lp is
    constant k : integer := 7;
    signal ps : bit := '1';
    type counter is protected
      procedure inc (by : integer);
      impure function get return integer;
    end protected;
    shared variable sv : counter;
  end package;
  package body lp is
    type counter is protected body
      variable n : integer := 0;
      procedure inc (by : integer) is begin n := n + by; end procedure;
      impure function get return integer is begin return n; end function;
    end protected body;
  end package body;
begin
  process
  begin
    if seed = 1 then
      lp.ps <= '0';
    end if;
    lp.sv.inc(seed * lp.k);
    wait for 1 ns;
    o_ps <= lp.ps;
    o_count <= lp.sv.get;
    wait;
  end process;
end architecture;

entity m45_architecture_local_package_objects is
end entity;

architecture t of m45_architecture_local_package_objects is
  signal p1, p2, pb : bit;
  signal c1, c2 : integer;
begin
  u1 : entity work.m45_architecture_local_package_objects_leaf
    generic map (seed => 1) port map (o_ps => p1, o_count => c1);
  u2 : entity work.m45_architecture_local_package_objects_leaf
    generic map (seed => 2) port map (o_ps => p2, o_count => c2);
  b : block
    package bp is
      signal flag : bit := '0';
    end package;
  begin
    bp.flag <= '1' after 1 ns;
    pb <= bp.flag;
  end block;
  process
  begin
    wait for 2 ns;
    assert p1 = '0' and p2 = '1'
      report "FAIL: each instance has its own lp.ps" severity failure;
    assert c1 = 7 and c2 = 14
      report "FAIL: each instance has its own lp.sv" severity failure;
    assert pb = '1' report "FAIL: block-local package signal" severity failure;
    report "PASS";
    wait;
  end process;
end architecture;


-- ==== bf_vhdl_array_conversion_element_ranges ====
-- IEEE 1076-2008 9.3.6: array types are closely related when their element types are; the element subtypes may
-- differ in range, and each element of the result belongs to the target's.
entity bf_vhdl_array_conversion_element_ranges is
end entity;

architecture sim of bf_vhdl_array_conversion_element_ranges is
  type colour is (red, orange, yellow, green, blue);
  subtype warm is colour range red to yellow;
  type plain is array (0 to 3) of integer;
  type naturals is array (3 downto 0) of natural;
  type small is array (1 to 4) of integer range 0 to 100;
  type colours is array (0 to 2) of colour;
  type warms is array (0 to 2) of warm;
  type reals is array (0 to 1) of real;
  type positive_reals is array (0 to 1) of real range 0.0 to 10.0;
  type many is array (0 to 99) of integer;
  type many_small is array (0 to 99) of natural range 0 to 99;
  type grid is array (0 to 1, 0 to 2) of integer;
  type small_grid is array (0 to 1, 0 to 2) of natural;
  signal s : plain := (1, 2, 3, 4);
  signal n : naturals;
  function sum(v : naturals) return integer is
    variable total : integer := 0;
  begin
    for i in v'range loop
      total := total * 10 + v(i);
    end loop;
    return total;
  end function;
begin
  n <= naturals(s);
  process
    variable p : plain := (5, 6, 7, 8);
    variable a : small;
    variable c : colours := (red, yellow, orange);
    variable h : warms;
    variable r : reals := (1.5, 2.5);
    variable q : positive_reals;
    variable b : many;
    variable d : many_small;
    variable g : grid := ((1, 2, 3), (4, 5, 6));
    variable f : small_grid;
  begin
    wait for 1 ns;
    assert n(3) = 1 and n(0) = 4 report "signal" severity failure;
    for round in 1 to 200 loop
      a := small(p);
      assert a(1) = p(0) and a(4) = 8 report "small" severity failure;
      p := plain(a);
      assert sum(naturals(p)) = p(0) * 1000 + 678 report "argument" severity failure;
      h := warms(c);
      assert h(0) = red and h(1) = yellow and h(2) = orange report "colours" severity failure;
      q := positive_reals(r);
      assert q(0) = 1.5 and q(1) = 2.5 report "reals" severity failure;
      for i in b'range loop
        b(i) := (i * 7 + round) mod 100;
      end loop;
      d := many_small(b);
      assert d(0) = round mod 100 and d(99) = (693 + round) mod 100 report "many" severity failure;
      f := small_grid(g);
      assert f(0, 0) = 1 and f(1, 2) = 6 report "grid" severity failure;
      p(0) := round mod 10;
    end loop;
    report "PASS";
    wait;
  end process;
end architecture;


-- ==== bf_vhdl_array_extrema ====
-- MINIMUM(L, R) and MAXIMUM(L, R) of a one-dimensional array type order
-- their operands with the type's "<" (IEEE 1076-2008 5.3.2.4, 9.2.3): element
-- by element from the left, each by its own type.
library ieee;
use ieee.std_logic_1164.all;

entity bf_vhdl_array_extrema is end entity;

architecture test of bf_vhdl_array_extrema is
  type numbers is array (natural range <>) of integer;
  type colour is (red, green, blue);
  type colours is array (natural range <>) of colour;
  signal low : numbers(0 to 2) := (1, -2, 3);
  signal high : numbers(5 downto 3) := (1, 2, -3);
  signal negative : integer_vector(0 to 1) := (-1, 5);
  signal positive : integer_vector(0 to 1) := (1, -5);
  signal warm : colours(0 to 1) := (green, blue);
  signal cold : colours(0 to 1) := (blue, red);
  signal unknown : std_ulogic_vector(0 to 1) := "X1";
  signal known : std_ulogic_vector(0 to 1) := "0Z";
  signal first : string(1 to 3) := "abc";
  signal second : string(1 to 3) := "abd";
  signal short : string(4 to 5) := "ab";

  impure function longer(a, b : string) return string is
  begin
    return maximum(a, b);
  end function;
begin
  process
    variable n : numbers(0 to 2);
    variable v : integer_vector(0 to 1);
    variable c : colours(0 to 1);
    variable l : std_ulogic_vector(0 to 1);
    variable s : string(1 to 3);
  begin
    wait for 1 ns;
    n := maximum(low, high);
    assert n = (1, 2, -3) report "maximum of integers" severity failure;
    n := minimum(low, high);
    assert n = (1, -2, 3) report "minimum of integers" severity failure;
    v := maximum(negative, positive);
    assert v = (1, -5) report "maximum with a negative left" severity failure;
    v := minimum(negative, positive);
    assert v = (-1, 5) report "minimum with a negative left" severity failure;
    c := maximum(warm, cold);
    assert c = (blue, red) report "maximum of enumerations" severity failure;
    c := minimum(warm, cold);
    assert c = (green, blue) report "minimum of enumerations" severity failure;
    -- 'X' is left of '0' in STD_ULOGIC.
    l := maximum(unknown, known);
    assert l = "0Z" report "maximum of logic" severity failure;
    l := minimum(unknown, known);
    assert l = "X1" report "minimum of logic" severity failure;
    s := maximum(first, second);
    assert s = "abd" report "maximum of strings" severity failure;
    s := minimum(first, second);
    assert s = "abc" report "minimum of strings" severity failure;
    -- A proper prefix is less than the longer array.
    assert minimum(first, short) = "ab" report "minimum of a prefix" severity failure;
    assert maximum(short, first) = "abc" report "maximum of a prefix" severity failure;
    assert longer(short, "b") = "b" report "maximum in a function" severity failure;
    assert longer(short, "a" & short) = "ab" report "maximum of a longer string" severity failure;
    assert maximum(first, "abc" & short) = "abcab" report "maximum of a concatenation" severity failure;
    report "PASS";
    wait;
  end process;
end architecture;


-- ==== bf_vhdl_array_shape_conversions ====
-- An array value converts to a subtype of the same lengths in every dimension
-- whatever its bounds and directions, element by element from the left; a
-- mismatch in a statement that is not executed is no error (IEEE 1076-2008
-- 9.3.6, 10.6.2.1).
entity bf_vhdl_array_shape_conversions is
end entity;

architecture test of bf_vhdl_array_shape_conversions is
  type grid is array (natural range <>, natural range <>) of integer;
  subtype two_by_three is grid(0 to 1, 0 to 2);
  subtype three_by_two is grid(0 to 2, 0 to 1);
  subtype moved is grid(5 downto 4, 7 to 9);
  type holder is record
    cells : two_by_three;
  end record;

  function corner (value : two_by_three) return integer is
  begin
    return value(1, 2);
  end function;
  function rebound (value : grid) return two_by_three is
  begin
    return value;
  end function;
  procedure fill (variable value : out two_by_three) is
  begin
    value := ((7, 8, 9), (10, 11, 12));
  end procedure;

  signal source : moved := ((1, 2, 3), (4, 5, 6));
  signal sink : two_by_three;
begin
  sink <= source;

  process
    variable here : two_by_three;
    variable there : moved;
    variable other : three_by_two := ((1, 2), (3, 4), (5, 6));
    variable kept : holder;
    variable never : boolean := false;
  begin
    there := ((1, 2, 3), (4, 5, 6));
    here := there;
    assert here(0, 2) = 3 and here(1, 0) = 4 report "assignment" severity failure;
    assert corner(there) = 6 report "actual" severity failure;
    assert rebound(there)(1, 1) = 5 report "result" severity failure;
    fill(there);
    assert there(5, 7) = 7 and there(4, 9) = 12 report "out actual" severity failure;
    kept := (cells => there);
    assert kept.cells(1, 2) = 12 report "element" severity failure;
    if never then
      here := other;
      kept := (cells => other);
    end if;
    wait for 1 ns;
    assert sink(0, 0) = 1 and sink(1, 2) = 6 report "signal" severity failure;
    report "PASS";
    wait;
  end process;
end architecture;


-- ==== d8_array_range_segment ====
-- IEEE 1076-2008 9.3.3.3: an element association whose choices are discrete
-- ranges may give an expression of the aggregate's own array type, whose
-- elements fill the range. A partial association of a formal by a slice
-- range (6.5.7.1) is checked as an association, not as such an aggregate.
library ieee;
use ieee.std_logic_1164.all;

entity d8_array_range_segment is
end entity;

architecture test of d8_array_range_segment is
  constant c_a : std_logic_vector(11 downto 0) := x"FAE";
  procedure proc (
    signal src : in std_logic_vector(3 downto 0);
    signal dst : out std_logic_vector(3 downto 0)) is
  begin
    dst <= src;
  end procedure;
  signal a : std_logic_vector(3 downto 0) := "1010";
  signal b : std_logic_vector(3 downto 0);
begin
  process
    variable s : std_logic_vector(15 downto 0);
  begin
    s := (15 downto 12 => c_a(11), 11 downto 0 => c_a);
    assert s = x"FFAE" severity failure;
    s := (15 downto 12 => '0', 11 downto 0 => c_a);
    assert s = x"0FAE" severity failure;
    proc(src => a, dst(3 downto 0) => b);
    wait for 1 ns;
    assert b = "1010" severity failure;
    report "PASS";
    wait;
  end process;
end architecture;


-- ==== m40_array_of_string_variable ====
-- IEEE 1076-2008 5.3.2.1, 9.3.3.3, 8.4: a variable of an array type whose
-- element subtype is the constrained STRING subtype string(1 to 2) takes
-- the positional aggregate ("ab", "cd") as its initial value: each element
-- is a STRING of two characters. Elements are read, written and indexed.
-- Values verified on Vivado xsim 2025.2.1.
entity m40_array_of_string_variable is
end entity;

architecture test of m40_array_of_string_variable is
    type pair_array is array (0 to 1) of string(1 to 2);
begin
    process
        variable v : pair_array := ("ab", "cd");
    begin
        assert v(0) = "ab" report "v(0)" severity failure;
        assert v(1) = "cd" report "v(1)" severity failure;
        assert v(1)(2) = 'd' report "v(1)(2)" severity failure;
        v(1) := "xy";
        assert v(1) & v(0) = "xyab" report "v after write" severity failure;
        v := (v(1), v(0));
        assert v(0) = "xy" and v(1) = "ab" report "v swapped" severity failure;
        report "A " & v(0) & v(1);
        report "PASS";
        wait;
    end process;
end architecture;


-- ==== m41_array_of_string_constant ====
-- IEEE 1076-2008 5.3.2.1, 9.3.2, 9.3.3.3: the elements of an array of
-- STRING values are STRING values whatever characters they hold; a string
-- literal takes its type from its context, so "01" assigned to an element
-- of STRING type is two CHARACTER values, not two BIT values. Process
-- constants, variables and signals of such types keep those values, and a
-- statically indexed element of a constant (9.4.2) is that STRING value
-- in every read: an operand, an initial value, an actual, a concatenation
-- (constants in a process, an architecture and a package). The same holds
-- for an array of a user CHARACTER array and of a user enumeration type
-- whose literals include '0' and '1' (positions, not bits, 5.2.2.1),
-- also of only two such literals in either order (rbit: '1' is position 0)
-- and of '0', '1' and 'Z' (tbit).
-- Values verified on Vivado xsim 2025.2.1.
package m41_array_of_string_constant_pkg is
    type pair_array is array (0 to 1) of string(1 to 2);
    constant pc : pair_array := ("01", "10");
end package;

use work.m41_array_of_string_constant_pkg.all;

entity m41_array_of_string_constant is
end entity;

architecture test of m41_array_of_string_constant is
    type chars is array (positive range <>) of character;
    type char_pairs is array (0 to 1) of chars(1 to 2);
    type abc is ('a', '0', '1');
    type abc_vector is array (natural range <>) of abc;
    type abc_pairs is array (0 to 1) of abc_vector(1 to 2);
    type rbit is ('1', '0');
    type rbit_vector is array (natural range <>) of rbit;
    type rbit_pairs is array (0 to 1) of rbit_vector(1 to 2);
    type tbit is ('0', '1', 'Z');
    type tbit_vector is array (natural range <>) of tbit;
    type tbit_pairs is array (0 to 1) of tbit_vector(1 to 2);
    constant ac : pair_array := ("ab", "cd");
    constant ab : pair_array := ("01", "10");
    signal sb : pair_array := ("01", "1Z");
    function same(s : string) return string is
    begin
        return s;
    end function;
begin
    process
        constant w : char_pairs := ("ab", "cd");
        constant v : pair_array := ("ab", "cd");
        constant b : pair_array := ("01", "10");
        constant cw : char_pairs := ("01", "10");
        constant ca : abc_pairs := ("01", "10");
        constant rp : rbit_pairs := ("10", "01");
        constant rs : rbit_vector(1 to 2) := "10";
        constant tp : tbit_pairs := ("10", "0Z");
        variable rv : rbit_vector(1 to 2) := "01";
        variable vv : pair_array := ("01", "1Z");
        variable v3 : pair_array;
        variable s : string(1 to 2) := b(1);
    begin
        assert w(1)(2) = 'd' and v(1)(2) = 'd' report "element" severity failure;
        assert v(0) = "ab" and v(1) = "cd" and ac(1) = "cd" report "v" severity failure;
        assert vv(0) & vv(1) = "011Z" report "vv" severity failure;
        assert sb(0) & sb(1) = "011Z" report "sb" severity failure;
        v3 := ("10", "0X");
        assert v3(0) & v3(1) = "100X" report "v3" severity failure;
        v3(1) := "01";
        assert v3(0) & v3(1) = "1001" report "v3 element write" severity failure;
        assert v3(1)(2) = '1' report "v3 character" severity failure;
        -- A statically indexed element of a constant of '0'/'1' strings.
        assert b(1) = "10" and b(0) = "01" report "b static" severity failure;
        assert s = "10" report "b initial value" severity failure;
        assert b(1) & b(0) = "1001" report "b concatenation" severity failure;
        assert same(b(1)) = "10" report "b actual" severity failure;
        assert character'pos(b(1)(1)) = 49 report "b character" severity failure;
        assert ab(1) = "10" and ab(0) = "01" report "ab architecture" severity failure;
        assert pc(1) = "10" and pc(0) = "01" report "pc package" severity failure;
        assert cw(1) = ('1', '0') and cw(0)(2) = '1' report "cw chars" severity failure;
        assert ca(1) = ('1', '0') and abc'pos(ca(1)(1)) = 2 report "ca enumeration" severity failure;
        assert rp(0) = rs and rp(1) = rv and rp(0) = ('1', '0') report "rp equality" severity failure;
        assert rbit'pos(rp(0)(1)) = 0 and rbit'pos(rp(1)(1)) = 1 report "rp element" severity failure;
        assert tp(0) = ('1', '0') and tp(1) = ('0', 'Z') report "tp equality" severity failure;
        assert tbit'pos(tp(1)(2)) = 2 and tbit'pos(tp(0)(1)) = 1 report "tp element" severity failure;
        report "R " & rbit'image(rp(0)(1)) & rbit'image(rp(1)(1)) & " " & tbit'image(tp(1)(2))
            & boolean'image(rp(0) = rs) & boolean'image(tp(1) = ('0', 'Z'));
        report "W " & w(1)(2) & v(1)(2) & v(0) & " " & ac(1)
            & " vv=" & vv(0) & vv(1) & " v3=" & v3(0) & v3(1);
        report "B " & b(1) & b(0) & " " & ab(1) & " " & pc(1) & " " & s;
        report "PASS";
        wait;
    end process;
end architecture;


-- ==== vhdl_array_length_matching ====
-- IEEE 1076-2008 10.5.2.1, 10.6.2.1, 14.4.2.5: array values of the target's
-- length (string and bit-string literals, objects of another direction, a
-- slice whose bounds are known only at run time) are assigned and used as
-- initial values element by element, left to right. The negative cases are
-- the vhdl_array_length_* elaboration-error fixtures. Verified on Vivado
-- xsim 2025.2.1 (PASS).
library ieee; use ieee.std_logic_1164.all;
entity vhdl_array_length_matching is
end entity;

architecture sim of vhdl_array_length_matching is
  signal s : bit_vector(3 downto 0) := "0101";
  signal h : bit_vector(3 downto 0) := x"A";
  constant c : bit_vector(3 downto 0) := "1010";
  signal l : std_logic_vector(3 downto 0) := "01ZX";
begin
  p : process is
    variable v : bit_vector(3 downto 0) := "0011";
    variable w : bit_vector(0 to 3) := "1100";
    variable wide : bit_vector(7 downto 0) := x"A5";
    variable hi : natural;
    variable lv : std_logic_vector(3 downto 0);
  begin
    assert v = "0011" report "variable initializer" severity failure;
    assert s = "0101" report "signal default" severity failure;
    assert h = "1010" report "bit-string signal default" severity failure;
    assert c = "1010" report "constant" severity failure;
    assert l = "01ZX" report "std_logic_vector default" severity failure;
    v := w;
    assert v = "1100" report "object of the same length" severity failure;
    v := x"9";
    assert v = "1001" report "bit-string literal" severity failure;
    lv := "1X0Z";
    assert lv = "1X0Z" report "std_logic_vector literal" severity failure;
    hi := 5 + now / 1 ns;
    v := wide(hi downto 2);
    assert v = "1001" report "slice of run-time bounds" severity failure;
    s <= "1110";
    wait for 0 ns;
    assert s = "1110" report "signal assignment" severity failure;
    report "PASS";
    wait;
  end process;
end architecture;


-- ==== vhdl_array_ordering_prefix ====
-- IEEE 1076-2008 9.2.3: the ordering of two discrete arrays is lexicographic
-- from the leftmost element, and when every element of the shorter operand
-- equals the matching element of the longer one, the shorter (a proper
-- prefix, whose tail is null) is the lesser; "<=" is "<" or "=", ">" is not
-- "<=" and ">=" is not "<". Arrays of different lengths are never equal, but
-- that decides only "=" and "/=", never an ordering. Checked on
-- INTEGER_VECTOR and BIT_VECTOR operands of different lengths, directly, as
-- variables and signals, and through a function whose formals are
-- unconstrained.
entity vhdl_array_ordering_prefix is
end entity;

architecture a of vhdl_array_ordering_prefix is
  function lt(l, r : integer_vector) return boolean is
  begin
    return l < r;
  end function;
  function le(l, r : integer_vector) return boolean is
  begin
    return l <= r;
  end function;
  function gt(l, r : integer_vector) return boolean is
  begin
    return l > r;
  end function;
  function ge(l, r : integer_vector) return boolean is
  begin
    return l >= r;
  end function;
  function bv_lt(l, r : bit_vector) return boolean is
  begin
    return l < r;
  end function;

  signal s3 : integer_vector(0 to 2) := (1, 2, 0);
  signal s2 : integer_vector(0 to 1) := (1, 2);
begin
  process
    variable v3 : integer_vector(0 to 2) := (1, 2, 0);
    variable v2 : integer_vector(0 to 1) := (1, 2);
    variable w3 : integer_vector(0 to 2) := (1, 1, 9);
    variable b3 : bit_vector(0 to 2) := "110";
    variable b2 : bit_vector(0 to 1) := "11";
  begin
    -- (1,2,0) against its proper prefix (1,2).
    assert not lt((1, 2, 0), (1, 2)) severity failure;
    assert not le((1, 2, 0), (1, 2)) severity failure;
    assert gt((1, 2, 0), (1, 2)) severity failure;
    assert ge((1, 2, 0), (1, 2)) severity failure;
    assert lt((1, 2), (1, 2, 0)) severity failure;
    assert le((1, 2), (1, 2, 0)) severity failure;
    assert not gt((1, 2), (1, 2, 0)) severity failure;
    assert not ge((1, 2), (1, 2, 0)) severity failure;
    -- A shorter operand that is no prefix: its leftmost difference decides.
    assert lt((1, 1, 9), (1, 2)) severity failure;
    assert not lt((1, 3), (1, 2, 0)) severity failure;
    -- Direct, on variables and on signals.
    assert not (integer_vector'(1, 2, 0) <= integer_vector'(1, 2))
      severity failure;
    assert not (v3 < v2) and not (v3 <= v2) and (v3 > v2) and (v3 >= v2)
      severity failure;
    assert (v2 < v3) and (v2 <= v3) and not (v2 > v3) and not (v2 >= v3)
      severity failure;
    assert (w3 < v2) and not (v2 < w3) severity failure;
    assert not (s3 < s2) and (s3 > s2) severity failure;
    assert not lt(v3, v2) and lt(v2, v3) severity failure;
    assert not lt(s3, s2) and lt(s2, s3) severity failure;
    assert v3 /= v2 and not (v3 = v2) severity failure;
    -- BIT_VECTOR: "110" > "11" > "10".
    assert not (b3 < b2) and (b2 < b3) and (b3 > b2) severity failure;
    assert not bv_lt("110", "11") and bv_lt("11", "110") severity failure;
    assert bv_lt("10", "110") severity failure;
    report "PASS";
    wait;
  end process;
end architecture;


-- ==== vhdl_batch57_array_segment_context_20261013 ====
entity vhdl_batch57_array_segment_context_20261013 is
end entity;

architecture test of vhdl_batch57_array_segment_context_20261013 is
    type byte_rows is array (2 downto 0) of bit_vector(7 downto 0);
    type integer_array_t is array (positive range <>) of integer;
    function has_integer_vector_shape(value : integer_vector)
        return boolean is
    begin
        return value'left = 0 and value'right = 1 and value'ascending
            and value(0) = 1 and value(1) = 2;
    end function;
begin
    check: process is
        procedure check_shadowed_builtin is
            type integer_vector is array (integer range <>) of integer;
            variable shadowed_builtin : integer_vector(1 to 4);
        begin
            shadowed_builtin :=
                (integer_vector'(11, 12), integer_vector'(13, 14));
            assert shadowed_builtin(1) = 11
                    and shadowed_builtin(2) = 12
                    and shadowed_builtin(3) = 13
                    and shadowed_builtin(4) = 14
                report "qualified shadowing array segments lost their nominal type"
                severity failure;
            assert shadowed_builtin = (11, 12, 13, 14)
                report "a local integer_vector shadow lost comparison context"
                severity failure;
            shadowed_builtin := integer_vector'(
                integer_vector'(21, 22), integer_vector'(23, 24));
            assert shadowed_builtin(1) = 21
                    and shadowed_builtin(2) = 22
                    and shadowed_builtin(3) = 23
                    and shadowed_builtin(4) = 24
                report "nested local qualified array segments lost their shape"
                severity failure;
        end procedure;
        variable flat : integer_vector(1 to 4);
        variable flat_six : integer_vector(1 to 6);
        variable prefix : integer_vector(1 to 2);
        variable rows : byte_rows := (X"03", X"02", X"01");
        variable byte : bit_vector(7 downto 0) := X"ff";
        variable segmented : integer_array_t(1 to 4);
    begin
        prefix := (5, 6);
        flat := (prefix, 9, 8);
        assert flat = (5, 6, 9, 8)
            report "typed positional array segment lost its elements"
            severity failure;

        flat := (integer_vector'(1, 2), integer_vector'(3, 4));
        assert flat = (1, 2, 3, 4)
            report "qualified predefined integer_vector segments lost their shape"
            severity failure;
        assert has_integer_vector_shape(integer_vector'(1, 2))
            report "qualified integer_vector bounds or direction were lost"
            severity failure;

        flat_six := (9, 8, (integer_vector'((1, 2), (3, 4))));
        assert flat_six = (9, 8, 1, 2, 3, 4)
            report "nested qualified positional segments lost their cardinality"
            severity failure;

        check_shadowed_builtin;

        flat := (9, 8, (1, 2));
        assert flat = (9, 8, 1, 2)
            report "untyped positional nested aggregate was not flattened"
            severity failure;

        assert flat /= (prefix, 9)
            report "different positional aggregate lengths compared equal"
            severity failure;

        segmented := (1, 2, 3, 4);
        assert integer_array_t'(segmented(1 to 2), segmented(3 to 4))
            = integer_array_t'(1, 2, 3, 4)
            report "unconstrained aggregate slice segments lost their shape"
            severity failure;

        rows := (rows(1 downto 0), byte);
        assert rows = (X"02", X"01", X"ff")
            report "array-valued segment order was not preserved"
            severity failure;
        report "PASS";
        wait;
    end process;
end architecture;


-- ==== vhdl_batch57_array_valued_range_choice_20261013 ====
entity vhdl_batch57_array_valued_range_choice_20261013 is
end entity;

architecture test of vhdl_batch57_array_valued_range_choice_20261013 is
    type Row_T is array (1 to 2) of character;
    type Rows_T is array (1 to 4) of Row_T;
begin
    check: process is
        variable ascending_left : integer_vector(0 to 1) := (11, 12);
        variable ascending_right : integer_vector(2 to 3) := (21, 22);
        variable ascending_range_result : integer_vector(0 to 3);
        variable ascending_positional_result : integer_vector(0 to 3);
        variable descending_left : integer_vector(4 downto 3) := (31, 32);
        variable descending_right : integer_vector(2 downto 1) := (41, 42);
        variable descending_range_result : integer_vector(4 downto 1);
        variable descending_positional_result : integer_vector(4 downto 1);
        variable source_row : Row_T := ('R', 'S');
        variable nested_result : Rows_T;
    begin
        -- A named range association maps source elements along the range;
        -- its direction must agree with this constrained target context.
        ascending_range_result := (
            0 to 1 => ascending_left,
            2 to 3 => ascending_right
        );
        ascending_positional_result := (ascending_left, ascending_right);
        assert ascending_range_result = ascending_positional_result
            and ascending_range_result(0) = 11
            and ascending_range_result(1) = 12
            and ascending_range_result(2) = 21
            and ascending_range_result(3) = 22
            report "ascending array-valued range associations lost index order"
            severity failure;

        descending_range_result := (
            4 downto 3 => descending_left,
            2 downto 1 => descending_right
        );
        descending_positional_result := (descending_left, descending_right);
        assert descending_range_result = descending_positional_result
            and descending_range_result(4) = 31
            and descending_range_result(3) = 32
            and descending_range_result(2) = 41
            and descending_range_result(1) = 42
            report "descending array-valued range associations lost index order"
            severity failure;

        -- Here the array-valued expression is one array element, not a
        -- segment of the outer Rows_T array. Its descending range is legal
        -- even though the outer array's constrained direction is ascending.
        nested_result := (
            4 downto 3 => source_row,
            others => source_row
        );
        assert nested_result(4) = source_row
            and nested_result(3) = source_row
            and nested_result(2) = source_row
            and nested_result(1) = source_row
            report "descending choice did not repeat the array element"
            severity failure;

        report "PASS";
        wait;
    end process;
end architecture;


-- ==== vhdl_assertion_sensitivity ====
-- IEEE 1076-2008 11.5 and 10.2: a concurrent assertion is sensitive to the
-- longest static prefix of each signal name in its condition, so an event
-- on another element of the same signal does not resume it.
entity vhdl_assertion_sensitivity is
end entity;

architecture a of vhdl_assertion_sensitivity is
  signal v : bit_vector(1 to 3);
begin
  stimulus : process is
  begin
    wait for 1 ns;
    v(2) <= '1';
    wait for 1 ns;
    report "PASS";
    wait;
  end process;

  first_only : assert v(1) = '0' and now = 0 ns
    report "woken by another element" severity error;
end architecture;


-- ==== bf_vhdl_assigned_value_side_effects ====
-- An assignment to a part of an object changes that part alone (IEEE 1076-2008 10.6.2.1): what a function called in the
-- assigned expression writes to the object's other elements is kept.
entity bf_vhdl_assigned_value_side_effects is end entity;
architecture sim of bf_vhdl_assigned_value_side_effects is
  type rows is array (natural range <>) of integer_vector;
begin
  process
    type pointer is access integer_vector;
    type holder is record count : integer; v : integer_vector; end record;
    type holder_pointer is access holder;
    type pair is record a, b : integer; end record;
    type pairs is array (natural range <>) of pair;
    type pairs_pointer is access pairs;
    variable p : pointer := new integer_vector'(0, 0, 0, 0);
    variable r : holder_pointer := new holder'(0, (0, 0, 0, 0));
    variable q : pairs_pointer := new pairs'((0, 0), (0, 0));
    impure function one(n : integer) return integer is
    begin
      p(0) := p(0) + 1;
      r.v(0) := r.v(0) + 1;
      q(0).a := q(0).a + 1;
      q(1).b := q(1).b + 1;
      return n;
    end function;
    impure function two(n : integer) return integer_vector is
      variable result : integer_vector(0 to n - 1) := (others => one(5));
    begin
      return result;
    end function;
    procedure local_rows(n : natural) is
      variable m : rows(0 to 1)(0 to n) := (others => (others => 0));
      impure function change(size : natural) return integer_vector is
        variable result : integer_vector(0 to size - 1) := (others => 6);
      begin
        m(0)(0) := 4;
        m(1)(n) := 8;
        return result;
      end function;
    begin
      m(0)(1 to 2) := change(2);
      assert m(0) = (4, 6, 6, 0) and m(1) = (0, 0, 0, 8) severity failure;
      m(0) := change(n + 1);
      assert m(0) = (6, 6, 6, 6) severity failure;
    end procedure;
  begin
    p(1) := one(9);
    assert p.all = (1, 9, 0, 0) severity failure;
    r.v(1) := one(9);
    assert r.v = (2, 9, 0, 0) severity failure;
    q(0).b := one(7);
    assert q(0) = (3, 7) and q(1) = (0, 3) severity failure;
    p(1 to 2) := two(2);
    assert p(1 to 3) = (5, 5, 0) and p(0) = r.v(0) and p(0) > 3 severity failure;
    r.v(2 to 3) := two(2);
    assert r.v(1 to 3) = (9, 5, 5) and p(0) = r.v(0) severity failure;
    local_rows(3);
    report "PASS";
    wait;
  end process;
end architecture;


-- ==== bf_vhdl_attribute_first_dimension ====
-- The dimension of an array attribute is 1 when it is left out, so A'LENGTH(1)
-- is A'LENGTH (IEEE 1076-2008 16.2.3), also where only run time gives the
-- array's bounds.

entity bf_vhdl_attribute_first_dimension is
end entity;

architecture test of bf_vhdl_attribute_first_dimension is
  type matrix is array (natural range <>, natural range <>) of bit;

  function letters(first : natural) return string is
    variable result : string(first to first + 2) := "abc";
  begin
    return result;
  end function;

  procedure check(s : string; first, size : natural) is
    variable count : natural := 0;
  begin
    assert s'length(1) = size and s'left(1) = first and s'right(1) = first + size - 1
      and s'low(1) = first and s'high(1) = first + size - 1 and s'ascending(1)
      report "bounds of the string" severity failure;
    assert integer'image(s'length(1)) = integer'image(size)
      report "image of the length" severity failure;
    for i in s'range(1) loop
      count := count + (i - first + 1) * (character'pos(s(i)) - character'pos('a') + 1);
    end loop;
    assert count = 14 report "forward " & integer'image(count) severity failure;
    count := 0;
    for i in s'reverse_range(1) loop
      count := count * 10 + character'pos(s(i)) - character'pos('a') + 1;
    end loop;
    assert count = 321 report "backward " & integer'image(count) severity failure;
  end procedure;

  procedure check(m : matrix) is
  begin
    assert m'length(1) = 2 and m'length(2) = 3 and m'left(2) = 5 and m'right(1) = 1
      and m'length = 2
      report "bounds of the matrix" severity failure;
  end procedure;

  signal bits : bit_vector(7 downto 2);
begin
  process
    variable first : natural := 1;
    variable cells : matrix(0 to 1, 5 to 7);
  begin
    wait for 1 ns;
    for i in 1 to 3 loop
      check(letters(first), first, 3);
      first := first + 4;
    end loop;
    check("abc", 1, 3);
    check(cells);
    assert bits'left(1) = 7 and bits'right(1) = 2 and bits'length(1) = 6
      and not bits'ascending(1) report "bounds of the signal" severity failure;
    report "PASS";
    wait;
  end process;
end architecture;


-- ==== bf_vhdl_attribute_prefix_sensitivity ====
-- IEEE 1076-2008 10.2, 11.6: an attribute that denotes no signal gives its
-- prefix to the sensitivity set, so a concurrent assignment that names a
-- signal only there runs at its events; 16.2.4: the last value of a composite
-- signal whose elements change together in one cycle is the one before it.
library ieee;
use ieee.std_logic_1164.all;

entity bf_vhdl_attribute_prefix_sensitivity is
end entity;

architecture sim of bf_vhdl_attribute_prefix_sensitivity is
  impure function at_time return time is
  begin
    return now;
  end function;
  signal p : bit := '0';
  signal v : bit_vector(1 downto 0) := "00";
  signal t_event, t_active, t_last_event, t_last_active, t_part : time := 0 ns;
  signal e : boolean := false;
  signal u : std_ulogic_vector(3 downto 0) := "0000";
begin
  p <= '1' after 3 ns, '0' after 6 ns;
  v <= "01" after 4 ns, "11" after 8 ns;
  e <= p'event;
  t_event <= at_time when p'event else t_event;
  t_active <= at_time when p'active else t_active;
  t_last_event <= at_time when p'last_event = 0 ns else t_last_event;
  t_last_active <= at_time when p'last_active = 0 ns else t_last_active;
  t_part <= at_time when v(0)'event else t_part;

  process
  begin
    u(0) <= '1' after 1 ns, 'Z' after 3 ns;
    u(3) <= '1' after 1 ns, 'W' after 3 ns;
    u(2) <= 'L' after 3 ns;
    wait for 5 ns;
    assert e report "p'event in a concurrent assignment" severity failure;
    assert t_event = 3 ns and t_active = 3 ns and t_last_event = 3 ns and t_last_active = 3 ns
      report "first event" severity failure;
    assert u = "WL0Z" and u'last_value = "1001" report "last value " & to_string(u'last_value) severity failure;
    assert u(0)'last_value = '1' and u(3)'last_value = '1' report "last value of an element" severity failure;
    wait for 5 ns;
    assert t_event = 6 ns and t_active = 6 ns and t_last_event = 6 ns and t_last_active = 6 ns
      report "second event" severity failure;
    assert t_part = 4 ns report "an element's event: " & time'image(t_part) severity failure;
    report "PASS";
    wait;
  end process;
end architecture;


-- ==== e2_attribute_use_visibility ====
-- IEEE 1076-2019 7.2, 12.4: an attribute declared in a package of the
-- library (IEEE VITAL_Timing declares VITAL_Level0, 1076.4) is visible to an
-- attribute specification through a use clause; no parser special case.
library ieee;
use ieee.vital_timing.all;

entity e2_attribute_use_visibility is
  attribute vital_level0 of e2_attribute_use_visibility : entity is true;
end entity;

-- The architecture reads the attribute through the entity's context clause
-- (13.1: the context clause of a primary unit applies to its secondary units).
architecture rtl of e2_attribute_use_visibility is
begin
  process
  begin
    assert e2_attribute_use_visibility'vital_level0
      report "vital_level0 of the entity is not TRUE" severity failure;
    report "PASS";
    wait;
  end process;
end architecture;


-- ==== vhdl_attribute_entity_name_lists ====
-- IEEE 1076-2008 7.2: `others` and `all` are reserved words that stand for
-- the whole entity name list, in any letter case; a named entity takes its
-- own specification, the others take the `others` one; an extended
-- identifier spelled \others\ is an ordinary entity designator.
entity vhdl_attribute_entity_name_lists is
end entity;

architecture sim of vhdl_attribute_entity_name_lists is
  attribute weight : integer;
  attribute tag : integer;
  signal a : bit;
  signal b : bit;
  signal \others\ : bit;
  constant c : integer := 3;
  attribute weight of a : signal is 1;
  attribute weight of \others\ : signal is 7;
  attribute weight of OTHERS : signal is 2;
  attribute tag of ALL : constant is 9;
begin
  process
  begin
    if a'weight /= 1 then
      report "FAIL named entity" severity error;
    elsif b'weight /= 2 then
      report "FAIL others entity" severity error;
    elsif \others\'weight /= 7 then
      report "FAIL extended identifier designator" severity error;
    elsif c'tag /= 9 then
      report "FAIL all entity" severity error;
    else
      report "PASS";
    end if;
    wait;
  end process;
end architecture;


-- ==== vhdl_base_attribute_analyzed_type ====
-- IEEE 1076-2008 16.2.2: T'BASE denotes the base type of T, as the prefix
-- of another attribute (T'BASE'LEFT). The base type is that of the type or
-- subtype the prefix denotes (12.3, 12.4), whatever its simple name: the
-- design's own NATURAL (an integer type, 5.2.3.1: its anonymous base type
-- has a range that includes 5 to 10) is not STD.STANDARD's, whose base is
-- INTEGER. The base type of an enumeration or floating subtype is its
-- type, so 'LOW, 'HIGH, 'SUCC and 'POS of the base give the whole type's
-- values. Names are written through a package that is not made directly
-- visible (its operators are named by expanded names, 4.5.2).
package vhdl_base_attribute_analyzed_type_pkg is
  type natural is range 5 to 10;
  subtype small is natural range 6 to 7;
  type color is (red, green, blue, white);
  subtype warm is color range green to blue;
  type level is range 1.5 to 9.5;
  subtype mid is level range 2.0 to 3.0;
end package;

use work.vhdl_base_attribute_analyzed_type_pkg;

entity vhdl_base_attribute_analyzed_type is
end entity;

architecture test of vhdl_base_attribute_analyzed_type is
begin
  process
    variable c : vhdl_base_attribute_analyzed_type_pkg.color;
  begin
    assert vhdl_base_attribute_analyzed_type_pkg.natural'pos(
        vhdl_base_attribute_analyzed_type_pkg.natural'base'low) <= 5
      and vhdl_base_attribute_analyzed_type_pkg.natural'pos(
        vhdl_base_attribute_analyzed_type_pkg.natural'base'high) >= 10
      report "base of the design NATURAL" severity failure;
    assert vhdl_base_attribute_analyzed_type_pkg.natural'pos(
        vhdl_base_attribute_analyzed_type_pkg.small'base'low) <= 5
      and vhdl_base_attribute_analyzed_type_pkg.natural'pos(
        vhdl_base_attribute_analyzed_type_pkg.small'base'high) >= 10
      report "base of a subtype of the design NATURAL" severity failure;
    assert natural'base'low = integer'low and positive'base'high = integer'high
      report "base of STD.STANDARD NATURAL and POSITIVE" severity failure;
    c := vhdl_base_attribute_analyzed_type_pkg.warm'base'low;
    assert vhdl_base_attribute_analyzed_type_pkg.color'pos(c) = 0
      report "warm'base'low" severity failure;
    c := vhdl_base_attribute_analyzed_type_pkg.warm'base'high;
    assert vhdl_base_attribute_analyzed_type_pkg.color'pos(c) = 3
      report "warm'base'high" severity failure;
    c := vhdl_base_attribute_analyzed_type_pkg.warm'base'succ(
      vhdl_base_attribute_analyzed_type_pkg.blue);
    assert vhdl_base_attribute_analyzed_type_pkg.color'pos(c) = 3
      report "warm'base'succ" severity failure;
    assert vhdl_base_attribute_analyzed_type_pkg.warm'base'pos(
      vhdl_base_attribute_analyzed_type_pkg.white) = 3
      report "warm'base'pos" severity failure;
    assert vhdl_base_attribute_analyzed_type_pkg.">="(
        vhdl_base_attribute_analyzed_type_pkg.mid'base'high, 9.5)
      report "base of a floating subtype" severity failure;
    report "PASS";
    wait;
  end process;
end architecture;


-- ==== be1_vhdl_nested_generate_scope ====
-- IEEE 1076-2019 14.5.3, 11.8, 12.1: a generate statement body nested in
-- another sees the declarations of the enclosing body of its own iteration
-- (each iteration elaborates its declarations afresh).
entity be1_vhdl_nested_generate_scope is
end entity be1_vhdl_nested_generate_scope;

architecture a of be1_vhdl_nested_generate_scope is
  type int_array is array (natural range <>) of integer;
  signal results : int_array(0 to 5) := (others => -1);
begin
  outer : for i in 0 to 2 generate
    constant base : integer := i * 100;
    signal s : integer := i * 10;
  begin
    picked : if i mod 2 = 0 generate
      inner : for j in 0 to 1 generate
        constant c : integer := base + j;
      begin
        results(i * 2 + j) <= c + s;
      end generate inner;
    else generate
      inner2 : for j in 0 to 1 generate
      begin
        results(i * 2 + j) <= base + s + j + 1000;
      end generate inner2;
    end generate picked;
  end generate outer;

  process
  begin
    wait for 1 ns;
    if results = (0, 1, 1110, 1111, 220, 221) then
      report "PASS";
    else
      report "FAIL: " & integer'image(results(0)) & " "
        & integer'image(results(1)) & " " & integer'image(results(2)) & " "
        & integer'image(results(3)) & " " & integer'image(results(4)) & " "
        & integer'image(results(5)) severity failure;
    end if;
    wait;
  end process;
end architecture a;
