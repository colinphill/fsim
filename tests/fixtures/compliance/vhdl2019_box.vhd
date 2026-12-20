-- fsim: top=e5_access_variable_formal_impure_2019(test) top=f1_aggregate_actual_length(a) top=vhdl_anonymous_interface_types(sim) top=vhdl_base_attribute_object_prefix_2019(test) top=be1_vhdl2019_file_state_origin_objects(a) top=be1_vhdl2019_variable_port_per_instance(a) top=be_f_be20_block_actual_scope(t) top=be_f_be21_view_parts_modes(t) top=be_v28_block_view_array_parts(t) top=k3_block_port_group_record(a) top=k4_block_box_default(a) top=k3_box_default_bindings_cfg top=k3_box_integer_component top=k4_box_default_alias(a) top=k4_box_default_declaration_body(a) top=d8_call_generic_map_instance(a) top=vhdl_case_choice_reflection_class_2019(sim) top=d8_conditional_universal(test) top=k4_config_generic_subprogram_cfg top=e8b_psl_parameterless_names(a) std=2019
-- SPDX-License-Identifier: Apache-2.0
-- Topic file: 20 self-checking designs, each run as its own top (run_compliance.cmake).

-- ==== e5_access_variable_formal_impure_2019 ====
-- IEEE 1076-2019 4.2.2.1, 6.5.2: a formal of mode inout of an impure
-- function with no class is an interface variable (variable is assumed),
-- which may be of an access type; so is a formal of class variable written
-- with mode in. Vivado xsim 2025.2.1 (xvhdl --2019) accepts it and prints:
--   length 2 3
--   PASS
entity e5_access_variable_formal_impure_2019 is
end entity;

architecture test of e5_access_variable_formal_impure_2019 is
  type uap is access bit_vector;
  impure function g(y : inout uap) return integer is
  begin
    return y'length;
  end function;
  impure function h(variable p : in uap) return integer is
  begin
    return p'length;
  end function;
begin
  process
    variable v : uap := new bit_vector'("10");
    variable w : uap := new bit_vector'("101");
  begin
    report "length " & integer'image(g(v)) & " " & integer'image(h(w));
    report "PASS";
    wait;
  end process;
end architecture;


-- ==== f1_aggregate_actual_length ====
-- An aggregate actual of an unconstrained array formal (IEEE 1076-2019
-- 4.2.2.2, 9.3.3): every element association whose expression is of the
-- element type is one element of the element subtype (a universal_integer
-- literal converts to the 64-bit INTEGER of VHDL-2019, 5.2.3.1, 9.3.6); an
-- expression of the aggregate's own type is a slice of it (9.3.3.1).
entity f1_aggregate_actual_length is
end entity;

architecture a of f1_aggregate_actual_length is
    type ints is array (natural range <>) of integer;

    function joined (l, r : integer_vector) return integer_vector is
    begin
        return l & r;
    end function;

    function joined_ints (l, r : ints) return ints is
    begin
        return l & r;
    end function;

    function size (v : integer_vector) return natural is
    begin
        return v'length;
    end function;
begin
    process
        variable va : integer_vector(0 to 1) := (1, 2);
        variable x : integer_vector(0 to 3);
        variable y : ints(0 to 3);
    begin
        assert joined((1, 2), (3, 4))'length = 4 report "agg & agg length" severity failure;
        assert joined(va, (3, 4))'length = 4 report "var & agg length" severity failure;
        assert joined((3, 4), va)'length = 4 report "agg & var length" severity failure;
        x := joined((1, 2), (3, 4));
        assert x = (1, 2, 3, 4) report "agg & agg value" severity failure;
        assert size(joined((5, 6), (7, 8, 9))) = 5 report "size of joined" severity failure;
        assert joined(va, (3 => 3, 4 => 4))'length = 4 report "named agg length" severity failure;
        assert size((va, 3)) = 3 report "slice association" severity failure;
        y := joined_ints((10, 20), (30, 40));
        assert y = (10, 20, 30, 40) report "declared array value" severity failure;
        report "PASS";
        wait;
    end process;
end architecture;


-- ==== vhdl_anonymous_interface_types_20261127 ====
-- IEEE 1076-2019 6.4.2.1, 6.5.2, 6.5.7.1, 5.8.2, 5.8.5, 9.3.6: each object
-- of an interface declaration written with an unspecified type indication
-- has an anonymous type of its own, inferred from its actual: LEFT and
-- RIGHT of one identifier list take an INTEGER and a BOOLEAN actual; a
-- formal's own operations (VALUE + 1, VALUE - 1, relational, "=", the
-- implicit MINIMUM and MAXIMUM of 5.2.6) apply; conversion to INTEGER gives
-- its value to INTEGER contexts. Values
-- from the LRM (not verified on a commercial simulator: Vivado xsim
-- 2025.2.1 analyzes this source but its xelab stops with SIGSEGV on every
-- subprogram with an unspecified-type parameter; it takes an identifier
-- list as one type, so it rejects BOTH(INTEGER, BOOLEAN)).
entity anonymous_pair is
  port (
    left, right : in type is range <>;
    result : out integer);
end entity;

architecture rtl of anonymous_pair is
begin
  result <= integer(left) + integer(right);
