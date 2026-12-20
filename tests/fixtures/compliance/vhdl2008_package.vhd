-- fsim: top=vhdl_own_unit_name_package_body top=vhdl_own_unit_name_use_work_all top=v12_package_paths(t) top=bf_vhdl_package_heap_invoker_only(sim) top=e3_package_constant_minimum_maximum(test) top=e5_package_instance_actual_values(test) top=vhdl_package_bitvector_scope(sim) top=vhdl_package_body_use_own_package(a) top=package_instances_and_blocks_cfg top=package_shared_variables(sim) top=package_signals(sim) top=k4_param_budget(a) top=k4_param_constrained_formal(a) top=k4_param_nested(a) top=k4_param_open_rows_runtime_shape(test) top=k4_param_proof(a) top=k4_param_record_runtime_shape(a) top=k4_param_runtime_shape(a) top=k4_param_shape(a) top=k4_param_static_value(a) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- Topic file: 20 self-checking designs, each run as its own top (run_compliance.cmake).

-- ==== vhdl_own_unit_name_package_body ====
-- IEEE 1076-2019 12.1, 12.3: a package declaration and its body are one
-- declarative region and the body declares no named entity of its own, so
-- the package's name in its body (no use clause makes it visible) denotes
-- the package: VHDL_OWN_UNIT_NAME_BODY_PKG.K is the package's constant.
-- Vivado xsim 2025.2.1 prints PASS; nvc 1.23.1 takes the name for the body
-- and refuses K.
package vhdl_own_unit_name_body_pkg is
  constant k : integer := 3;
  function twice return integer;
end package;

package body vhdl_own_unit_name_body_pkg is
  function twice return integer is
  begin
    return 2 * vhdl_own_unit_name_body_pkg.k;
  end function;
end package body;

use work.vhdl_own_unit_name_body_pkg.all;
entity vhdl_own_unit_name_package_body is
end entity;

architecture sim of vhdl_own_unit_name_package_body is
begin
  process
  begin
    if twice = 6 then
      report "PASS";
    else
      report "FAIL twice=" & integer'image(twice);
    end if;
    wait;
  end process;
end architecture;


-- ==== vhdl_own_unit_name_use_work_all ====
-- IEEE 1076-2019 12.3, 12.4: `use work.all;` makes the package's own name
-- potentially visible in its body; that is the same named entity as the
-- design unit, not a homograph of it, so the expanded name
-- VHDL_OWN_UNIT_NAME_PKG.K in the body denotes the package's constant
-- (12.1: the declaration and the body are one declarative region). Vivado
-- xsim 2025.2.1 prints PASS; nvc 1.23.1 takes the name for the body and
-- refuses K, with or without the use clause.
package vhdl_own_unit_name_pkg is
  constant k : integer := 3;
  function twice return integer;
end package;

use work.all;
package body vhdl_own_unit_name_pkg is
  function twice return integer is
  begin
    return 2 * vhdl_own_unit_name_pkg.k;
  end function;
end package body;

use work.vhdl_own_unit_name_pkg.all;
entity vhdl_own_unit_name_use_work_all is
end entity;

architecture sim of vhdl_own_unit_name_use_work_all is
begin
  process
  begin
    if twice = 6 then
      report "PASS";
    else
      report "FAIL twice=" & integer'image(twice);
    end if;
    wait;
  end process;
end architecture;


-- ==== be_h6_v12_package_paths ====
-- IEEE 1076-2008 16.2.5, 15.4.3: 'PATH_NAME of an item of an extended-named
-- package starts at its library; of an item of a subprogram, the extended
-- subprogram name with its (empty) signature; of a process item, the
-- extended process label. Gate BE H6 LRM-risk probe v12 (found E3). Vivado
-- xsim 2025.2.1 deviates (no case folding); the LRM values are asserted.
package \Pk.x\ is
  constant c : integer := 1;
end package;

entity v12_package_paths is
end entity;

architecture t of v12_package_paths is
begin
  \P.q\ : process
    variable v : bit;
    procedure \Pr.c\ is
      variable w : bit;
    begin
      assert w'path_name = ":v12_package_paths:\P.q\:\Pr.c\[]:w"
        report "FAIL: subprogram path_name " & w'path_name severity failure;
    end procedure;
  begin
    assert v'path_name = ":v12_package_paths:\P.q\:v"
      report "FAIL: process path_name " & v'path_name severity failure;
    assert work.\Pk.x\.c'path_name = ":work:\Pk.x\:c"
      report "FAIL: package path_name " & work.\Pk.x\.c'path_name
      severity failure;
    \Pr.c\;
    report "PASS";
    wait;
  end process;
end architecture;


-- ==== bf_vhdl_package_heap_invoker_only ====
-- IEEE 1076-2008 5.4.1, 5.4.3: an access type's objects form one
-- collection. A package procedure that only allocates and deallocates
-- objects of package access types through its own variables (no formal or
-- result can hold such a value) leaves every object the calling process
-- holds as it was, call after call, while the process keeps allocating and
-- deallocating objects of the same types around the calls.
package bf_vhdl_package_heap_invoker_only_pkg is
  type node;
  type node_ptr is access node;
  type node is record
    v : integer;
    nxt : node_ptr;
  end record;
  type ivec is array (natural range <>) of integer;
  type ivec_ptr is access ivec;
  procedure tmp(n : natural; r : out integer);
end package;

package body bf_vhdl_package_heap_invoker_only_pkg is
  procedure tmp(n : natural; r : out integer) is
    variable a : ivec_ptr;
    variable h, t : node_ptr;
  begin
    a := new ivec(0 to n);
    for i in a'range loop
      a(i) := i;
    end loop;
    h := new node'(a(n), null);
    h := new node'(a(0) + 1, h);
    r := a(n / 2) + h.v + h.nxt.v;
    t := h.nxt;
    deallocate(t);
    deallocate(h);
    deallocate(a);
  end procedure;
end package body;

use work.bf_vhdl_package_heap_invoker_only_pkg.all;

entity bf_vhdl_package_heap_invoker_only is
end entity;

