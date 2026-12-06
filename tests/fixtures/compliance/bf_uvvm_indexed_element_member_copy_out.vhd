-- fsim: top=bf_uvvm_indexed_element_member_copy_out(t) std=2008 compat=legacy-unprotected-shared-variable
-- SPDX-License-Identifier: Apache-2.0
-- A record element of an array element as the actual of an inout formal: the
-- element at a static index, at a run-time index, and through an alias of an
-- element of a shared variable at a generic index; the formal's value is copied
-- back to that element only (IEEE 1076-2008 4.2.2.2, 6.6.2, 8.3, 8.4; UVVM
-- sbi_vvc disable_log_msg(..., vvc_config.msg_id_panel, ...)).
-- nvc 1.23.1 (--relaxed) and xsim 2025.2.1: PASS.
package bf_uvvm_indexed_element_member_copy_out_pkg is
  type t_msg_id is (ID_A, ID_B, ID_C);
  type t_panel is array (t_msg_id) of boolean;
  type t_config is record
    count : natural;
    panel : t_panel;
  end record;
  type t_config_array is array (natural range <>) of t_config;
  shared variable shared_config : t_config_array(0 to 2) := (others => (0, (others => true)));
  procedure disable(constant id : in t_msg_id; variable panel : inout t_panel);
end package;
package body bf_uvvm_indexed_element_member_copy_out_pkg is
  procedure disable(constant id : in t_msg_id; variable panel : inout t_panel) is
  begin
    panel(id) := false;
  end procedure;
end package body;
use work.bf_uvvm_indexed_element_member_copy_out_pkg.all;
entity bf_uvvm_indexed_element_member_copy_out is
  generic (GC_INSTANCE_IDX : natural := 1);
end entity;
architecture t of bf_uvvm_indexed_element_member_copy_out is
  type t_r is record
    a : natural;
    n : natural;
  end record;
  type t_ra is array (natural range <>) of t_r;
  procedure bump(variable x : inout natural) is
  begin
    x := x + 5;
  end procedure;
  alias vvc_config : t_config is shared_config(GC_INSTANCE_IDX);
begin
  process
    variable v : t_ra(0 to 3) := (others => (0, 0));
    variable i : natural := 2;
  begin
    bump(v(1).n);
    bump(v(i).a);
    i := 3;
    bump(v(i).n);
    bump(v(i).n);
    assert v(1).n = 5 and v(1).a = 0 and v(2).a = 5 and v(2).n = 0
      and v(3).n = 10 and v(3).a = 0 and v(0) = (0, 0)
      report "FAIL bump" severity failure;
    disable(ID_B, vvc_config.panel);
    disable(ID_C, shared_config(i - 3).panel);
    assert shared_config(1).panel = (true, false, true)
      and shared_config(0).panel = (true, true, false)
      and shared_config(2).panel = (true, true, true)
      and shared_config(1).count = 0
      report "FAIL disable" severity failure;
    report "PASS";
    wait;
  end process;
end architecture;