end architecture;

entity vhdl_anonymous_interface_types is
end entity;

architecture sim of vhdl_anonymous_interface_types is
  function pair(left, right : type is range <>) return integer is
  begin
    return integer(left) + integer(right);
  end function;
  function smaller(value : type is range <>) return integer is
  begin
    if value < value + 1 then
      return integer(value - 1);
    end if;
    return integer(value);
  end function;
  function least(value : type is range <>) return integer is
  begin
    return integer(minimum(value, value - 1));
  end function;
  function most(value : type is range <>) return integer is
  begin
    return integer(maximum(value, value - 1));
  end function;
  procedure increment(variable value : inout type is range <>) is
  begin
    value := value + 1;
  end procedure;
  function both(left, right : type is private) return boolean is
  begin
    return left = left and right = right;
  end function;
  signal integer_value : integer := 1;
  signal boolean_value : boolean := true;
  signal a : integer := 2;
  signal b : integer := 3;
  signal sum : integer := 0;
begin
  u: entity work.anonymous_pair port map (left => a, right => b, result => sum);
  process
    variable failures : natural := 0;
    variable local : integer := 4;
  begin
    local := pair(local, local);
    if local /= 8 then failures := failures + 1; end if;
    increment(local);
    if local /= 9 then failures := failures + 1; end if;
    local := smaller(local);
    if local /= 8 then failures := failures + 1; end if;
    if least(local) /= 7 then failures := failures + 1; end if;
    if most(local) /= 8 then failures := failures + 1; end if;
    if not both(integer_value, boolean_value) then failures := failures + 1; end if;
    wait for 1 ns;
    if sum /= 5 then failures := failures + 1; end if;
    if failures = 0 then
      report "PASS";
    else
      report "FAIL " & integer'image(failures) severity error;
    end if;
    wait;
  end process;
end architecture;


-- ==== vhdl_base_attribute_object_prefix_2019 ====
-- IEEE 1076-2019 16.2.2: the prefix of P'BASE may be "appropriate for an
-- object with type or subtype T": S'BASE of a signal S of the subtype WARM
-- denotes WARM's base type COLOR, and V'BASE of a variable of the subtype
-- SMALL denotes INTEGER.
entity vhdl_base_attribute_object_prefix_2019 is
end entity;

architecture test of vhdl_base_attribute_object_prefix_2019 is
  type color is (red, green, blue, white);
  subtype warm is color range green to blue;
  signal s : warm;
begin
  process
    subtype small is integer range 6 to 7;
    variable v : small;
  begin
    assert s'base'high = white report "s'base'high" severity failure;
    assert s'base'low = red report "s'base'low" severity failure;
    assert v'base'low = integer'low report "v'base'low" severity failure;
    report "PASS";
    wait;
  end process;
end architecture;


-- ==== be1_vhdl2019_file_state_origin_objects ====
-- IEEE 1076-2019 16.3, 5.3.3.2: FILE_OPEN_STATE, FILE_ORIGIN_KIND and
-- RANGE_DIRECTION are enumeration types of STD.STANDARD; objects of them
-- hold their literals and 'IMAGE gives the literal (16.2.2). The printed
-- standard names the direction type RANGE_DIRECTION (IEEE's shipped
-- standard.vhdl says DIRECTION; owner 11-30: the printed text wins).
entity be1_vhdl2019_file_state_origin_objects is end;
architecture a of be1_vhdl2019_file_state_origin_objects is begin
  process
    variable s : file_open_state := state_closed;
    variable k : file_origin_kind := file_origin_begin;
    variable d : range_direction := descending;
  begin
    k := file_origin_end;
    assert file_open_state'image(s) = "state_closed"
      and file_origin_kind'image(k) = "file_origin_end"
      and file_origin_kind'image(file_origin_current) = "file_origin_current"
      and range_direction'image(ascending) = "ascending"
      and range_direction'image(d) = "descending"
      and state_open /= state_closed
      and file_origin_kind'pos(k) = 2
      report "FAIL" severity failure;
    report "PASS";
    wait;
  end process;
end;


-- ==== be1_vhdl2019_variable_port_per_instance ====
-- IEEE 1076-2019 6.5.2, 6.5.6.3: a variable port of a protected type
-- denotes the shared variable associated with it in that instance; two
-- instances of one entity bound to different shared variables update their
-- own actuals only.
package be1_vport_pkg is
  type tally is protected
    procedure add(n : integer);
    impure function value return integer;
  end protected tally;
end package be1_vport_pkg;

package body be1_vport_pkg is
  type tally is protected body
    variable total : integer := 0;
    procedure add(n : integer) is
    begin
      total := total + n;
    end procedure add;
    impure function value return integer is
    begin
      return total;
    end function value;
  end protected body tally;
end package body be1_vport_pkg;

library work;
use work.be1_vport_pkg.all;
entity be1_vport_user is
  generic (step : integer);
  port (variable t : inout tally);
end entity be1_vport_user;

architecture a of be1_vport_user is
begin
  process
  begin
    t.add(step);
    wait for 1 ns;
    t.add(step);
    wait;
  end process;
end architecture a;