architecture sim of bf_vhdl_package_heap_invoker_only is
begin
  process
    variable s, r, walked, count : integer := 0;
    variable head, t : node_ptr;
    variable keep : ivec_ptr;
  begin
    keep := new ivec'(7, 8, 9);
    for i in 1 to 2000 loop
      head := new node'(i, head);
      tmp(i mod 50, r);
      s := (s + r) mod 1000003;
      if i mod 3 = 0 then
        t := head;
        head := head.nxt;
        deallocate(t);
      end if;
    end loop;
    t := head;
    while t /= null loop
      walked := walked + t.v;
      count := count + 1;
      t := t.nxt;
    end loop;
    assert s = 75000 report "sum " & integer'image(s) severity failure;
    assert count = 1334 and walked = 1334667
      report "list " & integer'image(count) & " " & integer'image(walked) severity failure;
    assert keep.all = (7, 8, 9) report "keep" severity failure;
    report "PASS";
    wait;
  end process;
end architecture;


-- ==== e3_package_constant_minimum_maximum ====
-- IEEE 1076-2008 5.2.6, 16.3: MINIMUM and MAXIMUM of INTEGER are predefined
-- functions of STD.STANDARD; a package constant initialized with them is
-- evaluated in declaration order (14.4.2.1), and so is a constant of a
-- generic-mapped package (4.9) whose generic takes its default.
package e3_minmax_pkg is
    constant B : natural := 0;
    constant CB : positive := maximum(1, B);
    constant CM : integer := minimum(-3, CB);
end package;

package e3_minmax_generic is
    generic (G_OTHER : natural; G_WIDTH : natural := 0);
    constant C_WIDTH : positive := maximum(1, G_WIDTH);
end package;

package e3_minmax_holder is
    package inst is new work.e3_minmax_generic generic map (G_OTHER => 5);
end package;

use work.e3_minmax_pkg.all;
use work.e3_minmax_holder.all;

entity e3_package_constant_minimum_maximum is
end entity;

architecture test of e3_package_constant_minimum_maximum is
begin
    process
    begin
        if CB = 1 and CM = -3 and inst.C_WIDTH = 1 then
            report "PASS";
        else
            report "FAIL" severity failure;
        end if;
        wait;
    end process;
end architecture;


-- ==== e5_package_instance_actual_values ====
-- IEEE 1076-2008 4.9, 14.4.1: a generic-mapped package is elaborated with
-- its actuals, never with the defaults of the uninstantiated package. Here
-- the defaults (N => 0, M => 1) would divide by zero, give NATURAL the value
-- -1 and index outside BIT_VECTOR(0 downto 0); the actuals of the design-unit
-- instance and of the instance declared in a package make every declaration
-- and statement legal. Vivado xsim 2025.2.1 accepts it and prints:
--   k 2 r 3 bit '1'
--   inner k 5 r 4 bit '1'
--   PASS
package e5_package_instance_actual_values_g is
  generic (N : integer := 0; M : integer := 1);
  constant k : integer := 10 / N;
  constant r : natural := M - 2;
  function pick return bit;
end package;

package body e5_package_instance_actual_values_g is
  function pick return bit is
    variable a : bit_vector(M downto 0) := (others => '1');
  begin
    return a(3);
  end function;
end package body;

package e5_package_instance_actual_values_i is
  new work.e5_package_instance_actual_values_g generic map (N => 5, M => 5);

package e5_package_instance_actual_values_outer is
  package inner is new work.e5_package_instance_actual_values_g
    generic map (N => 2, M => 6);
end package;

entity e5_package_instance_actual_values is
end entity;

architecture test of e5_package_instance_actual_values is
begin
  process
    alias i is work.e5_package_instance_actual_values_i;
    alias o is work.e5_package_instance_actual_values_outer.inner;
  begin
    report "k " & integer'image(i.k) & " r " & integer'image(i.r)
      & " bit " & bit'image(i.pick);
    report "inner k " & integer'image(o.k) & " r " & integer'image(o.r)
      & " bit " & bit'image(o.pick);
    assert i.k = 2 and i.r = 3 and i.pick = '1'
      and o.k = 5 and o.r = 4 and o.pick = '1'
      report "wrong instance values" severity failure;
    report "PASS";
    wait;
  end process;
end architecture;


-- ==== vhdl_package_bitvector_scope_20261013 ====
-- A package subtype retains the standard BIT_VECTOR visible where the
-- subtype is declared, even when its caller declares a local BIT_VECTOR.
package b57_bitvector_types is
  subtype word_t is bit_vector(3 downto 0);
  type word_array_t is array (natural range <>) of word_t;
end package;

use work.b57_bitvector_types.all;
entity vhdl_package_bitvector_scope is
end entity;

architecture sim of vhdl_package_bitvector_scope is
  type bit_vector is array (natural range <>) of bit;
  constant contents : word_array_t(0 to 1) :=
    (0 => X"A", 1 => X"5");
begin
  process
  begin
    assert contents(0) = X"A" and contents(1) = X"5"
      report "FAIL package BIT_VECTOR subtype uses caller shadow"
      severity failure;
    report "PASS";
    wait;
  end process;
end architecture;


