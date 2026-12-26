-- fsim: top=be_r5_vhdl_generic_aggregate_actual_selection(a) top=be_r5_vhdl_generic_package_object_subtype(x) top=bf_vhdl_generic_range_slice_length(sim) top=d8_generic_default_composite(test) top=d8_generic_package_port_type(test) top=d8_generic_subprogram_overloaded_actual(test) top=d8_generic_type_result(test) top=vhdl_generic_elaborated_composite(sim) top=vhdl_generic_integer_array_generate(sim) top=generic_package_generic_values(sim) top=generic_package_protected_instances(sim) top=bf_vhdl_heap_field_far_window(sim) top=bf_vhdl_heap_fifo(sim) top=vhdl_hidden_true_implicit_conditions(sim) top=bf_vhdl_implicit_condition_declared_operator(sim) top=bf_vhdl_implicit_condition_operator top=m45_vhdl_two_incomplete_types(t) top=vhdl_index_constraint_open_element(test) top=individual_association(sim) top=be_r5_vhdl_inout_slice_actuals(a) top=vhdl_generic_forwarded_values(sim) top=vhdl_generic_package_in_region(sim) std=2008 top=vhdl_generic_map_order(sim) top=vhdl_generic_evaluated_actuals(sim) top=vhdl_component_generic_scope(sim)
-- SPDX-License-Identifier: Apache-2.0
-- Topic file: 25 self-checking designs, each run as its own top (run_compliance.cmake).

-- ==== be_r5_vhdl_generic_aggregate_actual_selection ====
-- BE R5 (F-BE-R5-GENERIC-AGG-SELECT): a generic constant has the value of its
-- actual, fixed when the generic is elaborated (IEEE 1076-2008 6.5.6.2,
-- 14.3.2). Elements of a generic whose actual or default is an aggregate are
-- selected by static and dynamic indices (8.4), element by element down to a
-- scalar, in descending and ascending index ranges, for a default and for an
-- actual of an instance. X_DSP48A1 names elements of 2304-element delay
-- generics this way some 2000 times. An element of a constant, or of a
-- generic's default, chosen by a discrete range choice (`8 to 9 => '1'`,
-- 9.3.3.3) and named by a static index has that choice's value, not the
-- `others` value (wrong '0' in 782f5494 and later for constants).
-- Verified: nvc 1.23.1 PASS, Vivado xsim 2025.2.1 PASS.
package be_r5_generic_agg_pkg is
  type time_pair is array (0 to 1) of time;
  type time_vector_pair_down is array (natural range <>) of time_pair;
  subtype time_pairs is time_vector_pair_down(2303 downto 0);
  type integer_up is array (1 to 300) of integer;
end package;

use work.be_r5_generic_agg_pkg.all;
entity be_r5_generic_agg_cell is
  generic (
    g_down : time_pairs := (0 => (1 ps, 2 ps), 5 => (3 ps, 4 ps),
                                       2303 => (11 ps, 12 ps),
                                       others => (7 ps, 8 ps));
    g_up : integer_up := (1 => 10, 2 => 20, others => -1);
    g_bits : bit_vector(0 to 1199) := (17 => '1', 1100 to 1103 => '1',
                                       others => '0'));
  port (done : out boolean);
end entity;

architecture a of be_r5_generic_agg_cell is
  constant c_up : bit_vector(0 to 15) := (3 => '1', 8 to 9 => '1',
                                          others => '0');
  constant c_down : bit_vector(15 downto 0) := (12 downto 10 => '1',
                                                1 => '1', others => '0');
  constant c_int : integer_up := (1 => 10, 100 to 102 => 7, others => -1);
begin
  process
    variable bad : natural := 0;
    variable s : time := 0 ps;
    variable n : integer := 0;
  begin
    -- Static selections.
    if g_down(0)(0) /= 1 ps or g_down(0)(1) /= 2 ps then bad := bad + 1; end if;
    if g_down(5)(1) /= 4 ps then bad := bad + 1; end if;
    if g_down(2303)(0) /= 11 ps then bad := bad + 1; end if;
    if g_down((2303 - 0) - 48 * 2)(1) /= 8 ps then bad := bad + 1; end if;
    if g_up(1) /= 10 or g_up(2) /= 20 or g_up(7) /= -1 then bad := bad + 1; end if;
    if g_bits(17) /= '1' or g_bits(18) /= '0' or g_bits(1102) /= '1' then
      bad := bad + 1;
    end if;
    if c_up(3) /= '1' or c_up(8) /= '1' or c_up(9) /= '1' or c_up(10) /= '0'
       or c_up(7) /= '0' then
      bad := bad + 1;
    end if;
    if c_down(12) /= '1' or c_down(11) /= '1' or c_down(10) /= '1'
       or c_down(9) /= '0' or c_down(13) /= '0' or c_down(1) /= '1' then
      bad := bad + 1;
    end if;
    if c_int(100) /= 7 or c_int(102) /= 7 or c_int(103) /= -1 or c_int(1) /= 10
    then
      bad := bad + 1;
    end if;
    -- Dynamic selections.
    for i in g_down'range loop
      s := s + g_down(i)(1);
    end loop;
    -- 2301 others (8 ps) + 2 ps + 4 ps + 12 ps.
    if s /= 2301 * 8 ps + 18 ps then bad := bad + 1; end if;
    for i in g_up'range loop
      n := n + g_up(i);
    end loop;
    if n /= 10 + 20 - 298 then bad := bad + 1; end if;
    n := 0;
    for i in g_bits'range loop
      if g_bits(i) = '1' then n := n + i; end if;
    end loop;
    if n /= 17 + 1100 + 1101 + 1102 + 1103 then bad := bad + 1; end if;
    -- A slice of a selection, and the whole generic.
    if g_bits(1100 to 1103) /= "1111" or g_down(5) /= (3 ps, 4 ps) then
      bad := bad + 1;
    end if;
    assert bad = 0 report "FAIL cell " & integer'image(bad) severity failure;
    done <= bad = 0;
    wait;
  end process;
end architecture;

entity be_r5_vhdl_generic_aggregate_actual_selection is
end entity;

architecture a of be_r5_vhdl_generic_aggregate_actual_selection is
  signal d0, d1 : boolean := false;
begin
  dflt : entity work.be_r5_generic_agg_cell port map (done => d0);
  actual : entity work.be_r5_generic_agg_cell
    generic map (
      g_down => (0 => (1 ps, 2 ps), 5 => (3 ps, 4 ps), 2303 => (11 ps, 12 ps),
                 others => (7 ps, 8 ps)),
      g_up => (1 => 10, 2 => 20, others => -1),
      g_bits => (17 => '1', 1100 to 1103 => '1', others => '0'))
    port map (done => d1);
  process
  begin
    wait for 1 ns;
    assert d0 report "FAIL default" severity failure;
    assert d1 report "FAIL actual" severity failure;
    report "PASS";
    wait;
  end process;
end architecture;


-- ==== be_r5_vhdl_generic_package_object_subtype ====
-- IEEE 1076-2008 16.2.2, 4.9: in a generic package whose generic constant
-- `init` is of the formal generic type t, `variable v : init'subtype` has
-- the fully constrained subtype of the instance's `init` (UNSIGNED(4 downto
-- 0) here). Vivado xsim 2025.2.1 and nvc 1.23.1 PASS.
library ieee;
use ieee.numeric_std.all;
package be_r5_object_subtype_gp is
  generic (type t; init : t; function "+" (l : t; r : integer) return t is <>);
  function bump (n : integer) return t;
end package;

package body be_r5_object_subtype_gp is
  function bump (n : integer) return t is
    variable v : init'subtype := init;
  begin
    v := v + n;
    return v;
  end function;
end package body;

library ieee;
use ieee.numeric_std.all;
package be_r5_object_subtype_p5 is new work.be_r5_object_subtype_gp
  generic map (t => unsigned, init => to_unsigned(1, 5));

library ieee;
use ieee.numeric_std.all;
use work.be_r5_object_subtype_p5.all;
entity be_r5_vhdl_generic_package_object_subtype is
end entity;

architecture x of be_r5_vhdl_generic_package_object_subtype is
begin
  process
    variable us : unsigned(4 downto 0);
  begin
    us := bump(3);
    assert us = to_unsigned(4, 5) report "FAIL " & to_string(us) severity failure;
    report "PASS";
    wait;
  end process;
end architecture;


