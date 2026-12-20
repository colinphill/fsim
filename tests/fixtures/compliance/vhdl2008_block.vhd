-- fsim: top=be1_vhdl_protected_objects_per_instance(a) top=be_f_be15_named_call_actuals(t) top=m40_binding_formal_type_conversion(t) top=bf_vhdl_bit_short_circuit_and_null_index_write(sim) top=d8_bit_vector_string_aliases(test) top=q10_cfg top=be_r5_vhdl_block_element_formal_inout_chain(a) top=d8_block_configuration_local_generic(t) top=k3_block_interface_package(rtl) top=k4_block_generics(a) top=m45_block_port_inout_indexed_parts(t) top=vhdl_block_generic_map_actual_fold_20261127(sim) top=vhdl_block_nested_record_input_constraints_batch59(test) top=vhdl_block_port_part_actuals(test) top=m40_bodiless_string_result_attributes(test) top=bf_vhdl_boolean_nand_nor_short_circuit(sim) top=m39_boolean_vector_reduction_condition(test) top=boolean_array_procedure_profile(rtl) top=k4_box_default_local_hides_use(a) top=bf_vhdl_call_result_enumeration_bound_image(sim) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- Topic file: 20 self-checking designs, each run as its own top (run_compliance.cmake).

-- ==== be1_vhdl_protected_objects_per_instance ====
-- IEEE 1076-2019 6.4.2.4, 14.4.2.1, 14.5.3: every elaborated instance and
-- every iteration of a loop generate has its own protected objects (shared
-- variables, process variables, variable ports' actuals): objects are never
-- shared across occurrences that declare them through one declaration.
package be1_counter_pkg is
  type counter is protected
    procedure add(n : integer);
    impure function value return integer;
  end protected counter;
end package be1_counter_pkg;

package body be1_counter_pkg is
  type counter is protected body
    variable total : integer := 0;
    procedure add(n : integer) is
    begin
      total := total + n;
    end procedure add;
    impure function value return integer is
    begin
      return total;
    end function value;
  end protected body counter;
end package body be1_counter_pkg;

library work;
use work.be1_counter_pkg.all;
entity be1_protected_user is
  generic (step : integer);
  port (done : out integer);
end entity be1_protected_user;

architecture a of be1_protected_user is
  shared variable shared_count : counter;
begin
  -- The process variable and the shared variable of this instance only.
  process
    variable local_count : counter;
  begin
    for k in 1 to 3 loop
      local_count.add(step);
      shared_count.add(step * 10);
      wait for 1 ns;
    end loop;
    done <= local_count.value * 1000 + shared_count.value;
    wait;
  end process;

  -- One object of each kind per iteration.
  g : for i in 1 to 2 generate
    shared variable iteration_count : counter;
  begin
    process
      variable iteration_local : counter;
    begin
      iteration_local.add(step + i);
      iteration_count.add(step * i);
      wait for 5 ns;
      assert iteration_local.value = step + i
        report "FAIL: generate process object shared, step "
          & integer'image(step) & " i " & integer'image(i)
          & " value " & integer'image(iteration_local.value)
        severity failure;
      assert iteration_count.value = step * i
        report "FAIL: generate shared object shared, step "
          & integer'image(step) & " i " & integer'image(i)
          & " value " & integer'image(iteration_count.value)
        severity failure;
      wait;
    end process;
  end generate g;
end architecture a;

library work;
use work.be1_counter_pkg.all;
entity be1_vhdl_protected_objects_per_instance is
end entity be1_vhdl_protected_objects_per_instance;

architecture a of be1_vhdl_protected_objects_per_instance is
  signal done1, done2, done3 : integer := 0;
begin
  u1 : entity work.be1_protected_user generic map (step => 1)
    port map (done => done1);
  u2 : entity work.be1_protected_user generic map (step => 2)
    port map (done => done2);
  gen : for j in 3 to 3 generate
    u3 : entity work.be1_protected_user generic map (step => j)
      port map (done => done3);
  end generate gen;

  process
  begin
    wait for 20 ns;
    -- Each instance: 3 adds of step locally, 3 of step*10 shared.
    if done1 = 3 * 1000 + 30 and done2 = 6 * 1000 + 60
      and done3 = 9 * 1000 + 90 then
      report "PASS";
    else
      report "FAIL: " & integer'image(done1) & " " & integer'image(done2)
        & " " & integer'image(done3) severity failure;
    end if;
    wait;
  end process;
end architecture a;


-- ==== be_f_be15_named_call_actuals ====
-- IEEE 1076-2008 6.5.7.1, 4.2.2.1: a named association binds its actual to
-- the formal it names, in any order. Found F-BE-15: a call whose actuals
-- were static (literals, constants) folded at elaboration with its actuals
-- bound by position, so h(y => 1, a => 2) gave 12 instead of 21, silently.
-- Covers literal, variable and signal actuals, constants, concurrent
-- assignments, package, architecture and process functions, mixed
-- positional/named association, defaults and an extended formal.
-- Vivado xsim 2025.2.1 passes.
package be_f_be15_p is
  function hp(a : integer; y : integer) return integer;
end package;
package body be_f_be15_p is
  function hp(a : integer; y : integer) return integer is
  begin
    return a * 10 + y;
  end function;
end package body;

use work.be_f_be15_p.all;
entity be_f_be15_named_call_actuals is
end entity;

architecture t of be_f_be15_named_call_actuals is
  function h(a : integer; y : integer) return integer is
  begin
    return a * 10 + y;
  end function;
  function hv(a : integer; y : integer) return integer is
    variable r : integer;
  begin
    r := a * 10 + y;
    return r;
  end function;
  function hd(a : integer; y : integer := 7) return integer is
  begin
    return a * 10 + y;
  end function;
  function \Lf.q\(\A.x\ : integer; y : integer) return integer is
  begin
    return \A.x\ * 10 + y;
  end function;
  constant c : integer := h(y => 1, a => 2);
  signal s : integer := 0;
  signal one : integer := 1;
  signal two : integer := 2;
begin
  s <= h(y => 1, a => 2);
  process
    function hl(a : integer; y : integer) return integer is
    begin
      return a - y;
    end function;
    variable o, w : integer;
  begin
    o := 1;
    w := 2;
    wait for 1 ns;
    assert c = 21 report "FAIL: constant" severity failure;
    assert s = 21 report "FAIL: concurrent assignment" severity failure;
    assert h(y => 1, a => 2) = 21 report "FAIL: literals" severity failure;
    assert h(y => o, a => w) = 21 report "FAIL: variables" severity failure;
    assert h(y => one, a => two) = 21 report "FAIL: signals" severity failure;
    assert hv(y => 1, a => 2) = 21 report "FAIL: variable body" severity failure;
    assert hp(y => 1, a => 2) = 21 report "FAIL: package function" severity failure;
    assert hl(y => 1, a => 2) = 1 report "FAIL: process function" severity failure;
    assert hd(a => 2) = 27 report "FAIL: default" severity failure;
    assert hd(y => 3, a => 2) = 23 report "FAIL: default given" severity failure;
    assert h(2, y => 1) = 21 report "FAIL: mixed" severity failure;
    assert \Lf.q\(y => 1, \A.x\ => 2) = 21 report "FAIL: extended formal" severity failure;
    report "PASS";
    wait;
  end process;
end architecture;


-- ==== m40_binding_formal_type_conversion ====
-- A type conversion in the formal part of a binding indication's port map
-- (IEEE 1076-2008 6.5.7.1, 7.3.2.1): `level(i) => q` converts the entity's
-- output port i to the integer type of the component's local port q, and
-- `bit(s) => d` is a closely related conversion of a port of the same
-- type (9.3.6); the actual part's conversion `r => bit(c)` converts the
-- local port the entity port reads. The ports drive the actuals through
-- the conversions (14.5.4).
package m40_bfc_pkg is
  type level is range -100 to 100;
end package;

entity m40_bfc_ent is
  port (r : in bit; s : out bit; i : out integer := 0);
end entity;

architecture e of m40_bfc_ent is
begin
  s <= not r;
  i <= 7 when r = '1' else -3;
end architecture;

entity m40_binding_formal_type_conversion is
end entity;

use work.m40_bfc_pkg.all;
architecture t of m40_binding_formal_type_conversion is
  component cmp is
    port (c : in bit; d : out bit; q : out level);
  end component;
  for u : cmp use entity work.m40_bfc_ent
    port map (r => bit(c), bit(s) => d, level(i) => q);
  signal sc, sd : bit;
  signal sq : level;
begin
  u : cmp port map (c => sc, d => sd, q => sq);
  process
    variable ok : boolean := true;
  begin
    sc <= '1';
    wait for 1 ns;
    if sd /= '0' or sq /= 7 then
      report "c=1: d=" & bit'image(sd) & " q=" & level'image(sq) severity warning;
      ok := false;
    end if;
    sc <= '0';
    wait for 1 ns;
    if sd /= '1' or sq /= -3 then
      report "c=0: d=" & bit'image(sd) & " q=" & level'image(sq) severity warning;
      ok := false;
    end if;
    if ok then
      report "PASS";
    end if;
    wait;
  end process;
end architecture;


-- ==== bf_vhdl_bit_short_circuit_and_null_index_write ====
-- AND, OR, NAND and NOR of BIT are short-circuit operations (IEEE
-- 1076-2008 9.2.2). An indexed assignment to an element of a formal whose
-- actual is a null array fails only when it executes (8.4, 14.7.4): a
-- design whose call never reaches it runs.
entity bf_vhdl_bit_short_circuit_and_null_index_write is end;
architecture sim of bf_vhdl_bit_short_circuit_and_null_index_write is
  type iarr is array (integer range <>) of integer;
  procedure write_first(w : inout iarr; vn : in integer) is
    alias aw : iarr(vn to vn + w'length - 1) is w;
  begin
    if w'length > 0 then
      aw(vn) := 5;
      w(w'left + 1) := 6;
    end if;
  end;
begin
  process
    variable calls : natural := 0;
    impure function counted(b : bit) return bit is
    begin
      calls := calls + 1;
      return b;
    end function;
    variable zero : bit := '0';
    variable one : bit := '1';
    variable r : bit;
    variable u : iarr(0 to 3) := (10, 11, 12, 13);
    variable z : iarr(1 to 0);
  begin
    r := zero and counted('1');
    assert r = '0' and calls = 0 report "0 and" severity failure;
    r := one or counted('0');
    assert r = '1' and calls = 0 report "1 or" severity failure;
    r := zero nand counted('1');
    assert r = '1' and calls = 0 report "0 nand" severity failure;
    r := one nor counted('0');
    assert r = '0' and calls = 0 report "1 nor" severity failure;
    r := one and counted('1');
    assert r = '1' and calls = 1 report "1 and" severity failure;
    r := zero nor counted('0');
    assert r = '1' and calls = 2 report "0 nor" severity failure;
    r := zero xor counted('1');
    assert r = '1' and calls = 3 report "xor" severity failure;
    write_first(u, 2);
    write_first(z, 7);
    assert u = (5, 6, 12, 13) report "write_first" severity failure;
    report "PASS";
    wait;
  end process;
end;


-- ==== d8_bit_vector_string_aliases ====
-- IEEE 1076-2008 5.3.2.4: STANDARD declares TO_BSTRING, TO_BINARY_STRING,
-- TO_OCTAL_STRING and TO_HEX_STRING as aliases for BIT_VECTOR.
entity d8_bit_vector_string_aliases is
end entity;

architecture test of d8_bit_vector_string_aliases is
begin
    p1 : process is
        constant v : bit_vector(7 downto 0) := x"A5";
    begin
        assert to_bstring(v) = "10100101" severity failure;
        assert to_binary_string(v) = "10100101" severity failure;
        assert to_octal_string(v) = "245" severity failure;
        assert to_hex_string(v) = "A5" severity failure;
        report "PASS";
        wait;
    end process;
end architecture;


-- ==== be_h6_q10_block_config ====
-- IEEE 1076-2008 15.4.3, 3.4.2: an extended identifier is one identifier
-- (it may contain '.', its case matters, it is distinct from every basic
-- identifier): a block configuration through extended labels. Gate BE H6 LRM-risk probe q10_block_config. Vivado xsim 2025.2.1 passes.
entity q10_leaf is generic (g : integer := 0); port (o : out integer); end entity;
architecture a of q10_leaf is begin o <= g; end architecture;
entity q10_block_config is end entity;
architecture t of q10_block_config is
  component c is generic (g : integer := 0); port (o : out integer); end component;
  signal s : integer := 0;
begin
  \G.1\ : for i in 1 to 1 generate
    U : c port map (o => s);
  end generate;
  process begin wait for 1 ns; if s = 8 then report "PASS"; else report "FAIL s=" & integer'image(s); end if; wait; end process;
end architecture;
configuration q10_cfg of q10_block_config is
  for t
    for \G.1\(1)
      for U : c use entity work.q10_leaf(a) generic map (g => 8); end for;
    end for;
  end for;
end configuration;


-- ==== be_r5_vhdl_block_element_formal_inout_chain ====
-- IEEE 1076-2008 14.7.3.2, 14.7.3.4, 6.5.7.1: a block OUT formal associated
-- element by element (`dout(1) => q1`) with inout ports whose actuals are
-- elements of a resolved vector: the drivers of dout are sources of q1, and
-- so of dq(1), in the same simulation cycle as those of the scalar formal
-- `rout => r`; at time 0 the driving value of q1 is the initial value of
-- dout's driver ('Z'), not q1's default ('U') (FMF s27kl0641 Behavior block,
-- gate BE R5). nvc 1.23.1 and Vivado xsim 2025.2.1 print PASS.
library ieee;
use ieee.std_logic_1164.all;
entity be_r5_block_chain_cell is
  port (q1, q0 : inout std_logic := 'U'; r : inout std_logic := 'U');
end entity;
architecture a of be_r5_block_chain_cell is
begin
  b : block
    port (dout : out std_ulogic_vector(1 downto 0) := (others => 'Z');
          rout : out std_ulogic := 'Z');
    port map (dout(1) => q1, dout(0) => q0, rout => r);
  begin
    process
    begin
      wait for 1 ns;
      dout <= "10"; rout <= '1';
      wait for 1 ns;
      dout <= "01"; rout <= '0';
      wait;
    end process;
  end block;
end architecture;

library ieee;
use ieee.std_logic_1164.all;
entity be_r5_vhdl_block_element_formal_inout_chain is
end entity;
architecture a of be_r5_vhdl_block_element_formal_inout_chain is
  signal dq : std_logic_vector(1 downto 0) := (others => 'Z');
  signal rw : std_logic := 'Z';
  signal wakes : natural := 0;
begin
  u : entity work.be_r5_block_chain_cell
    port map (q1 => dq(1), q0 => dq(0), r => rw);
  monitor : process (dq, rw)
    variable count : natural := 0;
  begin
    count := count + 1;
    wakes <= count;
    assert (dq = "ZZ" and rw = 'Z') or (dq = "10" and rw = '1')
      or (dq = "01" and rw = '0')
      report "FAIL dq=" & to_string(dq) & " rw=" & to_string(rw)
        & " at " & to_string(now) severity failure;
  end process;
  check : process
  begin
    wait for 3 ns;
    assert wakes = 3 report "FAIL wakes " & integer'image(wakes) severity failure;
    report "PASS";
    wait;
  end process;
end architecture;


-- ==== d8_block_configuration_local_generic ====
-- IEEE 1076-2008 7.3.2.2, 7.3.2.3: the actuals of a binding indication's
-- maps may name the local generics and ports of the component, also for a
-- configuration specification in a block's declarative part.
entity d8_bcl_bottom is
  generic (gb : integer);
  port (pb : in integer);
end entity;
architecture a of d8_bcl_bottom is
begin
  process
  begin
    wait for 1 ns;
    assert gb = 5 severity failure;
    assert pb = 7 severity failure;
    if gb = 5 and pb = 7 then
      report "PASS";
    end if;
    wait;
  end process;
end architecture;

entity d8_block_configuration_local_generic is end entity;
architecture t of d8_block_configuration_local_generic is
  component bc is
    generic (gc : integer);
    port (pc : in integer);
  end component;
  signal s : integer := 7;
begin
  b1 : block
    for l1 : bc use entity work.d8_bcl_bottom(a)
      generic map (gb => gc)
      port map (pb => pc);
  begin
    l1 : bc generic map (5) port map (s);
  end block;
end architecture;


-- ==== k3_block_interface_package ====
-- IEEE 1076-2008 6.5.5, 6.5.7.2, 11.2, 4.9: an interface package of a block
-- header's generic clause denotes, inside the block, the package instance
-- its generic map associates, as an interface package of an entity does.
-- `api.apply` written in the block is a member of the interface package's
-- formal copy; the block's actual `sel` (bias 3) makes it `sel.apply`, never
-- the uninstantiated package's (default bias 1). Each case computes
-- apply(2) = 2 + 3 = 5:
--   r_block       a block whose generic clause also has a generic type, with
--                 a port;
--   r_pkgonly     a block whose only generic is the interface package;
--   r_entity      an entity instantiation (the reference);
--   r_nested      a block that passes its interface package on to an inner
--                 block (`api => api`, 6.5.7.2: the actual is the outer
--                 block's interface package, which denotes `sel`);
--   r_forwarded   an entity instantiated inside a block, given the block's
--                 interface package.
package k3_bip_math is
  generic (bias : integer := 1);
  constant offset : integer := bias;
  function apply(value : integer) return integer;
end package;

package body k3_bip_math is
  function apply(value : integer) return integer is
  begin
    return value + offset;
  end function;
end package body;

entity k3_bip_leaf is
  generic (package api is new work.k3_bip_math generic map (<>));
  port (o : out integer);
end entity;

architecture rtl of k3_bip_leaf is
begin
  process
  begin
    o <= api.apply(2);
    wait;
  end process;
end architecture;

entity k3_block_interface_package is
end entity;

architecture rtl of k3_block_interface_package is
  package sel is new work.k3_bip_math generic map (bias => 3);
  signal r_block, r_pkgonly, r_entity, r_nested, r_forwarded : integer := 0;
begin
  b1: block is
    generic (type item_t; package api is new work.k3_bip_math generic map (<>));
    generic map (item_t => integer, api => sel);
    port (o : out integer);
    port map (o => r_block);
  begin
    process
    begin
      o <= api.apply(2);
      wait;
    end process;
  end block;

  b2: block is
    generic (package api is new work.k3_bip_math generic map (<>));
    generic map (api => sel);
  begin
    process
    begin
      r_pkgonly <= api.apply(2);
      wait;
    end process;
  end block;

  u: entity work.k3_bip_leaf generic map (api => sel) port map (o => r_entity);

  outer: block is
    generic (package api is new work.k3_bip_math generic map (<>));
    generic map (api => sel);
  begin
    inner: block is
      generic (package api is new work.k3_bip_math generic map (<>));
      generic map (api => api);
    begin
      process
      begin
        r_nested <= api.apply(2);
        wait;
      end process;
    end block;
  end block;

  holder: block is
    generic (package api is new work.k3_bip_math generic map (<>));
    generic map (api => sel);
  begin
    child: entity work.k3_bip_leaf generic map (api => api) port map (o => r_forwarded);
  end block;

  process
  begin
    wait for 1 ns;
    if r_block = 5 and r_pkgonly = 5 and r_entity = 5 and r_nested = 5
      and r_forwarded = 5 then
      report "PASS";
    else
      report "r_block=" & integer'image(r_block)
        & " r_pkgonly=" & integer'image(r_pkgonly)
        & " r_entity=" & integer'image(r_entity)
        & " r_nested=" & integer'image(r_nested)
        & " r_forwarded=" & integer'image(r_forwarded)
        severity failure;
    end if;
    wait;
  end process;
end architecture;


-- ==== k4_block_generics ====
-- IEEE 1076-2019 11.2, 6.5.6.2, 6.5.7.2: a block's generic map associates
-- actuals with its formal generics: a generic constant, an unclassified
-- generic type with a generic function and a generic constant of that type
-- (6.5.3: inside the block the type is private; its values reach a STRING
-- only through a generic function), and a subtype bounded by a generic.
entity k4_block_generics is
end entity;

architecture a of k4_block_generics is
    function twice (x : integer) return integer is
    begin
        return 2 * x;
    end function;
    function image_of (x : integer) return string is
    begin
        return integer'image(x);
    end function;
begin
    typed : block is
        generic (w : integer := 1; type t; function f (x : t) return t; v : t;
                 function img (x : t) return string);
        generic map (w => 3, t => integer, f => twice, v => 7, img => image_of);
        constant k : t := f(v);
        signal s : integer := w;
    begin
        process
        begin
            wait for 1 ns;
            assert s = 3 report "block generic constant" severity failure;
            assert img(k) = "14"
                report "block generic type and function: " & img(k) severity failure;
            wait;
        end process;
    end block;

    sized : block is
        generic (n : natural);
        generic map (n => 4);
        subtype word is bit_vector(n - 1 downto 0);
        signal q : word := (others => '1');
    begin
        process
        begin
            wait for 1 ns;
            assert q'length = 4 and q = "1111"
                report "block generic subtype" severity failure;
            wait;
        end process;
    end block;

    -- Each check above stops the run with severity failure when it fails.
    done : process
    begin
        wait for 2 ns;
        report "PASS";
        wait;
    end process;
end architecture;


-- ==== m45_block_port_inout_indexed_parts ====
-- IEEE 1076-2008 6.5.6.3, 6.5.7.1, 11.2, 14.7.3: ports of a block statement
-- (F-K-V24). An inout port associated element by element (v(0) => io(0),
-- v(1) => io(1)) drives each element's actual from its own driver; an in
-- port associated with open takes its default; an out port drives its
-- actual; an out port with a driver of one element (w(0) <= q) leaves the
-- other element at its default. Confirmed on Vivado xsim 2025.2.1.
entity m45_block_port_inout_indexed_parts is
end entity m45_block_port_inout_indexed_parts;

architecture t of m45_block_port_inout_indexed_parts is
  signal s : bit := '0';
  signal o : bit_vector(1 downto 0);
  signal io : bit_vector(1 downto 0) := "00";
begin
  blk : block
    port (p : in bit := '1'; q : out bit;
          v : inout bit_vector(1 downto 0); w : out bit_vector(1 downto 0));
    port map (p => open, q => s, v(0) => io(0), v(1) => io(1), w => o);
  begin
    q <= '1' after 1 ns;
    v <= "10";
    w(0) <= q;
    process
      variable failures : natural := 0;
    begin
      if p /= '1' then
        report "p = " & bit'image(p) & ", expected '1'" severity error;
        failures := failures + 1;
      end if;
      wait for 2 ns;
      if s /= '1' or io /= "10" or q /= '1' then
        report "s = " & bit'image(s) & " io = " & to_string(io) & " q = "
          & bit'image(q) & ", expected '1' 10 '1'" severity error;
        failures := failures + 1;
      end if;
      wait for 0 ns;
      if o /= "01" then
        report "o = " & to_string(o) & ", expected 01" severity error;
        failures := failures + 1;
      end if;
      if failures = 0 then
        report "PASS";
      else
        report "FAIL" severity error;
      end if;
      wait;
    end process;
  end block;
end architecture t;


-- ==== vhdl_block_generic_map_actual_fold_20261127 ====
-- IEEE 1076-2008 11.2, 6.5.6.2, 11.8: a block statement's formal generic
-- has the value of the actual its generic map associates, not its default;
-- the conditions of the if-generates inside the block (globally static,
-- evaluated at elaboration) and run-time reads both see that actual, for a
-- scalar generic (g => 5, default 10), an element of a constrained array
-- generic (i => (5, 6, 7), default (10, 10, 10)) and a generic left to its
-- default (k := 3, unassociated). Nested block: its actual names the outer
-- block's generic (h => g + 1).
-- Verified on Vivado xsim 2025.2.1 (gs, ga, gk, nested gh elaborated; PASS).
entity vhdl_block_generic_map_actual_fold_20261127 is
end entity;

architecture sim of vhdl_block_generic_map_actual_fold_20261127 is
  type c_a is array (integer range <>) of integer;
  signal c0, c1, c2, c3, c4, c5, c6 : natural := 0;
begin
  bl : block
    generic (g : integer := 10; i : c_a(1 to 3) := (10, 10, 10);
             k : integer := 3);
    generic map (g => 5, i => (5, 6, 7));
  begin
    gs : if g = 5 generate
      c0 <= 1;
    end generate;
    gn : if g /= 5 generate
      c1 <= 1;
    end generate;
    ga : if i(2) = 6 generate
      c2 <= 1;
    end generate;
    gb : if i(2) /= 6 generate
      c3 <= 1;
    end generate;
    gk : if k = 3 generate
      c4 <= 1;
    end generate;
    inner : block
      generic (h : integer := 0);
      generic map (h => g + 1);
    begin
      gh : if h = 6 generate
        c5 <= 1;
      end generate;
      gw : if h /= 6 generate
        c6 <= 1;
      end generate;
    end block;
    check : process
    begin
      wait for 1 ns;
      assert g = 5 and i(1) = 5 and i(2) = 6 and i(3) = 7 and k = 3
        report "FAIL: run-time generic values g=" & integer'image(g)
          & " i(1)=" & integer'image(i(1)) & " i(2)=" & integer'image(i(2))
          & " i(3)=" & integer'image(i(3)) & " k=" & integer'image(k)
        severity failure;
      assert c0 = 1 and c1 = 0 and c2 = 1 and c3 = 0 and c4 = 1
             and c5 = 1 and c6 = 0
        report "FAIL: generate selection " & integer'image(c0)
          & integer'image(c1) & integer'image(c2) & integer'image(c3)
          & integer'image(c4) & integer'image(c5) & integer'image(c6)
        severity failure;
      report "PASS";
      wait;
    end process;
  end block;
end architecture;


-- ==== vhdl_block_nested_record_input_constraints_batch59 ====
package b59_block_nested_record_pkg is
  type address_channel_t is record
    valid   : bit;
    address : bit_vector;
  end record;

  type write_channel_t is record
    valid : bit;
    data  : bit_vector;
  end record;

  type bus_t is record
    address_write_ch : address_channel_t;
    write_ch         : write_channel_t;
    direct_payload   : bit_vector;
  end record;

  subtype constrained_bus_t is bus_t(
    address_write_ch(address(7 downto 0)),
    write_ch(data(0 to 15)),
    direct_payload(3 downto 0)
  );
  subtype reindexed_bus_t is bus_t(
    address_write_ch(address(0 to 7)),
    write_ch(data(15 downto 0)),
    direct_payload(0 to 3)
  );
  -- Subtype chains must carry nested record-element constraints through.
  subtype constrained_alias_bus_t is constrained_bus_t;
  subtype reindexed_bus_alias_t is reindexed_bus_t;
  subtype reindexed_bus_alias2_t is reindexed_bus_alias_t;
  constant package_payload : bit_vector(5 downto 2) := "1010";
end package;

package b59_block_identity_control_pkg is
  -- Keep a same-named object in another visible package to prove that
  -- qualified attribute prefixes retain their exact package declaration.
  constant package_payload : bit_vector(0 to 2) := "101";
end package;

-- The package name itself is visible only through `use work.P;` (IEEE
-- 1076-2019 12.4): the architecture selects b59_block_nested_record_pkg.X.
use work.b59_block_nested_record_pkg, work.b59_block_nested_record_pkg.all;
entity vhdl_block_nested_record_input_constraints_batch59 is
end entity;

architecture test of vhdl_block_nested_record_input_constraints_batch59 is
  signal source_bus : constrained_bus_t := (
    address_write_ch => (valid => '1', address => x"A5"),
    write_ch => (valid => '1', data => x"CAFE"),
    direct_payload => x"A"
  );
  signal reindexed_source : reindexed_bus_alias2_t := (
    address_write_ch => (valid => '1', address => x"A5"),
    write_ch => (valid => '1', data => x"CAFE"),
    direct_payload => x"A"
  );
  alias aliased_source_bus : constrained_bus_t is source_bus;
begin
  b : block
    port (bus_master_p : in bus_t);
    port map (
      bus_master_p.address_write_ch => source_bus.address_write_ch,
      bus_master_p.write_ch         => source_bus.write_ch,
      bus_master_p.direct_payload   => source_bus.direct_payload
    );
  begin
    process
    begin
      wait for 1 ns;
      assert bus_master_p.address_write_ch.address'length = 8
        report "nested address field lost its actual constraint"
        severity failure;
      assert bus_master_p.write_ch.data'length = 16
        report "nested data field lost its actual constraint"
        severity failure;
      assert bus_master_p.address_write_ch.address'left = 7
        and bus_master_p.address_write_ch.address'right = 0
        and not bus_master_p.address_write_ch.address'ascending
        report "nested address field lost its descending bounds"
        severity failure;
      assert bus_master_p.write_ch.data'left = 0
        and bus_master_p.write_ch.data'right = 15
        and bus_master_p.write_ch.data'ascending
        report "nested data field lost its ascending bounds"
        severity failure;
      assert bus_master_p.direct_payload'length = 4
        and bus_master_p.direct_payload'left = 3
        and bus_master_p.direct_payload'right = 0
        and not bus_master_p.direct_payload'ascending
        report "direct array field lost its actual bounds"
        severity failure;
      assert bus_master_p.address_write_ch.valid = '1'
        and bus_master_p.address_write_ch.address = x"A5"
        report "nested address field did not receive its actual value"
        severity failure;
      assert bus_master_p.write_ch.valid = '1'
        and bus_master_p.write_ch.data = x"CAFE"
        report "nested write field did not receive its actual value"
        severity failure;
      assert bus_master_p.direct_payload = x"A"
        report "direct array field did not receive its actual value"
        severity failure;
      assert b59_block_nested_record_pkg.package_payload'length = 4
        and b59_block_nested_record_pkg.package_payload'left = 5
        and b59_block_nested_record_pkg.package_payload'right = 2
        report "package-qualified object subtype was not retained"
        severity failure;
      assert work.b59_block_identity_control_pkg.package_payload'length = 3
        and work.b59_block_identity_control_pkg.package_payload'left = 0
        and work.b59_block_identity_control_pkg.package_payload'right = 2
        report "same-named package object lost its selected identity"
        severity failure;
      report "PASS" severity note;
      wait;
    end process;
  end block;

  a : block
    port (bus_master_p : in bus_t);
    port map (
      bus_master_p.address_write_ch => aliased_source_bus.address_write_ch,
      bus_master_p.write_ch         => aliased_source_bus.write_ch,
      bus_master_p.direct_payload   => aliased_source_bus.direct_payload
    );
  begin
    process
    begin
      wait for 1 ns;
      assert bus_master_p.address_write_ch.address'left = 7
        and bus_master_p.address_write_ch.address'right = 0
        and bus_master_p.write_ch.data'left = 0
        and bus_master_p.write_ch.data'right = 15
        and bus_master_p.direct_payload'length = 4
        report "aliased object lost nested port bounds"
        severity failure;
      assert bus_master_p.address_write_ch.address = x"A5"
        and bus_master_p.write_ch.data = x"CAFE"
        and bus_master_p.direct_payload = x"A"
        report "aliased object lost nested port values"
        severity failure;
      report "PASS" severity note;
      wait;
    end process;
  end block;

  -- The formal keeps its declared bounds; equal-length actual fields match
  -- positionally even when their bounds and directions differ.
  c : block
    port (bus_master_p : in constrained_alias_bus_t);
    port map (
      bus_master_p.address_write_ch => reindexed_source.address_write_ch,
      bus_master_p.write_ch         => reindexed_source.write_ch,
      bus_master_p.direct_payload   => reindexed_source.direct_payload
    );
  begin
    process
    begin
      wait for 1 ns;
      assert bus_master_p.address_write_ch.address'left = 7
        and bus_master_p.address_write_ch.address'right = 0
        and not bus_master_p.address_write_ch.address'ascending
        report "constrained formal address range was not retained"
        severity failure;
      assert bus_master_p.write_ch.data'left = 0
        and bus_master_p.write_ch.data'right = 15
        and bus_master_p.write_ch.data'ascending
        report "constrained formal data range was not retained"
        severity failure;
      assert bus_master_p.direct_payload'left = 3
        and bus_master_p.direct_payload'right = 0
        and not bus_master_p.direct_payload'ascending
        report "constrained direct array range was not retained"
        severity failure;
      assert bus_master_p.address_write_ch.address = x"A5"
        and bus_master_p.write_ch.data = x"CAFE"
        and bus_master_p.direct_payload = x"A"
        report "shifted/reversed actuals were not positionally associated"
        severity failure;
      report "PASS" severity note;
      wait;
    end process;
  end block;
end architecture;


-- ==== vhdl_block_port_part_actuals ====
-- IEEE 1076-2008 6.5.6.3, 6.5.7.1, 11.2: an output port of a block statement
-- associated with a slice or an element of a signal drives that part of the
-- signal, by position or by name, also in a for-generate block whose actual
-- depends on the generate parameter, through an indexed or slice target of
-- an unconstrained port (whose index range is the actual's), and through a
-- port of a nested block associated with such a port. A port whose subtype
-- has its own index range views the part positionally (assignments are
-- element by element, 10.5.2.1). Every check passes on Vivado xsim 2025.2.1.
entity vhdl_block_port_part_actuals is
end entity;

architecture test of vhdl_block_port_part_actuals is
    signal s : bit_vector(0 to 7) := x"AC";
    signal t : bit_vector(0 to 7) := x"00";
    signal u : bit_vector(0 to 7) := x"00";
    signal n : bit_vector(0 to 7) := x"00";
begin
    positional : block
        port (v : out bit_vector(0 to 3); w : out bit);
        port map (s(0 to 3), s(5));
    begin
        v <= "0011" after 5 ns;
        w <= '0' after 5 ns;
    end block;

    g : for i in 0 to 1 generate
        b : block
            port (v : out bit_vector(0 to 1));
            port map (v => t(2 * i to 2 * i + 1));
        begin
            v <= "10" after 5 ns;
            process
            begin
                wait for 7 ns;
                assert v(0) = '1' and v(1) = '0' severity failure;
                wait;
            end process;
        end block;
    end generate;

    indexed : block
        port (v : out bit_vector);
        port map (v => u(4 to 7));
    begin
        v(5) <= '1' after 5 ns;
        v(6 to 7) <= "01" after 5 ns;
    end block;

    outer : block
        port (ov : out bit_vector);
        port map (ov => n(2 to 5));
    begin
        inner : block
            port (iv : out bit_vector);
            port map (iv => ov);
        begin
            iv <= "1001" after 5 ns;
        end block;
    end block;

    process
    begin
        wait for 8 ns;
        assert s = "00111000" severity failure;
        assert t = "10100000" severity failure;
        assert u = "00000101" severity failure;
        assert n = "00100100" severity failure;
        report "PASS";
        wait;
    end process;
end architecture;


-- ==== m40_bodiless_string_result_attributes ====
-- IEEE 1076-2008 16.2.3, 5.7, 8.4: an array attribute's prefix may be a
-- function call whose result is an array; 'LENGTH of the STRING TO_STRING
-- returns is the number of its characters, here of the image of 12345 and
-- of -7, and its elements are indexed within its range ('LEFT to
-- 'RIGHT). Values verified on Vivado xsim 2025.2.1.
entity m40_bodiless_string_result_attributes is
end entity;

architecture test of m40_bodiless_string_result_attributes is
begin
    process
        variable n : integer := 12345;
        variable m : integer := -7;
        variable k : integer;
    begin
        k := to_string(n)'length;
        assert k = 5 report "to_string(n)'length" severity failure;
        assert to_string(m)'length = 2 report "to_string(m)'length"
            severity failure;
        assert to_string(n)(to_string(n)'right) = '5'
            report "last character" severity failure;
        report "A " & integer'image(to_string(n)'length) & " "
            & integer'image(to_string(m)'length);
        report "PASS";
        wait;
    end process;
end architecture;


-- ==== bf_vhdl_boolean_nand_nor_short_circuit ====
-- NAND and NOR of BOOLEAN are short-circuit operations: the right operand
-- is evaluated only when the left one does not decide the result (IEEE
-- 1076-2008 9.2.2).
entity bf_vhdl_boolean_nand_nor_short_circuit is end;
architecture sim of bf_vhdl_boolean_nand_nor_short_circuit is
begin
  process
    variable calls : natural := 0;
    impure function counted(x : natural) return boolean is
    begin
      calls := calls + 1;
      return x = 3;
    end function;
    variable k : integer := -1;
    variable f : boolean := false;
    variable t : boolean := true;
    variable r : boolean;
  begin
    -- k is out of NATURAL's range: evaluating the right operand would fail.
    assert (f nand counted(k)) report "false nand" severity failure;
    assert not (t nor counted(k)) report "true nor" severity failure;
    assert calls = 0 report "right operand evaluated" severity failure;
    r := t nand counted(3);
    assert not r and calls = 1 report "true nand" severity failure;
    r := f nor counted(4);
    assert r and calls = 2 report "false nor" severity failure;
    report "PASS";
    wait;
  end process;
end;


-- ==== m39_boolean_vector_reduction_condition ====
-- IEEE 1076-2008/2019 9.2.2, 16.3: the predefined unary logical operators of
-- BOOLEAN_VECTOR are reductions whose result is a BOOLEAN, so `or sv` and
-- `not (and sv)` are BOOLEAN conditions of an assertion (10.3) and of an
-- if statement; the reductions of BIT_VECTOR give a BIT, compared here with
-- '1'. Values verified on Vivado xsim 2025.2.1.
entity m39_boolean_vector_reduction_condition is
end entity;

architecture test of m39_boolean_vector_reduction_condition is
    signal sv : boolean_vector(0 to 3) := (true, false, false, true);
    signal bv : bit_vector(0 to 3) := "1001";
begin
    process
        variable taken : boolean := false;
    begin
        wait for 1 ns;
        assert or sv report "or sv is false" severity failure;
        assert not (and sv) report "and sv is true" severity failure;
        assert not (xor sv) report "xor sv is true" severity failure;
        assert nor (sv(1 to 2)) report "nor of two false is false" severity failure;
        if or sv then
            taken := true;
        end if;
        assert taken report "if or sv not taken" severity failure;
        assert (or bv) = '1' report "or bv" severity failure;
        report "PASS";
        wait;
    end process;
end architecture;


-- ==== vhdl_boolean_array_procedure_profile_batch58_20261014 ====

entity boolean_array_procedure_profile is
end entity;

architecture rtl of boolean_array_procedure_profile is
  type boolean_vector_t is array (natural range <>) of boolean;

  procedure verify(value : in boolean_vector_t; selected : out boolean) is
  begin
    for index in 0 to 3 loop
      assert value(index)
        report "boolean_vector_t actual lost its Boolean values"
        severity failure;
    end loop;
    selected := true;
  end procedure;

  procedure verify(value : in bit_vector; selected : out boolean) is
  begin
    for index in 0 to 3 loop
      assert value(index) = '0'
        report "BIT_VECTOR overload received the wrong actual"
        severity failure;
    end loop;
    selected := false;
  end procedure;

  signal boolean_values : boolean_vector_t(0 to 3) := (others => true);
  signal bit_values : bit_vector(0 to 3) := (others => '0');
begin
  process
    variable boolean_selected : boolean := false;
    variable bit_selected : boolean := true;
  begin
    verify(boolean_values, boolean_selected);
    verify(bit_values, bit_selected);
    wait for 1 ns;
    assert boolean_selected
      report "the Boolean-array overload was not selected"
      severity failure;
    assert not bit_selected
      report "the distinct BIT_VECTOR overload was not selected"
      severity failure;
    report "PASS" severity note;
    wait;
  end process;
end architecture;


-- ==== k4_box_default_local_hides_use ====
-- A box default (6.5.6.2) of a package instantiation in an architecture
-- declarative part sees the architecture's own f, which hides the f that
-- the use clause makes potentially visible (12.3, 12.4 a): the lookup
-- runs after the local candidate's profile is resolved.
package k4_hide_pu is
  function f (x : integer) return integer;
end package;
package body k4_hide_pu is
  function f (x : integer) return integer is begin return x + 10; end function;
end package body;
package k4_hide_gq is
  generic (function f (x : integer) return integer is <>);
  function g return integer;
end package;
package body k4_hide_gq is
  function g return integer is begin return f(1); end function;
end package body;
use work.k4_hide_pu.all;
entity k4_box_default_local_hides_use is end entity;
architecture a of k4_box_default_local_hides_use is
  function f (x : integer) return integer is begin return x + 100; end function;
  package qi is new work.k4_hide_gq;
begin
  process begin
    assert qi.g = 101 severity failure;
    report "PASS"; wait;
  end process;
end architecture;


-- ==== bf_vhdl_call_result_enumeration_bound_image ====
-- 'LEFT, 'RIGHT, 'LOW and 'HIGH of a function call's result are values of
-- the result's index type (IEEE 1076-2008 16.2.3), also when only the
-- returned value gives its bounds (4.2.1): their images are those of BIT,
-- BOOLEAN or CHARACTER values (16.2.2), a non-graphic CHARACTER by its name.
entity bf_vhdl_call_result_enumeration_bound_image is
end entity;

architecture sim of bf_vhdl_call_result_enumeration_bound_image is
  type bit_arr is array (bit range <>) of integer;
  type bool_arr is array (boolean range <>) of integer;
  type char_arr is array (character range <>) of integer;
  function mk_bit(lo, hi : bit) return bit_arr is
    variable w : bit_arr(lo to hi) := (others => 7);
  begin
    return w;
  end function;
  function mk_bool(lo, hi : boolean) return bool_arr is
    variable w : bool_arr(lo to hi) := (others => 7);
  begin
    return w;
  end function;
  function mk_char(lo, hi : character) return char_arr is
    variable w : char_arr(lo to hi) := (others => 7);
  begin
    return w;
  end function;
begin
  process
    variable bl : bit := '0';
    variable bh : bit := '1';
    variable fl : boolean := false;
    variable cl : character := character'val(128);
    variable ch : character := 'b';
  begin
    assert bit'image(mk_bit(bl, bh)'left) & bit'image(mk_bit(bl, bh)'right) = "'0''1'"
      report "bit: " & bit'image(mk_bit(bl, bh)'left) & bit'image(mk_bit(bl, bh)'right)
      severity failure;
    assert bit'image(mk_bit(bl, bh)'high) = "'1'" report "bit high" severity failure;
    assert boolean'image(mk_bool(fl, true)'low) = "false" report "boolean low" severity failure;
    assert character'image(mk_char(cl, cl)'left) = "c128"
      report "char left: " & character'image(mk_char(cl, cl)'left) severity failure;
    assert character'image(mk_char('a', ch)'right) = "'b'"
      report "char right: " & character'image(mk_char('a', ch)'right) severity failure;
    assert mk_bit(bl, bh)'left = bl and mk_char('a', ch)'right = ch
      report "bound values" severity failure;
    report "PASS";
    wait;
  end process;
end architecture;
