-- fsim: top=bf_uvvm_access_shaped_record_element_write(t) std=2008
-- SPDX-License-Identifier: Apache-2.0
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