-- ==== bf_vhdl_generic_range_slice_length ====
-- A slice by a generic's range attribute (`c(g'RANGE)`, IEEE 1076-2008
-- 8.5) has the length of that range (16.2.3). Folded where the generic is
-- known, it was taken for an indexed name, so its 'LENGTH was its element
-- type's: 9 for a STD_LOGIC_VECTOR prefix (STD_ULOGIC has nine values).
library ieee;
use ieee.std_logic_1164.all;

entity bf_vhdl_generic_range_slice_length is
  generic (
    g24 : std_logic_vector(2 to 4) := "0Z1";
    gd : std_logic_vector(5 downto 3) := "01Z";
    gb : bit_vector(6 to 7) := "01");
end entity;

architecture sim of bf_vhdl_generic_range_slice_length is
  constant c8 : std_logic_vector(1 to 8) := "10XZ01UH";
  constant u8 : std_ulogic_vector(1 to 8) := "10XZ01UH";
  constant k : integer := c8(g24'range)'length;
  signal s8 : std_logic_vector(1 to 8) := "10XZ01UH";
begin
  process
    variable errors : natural := 0;
    variable v8 : std_logic_vector(1 to 8) := "10XZ01UH";
    variable n : integer;

    procedure check(what : string; got, want : integer) is
    begin
      if got /= want then
        report what & ": got " & integer'image(got) & ", expected "
          & integer'image(want) severity error;
        errors := errors + 1;
      end if;
    end procedure;
  begin
    n := c8(g24'range)'length;
    check("constant slice length", n, 3);
    check("constant declaration", k, 3);
    check("variable slice length", v8(g24'range)'length, 3);
    check("signal slice length", s8(g24'range)'length, 3);
    check("std_ulogic_vector slice length", u8(g24'range)'length, 3);
    check("reverse range length", c8(gd'reverse_range)'length, 3);
    check("other generic's range length", c8(gb'range)'length, 2);
    check("slice left", c8(g24'range)'left, 2);
    check("slice right", c8(g24'range)'right, 4);
    check("length plus one", c8(g24'range)'length + 1, 4);
    if errors = 0 then
      report "PASS";
    end if;
    wait;
  end process;
end architecture;


-- ==== d8_generic_default_composite ====
-- IEEE 1076-2008 6.5.6.2, 14.4.2.1: a generic left unassociated takes its
-- default; a record generic with a default is a constant object that
-- an external name (8.7) reads.
package d8_gdc_pkg is
  type rec is record
    a : integer;
    b : bit_vector(1 downto 0);
  end record;
  constant rec_zero : rec := (a => 7, b => "10");
end package;

use work.d8_gdc_pkg.all;
entity d8_gdc_unit is
  generic (
    param_rec : rec := rec_zero);
end entity;
architecture a of d8_gdc_unit is
begin
end architecture;

use work.d8_gdc_pkg.all;
entity d8_generic_default_composite is
end entity;
architecture test of d8_generic_default_composite is
begin
  u : entity work.d8_gdc_unit;
  process
    alias g is <<constant .d8_generic_default_composite.u.param_rec : rec>>;
  begin
    wait for 1 ns;
    assert g.a = 7 and g.b = "10" severity failure;
    report "PASS";
    wait;
  end process;
end architecture;


-- ==== d8_generic_package_port_type ====
-- IEEE 1076-2008 6.5.5, 6.5.6.2: a port whose type is selected through an
-- interface package (`pkg.t`) has the type of the instance bound at
-- elaboration, so the actual of a port map is not typed by the template's
-- type: the signal of the instance's own type is a legal actual.
package d8_gp_template is
    generic (type t);
    type parts is (re, im);
    type pair is array (parts) of t;
end package;

package d8_gp_int is new work.d8_gp_template generic map (t => integer);

entity d8_gp_copy is
    generic (package pkg is new work.d8_gp_template generic map (<>));
    port (a : in pkg.pair; c : out pkg.pair);
end entity;

architecture arch of d8_gp_copy is
begin
    c <= a;
end architecture;

use work.d8_gp_int.all;
entity d8_generic_package_port_type is
end entity;

architecture test of d8_generic_package_port_type is
    signal x, y : work.d8_gp_int.pair := (3, 4);
begin
    u : entity work.d8_gp_copy
        generic map (pkg => work.d8_gp_int)
        port map (a => x, c => y);
    process
    begin
        x <= (5, 6);
        wait for 1 ns;
        assert y(re) = 5 and y(im) = 6 severity failure;
        report "PASS";
        wait;
    end process;
end architecture;


-- ==== d8_generic_subprogram_overloaded_actual ====
-- IEEE 1076-2008 4.4, 6.5.7.2: the generic map of a subprogram instantiation
-- associates `init` (of the generic type T) with a call of an overloaded
-- function; `init'subtype` (16.2.2) then has the bounds of that value, and
-- `sum` is called without actuals (9.3.4). nvc 1.23.1 PASS; Vivado xsim
-- 2025.2.1 does not simulate subprogram instantiations (XSIM 43-4187).
library ieee;
use ieee.numeric_std.all;

entity d8_generic_subprogram_overloaded_actual is
end entity;

architecture test of d8_generic_subprogram_overloaded_actual is
  function generic_sum
    generic (
      type t;
      init : t;
      function "+" (l : t; r : integer) return t is <>)
    return t
  is
    variable rv : init'subtype := init;
  begin
    for i in 1 to 3 loop
      rv := rv + 1;
    end loop;
    return rv;
  end function;

  function sum is new generic_sum generic map (
    t => ieee.numeric_std.unsigned,
    init => ieee.numeric_std.to_unsigned(0, 4));
begin
  process
    variable us : unsigned(3 downto 0);
  begin
    us := sum;
    assert us = to_unsigned(3, 4) severity failure;
    report "PASS";
    wait;
  end process;
end architecture;


-- ==== d8_generic_type_result ====
-- IEEE 1076-2008 4.7, 4.9, 6.5.3: functions whose result is a generic type
-- of a package, and aggregates of such elements, are not typed before the
-- instantiation.
package d8_gen is
    generic (type t; function mk (x : integer) return t);
    function twice (x : integer) return t;
    type tv is array (natural range <>) of t;
    function pair (x : integer) return tv;
end package;

package body d8_gen is
    function twice (x : integer) return t is
    begin
        return mk(x * 2);
    end function;
    function pair (x : integer) return tv is
    begin
        return (mk(x), mk(x + 1));
    end function;
end package body;

entity d8_generic_type_result is
end entity;

architecture test of d8_generic_type_result is
    function id (x : integer) return integer is
    begin
        return x;
    end function;
    package ints is new work.d8_gen generic map (t => integer, mk => id);
    use ints.all;
begin
    process
    begin
        assert twice(3) = 6 severity failure;
        assert pair(1)(1) = 2 severity failure;
        report "PASS";
        wait;
    end process;
end architecture;


-- ==== vhdl_generic_elaborated_composite ====
-- IEEE 1076-2008 6.5.6.2, 11.8, 14.4.2.1: the value of a generic constant is
-- the value of its actual, whatever its composite type: BIT_VECTOR,
-- STD_LOGIC_VECTOR, a record of INTEGER and BIT elements, an array of
-- BOOLEAN. An element of such a generic is globally static, so it selects an
-- if-generate branch of the instance and sizes an array there; a process
-- reads the same values, and those of BOOLEAN_VECTOR and STRING generics.
-- Values verified on Vivado xsim 2025.2.1.
package vhdl_generic_elaborated_composite_pkg is
  type rec is record
    a : integer;
    b : bit;
  end record;
  type bool_array is array (natural range <>) of boolean;
end package;

library ieee;
use ieee.std_logic_1164.all;
use work.vhdl_generic_elaborated_composite_pkg.all;

entity vhdl_generic_elaborated_composite_cell is
  generic (bv : bit_vector(0 to 3) := "0000";
           sl : std_logic_vector(3 downto 0) := "0000";
           r  : rec := (0, '0');
           bo : boolean_vector(1 to 2) := (false, false);
           st : string(1 to 3) := "aaa";
           ba : bool_array(0 to 2) := (false, false, false));
end entity;

architecture sim of vhdl_generic_elaborated_composite_cell is
  constant n : integer := r.a + 1;
  signal v : bit_vector(1 to n);
begin
  g1 : if bv(1) = '1' and bv(0) = '0' and bv(3) = '1' generate
    process begin report "bv ok"; wait; end process;
  end generate;
  g2 : if sl(2) = '1' and sl(0) = '0' and sl(3) = '0' generate
    process begin report "sl ok"; wait; end process;
  end generate;
  g3 : if r.a = 7 and r.b = '1' generate
    process begin report "r ok"; wait; end process;
  end generate;
  g4 : if ba(1) and not ba(0) and ba(2) generate
    process begin report "ba ok"; wait; end process;
  end generate;
  process
  begin
    report "bv=" & to_string(bv) & " sl=" & to_string(sl)
      & " r.a=" & integer'image(r.a) & " r.b=" & bit'image(r.b)
      & " bo=" & boolean'image(bo(1)) & boolean'image(bo(2))
      & " st=" & st & " ba=" & boolean'image(ba(0)) & boolean'image(ba(1))
      & boolean'image(ba(2)) & " vlen=" & integer'image(v'length);
    assert bv = "0101" and sl = "0100" and r.a = 7 and r.b = '1'
      and bo = (false, true) and st = "xyz" and ba = (false, true, true)
      and v'length = 8
      report "FAIL generic values" severity failure;
    report "PASS";
    wait;
  end process;
end architecture;

library ieee;
use ieee.std_logic_1164.all;
use work.vhdl_generic_elaborated_composite_pkg.all;

entity vhdl_generic_elaborated_composite is
end entity;

architecture sim of vhdl_generic_elaborated_composite is
begin
  u : entity work.vhdl_generic_elaborated_composite_cell
    generic map (bv => (0 => '0', 1 => '1', 2 => '0', 3 => '1'),
                 sl => ('0', '1', '0', '0'),
                 r => (a => 7, b => '1'),
                 bo => (false, true),
                 st => ('x', 'y', 'z'),
                 ba => (false, true, true));
end architecture;


-- ==== vhdl_generic_integer_array_generate ====
-- IEEE 1076-2008 6.5.6.2, 11.8 and 14.4.2.1: the value of a generic constant
-- of an integer array type is the value of its actual; an element of it is
-- globally static, so it can select an if-generate branch of the instance.
-- Values confirmed on Vivado xsim 2025.2.1.
package vhdl_generic_integer_array_generate_pkg is
  type int_array is array (integer range <>) of integer;
end package;

use work.vhdl_generic_integer_array_generate_pkg.all;

entity vhdl_generic_integer_array_generate_cell is
  generic (i : int_array(1 to 3) := (10, 10, 10));
end entity;

architecture sim of vhdl_generic_integer_array_generate_cell is
begin
  good : if i(1) = -5 and i(2) = 6 and i(3) = 7 generate
    process
    begin
      report "PASS";
      wait;
    end process;
  end generate;
  bad : if i(1) /= -5 or i(2) /= 6 or i(3) /= 7 generate
    process
    begin
      report "FAIL generate branch" severity error;
      wait;
    end process;
  end generate;
end architecture;

use work.vhdl_generic_integer_array_generate_pkg.all;

entity vhdl_generic_integer_array_generate is
end entity;

architecture sim of vhdl_generic_integer_array_generate is
begin
  u : entity work.vhdl_generic_integer_array_generate_cell
    generic map (i => (-5, 6, 7));
end architecture;


-- ==== vhdl_generic_package_generic_values ====
-- IEEE 1076-2008 4.9 and 6.5.6.2: a generic package's declarations take the
-- generic values of the instance they belong to: a record constant whose
-- aggregate names a generic, a record constant whose element is sized by a
-- generic, and a protected type's variable initialized from a generic; also
-- when an entity's generic is mapped into the package instance.
package scaled_pkg is
  generic (n : integer);
  type pair_t is record
    a : integer;
    b : integer;
  end record;
  constant pair : pair_t := (a => n, b => n + 5);
  type sized_t is record
    a : integer;
    b : bit_vector(n downto 0);
  end record;
  constant sized : sized_t := (a => n + 3, b => (others => '1'));
  type counter_t is protected
    impure function get return integer;
  end protected;
  shared variable counter : counter_t;
  impure function read_counter return integer;
end package scaled_pkg;

package body scaled_pkg is
  type counter_t is protected body
    variable value : integer := n * 10;
    impure function get return integer is
    begin
      return value;
    end function;
  end protected body;

  impure function read_counter return integer is
  begin
    return counter.get;
  end function;
end package body scaled_pkg;

-- A package instance in an entity takes the generic values that entity's
-- instance maps, so each instance of the entity has its own.
entity generic_package_mapped is
  generic (w : integer);
end entity;

architecture sim of generic_package_mapped is
  package lo is new work.scaled_pkg generic map (n => w);
  package hi is new work.scaled_pkg generic map (n => w + 1);
begin
  process
  begin
    assert lo.pair.a = w and hi.pair.b = w + 6
      and lo.sized.a = w + 3 and hi.sized.a = w + 4
      and lo.sized.b'length = w + 1 and hi.sized.b'length = w + 2
      and lo.counter.get = w * 10 and hi.read_counter = (w + 1) * 10
      report "FAIL mapped " & integer'image(w) & " "
        & integer'image(lo.pair.a) & " " & integer'image(hi.pair.b) & " "
        & integer'image(lo.sized.b'length) & " "
        & integer'image(hi.read_counter)
      severity error;
    wait;
  end process;
