-- fsim: top=vhdl_dynamic_subtype_default_left_20261127(test) top=vhdl_elab_signal_attributes_declarative(sim) top=bf_vhdl_element_event_sensitivity top=bf_vhdl_element_runtime_slice_assignment(t) top=bf_vhdl_element_stable_quiet top=bf_vhdl_element_subtype_values top=d8_element_generic_bound(test) top=element_constraints(sim) top=s04_entity_attr(t) top=be_v28_entity_record_array_parts(t) top=vhdl_entity_generic_actual_range_batch58_20261013(sim) top=enum_index_arrays(sim) top=bf_vhdl_enumeration_bounds_of_records_and_allocators(sim) top=bf_vhdl_enumeration_index_runtime_slice(sim) top=bf_vhdl_enumeration_index_static_view_and_bounds(sim) top=bf_vhdl_enumeration_subtype_assignments_in_range(sim) top=bf_vhdl_enumeration_view_direction_and_bound_index(sim) top=vhdl_enumeration_string_literal_width(sim) top=environment_tee_and_flush(sim) top=bf_r5_equal_instances_path_names(tb) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- Topic file: 20 self-checking designs, each run as its own top (run_compliance.cmake).

-- ==== vhdl_dynamic_subtype_default_left_20261127 ====
-- IEEE 1076-2008 6.4.2.4, 14.4.2.1, 5.2.1: a variable declared without an
-- initial value takes the leftmost value of its subtype, T'LEFT, whose
-- bounds are evaluated when the subtype declaration, or the declaration of
-- the variable with its own range constraint, is elaborated (from a
-- variable or a formal here). Values verified on Vivado xsim 2025.2.1,
-- except g_inline: xsim returns 0 for a function variable with its own
-- dynamic range constraint, against 6.4.2.4 (its T'LEFT is lo).
entity vhdl_dynamic_subtype_default_left_20261127 is
end entity;

architecture test of vhdl_dynamic_subtype_default_left_20261127 is
  function g_inline(lo : integer) return integer is
    variable v : integer range lo to 10;
  begin
    return v;
  end function;
  function g_named(lo : integer) return integer is
    subtype s is integer range lo to 10;
    variable v : s;
  begin
    return v;
  end function;
begin
  process
    variable h : integer := 3;
    variable y : integer range h to 10;
    variable r : integer;
  begin
    assert y = 3 report "y = " & integer'image(y) severity failure;
    r := g_named(h);
    assert r = 3 report "g_named(h) = " & integer'image(r) severity failure;
    r := g_named(5);
    assert r = 5 report "g_named(5) = " & integer'image(r) severity failure;
    r := g_inline(h);
    assert r = 3 report "g_inline(h) = " & integer'image(r) severity failure;
    r := g_inline(5);
    assert r = 5 report "g_inline(5) = " & integer'image(r) severity failure;
    report "PASS";
    wait;
  end process;
end architecture;


-- ==== vhdl_elab_signal_attributes_declarative ====
-- IEEE 1076-2008 14.4.1, 16.2.2, 16.2.3: an attribute of a signal's subtype
-- ('LENGTH, 'RANGE, 'SUBTYPE, 'HIGH) reads no value of the signal, so it may
-- appear in the declarative items of the architecture and of a process.
-- Expected values from the LRM; not verified on a commercial simulator.
entity vhdl_elab_signal_attributes_declarative is
end entity;

architecture sim of vhdl_elab_signal_attributes_declarative is
  signal s : bit_vector(3 downto 0) := "1010";
  constant width : integer := s'length;
  subtype same is bit_vector(s'range);
begin
  process
    variable v : bit_vector(s'length - 1 downto 0);
    variable w : integer := s'length;
    variable x : s'subtype;
    variable y : same;
    variable top : integer := s'high;
  begin
    assert v'length = 4 and w = 4 and x'length = 4 and y'left = 3
      severity failure;
    assert width = 4 and top = 3 severity failure;
    report "PASS";
    wait;
  end process;
end architecture;


-- ==== bf_vhdl_element_event_sensitivity ====
-- IEEE 1076-2008 10.2, 16.2.4: a statement that reads 'EVENT of an element or a slice of a signal waits on that element
-- or slice, not on the whole signal.
library ieee;
use ieee.std_logic_1164.all;

entity bf_vhdl_element_event_sensitivity is
end entity;

architecture sim of bf_vhdl_element_event_sensitivity is
  type pair is record
    clk  : std_ulogic;
    data : bit_vector(1 downto 0);
  end record;
  type words is array (0 to 1) of bit_vector(1 downto 0);
  signal v : bit_vector(3 downto 0) := "0000";
  signal w : words := ("00", "00");
  signal p : pair := ('0', "00");
  signal quiet0, quiet1, slice, nested, edge, listed : natural := 0;

  procedure check(name : string; got, want : natural) is
  begin
    assert got = want report name & " ran " & integer'image(got) & " times, expected " & integer'image(want)
      severity failure;
  end procedure;
begin
  v <= "0001" after 3 ns, "0011" after 8 ns, "0111" after 9 ns, "0110" after 14 ns;
  w <= ("00", "10") after 3 ns, ("01", "10") after 8 ns, ("01", "11") after 9 ns;
  p <= ('0', "01") after 3 ns, ('1', "01") after 8 ns, ('1', "11") after 9 ns, ('0', "11") after 14 ns;

  process (all)
    variable n : natural := 0;
  begin
    if now > 0 ns then
      assert v(0)'event severity failure;
      n := n + 1;
    end if;
    quiet0 <= n;
    if v(0)'event then
      null;
    end if;
  end process;

  process (all)
    variable n : natural := 0;
  begin
    if not v(1)'event then
      n := n + 100;
    else
      n := n + 1;
    end if;
    quiet1 <= n;
  end process;

  process (all)
    variable n : natural := 0;
  begin
    if v(3 downto 2)'event then
      n := n + 1;
    else
      n := n + 100;
    end if;
    slice <= n;
  end process;

  process (all)
    variable n : natural := 0;
  begin
    if w(1)(0)'event then
      n := n + 1;
    else
      n := n + 100;
    end if;
    nested <= n;
  end process;

  process (all)
    variable n : natural := 0;
  begin
    if rising_edge(p.clk) then
      n := n + 1;
    else
      n := n + 100;
    end if;
    edge <= n;
  end process;

  process (v)
    variable n : natural := 0;
  begin
    if v(1)'event then
      n := n + 1;
    end if;
    listed <= n;
  end process;

  process
  begin
    wait for 20 ns;
    check("v(0)'event", quiet0, 2);
    check("v(1)'event", quiet1, 101);
    check("v(3 downto 2)'event", slice, 101);
    check("w(1)(0)'event", nested, 101);
    check("rising_edge(p.clk)", edge, 201);
    check("listed", listed, 1);
    report "PASS";
    wait;
  end process;
end architecture;


-- ==== bf_vhdl_element_runtime_slice_assignment ====
-- IEEE 1076-2008 8.4, 8.5, 10.6.2.1: a slice whose bounds are known only
-- when the statement runs, of an element selected by a run-time index, as
-- an assignment target (`m(i)(w - 1 downto 0) := t(i)(w - 1 downto 0)`):
-- the elements of the slice's range are replaced, the others kept; a
-- slice outside the element's index range is an error (not exercised).
-- The bounds come from a function's formals. Found in gate BF P2 (Xilinx
-- simprim init functions): with one body per subprogram the assignment
-- was rejected at elaboration.
-- nvc 1.23.1 and Vivado xsim 2025.2.1 pass.
library ieee;
use ieee.std_logic_1164.all;

entity bf_vhdl_element_runtime_slice_assignment is
end entity;

architecture t of bf_vhdl_element_runtime_slice_assignment is
  type src_t is array (0 to 3) of std_logic_vector(7 downto 0);
  type arr_t is array (0 to 3) of std_logic_vector(7 downto 0);
  type asc_t is array (1 to 2) of bit_vector(1 to 6);

  function init(n : integer; w : integer; s : src_t) return arr_t is
    variable m : arr_t := (others => (others => 'U'));
  begin
    for i in 0 to n - 1 loop
      m(i)(w - 1 downto 0) := s(i)(w - 1 downto 0);
    end loop;
    return m;
  end function;

  function middle(lo, hi : integer) return asc_t is
    variable a : asc_t := (others => (others => '0'));
  begin
    for i in a'range loop
      a(i)(lo to hi) := (lo to hi => '1');
    end loop;
    return a;
  end function;
begin
  p : process is
    constant s : src_t := (x"A5", x"3C", x"0F", x"F0");
    variable m : arr_t;
    variable a : asc_t;
  begin
    m := init(3, 4, s);
    assert m(0) = "UUUU0101" and m(1) = "UUUU1100" and m(2) = "UUUU1111"
      and m(3) = "UUUUUUUU"
      report "FAIL init: " & to_string(m(0)) & " " & to_string(m(1)) & " "
        & to_string(m(2)) & " " & to_string(m(3)) severity failure;
    a := middle(2, 4);
    assert a(1) = "011100" and a(2) = "011100"
      report "FAIL middle: " & to_string(a(1)) & " " & to_string(a(2))
      severity failure;
    report "PASS";
    wait;
  end process;
end architecture;


-- ==== bf_vhdl_element_stable_quiet ====
-- 'STABLE and 'QUIET of an element or slice of a signal follow the events and transactions of that part alone (IEEE
-- 1076-2008 16.2.4), in an expression, a sensitivity list and a wait statement.
library ieee;
use ieee.std_logic_1164.all;

entity bf_vhdl_element_stable_quiet is end entity;
architecture sim of bf_vhdl_element_stable_quiet is
  type pair is record a : std_logic_vector(7 downto 0); n : integer; end record;
  type list is array (0 to 15) of natural;
  signal v : std_logic_vector(7 downto 0) := (others => '0');
  signal q : pair := ((others => '0'), 0);
  signal clk : bit;
  signal seen, woken : list := (others => 0);
begin
  clk <= not clk after 1 ns when now < 20 ns else '0';
  stimulus : process
  begin
    wait for 3500 ps;
    v(3) <= '1'; q.a(3) <= '1';
    wait for 2 ns;
    v(5) <= '1'; q.a(5) <= '1';
    wait for 2 ns;
    q.n <= 4; v(3) <= '1';
    wait for 2 ns;
    v(3) <= '0'; q.a(3) <= '0';
    wait;
  end process;
  sample : process (clk)
    procedure count(i : natural; b : boolean) is
    begin
      if b then seen(i) <= seen(i) + 1; end if;
    end procedure;
  begin
    count(0, v(3)'stable(2 ns));
    count(1, v(3 downto 2)'stable(2 ns));
    count(2, q.a(3)'stable(2 ns));
    count(3, q.a'stable(2 ns));
    count(4, q.n'stable(3 ns));
    count(5, v(3)'quiet(2 ns));
    count(6, q.n'quiet(3 ns));
    count(7, v'stable(2 ns));
    count(8, v(3)'stable);
  end process;
  process (v(3)'stable) begin woken(0) <= woken(0) + 1; end process;
  process (q.a(3)'stable(2 ns)) begin woken(1) <= woken(1) + 1; end process;
  process (v(3)'quiet) begin woken(2) <= woken(2) + 1; end process;
  process (q.n'quiet(1 ns)) begin woken(3) <= woken(3) + 1; end process;
  process begin wait on q.a(3)'stable; woken(4) <= woken(4) + 1; end process;
  process begin wait on v(5)'quiet(1 ns); woken(5) <= woken(5) + 1; end process;
  process
    procedure check(what : string; got, want : list) is
    begin
      for i in got'range loop
        assert got(i) = want(i)
          report what & " " & integer'image(i) & " is " & integer'image(got(i)) & ", expected " & integer'image(want(i))
          severity failure;
      end loop;
    end procedure;
  begin
    wait for 30 ns;
    check("sample", seen, (17, 17, 17, 15, 18, 15, 18, 15, 21, others => 0));
    check("wakeup", woken, (5, 5, 7, 3, 4, 2, others => 0));
    report "PASS";
    wait;
  end process;
end architecture;


-- ==== bf_vhdl_element_subtype_values ====
-- IEEE 1076-2008 10.5.2.1, 10.6.2.1, 4.2.2.2: every value of an element's
-- subtype, its bounds too, is assigned to array and record elements of
-- integer, enumeration, CHARACTER, REAL and STD_ULOGIC subtypes.
library ieee;
use ieee.std_logic_1164.all;

entity bf_vhdl_element_subtype_values is
end entity;

architecture sim of bf_vhdl_element_subtype_values is
  type color is (red, orange, yellow, green, blue, indigo);
  subtype cool is color range indigo downto green;
  subtype small is integer range -2 to 5;
  type smalls is array (natural range <>) of small;
  type cools is array (0 to 2) of cool;
  type letters is array (1 to 3) of character range 'a' to 'z';
  type reals is array (0 to 1) of real range -1.0 to 1.0;
  type states is array (0 to 2) of X01;
  type item is record
    n : natural;
    c : cool;
    s : smalls(0 to 1);
  end record;
  type items is array (0 to 3) of item;
  signal sn : smalls(0 to 7) := (others => 0);
  signal sr : item := (0, green, (0, 0));
  procedure next_value(v : inout integer) is
  begin
    v := v + 1;
  end procedure;
begin
  process
    variable a : smalls(0 to 7);
    variable c : cools;
    variable l : letters;
    variable r : reals;
    variable x : states;
    variable t : items;
    variable sum : integer := 0;
  begin
    for pass in 0 to 2 loop
      for i in 0 to 7 loop
        a(i) := i - 2;
        sn(7 - i) <= i - 2;
        t(i mod 4).n := i * i;
        t(i mod 4).s(i mod 2) := a(i);
      end loop;
      for i in 0 to 2 loop
        c(i) := color'val(3 + (i + pass) mod 3);
        l(i + 1) := character'val(97 + i * 12 + pass / 2);
        x(i) := std_ulogic'val(1 + (i + pass) mod 3);
        t(i).c := c(i);
      end loop;
      r(0) := -1.0;
      r(1) := real(pass) / 2.0;
      sr.n <= pass;
      sr.c <= c(pass) after 1 ns;
      wait for 2 ns;
    end loop;
    next_value(a(0));
    next_value(t(1).s(0));
    for i in a'range loop
      sum := sum + a(i) * (i + 1);
    end loop;
    assert sum = 97 report "integer elements " & integer'image(sum) severity failure;
    assert sn = (5, 4, 3, 2, 1, 0, -1, -2) report "signal elements" severity failure;
    assert c(0) = indigo and c(1) = green and c(2) = blue report "enumeration elements" severity failure;
    assert l(1) = 'b' and l(2) = 'n' and l(3) = 'z' report "character elements" severity failure;
    assert r(0) = -1.0 and r(1) = 1.0 report "real elements" severity failure;
    assert x(0) = '1' and x(1) = 'X' and x(2) = '0' report "std_ulogic elements" severity failure;
    assert t(3).n = 49 and t(2).c = blue and t(1).s(0) = -1 report "record elements" severity failure;
    assert sr.n = 2 and sr.c = blue report "signal record elements" severity failure;
    report "PASS";
    wait;
  end process;
end architecture;


-- ==== d8_element_generic_bound ====
-- IEEE 1076-2008 5.3.2.2, 6.3: an array subtype indication may constrain the
-- element subtype (here UNSIGNED, a subtype of the IEEE vector type), with a
-- bound that depends on a generic; the element's length is that bound.
library ieee;
use ieee.numeric_std.all;
use ieee.std_logic_1164.all;

package d8_egb_pkg is
  type flat_matrix is array (integer range <>) of unsigned;
end package;

library ieee;
use ieee.numeric_std.all;
use work.d8_egb_pkg.all;
entity d8_egb_unit is
  generic (N : natural := 4; W : natural := 8);
  port (a_i : in flat_matrix(0 to N - 1)(W - 1 downto 0));
end entity;
architecture a of d8_egb_unit is
  signal s : flat_matrix(0 to N - 1)(W - 1 downto 0) := (others => to_unsigned(5, W));
begin
  process begin
    wait for 1 ns;
    assert a_i(0)'length = W severity failure;
    assert a_i(N - 1)'left = W - 1 and a_i(N - 1)'right = 0 severity failure;
    assert s(1)'length = W and to_integer(s(N - 1)) = 5 severity failure;
    assert to_integer(a_i(2)) = 9 severity failure;
    report "PASS";
    wait;
  end process;
end architecture;

library ieee;
use ieee.numeric_std.all;
use work.d8_egb_pkg.all;
entity d8_element_generic_bound is
end entity;
architecture test of d8_element_generic_bound is
  signal m : flat_matrix(0 to 3)(7 downto 0) := (others => to_unsigned(9, 8));
begin
  u : entity work.d8_egb_unit port map (a_i => m);
end architecture;


-- ==== vhdl_element_constraints ====
-- IEEE 1076-2008 5.3.2.1 and 5.3.3.1: array and record element
-- constraints, including `open` index constraints, constraints through a
-- named subtype and nested record elements of an array; 6.4.2.3: default
-- values of constrained elements; 16.3: indexing, aggregates and defaults
-- of the predefined INTEGER_VECTOR and BOOLEAN_VECTOR.
library ieee;
use ieee.std_logic_1164.all;

entity element_constraints is
end entity;

architecture sim of element_constraints is
  type rec is record
    x : bit_vector;
    n : integer;
  end record;
  type slv_array is array (natural range <>) of std_logic_vector;
  subtype byte_array is slv_array(open)(7 downto 0);
  type rec_vec is array (natural range <>) of rec;

  signal s : rec(x(1 to 3));
  signal b : byte_array(0 to 1);
  signal m : slv_array(1 to 2)(3 downto 0) := (others => (others => '0'));
  signal rv : rec_vec(1 to 2)(x(0 to 1));
  signal iv : integer_vector(0 to 3);
begin
  process
    variable v : rec(x(1 to 3));
    variable w : integer_vector(1 to 2) := (5, 6);
    variable f : boolean_vector(1 to 2);
    variable failures : natural := 0;
  begin
    if s.x /= "000" or s.n /= integer'left or s.x'length /= 3 then
      failures := failures + 1;
    end if;
    v := (x => "101", n => 2);
    if v.x(2) /= '0' or v /= (x => "101", n => 2) then
      failures := failures + 1;
    end if;
    if w(2) /= 6 or iv(0) /= integer'left or f(2) then
      failures := failures + 1;
    end if;
    s.x <= "101";
    b(1) <= x"A5";
    m(2) <= "1100";
    rv(2).x <= "11";
    iv(1) <= 7;
    wait for 1 ns;
    if s.x /= "101" or b(1) /= x"A5" or b(0) /= "UUUUUUUU" then
      failures := failures + 1;
    end if;
    if m(2) /= "1100" or m(1) /= "0000" or rv(2).x /= "11"
      or rv(1).x /= "00" then
      failures := failures + 1;
    end if;
    if iv(1) /= 7 or iv(2) /= integer'left then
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


-- ==== be_h6_s04_entity_attr ====
-- IEEE 1076-2008 16.2.5, 15.4.3, 12.3: inside its architecture an extended
-- entity name denotes the entity; its 'SIMPLE_NAME is the name as written
-- and its 'PATH_NAME ends with the instance. Gate BE H6 LRM-risk probes
-- s04/s04c (found E5, E9).
entity \Ent.P\ is
end entity;

architecture a of \Ent.P\ is
begin
  process
  begin
    assert \Ent.P\'simple_name = "\Ent.P\"
      report "FAIL: simple_name " & \Ent.P\'simple_name severity failure;
    assert \Ent.P\'path_name = ":s04_entity_attr:u:"
      report "FAIL: path_name " & \Ent.P\'path_name severity failure;
    wait;
  end process;
end architecture;

entity \EntQ\ is
end entity;

architecture a of \EntQ\ is
begin
  process
  begin
    assert \EntQ\'simple_name = "\EntQ\"
      report "FAIL: simple_name " & \EntQ\'simple_name severity failure;
    assert \EntQ\'path_name = ":s04_entity_attr:u2:"
      report "FAIL: path_name " & \EntQ\'path_name severity failure;
    wait;
  end process;
end architecture;

entity s04_entity_attr is
end entity;

architecture t of s04_entity_attr is
begin
  U : entity work.\Ent.P\;
  U2 : entity work.\EntQ\;
  process
  begin
    wait for 1 ns;
    report "PASS";
    wait;
  end process;
end architecture;


-- ==== be_v28_entity_record_array_parts ====
-- IEEE 1076-2019 5.3.2.2 d), 6.5.6.3, 6.5.7.1: an out port of an
-- unconstrained array of records whose element `data` is unconstrained,
-- associated element by element, takes its index range from the formal
-- choices and the element's constraint from the actuals (gate BE R4 V28).
-- Vivado xsim 2025.2.1 prints PASS.
package be_v28_entity_record_array_parts_pkg is
  type axis_t is record data : bit_vector; end record;
  type axis_arr_t is array (natural range <>) of axis_t;
end package;
use work.be_v28_entity_record_array_parts_pkg.all;
entity be_v28_entity_record_array_parts_c is
  port (s_axis : out axis_arr_t);
end entity;
architecture a of be_v28_entity_record_array_parts_c is
begin
  process begin
    assert s_axis'length = 2 and s_axis(1).data'length = 2
      report "lengths" severity failure;
    s_axis(1).data <= "10";
    s_axis(0).data <= "01";
    wait;
  end process;
end architecture;
use work.be_v28_entity_record_array_parts_pkg.all;
entity be_v28_entity_record_array_parts is end entity;
architecture t of be_v28_entity_record_array_parts is
  signal s : axis_arr_t(0 to 1)(data(1 downto 0));
begin
  u : entity work.be_v28_entity_record_array_parts_c
    port map (s_axis(0) => s(0), s_axis(1) => s(1));
  process begin
    wait for 1 ns;
    assert s(1).data = "10" and s(0).data = "01" report "s" severity failure;
    report "PASS";
    wait;
  end process;
end architecture;


-- ==== vhdl_entity_generic_actual_range_batch58_20261013 ====
package generic_actual_range_pkg is
    type enable_vec_t is array (integer range <>) of boolean;
    type word_vec_t is array (integer range <>) of bit_vector(1 downto 0);
end package;

use work.generic_actual_range_pkg.all;
entity generic_actual_range_worker is
    generic (
        G_ENABLES : enable_vec_t;
        G_VALUES : word_vec_t(G_ENABLES'range)
            := (others => (others => '0'));
        G_SCALAR : integer := 7
    );
    port (values : out word_vec_t);
end entity;

use work.generic_actual_range_pkg.all;
architecture rtl of generic_actual_range_worker is
begin
    assert G_SCALAR = 7
        report "a targetless predefined scalar generic lost its default"
        severity failure;
    assert G_VALUES'left = G_ENABLES'left
        and G_VALUES'right = G_ENABLES'right
        and G_VALUES'ascending = G_ENABLES'ascending
        and G_VALUES'length = G_ENABLES'length
        report "a dependent generic default lost the earlier generic's range"
        severity failure;
    values <= G_VALUES;
end architecture;

use work.generic_actual_range_pkg.all;
entity generic_actual_range_null_worker is
    generic (
        G_ENABLES : enable_vec_t;
        G_VALUES : word_vec_t(G_ENABLES'range)
            := (others => (others => '0'));
        G_EXPECT_LEFT : integer;
        G_EXPECT_RIGHT : integer;
        G_EXPECT_ASCENDING : boolean
    );
end entity;

use work.generic_actual_range_pkg.all;
architecture check_null_generic_range of generic_actual_range_null_worker is
begin
    assert G_ENABLES'left = G_EXPECT_LEFT
        and G_ENABLES'right = G_EXPECT_RIGHT
        and G_ENABLES'ascending = G_EXPECT_ASCENDING
        and G_ENABLES'length = 0
        report "a null generic actual lost its bounds or direction"
        severity failure;
    assert G_VALUES'left = G_EXPECT_LEFT
        and G_VALUES'right = G_EXPECT_RIGHT
        and G_VALUES'ascending = G_EXPECT_ASCENDING
        and G_VALUES'length = 0
        report "a null dependent generic default lost its bounds or direction"
        severity failure;
end architecture;

use work.generic_actual_range_pkg.all;
entity vhdl_entity_generic_actual_range_batch58_20261013 is
end entity;

use work.generic_actual_range_pkg.all;
architecture sim of vhdl_entity_generic_actual_range_batch58_20261013 is
    signal targetless_integer : integer := 7;
    constant enable_ascending : enable_vec_t(2 to 3)
        := (true, false);
    constant enable_descending : enable_vec_t(9 downto 7)
        := (true, false, true);
    constant enable_override : enable_vec_t(5 downto 4)
        := (false, true);
    constant enable_null : enable_vec_t(3 downto 4)
        := (others => false);
    constant enable_null_ascending : enable_vec_t(4 to 3)
        := (others => false);
    constant explicit_values : word_vec_t(5 downto 4)
        := ("10", "01");
    signal ascending_values : word_vec_t(2 to 3);
    signal descending_values : word_vec_t(9 downto 7);
    signal override_values : word_vec_t(5 downto 4);
begin
    ascending_default : entity work.generic_actual_range_worker
        generic map (G_ENABLES => enable_ascending)
        port map (values => ascending_values);

    descending_default : entity work.generic_actual_range_worker
        generic map (G_ENABLES => enable_descending)
        port map (values => descending_values);

    descending_override : entity work.generic_actual_range_worker
        generic map (
            G_ENABLES => enable_override,
            G_VALUES => explicit_values
        )
        port map (values => override_values);

    null_default : entity work.generic_actual_range_null_worker
        generic map (
            G_ENABLES => enable_null,
            G_EXPECT_LEFT => 3,
            G_EXPECT_RIGHT => 4,
            G_EXPECT_ASCENDING => false
        );

    null_ascending_default : entity work.generic_actual_range_null_worker
        generic map (
            G_ENABLES => enable_null_ascending,
            G_EXPECT_LEFT => 4,
            G_EXPECT_RIGHT => 3,
            G_EXPECT_ASCENDING => true
        );

    check : process is
    begin
        wait for 1 ns;
        assert targetless_integer = 7
            report "a targetless predefined scalar subtype was not retained"
            severity failure;
        assert ascending_values'left = 2
            and ascending_values'right = 3
            and ascending_values'ascending
            and ascending_values(2) = "00"
            and ascending_values(3) = "00"
            report "ascending generic actual did not size the default"
            severity failure;
        assert descending_values'left = 9
            and descending_values'right = 7
            and not descending_values'ascending
            and descending_values(9) = "00"
            and descending_values(8) = "00"
            and descending_values(7) = "00"
            report "descending generic actual did not size the default"
            severity failure;
        assert override_values'left = 5
            and override_values'right = 4
            and not override_values'ascending
            and override_values(5) = "10"
            and override_values(4) = "01"
            report "an explicit dependent generic actual was not preserved"
            severity failure;
        report "PASS";
        wait;
    end process;
end architecture;


-- ==== vhdl_enum_index_arrays ====
-- IEEE 1076-2008 5.3.2: arrays indexed by enumeration and BOOLEAN types.
library ieee;
use ieee.std_logic_1164.all;
use ieee.numeric_std.all;

package enum_index_pkg is
  type device_t is (DEV_ROM, DEV_GPIO, DEV_UART, DEV_TIMER, DEV_DMA);
  type rec_t is record
    addr : std_ulogic_vector(7 downto 0);
    stb  : std_ulogic;
  end record;
  type rec_array_t is array (device_t) of rec_t;
  type flag_array_t is array (device_t) of std_ulogic;
  type word_array_t is array (device_t) of unsigned(7 downto 0);
  type count_array_t is array (device_t range DEV_GPIO to DEV_TIMER) of integer;
  type table_t is array (device_t, boolean) of natural;
  type bool_map_t is array (boolean) of std_ulogic;
  type open_t is array (device_t range <>) of natural;

  constant base_c : word_array_t := (
    DEV_ROM => x"00", DEV_GPIO => x"10", DEV_UART => x"20",
    DEV_TIMER => x"30", DEV_DMA => x"40");
  constant positional_c : word_array_t := (x"01", x"02", x"03", x"04", x"05");

  function weight(arr : word_array_t) return natural;
end package;

package body enum_index_pkg is
  function weight(arr : word_array_t) return natural is
    variable sum_v : natural := 0;
  begin
    for d in arr'range loop
      sum_v := sum_v + to_integer(arr(d));
    end loop;
    return sum_v;
  end function;
end package body;

library ieee;
use ieee.std_logic_1164.all;
use ieee.numeric_std.all;
use work.enum_index_pkg.all;

entity enum_index_leaf is
  port (
    clk  : in  std_ulogic;
    req  : in  rec_t;
    irq  : out std_ulogic
  );
end entity;

architecture rtl of enum_index_leaf is
begin
  process (clk)
  begin
    if rising_edge(clk) then
      irq <= req.stb and req.addr(0);
    end if;
  end process;
end architecture;

library ieee;
use ieee.std_logic_1164.all;
use ieee.numeric_std.all;
use work.enum_index_pkg.all;

entity enum_index_arrays is
end entity;

architecture sim of enum_index_arrays is
  signal clk   : std_ulogic := '0';
  signal reqs  : rec_array_t;
  signal flags : flag_array_t := (others => '0');
  signal words : word_array_t := base_c;
  signal sel   : device_t := DEV_ROM;
  signal done  : boolean := false;
begin
  clk <= not clk after 5 ns when not done;

  gen_leaf : for d in device_t generate
    leaf : entity work.enum_index_leaf
      port map (clk => clk, req => reqs(d), irq => flags(d));
  end generate;

  driver : process (clk)
  begin
    if rising_edge(clk) then
      for d in device_t loop
        reqs(d).stb <= '0';
        reqs(d).addr <= (others => '0');
      end loop;
      reqs(sel).stb <= '1';
      reqs(sel).addr <= std_ulogic_vector(words(sel) + 1);
      words(sel) <= words(sel) + 2;
    end if;
  end process;

  stim : process
    variable counts   : count_array_t := (others => 0);
    variable table    : table_t := (others => (others => 0));
    variable bools    : bool_map_t := (false => '0', true => '1');
    variable open_v   : open_t(DEV_UART to DEV_DMA) := (others => 7);
    variable idx      : device_t;
    variable total    : natural := 0;
    variable failures : natural := 0;

    procedure check(cond : boolean; msg : string) is
    begin
      if not cond then
        report "FAIL: " & msg severity error;
        failures := failures + 1;
      end if;
    end procedure;
  begin
    -- static attributes
    check(word_array_t'length = 5, "length");
    check(count_array_t'length = 3, "range length");
    check(count_array_t'left = DEV_GPIO, "range left");
    check(count_array_t'right = DEV_TIMER, "range right");
    check(words'left = DEV_ROM and words'right = DEV_DMA, "signal bounds");
    check(words'low = DEV_ROM and words'high = DEV_DMA, "signal low/high");
    check(words'ascending, "ascending");
    check(open_v'length = 3 and open_v'left = DEV_UART, "open bounds");
    check(table_t'length(1) = 5 and table_t'length(2) = 2, "2d length");

    -- constant indexing and aggregates
    check(base_c(DEV_UART) = x"20", "named aggregate");
    check(positional_c(DEV_TIMER) = x"04", "positional aggregate");
    check(bools(true) = '1' and bools(false) = '0', "boolean index");
    check(weight(base_c) = 16#a0#, "function over enum range");

    -- dynamic indexing
    for d in device_t loop
      idx := d;
      total := total + to_integer(base_c(idx));
    end loop;
    check(total = 16#a0#, "dynamic sum");
    idx := device_t'val(3);
    check(base_c(idx) = x"30", "val index");
    for d in count_array_t'range loop
      counts(d) := device_t'pos(d) * 10;
    end loop;
    check(counts(DEV_GPIO) = 10 and counts(DEV_UART) = 20
          and counts(DEV_TIMER) = 30, "subrange loop");
    for d in device_t loop
      for b in boolean loop
        table(d, b) := device_t'pos(d) * 2 + boolean'pos(b);
      end loop;
    end loop;
    check(table(DEV_DMA, true) = 9 and table(DEV_GPIO, false) = 2, "2d index");
    for d in open_v'reverse_range loop
      open_v(d) := open_v(d) + device_t'pos(d);
    end loop;
    check(open_v(DEV_UART) = 9 and open_v(DEV_DMA) = 11, "open index");

    -- signal behaviour through hierarchy
    wait until rising_edge(clk);
    for step in 0 to 9 loop
      sel <= device_t'val(step mod 5);
      wait until rising_edge(clk);
    end loop;
    wait until rising_edge(clk);
    wait until rising_edge(clk);
    check(words(DEV_ROM) = x"06", "signal words rom: " & integer'image(to_integer(words(DEV_ROM))));
    check(words(DEV_DMA) = x"46", "signal words dma: " & integer'image(to_integer(words(DEV_DMA))));
    check(flags = flag_array_t'(DEV_DMA => '1', others => '0'), "flags dma");
    check(flags(sel) = '1' and flags(DEV_ROM) = '0', "flags index");
    report "words(" & device_t'image(sel) & ")=" & integer'image(to_integer(words(sel)));

    if failures = 0 then
      report "PASS";
    else
      report "FAIL count " & integer'image(failures) severity error;
    end if;
    done <= true;
    wait;
  end process;
end architecture;


-- ==== bf_vhdl_enumeration_bounds_of_records_and_allocators ====
-- An index constraint with bounds known only at run time, of an element of
-- a record object (IEEE 1076-2008 5.3.3, 6.3) or of an allocator (9.3.7),
-- whose index type is an enumeration type: its range is the bounds' (BIT
-- '0' to '1' has two elements; SEVERITY_LEVEL ERROR to FAILURE has two).
entity bf_vhdl_enumeration_bounds_of_records_and_allocators is end;
architecture sim of bf_vhdl_enumeration_bounds_of_records_and_allocators is
  type barr is array (bit range <>) of integer;
  type sarr is array (severity_level range <>) of integer;
  type rb is record n : integer; a : barr; end record;
  type pb is access barr;
  type ps is access sarr;

  impure function record_length(lo, hi : bit) return integer is
    variable r : rb(a(lo to hi));
    variable n : integer := 0;
  begin
    r.a := (others => 5);
    for i in r.a'range loop
      n := n + r.a(i);
    end loop;
    return r.a'length * 100 + n;
  end;

  impure function allocated_length(lo, hi : bit) return integer is
    variable p : pb := new barr(lo to hi);
    variable n : integer := 0;
  begin
    for i in p'range loop
      p(i) := 3;
      n := n + p(i);
    end loop;
    return p'length * 100 + n;
  end;

  impure function severity_allocated(lo, hi : severity_level) return integer is
    variable p : ps := new sarr(lo to hi);
  begin
    p(hi) := 9;
    return p'length * 100 + p(hi);
  end;
begin
  process
    variable lo : bit := '0';
    variable hi : bit := '1';
  begin
    assert record_length(lo, hi) = 210
      report "record_length " & integer'image(record_length(lo, hi)) severity failure;
    assert allocated_length(lo, hi) = 206
      report "allocated_length " & integer'image(allocated_length(lo, hi)) severity failure;
    assert severity_allocated(error, failure) = 209
      report "severity_allocated " & integer'image(severity_allocated(error, failure))
      severity failure;
    report "PASS";
    wait;
  end process;
end;


-- ==== bf_vhdl_enumeration_index_runtime_slice ====
--
-- A slice whose bounds only run time gives, of an array indexed by an
-- enumeration type, CHARACTER or BOOLEAN: its index range is the bounds'
-- positions in the index type (IEEE 1076-2008 5.3.2.1, 8.5), whatever the
-- width of the value holding a bound; passed to an unconstrained formal it
-- keeps that range (4.2.2.2), in a concatenation it starts at the index
-- subtype's 'LEFT (9.2.5).
entity bf_vhdl_enumeration_index_runtime_slice is
end entity;

architecture sim of bf_vhdl_enumeration_index_runtime_slice is
  type e is (e0, e1, e2, e3);
  type earr is array (e range <>) of bit;
  type carr is array (character range <>) of integer;
  type barr is array (boolean range <>) of bit;

  function re(v : earr) return string is
  begin
    return e'image(v'left) & "," & e'image(v'right) & "#"
      & integer'image(v'length) & ":" & bit'image(v(v'left))(2)
      & bit'image(v(v'right))(2);
  end function;

  function rc(v : carr) return string is
  begin
    return character'image(v'left) & "," & character'image(v'right) & "#"
      & integer'image(v'length) & "="
      & integer'image(v(v'left) + v(v'right));
  end function;

  function rb(v : barr) return string is
  begin
    return boolean'image(v'left) & "," & boolean'image(v'right) & "#"
      & integer'image(v'length);
  end function;

  procedure check(tag, got, want : string; ok : inout boolean) is
  begin
    if got /= want then
      report tag & ": got " & got & ", want " & want severity error;
      ok := false;
    end if;
  end procedure;
begin
  process
    variable ok : boolean := true;
    variable k : integer := 2;
    variable r : e := e2;
    variable q : e := e3;
    variable e4 : earr(e0 to e3) := "1010";
    variable ea : earr(e1 to e2) := "10";
    variable ca : carr('a' to 'e') := (1, 2, 4, 8, 16);
    variable cl, ch : character;
    variable ba : barr(false to true) := "01";
    variable bt : boolean := true;
    variable w : earr(e0 to e1);
  begin
    check("e4(e1 to r)", re(e4(e1 to r)), "e1,e2#2:01", ok);
    check("e4(r to e3)", re(e4(r to e3)), "e2,e3#2:10", ok);
    check("e4(r to q)", re(e4(r to q)), "e2,e3#2:10", ok);
    check("e4(e'val(1) to e'val(k))", re(e4(e'val(1) to e'val(k))), "e1,e2#2:01", ok);
    check("ea(e1 to e'val(k))", re(ea(e1 to e'val(k))), "e1,e2#2:10", ok);
    check("e4(e'val(k-1) to e3)", re(e4(e'val(k - 1) to e3)), "e1,e3#3:00", ok);
    check("ea & ea(e1 to e'val(k))", re(ea & ea(e1 to e'val(k))), "e0,e3#4:10", ok);
    w := e4(r to q);
    check("w := e4(r to q)", re(w), "e0,e1#2:10", ok);
    e4(e1 to r) := "11";
    check("e4(e1 to r) := 11", re(e4), "e0,e3#4:10", ok);
    check("e4(e1)", bit'image(e4(e1)), "'1'", ok);
    check("e4(e2)", bit'image(e4(e2)), "'1'", ok);
    cl := 'b';
    ch := 'd';
    check("ca(cl to ch)", rc(ca(cl to ch)), "'b','d'#3=10", ok);
    check("ba(bt to bt)", rb(ba(bt to bt)), "true,true#1", ok);
    if ok then
      report "PASS";
    end if;
    wait;
  end process;
end architecture;


-- ==== bf_vhdl_enumeration_index_static_view_and_bounds ====
-- A view with static bounds of a formal of an array type indexed by
-- CHARACTER or BOOLEAN names elements by position (IEEE 1076-2008 6.6.2,
-- 8.4). A bound attribute of an object indexed by BIT is a BIT (16.2.3):
-- one element when concatenated (9.2.5).
entity bf_vhdl_enumeration_index_static_view_and_bounds is end;
architecture sim of bf_vhdl_enumeration_index_static_view_and_bounds is
  type carr is array (character range <>) of integer;
  type barr is array (boolean range <>) of integer;
  type bitarr is array (bit range <>) of integer;

  procedure on_character(w : inout carr; got : out integer) is
    alias aw : carr('b' to 'c') is w;
  begin
    got := aw('c') * 10 + aw'length;
    aw('b') := 5;
  end;

  procedure on_boolean(w : inout barr; got : out integer) is
    alias aw : barr(false to true) is w;
  begin
    got := aw(true);
    aw(false) := 6;
  end;

  function bounds(b : bit) return bit_vector is
    variable w : bitarr(b to '1');
  begin
    return w'left & w'right;
  end;

  function left_image(b : bit) return string is
    variable w : bitarr(b to '1');
  begin
    return bit'image(w'left);
  end;
begin
  process
    variable c : carr('d' downto 'c') := (7, 8);
    variable bd : barr(true downto false) := (10, 11);
    variable got : integer;
  begin
    on_character(c, got);
    assert got = 82 and c = (5, 8)
      report "on_character " & integer'image(got) severity failure;
    on_boolean(bd, got);
    assert got = 11 and bd = (6, 11)
      report "on_boolean " & integer'image(got) severity failure;
    assert bounds('0') = "01" and bounds('0')'length = 2
      report "bounds length " & integer'image(bounds('0')'length) severity failure;
    assert left_image('1') = "'1'" report "left_image " & left_image('1') severity failure;
    report "PASS";
    wait;
  end process;
end;


-- ==== bf_vhdl_enumeration_subtype_assignments_in_range ====
-- Values inside an enumeration subtype's range are assigned without error
-- (IEEE 1076-2008 10.6.2.1) to variables, out and inout formals and
-- subprogram locals, for user, CHARACTER, BIT and BOOLEAN subtypes, with
-- ascending, descending, generic and one-value ranges.
entity bf_vhdl_enumeration_subtype_assignments_in_range is
  generic (gl : character := 'c');
end entity;

architecture sim of bf_vhdl_enumeration_subtype_assignments_in_range is
  type col is (red, green, blue, black, white);
  subtype sc is col range green to black;
  subtype dc is col range black downto blue;
  subtype one is col range white to white;
  subtype gch is character range gl to 'z';
  procedure step(o : out sc; io : inout dc; w : col) is
  begin
    o := w;
    io := col'pred(io);
  end procedure;
  function last(w : character) return gch is
    variable x : gch := 'z';
  begin
    x := w;
    return x;
  end function;
begin
  process
    variable a : sc;
    variable d : dc := black;
    variable o : one;
    variable b : bit range '1' to '1' := '1';
    variable t : boolean range true to true := true;
    variable c : character range 'a' to 'f' := 'a';
  begin
    for i in sc loop
      a := i;
    end loop;
    step(a, d, blue);
    assert a = blue and d = blue report "formals" severity failure;
    o := white;
    b := '1';
    t := true;
    c := 'f';
    assert last('q') = 'q' report "generic range" severity failure;
    assert a = blue and o = white and b = '1' and t and c = 'f'
      report "values" severity failure;
    report "PASS";
    wait;
  end process;
end architecture;


-- ==== bf_vhdl_enumeration_view_direction_and_bound_index ====
-- A view of a signal with literal enumeration bounds keeps its own direction
-- (IEEE 1076-2008 6.6.2, 8.4). A bound of an enumeration-indexed object used
-- as an index or a slice bound names that element (16.2.3, 8.4, 8.5), for
-- any position. A bound of a BIT-indexed formal is a BIT (16.2.3). A view
-- bounded by SEVERITY_LEVEL literals of an inout formal is a view (6.6.2).
entity bf_vhdl_enumeration_view_direction_and_bound_index is end;
architecture sim of bf_vhdl_enumeration_view_direction_and_bound_index is
  type charr is array (character range <>) of integer;
  type st is (s0, s1, s2);
  type starr is array (st range <>) of integer;
  type bitarr is array (bit range <>) of integer;
  type sevarr is array (severity_level range <>) of integer;

  signal sc : charr('a' to 'b') := (10, 20);
  alias ac : charr('b' downto 'a') is sc;

  function total(w : starr) return integer is
    variable sum : integer := 0;
  begin
    for i in w'range loop
      sum := sum + w(i);
    end loop;
    return sum;
  end;

  function last(lo, hi : st) return integer is
    variable w : starr(lo to hi) := (others => 7);
  begin
    w(w'right) := 400;
    return total(w(w'left to w'right));
  end;

  function bounds(w : bitarr) return bit_vector is
  begin
    return w'left & w'right;
  end;

  procedure on_severity(w : inout sevarr; got : out integer) is
    alias aw : sevarr(note to error) is w;
  begin
    got := aw(error) * 10 + aw'length;
    aw(note) := 5;
  end;

  function by_literal(w : sevarr) return integer is
    alias aw : sevarr(warning to failure) is w;
  begin
    return aw(error);
  end;
begin
  process
    variable bv : bitarr('0' to '1');
    variable sv : sevarr(warning to failure) := (1, 2, 3);
    variable got : integer;
  begin
    assert ac('b') = 10 and ac('a') = 20
      report "signal view read " & integer'image(ac('b')) & " " & integer'image(ac('a'))
      severity failure;
    ac('b') <= 99;
    wait for 1 ns;
    assert sc = (99, 20) report "signal view write " & integer'image(sc('a')) severity failure;
    assert last(s1, s2) = 407 report "last " & integer'image(last(s1, s2)) severity failure;
    assert last(s0, s2) = 414 report "last s0 " & integer'image(last(s0, s2)) severity failure;
    assert bounds(bv) = "01" and bounds(bv)'length = 2
      report "bounds length " & integer'image(bounds(bv)'length) severity failure;
    on_severity(sv, got);
    assert got = 33 and sv = (5, 2, 3) report "on_severity " & integer'image(got) severity failure;
    assert by_literal(sv) = 2 report "by_literal " & integer'image(by_literal(sv)) severity failure;
    report "PASS";
    wait;
  end process;
end;


-- ==== vhdl_enumeration_string_literal_width_20261128 ====
-- IEEE 1076-2008 9.3.2, 5.3.2: a string literal is a value of the
-- one-dimensional array type its context gives, one element of the
-- element type per character. The element type ABC has three literals,
-- so the initial value "10" of an ABC_VECTOR(1 to 2) has the object's
-- length 2 (no length mismatch, 5.3.2.2) and its elements are '1' and
-- '0' (positions 2 and 1). Values from the LRM, confirmed on Vivado xsim
-- 2025.2.1.
entity vhdl_enumeration_string_literal_width is
end entity;

architecture sim of vhdl_enumeration_string_literal_width is
  type abc is ('a', '0', '1');
  type abc_vector is array (natural range <>) of abc;
  type pair is array (0 to 1) of abc_vector(1 to 2);
  function image(v : abc_vector) return string is
    variable r : string(1 to v'length);
  begin
    for i in v'range loop
      r(i - v'low + 1) := abc'image(v(i))(2);
    end loop;
    return r;
  end function;
  constant sa : abc_vector(1 to 2) := "10";
  constant sb : abc_vector(1 to 3) := "a01";
  constant pa : pair := ("01", "1a");
begin
  process
    variable va : abc_vector(1 to 2) := "0a";
    variable failures : natural := 0;
    procedure check(condition : boolean; what : string) is
    begin
      if not condition then
        report "FAIL " & what severity error;
        failures := failures + 1;
      end if;
    end procedure;
  begin
    check(image(sa) = "10", "sa image");
    check(abc'pos(sa(1)) = 2 and abc'pos(sa(2)) = 1, "sa positions");
    check(sa'length = 2, "sa length");
    check(image(sb) = "a01" and abc'pos(sb(3)) = 2, "sb");
    check(image(pa(0)) = "01" and image(pa(1)) = "1a", "pa images");
    check(abc'pos(pa(1)(1)) = 2, "pa position");
    check(image(va) = "0a", "va initial");
    va := "1a";
    check(image(va) = "1a" and va = "1a", "va assigned");
    check(image(sb(2 to 3)) = "01", "sb slice");
    if failures = 0 then
      report "PASS";
    end if;
    wait;
  end process;
end architecture;


-- ==== vhdl_environment_tee_and_flush ====
-- IEEE 1076-2008 16.5: STOP and FINISH made visible by a use clause of
-- STD.ENV; 16.4: TEE writes a line to a file and to OUTPUT; 5.5.2: FLUSH
-- of an open file, after which a second file object reads what was
-- written.
use std.env.all;
use std.textio.all;

entity environment_tee_and_flush is
end entity;

architecture sim of environment_tee_and_flush is
  type int_file is file of integer;
begin
  process
    file text_out : text;
    file values_out, values_in : int_file;
    variable l : line;
    variable value : integer;
    variable failures : natural := 0;
  begin
    file_open(text_out, "environment_tee.txt", write_mode);
    write(l, string'("tee line"));
    tee(text_out, l);
    if l'length /= 0 then
      failures := failures + 1;
    end if;
    file_close(text_out);
    file_open(text_out, "environment_tee.txt", read_mode);
    readline(text_out, l);
    if l.all /= "tee line" then
      failures := failures + 1;
    end if;
    file_close(text_out);

    file_open(values_out, "environment_flush.bin", write_mode);
    write(values_out, 42);
    flush(values_out);
    file_open(values_in, "environment_flush.bin", read_mode);
    read(values_in, value);
    if value /= 42 then
      failures := failures + 1;
    end if;
    file_close(values_in);
    file_close(values_out);

    if failures = 0 then
      report "PASS";
    else
      report "FAIL count " & integer'image(failures) severity error;
    end if;
    finish;
    report "FAIL after finish" severity error;
    wait;
  end process;
end architecture;


-- ==== bf_r5_equal_instances_path_names ====
-- Instances with equal generic actuals share their specialization's
-- resolutions (gate BF R5 S1), but 'PATH_NAME and 'INSTANCE_NAME name each
-- instance (IEEE 1076-2008 16.2.5), and so do the subtypes and signals sized
-- by them: u0 and u10 differ in path length, the generate iterations in
-- their index; a signal assignment and a pure function call read s'LENGTH.
-- Values: nvc 1.23.1 prints the same paths and lengths.
entity bf_r5_equal_instances_path_names_leaf is
  generic (W : positive := 8);
  port (path_length, call_length : out natural);
end entity;
architecture rtl of bf_r5_equal_instances_path_names_leaf is
  pure function ident(n : natural) return natural is
  begin
    return n;
  end function;
  constant me : string := bf_r5_equal_instances_path_names_leaf'path_name;
  subtype name_t is string(1 to bf_r5_equal_instances_path_names_leaf'instance_name'length);
  constant inst : name_t := bf_r5_equal_instances_path_names_leaf'instance_name;
  signal s : bit_vector(me'length - 1 downto 0);
begin
  path_length <= s'length;
  call_length <= ident(s'length);
  process begin
    assert inst'length = bf_r5_equal_instances_path_names_leaf'instance_name'length severity failure;
    report "path=" & me & " len=" & integer'image(s'length);
    wait;
  end process;
end architecture;
entity bf_r5_equal_instances_path_names is end entity;
architecture tb of bf_r5_equal_instances_path_names is
  type lengths_t is array (0 to 3) of natural;
  signal lengths, calls : lengths_t;
begin
  u0 : entity work.bf_r5_equal_instances_path_names_leaf generic map (W => 8) port map (lengths(0), calls(0));
  u10 : entity work.bf_r5_equal_instances_path_names_leaf generic map (W => 8) port map (lengths(1), calls(1));
  g : for i in 0 to 1 generate
    ux : entity work.bf_r5_equal_instances_path_names_leaf generic map (W => 8) port map (lengths(2 + i), calls(2 + i));
  end generate;
  process begin
    wait for 1 ns;
    assert lengths(0) = 37
      report "u0 " & integer'image(lengths(0)) severity failure;
    assert lengths(1) = 38
      report "u10 " & integer'image(lengths(1)) severity failure;
    assert lengths(2) = 42
      report "g(0) " & integer'image(lengths(2)) severity failure;
    assert lengths(3) = 42
      report "g(1) " & integer'image(lengths(3)) severity failure;
    assert calls = lengths report "calls " & integer'image(calls(1))
      severity failure;
    report "PASS";
    wait;
  end process;
end architecture;
