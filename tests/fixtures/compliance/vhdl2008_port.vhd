-- fsim: top=bf_vhdl_part_range_slices top=bf_partial_record_constant_aggregate_element(test) top=bf_vhdl_physical_quotient_contexts top=vhdl_physical_unit_selected_name top=q06_pkg_inst(t) top=s10_pkg_generic_map(t) top=m45_port_formal_own_index_range(t) top=m45_port_generic_actual_lengths_match(test) top=vhdl_port_conversion_slice(sim) top=vhdl_port_element_resolved(sim) top=vhdl_port_element_wiring(sim) top=bf_vhdl_postponed_assignments top=bf_vhdl_postponed_attributes top=vhdl_batch57_predefined_array_subtype_literals_20261013(test) top=vhdl_predefined_min_max_to_string(a) top=q01_proc_call(t) top=vhdl_procedure_constant_actuals(sim) top=vhdl_procedure_string_actual_range_batch58(sim) top=bf_vhdl_process_relations_of_runtime_slices(sim) top=vhdl_process_unconstrained_constant_aggregate(sim) top=vhdl_port_shared_drivers(sim) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- Topic file: 21 self-checking designs, each run as its own top (run_compliance.cmake).

-- ==== bf_vhdl_part_range_slices ====
-- Slices of parts of variables by another object's range, or with run-time bounds and an aggregate
-- value (IEEE 1076-2008 8.5, 9.3.3.3, 10.6.2.1).
entity bf_vhdl_part_range_slices is end entity;
architecture sim of bf_vhdl_part_range_slices is
  type item is record
    flags : bit_vector(7 downto 0);
    data : integer_vector(0 to 3);
    name : string(1 to 4);
  end record;
  type items is array (natural range <>) of item;
  type rows is array (natural range <>) of integer_vector(0 to 3);
  type words is array (natural range <>) of bit_vector(7 downto 0);
  constant blank : item := (x"00", (others => 0), "....");
  function up(n : natural) return integer_vector is
    variable r : integer_vector(0 to n - 1);
  begin
    for i in r'range loop
      r(i) := i + 1;
    end loop;
    return r;
  end function;
  procedure run(n, k : natural; a : integer_vector; b : bit_vector) is
    variable r : item := blank;
    variable x : items(0 to 2) := (others => blank);
    variable y : items(0 to n + 1) := (others => blank);
    variable h : rows(0 to n) := (others => (4, 5, 6, 7));
    variable g : words(0 to n) := (others => x"00");
  begin
    r.data(a'range) := a;
    assert r.data = (7, 8, 0, 0) severity failure;
    x(k).data(a'range) := a;
    y(k).data(a'range) := a;
    h(k)(a'range) := a;
    assert x(k).data = (7, 8, 0, 0) and y(k).data = (7, 8, 0, 0) and h(k) = (7, 8, 6, 7) severity failure;
    x(k).flags(b'range) := b;
    y(k).flags(b'range) := b;
    g(k)(b'range) := b;
    assert x(k).flags = x"0c" and y(k).flags = x"0c" and g(k) = x"0c" severity failure;
    x(k).data(n to 2) := (others => 9);
    y(k).data(n to 2) := (others => 9);
    h(k)(n to 2) := (others => 9);
    assert x(k).data = (7, 9, 9, 0) and y(k).data = (7, 9, 9, 0) and h(k) = (7, 9, 9, 7) severity failure;
    y(k).flags(5 downto n) := (5 => '1', others => '0');
    assert y(k).flags = x"20" severity failure;
    -- A null slice takes a null value.
    y(k).data(3 to n) := (others => 5);
    y(k).data(a'range) := up(a'length);
    assert y(k).data = (1, 2, 9, 0) severity failure;
    y(k).data(a'range) := (others => 3);
    h(k)(a'range) := y(k).data(a'range);
    assert y(k).data = (3, 3, 9, 0) and h(k) = (3, 3, 9, 7) severity failure;
    -- Nothing else changed.
    assert x(0) = blank and x(2) = blank and y(0) = blank and y(2) = blank severity failure;
    assert h(0) = (4, 5, 6, 7) and g(0) = x"00" severity failure;
  end procedure;
  type nibbles is array (natural range <>) of bit_vector(3 downto 0);
  -- Rows of an array parameter into a slice with its bounds, and joined.
  procedure joined_rows(a : nibbles) is
    variable u : nibbles(0 to 3) := (others => x"0");
  begin
    u(0 to a'high) := a(0 to 1);
    assert u = (x"1", x"2", x"0", x"0") severity failure;
    u := a & a;
    assert u = (x"1", x"2", x"1", x"2") severity failure;
    u := (others => x"F");
    u(a'length to 2 * a'length - 1) := nibbles(a);
    assert u = (x"F", x"F", x"1", x"2") severity failure;
  end procedure;
begin
  process
    variable flags : bit_vector(3 downto 2) := "11";
  begin
    run(1, 1, (7, 8), flags);
    joined_rows((x"1", x"2"));
    report "PASS";
    wait;
  end process;
end architecture;


-- ==== bf_partial_record_constant_aggregate_element ====
-- IEEE 1076-2008 6.4.2.2, 5.3.2.2, 9.3.3: a constant of a partially
-- constrained record subtype (one element left unconstrained) takes the
-- subtype of its value, so naming it as the element of an aggregate whose
-- context fully constrains the element (the UVVM ti_vvc_framework_support_pkg
-- shape) is legal; it is no one-bit scalar. nvc 1.23.1 and Vivado xsim
-- 2025.2.1 report "default 8".
library ieee;
use ieee.std_logic_1164.all;
use ieee.numeric_std.all;

package bf_partial_record_constant_pkg is
  type t_direction is (TRANSMIT, RECEIVE);
  type t_cfg is record
    dut_address : unsigned;
    width       : positive;
    descr       : string;
  end record;
  constant C_DEF : t_cfg(dut_address(0 downto 0)) := (
    dut_address => (others => '0'), width => 8, descr => "default");
  type t_cfg_array is array (natural range <>) of t_cfg;
  type t_cfg_dir_array is array (t_direction range <>) of t_cfg_array;
  constant C_ARR : t_cfg_dir_array(t_direction'low to t_direction'high)(0 to 0)(
    dut_address(0 downto 0), descr(1 to 7)) := (others => (others => C_DEF));
end package;

use work.bf_partial_record_constant_pkg.all;

entity bf_partial_record_constant_aggregate_element is
end entity;

architecture test of bf_partial_record_constant_aggregate_element is
begin
  process
  begin
    assert C_ARR(RECEIVE)(0).descr = "default"
      report "FAIL descr '" & C_ARR(RECEIVE)(0).descr & "'";
    assert C_ARR(TRANSMIT)(0).width = 8
      report "FAIL width " & integer'image(C_ARR(TRANSMIT)(0).width);
    assert C_ARR(TRANSMIT)(0).dut_address'length = 1
      report "FAIL address length";
    report "PASS";
    wait;
  end process;
end architecture;


-- ==== bf_vhdl_physical_quotient_contexts ====
-- The quotient of two values of a physical type is an integer (IEEE 1076-2008 9.2.7) wherever one is needed: as an
-- element of an aggregate, an actual, an index and an operand.
entity bf_vhdl_physical_quotient_contexts is end entity;
architecture sim of bf_vhdl_physical_quotient_contexts is
  type span is record low, high : time; count : natural; step : time; end record;
  type integers is array (0 to 2) of integer;
  type resistance is range 0 to 1000000000 units ohm; kohm = 1000 ohm; end units;
  function next_of(n : integer) return integer is begin return n + 1; end function;
begin
  process
    variable low : time := 1 ns;
    variable high : time := 9 ns;
    variable step : time := 1 ns;
    variable s : span;
    variable v : integers;
    variable r : resistance := 9 kohm;
    variable n : natural := 0;
  begin
    s := (low, high, (high - low + step) / step, step);
    assert s.count = 9 and s.step = 1 ns severity failure;
    s := (count => high / low, low => low, high => high, step => step);
    assert s.count = 9 severity failure;
    v := (high / low, (high - low) / (2 ns), r / (2 ohm));
    assert v = (9, 4, 4500) severity failure;
    assert next_of(-high / low) = -8 severity failure;
    v(high / (4 ns)) := 7;
    assert v = (9, 4, 7) severity failure;
    assert 3 + (100 us / (1 fs)) / 100000 = 1000003 severity failure;
    for i in 1 to high / step loop
      n := n + i;
    end loop;
    for i in (high - low) / (2 ns) - 1 downto low / high loop
      n := n + i;
    end loop;
    assert n = 51 severity failure;
    report "PASS";
    wait;
  end process;
end architecture;


-- ==== vhdl_physical_unit_selected_name ====
-- IEEE 1076-2019 5.2.4.1, 8.3: the unit name of a physical literal is a name,
-- so an expanded name selects a unit of a package (WORK.P.CM) and of
-- STD.STANDARD (STD.STANDARD.NS) without a use clause. Vivado xsim 2025.2.1
-- prints PASS; nvc 1.23.1 refuses the expanded unit names.
package vhdl_physical_unit_selected_name_pkg is
  type dist is range 0 to 1000000
    units
      mm;
      cm = 10 mm;
    end units;
end package;

entity vhdl_physical_unit_selected_name is
end entity;

architecture sim of vhdl_physical_unit_selected_name is
  constant d : work.vhdl_physical_unit_selected_name_pkg.dist
    := 5 work.vhdl_physical_unit_selected_name_pkg.cm;
  constant t : time := 3 std.standard.ns;
begin
  process
  begin
    wait for 2 std.standard.ns;
    -- No use clause makes the package's "=" for DIST visible: compare
    -- position numbers (16.2.3: 'POS of a physical value is in its base unit).
    if work.vhdl_physical_unit_selected_name_pkg.dist'pos(d) = 50 and t = 3 ns
      and now = 2 ns then
      report "PASS";
    else
      report "FAIL";
    end if;
    wait;
  end process;
end architecture;


-- ==== be_h6_q06_pkg_inst ====
-- IEEE 1076-2008 15.4.3, 4.9: an extended identifier is one identifier
-- (it may contain '.', its case matters, it is distinct from every basic
-- identifier): a package instantiation `is new work.\Gp.x\`. Gate BE H6 LRM-risk probe q06_pkg_inst. Vivado xsim 2025.2.1 passes.
package \Gp.x\ is
  generic (n : integer);
  constant k : integer := n * 2;
end package;
package \P.i\ is new work.\Gp.x\ generic map (n => 4);
entity q06_pkg_inst is end entity;
architecture t of q06_pkg_inst is
begin
  process begin if work.\P.i\.k = 8 then report "PASS"; else report "FAIL"; end if; wait; end process;
end architecture;


-- ==== be_h6_s10_pkg_generic_map ====
-- IEEE 1076-2008 15.4.3, 6.5.7.2: an extended identifier is one identifier
-- (it may contain '.', its case matters, it is distinct from every basic
-- identifier): named extended formals in a package generic map (whole and individual). Gate BE H6 LRM-risk probe s10_pkg_generic_map. Vivado xsim 2025.2.1 crashes on this design (SIGSEGV); the LRM value is asserted.
package s10_gp is
  generic (\K.g\ : integer; \V.w\ : bit_vector(0 to 1));
  constant k : integer := \K.g\ * 2;
  constant w : bit_vector(0 to 1) := \V.w\;
end package;
package s10_ip is new work.s10_gp generic map (\K.g\ => 5, \V.w\(0) => '1', \V.w\(1) => '0');
entity s10_pkg_generic_map is end entity;
architecture t of s10_pkg_generic_map is
begin
  process begin
    if work.s10_ip.k = 10 and work.s10_ip.w = "10" then report "PASS"; else report "FAIL"; end if; wait;
  end process;
end architecture;


-- ==== m45_port_formal_own_index_range ====
-- IEEE 1076-2008 6.5.6.3, 6.5.7.1, 8.4: a port formal of a constrained
-- subtype has its own index ranges, whatever the ranges of its actual: the
-- element p(9) of p : bit_vector(11 downto 8) associated with s(3 downto 0)
-- is s(1), matched by position (F-K-V25: a run-time range check of 9
-- against 3 downto 0 failed). Writes and reads of out, inout and in
-- formals, a constant and a run-time index, an ascending formal associated
-- with a descending slice, and an alias of the formal with other ranges
-- (6.6.2). Confirmed on Vivado xsim 2025.2.1.
entity m45_port_formal_own_index_range_out is
  port (p : out bit_vector(11 downto 8); u : inout bit_vector(0 to 3));
end entity;

architecture a of m45_port_formal_own_index_range_out is
  alias q : bit_vector(1 to 4) is u;
  signal i : integer := 10;
begin
  process
  begin
    p(9) <= '1';
    p(i) <= '1';
    u(0) <= '1';
    q(4) <= '1';
    wait;
  end process;
end architecture;

entity m45_port_formal_own_index_range_in is
  port (r : in bit_vector(20 downto 17); seen : out bit_vector(1 downto 0));
end entity;

architecture a of m45_port_formal_own_index_range_in is
  signal j : integer := 18;
begin
  seen <= r(20) & r(j);
end architecture;

entity m45_port_formal_own_index_range is
end entity;

architecture t of m45_port_formal_own_index_range is
  signal s : bit_vector(3 downto 0) := "0000";
  signal w : bit_vector(7 downto 0) := "00000000";
  signal k : bit_vector(3 downto 0) := "1011";
  signal seen : bit_vector(1 downto 0);
begin
  writer : entity work.m45_port_formal_own_index_range_out
    port map (p => s, u => w(7 downto 4));
  reader : entity work.m45_port_formal_own_index_range_in
    port map (r => k, seen => seen);
  process
    variable failures : natural := 0;
  begin
    wait for 1 ns;
    if s /= "0110" then
      report "s = " & to_string(s) & ", expected 0110" severity error;
      failures := failures + 1;
    end if;
    if w /= "10010000" then
      report "w = " & to_string(w) & ", expected 10010000" severity error;
      failures := failures + 1;
    end if;
    if seen /= "11" then
      report "seen = " & to_string(seen) & ", expected 11" severity error;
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


-- ==== m45_port_generic_actual_lengths_match ====
-- Array actuals of the formal's length are converted to its subtype by
-- position (IEEE 1076-2019 6.5.6.2, 6.5.6.3, 14.3.x): a string literal, a
-- bit-string literal, a positional aggregate, an ascending constant of
-- other bounds, a qualified expression and a concatenation of an element,
-- a slice and an element all take a 4-element descending formal (F-K-V172 keeps them
-- legal). Verified on Vivado xsim 2025.2.1 (PASS).
entity m45_port_generic_actual_lengths_match_sub is
  generic (g : bit_vector(3 downto 0));
  port (a, b, c, d, e, f : in bit_vector(3 downto 0));
end entity;

architecture a of m45_port_generic_actual_lengths_match_sub is
begin
  process
  begin
    wait for 1 ns;
    assert g = "1100" report "g = " & to_string(g) severity failure;
    assert a = "0101" report "a = " & to_string(a) severity failure;
    assert b = "1010" report "b = " & to_string(b) severity failure;
    assert c = "1001" report "c = " & to_string(c) severity failure;
    assert d = "0011" and d(3) = '0' and d(0) = '1'
      report "d = " & to_string(d) severity failure;
    assert e = "0110" report "e = " & to_string(e) severity failure;
    assert f = "1001" report "f = " & to_string(f) severity failure;
    report "PASS";
    wait;
  end process;
end architecture;

entity m45_port_generic_actual_lengths_match is
end entity;

architecture test of m45_port_generic_actual_lengths_match is
  constant up : bit_vector(1 to 4) := "0011";
begin
  u : entity work.m45_port_generic_actual_lengths_match_sub
    generic map (g => "1100")
    port map (a => "0101", b => x"A", c => ('1', '0', '0', '1'), d => up,
              e => bit_vector'("0110"), f => "1" & up(1 to 2) & '1');
end architecture;


-- ==== vhdl_port_conversion_slice ====
-- IEEE 1076-2008 6.5.7.1, 14.7.3.2: an out formal with a conversion function
-- in its formal part, associated with a slice or an element of its actual,
-- is a source of that subelement only. The converted driving value reaches
-- the actual in the same simulation cycle as the formal changes, as for an
-- association with the whole actual.
library ieee;
use ieee.std_logic_1164.all;

entity vhdl_port_conversion_slice_src is
  port (go : in std_logic;
        b : out bit_vector(1 downto 0);
        e : out bit);
end entity;

architecture rtl of vhdl_port_conversion_slice_src is
begin
  b <= "10" when go = '1' else "01";
  e <= '1' when go = '1' else '0';
end architecture;

library ieee;
use ieee.std_logic_1164.all;

entity vhdl_port_conversion_slice is
end entity;

architecture sim of vhdl_port_conversion_slice is
  signal go : std_logic := '0';
  -- Whole actual, the reference timing.
  signal w : std_logic_vector(1 downto 0);
  -- Slice of a resolved actual with other sources on its other elements.
  signal r : std_logic_vector(3 downto 0);
  -- Slice and element of an unresolved actual.
  signal u : std_ulogic_vector(3 downto 0);
begin
  whole : entity work.vhdl_port_conversion_slice_src
    port map (go => go, to_stdlogicvector(b) => w, e => open);
  resolved : entity work.vhdl_port_conversion_slice_src
    port map (go => go, to_stdlogicvector(b) => r(2 downto 1),
              to_stdulogic(e) => r(0));
  unresolved : entity work.vhdl_port_conversion_slice_src
    port map (go => go, to_stdulogicvector(b) => u(3 downto 2),
              to_stdulogic(e) => u(1));
  r(3) <= '1';
  u(0) <= '0';

  check : process
  begin
    wait for 1 ns;
    assert w = "01" and r = "1010" and u = "0100"
      report "FAIL initial values " & to_string(w) & " " & to_string(r)
        & " " & to_string(u) severity failure;
    go <= '1';
    wait for 0 ns;
    -- Delta 1: go updated; the formals are not yet updated.
    assert w = "01" and r = "1010" and u = "0100"
      report "FAIL actuals changed with go " & to_string(w) & " "
        & to_string(r) & " " & to_string(u) severity failure;
    wait for 0 ns;
    -- Delta 2: the formals updated and, with them, every actual.
    assert w = "10"
      report "FAIL whole actual " & to_string(w) severity failure;
    assert r = "1101"
      report "FAIL resolved slice lags its formal " & to_string(r)
        severity failure;
    assert u = "1010"
      report "FAIL unresolved slice lags its formal " & to_string(u)
        severity failure;
    assert r'event and u'event
      report "FAIL actuals have no event" severity failure;
    wait for 0 ns;
    assert not r'event and not u'event
      report "FAIL actuals changed again a delta later" severity failure;
    report "PASS";
    wait;
  end process;
end architecture;


-- ==== vhdl_port_element_resolved ====
-- IEEE 1076-2008 6.5.7.1, 14.7.3.2: a formal associated with a slice of a
-- resolved actual is a source of that slice only. The resolution function
-- combines it with the slice's other sources in the same simulation cycle as
-- the formal changes, and the actual's other elements keep their own
-- sources.
library ieee;
use ieee.std_logic_1164.all;

entity vhdl_port_element_resolved_src is
  port (go : in std_logic;
        y : out std_logic_vector(1 downto 0));
end entity;

architecture rtl of vhdl_port_element_resolved_src is
begin
  y <= "10" when go = '1' else "01";
end architecture;

library ieee;
use ieee.std_logic_1164.all;

entity vhdl_port_element_resolved is
end entity;

architecture sim of vhdl_port_element_resolved is
  signal go : std_logic := '0';
  signal r : std_logic_vector(3 downto 0);
begin
  u : entity work.vhdl_port_element_resolved_src
    port map (go => go, y => r(1 downto 0));
  -- Second sources of r(1) and r(0); the only sources of r(3 downto 2).
  r(1) <= 'Z';
  r(0) <= '1';
  r(3 downto 2) <= "10";

  check : process
  begin
    wait for 1 ns;
    assert r = "1001"
      report "FAIL initial resolution " & to_string(r) severity failure;
    go <= '1';
    wait for 0 ns;
    -- Delta 1: go updated; the child's assignments are not yet effective.
    assert r = "1001"
      report "FAIL r changed with go " & to_string(r) severity failure;
    wait for 0 ns;
    -- Delta 2: y updated and, with it, the slice it drives.
    assert r = "101X"
      report "FAIL r did not resolve its port sources in the same delta "
        & to_string(r) severity failure;
    assert r'event report "FAIL r has no event" severity failure;
    wait for 0 ns;
    assert not r'event
      report "FAIL r changed again a delta later" severity failure;
    report "PASS";
    wait;
  end process;
end architecture;


-- ==== vhdl_port_element_wiring ====
-- IEEE 1076-2008 6.5.7.1, 14.7.3.2, 14.7.3.3: a formal associated with an
-- element of its actual has the element's effective value (in) or drives the
-- element (out) in the same simulation cycle, with no delta of its own. The
-- child's assignment is the only delta between s(i) and r(i).
library ieee;
use ieee.std_logic_1164.all;
use ieee.numeric_std.all;

entity vhdl_port_element_wiring_inc is
  port (a : in std_logic_vector(3 downto 0);
        y : out std_logic_vector(3 downto 0));
end entity;

architecture rtl of vhdl_port_element_wiring_inc is
begin
  y <= std_logic_vector(unsigned(a) + 1);
end architecture;

library ieee;
use ieee.std_logic_1164.all;

entity vhdl_port_element_wiring is
end entity;

architecture sim of vhdl_port_element_wiring is
  type nibbles is array (0 to 2) of std_logic_vector(3 downto 0);
  signal s : nibbles := (others => x"0");
  signal r : nibbles;
begin
  lanes : for i in 0 to 2 generate
    u : entity work.vhdl_port_element_wiring_inc
      port map (a => s(i), y => r(i));
  end generate;

  check : process
  begin
    wait for 1 ns;
    assert r(0) = x"1" and r(1) = x"1" and r(2) = x"1"
      report "FAIL wired elements did not settle" severity failure;
    s(1) <= x"5";
    wait for 0 ns;
    -- Delta 1: s(1) and the child's formal a updated; y not yet.
    assert s(1) = x"5" report "FAIL s(1) not updated" severity failure;
    assert r(1) = x"1"
      report "FAIL r(1) changed in the delta of s(1)" severity failure;
    wait for 0 ns;
    -- Delta 2: the child's assignment updated y and, with it, r(1).
    assert r(1) = x"6"
      report "FAIL r(1) did not follow y in the same delta" severity failure;
    assert r(1)'event report "FAIL r(1) has no event" severity failure;
    assert r(0) = x"1" and r(2) = x"1"
      report "FAIL other elements changed" severity failure;
    wait for 0 ns;
    assert not r(1)'event
      report "FAIL r(1) changed again a delta later" severity failure;
    report "PASS";
    wait;
  end process;
end architecture;


-- ==== bf_vhdl_postponed_assignments ====
-- A concurrent signal assignment of any form may be postponed (IEEE 1076-2008 11.6): it executes in
-- the last delta cycle of a time, so it sees the settled values only (14.7.5.3).
entity bf_vhdl_postponed_assignments is
end entity;

architecture test of bf_vhdl_postponed_assignments is
  type int_array is array (natural range <>) of integer;
  signal a, b, sum, late, chosen, selected, ordinary : integer := 0;
  signal pair : int_array(1 to 2);
  signal first, second : integer := 0;
  signal late_events, ordinary_events : integer := 0;
  signal in_generate : integer := 0;
begin
  b <= a;
  sum <= a + b;
  ordinary <= sum;
  postponed late <= sum after 1 ns;
  when_form : postponed chosen <= 10 after 1 ns when a = b else 20 after 1 ns;
  with_form : postponed with a - b select
    selected <= 1 after 1 ns when 0, 2 after 1 ns when others;
  pair <= (a, b);
  postponed (first, second) <= pair after 1 ns;
  g : for i in 1 to 1 generate
    postponed in_generate <= sum + i after 1 ns;
  end generate;

  count_late : process (late)
  begin
    late_events <= late_events + 1;
  end process;
  count_ordinary : process (ordinary)
  begin
    ordinary_events <= ordinary_events + 1;
  end process;

  check : process
  begin
    wait for 10 ns;
    a <= 3;
    wait for 10 ns;
    assert late = 6 and late_events = 2
      report "late " & integer'image(late) & " " & integer'image(late_events) severity failure;
    assert ordinary = 6 and ordinary_events = 3
      report "ordinary " & integer'image(ordinary_events) severity failure;
    assert chosen = 10 report "conditional" severity failure;
    assert selected = 1 report "selected" severity failure;
    assert first = 3 and second = 3 report "aggregate target" severity failure;
    assert in_generate = 7 report "generate" severity failure;
    report "PASS";
    wait;
  end process;
end architecture;


-- ==== bf_vhdl_postponed_attributes ====
-- A postponed process runs in the last simulation cycle of its time: S'EVENT and S'ACTIVE are true
-- in it for the events of that cycle only, also when they resume no other process (IEEE 1076-2008
-- 14.7.5.3, 16.2.4).
entity bf_vhdl_postponed_attributes is
end entity;

architecture test of bf_vhdl_postponed_attributes is
  signal early, late, last_only : bit := '0';
  signal pair : bit_vector(1 downto 0) := "00";
  signal runs : integer := 0;
begin
  early <= '1' after 2 ns, '0' after 7 ns;
  late <= early;
  last_only <= '1' after 4 ns;
  pair <= "01" after 3 ns, "01" after 5 ns;

  postponed process (early)
  begin
    if now > 0 ns then
      assert not early'event and not early'active report "a later cycle followed" severity failure;
      assert early'last_event = 0 ns and early'last_value /= early report "last event" severity failure;
    end if;
  end postponed process;

  postponed process (late)
  begin
    if now > 0 ns then
      assert late'event and late'active report "the last cycle" severity failure;
      assert not early'event report "the cycle before" severity failure;
    end if;
  end postponed process;

  postponed process (last_only)
  begin
    if now > 0 ns then
      assert last_only'event and last_only'active report "an event without other readers" severity failure;
    end if;
  end postponed process;

  postponed process (pair)
  begin
    if now > 0 ns then
      assert pair(0)'event and not pair(1)'event report "elements" severity failure;
    end if;
  end postponed process;

  postponed assert not early'event report "early'event at " & time'image(now) severity failure;

  postponed process
  begin
    wait for 5 ns;
    assert pair'active and not pair'event report "a transaction without an event" severity failure;
    wait for 5 ns;
    report "PASS";
    wait;
  end postponed process;
end architecture;


-- ==== vhdl_batch57_predefined_array_subtype_literals_20261013 ====
library ieee;
use ieee.std_logic_1164.all;
use ieee.numeric_std.all;

entity vhdl_batch57_predefined_array_subtype_literals_20261013 is
end entity;

architecture test of vhdl_batch57_predefined_array_subtype_literals_20261013 is
    subtype str16 is string(1 to 16);
    type text_table_t is array (natural range <>) of str16;
    constant TEXTS : text_table_t := (
        "0123456789ABCDEF",
        "fedcba9876543210");

    subtype byte_t is bit_vector(7 downto 0);
    type byte_table_t is array (natural range <>) of byte_t;
    constant BYTES : byte_table_t := (X"08", X"10", X"20");

    type sub_t is record
        f : unsigned(1 to 2);
    end record;
    type rec_t is record
        x : unsigned(7 downto 0);
        y : integer;
        z : sub_t;
    end record;
    type mem_t is array (natural range <>) of sub_t;
    constant RECORD_VALUE : rec_t := ("10X01U-H", 5, (f => "0U"));
    constant RECORDS : mem_t := ((f => "1U"), (f => "10"));
begin
    check: process is
    begin
        assert TEXTS(0) = "0123456789ABCDEF"
            report "constrained STRING element lost literal length or value"
            severity failure;
        assert BYTES(0) = X"08" and BYTES(1) = X"10"
                and BYTES(2) = X"20"
            report "constrained BIT_VECTOR element lost bit-string literal"
            severity failure;
        assert RECORD_VALUE.x(7) = '1' and RECORD_VALUE.x(0) = 'H'
                and RECORD_VALUE.y = 5 and RECORD_VALUE.z.f(1) = '0'
                and RECORD_VALUE.z.f(2) = 'U'
            report "numeric_std unsigned record literal lost its context"
            severity failure;
        assert RECORDS(0).f(1) = '1' and RECORDS(0).f(2) = 'U'
                and RECORDS(1).f(1) = '1' and RECORDS(1).f(2) = '0'
            report "numeric_std unsigned array element literals lost context"
            severity failure;
        report "PASS";
        wait;
    end process;
end architecture;


-- ==== vhdl_predefined_min_max_to_string ====
-- IEEE 1076-2008 5.2.6, 5.3.2.4 and 9.2: the predefined MINIMUM, MAXIMUM
-- and TO_STRING operations, string literals of character enumerations,
-- matching equality with metavalues, and logical operators with one
-- scalar and one array operand.
library ieee;
use ieee.std_logic_1164.all;

entity vhdl_predefined_min_max_to_string is
end entity;

architecture a of vhdl_predefined_min_max_to_string is
  type my_char is ('a', 'b', 'c');
  type char_vector is array (natural range <>) of my_char;
  type int_vector is array (natural range <>) of integer;
  type freq is range 0 to 1000000
    units
      hz;
      khz = 1000 hz;
    end units;
  type freq_vector is array (natural range <>) of freq;
begin
  process
    variable i : integer;
    variable r : real := 1.23456;
    variable v : int_vector(1 to 3) := (1, 9, 4);
    variable c : char_vector(1 to 3) := "bca";
    variable f : freq_vector(1 to 2) := (3 khz, 20 hz);
    variable sa : bit := '1';
    variable sv : bit_vector(1 to 3) := "101";
    variable sl : std_ulogic := '1';
  begin
    assert maximum(3, 7) = 7 report "maximum integer" severity error;
    assert minimum(-3, 2) = -3 report "minimum integer" severity error;
    assert maximum(2.5, 1.0) = 2.5 report "maximum real" severity error;
    assert maximum(v) = 9 and minimum(v) = 1 report "integer array" severity error;
    assert minimum(int_vector'(5, -1, 2)) = -1 report "qualified aggregate" severity error;
    assert minimum(f) = 20 hz and maximum(f) = 3 khz report "physical array" severity error;
    assert to_string(c) = "bca" report "character enumeration string" severity error;
    assert to_string(char_vector'("abc")) = "abc" report "qualified string" severity error;
    assert to_string(f(1)) = "3000 hz" report "physical image" severity error;
    assert to_string(r, 2) = "1.23" report "real digits" severity error;
    assert to_string(r, "%1.1f") = "1.2" report "real format" severity error;
    assert to_string(50 ns, unit => us) = "0.05 us" report "time unit" severity error;
    assert to_string(now, unit => us) = "0 us" report "current time unit" severity error;
    assert to_string(character'('X')) = "X" report "character" severity error;
    assert (sa and sv) = "101" and (sa xnor sv) = "101" report "scalar and array" severity error;
    assert (sv nor sa) = "000" report "array nor scalar" severity error;
    assert (sl ?= 'Z') = 'X' and (sl ?= '-') = '1' report "matching metavalue" severity error;
    report "PASS";
    wait;
  end process;
end architecture;


-- ==== be_h6_q01_proc_call ====
-- IEEE 1076-2008 15.4.3, 8.3, 10.7: an extended identifier is one identifier
-- (it may contain '.', its case matters, it is distinct from every basic
-- identifier): a procedure call through an extended procedure name and an expanded name. Gate BE H6 LRM-risk probe q01_proc_call. Vivado xsim 2025.2.1 passes.
entity q01_proc_call is end entity;
architecture t of q01_proc_call is
  procedure \Pr.c\(x : out integer) is begin x := 7; end procedure;
begin
  process variable v : integer; begin \Pr.c\(v); if v = 7 then report "PASS"; else report "FAIL"; end if; wait; end process;
end architecture;


-- ==== vhdl_procedure_constant_actuals ====
-- Each call of a procedure receives its own actual values (IEEE 1076-2008
-- 4.2.2.2), including locally static ones.
entity vhdl_procedure_constant_actuals is
end entity;

architecture sim of vhdl_procedure_constant_actuals is
begin
  process
    variable total : integer := 0;
    procedure accumulate(n : integer) is
    begin
      for i in 1 to n loop
        total := total + 1;
      end loop;
      total := total + n * 100;
    end procedure;
  begin
    accumulate(3);
    accumulate(5);
    -- 3 + 300 + 5 + 500
    if total = 808 then
      report "PASS";
    else
      report "FAIL total=" & integer'image(total) severity error;
    end if;
    wait;
  end process;
end architecture;


-- ==== vhdl_procedure_string_actual_range_batch58 ====

entity vhdl_procedure_string_actual_range_batch58 is
end entity;

architecture sim of vhdl_procedure_string_actual_range_batch58 is
  subtype descending_text is string(7 downto 5);
  constant descending_actual : descending_text := "xyz";
begin
  check_actual_ranges : process
    variable result : boolean;

    procedure check_range(
      value : in string;
      expected_left : in integer;
      expected_right : in integer;
      expected_ascending : in boolean;
      passed : out boolean
    ) is
      variable visited : natural := 0;
    begin
      visited := 0;
      for index in value'range loop
        visited := visited + 1;
      end loop;
      passed := value'left = expected_left
        and value'right = expected_right
        and value'ascending = expected_ascending
        and visited = value'length;
    end procedure;

    procedure check_default(
      value : in string := descending_actual;
      passed : out boolean
    ) is
    begin
      passed := value'left = 7
        and value'right = 5
        and not value'ascending;
    end procedure;
  begin
    check_range("VHDL", 1, 4, true, result);
    assert result
      report "FAIL unconstrained STRING literal actual lost its bounds"
      severity failure;

    check_range("", 1, 0, true, result);
    assert result
      report "FAIL null STRING actual lost its null ascending range"
      severity failure;

    check_range(descending_actual, 7, 5, false, result);
    assert result
      report "FAIL constrained descending STRING actual lost its direction"
      severity failure;

    check_default(passed => result);
    assert result
      report "FAIL default STRING actual lost its bounds"
      severity failure;

    assert false report "PASS" severity note;
    wait;
  end process;
end architecture;


-- ==== bf_vhdl_process_relations_of_runtime_slices ====
-- Relations and logical operations of slices with run-time bounds in a
-- process body and in a procedure without array formals: arrays of other
-- lengths are unequal (9.2.3), logical operations have their operands'
-- length (9.2.2), orderings compare element by element.
library ieee;
use ieee.std_logic_1164.all;

entity bf_vhdl_process_relations_of_runtime_slices is
end entity;

architecture sim of bf_vhdl_process_relations_of_runtime_slices is
  constant l2 : bit_vector(1 to 2) := "10";
begin
  process
    variable v : bit_vector(1 to 8) := "10111010";
    variable sv : std_logic_vector(1 to 8) := "10111010";
    variable k : integer := 1;
    variable m : integer := 3;
    variable p : integer := 4;
    variable q : integer := 6;
    variable ok : boolean := true;
    procedure check(cond : boolean; msg : string) is
    begin
      if not cond then
        report "FAIL: " & msg severity error;
        ok := false;
      end if;
    end procedure;
    procedure u is
    begin
      check(not (v(k to m) = l2), "u = shorter");
      check(v(k to m) /= "1011", "u /= longer");
      check((v(k to m) or v(p to q)) = "111", "u or");
      check(not ((not v(k to m)) = v(k to m)), "u not");
    end procedure;
  begin
    check(not (v(k to m) = l2), "p = shorter");
    check(v(k to m) /= "1011", "p /= longer");
    check(v(k to m) = "101", "p = same length");
    check((v(k to m) or v(p to q)) = "111", "p or");
    check((v(k to m) and v(p to q)) = (v(p to q) and v(k to m)), "p and commutes");
    check((not v(k to m)) = "010", "p not");
    check(v(k to m) < v(p to q), "p <");
    check(not (v(p to q) <= v(k to m)), "p <=");
    check(sv(k to m) < sv(p to q), "slv <");
    check((sv(k to m) xor sv(p to q)) = "011", "slv xor");
    u;
    if ok then
      report "PASS" severity note;
    end if;
    wait;
  end process;
end architecture;


-- ==== vhdl_process_unconstrained_constant_aggregate ====
-- IEEE 1076-2008 6.4.2.2, 5.3.2.2, 9.3.3.3: a constant of an unconstrained
-- array subtype declared in a process or subprogram takes the index range of
-- its initial value; a positional aggregate's index range starts at the left
-- bound of the index subtype (NATURAL for INTEGER_VECTOR: 0), a named one
-- has its choices'. Expected values from the LRM; not verified on another
-- simulator.
entity vhdl_process_unconstrained_constant_aggregate is
end entity;

architecture sim of vhdl_process_unconstrained_constant_aggregate is
  type iarr is array (natural range <>) of integer;
  function middle return integer is
    constant k : integer_vector := (4, 5, 6);
  begin
    return k(1);
  end function;
begin
  process
    variable n : integer := 2;
    constant a3 : integer_vector := (1, 2, 0);
    constant a4 : iarr := (7, 8);
    constant a5 : integer_vector := (2 => 5, 3 => 6);
    constant a6 : integer_vector := (1, n, 0);
    variable total : integer := 0;
  begin
    assert a3'length = 3 and a3'left = 0 and a3'right = 2 severity failure;
    assert a3(0) = 1 and a3(1) = 2 and a3(2) = 0 severity failure;
    for i in a3'range loop
      total := total + a3(i);
    end loop;
    assert total = 3 severity failure;
    assert a4'length = 2 and a4(1) = 8 severity failure;
    assert a5'left = 2 and a5(3) = 6 severity failure;
    assert a6(1) = 2 severity failure;
    assert middle = 5 severity failure;
    report "PASS";
    wait;
  end process;
end architecture;


-- ==== vhdl_port_shared_drivers ====
-- Each instance's port is a source of its own of the signal it drives (IEEE
-- 1076-2008 6.4.2.3, 14.7.2): instances of one architecture that differ only
-- in the place of their driver among the signal's sources, or in nothing.
library ieee;
use ieee.std_logic_1164.all;
entity vhdl_port_shared_drivers_idle is
  port (b : inout std_logic; v : inout std_logic_vector(3 downto 0));
end entity;
architecture sim of vhdl_port_shared_drivers_idle is
begin
  b <= 'Z';
  v <= (others => 'Z');
end architecture;

library ieee;
use ieee.std_logic_1164.all;
entity vhdl_port_shared_drivers_device is
  port (en, d : in std_logic; at : in integer; b : inout std_logic;
    v : inout std_logic_vector(3 downto 0); w : inout std_logic_vector(3 downto 0));
end entity;
architecture sim of vhdl_port_shared_drivers_device is
begin
  b <= d when en = '1' else 'Z';
  v(2 downto 1) <= d & d when en = '1' else "ZZ";
  v(3) <= 'Z';
  v(0) <= 'Z';
  process (en, d, at)
  begin
    w <= (others => 'Z');
    if en = '1' then
      w(at) <= d;
    end if;
  end process;
end architecture;

library ieee;
use ieee.std_logic_1164.all;
entity vhdl_port_shared_drivers is
end entity;
architecture sim of vhdl_port_shared_drivers is
  signal b, one, two : std_logic;
  signal v, w, x, y : std_logic_vector(3 downto 0);
  signal e1, e2, d1, d2, both : std_logic := '0';
  signal a1, a2 : integer := 0;
begin
  i1 : entity work.vhdl_port_shared_drivers_idle port map (b, v);
  i2 : entity work.vhdl_port_shared_drivers_idle port map (b, v);
  u1 : entity work.vhdl_port_shared_drivers_device port map (e1, d1, a1, b, v, w);
  u2 : entity work.vhdl_port_shared_drivers_device port map (e2, d2, a2, b, v, w);
  -- The first source of one signal, the second of the other.
  p1 : entity work.vhdl_port_shared_drivers_device port map (e1, d1, a1, one, x, x);
  p2 : entity work.vhdl_port_shared_drivers_idle port map (one, x);
  q1 : entity work.vhdl_port_shared_drivers_idle port map (two, y);
  q2 : entity work.vhdl_port_shared_drivers_device port map (e2, d2, a2, two, y, y);
  -- Alike in every signal.
  s1 : entity work.vhdl_port_shared_drivers_device port map (both, d1, a1, b, v, w);
  s2 : entity work.vhdl_port_shared_drivers_device port map (both, d1, a1, b, v, w);
  process
    procedure check(ok : boolean; what : string) is
    begin
      assert ok report "a driver of another instance: " & what severity failure;
    end procedure;
  begin
    b <= '1';
    v <= "1010";
    w <= "ZZZZ";
    wait for 1 ns;
    check(b = '1' and v = "1010", "constant");
    b <= 'Z';
    v <= "ZZZZ";
    wait for 1 ns;
    check(b = 'Z' and v = "ZZZZ" and w = "ZZZZ", "released");
    check(one = 'Z' and two = 'Z' and x = "ZZZZ" and y = "ZZZZ", "released pair");
    e1 <= '1';
    d1 <= '1';
    a1 <= 1;
    wait for 1 ns;
    check(b = '1' and v = "Z11Z" and w = "ZZ1Z", "first drives");
    check(one = '1' and two = 'Z' and x = "Z11Z" and y = "ZZZZ", "first of the pair");
    e1 <= '0';
    e2 <= '1';
    a2 <= 3;
    wait for 1 ns;
    check(b = '0' and v = "Z00Z" and w = "0ZZZ", "second drives");
    check(one = 'Z' and two = '0' and x = "ZZZZ" and y = "000Z", "second of the pair");
    e1 <= '1';
    a1 <= 3;
    wait for 1 ns;
    check(b = 'X' and v = "ZXXZ" and w = "XZZZ", "both drive");
    e1 <= '0';
    e2 <= '0';
    both <= '1';
    wait for 1 ns;
    check(b = '1' and v = "Z11Z" and w = "1ZZZ", "alike drive");
    both <= '0';
    wait for 1 ns;
    check(b = 'Z' and v = "ZZZZ" and w = "ZZZZ", "alike released");
    report "PASS";
    wait;
  end process;
end architecture;