end architecture;

entity generic_package_generic_values is
end entity;

architecture sim of generic_package_generic_values is
  package one is new work.scaled_pkg generic map (n => 1);
  package two is new work.scaled_pkg generic map (n => 2);
begin
  mapped_2 : entity work.generic_package_mapped generic map (w => 2);
  mapped_7 : entity work.generic_package_mapped generic map (w => 7);
  process
  begin
    if one.pair.a = 1 and one.pair.b = 6
      and two.pair.a = 2 and two.pair.b = 7
      and one.sized.a = 4 and two.sized.a = 5
      and one.sized.b'length = 2 and two.sized.b'length = 3
      and one.counter.get = 10 and two.counter.get = 20
      and one.read_counter = 10 and two.read_counter = 20 then
      report "PASS";
    else
      report "FAIL " & integer'image(one.pair.a) & " "
        & integer'image(two.pair.b) & " "
        & integer'image(one.sized.a) & " "
        & integer'image(two.sized.b'length) & " "
        & integer'image(one.counter.get) & " "
        & integer'image(two.counter.get) & " "
        & integer'image(one.read_counter) & " "
        & integer'image(two.read_counter);
    end if;
    wait;
  end process;
end architecture;


-- ==== vhdl_generic_package_protected_instances ====
-- IEEE 1076-2008 4.9 and 5.6.2: each instance of a generic package has its
-- own protected shared variable, which the instance's subprograms reach by
-- its simple name, also through a subprogram of the same package.
package counter_pkg is
  generic (start : integer);
  type counter_t is protected
    procedure set(x : integer);
    procedure inc;
    impure function get return integer;
  end protected;
  shared variable counter : counter_t;
  procedure setup;
  procedure bump;
  procedure bump_twice;
  impure function read return integer;
end package;

package body counter_pkg is
  type counter_t is protected body
    variable value : integer := 0;
    procedure set(x : integer) is
    begin
      value := x;
    end procedure;
    procedure inc is
    begin
      value := value + 1;
    end procedure;
    impure function get return integer is
    begin
      return value;
    end function;
  end protected body;

  procedure setup is
  begin
    counter.set(start);
  end procedure;

  procedure bump is
  begin
    counter.inc;
  end procedure;

  procedure bump_twice is
  begin
    bump;
    bump;
  end procedure;

  impure function read return integer is
  begin
    return counter.get;
  end function;
end package body;

entity generic_package_protected_instances is
end entity;

architecture sim of generic_package_protected_instances is
  package first is new work.counter_pkg generic map (start => 10);
  package second is new work.counter_pkg generic map (start => 20);
begin
  process
  begin
    first.setup;
    second.setup;
    first.bump_twice;
    first.bump;
    second.bump;
    if first.counter.get = 13 and second.counter.get = 21
      and first.read = 13 and second.read = 21 then
      report "PASS";
    else
      report "FAIL first=" & integer'image(first.counter.get)
        & "/" & integer'image(first.read)
        & " second=" & integer'image(second.counter.get)
        & "/" & integer'image(second.read) severity error;
    end if;
    wait;
  end process;
end architecture;


-- ==== bf_vhdl_heap_field_far_window ====
-- IEEE 1076-2008 5.4.3, 8.3: fields read through an access value hold what
-- was written, wherever they sit in the designated record. Here two fields
-- lie more than 4 Mbit from the record's end (the kernel loads a field's
-- words alone only within a 16-bit chunk window and must read such a field
-- whole: audit r17 F1), one field near it.
entity bf_vhdl_heap_field_far_window is
end entity;

architecture sim of bf_vhdl_heap_field_far_window is
  type rec_t is record
    a   : integer;
    b   : integer;
    pad : bit_vector(4194400 downto 0);
    d   : integer;
  end record;
  type rec_ptr is access rec_t;
  type ptr_arr is array (0 to 1) of rec_ptr;
begin
  process
    variable ps : ptr_arr;
    variable bad : natural := 0;
    variable x : integer;
  begin
    for i in ps'range loop
      ps(i) := new rec_t;
      ps(i).a := i + 100;
      ps(i).b := i + 200;
      ps(i).d := i + 300;
    end loop;
    for round in 0 to 2 loop
      for i in ps'range loop
        x := ps(i).a;
        if x /= i + 100 then
          bad := bad + 1;
        end if;
        x := ps(i).b;
        if x /= i + 200 then
          bad := bad + 1;
        end if;
        x := ps(i).d;
        if x /= i + 300 then
          bad := bad + 1;
        end if;
      end loop;
    end loop;
    for i in ps'range loop
      deallocate(ps(i));
    end loop;
    if bad = 0 then
      report "PASS";
    else
      report "FAIL bad=" & integer'image(bad);
    end if;
    wait;
  end process;
end architecture;


-- ==== bf_vhdl_heap_fifo ====
-- A protected FIFO of designated objects (IEEE 1076-2008 5.4.3 allocators,
-- DEALLOCATE of the oldest; 5.6.2 protected types), as UVVM's generic
-- queue keeps its entries: many objects allocated and freed in FIFO
-- order, with wide payloads, keep their values and links across waits.
entity bf_vhdl_heap_fifo is
end entity;

architecture sim of bf_vhdl_heap_fifo is
  function payload_of(n : natural) return bit_vector is
    variable v : bit_vector(199 downto 0) := (others => '0');
  begin
    for i in 0 to 199 loop
      if (n + i) mod 3 = 0 or (n * 7 + i) mod 11 = 0 then
        v(i) := '1';
      end if;
    end loop;
    return v;
  end function;

  type t_fifo is protected
    procedure push(id : natural);
    impure function pop return natural;
    impure function size return natural;
  end protected;

  type t_fifo is protected body
    type t_node;
    type t_node_ptr is access t_node;
    type t_node is record
      id      : natural;
      payload : bit_vector(199 downto 0);
      next_n  : t_node_ptr;
    end record;
    variable first : t_node_ptr := null;
    variable last  : t_node_ptr := null;
    variable count : natural := 0;
    procedure push(id : natural) is
    begin
      if last = null then
        last := new t_node'(id, payload_of(id), null);
        first := last;
      else
        last.next_n := new t_node'(id, payload_of(id), null);
        last := last.next_n;
      end if;
      count := count + 1;
    end procedure;
    impure function pop return natural is
      variable old : t_node_ptr := first;
      variable id  : natural;
    begin
      id := old.id;
      assert old.payload = payload_of(id) report "wrong payload" severity failure;
      first := old.next_n;
      if first = null then
        last := null;
      end if;
      deallocate(old);
      count := count - 1;
      return id;
    end function;
    impure function size return natural is
    begin
      return count;
    end function;
  end protected body;

  shared variable fifo : t_fifo;
  signal tick : bit := '0';
begin
  tick <= not tick after 1 ns when now < 400 ns;

  process
    variable next_id, expect, total : natural := 0;
  begin
    for round in 0 to 299 loop
      wait on tick;
      for k in 0 to 2 loop
        fifo.push(next_id);
        next_id := next_id + 1;
      end loop;
      if round > 20 then
        for k in 0 to 1 + round mod 2 loop
          exit when fifo.size = 0;
          assert fifo.pop = expect report "wrong order" severity failure;
          total := total + expect;
          expect := expect + 1;
        end loop;
      end if;
    end loop;
    report "count=" & integer'image(fifo.size) & " total=" & integer'image(total);
    while fifo.size /= 0 loop
      assert fifo.pop = expect report "wrong tail order" severity failure;
      expect := expect + 1;
    end loop;
    assert expect = next_id report "lost entries" severity failure;
    report "PASS";
    wait;
  end process;
end architecture;


-- ==== vhdl_hidden_true_implicit_conditions_20261127 ====
-- IEEE 1076-2019 5.2.2.1, 12.3, 10.2, 10.10: TRUE is an identifier, so a
-- signal named TRUE hides BOOLEAN's literal in the architecture, and the
-- name TRUE written there denotes the signal. A loop statement without an
-- iteration scheme and a wait statement without a condition clause write no
-- identifier TRUE: the loop repeats until its EXIT, and the bare wait
-- suspends forever, whatever the region declares. TRUE as the value of a
-- record aggregate association with a choice list (9.3.3.2) denotes the
-- signal too. Values confirmed on Vivado xsim 2025.2.1 (loop n=3,
-- true=false, resumed=1 true=false, r.a=false r.b=false r.c=true).
entity vhdl_hidden_true_implicit_conditions is
end entity;

