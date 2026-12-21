-- fsim: top=bf_vhdl_loop_over_enumeration_indexed_formal_range(sim) top=m45_loop_guarded_target_index(a) top=m43b_block_output_port_subelement_association(sim) top=m43b_block_port_subelement_association_logic(sim) top=m43_matching_case_elaboration(sim) top=vhdl_matching_uninitialized(sim) top=matching_units_and_bindings(sim) top=m43_metavalue_composite_generic_actual(sim) top=bf_vhdl_mixed_shaped_program_copies(sim) top=vhdl_mod_elaborated_constant_bound_20261127(sim) top=bf_vhdl_named_aggregate_index_subtype_direction(sim) top=bf_vhdl_named_subtype_bounds top=v09_names_extended(t) top=be_h6_s11_nested_record_ext(t) top=bf_vhdl_nested_array_shapes_forwarded top=bf_vhdl_nested_member_dynamic_index(sim) top=bf_vhdl_nested_out_formal_logic_generic_range(sim) top=bf_vhdl_nested_out_formal_runtime_ranges top=bf_vhdl_nested_out_formal_static_enumeration_range(sim) top=bf_vhdl_nested_variable_parts std=2008
-- SPDX-License-Identifier: Apache-2.0
-- Topic file: 20 self-checking designs, each run as its own top (run_compliance.cmake).

-- ==== bf_vhdl_loop_over_enumeration_indexed_formal_range ====
--
-- A loop over the range of an unconstrained formal whose index type is an
-- enumeration type, CHARACTER or BOOLEAN: the parameter takes each value
-- of the actual's range in its direction, the other way for
-- 'REVERSE_RANGE (IEEE 1076-2008 10.10, 16.2.3).
entity bf_vhdl_loop_over_enumeration_indexed_formal_range is
end entity;