library work;
use work.be1_vport_pkg.all;
entity be1_vhdl2019_variable_port_per_instance is
end entity be1_vhdl2019_variable_port_per_instance;

architecture a of be1_vhdl2019_variable_port_per_instance is
  shared variable left_tally, right_tally : tally;
begin
  u1 : entity work.be1_vport_user generic map (step => 3)
    port map (t => left_tally);
  u2 : entity work.be1_vport_user generic map (step => 5)
    port map (t => right_tally);
  process
  begin
    wait for 10 ns;
    if left_tally.value = 6 and right_tally.value = 10 then
      report "PASS";
    else
      report "FAIL: " & integer'image(left_tally.value) & " "
        & integer'image(right_tally.value) severity failure;
    end if;
    wait;
  end process;
end architecture a;


-- ==== be_f_be20_block_actual_scope ====
-- IEEE 1076-2008/2019 11.2: the actuals of a block header's port map are
-- evaluated in the context of the enclosing declarative region; an actual of
-- the port map never denotes a formal port of the same block (11.2 NOTE 2).
-- `port map (p => p)` associates the block port p with the enclosing signal
-- p, for an unconstrained vector port and a mode-view port (gate BE R4 found
-- F-BE-20; nvc issue1366 shape). Vivado xsim 2025.2.1 prints PASS.
entity be_f_be20_block_actual_scope is end entity;
architecture t of be_f_be20_block_actual_scope is
  type axis_t is record data : bit_vector; end record;
  type axis_arr_t is array (natural range <>) of axis_t;
  view s_axis_v of axis_t is data : out; end view;
  signal p : bit_vector(0 to 1);
  signal s_axis : axis_arr_t(0 to 1)(data(1 downto 0));
begin
  b1 : block
    port (p : out bit_vector);
    port map (p => p);
  begin
    process begin
      assert p'length = 2 report "b1 length" severity failure;
      p <= "10";
      wait;
    end process;
  end block;
  b2 : block
    port (s_axis : view (s_axis_v) of axis_arr_t);
    port map (s_axis => s_axis);
  begin
    process begin
      assert s_axis(1).data'length = 2 report "b2 length" severity failure;
      s_axis(1).data <= "10";
      s_axis(0).data <= "01";
      wait;
    end process;
  end block;
  process begin
    wait for 1 ns;
    assert p = "10" report "p" severity failure;
    assert s_axis(1).data = "10" and s_axis(0).data = "01"
      report "s_axis" severity failure;
    report "PASS";
    wait;
  end process;
end architecture;


-- ==== be_f_be21_view_parts_modes ====
-- IEEE 1076-2019 6.5.2, 6.5.7.1: a mode-view port associated part by part
-- drives only the actuals of its out, inout and buffer elements; the
-- actual of an in element keeps its own sources (here the testbench's
-- '1'). u: an entity's record view, its parts listed out of declaration
-- order; b1 and u2: a block's and an entity's array view whose element
-- view has an in and an out element, associated element by element (gate
-- BE R4 F-BE-21). Vivado xsim 2025.2.1 prints PASS.
package be_f_be21_view_parts_modes_pkg is
  type lane_t is record
    valid : bit;
    data  : bit_vector(3 downto 0);
    ready : bit;
  end record;
  view producer of lane_t is
    ready : in;
    data, valid : out;
  end view;
  type hs_t is record
    valid : bit;
    ready : bit;
  end record;
  type hs_arr_t is array (natural range <>) of hs_t;
  view hs_producer of hs_t is
    valid : out;
    ready : in;
  end view;
end package;
use work.be_f_be21_view_parts_modes_pkg.all;
entity be_f_be21_view_parts_modes_c is
  port (l : view producer);
end entity;
architecture a of be_f_be21_view_parts_modes_c is
begin
  l.valid <= l.ready;
  l.data <= "1010";
end architecture;
use work.be_f_be21_view_parts_modes_pkg.all;
entity be_f_be21_view_parts_modes_a is
  port (p : view (hs_producer) of hs_arr_t);
end entity;
architecture a of be_f_be21_view_parts_modes_a is
begin
  p(0).valid <= p(0).ready;
  p(1).valid <= not p(1).ready;
end architecture;
use work.be_f_be21_view_parts_modes_pkg.all;
entity be_f_be21_view_parts_modes is end entity;
architecture t of be_f_be21_view_parts_modes is
  signal v, r : bit;
  signal d : bit_vector(3 downto 0);
  signal s, e : hs_arr_t(0 to 1);
begin
  u : entity work.be_f_be21_view_parts_modes_c
    port map (l.READY => r, l.Data => d, l.valid => v);
  b1 : block
    port (p : view (hs_producer) of hs_arr_t);
    port map (p(0) => s(1), p(1) => s(0));
  begin
    p(0).valid <= p(0).ready;
    p(1).valid <= not p(1).ready;
  end block;
  u2 : entity work.be_f_be21_view_parts_modes_a
    port map (p(0) => e(0), p(1) => e(1));
  process begin
    r <= '1';
    s(0).ready <= '1';
    s(1).ready <= '1';
    e(0).ready <= '1';
    e(1).ready <= '0';
    wait for 1 ns;
    assert r = '1' and v = '1' and d = "1010" report "u" severity failure;
    assert s(0).ready = '1' and s(1).ready = '1' report "b1 ready"
      severity failure;
    assert s(1).valid = '1' and s(0).valid = '0' report "b1 valid"
      severity failure;
    assert e(0).ready = '1' and e(1).ready = '0' report "u2 ready"
      severity failure;
    assert e(0).valid = '1' and e(1).valid = '1' report "u2 valid"
      severity failure;
    report "PASS";
    wait;
  end process;