-- ==== vhdl_package_body_use_own_package ====
-- IEEE 1076-2008 12.4, 13.5: a use clause in a package body (in its context
-- clause, as a declarative item or within one of its subprograms) may name
-- the package the body completes. The package declaration is a library unit
-- analyzed before its body, so WORK.P denotes it by selection, and the
-- declarations of P are then also visible by use; they are already visible
-- in the body (12.1, the body extends P's declarative region), so the use
-- clause changes no meaning.
package vhdl_package_body_use_p is
  constant k : integer := 3;
  function g return integer;
  function h return integer;
end package;

use work.vhdl_package_body_use_p.all;
package body vhdl_package_body_use_p is
  use work.vhdl_package_body_use_p.all;
  function g return integer is
  begin
    return k + 1;
  end function;
  function h return integer is
    use work.vhdl_package_body_use_p.k;
  begin
    return g + k;
  end function;
end package body;

use work.vhdl_package_body_use_p.all;
entity vhdl_package_body_use_own_package is
end entity;

architecture a of vhdl_package_body_use_own_package is
begin
  process
  begin
    assert g = 4 and h = 7 severity failure;
    report "PASS";
    wait;
  end process;
end architecture;


-- ==== vhdl_package_instances_and_blocks ====
-- IEEE 1076-2008 4.9: a design-unit package instantiation of a generic
-- package with constant, type and function generics; 11.7.1: a component
-- instantiated without maps inside a block; 7.3: a configuration
-- specification in a block declarative part, including `use open`.
package scaled_math is
  generic (
    factor : integer;
    type element;
    function combine (a, b : integer) return integer);
  constant doubled_factor : integer := 2 * factor;
  function scale (value : integer) return integer;
  function same (value : element) return element;
end package;

package body scaled_math is
  function scale (value : integer) return integer is
  begin
    return combine(value * factor, doubled_factor);
  end function;

  function same (value : element) return element is
  begin
    return value;
  end function;
end package body;

package combiners is
  function add (a, b : integer) return integer;
end package;

package body combiners is
  function add (a, b : integer) return integer is
  begin
    return a + b;
  end function;
end package body;

package triple_math is new work.scaled_math
  generic map (factor => 3, element => integer,
    combine => work.combiners.add);

entity package_instances_leaf is
  port (value : out integer);
end entity;

architecture rtl of package_instances_leaf is
begin
  value <= 42;
end architecture;

use work.triple_math.all;

entity package_instances_and_blocks is
end entity;

architecture sim of package_instances_and_blocks is
  signal bound_value : integer := 0;
begin
  bound : block
    component leaf
      port (value : out integer);
    end component;
    for unbound_leaf : leaf use open;
  begin
    bound_leaf : leaf port map (value => bound_value);
    unbound_leaf : leaf;
  end block;

  check : process
    variable failures : natural := 0;
  begin
    -- 5 * 3 + 2 * 3
    if scale(5) /= 21 or doubled_factor /= 6 or same(7) /= 7 then
      failures := failures + 1;
    end if;
    wait for 1 ns;
    if bound_value /= 42 then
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

configuration package_instances_and_blocks_cfg of package_instances_and_blocks is
  for sim
    for bound
      for bound_leaf : leaf
        use entity work.package_instances_leaf(rtl);
      end for;
    end for;
  end for;
end configuration;


-- ==== vhdl_package_shared_variables ====
-- IEEE 1076-2008 4.7, 5.6.2 and 6.4.2.4: a shared variable of a protected
-- type declared in a package (here its body) is one object shared by every
-- design unit that calls the package's subprograms.
package scoreboard_pkg is
  procedure record_pass(constant name : in string);
  procedure record_fail(constant name : in string);
  impure function passes return natural;
  impure function failures return natural;
end package;

package body scoreboard_pkg is
  type counters_t is protected
    procedure add_pass;
    procedure add_fail;
    impure function pass_count return natural;
    impure function fail_count return natural;
  end protected;

  type counters_t is protected body
    variable pass_total : natural := 0;
    variable fail_total : natural := 0;
    procedure add_pass is
    begin
      pass_total := pass_total + 1;
    end procedure;
    procedure add_fail is
    begin
      fail_total := fail_total + 1;
    end procedure;
    impure function pass_count return natural is
    begin
      return pass_total;
    end function;
    impure function fail_count return natural is
    begin
      return fail_total;
    end function;
  end protected body;

  shared variable counters : counters_t;

  procedure record_pass(constant name : in string) is
  begin
    counters.add_pass;
  end procedure;

  procedure record_fail(constant name : in string) is
  begin
    counters.add_fail;
    report "check failed: " & name severity note;
  end procedure;

  impure function passes return natural is
  begin
    return counters.pass_count;
  end function;

  impure function failures return natural is
  begin
    return counters.fail_count;
  end function;
end package body;

use work.scoreboard_pkg.all;

entity shared_checker is
  generic (count : natural);
end entity;

architecture sim of shared_checker is
begin
  process
  begin
    for i in 1 to count loop
      record_pass("leaf");
      wait for 1 ns;
    end loop;
    wait;
  end process;
end architecture;

use work.scoreboard_pkg.all;

entity package_shared_variables is
end entity;

architecture sim of package_shared_variables is
begin
  left_checker : entity work.shared_checker generic map (count => 3);
  right_checker : entity work.shared_checker generic map (count => 4);

  process
  begin
    record_pass("top");
    wait for 10 ns;
    if passes = 8 and failures = 0 then
      report "PASS";
    else
      report "FAIL passes=" & integer'image(passes)
        & " failures=" & integer'image(failures) severity error;
    end if;
    wait;
  end process;
end architecture;


-- ==== vhdl_package_signals ====
-- IEEE 1076-2008 4.7 and 6.4.2.3: signals declared in a package are single
-- design-wide objects, written by one instance and read by others; 12.4:
-- use clauses in package, entity and architecture declarative regions;
-- 3.2.3: an entity declarative signal.
package package_signals_types is
  subtype count_t is integer range 0 to 100;
end package;

package package_signals_pkg is
  use work.package_signals_types.all;
  signal shared_count : count_t := 3;
  signal ready : bit;
  signal level : severity_level := note;
end package;

entity package_signals_writer is
end entity;

architecture rtl of package_signals_writer is
  use work.package_signals_pkg.all;
begin
  process
  begin
    wait for 1 ns;
    shared_count <= 7;
    level <= error;
    ready <= '1';
    wait;
  end process;
end architecture;

entity package_signals is
  signal local_flag : boolean := false;
end entity;

architecture sim of package_signals is
  use work.package_signals_pkg.all;
  signal seen : natural := 0;
begin
  writer : entity work.package_signals_writer;

  -- A concurrent statement sensitive to a package signal.
  local_flag <= ready = '1';

  process (ready)
  begin
    if ready = '1' then
      seen <= shared_count;
    end if;
  end process;

  process
    variable failures : natural := 0;
  begin
    if shared_count /= 3 or ready /= '0' then
      report "FAIL initial values" severity error;
      failures := failures + 1;
    end if;
    wait on ready;
    wait for 0 ns;
    if shared_count /= 7 or level /= error or not local_flag then
      report "FAIL written values" severity error;
      failures := failures + 1;
    end if;
    wait for 0 ns;
    if seen /= 7 then
      report "FAIL process sensitive to a package signal" severity error;
      failures := failures + 1;
    end if;
    if severity_level'image(level) /= "error"
      or severity_level'pos(level) /= 2 then
      report "FAIL severity_level attributes" severity error;
      failures := failures + 1;
    end if;
    if failures = 0 then
      report "PASS";
    end if;
    wait;
  end process;
end architecture;


-- ==== k4_param_budget ====
-- IEEE 1076-2008 14.6, 5.3.2.2 e), 9.4.3, 4.2.2.2: one subprogram called
-- with many distinct static widths (80 through a for-generate, plus
-- literals) and many distinct actual shapes (slices of one constant). A
-- tool that specializes the body per static actual, or per shape, may stop
-- after some budget of variants; the answer of every call must be the same
-- for every width on both sides of that budget, as the formal is not static
-- (9.4.3) and the call's elaboration (14.6) is defined by its actuals alone.
entity k4_param_budget is
end entity;