architecture sim of bf_vhdl_loop_over_enumeration_indexed_formal_range is
  type e is (e0, e1, e2, e3, e4);
  type earr is array (e range <>) of bit;
  type carr is array (character range <>) of integer;
  type barr is array (boolean range <>) of bit;

  function walk(v : earr) return string is
    variable s : string(1 to 2 * v'length);
    variable i : positive := 1;
  begin
    for x in v'range loop
      s(i) := character'val(character'pos('0') + e'pos(x));
      s(i + 1) := bit'image(v(x))(2);
      i := i + 2;
    end loop;
    return s;
  end function;

  function back(v : earr) return string is
    variable s : string(1 to v'length);
    variable i : positive := 1;
  begin
    for x in v'reverse_range loop
      s(i) := character'val(character'pos('0') + e'pos(x));
      i := i + 1;
    end loop;
    return s;
  end function;

  function sum(v : carr) return string is
    variable s : integer := 0;
    variable names : string(1 to v'length);
    variable i : positive := 1;
  begin
    for c in v'range loop
      s := s + v(c);
      names(i) := c;
      i := i + 1;
    end loop;
    return names & "=" & integer'image(s);
  end function;

  function flags(v : barr) return string is
    variable s : string(1 to v'length);
    variable i : positive := 1;
  begin
    for b in v'range loop
      if b then
        s(i) := 'T';
      else
        s(i) := 'F';
      end if;
      i := i + 1;
    end loop;
    return s;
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
    variable a : earr(e0 to e4) := "10110";
    variable d : earr(e4 downto e1) := "1001";
    variable r : e := e3;
    variable ca : carr('a' to 'e') := (1, 2, 4, 8, 16);
    variable ba : barr(false to true) := "01";
  begin
    check("walk(a)", walk(a), "0110213140", ok);
    check("walk(a(e1 to r))", walk(a(e1 to r)), "102131", ok);
    check("walk(d)", walk(d), "41302011", ok);
    check("back(a)", back(a), "43210", ok);
    check("back(d)", back(d), "1234", ok);
    check("sum(ca)", sum(ca), "abcde=31", ok);
    check("sum(ca('b' to 'd'))", sum(ca('b' to 'd')), "bcd=14", ok);
    check("flags(ba)", flags(ba), "FT", ok);
    if ok then
      report "PASS";
    end if;
    wait;
  end process;
end architecture;


-- ==== m45_loop_guarded_target_index ====
-- IEEE 1076-2019 10.10, 14.7.2: a loop parameter is not static, so the
-- longest static prefix of s(k) is s and the index is checked only when the
-- assignment executes; the guard keeps k = 4 from executing it (F-K-V175
-- counterpart). Verified on Vivado xsim 2025.2.1: PASS.
entity m45_loop_guarded_target_index is
end entity;

architecture a of m45_loop_guarded_target_index is
  signal s : bit_vector(3 downto 0);
begin
  process
  begin
    for k in 0 to 4 loop
      if k < 4 then
        s(k) <= '1';
      end if;
    end loop;
    wait;
  end process;

  process
  begin
    wait for 1 ns;
    assert s = "1111" report "s = " & to_string(s) severity failure;
    report "PASS";
    wait;
  end process;
end architecture;


-- ==== m43b_block_output_port_subelement_association ====
-- IEEE 1076-2019 6.5.7.1, 11.2: the port map of a block statement may
-- associate a formal port of mode out or buffer individually, one
-- association per subelement (`bo.a => ya, bo.v => yv`, nested `bo.n.x`).
-- Each part of the port drives the actual it is associated with, one
-- source of it (14.7.3.1); a buffer port reads back its value (6.5.2).
-- fsim used to reject such a port map with FSIM-ELAB-VHBLOCK-002
-- ("requires a writable signal actual").
-- Values verified on Vivado xsim 2025.2.1.
library ieee;
use ieee.std_logic_1164.all;

entity m43b_block_output_port_subelement_association is
end entity;

architecture sim of m43b_block_output_port_subelement_association is
  type inner_t is record
    x : integer;
    y : std_logic;
  end record;
  type rec_t is record
    a : integer;
    v : std_logic_vector(0 to 3);
    n : inner_t;
  end record;
  signal xa : integer := 5;
  signal ya : integer := 0;
  signal yv : std_logic_vector(0 to 3) := "0000";
  signal yx : integer := 0;
  signal yy : std_logic := '0';
  signal ba, bb : integer := 0;
  signal byy : std_logic := 'U';
begin
  -- out: every part associated individually, nested record included.
  blk_out : block
    port (bi : in integer; bo : out rec_t);
    port map (bi => xa, bo.v => yv, bo.a => ya, bo.n.y => yy, bo.n.x => yx);
  begin
    bo.a <= bi * 3;
    bo.v <= "1011";
    bo.n.x <= bi + 100;
    bo.n.y <= '1';
  end block;
  -- buffer: the block reads back the value it drives.
  blk_buf : block
    port (bb_port : buffer inner_t);
    port map (bb_port.x => ba, bb_port.y => byy);
  begin
    bb_port.x <= 41;
    bb_port.y <= '0';
    bb <= bb_port.x + 1;
  end block;
  process
  begin
    wait for 1 ns;
    assert ya = 15 report "FAIL: out part bo.a" severity failure;
    assert yv = "1011" report "FAIL: out part bo.v" severity failure;
    assert yx = 105 report "FAIL: nested out part bo.n.x" severity failure;
    assert yy = '1' report "FAIL: nested out part bo.n.y" severity failure;
    assert ba = 41 report "FAIL: buffer part bb_port.x" severity failure;
    assert bb = 42 report "FAIL: buffer read back" severity failure;
    assert byy = '0' report "FAIL: buffer part bb_port.y" severity failure;
    report "ya=" & integer'image(ya) & " yv=" & to_string(yv)
      & " yx=" & integer'image(yx) & " yy=" & std_logic'image(yy)
      & " ba=" & integer'image(ba) & " bb=" & integer'image(bb);
    report "PASS";
    wait;
  end process;
end architecture;


-- ==== m43b_block_port_subelement_association_logic ====
-- IEEE 1076-2019 6.5.7.1, 11.2: the port map of a block statement may
-- associate a formal port of mode out, buffer or inout individually, one
-- association per subelement (`bo.v => yv, bo.b => yb`, nested `bo.n.y`).
-- Each part of the port drives the actual it is associated with, one
-- source of it (14.7.3.1); a buffer port reads back its value (6.5.2). An
-- inout port's part reads the effective value of its actual, and only the
-- port's own drivers give its driving value, one per scalar subelement
-- (14.7.3.2-3): io.p's driver 'Z' resolves with the actual's '0', io.q's
-- 'H' is the only source of its actual.
-- fsim used to reject such a port map with FSIM-ELAB-VHBLOCK-002
-- ("requires a writable signal actual").
-- Records of STD_LOGIC and STD_LOGIC_VECTOR elements. Values verified on
-- Vivado xsim 2025.2.1.
library ieee;
use ieee.std_logic_1164.all;

entity m43b_block_port_subelement_association_logic is
end entity;

architecture sim of m43b_block_port_subelement_association_logic is
  type inner_t is record
    y : std_logic;
    z : std_logic_vector(1 downto 0);
  end record;
  type rec_t is record
    v : std_logic_vector(0 to 3);
    b : std_logic;
    n : inner_t;
  end record;
  signal xv : std_logic_vector(0 to 3) := "0110";
  signal yv : std_logic_vector(0 to 3) := "0000";
  signal yb, yy : std_logic := '0';
  signal yz : std_logic_vector(1 downto 0) := "00";
  signal bv : std_logic_vector(0 to 3) := "0000";
  signal bb : std_logic := 'U';
  signal br : std_logic_vector(0 to 3) := "0000";
  signal open_y : std_logic := 'U';
  signal open_z : std_logic_vector(1 downto 0) := "UU";
  type io_t is record
    p : std_logic;
    q : std_logic;
  end record;
  signal wp, wq : std_logic := 'Z';
  signal seen_p, seen_q : std_logic := 'U';
begin
  -- out: every part associated individually, nested record included.
  blk_out : block
    port (bi : in std_logic_vector(0 to 3); bo : out rec_t);
    port map (bi => xv, bo.b => yb, bo.v => yv, bo.n.z => yz, bo.n.y => yy);
  begin
    bo.v <= not bi;
    bo.b <= '1';
    bo.n.y <= 'H';
    bo.n.z <= "10";
  end block;
  -- buffer: the block reads back the value it drives.
  blk_buf : block
    port (bp : buffer rec_t);
    port map (bp.v => bv, bp.b => bb, bp.n.y => open_y, bp.n.z => open_z);
  begin
    bp.v <= "1100";
    bp.b <= 'L';
    bp.n <= ('0', "01");
    br <= bp.v(2 to 3) & bp.v(0 to 1);
  end block;
  -- inout: each part's driver is one source of its resolved actual and
  -- the part reads the actual's effective value.
  wp <= '0';
  blk_io : block
    port (io : inout io_t; sp, sq : out std_logic);
    port map (io.p => wp, io.q => wq, sp => seen_p, sq => seen_q);
  begin
    io.p <= 'Z';
    io.q <= 'H';
    sp <= io.p;
    sq <= io.q;
  end block;
  process
  begin
    wait for 1 ns;
    assert yv = "1001" report "FAIL: out part bo.v" severity failure;
    assert yb = '1' report "FAIL: out part bo.b" severity failure;
    assert yy = 'H' report "FAIL: nested out part bo.n.y" severity failure;
    assert yz = "10" report "FAIL: nested out part bo.n.z" severity failure;
    assert bv = "1100" report "FAIL: buffer part bp.v" severity failure;
    assert bb = 'L' report "FAIL: buffer part bp.b" severity failure;
    assert br = "0011" report "FAIL: buffer read back" severity failure;
    assert open_y = '0' and open_z = "01" report "FAIL: buffer nested parts" severity failure;
    assert wp = '0' and wq = 'H' report "FAIL: inout part actuals" severity failure;
    assert seen_p = '0' and seen_q = 'H' report "FAIL: inout part reads" severity failure;
    report "yv=" & to_string(yv) & " yb=" & std_logic'image(yb)
      & " yy=" & std_logic'image(yy) & " yz=" & to_string(yz)
      & " bv=" & to_string(bv) & " bb=" & std_logic'image(bb)
      & " br=" & to_string(br) & " wp=" & std_logic'image(wp)
      & " wq=" & std_logic'image(wq) & " seen_p=" & std_logic'image(seen_p)
      & " seen_q=" & std_logic'image(seen_q);
    report "PASS";
    wait;
  end process;
end architecture;


-- ==== m43_matching_case_elaboration ====
-- IEEE 1076-2019 10.9, 9.2.3, 16.7: a matching case statement selects the
-- alternative whose choice gives "?=" = '1' with the selector: a '-'
-- choice element matches any element, 'H' matches '1', 'L' matches '0',
-- and a metavalue matches nothing but '-'. A function with such a case
-- statement selects if-generate branches (elaboration evaluates it,
-- 14.4.2) and gives the same values in a process. Values from the LRM,
-- confirmed on Vivado xsim 2025.2.1 except one divergence: xsim selects
-- the generate branches as here, but its process reads check_case("0H1")
-- and check_case("LL1") as FALSE ('H' ?= '1' and 'L' ?= '0' are '1' in
-- the STD_ULOGIC "?=" table, 16.7), so it fails the process check.
library ieee;
use ieee.std_logic_1164.all;

entity m43_matching_case_elaboration is
end entity;

architecture sim of m43_matching_case_elaboration is
  function check_case(x : std_logic_vector) return boolean is
  begin
    case? x is
      when "1--" => return true;
      when "01-" => return true;
      when "001" => return true;
      when others => return false;
    end case?;
  end function;
  signal t1, t2, t3, t4, t5 : boolean := false;
begin
  g1 : if check_case("110") generate
    t1 <= true;
  end generate;
  g2 : if check_case("0H1") generate
    t2 <= true;
  end generate;
  g3 : if not check_case("000") generate
    t3 <= true;
  end generate;
  g4 : if not check_case("X01") generate
    t4 <= true;
  end generate;
  g5 : if check_case("LL1") generate
    t5 <= true;
  end generate;
  process
  begin
    wait for 1 ns;
    assert t1 report "FAIL: generate 110" severity failure;
    assert t2 report "FAIL: generate 0H1" severity failure;
    assert t3 report "FAIL: generate 000" severity failure;
    assert t4 report "FAIL: generate X01" severity failure;
    assert t5 report "FAIL: generate LL1" severity failure;
    assert check_case("110") and check_case("100") and check_case("101")
      and check_case("0H1") and check_case("LL1")
      and not check_case("000") and not check_case("X01")
      report "FAIL: process" severity failure;
    report "PASS";
    wait;
  end process;
end architecture;


-- ==== vhdl_matching_uninitialized_batch57 ====
-- IEEE 1076-2008 9.2.3: matching equality retains the STD_ULOGIC U state.
library ieee;
use ieee.std_logic_1164.all;

entity vhdl_matching_uninitialized is
end entity;

architecture sim of vhdl_matching_uninitialized is
begin
  process
    variable states : std_ulogic_vector(0 to 8) := "UX01ZWLH-";
    variable equality_table : std_ulogic_vector(0 to 80) :=
    "UUUUUUUU1" & "UXXXXXXX1" & "UX10XX101" &
    "UX01XX011" & "UXXXXXXX1" & "UXXXXXXX1" &
    "UX10XX101" & "UX01XX011" & "111111111";
    variable inequality_table : std_ulogic_vector(0 to 80) :=
    "UUUUUUUU0" & "UXXXXXXX0" & "UX01XX010" &
    "UX10XX100" & "UXXXXXXX0" & "UXXXXXXX0" &
    "UX01XX010" & "UX10XX100" & "000000000";
    variable left_value, right_value, equal_value, unequal_value : std_ulogic;
    variable left_vector, right_vector : std_ulogic_vector(1 downto 0);
  begin
    for i in states'range loop
      for j in states'range loop
        left_value := states(i);
        right_value := states(j);
        equal_value := left_value ?= right_value;
        unequal_value := left_value ?/= right_value;
        assert equal_value = equality_table(i * 9 + j)
          report "FAIL matching equality truth table" severity error;
        assert unequal_value = inequality_table(i * 9 + j)
          report "FAIL matching inequality truth table" severity error;
      end loop;
    end loop;
    left_vector := "U0";
    right_vector := "X1";
    assert (left_vector ?= right_vector) = '0'
      report "FAIL known mismatch dominates uninitialized element" severity error;
    right_vector := "X0";
    assert (left_vector ?= right_vector) = 'U'
      report "FAIL vector matching preserves uninitialized element" severity error;
    right_vector := "-0";
    assert (left_vector ?= right_vector) = '1'
      report "FAIL wildcard masks uninitialized element" severity error;
    report "PASS";
    wait;
  end process;
end architecture;


-- ==== vhdl_matching_units_and_bindings ====
-- IEEE 1076-2008 9.2.3: matching ordering operators of STD_ULOGIC and
-- BIT; 5.2.4.1: a physical unit name alone denotes one unit; 6.5.6.2:
-- REAL generics with static actuals; 6.5.7.1: a port actual with a
-- conversion function of an array-of-INTEGER formal; 4.2.1: a generic
-- function declared with its generic clause after the designator; 7.3.2:
-- a binding indication whose generic map supplies an entity generic that
-- the component does not declare.
library ieee;
use ieee.std_logic_1164.all;

package matching_units_pkg is
  type triple is array (0 to 2) of natural;
  function spread(value : integer) return triple;
end package;

package body matching_units_pkg is
  function spread(value : integer) return triple is
  begin
    return (value, value + 1, value + 2);
  end function;
end package body;

use work.matching_units_pkg.all;

entity matching_units_child is
  generic (scale : real; count : integer);
  port (values : in triple; total : out integer);
end entity;

architecture rtl of matching_units_child is
begin
  total <= integer(scale * real(values(0) + values(1) + values(2))) + count;
end architecture;

library ieee;
use ieee.std_logic_1164.all;
use work.matching_units_pkg.all;

entity matching_units_and_bindings is
end entity;

architecture sim of matching_units_and_bindings is
  type distance is range 0 to 1000000
    units
      inch;
      ft = 12 inch;
      yd = 3 ft;
    end units;

  function adder generic (n : integer) (x : integer) return integer is
  begin
    return x + n;
  end function;
  function add2 is new adder generic map (2);

  component counter_like
    port (values : in triple; total : out integer);
  end component;
  for bound : counter_like use entity work.matching_units_child(rtl)
    generic map (scale => 1.0, count => 3);

  signal seed : integer := 4;
  signal direct_total, bound_total : integer;
begin
  direct : entity work.matching_units_child
    generic map (scale => real(2), count => 1)
    port map (values => spread(seed), total => direct_total);
  bound : counter_like port map (values => spread(seed), total => bound_total);

  check : process
    variable failures : natural := 0;
    variable span : distance;
    variable lt, le, ge, gt, ordered : std_ulogic;
    variable bit_ge : bit;
  begin
    lt := '0' ?< '1';
    le := '1' ?<= 'L';
    ge := '1' ?>= 'U';
    gt := 'H' ?> 'X';
    ordered := '1' ?> 'L';
    if lt /= '1' or le /= '0' or ge /= 'U' or gt /= 'X'
        or ordered /= '1' then
      failures := failures + 1;
    end if;
    bit_ge := bit'('1') ?>= bit'('0');
    if bit_ge /= '1' then
      failures := failures + 1;
    end if;
    span := 2 * yd;
    if span /= 72 * inch or yd /= 3 * ft then
      failures := failures + 1;
    end if;
    if add2(5) /= 7 then
      failures := failures + 1;
    end if;
    wait for 1 ns;
    -- 4 + 5 + 6 = 15: twice that plus 1, and once that plus 3.
    if direct_total /= 31 or bound_total /= 18 then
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


-- ==== m43_metavalue_composite_generic_actual ====
-- IEEE 1076-2019 6.5.6.2, 14.4.2.1, 11.8: a composite generic actual (or
-- default) that calls a function is evaluated when the instance is
-- elaborated, and the generic has the value the call returns, whatever
-- STD_ULOGIC values its elements have ('H', 'X', 'U' are values of the
-- formal's subtype like '0' and '1'). Generate conditions read the elements
-- of that value. fsim used to reject such an actual with
-- FSIM-ELAB-GENERIC-004 ("not a locally static packed value") when an
-- element was neither '0' nor '1'. Values verified on Vivado xsim 2025.2.1.
library ieee;
use ieee.std_logic_1164.all;
package m43_mcga_pkg is
  function pattern(sel : integer) return std_logic_vector;
end package;
package body m43_mcga_pkg is
  function pattern(sel : integer) return std_logic_vector is
    variable v : std_logic_vector(3 downto 0);
  begin
    if sel = 1 then
      v := "0HX0";
    elsif sel = 2 then
      v := "U1ZL";
    else
      v := "0110";
    end if;
    return v;
  end function;
end package body;

library ieee;
use ieee.std_logic_1164.all;
use work.m43_mcga_pkg.all;
entity m43_mcga_sub is
  generic (g : std_logic_vector(3 downto 0); d : std_logic_vector(3 downto 0) := pattern(2));
  port (hits : out natural := 0);
end entity;
architecture a of m43_mcga_sub is
  signal count : natural := 0;
begin
  g3 : if g(3) = '0' generate
    process begin hits <= 1; wait; end process;
  end generate;
  g2 : if g(2) = 'H' generate
    process begin wait for 1 ns; report "g(2) = 'H'"; wait; end process;
  end generate;
  g2n : if g(2) /= 'H' generate
    process begin report "FAIL: g(2) is not 'H'" severity failure; wait; end process;
  end generate;
  g1 : if g(1) = 'X' generate
    process begin wait for 2 ns; report "g(1) = 'X'"; wait; end process;
  end generate;
  g1n : if g(1) /= 'X' generate
    process begin report "FAIL: g(1) is not 'X'" severity failure; wait; end process;
  end generate;
  d3 : if d(3) = 'U' and d(1) = 'Z' generate
    process begin wait for 3 ns; report "d(3) = 'U' and d(1) = 'Z'"; wait; end process;
  end generate;
  d3n : if not (d(3) = 'U' and d(1) = 'Z') generate
    process begin report "FAIL: d is not U1ZL" severity failure; wait; end process;
  end generate;
  process
  begin
    wait for 4 ns;
    assert g = "0HX0" report "FAIL: g read at run time" severity failure;
    assert d = "U1ZL" report "FAIL: d read at run time" severity failure;
    wait;
  end process;
end architecture;

library ieee;
use ieee.std_logic_1164.all;
use work.m43_mcga_pkg.all;
entity m43_metavalue_composite_generic_actual is
end entity;
architecture sim of m43_metavalue_composite_generic_actual is
  signal hits : natural;
begin
  u : entity work.m43_mcga_sub generic map (g => pattern(1)) port map (hits => hits);
  process
  begin
    wait for 5 ns;
    assert hits = 1 report "FAIL: g(3) = '0' generate missing" severity failure;
    report "PASS";
    wait;
  end process;
end architecture;


-- ==== bf_vhdl_mixed_shaped_program_copies ====
-- Also run alone (top bf_vhdl_mixed_shaped_program_copies) by a kernel fast-path test in tests/fixtures/vhdl/; its counters
-- are this design's: keep it a top of its own here.
-- IEEE 1076-2008 4.2.2.2: each unconstrained formal has its actual's index
-- range and value. One function with two unconstrained array formals is
-- called from sites whose second actual differs in shape (a 300-bit
-- descending vector, a 200-bit ascending one, a slice), so its program
-- copies hold one formal as a packed register and the other as a packed
-- register or a container. Each copy must run its own operations (audit r25
-- F1: a copy shared the operation-tier code of its program's other copy
-- after a deoptimization, and crashed).
entity bf_vhdl_mixed_shaped_program_copies is
end entity;

architecture sim of bf_vhdl_mixed_shaped_program_copies is
  function cnt2(a, b : bit_vector) return integer is
    variable t : integer := 0;
  begin
    for i in a'range loop
      t := (t * 3 + bit'pos(a(i))) mod 1000003;
    end loop;
    for i in b'range loop
      t := (t * 5 + bit'pos(b(i))) mod 1000003;
    end loop;
    return t;
  end function;
begin
  process
    variable w1 : bit_vector(0 to 199);
    variable w2 : bit_vector(299 downto 0);
    variable w3 : bit_vector(0 to 199);
    variable x : integer;
    variable sum : integer := 0;
  begin
    for i in w1'range loop
      w1(i) := bit'val(i mod 2);
      w3(i) := bit'val((i / 5) mod 2);
    end loop;
    for i in w2'range loop
      w2(i) := bit'val((i / 3) mod 2);
    end loop;
    for k in 1 to 3 loop
      x := cnt2(w1, w2);
      report "w1 w2 " & integer'image(x);
      sum := (sum * 7 + x) mod 1000003;
      x := cnt2(w1, w3);
      report "w1 w3 " & integer'image(x);
      sum := (sum * 7 + x) mod 1000003;
      x := cnt2(w1, w2(250 downto 100));
      report "w1 slice " & integer'image(x);
      sum := (sum * 7 + x) mod 1000003;
      w1(k) := not w1(k);
    end loop;
    report "sum " & integer'image(sum);
    assert sum = 145891 report "mixed shaped copies: sum " & integer'image(sum) severity failure;
    report "PASS";
    wait;
  end process;
end architecture;


-- ==== vhdl_mod_elaborated_constant_bound_20261127 ====
-- IEEE 1076-2008 9.2.7: A mod B has the sign of B (A = B*N + (A mod B),
-- |A mod B| < |B|), A rem B the sign of A. An index bound computed from an
-- element of a constant whose initializer calls an impure function
-- (elaborated, 14.4.2.1) folds with these rules: c(0) = -7, so
-- c(0) mod 3 = 2 and 0 to c(0) mod 3 has length 3; c(0) rem 3 = -1, so
-- 0 to c(0) rem 3 is a null range; 7 mod c(2) with c(2) = -3 is -2.
-- Verified on Vivado xsim 2025.2.1 (PASS).
entity vhdl_mod_elaborated_constant_bound_20261127 is
end entity;

architecture sim of vhdl_mod_elaborated_constant_bound_20261127 is
  type iv is array (0 to 2) of integer;
  impure function mk return iv is
  begin
    return (-7, 5, -3);
  end function;
  constant c : iv := mk;
  signal sm : bit_vector(0 to (c(0) mod 3));
  signal sr : bit_vector(0 to (c(0) rem 3));
begin
  check : process
    variable vm : bit_vector(0 to (c(0) mod 3));
    variable vn : bit_vector(1 to -(7 mod c(2)));
  begin
    assert sm'length = 3 and vm'length = 3
      report "FAIL: mod bound lengths " & integer'image(sm'length) & " "
        & integer'image(vm'length) severity failure;
    assert sr'length = 0
      report "FAIL: rem bound length " & integer'image(sr'length)
      severity failure;
    assert vn'length = 2
      report "FAIL: mod negative divisor length " & integer'image(vn'length)
      severity failure;
    assert c(0) mod 3 = 2 and c(0) rem 3 = -1 and 7 mod c(2) = -2
      report "FAIL: run-time mod/rem" severity failure;
    report "PASS";
    wait;
  end process;
end architecture;


-- ==== bf_vhdl_named_aggregate_index_subtype_direction ====
-- A named aggregate with no index constraint from its context has the
-- range from its smallest to its largest choice, in the direction of the
-- index subtype of its base type (IEEE 1076-2008 9.3.3.3): a type indexed
-- by a descending subtype gives a descending range, whatever direction a
-- range choice is written in.
entity bf_vhdl_named_aggregate_index_subtype_direction is
  generic (g : integer := 6);
end entity;

architecture sim of bf_vhdl_named_aggregate_index_subtype_direction is
  subtype dsub is integer range 15 downto 0;
  type dv is array (dsub range <>) of bit;
  type col is (red, green, blue, black, white);
  type cv is array (col range <>) of bit;
  subtype dcol is col range white downto red;
  type dcv is array (dcol range <>) of bit;
  function b(l, r : integer) return string is
  begin
    return integer'image(l) & ":" & integer'image(r) & " ";
  end function;
  function fb(x : bit_vector) return string is begin return b(x'left, x'right); end function;
  function fd(x : dv) return string is begin return b(x'left, x'right); end function;
  function fc(x : cv) return string is
  begin
    return col'image(x'left) & ":" & col'image(x'right) & " ";
  end function;
  function fdc(x : dcv) return string is
  begin
    return col'image(x'left) & ":" & col'image(x'right) & " ";
  end function;
  signal sb : bit_vector(6 downto 3);
  signal sd : dv(6 downto 3);
  signal sdu : dv(3 to 6);
  signal sc : cv(blue downto green);
  signal sdc : dcv(green to blue);
  constant kb : bit_vector := (sb'range => '0');
  constant kd : dv := (sd'range => '0');
  constant kdu : dv := (sdu'range => '0');
  constant kc : cv := (sc'range => '0');
  constant kdc : dcv := (sdc'range => '0');
  constant ld : dv := (6 downto 3 => '0');
  constant ld2 : dv := (3 to 6 => '0');
  constant ld3 : dv := (5 => '1', 3 => '0', 4 => '1');
  constant gd : dv := (3 to g => '0');
  constant ldc : dcv := (green to blue => '0');
begin
  process
  begin
    assert fb(kb) = "3:6 " report "bit_vector: " & fb(kb) severity failure;
    assert fd(kd) & fd(kdu) = "6:3 6:3 " report "dv from 'range: " & fd(kd) & fd(kdu) severity failure;
    assert fc(kc) = "green:blue " report "cv: " & fc(kc) severity failure;
    assert fdc(kdc) = "blue:green " report "dcv: " & fdc(kdc) severity failure;
    assert fd(ld) & fd(ld2) & fd(ld3) & fd(gd) = "6:3 6:3 5:3 6:3 "
      report "dv literal choices: " & fd(ld) & fd(ld2) & fd(ld3) & fd(gd) severity failure;
    assert fdc(ldc) = "blue:green " report "dcv literal: " & fdc(ldc) severity failure;
    report "PASS";
    wait;
  end process;
end architecture;


-- ==== bf_vhdl_named_subtype_bounds ====
-- The bounds of a declared array subtype are evaluated when its declaration
-- is elaborated (IEEE 1076-2008 14.4.2.3). Its objects, its aliases and its
-- own attributes have those bounds, whatever the variables named in them hold
-- later.
entity bf_vhdl_named_subtype_bounds is end entity;

architecture test of bf_vhdl_named_subtype_bounds is
  type numbers is array (natural range <>) of integer;

  procedure check(text : string; bits : bit_vector; list : numbers; first : integer) is
    variable n : integer := first;
    subtype text_range is string(n to n + 2);
    subtype bit_range is bit_vector(n + 2 downto n);
    subtype number_range is numbers(n to n + 2);
    alias text_alias : text_range is text;
    alias bit_alias : bit_range is bits;
    alias number_alias : number_range is list;
    variable text_copy : text_range := text;
    constant text_constant : text_range := text;
    variable bit_copy : bit_range := bits;
    variable visited : integer := 0;
  begin
    for step in 1 to 2 loop
      assert text_range'left = first and text_range'right = first + 2
        report "bounds of the string subtype" severity failure;
      assert text_range'length = 3 and text_range'low = first
        report "length of the string subtype" severity failure;
      assert bit_range'left = first + 2 and bit_range'high = first + 2
        and not bit_range'ascending
        report "bounds of the vector subtype" severity failure;
      assert number_range'right = first + 2
        report "bounds of the integer subtype" severity failure;
      assert text_alias(first + 1) = text(text'left + 1) and text_alias'left = first
        report "alias of a string" severity failure;
      assert bit_alias(first) = bits(bits'right) and bit_alias'left = first + 2
        report "alias of a vector" severity failure;
      assert number_alias(first + 2) = list(list'left + 2) and number_alias'left = first
        report "alias of an integer array" severity failure;
      assert text_copy(first + 1) = text(text'left + 1) and text_copy'left = first
        report "string variable" severity failure;
      assert text_constant(first to first + 1) = text(text'left to text'left + 1)
        report "string constant" severity failure;
      assert bit_copy(first) = bits(bits'right) and bit_copy'left = first + 2
        report "vector variable" severity failure;
      visited := 0;
      for i in text_range'range loop
        visited := visited + i;
      end loop;
      assert visited = 3 * first + 3 report "loop over the range" severity failure;
      n := 50;
    end loop;
  end procedure;
begin
  process
  begin
    wait for 1 ns;
    check("abc", "011", (7, 8, 9), 4);
    check("xyz", "100", (1, 2, 3), 11);
    report "PASS";
    wait;
  end process;
end architecture;


-- ==== be_h6_v09_names_extended ====
-- IEEE 1076-2008 16.2.5, 15.4.3: 'SIMPLE_NAME, 'PATH_NAME and
-- 'INSTANCE_NAME keep an extended identifier as written, its inner reverse
-- solidus doubled; a basic identifier is lower case; an instance of an
-- extended entity and architecture names both in 'INSTANCE_NAME. Gate BE
-- H6 LRM-risk probe v09 (found E1-E3). Vivado xsim 2025.2.1 deviates (it
-- leaves out case folding); the LRM values are asserted.
entity \Ext.E\ is
  generic (k : integer);
end entity;

architecture \A.x\ of \Ext.E\ is
  signal \a\\b\ : bit;
  signal MixedCase : bit;
  function label_of(n : integer) return string is
  begin
    case n is
      when 1 => return "\U.1\";
      when 2 => return "u2";
      when others => return "u3";
    end case;
  end function;
  constant l : string := label_of(k);
begin
  process
  begin
    assert \a\\b\'simple_name = "\a\\b\"
      report "FAIL: simple_name " & \a\\b\'simple_name severity failure;
    assert \a\\b\'path_name = ":v09_names_extended:" & l & ":\a\\b\"
      report "FAIL: path_name " & \a\\b\'path_name severity failure;
    assert \a\\b\'instance_name
        = ":v09_names_extended(t):" & l & "@\Ext.E\(\A.x\):\a\\b\"
      report "FAIL: instance_name " & \a\\b\'instance_name severity failure;
    assert MixedCase'simple_name = "mixedcase"
      report "FAIL: basic simple_name" severity failure;
    assert MixedCase'path_name = ":v09_names_extended:" & l & ":mixedcase"
      report "FAIL: basic path_name " & MixedCase'path_name severity failure;
    wait;
  end process;
end architecture;

entity v09_names_extended is
end entity;

architecture t of v09_names_extended is
begin
  \U.1\ : entity work.\Ext.E\ generic map (k => 1);
  U2 : entity work.\Ext.E\ generic map (k => 2);
  U3 : entity work.\Ext.E\(\A.x\) generic map (k => 3);
  process
  begin
    wait for 1 ns;
    report "PASS";
    wait;
  end process;
end architecture;


-- ==== be_h6_s11_nested_record_ext ====
-- IEEE 1076-2008 15.4.3, 8.3, 5.3.3: selected names through extended record
-- element names, nested and under an index, read and assigned (gate BE H6
-- LRM-risk probe s11). Vivado xsim 2025.2.1 prints the same values.
entity be_h6_s11_nested_record_ext is end entity;
architecture t of be_h6_s11_nested_record_ext is
  type inner is record \A.b\ : integer; c : integer; \D\ : integer; end record;
  type outer is record \E.f\ : inner; g : inner; h : integer; end record;
  type arr is array (0 to 1) of outer;
  signal s : outer := (\E.f\ => (\A.b\ => 1, c => 2, \D\ => 3), g => (\A.b\ => 4, c => 5, \D\ => 6), h => 7);
  signal a : arr := (others => ((\A.b\ => 11, c => 12, \D\ => 13), (\A.b\ => 14, c => 15, \D\ => 16), 17));
begin
  process
    variable v : outer;
  begin
    v := s;
    v.\E.f\.c := 22;
    v.g.\A.b\ := 44;
    wait for 1 ns;
    if s.\E.f\.\A.b\ = 1 and s.\E.f\.c = 2 and s.\E.f\.\D\ = 3
       and s.g.\A.b\ = 4 and s.g.c = 5 and s.h = 7
       and a(1).\E.f\.c = 12 and a(0).g.\D\ = 16
       and v.\E.f\.c = 22 and v.g.\A.b\ = 44 and v.\E.f\.\A.b\ = 1 then
      report "PASS";
    else
      report "FAIL: s=" & integer'image(s.\E.f\.\A.b\) & "," & integer'image(s.\E.f\.c)
        & "," & integer'image(s.\E.f\.\D\) & "," & integer'image(s.g.\A.b\)
        & "," & integer'image(s.g.c) & "," & integer'image(s.h)
        & " a=" & integer'image(a(1).\E.f\.c) & "," & integer'image(a(0).g.\D\)
        & " v=" & integer'image(v.\E.f\.c) & "," & integer'image(v.g.\A.b\)
        & "," & integer'image(v.\E.f\.\A.b\);
    end if;
    wait;
  end process;
end architecture;


-- ==== bf_vhdl_nested_array_shapes_forwarded ====
-- An array of arrays of unconstrained vectors passed on from one procedure to another and to a function takes
-- its index ranges from each call's actual (IEEE 1076-2008 4.2.2.2, 5.3.2.2), also when calls with different
-- numbers of rows follow each other.
library ieee;
use ieee.std_logic_1164.all;
use ieee.numeric_std.all;

package bf_vhdl_nested_array_shapes_forwarded_pkg is
  type pair_t is array (natural range <>) of unsigned;
  type pairs_t is array (natural range <>) of pair_t;
  function within(value : unsigned; ranges : pairs_t) return boolean;
  procedure check(value : in unsigned; ranges : in pairs_t; expected : in boolean);
  procedure check(value : in std_logic_vector; ranges : in pairs_t; expected : in boolean);
end package;

package body bf_vhdl_nested_array_shapes_forwarded_pkg is
  function within(value : unsigned; ranges : pairs_t) return boolean is
  begin
    for i in ranges'range loop
      if value >= ranges(i)(0) and value <= ranges(i)(1) then
        return true;
      end if;
    end loop;
    return false;
  end function;

  procedure check(value : in unsigned; ranges : in pairs_t; expected : in boolean) is
  begin
    assert within(value, ranges) = expected
      report integer'image(to_integer(value)) & " in " & integer'image(ranges'length) & " ranges, first "
        & to_hstring(ranges(0)(0)) & " to " & to_hstring(ranges(0)(1))
      severity failure;
  end procedure;

  procedure check(value : in std_logic_vector; ranges : in pairs_t; expected : in boolean) is
  begin
    check(unsigned(value), ranges, expected);
  end procedure;
end package body;

library ieee;
use ieee.std_logic_1164.all;
use ieee.numeric_std.all;
use work.bf_vhdl_nested_array_shapes_forwarded_pkg.all;

entity bf_vhdl_nested_array_shapes_forwarded is
end entity;

architecture test of bf_vhdl_nested_array_shapes_forwarded is
  constant one : pairs_t(0 to 0)(0 to 1)(3 downto 0) := (0 => (x"0", x"3"));
  constant two : pairs_t(0 to 1)(0 to 1)(3 downto 0) := ((x"0", x"3"), (x"7", x"B"));
  constant three : pairs_t(0 to 2)(0 to 1)(7 downto 0) := ((x"01", x"03"), (x"20", x"30"), (x"F0", x"FE"));
begin
  process
    variable v : std_logic_vector(3 downto 0);
    variable w : std_logic_vector(7 downto 0);
  begin
    for i in 0 to 15 loop
      v := std_logic_vector(to_unsigned(i, 4));
      check(v, one, i <= 3);
      check(v, two, i <= 3 or (i >= 7 and i <= 11));
      check(v, (0 => (x"0", x"3")), i <= 3);
      check(v, ((x"0", x"3"), (x"7", x"B")), i <= 3 or (i >= 7 and i <= 11));
      check(unsigned(v), ((x"0", x"3"), (x"7", x"B")), i <= 3 or (i >= 7 and i <= 11));
    end loop;
    for i in 0 to 255 loop
      w := std_logic_vector(to_unsigned(i, 8));
      check(w, three, (i >= 1 and i <= 3) or (i >= 32 and i <= 48) or (i >= 240 and i <= 254));
    end loop;
    report "PASS";
    wait;
  end process;
end architecture;


-- ==== bf_vhdl_nested_member_dynamic_index ====
-- IEEE 1076-2008 8.3, 8.4: an element nested below a record field of an
-- array element selected by a dynamic index (`v(i).f(3)(j)`,
-- `v(i).f(j)(j + 2)`) is written in that element of that field only, for
-- an ascending or descending array of records with or without a STRING
-- field, and read back from the same place; also when every index below
-- the field is static (`v(i).w(1)(2)`, `v(i).b(3)(4)`), and for a slice
-- below the field (`v(i).b(j)(3 downto 0)`), of variables and signals.
library ieee;
use ieee.std_logic_1164.all;

entity bf_vhdl_nested_member_dynamic_index is
end entity;

architecture sim of bf_vhdl_nested_member_dynamic_index is
  type bytes is array (1 to 3) of std_logic_vector(7 downto 0);
  type rec is record
    a : integer;
    b : bytes;
    s : string(1 to 4);
  end record;
  type rarr is array (natural range <>) of rec;
  type rec2 is record
    a : integer;
    b : bytes;
  end record;
  type rarr2 is array (6 downto 3) of rec2;
  type words is array (0 to 1) of bytes;
  type rec3 is record
    a : integer;
    b : bytes;
    w : words;
  end record;
  type rarr3 is array (3 to 6) of rec3;
  constant zero3 : rec3 := (0, (others => x"00"), (others => (others => x"00")));
  signal sg : rarr3 := (others => zero3);

  function img(b : bytes) return string is
  begin
    return to_hstring(b(1)) & to_hstring(b(2)) & to_hstring(b(3));
  end function;

  procedure check(got, want : string) is
  begin
    assert got = want report "got " & got & " want " & want severity failure;
  end procedure;
begin
  process
    variable rs : rarr(3 to 6) := (others => (0, (others => x"00"), "...."));
    variable r2 : rarr2 := (others => (0, (others => x"00")));
    variable j : integer := 1;
    variable k : integer := 4;
    variable r3 : rarr3 := (others => zero3);
  begin
    rs(k + 2).b(3)(j) := '1';
    rs(k + 1).b(j)(j + 2) := '1';
    rs(4).b(j + 1)(3) := '1';
    rs(k - 1).b(j + 2)(7) := '1';
    r2(k + 2).b(3)(j) := '1';
    r2(k + 1).b(j)(j + 2) := '1';
    r2(4).b(j + 1)(3) := '1';
    r2(k - 1).b(j + 2)(7) := '1';
    check(img(rs(3).b) & img(rs(4).b) & img(rs(5).b) & img(rs(6).b),
      "000080" & "000800" & "080000" & "000002");
    check(img(r2(3).b) & img(r2(4).b) & img(r2(5).b) & img(r2(6).b),
      "000080" & "000800" & "080000" & "000002");
    for i in 3 to 6 loop
      check(integer'image(rs(i).a) & rs(i).s & integer'image(r2(i).a), "0....0");
    end loop;
    assert rs(k + 2).b(3)(j) = '1' and rs(k + 1).b(j)(j + 2) = '1'
      and rs(k + 1).b(j)(j + 1) = '0' and r2(k + 2).b(3)(j) = '1'
      and r2(k - 1).b(j + 2)(7) = '1'
      report "read back" severity failure;
    r3(k).w(1)(2) := x"5A";
    r3(k + 1).b(3)(4) := '1';
    r3(k + 2).b(j)(3 downto 0) := "1010";
    r3(k - 1).w(1)(2)(4 downto 1) := x"F";
    sg(k).w(1)(2) <= x"5A";
    sg(k + 1).b(3)(4) <= '1';
    sg(k + 2).b(j)(3 downto 0) <= "1010";
    wait for 1 ns;
    check(img(r3(3).b) & img(r3(3).w(0)) & img(r3(3).w(1)), "000000" & "000000" & "001E00");
    check(img(r3(4).b) & img(r3(4).w(0)) & img(r3(4).w(1)), "000000" & "000000" & "005A00");
    check(img(r3(5).b) & img(r3(5).w(0)) & img(r3(5).w(1)), "000010" & "000000" & "000000");
    check(img(r3(6).b) & img(r3(6).w(0)) & img(r3(6).w(1)), "0A0000" & "000000" & "000000");
    check(img(sg(3).b) & img(sg(3).w(1)), "000000" & "000000");
    check(img(sg(4).b) & img(sg(4).w(1)), "000000" & "005A00");
    check(img(sg(5).b) & img(sg(5).w(1)), "000010" & "000000");
    check(img(sg(6).b) & img(sg(6).w(1)), "0A0000" & "000000");
    report "PASS";
    wait;
  end process;
end architecture;


-- ==== bf_vhdl_nested_out_formal_logic_generic_range ====
-- An unassigned out formal of a procedure declared in a process starts at
-- the left bound of its subtype (IEEE 1076-2008 6.4.2.3, 14.6 b) 5)): a
-- STD_ULOGIC or STD_LOGIC range whose left bound is a generic or a
-- constant is known when the design is elaborated.
library ieee;
use ieee.std_logic_1164.all;

entity bf_vhdl_nested_out_formal_logic_generic_range is
  generic (gs : std_ulogic := 'Z'; gl : std_logic := 'W');
end entity;

architecture sim of bf_vhdl_nested_out_formal_logic_generic_range is
  constant ks : std_ulogic := 'L';
  constant kg : std_ulogic := gs;
begin
  process
    procedure np(a : out std_ulogic range gs to 'H'; b : out std_logic range gl to 'H';
                 c : out std_ulogic range ks to 'H'; d : out std_ulogic range kg to 'H') is
    begin
    end procedure;
    variable va, vc, vd : std_ulogic := '0';
    variable vb : std_logic := '0';
  begin
    np(va, vb, vc, vd);
    assert va = 'Z' report "generic std_ulogic: " & std_ulogic'image(va) severity failure;
    assert vb = 'W' report "generic std_logic: " & std_logic'image(vb) severity failure;
    assert vc = 'L' report "constant: " & std_ulogic'image(vc) severity failure;
    assert vd = 'Z' report "generic-valued constant: " & std_ulogic'image(vd) severity failure;
    report "PASS";
    wait;
  end process;
end architecture;


-- ==== bf_vhdl_nested_out_formal_runtime_ranges ====
-- A scalar out formal starts at the left bound of its subtype in each call
-- (IEEE 1076-2008 6.4.2.3, 14.6 b) 5)): also when the procedure is declared
-- in a function and the range names that function's formal, directly or
-- through 'RANGE of one of its arrays.
entity bf_vhdl_nested_out_formal_runtime_ranges is
end entity;

architecture sim of bf_vhdl_nested_out_formal_runtime_ranges is
  type col is (red, green, blue, black, white);
  type ia is array (bit range <>) of integer;

  function by_formal(c : col) return col is
    variable v : col := white;
    procedure q(o : out col range c to white) is
    begin
    end procedure;
  begin
    q(v);
    return v;
  end function;

  function by_attribute(c : bit) return bit is
    variable la : ia(c to '1');
    procedure np(o : out bit range la'range) is
    begin
    end procedure;
    variable v : bit := '0';
  begin
    np(v);
    return v;
  end function;
begin
  process
    variable c : col := green;
  begin
    assert by_formal(green) = green and by_formal(black) = black
      report "FAIL formal " & col'image(by_formal(green)) severity failure;
    wait for 1 ns;
    c := blue;
    assert by_formal(c) = blue report "FAIL variable" severity failure;
    assert by_attribute('1') = '1' and by_attribute('0') = '0'
      report "FAIL attribute" severity failure;
    report "PASS";
    wait;
  end process;
end architecture;


-- ==== bf_vhdl_nested_out_formal_static_enumeration_range ====
-- An unassigned out formal starts at the left bound of its subtype (IEEE
-- 1076-2008 6.4.2.3, 14.6 b) 5)): for a procedure declared in a process
-- or a function, an enumeration range whose bounds are literals,
-- generics, constants or a 'RANGE is known when the design is elaborated.
package bf_vhdl_nested_out_formal_static_enumeration_range_pkg is
  type col is (red, green, blue, black, white);
  constant pc : col := blue;
  type ca is array (col range <>) of integer;
  constant ka : ca(green to black) := (1, 2, 3);
end package;

use work.bf_vhdl_nested_out_formal_static_enumeration_range_pkg.all;

entity bf_vhdl_nested_out_formal_static_enumeration_range is
  generic (gc : col := green);
end entity;

architecture sim of bf_vhdl_nested_out_formal_static_enumeration_range is
  function image(c : col) return string is
  begin
    return col'image(c) & " ";
  end function;
  function f return string is
    procedure np(o : out col range gc to white; q : out col range pc to white;
                 r : out col range ka'range; s : out character range 'm' to 'z';
                 t : out boolean range true to true) is
    begin
    end procedure;
    variable c1, c2, c3 : col := red;
    variable ch : character := 'a';
    variable b : boolean := false;
  begin
    np(c1, c2, c3, ch, b);
    return image(c1) & image(c2) & image(c3) & ch & " " & boolean'image(b);
  end function;
begin
  process
    procedure pp(o : out character range 'm' to 'z') is
    begin
    end procedure;
    variable ch : character := 'a';
  begin
    pp(ch);
    assert ch = 'm' report "process procedure: " & ch severity failure;
    assert f = "green blue green m true"
      report "function procedure: " & f severity failure;
    report "PASS";
    wait;
  end process;
end architecture;


-- ==== bf_vhdl_nested_variable_parts ====
-- Parts of a variable below record elements of array elements as assignment targets, out and inout actuals and
-- READ targets: each index evaluated once, the other parts unchanged (IEEE 1076-2008 4.2.2.2, 8.3-8.5, 10.6.2.1).
library std;
use std.textio.all;
entity bf_vhdl_nested_variable_parts is end entity;
architecture sim of bf_vhdl_nested_variable_parts is
  type bin is record
    hits : natural;
    values : integer_vector(0 to 2);
  end record;
  type bins is array (natural range <>) of bin;
  type point is record
    count : natural;
    cross : bins(0 to 1);
    mask : bit_vector(3 downto 0);
  end record;
  type points is array (natural range <>) of point;
  constant blank : point := (0, (others => (0, (others => 0))), "0000");
  procedure set(variable v : out integer; n : integer) is
  begin
    v := n;
  end procedure;
  procedure add(variable v : inout integer; n : integer) is
  begin
    v := v + n;
  end procedure;
  procedure ones(variable v : out bit_vector) is
  begin
    v := (v'range => '1');
  end procedure;
begin
  process
    variable calls : natural := 0;
    impure function next_call(value : natural) return natural is
    begin
      calls := calls + 1;
      return value;
    end function;
    variable p, q : points(0 to 1) := (others => blank);
    variable i, j : natural := 1;
    variable l : line;
    procedure runtime_bounds(n : natural) is
      variable r : points(0 to n - 1) := (others => blank);
      variable t : line;
    begin
      r(i).cross(j).values(i) := 4;
      add(r(next_call(1)).cross(next_call(1)).values(next_call(1)), 5);
      set(r(0).cross(1).hits, 7);
      ones(r(i).mask);
      ones(r(0).mask(2 downto 1));
      write(t, string'("31 1010 8"));
      read(t, r(0).cross(i).values(2));
      read(t, r(i).mask);
      read(t, r(i).count);
      assert calls = 3 and r(1).cross(1).values = (0, 9, 0) and r(0).cross(1) = (7, (0, 0, 31)) severity failure;
      assert r(1).mask = "1010" and r(0).mask = "0110" and r(1).count = 8 and r(0).count = 0 severity failure;
    end procedure;
  begin
    p(i).cross(0).hits := 5;
    p(i).cross(j).values(i) := 6;
    p(i).mask(2 downto 1) := "11";
    p(0).cross(j).values := (1, 2, 3);
    p(i - 1).cross(j - 1).values(1 to 2) := (8, 9);
    assert p(1).cross(0) = (5, (0, 0, 0)) and p(1).cross(1) = (0, (0, 6, 0)) severity failure;
    assert p(1).mask = "0110" and p(0).cross(1) = (0, (1, 2, 3)) and p(0).cross(0) = (0, (0, 8, 9)) severity failure;
    p(next_call(1)).cross(next_call(1)).values(next_call(2)) := 11;
    assert calls = 3 and p(1).cross(1).values = (0, 6, 11) severity failure;
    calls := 0;
    q(1).cross(1).values := (1, 1, 1);
    add(q(next_call(1)).cross(next_call(1)).values(next_call(2)), 41);
    assert calls = 3 and q(1).cross(1).values = (1, 1, 42) severity failure;
    set(q(i).cross(0).hits, 12);
    set(q(1).cross(0).values(1), 13);
    assert q(1).cross(0) = (12, (0, 13, 0)) severity failure;
    ones(q(i).mask);
    ones(q(0).mask(2 downto 1));
    ones(q(i - 1).mask(i downto 0));
    assert q(1).mask = "1111" and q(0).mask = "0111" severity failure;
    -- The index of an out actual is the one at the call, though the procedure changes it.
    i := 0;
    set(p(i).cross(i).values(i), 77);
    add(i, 1);
    assert p(0).cross(0).values = (77, 8, 9) severity failure;
    write(l, string'("21 1001 22"));
    read(l, p(i).cross(i).values(0));
    read(l, p(i).mask);
    read(l, p(0).cross(i).hits);
    assert p(1).cross(1).values = (21, 6, 11) and p(1).mask = "1001" and p(0).cross(1).hits = 22 severity failure;
    calls := 0;
    runtime_bounds(2);
    report "PASS";
    wait;
  end process;
end architecture;