architecture sim of vhdl_hidden_true_implicit_conditions is
  signal true : boolean := false;
  signal resumed : natural := 0;
  signal loop_count : natural := 0;
  signal first_read : boolean := false;
  type flags_t is record
    a, b, c : boolean;
  end record;
  signal r : flags_t := (others => false);
begin
  run : process
    variable n : natural := 0;
  begin
    resumed <= resumed + 1;
    loop
      n := n + 1;
      exit when n = 3;
    end loop;
    loop_count <= n;
    first_read <= true;
    r <= (a | b => true, c => not true);
    wait;
  end process;

  toggle : process
  begin
    wait for 5 ns;
    true <= not true;
    wait for 5 ns;
    true <= not true;
    wait;
  end process;

  check : process
    variable failures : natural := 0;
  begin
    wait for 20 ns;
    if loop_count /= 3 then
      report "plain loop ran " & integer'image(loop_count) & " times" severity error;
      failures := failures + 1;
    end if;
    if first_read then
      report "TRUE did not denote the signal" severity error;
      failures := failures + 1;
    end if;
    if resumed /= 1 then
      report "bare wait resumed: " & integer'image(resumed) severity error;
      failures := failures + 1;
    end if;
    if true then
      report "signal TRUE is not FALSE after two toggles" severity error;
      failures := failures + 1;
    end if;
    if r.a or r.b or not r.c then
      report "aggregate choice list: TRUE did not denote the signal" severity error;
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


-- ==== bf_vhdl_implicit_condition_declared_operator ====
-- A condition that is not BOOLEAN is converted by the condition operator
-- ?? visible where it is written (IEEE 1076-2008 9.2.9), a declared one
-- included: if, elsif, while, exit/next when, assert and wait until
-- conditions of an enumeration type call the ?? of the architecture, of
-- a generate body or of the process.
entity bf_vhdl_implicit_condition_declared_operator is end;
architecture sim of bf_vhdl_implicit_condition_declared_operator is
  type t is (ta, tb);
  function "??"(x : t) return boolean is begin return x = ta; end;
  signal sv : t := tb;
begin
  process
    variable n : integer := 0;
    variable v : t := tb;
  begin
    if ta then n := n + 1; end if;
    if tb then n := n + 10; elsif ta then n := n + 100; end if;
    while v loop n := n + 1000; exit; end loop;
    v := ta;
    for i in 1 to 3 loop
      next when v;
      n := n + 10000;
    end loop;
    assert ta report "assert ta fired" severity failure;
    sv <= ta after 1 ns;
    wait until sv;
    assert n = 101 report "arch n=" & integer'image(n) severity failure;
    report "PASS";
    wait;
  end process;
  gg : for g in 2 to 5 generate
    function "??"(x : t) return boolean is begin return g < 4; end;
  begin
    process
      function "??"(x : t) return boolean is begin return g > 3; end;
      variable n : integer := 0;
    begin
      if ta then n := 1; end if;
      while tb loop n := n + 10; exit; end loop;
      assert (g > 3 and n = 11) or (g <= 3 and n = 0)
        report "g=" & integer'image(g) & " n=" & integer'image(n) severity failure;
      wait;
    end process;
    process
      variable n : integer := 0;
    begin
      if tb then n := 1; end if;
      assert (g < 4 and n = 1) or (g >= 4 and n = 0)
        report "outer g=" & integer'image(g) & " n=" & integer'image(n) severity failure;
      wait;
    end process;
  end generate;
end;


-- ==== bf_vhdl_implicit_condition_operator ====
-- The condition of a conditional assignment is converted by "??" when it is no BOOLEAN (IEEE 1076-2008 9.2.9, 10.5.3,
-- 10.6.3).
library ieee;
use ieee.std_logic_1164.all;
entity bf_vhdl_implicit_condition_operator is end entity;
architecture sim of bf_vhdl_implicit_condition_operator is
  signal o : integer;
  signal c : std_logic := 'X';
begin
  o <= 1 when c else 0;
  process
    variable s : std_logic;
    variable v : integer;
  begin
    for level in std_logic loop
      s := level;
      v := 1 when s else 0;
      assert (v = 1) = (level = '1' or level = 'H') report std_logic'image(level) severity failure;
      v := 1 when s else 2 when not s else 3;
      case level is
        when '1' | 'H' => assert v = 1 severity failure;
        when '0' | 'L' => assert v = 2 severity failure;
        when others => assert v = 3 report std_logic'image(level) severity failure;
      end case;
      c <= level;
      wait for 1 ns;
      assert (o = 1) = (level = '1' or level = 'H') report std_logic'image(level) severity failure;
    end loop;
    report "PASS";
    wait;
  end process;
end architecture;


-- ==== m45_vhdl_two_incomplete_types ====
-- IEEE 1076-2008 5.4.2: each incomplete type declaration of a region is
-- completed by the full declaration of its name later in the region, two
-- in a row too (a_t, then b_t, each designated by an access type declared
-- between). F-K-V182: an m45 build reported b_t's full declaration as a
-- duplicate (FSIM-VHDL-SEM-036) and the incomplete b_t as never completed
-- (SEM-097). Vivado xsim 2025.2.1 passes every check.
package m45_vhdl_two_incomplete_types_p is
  type a_t;
  type b_t;
  type a_ptr is access a_t;
  type b_ptr is access b_t;
  type a_t is record
    v : integer;
    next_b : b_ptr;
  end record;
  type b_t is record
    w : integer;
    next_a : a_ptr;
  end record;
end package;
use work.m45_vhdl_two_incomplete_types_p.all;
entity m45_vhdl_two_incomplete_types is end entity;
architecture t of m45_vhdl_two_incomplete_types is
begin
  process
    variable a : a_ptr;
    variable b : b_ptr;
  begin
    a := new a_t'(v => 1, next_b => null);
    b := new b_t'(w => 2, next_a => a);
    a.next_b := b;
    assert a.next_b.next_a.v = 1 report "FAIL: a" severity failure;
    assert a.next_b.w = 2 report "FAIL: b" severity failure;
    report "PASS";
    wait;
  end process;
end architecture t;


-- ==== vhdl_index_constraint_open_element ====
-- IEEE 1076-2008 5.3.2.2, 6.3: a partially constrained array subtype whose
-- index is left open (`A2(open)(7 downto 0)`) takes an index constraint
-- after its type mark; a range constraint is no index constraint. Expected
-- values from the LRM; also run on Vivado xsim 2025.2.1 (prints PASS).
entity vhdl_index_constraint_open_element is
end entity;

architecture test of vhdl_index_constraint_open_element is
    type a2 is array (natural range <>) of bit_vector;
    subtype x is a2(open)(7 downto 0);
    subtype y is x(0 to 3);
    type int is range 0 to 9;
    subtype small is int range 0 to 3;
    signal sy : y;
begin
    process
    begin
        assert sy'length = 4 and sy(0)'length = 8 severity failure;
        assert small'high = 3 severity failure;
        report "PASS";
        wait;
    end process;
end architecture;


-- ==== vhdl_individual_association ====
-- IEEE 1076-2008 6.5.7.1: subelements of a record or array formal of mode
-- in, out or inout associated individually; out actuals that are a record
-- element or an element of a two-dimensional array; 8.3: expanded names
-- whose prefix is an enclosing process, loop or the architecture.
entity individual_association is
end entity;

architecture sim of individual_association is
  type point is record
    x : integer;
    y : integer;
  end record;
  type matrix is array (1 to 2, 1 to 2) of integer;
  type triple is array (0 to 2) of integer;
  signal level : integer := 5;
begin
  check : process
    procedure swap(p : inout point) is
      variable t : integer;
    begin
      t := p.x;
      p.x := p.y;
      p.y := t;
    end procedure;
    procedure fill(m : out matrix) is
    begin
      m := ((1, 2), (3, 4));
    end procedure;
    procedure total(r : in triple; s : out integer) is
    begin
      s := r(0) + r(1) + r(2);
    end procedure;
    procedure set(v : out integer) is
    begin
      v := 9;
    end procedure;
    variable a, b : integer := 0;
    variable q : point := (1, 2);
    variable m : matrix := ((0, 0), (0, 0));
    variable failures : natural := 0;
  begin
    a := 10;
    b := 20;
    swap(p.x => a, p.y => b);
    if a /= 20 or b /= 10 then
      failures := failures + 1;
    end if;
    fill(m(1, 1) => a, m(1, 2) => b, m(2, 1) => q.x, m(2, 2) => q.y);
    if a /= 1 or b /= 2 or q /= (3, 4) then
      failures := failures + 1;
    end if;
    total(r(0) => 1, r(1) => a, r(2) => 5, s => b);
    if b /= 7 then
      failures := failures + 1;
    end if;
    set(q.y);
    set(m(2, 1));
    if q /= (3, 9) or m /= ((0, 0), (9, 0)) then
      failures := failures + 1;
    end if;
    outer : for i in 1 to 2 loop
      check.a := outer.i;
    end loop outer;
    if check.a /= 2 or sim.level /= 5 then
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


