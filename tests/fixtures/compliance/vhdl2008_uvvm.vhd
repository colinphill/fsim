-- fsim: top=bf_uvvm_access_element_inout_constrained(t) top=bf_uvvm_access_shaped_record_element_write(t) top=bf_uvvm_aggregate_alias_choice(test) top=bf_uvvm_alias_same_entity_visible(t) top=bf_uvvm_alias_signal_attributes(t) top=bf_uvvm_allocator_constrained_integer_vector(t) top=bf_uvvm_allocator_real_time_vector(t) top=bf_uvvm_array_of_arrays_rows(test) top=bf_uvvm_array_of_arrays_runtime(test) top=bf_uvvm_array_resolved_homograph(test) top=bf_uvvm_case_loop_parameter_range(test) top=bf_uvvm_concat_runtime_call_argument(test) top=bf_uvvm_cond_var_no_else(t) top=bf_uvvm_conditional_aggregate_string(test) top=bf_uvvm_conditional_value_string_slice(t) top=bf_uvvm_constant_string_elaborated_once(t) top=bf_uvvm_element_targets(t) top=bf_uvvm_generate_named_procedure_call(test) top=bf_uvvm_heap_array_element_nested_part_write(t) top=bf_uvvm_heap_record_element_member(a) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- Topic file: 20 self-checking designs, each run as its own top (run_compliance.cmake).