end architecture;


-- ==== be_v28_block_view_array_parts ====
-- IEEE 1076-2019 6.5.2, 6.5.6.3, 6.5.7.1, 11.2: a block's mode-view port of
-- an unconstrained array of records whose element `data` is unconstrained,
-- associated element by element, takes its index range and the element's
-- constraint from its actuals, which are evaluated in the enclosing region
-- (`s_axis(0) => s_axis(0)` names the architecture's signal, never the
-- port); the block's port map binds by the rules of an instance's (gate BE
-- R4 V28, nvc issue1366). b1 uses the formal's own name for the actual, b2
-- another signal. Vivado xsim 2025.2.1 prints PASS.
entity be_v28_block_view_array_parts is end entity;
architecture t of be_v28_block_view_array_parts is
  type axis_t is record data : bit_vector; end record;
  type axis_arr_t is array (natural range <>) of axis_t;
  view s_axis_v of axis_t is
    data : out;
  end view;
  signal s_axis : axis_arr_t(0 to 1)(data(1 downto 0));
  signal t_axis : axis_arr_t(0 to 1)(data(2 downto 0));
begin
  b1 : block
    port (s_axis : view (s_axis_v) of axis_arr_t);
    port map (s_axis(0) => s_axis(0), s_axis(1) => s_axis(1));
  begin
    process begin
      assert s_axis'length = 2 and s_axis(1).data'length = 2
        report "b1 lengths" severity failure;
      s_axis(1).data <= "10";
      s_axis(0).data <= "01";
      wait;
    end process;
  end block;
  b2 : block
    port (p : view (s_axis_v) of axis_arr_t);
    port map (p(0) => t_axis(1), p(1) => t_axis(0));
  begin
    process begin
      assert p'length = 2 and p(0).data'length = 3
        report "b2 lengths" severity failure;
      p(0).data <= "110";
      p(1).data <= "011";
      wait;
    end process;
  end block;
  process begin
    wait for 1 ns;
    assert s_axis(1).data = "10" and s_axis(0).data = "01"
      report "s_axis" severity failure;
    assert t_axis(1).data = "110" and t_axis(0).data = "011"
      report "t_axis" severity failure;
    report "PASS";
    wait;
  end process;
end architecture;


-- ==== k3_block_port_group_record ====
-- IEEE 1076-2019 11.2, 6.5.7.1, 6.5.2: a block's mode-view port associated
-- element by element. Each formal part `l.e` selects the element of the
-- port's record type whose identifier is e (8.3, 15.4: any letter case),
-- in whatever order the port map lists them; a further selector selects
-- into an element with a record view of its own. Each actual is the signal
-- its name denotes.
package k3_block_port_group_record_pack is
  type lane_t is record
    valid : bit;
    data  : bit_vector(3 downto 0);
    ready : bit;
  end record;
  type pair_t is record
    ack : bit;
    one : lane_t;
  end record;
  view producer of lane_t is
    ready : in;
    data, valid : out;
  end view;
  view pair_v of pair_t is
    ack : in;
    one : view producer;
  end view;
end package;

use work.k3_block_port_group_record_pack.all;
entity k3_block_port_group_record is
end entity;

architecture a of k3_block_port_group_record is
  signal v, r : bit;
  signal d : bit_vector(3 downto 0);
  signal ack, one_valid, one_ready : bit;
  signal one_data : bit_vector(3 downto 0);
begin
  flat : block
    port (l : view producer);
    port map (l.READY => r, l.Data => d, l.valid => v);
  begin
    l.valid <= l.ready;
    l.data <= "1010";
  end block;

  nested : block
    port (p : view pair_v);
    port map (p.one.Ready => one_ready, p.ACK => ack, p.one.data => one_data,
              p.One.valid => one_valid);
  begin
    p.one.valid <= p.ack;
    p.one.data <= "0110" when p.one.ready = '1' else "0000";
  end block;

  process
  begin
    r <= '1';
    ack <= '1';
    one_ready <= '1';
    wait for 1 ns;
    assert v = '1' report "flat valid" severity failure;
    assert d = "1010" report "flat data" severity failure;
    assert one_valid = '1' report "nested valid" severity failure;
    assert one_data = "0110" report "nested data" severity failure;
    report "PASS";
    wait;
  end process;
end architecture;