-- ==== be_r5_vhdl_inout_slice_actuals ====
-- IEEE 1076-2008 6.5.7.1, 8.5: the actual of an inout formal may be a slice
-- name, with bounds known only at run time (`x(k downto k)`) or of a selected
-- element (`mem(i)(0 downto 0)`, `mem(2)(k * 2 + 1 downto k * 2)`); the value
-- the formal leaves is written to those elements (Xilinx simprim
-- X_RAMB16BWE's prcd_write_ram_col calls, gate BE R5). nvc 1.23.1 and Vivado
-- xsim 2025.2.1 print PASS.
library ieee;
use ieee.std_logic_1164.all;
entity be_r5_vhdl_inout_slice_actuals is
end entity;
architecture a of be_r5_vhdl_inout_slice_actuals is
  type mem_t is array (3 downto 0) of std_logic_vector(0 downto 0);
  type wide_t is array (0 to 3) of std_logic_vector(3 downto 0);
  procedure wr(constant di : in std_logic_vector; variable m : inout std_logic_vector) is
    alias mt : std_logic_vector(m'length - 1 downto 0) is m;
    alias dt : std_logic_vector(di'length - 1 downto 0) is di;
  begin
    for n in 0 to di'length - 1 loop
      mt(n) := dt(n) xor mt(n);
    end loop;
  end procedure;
begin
  process
    variable mem : mem_t := (others => "0");
    variable wide : wide_t := (others => "0101");
    variable x : std_logic_vector(3 downto 0) := "0000";
    variable y : std_logic_vector(0 to 7) := "00000000";
    variable i, k : integer;
  begin
    i := 1; k := 2;
    wr("1", x(k downto k));
    assert x = "0100" report "FAIL x " & to_string(x) severity failure;
    wr("1", mem(2)(0 downto 0));
    wr("1", mem(i)(0 downto 0));
    k := 0;
    wr("1", mem(3)(k downto k));
    wr("1", mem(i)((k * 1) + 1 - 1 downto k * 1));
    assert mem(0) = "0" and mem(1) = "0" and mem(2) = "1" and mem(3) = "1"
      report "FAIL mem" severity failure;
    k := 1;
    wr("11", wide(i)(k * 2 + 1 downto k * 2));
    assert wide(1) = "1001" and wide(0) = "0101"
      report "FAIL wide " & to_string(wide(1)) severity failure;
    k := 5;
    wr("11", y(k to k + 1));
    assert y = "00000110" report "FAIL y " & to_string(y) severity failure;
    report "PASS";
    wait;
  end process;
end architecture;


-- ==== vhdl_generic_forwarded_values ====
-- IEEE 1076-2008 6.5.6.2, 14.4.2.1: the actual of a generic is evaluated in
-- the region that writes it, and the unit below has its value. A middle unit
-- that passes its own generics on gives their values, not the lower unit's
-- defaults, for every composite type and form of actual. An open formal has
-- the index range of its actual or default, and the sign of its type. The
-- relations of NUMERIC_STD in a generate condition compare numbers (16.8.5).
library ieee;
use ieee.std_logic_1164.all;
use ieee.numeric_std.all;

package vhdl_generic_forwarded_values_pkg is
  type words is array (0 to 1) of std_logic_vector(3 downto 0);
  type reals is array (0 to 1) of real;
  type names is array (0 to 1) of string(1 to 2);
  type pair is record
    x : integer;
    y : std_logic_vector(3 downto 0);
  end record;
  type pairs is array (0 to 1) of pair;
  constant table : words := ("0110", "1010");
  function same(v : std_logic_vector) return std_logic_vector;
  function make(n : integer) return pair;
end package;

package body vhdl_generic_forwarded_values_pkg is
  function same(v : std_logic_vector) return std_logic_vector is
    variable r : std_logic_vector(v'range) := v;
  begin
    return r;
  end function;
  function make(n : integer) return pair is
  begin
    return (n, std_logic_vector(to_unsigned(n, 4)));
  end function;
end package body;

library ieee;
use ieee.std_logic_1164.all;
use ieee.numeric_std.all;
use work.vhdl_generic_forwarded_values_pkg.all;

entity vhdl_generic_forwarded_values_leaf is
  generic (lit, agg, cat, slc, elem, qual, func : std_logic_vector(3 downto 0) := "0001";
    open_lit, open_elem : std_logic_vector := "0001";
    bits : bit_vector(3 downto 0) := "0001";
    num : unsigned(3 downto 0) := "0001";
    text : string := "ab";
    ws : words := ("0000", "0001");
    rs : reals := (1.0, 2.0);
    nms : names := ("ab", "cd");
    rec, called : pair := (1, "0001");
    recs : pairs := ((1, "0001"), (2, "0010"));
    neg : signed := "1";
    dflt : signed := "111";
    dagg : signed := ('1', '1', '1');
    meta : unsigned(2 downto 0) := "1X0");
end entity;

architecture sim of vhdl_generic_forwarded_values_leaf is
  signal branch : std_logic_vector(1 to 8) := (others => 'U');
  signal from_num : unsigned(num'range) := num;
  alias num_alias is num;
  alias text_alias is text;
  constant same_meta : boolean := meta = meta;
begin
  c6 : if meta = "100" generate branch(6) <= '1'; else generate branch(6) <= '0'; end generate;
  c7 : if meta /= 4 generate branch(7) <= '1'; else generate branch(7) <= '0'; end generate;
  c8 : if meta < 7 generate branch(8) <= '1'; else generate branch(8) <= '0'; end generate;
  c1 : if num > 4 generate branch(1) <= '1'; else generate branch(1) <= '0'; end generate;
  c2 : if num = 10 generate branch(2) <= '1'; else generate branch(2) <= '0'; end generate;
  c3 : if num < "01011" generate branch(3) <= '1'; else generate branch(3) <= '0'; end generate;
  c4 : if neg < 0 generate branch(4) <= '1'; else generate branch(4) <= '0'; end generate;
  c5 : if dflt = -1 generate branch(5) <= '1'; else generate branch(5) <= '0'; end generate;
  process
    constant lit_bits : std_logic_vector(3 downto 0) := "1010";
  begin
    assert to_string(lit) = "1010" report "stored literal" severity failure;
    assert to_string(agg) & to_string(cat) & to_string(slc) = "101010101010"
      report "stored aggregate, concatenation and slice" severity failure;
    assert to_string(bits) & text = "1010hello" report "stored bit_vector and string" severity failure;
    assert lit = "1010" report "literal" severity failure;
    assert agg = "1010" report "aggregate" severity failure;
    assert cat = "1010" report "concatenation" severity failure;
    assert slc = "1010" report "slice of a constant" severity failure;
    assert elem = "1010" report "element of a constant" severity failure;
    assert qual = "1010" and qual'left = 3 report "qualified expression" severity failure;
    assert func = "1010" and func'left = 3 report "function result" severity failure;
    assert open_lit = "10100" and open_lit'left = 0 and open_lit'right = 4
      report "literal of an open formal" severity failure;
    assert open_elem = "1010" and open_elem'left = 3 and open_elem'right = 0
      report "element of an open formal" severity failure;
    assert bits = "1010" report "bit_vector" severity failure;
    assert num = 10 report "unsigned" severity failure;
    assert text = "hello" report "string" severity failure;
    assert ws(0) = "0110" and ws(1) = "1011" report "array of vectors" severity failure;
    assert rs(0) = 3.5 and rs(1) = 4.5 report "array of reals" severity failure;
    assert nms(0) = "wx" and nms(1) = "yz" report "array of strings" severity failure;
    assert rec.x = 5 and rec.y = "1010" report "record" severity failure;
    assert called.x = 6 and called.y = "0110" report "record a function returns" severity failure;
    assert recs(1).x = 8 and recs(0).y = "1100" report "array of records" severity failure;
    assert neg = -2 and neg < 4 report "open signed actual" severity failure;
    assert dflt = -1 and dflt < 9 and to_integer(dflt) = -1
      report "open signed default, a literal" severity failure;
    assert dagg = -1 and dagg < 9 and to_integer(dagg) = -1
      report "open signed default, an aggregate" severity failure;
    for i in 0 to 3 loop
      assert lit(i) = lit_bits(i) and num(i) = lit_bits(i) and bits(i) = to_bit(lit_bits(i))
        report "element of a generic at a run-time index" severity failure;
      assert num_alias(i) = lit_bits(i)
        report "element of an alias of a generic at a run-time index" severity failure;
    end loop;
    assert from_num = "1010" report "signal initialized by a generic" severity failure;
    for i in text_alias'range loop
      assert text_alias(i) = text(i) report "element of an alias of a string generic" severity failure;
    end loop;
    assert text_alias & "!" = "hello!" report "alias of a string generic" severity failure;
    assert not same_meta report "NUMERIC_STD equality of equal metavalues" severity failure;
    wait for 1 ns;
    assert branch(6 to 8) = "010" report "generate: relations of a metavalue" severity failure;
    assert branch(1) = '1' report "generate: unsigned > integer" severity failure;
    assert branch(2) = '1' report "generate: unsigned = integer" severity failure;
    assert branch(3) = '1' report "generate: unsigned < longer vector" severity failure;
    assert branch(4) = '1' report "generate: signed < integer" severity failure;
    assert branch(5) = '1' report "generate: signed default = integer" severity failure;
    report "PASS";
    wait;
  end process;
end architecture;

library ieee;
use ieee.std_logic_1164.all;
use ieee.numeric_std.all;
use work.vhdl_generic_forwarded_values_pkg.all;

entity vhdl_generic_forwarded_values_mid is
  generic (lit, agg, cat, slc, elem, qual, func : std_logic_vector(3 downto 0) := "0001";
    open_lit, open_elem : std_logic_vector := "0001";
    bits : bit_vector(3 downto 0) := "0001";
    num : unsigned(3 downto 0) := "0001";
    text : string := "ab";
    ws : words := ("0000", "0001");
    rs : reals := (1.0, 2.0);
    nms : names := ("ab", "cd");
    rec, called : pair := (1, "0001");
    recs : pairs := ((1, "0001"), (2, "0010"));
    neg : signed := "1");
end entity;

architecture sim of vhdl_generic_forwarded_values_mid is
begin
  u : entity work.vhdl_generic_forwarded_values_leaf
    generic map (lit => lit, agg => agg, cat => cat, slc => slc, elem => elem, qual => qual,
      func => func, open_lit => open_lit, open_elem => open_elem, bits => bits, num => num,
      text => text, ws => ws, rs => rs, nms => nms, rec => rec, called => called, recs => recs,
      neg => neg);
end architecture;

library ieee;
use ieee.std_logic_1164.all;
use ieee.numeric_std.all;
use work.vhdl_generic_forwarded_values_pkg.all;

entity vhdl_generic_forwarded_values is end entity;

architecture sim of vhdl_generic_forwarded_values is
  constant k : std_logic_vector(7 downto 0) := "11010010";
  constant c : std_logic_vector(3 downto 0) := "1010";
begin
  u : entity work.vhdl_generic_forwarded_values_mid
    generic map (lit => "1010", agg => ('1', '0', '1', '0'), cat => "10" & "10",
      slc => k(6 downto 3), elem => table(1), qual => std_logic_vector'(c), func => same(c),
      open_lit => "10100", open_elem => table(1), bits => "1010", num => "1010",
      text => "hello", ws => ("0110", "1011"), rs => (3.5, 4.5), nms => ("wx", "yz"),
      rec => (5, "1010"), called => make(6), recs => ((7, "1100"), (8, "1101")),
      neg => "1110");
end architecture;


-- ==== vhdl_generic_package_in_region ====
-- IEEE 1076-2019 4.9, 6.5.6.2, 14.4.2.1: a package instance declared in an
-- architecture reads the generics of its entity, and its own constants read
-- its generics, whatever their types; an actual of an entity below may be one
-- of those constants. A block's generics are elaborated like an entity's
-- (11.2). IEEE 1076-2008 16.8.5.1: relations of null vectors.
package vhdl_generic_package_in_region_pkg is
  type ints is array (natural range <>) of integer;
  type reals is array (natural range <>) of real;
  type rec is record
    a : integer;
    b : bit_vector(1 to 2);
  end record;
  function sum(x : ints) return integer;
  function reversed(x : ints) return ints;
  function sum(x : reals) return real;
  function raised(x : rec) return rec;
  function reversed(x : string) return string;
end package;

package body vhdl_generic_package_in_region_pkg is
  function sum(x : ints) return integer is
    variable r : integer := 0;
  begin
    for i in x'range loop r := r + x(i); end loop;
    return r;
  end function;
  function reversed(x : ints) return ints is
    variable r : ints(x'range);
  begin
    for i in x'range loop r(x'high + x'low - i) := x(i); end loop;
    return r;
  end function;
  function sum(x : reals) return real is
    variable r : real := 0.0;
  begin
    for i in x'range loop r := r + x(i); end loop;
    return r;
  end function;
  function raised(x : rec) return rec is
    variable r : rec := x;
  begin
    while r.a < 10 loop r.a := r.a + 1; end loop;
    r.b(1) := not r.b(1);
    return r;
  end function;
  function reversed(x : string) return string is
    variable r : string(1 to x'length);
  begin
    for i in x'range loop r(x'length + 1 - i) := x(i); end loop;
    return r;
  end function;
end package body;

use work.vhdl_generic_package_in_region_pkg.all;

package vhdl_generic_package_in_region_template is
  generic (g : ints := (4, 5); q : reals := (1.0, 2.0); r : rec := (1, "00");
    flags : boolean_vector := (true, true); s : string := "xy");
  constant same : ints := g;
  constant same_flags : boolean_vector := flags;
  constant total : integer := sum(g);
  constant turned : ints := reversed(g);
  constant twice : ints := reversed(turned);
  constant real_total : real := sum(q);
  constant up : rec := raised(r);
  constant name : string := reversed(s);
end package;

library ieee;
use ieee.std_logic_1164.all;
use ieee.numeric_std.all;
use work.vhdl_generic_package_in_region_pkg.all;

entity vhdl_generic_package_in_region_leaf is
  generic (g, h : ints := (4, 5); r : rec := (1, "00"); q : real := 0.0;
    flags : boolean_vector := (true, true); s : string := "no");
end entity;

architecture sim of vhdl_generic_package_in_region_leaf is
  constant flags_const : boolean_vector := flags;
  signal one : integer := 1;
begin
  process
  begin
    assert g(0) = 7 and g(one) = 9 report "package constant equal to its generic" severity failure;
    assert h(0) = 9 and h(one) = 7 report "package constant of a called function" severity failure;
    assert r.a = 10 and r.b = "11" report "record constant of a package" severity failure;
    assert q = 7.0 report "real constant of a package" severity failure;
    assert not flags(0) and flags(one) and not flags_const(0) and flags_const(one)
      report "boolean array generic given on by an entity" severity failure;
    assert s = "dc" report "string constant of a package" severity failure;
    assert s = ('d', 'c') and s /= (s'range => ' ')
      report "string generic compared with an aggregate" severity failure;
    wait;
  end process;
end architecture;

library ieee;
use ieee.std_logic_1164.all;
use ieee.numeric_std.all;
use work.vhdl_generic_package_in_region_pkg.all;

entity vhdl_generic_package_in_region_mid is
  generic (g : ints := (4, 5); q : reals := (1.0, 2.0); r : rec := (1, "00");
    flags : boolean_vector := (true, true); s : string := "xy");
end entity;

architecture sim of vhdl_generic_package_in_region_mid is
  package inner_pkg is new work.vhdl_generic_package_in_region_template
    generic map (g => g, q => q, r => r, flags => flags, s => s);
  package outer_pkg is new work.vhdl_generic_package_in_region_template
    generic map (g => inner_pkg.turned, q => q, r => inner_pkg.up, flags => inner_pkg.same_flags, s => inner_pkg.name);
  constant none : unsigned := "";
  constant nothing : unsigned := "";
  constant null_equal : boolean := none = nothing;
  constant null_unequal : boolean := none /= nothing;
  signal branch : bit_vector(1 to 3) := "111";
begin
  plain : entity work.vhdl_generic_package_in_region_leaf
    generic map (g => inner_pkg.same, h => inner_pkg.turned, r => inner_pkg.up, q => inner_pkg.real_total,
      flags => inner_pkg.same_flags, s => inner_pkg.name);
  direct : entity work.vhdl_generic_package_in_region_leaf
    generic map (g => outer_pkg.turned, h => outer_pkg.same, r => inner_pkg.up, q => outer_pkg.real_total,
      flags => flags, s => inner_pkg.name);
  scope : block
    generic (h : ints := (1, 1, 1); k : rec := (0, "00"));
    generic map (h => reversed(g), k => raised(r));
  begin
    below : entity work.vhdl_generic_package_in_region_leaf
      generic map (g => inner_pkg.same, h => h, r => k, q => inner_pkg.real_total,
        flags => flags, s => inner_pkg.name);
    process
    begin
      assert h'length = 2 and h(0) = 9 and k.a = 10
        report "generics of a block from called functions" severity failure;
      wait;
    end process;
  end block;
  n1 : if none = nothing generate branch(1) <= '1'; else generate branch(1) <= '0'; end generate;
  n2 : if none /= nothing generate branch(2) <= '1'; else generate branch(2) <= '0'; end generate;
  n3 : if none <= nothing generate branch(3) <= '1'; else generate branch(3) <= '0'; end generate;
  process
  begin
    assert inner_pkg.total = 16 and outer_pkg.total = 16 report "sum in a package" severity failure;
    assert inner_pkg.turned(1) = 7 and inner_pkg.twice(1) = 9 and outer_pkg.turned(0) = 7
      report "element of a computed package constant" severity failure;
    assert outer_pkg.up.a = 10 and outer_pkg.up.b = "01" report "record through two packages" severity failure;
    assert outer_pkg.name = "cd" report "string through two packages" severity failure;
    assert not null_equal and null_unequal report "constant: null vectors" severity failure;
    wait for 1 ns;
    assert branch = "010" report "generate: null vectors" severity failure;
    report "PASS";
    wait;
  end process;
end architecture;

library ieee;
use ieee.numeric_bit_unsigned.all;

entity vhdl_generic_package_in_region is end entity;

architecture sim of vhdl_generic_package_in_region is
  signal low : bit := '0';
begin
  u : entity work.vhdl_generic_package_in_region_mid
    generic map (g => (7, 9), q => (3.0, 4.0), r => (6, "01"), flags => (false, true), s => "cd");
  c1 : if bit_vector'("0001") <= bit_vector'("100") generate low <= '1'; end generate;
  process
  begin
    wait for 1 ns;
    assert low = '1' report "generate: relation of qualified bit vectors" severity failure;
    wait;
  end process;
end architecture;

-- ==== vhdl_generic_map_order ====
-- IEEE 1076-2019 14.3.3.1: the elements of a generic map are elaborated in the
-- order of the generic clause, whatever the order of the map, so the subtype
-- of a formal reads the values of the generics declared before it
-- (6.5.6.1, 14.3.3.2), in an entity, a component and a block (11.2).
library ieee;
use ieee.std_logic_1164.all;
use ieee.numeric_std.all;

entity vhdl_generic_map_order_leaf is
  generic (w : positive := 16; coef : signed(w - 1 downto 0) := (others => '0');
    ones : std_logic_vector(w - 1 downto 0) := (others => '0');
    flags : boolean_vector(0 to w - 1) := (others => false);
    result : integer; ones_value : natural);
end entity;

architecture sim of vhdl_generic_map_order_leaf is
begin
  process
  begin
    assert coef'length = w and to_integer(coef) = result
      report "a literal associated before its width" severity failure;
    assert ones'left = w - 1 and to_integer(unsigned(ones)) = ones_value
      report "an aggregate associated before its width" severity failure;
    assert flags'length = w and flags(w - 1)
      report "a BOOLEAN_VECTOR associated before its length" severity failure;
    wait;
  end process;
end architecture;

library ieee;
use ieee.std_logic_1164.all;
use ieee.numeric_std.all;

entity vhdl_generic_map_order is
end entity;

architecture sim of vhdl_generic_map_order is
  component vhdl_generic_map_order_leaf is
    generic (w : positive := 16; coef : signed(w - 1 downto 0);
      ones : std_logic_vector(w - 1 downto 0);
      flags : boolean_vector(0 to w - 1);
      result : integer; ones_value : natural);
  end component;
  function alternate(n : natural) return bit_vector is
    variable r : bit_vector(1 to n);
  begin
    for i in r'range loop
      if i mod 2 = 1 then r(i) := '1'; end if;
    end loop;
    return r;
  end function;
  constant three : bit_vector(1 to 3) := "110";
  constant numbers : integer_vector(0 to 2) := (3, 4, 5);
  signal s : bit_vector(1 to 3);
begin
  direct : entity work.vhdl_generic_map_order_leaf
    generic map (ones_value => 255, result => -10, flags => (others => true),
      ones => (others => '1'), coef => "11110110", w => 8);
  bound : vhdl_generic_map_order_leaf
    generic map (flags => (others => true), coef => "0110",
      ones => (others => '1'), w => 4, ones_value => 15, result => 6);
  of_default : block
    generic (a : bit_vector := "11"; g : bit_vector(1 to a'length));
    generic map (g => three, a => three);
  begin
    process
    begin
      assert g'length = 3 and g = "110"
        report "a block generic as long as an earlier one" severity failure;
      wait;
    end process;
  end block;
  of_actual : block
    generic (a : integer_vector; g : integer_vector(1 to a'length));
    generic map (numbers, numbers);
  begin
    process
    begin
      assert a'left = 0 and g'left = 1 and g'right = 3 and g(3) = 5
        report "the range a block generic's declaration gives" severity failure;
      wait;
    end process;
  end block;
  of_signal : block
    generic (g : bit_vector(1 to 3));
    generic map (alternate(s'length));
  begin
    process
    begin
      assert g = "101"
        report "a call with the length of a signal (9.4.3)" severity failure;
      wait;
    end process;
  end block;
  of_nothing : block
    generic (n : natural := 1; g : bit_vector(1 to n));
    generic map (0, "");
  begin
    process
    begin
      assert g'length = 0 report "a null block generic" severity failure;
      wait;
    end process;
  end block;
  process
  begin
    wait for 1 ns;
    report "PASS";
    wait;
  end process;
end architecture;


-- ==== vhdl_generic_evaluated_actuals ====
-- A generic map's actual is evaluated when its region is elaborated, and a
-- port's default expression reads the instance's generics (IEEE 1076-2019
-- 14.3, 14.4.2.1). A constant's elements lie in the constant's own index range
-- and convert from left to right (9.3.6, 14.4.2.2). `r.f` is a part of `r`
-- (8.3): its value is not that of the record.
library ieee;
use ieee.std_logic_1164.all;
package vhdl_generic_evaluated_actuals_p is
  type level is (low, middle, high);
  type rec is record
    number : integer;
    bits : bit_vector(1 to 3);
    state : std_logic;
    flag : boolean;
    rank : level;
    span : time;
  end record;
  type levels is array (natural range <>) of level;
  function inverted (x : bit_vector) return bit_vector;
  constant one : rec := (13, "101", 'H', true, middle, 3 ns);
  constant rising : integer_vector(0 to 3) := (0 => 10, 1 => 20, 2 => 30, 3 => 40);
  constant falling : integer_vector(3 downto 0) := rising;
  constant ranks : levels(0 to 2) := (0 => high, 1 => middle, 2 => low);
  constant turned : levels(2 downto 0) := ranks;
end package;
package body vhdl_generic_evaluated_actuals_p is
  function inverted (x : bit_vector) return bit_vector is
    variable r : bit_vector(x'range);
  begin
    for i in x'range loop
      r(i) := not x(i);
    end loop;
    return r;
  end function;
end package body;

package vhdl_generic_evaluated_actuals_g is
  generic (g : integer_vector(3 downto 0));
  constant first : integer := g(3);
end package;

library ieee;
use ieee.std_logic_1164.all;
entity vhdl_generic_evaluated_actuals_leaf is
  generic (init : std_logic_vector; w : positive := 4;
    reset : bit_vector(w - 1 downto 0) := (others => '1');
    b : bit; s : std_logic);
  port (q : out std_logic_vector(init'length - 1 downto 0) := init;
    r : out bit_vector(w - 1 downto 0) := reset;
    c : out bit := b; d : out std_logic := s);
end entity;
architecture sim of vhdl_generic_evaluated_actuals_leaf is
begin
end architecture;

library ieee;
use ieee.std_logic_1164.all;
use work.vhdl_generic_evaluated_actuals_p.all;
entity vhdl_generic_evaluated_actuals is
end entity;
architecture sim of vhdl_generic_evaluated_actuals is
  constant evaluated : bit_vector(1 to 2) := inverted("01");
  constant local : integer_vector(3 downto 0) := rising;
  package turned_package is new work.vhdl_generic_evaluated_actuals_g
    generic map (rising);
  signal q : std_logic_vector(2 downto 0);
  signal r : bit_vector(3 downto 0);
  signal c : bit;
  signal d : std_logic;
begin
  leaf : entity work.vhdl_generic_evaluated_actuals_leaf
    generic map (init => "1H0", reset => "0110", b => evaluated(1), s => one.state)
    port map (q, r, c, d);
  part : block
    generic (n : integer; b : bit; e : bit; s : std_logic; f : boolean; k : level; t : time);
    generic map (one.number, evaluated(1), one.bits(2), one.state, one.flag, one.rank, one.span);
  begin
    process
    begin
      assert n = 13 and integer'image(n) = "13"
        report "an integer field of a record as a generic" severity failure;
      assert b = '1' and e = '0'
        report "an element of an evaluated constant as a BIT generic" severity failure;
      assert s = 'H' report "a STD_LOGIC field as a generic" severity failure;
      assert f and boolean'image(f) = "true"
        report "a BOOLEAN field as a generic" severity failure;
      assert k = middle and level'image(k) = "middle"
        report "an enumeration field as a generic" severity failure;
      assert t = 3 ns report "a TIME field as a generic" severity failure;
      wait;
    end process;
  end block;
  process
  begin
    assert q = "1H0" report "a port default that is a generic" severity failure;
    assert r = "0110" report "a port default as long as an earlier generic" severity failure;
    assert c = '1' and d = 'H' report "scalar port defaults that are generics" severity failure;
    assert falling(3) = 10 and falling(0) = 40
      report "a package constant in the other direction" severity failure;
    assert local(3) = 10 and local(0) = 40
      report "an architecture constant in the other direction" severity failure;
    assert turned(2) = high and turned(0) = low
      report "an array of an enumeration in the other direction" severity failure;
    assert turned_package.first = 10
      report "a package generic in the other direction" severity failure;
    wait for 1 ns;
    report "PASS";
    wait;
  end process;
end architecture;

-- ==== vhdl_component_generic_scope ====
-- A component's own expressions read the component's generics: a binding
-- indication's generic map and the defaults of the component's ports
-- (IEEE 1076-2019 7.3.2, 14.3.3, 14.5.4). A qualified aggregate has its own
-- index range (9.3.5, 9.3.3.3).
library ieee;
use ieee.std_logic_1164.all;
use ieee.numeric_std.all;
package vhdl_component_generic_scope_p is
  type tone is (red, green, blue);
  type item is record
    number : integer; shade : tone; state : std_logic; letter : character;
    span : time; bits : bit_vector(3 downto 0);
  end record;
  constant one : item := (letter => 'k', number => 9, shade => blue,
    state => 'H', span => 5 ns, bits => "1010");
  constant named : integer_vector := (0 => 11, 1 => 22, 2 => 33);
  type counts is array (natural range <>) of integer;
  constant rising : counts(0 to 2) := (2 => 33, 0 => 11, 1 => 22);
  constant deferred : counts(0 to 2);
  constant later : item;
  constant high_nibble : bit_vector(7 downto 4) := (7 => '1', 4 => '0', 5 => '0', 6 => '1');
  -- Its range is 0 to 7, its value's.
  constant open_byte : std_logic_vector := x"1A";
  constant count_up : unsigned(0 to 3) := "1000";
  constant level_up : signed(0 to 3) := "1100";
  subtype named_tone is tone range tone'left to green;
  constant default_tone : named_tone := green;
  type boxed_pair is record number : integer; pair : integer_vector(0 to 1); end record;
  function boxed return boxed_pair;
  impure function new_number return integer;
  impure function new_pair return integer_vector;
end package;
package body vhdl_component_generic_scope_p is
  constant deferred : counts(0 to 2) := (2 => 33, 0 => 11, 1 => 22);
  constant later : item := (4, green, '1', 'm', 3 ns, "0100");
  type counter is protected
    impure function following return integer;
  end protected;
  type counter is protected body
    variable count : integer := 0;
    impure function following return integer is
    begin
      count := count + 1;
      return count;
    end function;
  end protected body;
  function boxed return boxed_pair is
  begin
    return (1, (3, 4));
  end function;
  shared variable calls, pairs : counter;
  impure function new_number return integer is
  begin
    return calls.following;
  end function;
  impure function new_pair return integer_vector is
    constant number : integer := pairs.following;
  begin
    return (number, number);
  end function;
end package body;

library ieee;
use ieee.std_logic_1164.all;
use work.vhdl_component_generic_scope_p.all;
entity vhdl_component_generic_scope_leaf is
  generic (a : integer := 1; b : integer := 2; shade : tone := red;
    state : std_logic := '0'; letter : character := 'a'; span : time := 1 ns);
  port (i : in integer; v : in bit_vector(3 downto 0);
    q : out integer := a; r : out integer := b; c : out tone := shade;
    s : out std_logic := state; l : out character := letter; t : out time := span;
    x : out integer := 0; y : out bit_vector(3 downto 0));
end entity;
architecture sim of vhdl_component_generic_scope_leaf is
begin
  x <= i;
  y <= v;
end architecture;

entity vhdl_component_generic_scope_vector is
  generic (g : integer_vector(2 downto 0));
  port (i : in integer_vector(2 downto 0) := g; q : out integer; r : out integer);
end entity;
architecture sim of vhdl_component_generic_scope_vector is
begin
  q <= g(2);
  r <= i(0);
end architecture;

entity vhdl_component_generic_scope_open is
  generic (g : boolean_vector);
  port (first, last : out integer; high : out boolean);
end entity;
architecture sim of vhdl_component_generic_scope_open is
begin
  first <= g'left;
  last <= g'right;
  high <= g(g'right);
end architecture;

-- The defaults of its generics name constants of other index ranges.
use work.vhdl_component_generic_scope_p.all;
entity vhdl_component_generic_scope_defaults is
  generic (number : integer := 0; nibble : bit_vector(1 to 4) := high_nibble;
    list : counts(5 downto 3) := deferred; pair : bit_vector(1 to 2) := "00");
  port (given : in integer := 0; swapped : in bit_vector(1 to 2) := "00";
    own, seen, left_count, right_count : out integer;
    ends, both : out bit_vector(1 to 2));
end entity;
architecture sim of vhdl_component_generic_scope_defaults is
begin
  own <= number;
  seen <= given;
  ends <= nibble(nibble'left) & nibble(nibble'right);
  left_count <= list(list'left);
  right_count <= list(list'right);
  both <= swapped;
end architecture;

-- Vector defaults that name constants in the other direction, one of them
-- without a declared range, and a vector given by an impure function.
library ieee;
use ieee.std_logic_1164.all;
use ieee.numeric_std.all;
use work.vhdl_component_generic_scope_p.all;
entity vhdl_component_generic_scope_converted is
  generic (byte : std_logic_vector(7 downto 0) := open_byte;
    count : unsigned(3 downto 0) := count_up;
    level : signed(3 downto 0) := level_up;
    shade : tone := default_tone;
    pair : integer_vector(0 to 1) := (0, 0));
  port (looped : out std_logic_vector(7 downto 0);
    counted, levelled : out std_logic_vector(3 downto 0); first : out integer;
    shaded : out integer);
end entity;
architecture sim of vhdl_component_generic_scope_converted is
begin
  process
  begin
    for i in byte'range loop
      looped(i) <= byte(i);
    end loop;
    for i in count'range loop
      counted(i) <= count(i);
      levelled(i) <= level(i);
    end loop;
    wait;
  end process;
  first <= pair(0);
  green_default : if shade = green generate
    shaded <= pair(0) + pair(1);
  else generate
    shaded <= -1;
  end generate;
end architecture;

library ieee;
use ieee.std_logic_1164.all;
use work.vhdl_component_generic_scope_p.all;
entity vhdl_component_generic_scope is
end entity;
architecture sim of vhdl_component_generic_scope is
  -- Bound by default, its generics in another order than the entity's.
  component vhdl_component_generic_scope_leaf is
    generic (b : integer; a : integer);
    port (i : in integer := a * 10; v : in bit_vector(3 downto 0) := "0011";
      x : out integer);
  end component;
  component mapped is
    generic (r : item := one; n : integer := 5);
    port (i : in integer := r.number + n; v : in bit_vector(3 downto 0) := r.bits;
      q, w : out integer; c : out tone; s : out std_logic; l : out character;
      t : out time; x : out integer; y : out bit_vector(3 downto 0));
  end component;
  for fields : mapped use entity work.vhdl_component_generic_scope_leaf(sim)
    generic map (b => r.number, a => n, shade => r.shade, state => r.state,
      letter => r.letter, span => r.span)
    port map (i => i, v => v, q => q, r => w, c => c, s => s, l => l, t => t,
      x => x, y => y);
  for by_position : mapped use entity work.vhdl_component_generic_scope_leaf(sim)
    generic map (r.number + n, n, r.shade)
    port map (i, v, q, w, c, s, l, t, x, y);
  component unbounded is
    generic (h : boolean_vector);
    port (first, last : out integer; high : out boolean);
  end component;
  for all : unbounded use entity work.vhdl_component_generic_scope_open(sim)
    generic map (g => h);
  component vhdl_component_generic_scope_defaults is
    generic (number : integer := new_number;
      pair : bit_vector(1 to 2) := ('0', later.bits(2)));
    port (given : in integer := number;
      swapped : in bit_vector(1 to 2) := (pair(2), pair(1));
      own, seen, left_count, right_count : out integer;
      ends, both : out bit_vector(1 to 2));
  end component;
  component vhdl_component_generic_scope_converted is
    generic (pair : integer_vector(0 to 1) := new_pair);
    port (first : out integer);
  end component;
  signal looped : std_logic_vector(7 downto 0);
  signal counted, levelled : std_logic_vector(3 downto 0);
  signal pair1, pair2, pair3, shaded : integer;
  signal own1, seen1, own2, seen2, left1, right1, block_number : integer;
  signal ends1, both1 : bit_vector(1 to 2);
  constant flags : boolean_vector(1 to 4) := (true, false, true, true);
  signal f1, f2, f3, n1, n2, n3 : integer;
  signal h1, h2, h3 : boolean;
  signal reordered : integer;
  signal q1, w1, x1, q2, w2, x2 : integer;
  signal c1, c2 : tone;
  signal s1, s2 : std_logic;
  signal l1, l2 : character;
  signal t1, t2 : time;
  signal y1, y2 : bit_vector(3 downto 0);
  signal g1, i1, g2, i2 : integer;
  constant from_named : counts(2 downto 0) := rising;
  constant from_deferred : counts(2 downto 0) := deferred;
  signal qualified : integer_vector(2 downto 0) := integer_vector'(0 => 11, 1 => 22, 2 => 33);
begin
  numbered : vhdl_component_generic_scope_defaults generic map (number => new_number)
    port map (own => own1, seen => seen1, left_count => left1, right_count => right1,
      ends => ends1, both => both1);
  defaulted : vhdl_component_generic_scope_defaults port map (own => own2, seen => seen2);
  converted : entity work.vhdl_component_generic_scope_converted
    generic map (pair => new_pair)
    port map (looped => looped, counted => counted, levelled => levelled, first => pair1);
  converted_again : entity work.vhdl_component_generic_scope_converted
    generic map (pair => new_pair) port map (first => pair2);
  boxed_actual : entity work.vhdl_component_generic_scope_converted
    generic map (pair => boxed.pair) port map (shaded => shaded);
  converted_default : vhdl_component_generic_scope_converted port map (first => pair3);
  record_block : block is
    generic (settings : item);
    generic map (settings => later);
    constant same : boolean := settings.number = 4;
    constant twice : integer := settings.number * 2;
  begin
    block_number <= twice when same else -1;
  end block;
  by_default : vhdl_component_generic_scope_leaf
    generic map (b => 20, a => 30) port map (x => reordered);
  fields : mapped generic map (r => one, n => open)
    port map (q => q1, w => w1, c => c1, s => s1, l => l1, t => t1, x => x1, y => y1);
  by_position : mapped
    generic map (n => 6, r => (1, green, '1', 'z', 2 ns, "0110"))
    port map (q => q2, w => w2, c => c2, s => s2, l => l2, t => t2, x => x2, y => y2);
  open_constant : entity work.vhdl_component_generic_scope_vector
    generic map (named) port map (q => g1, r => i1);
  qualified_value : entity work.vhdl_component_generic_scope_vector
    generic map (integer_vector'(0 => 11, 1 => 22, 2 => 33)) port map (q => g2, r => i2);
  sliced_entity : entity work.vhdl_component_generic_scope_open
    generic map (flags(2 to 3)) port map (f1, n1, h1);
  sliced : unbounded generic map (flags(2 to 3)) port map (f2, n2, h2);
  qualified_slice : unbounded
    generic map (boolean_vector'(5 => false, 6 => true)) port map (f3, n3, h3);
  process
  begin
    wait for 1 ns;
    assert own1 + own2 = 3 and seen1 = own1 and seen2 = own2
      report "an impure function as a generic's value is called once an instance"
      severity failure;
    assert both1 = "10"
      report "a component port's default reads a generic left at its default" severity failure;
    assert ends1 = "10"
      report "a generic's default names a constant of another range" severity failure;
    assert left1 = 11 and right1 = 33
      report "a generic's default names a deferred constant of another range" severity failure;
    assert looped = "00011010"
      report "a generic's default names a constant without a declared range" severity failure;
    assert counted = "1000" and levelled = "1100"
      report "a generic's default names a numeric constant of another range" severity failure;
    assert pair1 + pair2 + pair3 = 6
      report "an impure function as a vector generic's value is called once an instance"
      severity failure;
    assert shaded = 7
      report "a default naming a narrower constant, a field of a function's result as actual"
      severity failure;
    assert block_number = 8
      report "a block's constants read fields of its record generic" severity failure;
    assert f1 = 2 and n1 = 3 and h1
      report "an entity's unconstrained generic takes a slice's range" severity failure;
    assert f2 = 2 and n2 = 3 and h2
      report "a component's unconstrained generic takes a slice's range" severity failure;
    assert f3 = 5 and n3 = 6 and h3
      report "a component's unconstrained generic takes an aggregate's range" severity failure;
    assert reordered = 300
      report "a component port's default reads its own generic by name" severity failure;
    assert w1 = 9 and c1 = blue and s1 = 'H' and l1 = 'k' and t1 = 5 ns
      report "a binding indication takes fields of a component's generic" severity failure;
    assert q1 = 5
      report "a component generic left open has the component's default" severity failure;
    assert x1 = 14 and y1 = "1010"
      report "a component port's default reads fields of its generics" severity failure;
    assert q2 = 7 and w2 = 6 and c2 = green and s2 = '0' and x2 = 7 and y2 = "0110"
      report "a binding indication's positions are the entity's formals" severity failure;
    assert g1 = 11 and i1 = 33
      report "a port default reads a generic given by an open constant" severity failure;
    assert g2 = 11 and i2 = 33
      report "a qualified aggregate as a generic converts left to right" severity failure;
    assert qualified(2) = 11 and qualified(0) = 33
      report "a qualified aggregate as an initial value converts left to right" severity failure;
    assert from_named(2) = 11 and from_named(0) = 33
      report "a static element of a constant in the other direction" severity failure;
    assert from_deferred(2) = 11 and from_deferred(0) = 33
      report "a static element of a constant given by a deferred one" severity failure;
    report "PASS";
    wait;
  end process;
end architecture;