-- ==== bf_uvvm_access_element_inout_constrained ====
-- An element of an object designated by an access value is a variable (IEEE
-- 1076-2008 8.3) and may be the actual of an inout variable formal; the
-- value the formal leaves is copied back into the designated object
-- (6.5.7.1, 4.2.2.2): a fully constrained designated record.
-- nvc 1.23.1 and Vivado xsim 2025.2.1 pass.
package bf_uvvm_aeic_types is
  type t_alert_level is (NO_ALERT, NOTE, WARNING, ERROR, FAILURE);
  type t_attention is (REGARD, EXPECT, IGNORE);
  type t_alert_counters is array (NOTE to t_alert_level'right) of natural;
  type t_attention_counters is array (t_attention'left to t_attention'right) of natural;
  type t_alert_attention_counters is array (NOTE to t_alert_level'right) of t_attention_counters;
  type t_level_print is array (NOTE to t_alert_level'right) of boolean;
  type t_hierarchy_node is record
    name                     : string;
    alert_attention_counters : t_alert_attention_counters;
    alert_stop_limit         : t_alert_counters;
    alert_level_print        : t_level_print;
  end record;
end package;

use work.bf_uvvm_aeic_types.all;
package bf_uvvm_aeic_list is
  type t_list is protected
    procedure initialize(stop_limit : t_alert_counters);
    procedure insert_in_tree(hierarchy_node : t_hierarchy_node; parent_scope : string);
    procedure bump(level : t_alert_level; attention : t_attention);
    procedure set_top_level_stop_limit(level : t_alert_level; value : natural);
    impure function count(level : t_alert_level; attention : t_attention) return natural;
    impure function stop_limit(level : t_alert_level) return natural;
    impure function top_name return string;
  end protected;
end package;

package body bf_uvvm_aeic_list is
  type t_list is protected body
    type t_element;
    type t_element_ptr is access t_element;
    type t_element is record
      first_child  : t_element_ptr;
      next_sibling : t_element_ptr;
      parent       : t_element_ptr;
      element_data : t_hierarchy_node(name(1 to 6));
      hierarchy_level : natural;
    end record;
    variable priv_top_element_ptr : t_element_ptr;
    variable priv_num_elements    : natural := 0;
    variable priv_initialized     : boolean := false;

    procedure insert_in_tree(hierarchy_node : t_hierarchy_node; parent_scope : string) is
    begin
      if priv_top_element_ptr = null then
        priv_top_element_ptr := new t_element'(first_child => null, next_sibling => null,
          parent => null, element_data => hierarchy_node, hierarchy_level => 0);
      end if;
      priv_num_elements := priv_num_elements + 1;
    end procedure;

    procedure walk(variable node_ptr : inout t_element_ptr; depth : natural) is
    begin
      if node_ptr /= null then
        node_ptr.hierarchy_level := depth;
        if node_ptr.next_sibling /= null then
          walk(node_ptr.next_sibling, depth + 1);
        end if;
        if node_ptr.first_child /= null then
          walk(node_ptr.first_child, depth + 1);
        end if;
      end if;
    end procedure;

    procedure initialize(stop_limit : t_alert_counters) is
      variable v_base_scope : string(1 to 6) := "TB seq";
      variable v_base_node  : t_hierarchy_node(name(1 to 6)) := (
        v_base_scope,
        (others => (others => 0)),
        stop_limit,
        (others => true));
    begin
      if not priv_initialized then
        insert_in_tree(v_base_node, "");
        walk(priv_top_element_ptr, 0);
        priv_initialized := true;
      end if;
    end procedure;

    procedure bump(level : t_alert_level; attention : t_attention) is
      variable v_current_ptr : t_element_ptr := priv_top_element_ptr;
    begin
      while v_current_ptr /= null loop
        null;
        v_current_ptr := v_current_ptr.parent;
      end loop;
    end procedure;

    procedure set_top_level_stop_limit(level : t_alert_level; value : natural) is
    begin
      null;
    end procedure;

    impure function count(level : t_alert_level; attention : t_attention) return natural is
    begin
      return priv_top_element_ptr.element_data.alert_attention_counters(level)(attention);
    end function;

    impure function stop_limit(level : t_alert_level) return natural is
    begin
      return priv_top_element_ptr.element_data.alert_stop_limit(level);
    end function;

    impure function top_name return string is
    begin
      return priv_top_element_ptr.element_data.name;
    end function;
  end protected body;
end package body;

use work.bf_uvvm_aeic_types.all;
use work.bf_uvvm_aeic_list.all;
entity bf_uvvm_access_element_inout_constrained is
end entity;
architecture t of bf_uvvm_access_element_inout_constrained is
  shared variable tree : t_list;
begin
  process
  begin
    tree.initialize((others => 0));
    tree.bump(ERROR, REGARD);
    tree.bump(ERROR, IGNORE);
    tree.bump(ERROR, IGNORE);
    tree.set_top_level_stop_limit(ERROR, 5);
    assert tree.count(ERROR, REGARD) = 0 report "FAIL regard" severity failure;
    assert tree.stop_limit(ERROR) = 0 report "FAIL limit" severity failure;
    assert tree.top_name = "TB seq" report "FAIL name [" & tree.top_name & "]" severity failure;
    report "PASS";
    wait;
  end process;
end architecture;


-- ==== bf_uvvm_access_shaped_record_element_write ====
-- An element of an object designated by an access value is a variable
-- (IEEE 1076-2008 8.3, 8.4): here a record whose element is a record with an
-- unconstrained STRING element (5.3.3), so each allocated object takes its
-- own constraint (9.3.7), and the assignments update an array element, an
-- element of an array element, and a scalar element of it in place. UVVM
-- hierarchy_linked_list_pkg: t_element with element_data :
-- t_hierarchy_node, and
-- v_current_ptr.element_data.alert_attention_counters(alert_level)(IGNORE) := ... + 1;
-- nvc 1.23.1 passes. Vivado xsim 2025.2.1 stops with a kernel FATAL_ERROR
-- (UVVM does not support xsim 2025.2.1).
package bf_uvvm_asrw_types is
  type t_alert_level is (NO_ALERT, NOTE, WARNING, ERROR, FAILURE);
  type t_attention is (REGARD, EXPECT, IGNORE);
  type t_alert_counters is array (NOTE to t_alert_level'right) of natural;
  type t_attention_counters is array (t_attention'left to t_attention'right) of natural;
  type t_alert_attention_counters is array (NOTE to t_alert_level'right) of t_attention_counters;
  type t_level_print is array (NOTE to t_alert_level'right) of boolean;
  type t_hierarchy_node is record
    name                     : string;
    alert_attention_counters : t_alert_attention_counters;
    alert_stop_limit         : t_alert_counters;
    alert_level_print        : t_level_print;
  end record;
end package;

use work.bf_uvvm_asrw_types.all;
package bf_uvvm_asrw_list is
  type t_list is protected
    procedure initialize(stop_limit : t_alert_counters);
    procedure insert_in_tree(hierarchy_node : t_hierarchy_node; parent_scope : string);
    procedure bump(level : t_alert_level; attention : t_attention);
    procedure set_top_level_stop_limit(level : t_alert_level; value : natural);
    impure function count(level : t_alert_level; attention : t_attention) return natural;
    impure function stop_limit(level : t_alert_level) return natural;
    impure function top_name return string;
  end protected;
end package;

package body bf_uvvm_asrw_list is
  type t_list is protected body
    type t_element;
    type t_element_ptr is access t_element;
    type t_element is record
      first_child  : t_element_ptr;
      next_sibling : t_element_ptr;
      parent       : t_element_ptr;
      element_data : t_hierarchy_node;
      hierarchy_level : natural;
    end record;
    variable priv_top_element_ptr : t_element_ptr;
    variable priv_num_elements    : natural := 0;
    variable priv_initialized     : boolean := false;

    procedure insert_in_tree(hierarchy_node : t_hierarchy_node; parent_scope : string) is
    begin
      if priv_top_element_ptr = null then
        priv_top_element_ptr := new t_element'(first_child => null, next_sibling => null,
          parent => null, element_data => hierarchy_node, hierarchy_level => 0);
      end if;
      priv_num_elements := priv_num_elements + 1;
    end procedure;

    procedure initialize(stop_limit : t_alert_counters) is
      variable v_base_scope : string(1 to 6) := "TB seq";
      variable v_base_node  : t_hierarchy_node(name(1 to 6)) := (
        v_base_scope,
        (others => (others => 0)),
        stop_limit,
        (others => true));
    begin
      if not priv_initialized then
        insert_in_tree(v_base_node, "");
        priv_initialized := true;
      end if;
    end procedure;

    procedure bump(level : t_alert_level; attention : t_attention) is
      variable v_current_ptr : t_element_ptr := priv_top_element_ptr;
    begin
      while v_current_ptr /= null loop
        if attention = IGNORE then
          v_current_ptr.element_data.alert_attention_counters(level)(IGNORE) := v_current_ptr.element_data.alert_attention_counters(level)(IGNORE) + 1;
        else
          v_current_ptr.element_data.alert_attention_counters(level)(REGARD) := v_current_ptr.element_data.alert_attention_counters(level)(REGARD) + 1;
        end if;
        v_current_ptr := v_current_ptr.parent;
      end loop;
    end procedure;

    procedure set_top_level_stop_limit(level : t_alert_level; value : natural) is
    begin
      priv_top_element_ptr.element_data.alert_stop_limit(level) := value;
    end procedure;

    impure function count(level : t_alert_level; attention : t_attention) return natural is
    begin
      return priv_top_element_ptr.element_data.alert_attention_counters(level)(attention);
    end function;

    impure function stop_limit(level : t_alert_level) return natural is
    begin
      return priv_top_element_ptr.element_data.alert_stop_limit(level);
    end function;

    impure function top_name return string is
    begin
      return priv_top_element_ptr.element_data.name;
    end function;
  end protected body;
end package body;

use work.bf_uvvm_asrw_types.all;
use work.bf_uvvm_asrw_list.all;
entity bf_uvvm_access_shaped_record_element_write is
end entity;
architecture t of bf_uvvm_access_shaped_record_element_write is
  shared variable tree : t_list;
begin
  process
  begin
    tree.initialize((others => 0));
    tree.bump(ERROR, REGARD);
    tree.bump(ERROR, IGNORE);
    tree.bump(ERROR, IGNORE);
    tree.set_top_level_stop_limit(ERROR, 5);
    assert tree.count(ERROR, REGARD) = 1 report "FAIL regard" severity failure;
    assert tree.count(ERROR, IGNORE) = 2 report "FAIL ignore" severity failure;
    assert tree.stop_limit(ERROR) = 5 report "FAIL limit" severity failure;
    assert tree.top_name = "TB seq" report "FAIL name [" & tree.top_name & "]" severity failure;
    report "PASS";
    wait;
  end process;
end architecture;


-- ==== bf_uvvm_aggregate_alias_choice ====
-- IEEE 1076-2008 9.4.2 b), d): a constant initialized with a locally static
-- expression is a locally static primary, and so is an alias whose aliased
-- name is one, so an array aggregate with an others choice may use it as a
-- choice (9.3.3.3). UVVM rand_pkg: `alias C_MAX_LENGTH is
-- C_RAND_MM_MAX_LONG_VECTOR_LENGTH;` then `(C_MAX_LENGTH => '1', others =>
-- '0')`.
-- Checked on nvc 1.23.1: PASS. Vivado xsim 2025.2.1: PASS.
package bf_uvvm_aggregate_alias_choice_pkg is
  constant C_LEN : natural := 8;
end package;

use work.bf_uvvm_aggregate_alias_choice_pkg.all;

entity bf_uvvm_aggregate_alias_choice is
end entity;

architecture test of bf_uvvm_aggregate_alias_choice is
begin
  process
    alias C_ALIAS is C_LEN;
    alias C_ALIAS_OF_ALIAS is C_ALIAS;
    constant c_direct : bit_vector(C_LEN downto 0) := (C_LEN => '1', others => '0');
    constant c_via_alias : bit_vector(C_ALIAS downto 0) := (C_ALIAS => '1', others => '0');
    variable v : bit_vector(C_ALIAS downto 0);
  begin
    assert c_direct = "100000000" report "FAIL direct" severity failure;
    assert c_via_alias = "100000000" report "FAIL alias" severity failure;
    v := (C_ALIAS_OF_ALIAS => '1', 0 => '1', others => '0');
    assert v = "100000001" report "FAIL alias of an alias" severity failure;
    report "PASS";
    wait;
  end process;
end architecture;


-- ==== bf_uvvm_alias_same_entity_visible ====
-- A type and an alias of that type made potentially visible by two use
-- clauses (UVVM axistream: `use work.transaction_pkg.all;` with type
-- t_operation and `use work.vvc_cmd_pkg.all;` with `alias t_operation is
-- work.transaction_pkg.t_operation;`). Both declarations denote the same
-- named entity, so the name is legal (IEEE 1076-2008 12.3: "all visible
-- declarations denote the same named entity") and denotes the type; 12.4 c)
-- is not applied to them (owner 12-04). Declarations of different entities
-- with one designator stay ambiguous (FSIM-VHDL-NAME-002).
-- Vivado xsim 2025.2.1 passes. nvc 1.23.1 accepts the type pair but rejects
-- the constant and its object alias ("multiple conflicting visible
-- declarations of C_DEPTH"), although they denote the same object (6.6.2).
package bf_uvvm_alias_same_entity_types is
  type t_operation is (NO_OPERATION, WRITE_OP, READ_OP);
  constant C_DEPTH : natural := 4;
end package;

use work.bf_uvvm_alias_same_entity_types.all;
package bf_uvvm_alias_same_entity_cmds is
  alias t_operation is work.bf_uvvm_alias_same_entity_types.t_operation;
  alias C_DEPTH is work.bf_uvvm_alias_same_entity_types.C_DEPTH;
end package;

use work.bf_uvvm_alias_same_entity_cmds.all;
use work.bf_uvvm_alias_same_entity_types.all;
entity bf_uvvm_alias_same_entity_visible is
end entity;

architecture t of bf_uvvm_alias_same_entity_visible is
  type t_ops is array (0 to C_DEPTH - 1) of t_operation;
begin
  process
    variable v   : t_operation := WRITE_OP;
    variable ops : t_ops       := (others => READ_OP);
  begin
    assert t_operation'image(v) = "write_op" and t_operation'pos(v) = 1
      report "FAIL: type through both use clauses" severity failure;
    assert ops'length = 4 and ops(3) = READ_OP
      report "FAIL: constant through both use clauses" severity failure;
    report "PASS";
    wait;
  end process;
end architecture;


-- ==== bf_uvvm_alias_signal_attributes ====
-- IEEE 1076-2008 6.6.2: an object alias denotes the named object, with or
-- without a subtype indication, so an alias of a signal or of a signal's
-- element is a signal and takes the signal attributes (16.2.4) of the
-- aliased name. The UVVM shape is a process alias of a package signal
-- element (`alias sbi_vvc_transaction_info_trigger : std_logic is
-- global_sbi_vvc_transaction_trigger(C_SBI_VVC)`, then
-- `sbi_vvc_transaction_info_trigger'event`, uvvm_demo_th). Found
-- F-BF-ALIAS-SUBTYPE-SIGNAL-ATTR (typing: an alias with a subtype, or of a
-- simple name, was no signal) and F-BF-ALIAS-ELEMENT-SIGNAL-ATTR (lowering:
-- an attribute of an element alias). nvc 1.23.1 PASS; Vivado xsim 2025.2.1
-- PASS.
library ieee;
use ieee.std_logic_1164.all;
package bf_uvvm_alias_attr_pkg is
  type t_trig_array is array (natural range <>) of std_logic;
  signal global_trig : t_trig_array(0 to 3) := (others => '0');
end package;

library ieee;
use ieee.std_logic_1164.all;
use work.bf_uvvm_alias_attr_pkg.all;
entity bf_uvvm_alias_signal_attributes is
end entity;

architecture t of bf_uvvm_alias_signal_attributes is
  signal s : bit := '0';
  signal v : bit_vector(3 downto 0) := "0000";
  alias s_sub : bit is s;
  alias v_sub : bit_vector(3 downto 0) is v;
  alias v2 is v(2);
begin
  checker : process
    alias s_plain is s;
    alias v2_sub : bit is v(2);
    alias trig : std_logic is global_trig(2);
    variable n : natural := 0;
  begin
    wait on s;
    assert s_sub'event and s_plain'event report "FAIL whole-signal alias 'EVENT" severity failure;
    assert not v_sub'event report "FAIL vector alias 'EVENT" severity failure;
    assert s_sub'last_value = '0' report "FAIL alias 'LAST_VALUE" severity failure;
    wait on v;
    assert v2'event and v2_sub'event and v_sub'event report "FAIL element alias 'EVENT" severity failure;
    assert v2'last_value = '0' and v2_sub'active report "FAIL element alias attributes" severity failure;
    for k in 1 to 3 loop
      wait until trig = '1' or global_trig(1) = '1';
      if trig'event then
        n := n + 1;
      end if;
    end loop;
    assert n = 2 report "FAIL package element alias 'EVENT: " & integer'image(n) severity failure;
    report "PASS";
    wait;
  end process;
  driver : process
  begin
    wait for 1 ns; s <= '1';
    wait for 1 ns; v(2) <= '1';
    wait for 1 ns; global_trig(2) <= '1';
    wait for 1 ns; global_trig(2) <= '0';
    wait for 1 ns; global_trig(1) <= '1';
    wait for 1 ns; global_trig(2) <= '1';
    wait;
  end process;
end architecture;


-- ==== bf_uvvm_allocator_constrained_integer_vector ====
-- An allocator without an initial value creates an object of the subtype its
-- subtype indication denotes (IEEE 1076-2008 9.3.7): `new t_null_iv` with
-- subtype t_null_iv is integer_vector(1 to 0), `new integer_vector(1 to 3)`
-- and `new T` of a constrained subtype of a user array of INTEGER. UVVM
-- rand_pkg: priv_int_constraints := (ran_incl => new t_null_range_int_vec,
-- val_incl => new t_null_integer_vector, ...).
-- nvc 1.23.1 and Vivado xsim 2025.2.1 pass.
package bf_uvvm_allocator_constrained_integer_vector_pkg is
  type t_range_int is record
    min_value : integer;
    max_value : integer;
  end record;
  type t_range_int_vec is array (natural range <>) of t_range_int;
  type t_range_int_vec_ptr is access t_range_int_vec;
  type t_integer_vector_ptr is access integer_vector;
  type t_int_constraints is record
    ran_incl        : t_range_int_vec_ptr;
    val_incl        : t_integer_vector_ptr;
    weighted_config : boolean;
  end record;
  subtype t_null_integer_vector is integer_vector(1 to 0);
  subtype t_null_range_int_vec is t_range_int_vec(1 to 0);
  type t_myvec is array (natural range <>) of integer;
  subtype t_myvec3 is t_myvec(0 to 2);
  type t_myvec_ptr is access t_myvec;
  subtype t_iv3 is integer_vector(1 to 3);
end package;
use work.bf_uvvm_allocator_constrained_integer_vector_pkg.all;
entity bf_uvvm_allocator_constrained_integer_vector is
end entity;
architecture t of bf_uvvm_allocator_constrained_integer_vector is
begin
  process
    variable c  : t_int_constraints := (ran_incl => new t_null_range_int_vec,
                                        val_incl => new t_null_integer_vector,
                                        weighted_config => false);
    variable p3 : t_integer_vector_ptr := new integer_vector(1 to 3);
    variable q3 : t_integer_vector_ptr := new t_iv3;
    variable m3 : t_myvec_ptr := new t_myvec3;
    variable old : t_integer_vector_ptr;
  begin
    assert c.val_incl'length = 0 and c.ran_incl'length = 0
      report "FAIL null" severity failure;
    assert p3'length = 3 and p3'left = 1 report "FAIL p3" severity failure;
    assert q3'length = 3 and q3'right = 3 report "FAIL q3" severity failure;
    assert m3'length = 3 and m3'left = 0 report "FAIL m3" severity failure;
    p3(2) := 7;
    m3(2) := 9;
    assert p3(2) = 7 and m3(2) = 9 report "FAIL write" severity failure;
    old := c.val_incl;
    c.val_incl := new integer_vector'(old.all & 5);
    deallocate(old);
    assert c.val_incl'length = 1 and c.val_incl(c.val_incl'left) = 5
      report "FAIL append" severity failure;
    c := (ran_incl => new t_null_range_int_vec,
          val_incl => new integer_vector'(1, 2), weighted_config => true);
    assert c.val_incl'length = 2 and c.weighted_config report "FAIL c2" severity failure;
    report "PASS";
    wait;
  end process;
end architecture;


-- ==== bf_uvvm_allocator_real_time_vector ====
-- Allocators of the predefined REAL_VECTOR and TIME_VECTOR (IEEE 1076-2008
-- 16.3, 9.3.7): `new T` creates an object of the constrained subtype T, each
-- element at its type's 'LEFT (6.4.2.3); `new T'(v)` takes the bounds of v.
-- UVVM rand_pkg: priv_real_constraints := (ran_incl => new
-- t_null_range_real_vec, val_incl => new t_null_real_vector, ...).
-- nvc 1.23.1 and Vivado xsim 2025.2.1 pass.
package bf_uvvm_allocator_real_time_vector_pkg is
  type t_real_vector_ptr is access real_vector;
  type t_time_vector_ptr is access time_vector;
  subtype t_null_real_vector is real_vector(1 to 0);
  type t_real_constraints is record
    val_incl : t_real_vector_ptr;
    weighted : boolean;
  end record;
end package;
use work.bf_uvvm_allocator_real_time_vector_pkg.all;
entity bf_uvvm_allocator_real_time_vector is
end entity;
architecture t of bf_uvvm_allocator_real_time_vector is
begin
  process
    variable c   : t_real_constraints := (val_incl => new t_null_real_vector, weighted => false);
    variable r3  : t_real_vector_ptr  := new real_vector(1 to 3);
    variable t2  : t_time_vector_ptr  := new time_vector(0 to 1);
    variable old : t_real_vector_ptr;
  begin
    assert c.val_incl'length = 0 report "FAIL null" severity failure;
    assert r3'length = 3 and r3(1) = real'left report "FAIL real default" severity failure;
    assert t2'length = 2 and t2(0) = time'left report "FAIL time default" severity failure;
    r3(2) := 2.5;
    t2(1) := 3 ns;
    assert r3(2) = 2.5 and t2(1) = 3 ns report "FAIL write" severity failure;
    old := c.val_incl;
    c.val_incl := new real_vector'(old.all & 1.25);
    deallocate(old);
    old := c.val_incl;
    c.val_incl := new real_vector'(old.all & 4.0);
    deallocate(old);
    assert c.val_incl'length = 2 report "FAIL append length" severity failure;
    assert c.val_incl(c.val_incl'left) = 1.25 and c.val_incl(c.val_incl'right) = 4.0
      report "FAIL append values" severity failure;
    report "PASS";
    wait;
  end process;
end architecture;


-- ==== bf_uvvm_array_of_arrays_rows ====
-- IEEE 1076-2019 5.3.2.2, 8.4, 8.5, 10.10: an element (row) of an array of
-- unconstrained arrays whose bounds are known only at run time can be
-- sliced, and a loop can range over it. UVVM's BFMs convert a
-- `t_slv_array` held by an access value (`v_data_array_ptr.all`) with
-- `data(i)(7 downto 0)` and `for j in data(i)'range`; fsim failed to lower
-- or ran the slice outside the row's range.
-- Checked on nvc 1.23.1: PASS. Vivado xsim 2025.2.1 stops with a kernel
-- FATAL_ERROR ("exceptional condition") on it.
library ieee;
use ieee.std_logic_1164.all;
use ieee.numeric_std.all;

package bf_uvvm_array_of_arrays_rows_pkg is
  type t_slv_array is array (natural range <>) of std_logic_vector;
  type t_slv_array_ptr is access t_slv_array;
  type t_byte_array is array (natural range <>) of std_logic_vector(7 downto 0);
  function to_bytes(constant data : in t_slv_array) return t_byte_array;
  function ones(constant data : in t_slv_array) return natural;
  procedure fill(variable data_array : inout t_slv_array; variable n : out natural);
end package;

package body bf_uvvm_array_of_arrays_rows_pkg is
  function to_bytes(constant data : in t_slv_array) return t_byte_array is
    variable r : t_byte_array(0 to data'length - 1);
  begin
    for i in data'range loop
      r(i - data'low) := data(i)(7 downto 0);
    end loop;
    return r;
  end function;

  function ones(constant data : in t_slv_array) return natural is
    variable n : natural := 0;
  begin
    for i in data'range loop
      for j in data(i)'range loop
        if data(i)(j) = '1' then
          n := n + 1;
        end if;
      end loop;
    end loop;
    return n;
  end function;

  procedure fill(variable data_array : inout t_slv_array; variable n : out natural) is
    variable bytes : t_byte_array(0 to data_array'length - 1);
  begin
    for i in data_array'range loop
      data_array(i) := std_logic_vector(to_unsigned(16#A0# + i, data_array(i)'length));
    end loop;
    bytes := to_bytes(data_array);
    n := to_integer(unsigned(bytes(bytes'high))) + 1000 * ones(data_array);
  end procedure;
end package body;

library ieee;
use ieee.std_logic_1164.all;
use work.bf_uvvm_array_of_arrays_rows_pkg.all;

entity bf_uvvm_array_of_arrays_rows is
end entity;

architecture test of bf_uvvm_array_of_arrays_rows is
begin
  process
    variable p      : t_slv_array_ptr;
    variable n      : natural;
    variable len, w : natural;
  begin
    len := 3;
    w := 12;
    p := new t_slv_array(0 to len - 1)(w - 1 downto 0);
    fill(p.all, n);
    assert p(1) = x"0A1" report "FAIL p(1)" severity failure;
    -- A0, A1, A2: 2 + 3 + 3 ones
    assert n = 16#A2# + 8000 report "FAIL n=" & integer'image(n)
      severity failure;
    report "PASS";
    wait;
  end process;
end architecture;


-- ==== bf_uvvm_array_of_arrays_runtime ====
-- IEEE 1076-2019 5.3.2.2, 8.5, 9.3.7: an array of unconstrained arrays may
-- be allocated with an element constraint whose bounds are known only at
-- run time, and sliced with run-time bounds, the slice keeping the
-- element's index range. UVVM avalon_st_vvc writes
-- `new t_slv_array(0 to n-1)(w-1 downto 0)`; axistream_vvc passes
-- `v_cmd.data_array(0 to n-1)` to a BFM procedure's `t_slv_array` formal;
-- fsim failed to lower both (FSIM-ELAB-HIR-001).
-- Checked on nvc 1.23.1: PASS. Vivado xsim 2025.2.1 stops with a kernel
-- FATAL_ERROR ("exceptional condition") on it.
library ieee;
use ieee.std_logic_1164.all;

package bf_uvvm_array_of_arrays_runtime_pkg is
  type t_slv_array is array (natural range <>) of std_logic_vector;
  type t_slv_array_ptr is access t_slv_array;
  type t_cmd is record
    data_array        : t_slv_array(0 to 7)(31 downto 0);
    data_array_length : natural;
    word_size         : natural;
  end record;
  procedure transmit(constant data : in t_slv_array; variable shape : out natural;
                     variable last : out std_logic_vector(31 downto 0));
end package;

package body bf_uvvm_array_of_arrays_runtime_pkg is
  procedure transmit(constant data : in t_slv_array; variable shape : out natural;
                     variable last : out std_logic_vector(31 downto 0)) is
  begin
    shape := data'left * 10000 + data'right * 1000 + data'length * 100
      + data(data'low)'length;
    last := data(data'high);
  end procedure;
end package body;

library ieee;
use ieee.std_logic_1164.all;
use work.bf_uvvm_array_of_arrays_runtime_pkg.all;

entity bf_uvvm_array_of_arrays_runtime is
end entity;

architecture test of bf_uvvm_array_of_arrays_runtime is
begin
  process
    variable v_cmd : t_cmd;
    variable p     : t_slv_array_ptr;
    variable shape : natural;
    variable last  : std_logic_vector(31 downto 0);
  begin
    for i in 0 to 7 loop
      v_cmd.data_array(i) := (others => '0');
      v_cmd.data_array(i)(7 downto 0) := x"A0";
      v_cmd.data_array(i)(3 downto 0) := (others => '1');
    end loop;
    v_cmd.data_array(2) := x"000000C3";
    v_cmd.data_array_length := 3;
    v_cmd.word_size := 8;
    -- an allocator with run-time index and element bounds
    p := new t_slv_array(0 to v_cmd.data_array_length - 1)(v_cmd.word_size - 1 downto 0);
    for i in 0 to v_cmd.data_array_length - 1 loop
      p(i) := v_cmd.data_array(i)(v_cmd.word_size - 1 downto 0);
    end loop;
    assert p'length = 3 and p(0)'length = 8 and p(0)'left = 7
      report "FAIL allocated shape" severity failure;
    assert p(1) = x"AF" and p(2) = x"C3" report "FAIL allocated values"
      severity failure;
    deallocate(p);
    -- a run-time slice passed to an unconstrained formal
    transmit(v_cmd.data_array(0 to v_cmd.data_array_length - 1), shape, last);
    assert shape = 2332 report "FAIL shape " & integer'image(shape)
      severity failure;
    assert last = x"000000C3" report "FAIL last" severity failure;
    transmit(v_cmd.data_array(4 to 5), shape, last);
    assert shape = 45232 report "FAIL static shape " & integer'image(shape)
      severity failure;
    report "PASS";
    wait;
  end process;
end architecture;


-- ==== bf_uvvm_array_resolved_homograph ====
-- IEEE 1076-2019 4.6, 6.3, 16.7: a subtype resolved by a user function
-- named `resolved` over a whole array of STD_ULOGIC (`resolved word`)
-- resolves with that function, never with STD_LOGIC_1164.RESOLVED, whose
-- name is visible too but which resolves STD_ULOGIC values only. The user
-- function ANDs its drivers bit by bit: "1100" and "1010" give "1000"
-- (the STD_LOGIC table would give "1XX0").
-- No reference simulator runs it: nvc 1.23.1 stops with SIGSEGV on any
-- resolution function of a constrained STD_ULOGIC array (also renamed, also
-- declared in the architecture), and Vivado xsim 2025.2.1 does not run
-- resolution functions returning a composite (XSIM 43-3239). The expected
-- value is the function's own result for the two drivers (4.6, 14.7.3.2).
library ieee;
use ieee.std_logic_1164.all;

package bf_uvvm_array_resolved_homograph_pkg is
  type word is array (3 downto 0) of std_ulogic;
  type word_vec is array (natural range <>) of word;
  function resolved(s : word_vec) return word;
  subtype rword is resolved word;
end package;

package body bf_uvvm_array_resolved_homograph_pkg is
  function resolved(s : word_vec) return word is
    variable r : word := (others => '1');
  begin
    for i in s'range loop
      for b in word'range loop
        if s(i)(b) /= '1' then
          r(b) := '0';
        end if;
      end loop;
    end loop;
    return r;
  end function;
end package body;

library ieee;
use ieee.std_logic_1164.all;
use work.bf_uvvm_array_resolved_homograph_pkg.all;

entity bf_uvvm_array_resolved_homograph is
end entity;

architecture test of bf_uvvm_array_resolved_homograph is
  signal s : rword;
begin
  s <= "1100";
  s <= "1010";

  process
  begin
    wait for 1 ns;
    assert s = "1000" report "FAIL s=" & to_string(std_ulogic_vector(s))
      severity failure;
    report "PASS";
    wait;
  end process;
end architecture;


-- ==== bf_uvvm_case_loop_parameter_range ====
-- IEEE 1076-2019 10.9, 10.10: a for-loop parameter's subtype is its discrete
-- range's; a case statement on it without OTHERS covers that range, not the
-- whole of INTEGER. UVVM's VVC maintenance testbenches (avalon_mm, axilite,
-- uart, ...) write `for i in 0 to C_NUM_VVC_SIGNALS loop case i is when 0
-- => ... when 5 => ... end case;` with a constant declared in the
-- procedure; fsim reported FSIM-ELAB-VHDLCASE-005.
-- Checked on nvc 1.23.1: PASS. Vivado xsim 2025.2.1: PASS.
entity bf_uvvm_case_loop_parameter_range is
end entity;

architecture test of bf_uvvm_case_loop_parameter_range is
  constant C_HIGH : natural := 2;
  procedure count(variable n : inout natural) is
    constant C_LAST : natural := 3;
  begin
    -- bound a constant of the procedure
    for i in 0 to C_LAST loop
      case i is
        when 0 => n := n + 1;
        when 1 => n := n + 10;
        when 2 => n := n + 100;
        when 3 => n := n + 1000;
      end case;
    end loop;
    -- descending, a choice range
    for i in C_HIGH downto 0 loop
      case i is
        when 2 => n := n + 10000;
        when 0 to 1 => n := n + 100000;
      end case;
    end loop;
    -- a subtype indication with a range
    for i in natural range 5 to 6 loop
      case i is
        when 5 | 6 => n := n + 1000000;
      end case;
    end loop;
  end procedure;
begin
  process
    variable n : natural := 0;
  begin
    count(n);
    assert n = 2211111 report "FAIL n=" & integer'image(n) severity failure;
    report "PASS";
    wait;
  end process;
end architecture;


-- ==== bf_uvvm_concat_runtime_call_argument ====
-- IEEE 1076-2008 9.2.5, 4.2.2.2: a concatenation of a value of static length
-- and a value whose length is known only at run time (a function result,
-- a slice with run-time bounds, an object an access value designates) is
-- an actual of a function call; the formal takes the concatenation's
-- length. UVVM: `to_hstring(x"A" & mk(vv))` style log arguments.
-- Checked on nvc 1.23.1: PASS. Vivado xsim 2025.2.1: PASS. bd2-gate-release: HIR-001.
library ieee;
use ieee.std_logic_1164.all;

entity bf_uvvm_concat_runtime_call_argument is
end entity;

architecture test of bf_uvvm_concat_runtime_call_argument is
  type t_ptr is access std_logic_vector;

  function mk(s : std_logic_vector) return std_logic_vector is
    variable r : std_logic_vector(s'length - 1 downto 0) := s;
  begin
    return r;
  end function;

  function mkn(n : natural) return std_logic_vector is
    variable r : std_logic_vector(n - 1 downto 0) := (others => '1');
  begin
    return r;
  end function;

  impure function mkp(s : std_logic_vector) return std_logic_vector is
    variable p : t_ptr := new std_logic_vector'(s);
  begin
    return p.all;
  end function;

  function hx(s : std_logic_vector) return string is
  begin
    return to_hstring(s);
  end function;

  function hx2(constant s : in std_logic_vector) return string is
    variable v : std_logic_vector(s'length - 1 downto 0) := s;
  begin
    return to_hstring(v);
  end function;
begin
  process
    variable n : natural := 8;
    variable vv : std_logic_vector(7 downto 0) := x"5C";
    variable p : t_ptr := new std_logic_vector'(x"3B");
  begin
    assert hx(x"A" & mk(vv)) = "A5C" report "FAIL function result" severity failure;
    assert hx(x"A" & mk(vv(n - 1 downto 4))) = "A5" report "FAIL run-time slice" severity failure;
    assert to_hstring(x"A" & mk(vv)) = "A5C" report "FAIL direct to_hstring" severity failure;
    assert hx(x"A" & mkn(n)) = "AFF" report "FAIL run-time length" severity failure;
    assert hx2(x"A" & mkn(n)) = "AFF" report "FAIL constant formal" severity failure;
    assert hx(x"A" & mkp(vv)) = "A5C" report "FAIL through an access value" severity failure;
    assert hx(x"A" & p.all) = "A3B" report "FAIL designated object" severity failure;
    assert hx2(x"A" & mkp(vv) & x"F") = "A5CF" report "FAIL three operands" severity failure;
    report "PASS";
    wait;
  end process;
end architecture;


-- ==== bf_uvvm_cond_var_no_else ====
-- IEEE 1076-2008 10.6.3: conditional_expressions ::= expression when condition
-- { else expression when condition } [ else expression ]; the final else is
-- optional and the equivalent if statement then has no else part, so the
-- target keeps its value when no condition holds (1076-2019 9.1: implicitly
-- completed by `unaffected`, a null statement, 10.6.2.1). UVVM 2026.10.27
-- (protected_types_pkg, methods_pkg, func_cov_pkg) uses this form; fsim
-- required the else (FSIM-VHDL-PARSE-115). The target is evaluated only by
-- an alternative that assigns it: with no condition true, an out-of-range
-- index raises no error and an impure index function is not called.
-- nvc 1.23.1 passes. Vivado xsim 2025.2.1 deviates: it rejects `a(far) := 5
-- when never;` at static elaboration (VRFC 10-923, index 10 out of range)
-- although no condition holds and the assignment never executes (the index
-- check is a run-time check of the executed assignment); without that line
-- xsim passes.
entity bf_uvvm_cond_var_no_else is
end entity;

architecture t of bf_uvvm_cond_var_no_else is
begin
  process
    variable v : integer := 5;
    variable r : real := 150.0;
    variable a : integer_vector(0 to 3) := (others => 0);
    variable s : integer := 0;
    variable far : integer := 10;
    variable never : boolean := false;
    variable calls : integer := 0;
    impure function next_index return integer is
    begin
      calls := calls + 1;
      return 2;
    end function;
  begin
    v := 7 when v > 10;
    assert v = 5 report "FAIL: false condition assigned" severity failure;
    v := 7 when v < 10;
    assert v = 7 report "FAIL: true condition not assigned" severity failure;
    r := 100.0 when r > 100.0;
    assert r = 100.0 report "FAIL: real cap" severity failure;
    for i in a'range loop
      a(i) := i * 10 when i mod 2 = 1;
    end loop;
    assert a = (0, 10, 0, 30) report "FAIL: indexed target" severity failure;
    for i in 0 to 3 loop
      s := 1 when i = 1 else
           2 when i = 2;
      if i = 0 then
        assert s = 0 report "FAIL: chain no condition (0)" severity failure;
      elsif i = 1 then
        assert s = 1 report "FAIL: chain first" severity failure;
      else
        assert s = 2 report "FAIL: chain second / kept" severity failure;
      end if;
    end loop;
    a(far) := 5 when never;
    a(next_index) := 7 when never;
    assert calls = 0 report "FAIL: target evaluated without assignment" severity failure;
    a(next_index) := 7 when not never;
    assert calls = 1 and a(2) = 7 report "FAIL: assigning alternative" severity failure;
    report "PASS";
    wait;
  end process;
end architecture;


-- ==== bf_uvvm_conditional_aggregate_string ====
-- IEEE 1076-2019 10.5.3, 10.6.3, 9.3.2: the values of a conditional
-- assignment take the target's type; an aggregate and a string literal may
-- be its values. UVVM methods_tb writes
-- `v_byte := (others => '1') when idx < 9 else "1111ZZZZ";`; fsim reported
-- FSIM-VHDL-TYPE-001 (no interpretation of 'when').
-- Checked on nvc 1.23.1: PASS. Vivado xsim 2025.2.1: PASS.
library ieee;
use ieee.std_logic_1164.all;

entity bf_uvvm_conditional_aggregate_string is
end entity;

architecture test of bf_uvvm_conditional_aggregate_string is
  signal s : std_logic_vector(3 downto 0);
begin
  s <= "01ZX" when s'length = 4 else (others => '0');

  process
    variable v : std_logic_vector(7 downto 0);
  begin
    for idx in 0 to 1 loop
      v := (others => '1') when idx < 1 else "1111ZZZZ";
      if idx = 0 then
        assert v = "11111111" report "FAIL idx 0" severity failure;
      else
        assert v = "1111ZZZZ" report "FAIL idx 1" severity failure;
      end if;
    end loop;
    wait for 1 ns;
    assert s = "01ZX" report "FAIL signal" severity failure;
    report "PASS";
    wait;
  end process;
end architecture;


-- ==== bf_uvvm_conditional_value_string_slice ====
-- IEEE 1076-2008 10.6.3, 8.5: a conditional variable assignment to a slice
-- of run-time bounds of a STRING formal whose bounds come from its actual
-- (`r(nn + 1 to 2 * nn) := "TTTT" when bb else "FFFF"`). It is the
-- assignment of the value its first true condition selects; the
-- selected value's length matches the slice. nvc 1.23.1 PASS; Vivado xsim
-- 2025.2.1 PASS.
entity bf_uvvm_conditional_value_string_slice is
end entity;

architecture t of bf_uvvm_conditional_value_string_slice is
  procedure run(constant n : in natural; constant bb : in boolean; variable r : out string) is
    variable nn : natural := n;
  begin
    r := (r'range => 'x');
    r(nn + 1 to 2 * nn) := "TTTT" when bb else "FFFF";
    r(1 to nn) := "abcd" when not bb else "ab" & "CD" when nn = 4 else "zzzz";
  end procedure;
begin
  process
    variable r : string(1 to 8);
  begin
    run(4, true, r);
    assert r = "abCDTTTT" report "FAIL true: " & r severity failure;
    run(4, false, r);
    assert r = "abcdFFFF" report "FAIL false: " & r severity failure;
    report "PASS";
    wait;
  end process;
end architecture;


-- ==== bf_uvvm_constant_string_elaborated_once ====
-- The value of a constant is the value of its initializer when the
-- declaration is elaborated (IEEE 1076-2008 6.4.2.2, 14.4.2.5); later changes
-- to the objects the initializer read do not change it. UVVM string_methods_pkg
-- wrap_lines: constant C_TEXT_LINES_STR : string(1 to text_lines'length) :=
-- text_lines.all; then deallocate(text_lines) and reads of C_TEXT_LINES_STR.
-- nvc 1.23.1 and Vivado xsim 2025.2.1 pass.
use std.textio.all;
entity bf_uvvm_constant_string_elaborated_once is
end entity;
architecture t of bf_uvvm_constant_string_elaborated_once is
  procedure p(variable l : inout line; variable n : inout integer) is
    constant C_STR : string(1 to l'length) := l.all;
    constant C_ALL : string := l.all;
    constant C_N   : integer := n;
  begin
    l := new string'("zz");
    n := 7;
    assert C_STR = "abc" report "FAIL C_STR " & C_STR severity failure;
    assert C_ALL = "abc" report "FAIL C_ALL " & C_ALL severity failure;
    assert C_N = 3 report "FAIL C_N" severity failure;
  end procedure;
begin
  process
    variable l : line;
    variable n : integer := 3;
  begin
    l := new string'("abc");
    p(l, n);
    report "PASS";
    wait;
  end process;
end architecture;


-- ==== bf_uvvm_element_targets ====
-- Variable assignment targets that select a part of an object, as UVVM's
-- generic_queue_pkg and ti_vvc_framework_support_pkg write them:
-- * `r.f := (others => x)`: the target `r.f` is a selected name (8.3) whose
--   subtype is the element's; it is the aggregate's context (9.3.3.1,
--   10.6.2.1), so OTHERS stands for the element's index range, not for
--   elements of the record r.
-- * `a(i)(1 to n) := s`: a slice (8.5) of an indexed element of an array of
--   STRING; its bounds are checked when the assignment executes.
-- nvc 1.23.1 and Vivado xsim 2025.2.1 pass.
package bf_uvvm_element_targets_p is
  type t_cmd is record
    op  : integer;
    msg : string(1 to 8);
    raw : bit_vector(1 to 4);
  end record;
  type t_outer is record
    tag : character;
    cmd : t_cmd;
  end record;
  type t_names is array (integer range 0 to 3) of string(1 to 8);
  type t_store is protected
    procedure set(constant idx : integer; constant name : string);
    impure function get(constant idx : integer) return string;
  end protected;
end package;

package body bf_uvvm_element_targets_p is
  type t_store is protected body
    variable names : t_names := (others => (others => NUL));
    procedure set(constant idx : integer; constant name : string) is
      constant N : string(1 to name'length) := name;
    begin
      names(idx) := (others => NUL);
      names(idx)(1 to N'length) := N;
    end procedure;
    impure function get(constant idx : integer) return string is
    begin
      return names(idx);
    end function;
  end protected body;
end package body;

use work.bf_uvvm_element_targets_p.all;
entity bf_uvvm_element_targets is
end entity;

architecture t of bf_uvvm_element_targets is
  shared variable store : t_store;
begin
  process
    variable cmd   : t_cmd;
    variable outer : t_outer;
    variable names : t_names := (others => (others => 'z'));
    constant ab    : string := "ab";
  begin
    cmd.msg := (others => 'x');
    cmd.raw := (others => '1');
    cmd.msg(1 to ab'length) := ab;
    assert cmd.msg = "abxxxxxx" and cmd.raw = "1111"
      report "FAIL: record element aggregate" severity failure;
    outer.cmd.msg := (others => NUL);
    outer.cmd.raw := (2 => '1', others => '0');
    assert outer.cmd.msg(8) = NUL and outer.cmd.raw = "0100"
      report "FAIL: nested record element aggregate" severity failure;
    names(2) := (others => NUL);
    names(2)(1 to ab'length) := ab;
    assert names(2)(1 to 2) = "ab" and names(2)(3) = NUL and names(1)(1) = 'z'
      report "FAIL: slice of a STRING element" severity failure;
    store.set(1, "abc");
    assert store.get(1)(1 to 3) = "abc" and store.get(1)(4) = NUL
      report "FAIL: protected body slice of a STRING element" severity failure;
    report "PASS";
    wait;
  end process;
end architecture;


-- ==== bf_uvvm_generate_named_procedure_call ====
-- IEEE 1076-2019 11.4, 11.8: a concurrent procedure call in a generate
-- statement body may use named association. UVVM uvvm_assertions_tb calls
-- `assert_value(clk => clk, ena => ..., ...)` in an if-generate; fsim parsed
-- the call as an assignment target (FSIM-VHDL-PARSE-032).
-- Checked on nvc 1.23.1: PASS. Vivado xsim 2025.2.1: PASS.
package bf_uvvm_generate_named_procedure_call_pkg is
  procedure assert_value(signal clk : in bit; constant n : in integer;
                         signal total : inout integer);
end package;

package body bf_uvvm_generate_named_procedure_call_pkg is
  procedure assert_value(signal clk : in bit; constant n : in integer;
                         signal total : inout integer) is
  begin
    total <= n;
    wait;
  end procedure;
end package body;

use work.bf_uvvm_generate_named_procedure_call_pkg.all;

entity bf_uvvm_generate_named_procedure_call is
  generic (GC_TESTCASE : string := "assert_value");
end entity;

architecture test of bf_uvvm_generate_named_procedure_call is
  signal clk : bit;
  signal a, b, c : integer := 0;
begin
  g_if : if GC_TESTCASE = "assert_value" generate
    assert_value(
      clk   => clk,
      n     => 3,
      total => a);
  end generate;

  g_for : for i in 1 to 1 generate
    labelled : assert_value(clk => clk, n => 4 + i, total => b);
  end generate;

  assert_value(clk => clk, n => 7, total => c);

  check : process
  begin
    wait for 1 ns;
    assert a = 3 and b = 5 and c = 7
      report "FAIL a=" & integer'image(a) & " b=" & integer'image(b)
        & " c=" & integer'image(c)
      severity failure;
    report "PASS";
    wait;
  end process;
end architecture;


-- ==== bf_uvvm_heap_array_element_nested_part_write ====
-- IEEE 1076-2008 8.3, 8.4, 10.6.2.1: a variable assignment to a part, at any
-- depth, of an element of an array an access value designates (implicit
-- dereference, `p(i).m(j).values(k)`) writes that part of the designated
-- object and nothing else; the indices may be static or run-time values.
-- The UVVM shape: the generic queue and scoreboard keep arrays of records
-- of arrays in heap objects whose bounds the allocator gave.
entity bf_uvvm_heap_array_element_nested_part_write is
end entity;

architecture t of bf_uvvm_heap_array_element_nested_part_write is
  type t_inner is record
    values : integer_vector(0 to 3);
    tag : integer;
  end record;
  type t_inner_array is array (natural range <>) of t_inner;
  type t_outer is record
    m : t_inner_array(0 to 2);
    n : integer;
  end record;
  type t_outer_array is array (natural range <>) of t_outer;
  type t_ptr is access t_outer_array;
begin
  process
    variable p : t_ptr := new t_outer_array(0 to 1);
    variable i : integer := 1;
    variable j : integer := 3;
    variable k : integer := 0;
  begin
    -- Run-time indices.
    p(i).m(i).values := (1, 2, 3, 4);
    p(i).m(i).values(j) := 40;
    p(i).m(i).tag := 7;
    p(k).m(i + 1).tag := 8;
    assert p(1).m(1).values = (1, 2, 3, 40) report "FAIL run-time values" severity failure;
    assert p(i).m(i).tag = 7 and p(0).m(2).tag = 8 report "FAIL run-time tags" severity failure;

    -- Static indices.
    p(1).m(2).values := (5, 6, 7, 8);
    p(1).m(2).values(2) := 70;
    p(0).m(0).tag := 9;
    p(0).m(1) := ((11, 12, 13, 14), 15);
    assert p(i).m(i + 1).values = (5, 6, 70, 8) report "FAIL static values" severity failure;
    assert p(k).m(k).tag = 9 report "FAIL static tag" severity failure;
    assert p(0).m(1).values(3) = 14 and p(0).m(1).tag = 15 report "FAIL static element" severity failure;

    -- Mixed, and the object's other parts untouched.
    p(1).m(k).values(j - 1) := 33;
    p(i).n := 21;
    assert p(1).m(0).values(2) = 33 and p(1).n = 21 report "FAIL mixed" severity failure;
    assert p(1).m(0).values(0) = integer'left and p(1).m(0).tag = integer'left
      report "FAIL untouched element" severity failure;
    assert p(0).n = integer'left and p(0).m(2).values(0) = integer'left
      report "FAIL untouched object" severity failure;
    assert p(1).m(1).values = (1, 2, 3, 40) and p(1).m(1).tag = 7
      report "FAIL earlier writes kept" severity failure;
    report "PASS";
    wait;
  end process;
end architecture;


-- ==== bf_uvvm_heap_record_element_member ====
-- An element of a record element of an array an access value designates
-- (IEEE 1076-2008 8.1, 8.3, 8.4): read through an access-typed element of a
-- record (`r.p(i).min_value`, implicitly dereferenced), and assigned on its
-- own (`p(1).min_value := ...`, also nested `p(0).inner.code := ...`), the
-- other elements unchanged. UVVM rand_pkg:
-- MAXIMUM(length, find_leftmost(priv_uns_constraints.ran_incl(i).min_value,
-- '1') + 1).
-- nvc 1.23.1 and Vivado xsim 2025.2.1 pass.
library ieee;
use ieee.std_logic_1164.all;
use ieee.numeric_std.all;
entity bf_uvvm_heap_record_element_member is end entity;
architecture a of bf_uvvm_heap_record_element_member is
  type t_inner is record
    code : integer;
    flag : boolean;
  end record;
  type t_range_uns is record
    min_value : unsigned(127 downto 0);
    max_value : unsigned(127 downto 0);
    inner     : t_inner;
  end record;
  type t_vec is array (natural range <>) of t_range_uns;
  type t_ptr is access t_vec;
  type t_cons is record
    p : t_ptr;
  end record;
begin
  process
    variable p : t_ptr;
    variable r : t_cons;
    variable n : integer;
    variable total : integer := 0;
  begin
    p := new t_vec(0 to 2);
    for i in p'range loop
      p(i) := (to_unsigned(0, 128), to_unsigned(1, 128), (-1, false));
    end loop;
    p(1).min_value := to_unsigned(37, 128);
    p(2).max_value := shift_left(to_unsigned(1, 128), 100);
    p(0).inner.code := -42;
    p(2).inner.flag := true;
    r.p := p;
    assert p(1).max_value = 1 report "FAIL neighbour" severity failure;
    assert p(1).inner = (-1, false) report "FAIL neighbour record" severity failure;
    assert p(0).inner.code = -42 report "FAIL nested" severity failure;
    assert not p(0).inner.flag report "FAIL nested neighbour" severity failure;
    assert p(2).inner = (-1, true) report "FAIL nested flag" severity failure;
    for i in 0 to r.p'length - 1 loop
      n := maximum(3, find_leftmost(r.p(i).min_value, '1') + 1);
      total := total + n;
      n := find_leftmost(r.p(i).max_value, '1');
      total := total + n;
    end loop;
    -- min: 3, 6, 3; max: 0, 0, 100.
    assert total = 112 report "FAIL total " & integer'image(total) severity failure;
    report "PASS";
    wait;
  end process;
end architecture;