architecture a of k4_param_budget is

  -- number of '1' bits of an all-ones vector minus its width: 0 for any n
  function w(n : natural) return integer is
    variable v : bit_vector(n - 1 downto 0) := (others => '1');
    variable c : integer := 0;
  begin
    for i in v'range loop
      if v(i) = '1' then c := c + 1; end if;
    end loop;
    return c - n;
  end function;

  -- same through an unconstrained formal, whatever the slice
  function ws(a : bit_vector) return integer is
    alias b : bit_vector(1 to a'length) is a;
    variable c : integer := 0;
  begin
    for i in b'range loop
      if b(i) = '1' then c := c + 1; end if;
    end loop;
    return c - a'length;
  end function;

  constant ones : bit_vector(1 to 100) := (others => '1');
  signal   ok   : bit_vector(1 to 80) := (others => '0');
begin
  g : for i in 1 to 80 generate
    process
    begin
      assert w(i) = 0 severity failure;
      assert ws(ones(1 to i)) = 0 severity failure;
      assert ws(ones(101 - i to 100)) = 0 severity failure;
      ok(i) <= '1';
      wait;
    end process;
  end generate;

  process
  begin
    wait for 1 ns;
    assert w(1) = 0 and w(2) = 0 and w(17) = 0 and w(100) = 0 severity failure;
    assert ws(ones) = 0 severity failure;
    assert ok = (ok'range => '1') severity failure;
    report "PASS";
    wait;
  end process;
end architecture;


-- ==== k4_param_constrained_formal ====
-- IEEE 1076-2008 5.3.2.2 e) 1), 14.6, 4.2.2.2, 9.4.3: a formal declared
-- with a CONSTRAINED subtype keeps its own constraint; the actual only has to
-- match it in length (an implicit subtype conversion, 4.2.2.2 / 14.6).
-- Called as f(x(7 downto 4)) for a : bit_vector(1 to 4), a'left = 1,
-- a'right = 4, a'ascending is true and a(1) is the actual's LEFT element
-- x(7). Only an unconstrained formal takes the index range of its actual
-- (5.3.2.2 e) 3)). The result of cp is an unconstrained array whose length
-- derives from a (r : bit_vector(a'left to a'right)), so its shape proof
-- must also use the formal's own range: 1 to 4.
entity k4_param_constrained_formal is
end entity;

architecture a of k4_param_constrained_formal is
  function fl(a : bit_vector(1 to 4)) return integer is
  begin
    return a'left;
  end function;
  function fr(a : bit_vector(1 to 4)) return integer is
  begin
    return a'right;
  end function;
  function fa(a : bit_vector(1 to 4)) return boolean is
  begin
    return a'ascending;
  end function;
  function fe(a : bit_vector(1 to 4)) return bit is
  begin
    return a(1);
  end function;
  function cp(a : bit_vector(1 to 4)) return bit_vector is
    variable r : bit_vector(a'left to a'right) := a;
  begin
    return r;
  end function;

  constant x : bit_vector(7 downto 0) := "10100101";
begin
  process
    variable t : bit_vector(1 to 4);
  begin
    -- x(7 downto 4) = "1010": x(7)='1', x(6)='0', x(5)='1', x(4)='0'
    assert fl(x(7 downto 4)) = 1 report "a'left" severity failure;
    assert fr(x(7 downto 4)) = 4 report "a'right" severity failure;
    assert fa(x(7 downto 4)) report "a'ascending" severity failure;
    assert fe(x(7 downto 4)) = '1' report "a(1)" severity failure;
    assert fe(x(3 downto 0)) = '0' report "a(1) low" severity failure;
    -- result shape: the length derives from a, the bounds from a's own range
    assert cp(x(7 downto 4))'left = 1 report "cp left" severity failure;
    assert cp(x(7 downto 4))'right = 4 report "cp right" severity failure;
    assert cp(x(7 downto 4))'length = 4 report "cp length" severity failure;
    assert cp(x(7 downto 4))(1) = '1' report "cp(1)" severity failure;
    assert cp(x(7 downto 4))(2) = '0' report "cp(2)" severity failure;
    t := cp(x(7 downto 4));
    assert t = "1010" report "cp value" severity failure;
    assert cp(x(7 downto 4)) = "1010" report "cp compare" severity failure;
    report "PASS";
    wait;
  end process;
end architecture;


-- ==== k4_param_nested ====
-- IEEE 1076-2008 14.6, 5.3.2.2 e), 9.4.3, 4.2.2.2: a subprogram nested in
-- another sees the formals of the enclosing subprogram call that is
-- elaborating it (14.6): the scalar formal by value (4.2.2.2), the
-- unconstrained formal with the index range of that call's actual
-- (5.3.2.2 e) 3)). The formals are not static (9.4.3); two calls of the
-- parent with different actuals must give different results from the same
-- nested subprogram text.
entity k4_param_nested is
end entity;