-- ==== k4_block_box_default ====
-- IEEE 1076-2019 11.2, 6.5.6.2, 6.5.7.2: the formal generic subprograms of a
-- block header. Analysis decides each actual where the generic map is
-- written (gate BD2 K4), as for an entity or component instantiation; the
-- profile of a formal is read with the generic type T replaced by its
-- actual INTEGER:
--   g       associated with a named actual (TRIPLE);
--   bump    `is <>`, left unassociated: the subprogram with the formal's
--           designator and a conforming profile directly visible at the
--           place of the generic association list, the actuals of a block
--           header being evaluated in the enclosing declarative region
--           (11.2): BUMP of the architecture, not the block's own BUMP;
--   "+"     `is <>`: no user-declared "+" on INTEGER is visible, so the
--           predefined operator of INTEGER (9.2.5);
--   img     a subprogram-name default (IMAGE_OF);
--   h       `is <>` associated with open: the box default as well;
--   val     `is <>` with a result of a type that is not generic.
-- Block `nested` repeats a box default inside block `outer`, whose own BUMP
-- (x + 70) hides the architecture's there (12.3).
entity k4_block_box_default is
end entity;

architecture a of k4_block_box_default is
    function bump (x : integer) return integer is
    begin
        return x + 1;
    end function;
    function triple (x : integer) return integer is
    begin
        return 3 * x;
    end function;
    function image_of (x : integer) return string is
    begin
        return "<" & integer'image(x) & ">";
    end function;
    function h (x : integer) return integer is
    begin
        return x - 2;
    end function;
    function val (x : integer) return integer is
    begin
        return x;
    end function;
    signal r_g, r_bump, r_plus, r_h, r_nested : integer := 0;
    signal r_img : string(1 to 3) := (others => ' ');
begin
    outer : block is
        generic (type t;
                 function g (x : t) return t;
                 function bump (x : t) return t is <>;
                 function "+" (l, r : t) return t is <>;
                 function img (x : t) return string is image_of;
                 function h (x : t) return t is <>;
                 function val (x : t) return integer is <>;
                 v : t);
        generic map (t => integer, g => triple, h => open, v => 5);
        function bump (x : integer) return integer is
        begin
            return x + 70;
        end function;
    begin
        r_g <= val(g(v));
        r_bump <= val(bump(v));
        r_plus <= val(v + v);
        r_img <= img(v);
        r_h <= val(h(v));

        nested : block is
            generic (function bump (x : integer) return integer is <>; n : integer);
            generic map (n => 1);
        begin
            r_nested <= bump(n);
        end block;
    end block;

    -- Each check stops the run with severity failure when it fails.
    check : process
    begin
        wait for 1 ns;
        assert r_g = 15 report "named actual: " & integer'image(r_g) severity failure;
        assert r_bump = 6 report "box default: " & integer'image(r_bump) severity failure;
        assert r_plus = 10 report "predefined box default: " & integer'image(r_plus)
            severity failure;
        assert r_img = "<5>" report "name default: " & r_img severity failure;
        assert r_h = 3 report "open box default: " & integer'image(r_h) severity failure;
        assert r_nested = 71 report "nested box default: " & integer'image(r_nested)
            severity failure;
        report "PASS";
        wait;
    end process;
end architecture;


-- ==== k3_box_default_bindings ====
-- IEEE 1076-2019 6.5.6.2: a formal generic subprogram with a box default
-- (`is <>`) left unassociated denotes the subprogram with the same designator
-- and a conforming profile directly visible at the place of the generic
-- association list. Each instance below reaches the entity's formal F in a
-- different way:
--   direct        entity instantiation (11.7.1), map written at the instance;
--   by_default    component instantiation, the component's local F a box
--                 default decided at the instance, the entity's F associated
--                 with the local F by the default binding (7.3.3);
--   by_cfg        the same component configured by the configuration
--                 declaration (7.3.2.2: its binding indication has no generic
--                 map, so the default generic map aspect is assumed, 7.3.3);
--   by_cfg_unit   a `configuration` instantiation (11.7.1): its map
--                 associates the formals of the configuration's entity.
-- Every instance is in block B, whose own F (x + 70) hides the architecture's
-- F (x + 10) there (12.3: a homograph in an inner region hides the outer
-- one), so each F(1) is 71.
package k3_box_pkg is
  type word is range 0 to 1000;
end package;

use work.k3_box_pkg.all;
entity k3_box_child is
  generic (function f (x : word) return word is <>);
  port (o : out word);
end entity;

architecture a of k3_box_child is
begin
  o <= f(1);
end architecture;

configuration k3_box_child_cfg of k3_box_child is
  for a
  end for;
end configuration;

use work.k3_box_pkg.all;
entity k3_box_default_bindings is
end entity;

architecture t of k3_box_default_bindings is
  function f (x : word) return word is
  begin
    return x + 10;
  end function;
  component k3_box_child is
    generic (function f (x : word) return word is <>);
    port (o : out word);
  end component;
  signal s_direct, s_default, s_cfg, s_cfg_unit : word;
begin
  b : block
    function f (x : word) return word is
    begin
      return x + 70;
    end function;
  begin
    direct : entity work.k3_box_child(a) port map (o => s_direct);
    by_default : k3_box_child port map (o => s_default);
    by_cfg : k3_box_child port map (o => s_cfg);
    by_cfg_unit : configuration work.k3_box_child_cfg port map (o => s_cfg_unit);
  end block;

  process
  begin
    wait for 1 ns;
    assert s_direct = 71 report "direct: " & word'image(s_direct) severity failure;
    assert s_default = 71 report "by_default: " & word'image(s_default) severity failure;
    assert s_cfg = 71 report "by_cfg: " & word'image(s_cfg) severity failure;
    assert s_cfg_unit = 71 report "by_cfg_unit: " & word'image(s_cfg_unit) severity failure;
    if s_direct = 71 and s_default = 71 and s_cfg = 71 and s_cfg_unit = 71 then
      report "PASS";
    end if;
    wait;
  end process;
end architecture;

configuration k3_box_default_bindings_cfg of k3_box_default_bindings is
  for t
    for b
      for by_cfg : k3_box_child
        use entity work.k3_box_child(a);
      end for;
    end for;
  end for;
end configuration;


-- ==== k3_box_integer_component ====
-- IEEE 1076-2019 6.5.6.2, 7.3.3: a component and the entity it is bound to
-- both declare the formal generic function F with the box default
-- (`is <>`), its formal and result of the STD.STANDARD type INTEGER (16.3).
-- The component's F and the entity's F have conforming profiles, so the
-- default binding (7.3.3) associates the entity's F with the component's F;
-- the configured instance (7.3.2.2) does the same through its binding
-- indication's default generic map aspect. The component's F is the box
-- default decided at the instance: the F directly visible there, x + 5, so
-- each F(2) is 7. An instance of the entity itself (11.7.1) decides its own F
-- the same way.
entity k3_box_integer_child is
  generic (function f (x : integer) return integer is <>);
  port (o : out integer);
end entity;

architecture a of k3_box_integer_child is
begin
  o <= f(2);
end architecture;

entity k3_box_integer_component is
end entity;

architecture t of k3_box_integer_component is
  function f (x : integer) return integer is
  begin
    return x + 5;
  end function;
  component k3_box_integer_child is
    generic (function f (x : integer) return integer is <>);
    port (o : out integer);
  end component;
  signal s_direct, s_default, s_cfg : integer;
  for by_cfg : k3_box_integer_child use entity work.k3_box_integer_child(a);
begin
  direct : entity work.k3_box_integer_child(a) port map (o => s_direct);
  by_default : k3_box_integer_child port map (o => s_default);
  by_cfg : k3_box_integer_child port map (o => s_cfg);

  process
  begin
    wait for 1 ns;
    assert s_direct = 7 report "direct: " & integer'image(s_direct) severity failure;
    assert s_default = 7 report "by_default: " & integer'image(s_default) severity failure;
    assert s_cfg = 7 report "by_cfg: " & integer'image(s_cfg) severity failure;
    if s_direct = 7 and s_default = 7 and s_cfg = 7 then
      report "PASS";
    end if;
    wait;
  end process;
end architecture;


-- ==== k4_box_default_alias ====
-- IEEE 1076-2019 6.6.3, 6.5.6.2, 6.5.7.2: an alias of a subprogram denotes
-- that subprogram. The architecture's alias F of K4_BOX_ALIAS_PKG.G is the
-- one declaration with the designator F directly visible at each generic
-- association list below, and it conforms to the formal F, so:
--   u_box    F `is <>` unassociated denotes G (the subprogram the alias
--            denotes);
--   u_named  F associated with the alias name F denotes G as well.
package k4_box_alias_pkg is
  function g (x : integer) return integer;
end package;

package body k4_box_alias_pkg is
  function g (x : integer) return integer is
  begin
    return x + 50;
  end function;
end package body;

entity k4_box_alias_child is
  generic (function f (x : integer) return integer is <>);
  port (o : out integer);
end entity;

architecture rtl of k4_box_alias_child is
begin
  o <= f(1);
end architecture;

entity k4_box_default_alias is
end entity;

architecture a of k4_box_default_alias is
  alias f is work.k4_box_alias_pkg.g [integer return integer];
  signal s_box, s_named : integer := 0;
begin
  u_box : entity work.k4_box_alias_child port map (o => s_box);
  u_named : entity work.k4_box_alias_child generic map (f => f) port map (o => s_named);

  -- Each check stops the run with severity failure when it fails.
  check : process
  begin
    wait for 1 ns;
    assert s_box = 51 report "alias box default: " & integer'image(s_box) severity failure;
    assert s_named = 51 report "alias named actual: " & integer'image(s_named)
      severity failure;
    report "PASS";
    wait;
  end process;
end architecture;


-- ==== k4_box_default_declaration_body ====
-- IEEE 1076-2019 4.2.1, 4.10, 6.5.6.2, 6.5.7.2, 12.5: a subprogram
-- declaration and the body that completes it are one subprogram. The
-- architecture declares F and P first and gives their bodies later in the
-- same declarative part, so at each generic association list both the
-- declaration and the body of F (and of P) are directly visible; they denote
-- one subprogram, so every actual below is that subprogram, not an ambiguity
-- (FSIM-VHDL-INST-004 is for distinct subprograms only):
--   u_box    F `is <>` unassociated at an entity instantiation;
--   u_named  F associated with the name F;
--   u_open   F `is <>` associated with open;
--   b        the box default of a block header's F (11.2: the actuals are
--            read in the enclosing declarative region);
--   u_proc   the box default of a formal generic procedure P.
-- K4_BOX_DECL_PKG.G is declared in a package and completed in its body;
-- outside the package body only the declaration is visible (u_pkg).
package k4_box_decl_pkg is
  function g (x : integer) return integer;