architecture a of k4_param_nested is

  function outer(n : integer; a : bit_vector) return integer is
    subtype t is integer range 0 to n - 1;

    function inner(k : integer) return integer is
      variable v : bit_vector(n - 1 downto 0);
      variable w : bit_vector(a'range);
    begin
      return k + v'length * 100 + w'left * 10 + a'length * 1000 + t'high * 10000;
    end function;

    procedure bump(x : inout integer) is
      variable w : bit_vector(1 to a'length);
    begin
      x := x + n * 10 + w'length + a'right;
    end procedure;

    variable acc : integer := 0;
  begin
    bump(acc);
    return inner(acc) ;
  end function;

  signal s : bit_vector(5 downto 3) := "101";
  signal u : bit_vector(2 to 6) := "01010";
begin
  process
  begin
    -- n=4, a=s (5 downto 3): bump: 0 + 40 + 3 + 3 = 46
    --   inner(46) = 46 + 4*100 + 5*10 + 3*1000 + 3*10000
    assert outer(4, s) = 46 + 400 + 50 + 3000 + 30000 severity failure;
    -- n=2, a=u (2 to 6): bump: 0 + 20 + 5 + 6 = 31
    --   inner(31) = 31 + 2*100 + 2*10 + 5*1000 + 1*10000
    assert outer(2, u) = 31 + 200 + 20 + 5000 + 10000 severity failure;
    assert outer(4, s) = 46 + 400 + 50 + 3000 + 30000 severity failure;
    -- n=3, a=s(4 downto 3): bump: 30 + 2 + 3 = 35
    --   inner(35) = 35 + 300 + 40 + 2000 + 20000
    assert outer(3, s(4 downto 3)) = 35 + 300 + 40 + 2000 + 20000 severity failure;
    report "PASS";
    wait;
  end process;
end architecture;


-- ==== k4_param_open_rows_runtime_shape ====
-- K4 past the parameter-unit budget: a function returning an array of
-- unconstrained arrays from an aggregate whose row has an index range
-- known only at run time (IEEE 1076-2008 9.3.3.3, 5.3.2.2: the element
-- subtype is the row's), ascending and descending rows.
entity k4_param_open_rows_runtime_shape is end entity;
architecture test of k4_param_open_rows_runtime_shape is
    type MemBlockType is array (integer range <>) of integer_vector;
    function RowD(w : integer) return integer_vector is
        variable r : integer_vector(w - 1 downto 0);
    begin
        for i in r'range loop r(i) := 10 * i + 1; end loop;
        return r;
    end function;
    function RowA(w : integer) return integer_vector is
        variable r : integer_vector(0 to w - 1);
    begin
        for i in r'range loop r(i) := 10 * i + 2; end loop;
        return r;
    end function;
    function BlockD(n, w : integer) return MemBlockType is
        constant row : integer_vector(w - 1 downto 0) := RowD(w);
    begin
        return MemBlockType'(n - 1 downto 0 => row);
    end function;
    function BlockA(n, w : integer) return MemBlockType is
        constant row : integer_vector(0 to w - 1) := RowA(w);
    begin
        return MemBlockType'(0 to n - 1 => row);
    end function;
    signal d : MemBlockType(1 to 4)(1 to 3) := BlockD(4, 3);
    signal a : MemBlockType(1 to 4)(1 to 3) := BlockA(4, 3);
begin
    process
    begin
        for i in 1 to 4 loop
            -- BlockD rows are (2 downto 0) = 21,11,1 left to right
            assert d(i)(1) = 21 and d(i)(2) = 11 and d(i)(3) = 1
                report "d row " & integer'image(i) & " = " & integer'image(d(i)(1)) & "," & integer'image(d(i)(2)) & "," & integer'image(d(i)(3)) severity error;
            assert a(i)(1) = 2 and a(i)(2) = 12 and a(i)(3) = 22
                report "a row " & integer'image(i) & " = " & integer'image(a(i)(1)) & "," & integer'image(a(i)(2)) & "," & integer'image(a(i)(3)) severity error;
        end loop;
        report "PASS";
        wait;
    end process;
end architecture;


-- ==== k4_param_proof ====
-- IEEE 1076-2008 5.3.2.2 e), 14.6, 9.4.3, 4.2.2.2, 9.3.4: the result of a
-- function whose return subtype is unconstrained has the shape that its
-- body computes from this call's actuals (the unconstrained formal takes the
-- actual's index range, 5.3.2.2 e) 3)). That shape decides the length of a
-- constrained target, the choice of an index into the result, a 'length or
-- 'range of the call, and a subtype bound written from the call. Formals
-- are not static (9.4.3), so each call is judged on its own actuals.
entity k4_param_proof is
end entity;

architecture a of k4_param_proof is
  -- result twice as long as the argument, indexed from 1
  function dbl(a : bit_vector) return bit_vector is
    variable r : bit_vector(1 to 2 * a'length);
    variable j : integer := 1;
  begin
    for i in a'range loop
      r(j) := a(i);
      r(j + 1) := a(i);
      j := j + 2;
    end loop;
    return r;
  end function;

  -- result keeps the argument's range
  function same(a : bit_vector) return bit_vector is
    variable r : bit_vector(a'range) := a;
  begin
    return r;
  end function;

  -- result length from a static integer actual
  function pad(n : natural) return bit_vector is
    variable r : bit_vector(1 to n) := (others => '1');
  begin
    return r;
  end function;

  constant c4   : bit_vector(7 downto 4) := "1001";
  constant c2   : bit_vector(0 to 1) := "10";
  constant d4   : bit_vector(1 to dbl(c4)'length) := dbl(c4);
  subtype s_dbl is bit_vector(1 to dbl(c2)'length);
  constant d2   : s_dbl := dbl(c2);
begin
  process
    variable t8 : bit_vector(1 to 8);
    variable t4 : bit_vector(1 to 4);
    variable v  : bit_vector(1 to pad(5)'length);
  begin
    assert d4'length = 8 severity failure;
    assert d4 = "11000011" severity failure;
    assert d2'length = 4 and d2 = "1100" severity failure;
    t8 := dbl(c4);
    assert t8 = "11000011" severity failure;
    t4 := dbl(c2);
    assert t4 = "1100" severity failure;
    -- indexing the result
    assert dbl(c4)(1) = '1' severity failure;
    assert dbl(c4)(3) = '0' severity failure;
    assert dbl(c4)(8) = '1' severity failure;
    assert dbl(c2)(2) = '1' and dbl(c2)(3) = '0' severity failure;
    assert dbl(c4)'length = 8 and dbl(c4)'left = 1 and dbl(c4)'right = 8 severity failure;
    -- result that keeps the argument's range, and a slice of the argument
    assert same(c4)'left = 7 and same(c4)'right = 4 severity failure;
    assert same(c4(6 downto 5))'left = 6 and same(c4(6 downto 5))'length = 2 severity failure;
    assert same(c4(6 downto 5))(5) = '0' severity failure;
    assert dbl(c4(6 downto 5)) = "0000" severity failure;
    assert dbl(same(c4(7 downto 6)))(2) = '1' severity failure;
    -- static integer actual decides the result length
    assert v'length = 5 severity failure;
    assert pad(3)'length = 3 and pad(7)'length = 7 severity failure;
    assert pad(0)'length = 0 severity failure;
    for i in 1 to 6 loop
      assert pad(i)'length = i severity failure;
    end loop;
    report "PASS";
    wait;
  end process;
end architecture;


-- ==== k4_param_record_runtime_shape ====
-- IEEE 1076-2008 5.3.3, 5.3.2.2 e) 3), 4.2.2.2, 6.4.2.3, 14.4.2.5, 14.6,
-- 10.6.2.1: a record formal whose element type is an unconstrained array
-- takes that element's index range from its actual, in every mode, whether
-- the actual's range is static or known only when the call runs; a record
-- object declared with a non-static element constraint
-- (`variable x : rec(f(n downto 1))`) has that range when its declaration
-- is elaborated. 'LENGTH, 'LEFT, 'RIGHT, 'RANGE and indexing of the element
-- see the range of this call or this elaboration; an out or inout formal is
-- copied back to its actual.
package k4_param_record_runtime_shape_pkg is
  type rec is record
    f : bit_vector;
    g : integer;
  end record;
  -- 1000 * length + 100 * left + 10 * right + ones in f + g
  function info(r : rec) return integer;
end package;

package body k4_param_record_runtime_shape_pkg is
  function info(r : rec) return integer is
    variable c : integer := 0;
  begin
    for i in r.f'range loop
      if r.f(i) = '1' then c := c + 1; end if;
    end loop;
    return r.f'length * 1000 + r.f'left * 100 + r.f'right * 10 + c + r.g;
  end function;
end package body;

use work.k4_param_record_runtime_shape_pkg.all;

entity k4_param_record_runtime_shape is
end entity;

architecture a of k4_param_record_runtime_shape is

  -- a constant-class formal
  function cinfo(constant r : rec) return integer is
  begin
    return r.f'length * 100 + r.f'left * 10 + r.f'right;
  end function;

  -- the formal's element range constrains a local subtype and a local
  -- record's element (14.6); y.f takes r.f's elements, keeping 1 to n
  function lefts(r : rec) return integer is
    subtype t is bit_vector(r.f'range);
    variable v : t;
    variable y : rec(f(1 to r.f'length));
    variable first : integer := 0;
  begin
    y.f := r.f;
    if y.f(1) = '1' then first := 1; end if;
    return v'length * 1000 + v'left * 100 + y.f'right * 10 + first;
  end function;

  -- inout: the leftmost element set, g increased by the length
  procedure bump(variable r : inout rec) is
  begin
    r.f(r.f'left) := '1';
    r.g := r.g + r.f'length;
  end procedure;

  -- out: every element b, g the length
  procedure fill(variable r : out rec; b : bit) is
  begin
    for i in r.f'range loop
      r.f(i) := b;
    end loop;
    r.g := r.f'length;
  end procedure;

  -- a record local of non-static element range n downto 1, passed to
  -- in and inout formals
  function mk(n : integer) return integer is
    variable x : rec(f(n downto 1));
  begin
    x.g := 1;
    bump(x);
    return info(x);
  end function;

  -- an out formal given a record local of non-static range
  function mkfill(n : integer) return integer is
    variable x : rec(f(1 to n));
  begin
    fill(x, '1');
    return info(x) * 10 + cinfo(x) mod 10;
  end function;

  -- a constant and a variable of non-static element range given aggregate
  -- values, whose (others => e) takes the element's own range (9.3.3.3),
  -- then a whole record assigned: x.f keeps n downto 1 and takes c.f's
  -- elements (10.6.2.1)
  function agg(n : integer) return integer is
    constant c : rec(f(1 to n)) := (f => (others => '1'), g => 5);
    variable x : rec(f(n downto 1)) := (f => (others => '0'), g => 0);
    variable before : integer;
  begin
    before := info(x);
    x := (f => (others => '1'), g => 1);
    assert info(x) = n * 1000 + n * 100 + 10 + n + 1 severity failure;
    x := c;
    return (info(x) * 10 + info(c) mod 10) * 10 + before mod 10;
  end function;

  subtype rec4 is rec(f(1 to 4));
  subtype rec3 is rec(f(5 downto 3));
  signal n : integer := 4;
begin
  process
    variable r4 : rec4 := (f => "1010", g => 7);
    variable r3 : rec3 := (f => "110", g => 2);
    variable m : integer;
  begin
    wait for 1 ns;
    m := n;  -- 4, known only at run time

    -- in, static actuals
    assert info(r4) = 4 * 1000 + 1 * 100 + 4 * 10 + 2 + 7 severity failure;
    assert info(r3) = 3 * 1000 + 5 * 100 + 3 * 10 + 2 + 2 severity failure;
    -- in, an aggregate of static and of run-time element range
    assert info((f => (1 to 4 => '1'), g => 2)) = 4146 severity failure;
    assert info((f => (1 to m => '1'), g => 2)) = 4146 severity failure;
    -- (2 to m: a named aggregate's direction is its index subtype's,
    -- NATURAL's, 9.3.3.3)
    assert info((f => (2 to m => '1'), g => 0)) = 3000 + 200 + 40 + 3
      severity failure;
    -- constant class
    assert cinfo(r4) = 414 severity failure;
    assert cinfo(r3) = 353 severity failure;
    -- local subtypes from the formal's element range
    assert lefts(r4) = 4141 severity failure;
    assert lefts(r3) = 3531 severity failure;
    -- record locals of run-time and static element range
    -- (n downto 1, all '0'; bump sets f(n) and g = 1 + n)
    assert mk(m) = 4 * 1000 + 4 * 100 + 1 * 10 + 1 + 5 severity failure;
    assert mk(4) = 4416 severity failure;
    assert mk(3) = 3 * 1000 + 3 * 100 + 1 * 10 + 1 + 4 severity failure;
    assert mk(m - 1) = 3315 severity failure;
    -- (1 to n, all '1', g = n); cinfo's last digit is f'right = n
    assert mkfill(m) = (4000 + 100 + 40 + 4 + 4) * 10 + 4 severity failure;
    assert mkfill(2) = (2000 + 100 + 20 + 2 + 2) * 10 + 2 severity failure;
    -- record objects given aggregate and record values
    -- (x: 4 downto 1, all '1', g = 5; c: 1 to 4, all '1', g = 5;
    -- before: all '0', g = 0)
    assert agg(m) = ((4000 + 400 + 10 + 4 + 5) * 10 + 9) * 10 + 0
      severity failure;
    assert agg(2) = ((2000 + 200 + 10 + 2 + 5) * 10 + 7) * 10 + 0
      severity failure;
    -- inout and out with static actuals
    bump(r4);
    assert r4.g = 11 and r4.f = "1010" severity failure;
    bump(r3);
    assert r3.g = 5 and r3.f = "110" severity failure;
    fill(r4, '0');
    assert r4.g = 4 and r4.f = "0000" severity failure;
    fill(r3, '1');
    assert info(r3) = 3000 + 500 + 30 + 3 + 3 severity failure;

    report "PASS";
    wait;
  end process;
end architecture;


-- ==== k4_param_runtime_shape ====
-- IEEE 1076-2008 5.3.2.2 e), 14.6, 9.4.3, 4.2.2.2, 6.6.2, 4.2.1, 8.4: the
-- index range of an unconstrained formal, and the value of a scalar formal,
-- are those of the call being elaborated (14.6), whether or not the actual
-- is static. Each subprogram is called with actuals whose shape or value is
-- known only when the call runs (a slice with a variable bound, a variable)
-- and with static ones; both must give the same answer. Covered: aliases
-- of the formal whose subtype indications give its own range or a new one
-- (6.6.2), a STRING formal's own bounds, an element of a result whose
-- bounds are those of the value returned (4.2.1, 8.4), the bounds of a
-- scalar subtype computed from a formal (16.2.2), and a nested subprogram
-- reading its parent's formals by up-level reference.
entity k4_param_runtime_shape is
end entity;

architecture a of k4_param_runtime_shape is

  -- ones in a, as 100s; b'right and b'left of an alias re-indexed from 1
  function ws(a : bit_vector) return integer is
    alias b : bit_vector(1 to a'length) is a;
    variable c : integer := 0;
  begin
    for i in b'range loop
      if b(i) = '1' then c := c + 1; end if;
    end loop;
    return c * 100 + b'right * 10 + b'left;
  end function;

  -- an alias keeping a's range, and one re-indexed downwards to 0
  function aliased(a : bit_vector) return integer is
    alias b : bit_vector(a'range) is a;
    alias c : bit_vector(a'length - 1 downto 0) is a;
    variable r : integer := 0;
  begin
    if b(a'left) = '1' then r := r + 1; end if;
    if c(0) = '1' then r := r + 10; end if;
    return r * 1000 + b'left * 10 + c'left;
  end function;

  -- a STRING formal has its actual's bounds, not 1 to its length
  function sl(s : string) return integer is
  begin
    return s'left * 100 + s'length * 10
      + character'pos(s(s'left)) - character'pos('0');
  end function;

  -- result twice as long as the argument, indexed from 1
  function dbl(a : bit_vector) return bit_vector is
    variable r : bit_vector(1 to 2 * a'length);
    variable j : integer := 1;
  begin
    for i in a'range loop
      r(j) := a(i);
      r(j + 1) := a(i);
      j := j + 2;
    end loop;
    return r;
  end function;

  -- scalar subtypes whose bounds come from the formal
  function th(n : integer) return integer is
    subtype t is integer range 0 to n - 1;
    subtype u is integer range n downto 2;
  begin
    return t'high * 100 + u'low * 10 + u'left;
  end function;

  -- a nested function reads its parent's formals and subtype
  function outer(n : integer; a : bit_vector) return integer is
    subtype t is integer range 0 to n - 1;
    function inner(k : integer) return integer is
      variable w : bit_vector(a'range);
    begin
      return k + w'left * 10 + a'length * 1000 + t'high * 10000;
    end function;
  begin
    return inner(n);
  end function;

  constant ones : bit_vector(1 to 10) := "1111011111";
  constant c8   : bit_vector(7 downto 0) := "10010110";
  constant str  : string(1 to 9) := "123456789";
  signal   s    : bit_vector(5 downto 3) := "101";
begin
  process
    variable k : integer := 3;
    variable m : integer := 5;
    variable j : integer := 4;
  begin
    -- ones(3 to 6) = "1101": 3 ones, b is 1 to 4
    assert ws(ones(k to 6)) = 341 report "ws run-time" severity failure;
    assert ws(ones(3 to 6)) = 341 report "ws static" severity failure;
    -- ones(4 to 9) = "101111": 5 ones, b is 1 to 6
    k := 4;
    assert ws(ones(k to 9)) = 561 report "ws run-time 2" severity failure;
    assert ws(ones(4 to 9)) = 561 report "ws static 2" severity failure;

    -- c8(6 downto 2) = "00101": b(6) = '0', c(0) = a(2) = '1', c'left 4
    k := 6;
    assert aliased(c8(k downto 2)) = 10064 report "aliased run-time"
      severity failure;
    assert aliased(c8(6 downto 2)) = 10064 report "aliased static"
      severity failure;

    -- str(3 to 5) = "345"
    k := 3;
    assert sl(str(k to 5)) = 333 report "sl run-time" severity failure;
    assert sl(str(3 to 5)) = 333 report "sl static" severity failure;

    -- c8(7 downto 5) = "100": dbl = "110000"
    assert dbl(c8(m + 2 downto 5))'length = 6 report "dbl length run-time"
      severity failure;
    assert dbl(c8(m + 2 downto 5))(1) = '1' report "dbl(1) run-time"
      severity failure;
    assert dbl(c8(m + 2 downto 5))(3) = '0' report "dbl(3) run-time"
      severity failure;
    assert dbl(c8(7 downto 5))(2) = '1' report "dbl(2) static"
      severity failure;
    assert dbl(c8(7 downto 5))(6) = '0' report "dbl(6) static"
      severity failure;

    -- t is 0 to 4, u is 5 downto 2
    assert th(m) = 425 report "th run-time" severity failure;
    assert th(5) = 425 report "th static" severity failure;

    -- a = s(4 downto 3): length 2, w'left 4; t'high 2; inner(3)
    assert outer(3, s(j downto 3)) = 22043 report "outer run-time"
      severity failure;
    assert outer(3, s(4 downto 3)) = 22043 report "outer static"
      severity failure;
    report "PASS";
    wait;
  end process;
end architecture;


-- ==== k4_param_shape ====
-- IEEE 1076-2008 5.3.2.2 e), 14.6, 9.4.3, 4.2.2.2: an interface object whose
-- subtype is unconstrained takes its index range (and the element
-- constraints of a record's elements) from the actual (5.3.2.2 e) 3)), and
-- the subprogram body's declarative part, elaborated at the call (14.6),
-- sees that shape through 'range, 'length, 'left and an alias of the
-- formal. The shape is not static (9.4.3); it is the shape of this call.
-- A package spec and body declare the same profile; each call still has its
-- own shape. A record formal passes by copy or by reference (4.2.2.2).
package k4_param_shape_pkg is
  type rec is record
    f : bit_vector;
    g : integer;
  end record;
  function span(a : bit_vector) return integer;
  function lefts(r : rec) return integer;
  function lefts3(r : rec) return integer;
end package;

package body k4_param_shape_pkg is
  function span(a : bit_vector) return integer is
    subtype t is integer range a'range;
    variable v : bit_vector(a'range);
  begin
    return v'length * 100 + a'left * 10 + t'right;
  end function;

  function lefts(r : rec) return integer is
    subtype t is bit_vector(r.f'range);
    variable v : t;
  begin
    return v'length * 100 + r.f'left * 10 + r.g;
  end function;

  function lefts3(r : rec) return integer is
    subtype t is bit_vector(r.f'range);
    variable v : t;
  begin
    return v'length * 100 + r.f'left * 10 + r.g;
  end function;
end package body;

use work.k4_param_shape_pkg.all;

entity k4_param_shape is
end entity;

architecture a of k4_param_shape is

  function ranges(a : bit_vector) return integer is
    variable v : bit_vector(a'range) := a;
    variable w : bit_vector(1 to a'length) := a;
  begin
    -- v keeps a's range, w is re-indexed from 1
    return a'length * 1000 + v'left * 100 + w'left * 10 + w'right;
  end function;

  function aliased(a : bit_vector) return integer is
    alias b : bit_vector(a'range) is a;
    alias c : bit_vector(1 to a'length) is a;
    variable r : integer := 0;
  begin
    if b(a'left) = '1' then r := r + 1; end if;
    if c(1) = '1' then r := r + 10; end if;
    if c(a'length) = '1' then r := r + 100; end if;
    return r * 1000 + b'left * 10 + c'right;
  end function;

  signal s_down : bit_vector(7 downto 4) := "1010";
  signal s_up   : bit_vector(3 to 6) := "0101";
  constant k    : bit_vector(0 to 2) := "011";

  subtype rec4 is rec(f(1 to 4));
  subtype rec3 is rec(f(5 downto 3));
begin
  process
    variable r4 : rec4 := (f => "1010", g => 7);
  begin
    assert lefts(r4) = 417 severity failure;
    assert lefts(r4) = 4 * 100 + 1 * 10 + 7 severity failure;
    wait;
  end process;

  -- A second function with the same body for the second record subtype:
  -- Vivado xsim 2025.2.1 reuses the element shape of one call of lefts for
  -- another call with a different element constraint (found writing this
  -- fixture), so each function sees one record subtype.
  process
    variable r3 : rec3 := (f => "110", g => 2);
  begin
    assert lefts3(r3) = 3 * 100 + 5 * 10 + 2 severity failure;
    assert lefts3(r3) = 352 severity failure;
    wait;
  end process;

  process
  begin
    assert span(s_down) = 474 severity failure;
    assert span(s_up) = 436 severity failure;
    assert span(k) = 302 severity failure;
    assert span(s_down(6 downto 5)) = 265 severity failure;
    assert span(s_down) = 474 severity failure;

    assert ranges(s_down) = 4714 severity failure;
    assert ranges(s_up) = 4314 severity failure;
    assert ranges(k) = 3013 severity failure;
    assert ranges(s_down) = 4714 severity failure;

    -- s_down = "1010": b(7)='1', c(1)='1', c(4)='0'; b'left=7, c'right=4
    assert aliased(s_down) = 11 * 1000 + 70 + 4 severity failure;
    -- s_up = "0101": b(3)='0', c(1)='0', c(4)='1'; b'left=3, c'right=4
    assert aliased(s_up) = 100 * 1000 + 30 + 4 severity failure;
    assert aliased(k) = 100 * 1000 + 0 + 3 severity failure;

    wait for 1 ns;
    report "PASS";
    wait;
  end process;
end architecture;


-- ==== k4_param_static_value ====
-- IEEE 1076-2008 14.6 b), 5.3.2.2, 9.4.3, 4.2.2.2: the declarative part of a
-- subprogram body is elaborated at each call (14.6), so a scalar formal
-- (passed by copy, 4.2.2.2) may bound a local subtype and a loop range even
-- though the formal is never a static expression (9.4.3: it denotes a
-- dynamically elaborated entity). Whichever way a tool folds the actual
-- into the body, every call must see its own value. Checked for a function
-- and for a procedure, with direct recursion whose static actual changes at
-- each level.
entity k4_param_static_value is
end entity;

architecture a of k4_param_static_value is

  function fsum(n : integer) return integer is
    subtype t is integer range 0 to n - 1;
    variable r : bit_vector(n - 1 downto 0) := (others => '1');
    variable s : integer := 0;
  begin
    for i in 0 to n - 1 loop
      s := s + i;
    end loop;
    return s * 1000 + r'length * 10 + t'high;
  end function;

  procedure psum(n : in integer; res : out integer) is
    subtype t is integer range 0 to n - 1;
    variable r : bit_vector(n - 1 downto 0) := (others => '1');
    variable s : integer := 0;
  begin
    for i in 0 to n - 1 loop
      s := s + i;
    end loop;
    res := s * 1000 + r'length * 10 + t'high;
  end procedure;

  -- direct recursion, the static actual changes at each level
  function rec(n : integer) return integer is
    variable v : bit_vector(n - 1 downto 0);
  begin
    if n <= 0 then
      return 0;
    end if;
    return v'length + rec(n - 1);
  end function;

  procedure prec(n : in integer; res : out integer) is
    variable v : bit_vector(n - 1 downto 0);
    variable sub : integer;
  begin
    if n <= 0 then
      res := 0;
    else
      prec(n - 1, sub);
      res := v'length + sub;
    end if;
  end procedure;

begin
  process
    variable r : integer;
  begin
    assert fsum(4) = 6043 severity failure;
    assert fsum(5) = 10054 severity failure;
    assert fsum(1) = 10 severity failure;
    assert fsum(4) = 6043 severity failure;
    psum(4, r);
    assert r = 6043 severity failure;
    psum(5, r);
    assert r = 10054 severity failure;
    psum(4, r);
    assert r = 6043 severity failure;
    assert rec(5) = 15 severity failure;
    assert rec(3) = 6 severity failure;
    assert rec(0) = 0 severity failure;
    prec(5, r);
    assert r = 15 severity failure;
    prec(3, r);
    assert r = 6 severity failure;
    report "PASS";
    wait;
  end process;
end architecture;