end package;

package body k4_box_decl_pkg is
  function g (x : integer) return integer is
  begin
    return x + 40;
  end function;
end package body;

entity k4_box_decl_child is
  generic (function f (x : integer) return integer is <>);
  port (o : out integer);
end entity;

architecture rtl of k4_box_decl_child is
begin
  o <= f(1);
end architecture;

entity k4_box_decl_g_child is
  generic (function g (x : integer) return integer is <>);
  port (o : out integer);
end entity;

architecture rtl of k4_box_decl_g_child is
begin
  o <= g(1);
end architecture;

entity k4_box_decl_proc_child is
  generic (procedure p (x : in integer; variable y : out integer) is <>);
  port (o : out integer);
end entity;

architecture rtl of k4_box_decl_proc_child is
begin
  run : process
    variable v : integer;
  begin
    p(5, v);
    o <= v;
    wait;
  end process;
end architecture;

use work.k4_box_decl_pkg.all;
entity k4_box_default_declaration_body is
end entity;

architecture a of k4_box_default_declaration_body is
  function f (x : integer) return integer;
  procedure p (x : in integer; variable y : out integer);
  function f (x : integer) return integer is
  begin
    return x + 10;
  end function;
  procedure p (x : in integer; variable y : out integer) is
  begin
    y := x * 3;
  end procedure;
  signal s_box, s_named, s_open, s_block, s_proc, s_pkg : integer := 0;
begin
  u_box : entity work.k4_box_decl_child port map (o => s_box);
  u_named : entity work.k4_box_decl_child generic map (f => f) port map (o => s_named);
  u_open : entity work.k4_box_decl_child generic map (f => open) port map (o => s_open);
  u_proc : entity work.k4_box_decl_proc_child port map (o => s_proc);
  u_pkg : entity work.k4_box_decl_g_child port map (o => s_pkg);

  b : block is
    generic (function f (x : integer) return integer is <>);
  begin
    s_block <= f(2);
  end block;

  -- Each check stops the run with severity failure when it fails.
  check : process
  begin
    wait for 1 ns;
    assert s_box = 11 report "box default: " & integer'image(s_box) severity failure;
    assert s_named = 11 report "named actual: " & integer'image(s_named) severity failure;
    assert s_open = 11 report "open box default: " & integer'image(s_open) severity failure;
    assert s_block = 12 report "block box default: " & integer'image(s_block)
      severity failure;
    assert s_proc = 15 report "procedure box default: " & integer'image(s_proc)
      severity failure;
    assert s_pkg = 41 report "package box default: " & integer'image(s_pkg) severity failure;
    report "PASS";
    wait;
  end process;
end architecture;


-- ==== d8_call_generic_map_instance ====
-- IEEE 1076-2019 9.3.4: a call with a generic map stands for a call of an
-- implicit instance of the template. The instance is declared where the
-- statement or declaration holding the call begins, so the call itself,
-- and a subtype indication of the same declaration, see it (12.3).
entity d8_call_generic_map_instance is
end entity;

architecture a of d8_call_generic_map_instance is
  function reverse generic (type t is array (type is (<>)) of type is private)
      parameter (x : t) return t is
    subtype idx is x'index;
    variable rv    : t := x;
    variable inidx : idx := x'right;
  begin
    if x'length < 2 then
      return rv;
    end if;
    for outidx in x'range loop
      rv(inidx) := x(outidx);
      if inidx /= x'left then
        if x'ascending then
          inidx := idx'pred(inidx);
        else
          inidx := idx'succ(inidx);
        end if;
      end if;
    end loop;
    return rv;
  end function;
begin
  process
    variable x : integer_vector := (1, 2, 3);
    variable y : integer_vector := reverse generic map (x'subtype) (x);
  begin
    assert y(0) = 3 and y(1) = 2 and y(2) = 1 severity failure;
    report "PASS";
    wait;
  end process;
end architecture;


-- ==== vhdl_case_choice_reflection_class_2019 ====
-- IEEE 1076-2019 10.9, 9.4.2 a), 16.12: an enumeration literal is locally
-- static, so the VALUE_CLASS literals of STD.REFLECTION are case choices,
-- here in a subprogram of a package body. Expected values from the LRM; not
-- verified on a commercial simulator.
library std;
use std.reflection.all;

package vhdl_case_choice_reflection_class_2019_pkg is
  function class_code(c : value_class) return natural;
end package;

package body vhdl_case_choice_reflection_class_2019_pkg is
  function class_code(c : value_class) return natural is
  begin
    case c is
      when class_enumeration => return 1;
      when class_integer => return 2;
      when others => return 0;
    end case;
  end function;
end package body;

library std;
use std.reflection.all;
use work.vhdl_case_choice_reflection_class_2019_pkg.all;

entity vhdl_case_choice_reflection_class_2019 is
end entity;

architecture sim of vhdl_case_choice_reflection_class_2019 is
begin
  process is
  begin
    assert class_code(class_enumeration) = 1 severity failure;
    assert class_code(class_integer) = 2 severity failure;
    assert class_code(class_floating) = 0 severity failure;
    report "PASS";
    wait;
  end process;
end architecture;


-- ==== d8_conditional_universal ====
-- IEEE 1076-2019 9.1, 9.3.6: a conditional expression whose values are
-- universal literals takes the type of its context.
entity d8_conditional_universal is
end entity;

architecture test of d8_conditional_universal is
    constant cond : boolean := true;
    constant c0 : integer := 10 when cond else 5;
    constant c1 : real := 1.5 when not cond else 2.5;
begin
    process
    begin
        assert c0 = 10 severity failure;
        assert c1 = 2.5 severity failure;
        report "PASS";
        wait;
    end process;
end architecture;


-- ==== k4_config_generic_subprogram ====
-- IEEE 1076-2019 7.3.2, 6.5.6.2, 6.5.7.2: the formal generic subprograms of
-- an entity bound to component instances by binding indications. Analysis
-- decides each actual where the binding's generic map is written (gate BD2
-- K4), as for an entity instantiation:
--   f       associated with a named actual of the binding (PLUS1, TIMES3);
--   g       `is <>`, left unassociated by the binding's generic map: the
--           subprogram with the formal's designator and a conforming profile
--           directly visible at the place of that generic association list
--           (the architecture's G, visible in the configuration declaration
--           as at the end of the architecture's declarative part, 3.4.2).
-- Instances:
--   by_cfg  bound by the configuration declaration's component
--           configuration;
--   spec    bound by the configuration specification of the architecture;
--   incr    bound by the same configuration specification (its primary
--           binding indication) and incrementally rebound by the
--           configuration declaration (7.3.2.1): the incremental generic map
--           rebinds the generic constant K; F and G keep the actuals the
--           primary binding indication decided.
-- Each output is G(F(K)) = F(K) + 20.
package k4_cgs_pkg is
  type word is range 0 to 100000;
end package;

use work.k4_cgs_pkg.all;
entity k4_cgs_child is
  generic (k : word := 1;
           function f (x : word) return word;
           function g (x : word) return word is <>);
  port (o : out word);
end entity;

architecture a of k4_cgs_child is
begin
  o <= g(f(k));
end architecture;

use work.k4_cgs_pkg.all;
entity k4_config_generic_subprogram is
end entity;

architecture t of k4_config_generic_subprogram is
  function g (x : word) return word is
  begin
    return x + 20;
  end function;
  function plus1 (x : word) return word is
  begin
    return x + 1;
  end function;
  function times3 (x : word) return word is
  begin
    return 3 * x;
  end function;
  component k4_cgs_comp is
    generic (k : word := 1);
    port (o : out word);
  end component;
  for spec, incr : k4_cgs_comp
    use entity work.k4_cgs_child(a)
      generic map (k => k, f => times3);
  signal s_cfg, s_spec, s_incr : word;
begin
  by_cfg : k4_cgs_comp generic map (k => 2) port map (o => s_cfg);
  spec : k4_cgs_comp generic map (k => 4) port map (o => s_spec);
  incr : k4_cgs_comp generic map (k => 5) port map (o => s_incr);

  -- Each check stops the run with severity failure when it fails.
  check : process
  begin
    wait for 1 ns;
    assert s_cfg = 23 report "configuration binding: " & word'image(s_cfg) severity failure;
    assert s_spec = 32 report "configuration specification: " & word'image(s_spec)
      severity failure;
    assert s_incr = 41 report "incremental binding: " & word'image(s_incr) severity failure;
    report "PASS";
    wait;
  end process;
end architecture;

configuration k4_config_generic_subprogram_cfg of k4_config_generic_subprogram is
  for t
    for by_cfg : k4_cgs_comp
      use entity work.k4_cgs_child(a)
        generic map (k => k, f => plus1);
    end for;
    for incr : k4_cgs_comp
      generic map (k => 7);
    end for;
  end for;
end configuration;


-- ==== e8b_psl_parameterless_names ====
-- IEEE 1076-2019 9.3.4, 16.6: a call of a function without actuals is
-- written as the function's name. STD.ENV's PSL queries PslAssertFailed,
-- PslIsCovered and PslIsAssertCovered, made visible by a use clause or
-- written as expanded names, are such calls; before any PSL directive has
-- run each returns FALSE. Values verified on Vivado xsim 2025.2.1.
use std.env.all;

entity e8b_psl_parameterless_names is
end entity;

architecture a of e8b_psl_parameterless_names is
begin
  process
    variable b : boolean;
  begin
    assert boolean'image(PslAssertFailed) = "false"
      report "unqualified PslAssertFailed" severity failure;
    assert not PslIsCovered report "unqualified PslIsCovered" severity failure;
    assert not PslIsAssertCovered
      report "unqualified PslIsAssertCovered" severity failure;
    assert boolean'image(std.env.PslAssertFailed) = "false"
      report "qualified PslAssertFailed" severity failure;
    assert not std.env.PslIsCovered
      report "qualified PslIsCovered" severity failure;
    assert not std.env.PslIsAssertCovered
      report "qualified PslIsAssertCovered" severity failure;
    b := PslAssertFailed or std.env.PslIsCovered;
    assert not b report "expression of both forms" severity failure;
    if PslAssertFailed then
      report "if condition" severity failure;
    end if;
    report "PASS";
    wait;
  end process;
end architecture;
