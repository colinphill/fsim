-- fsim: top=bf_uvvm_protected_record_access_member(t) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- An access value held by a member of a record that is an element of an
-- array (`entries(idx).state.activity`) denotes the designated array when it
-- is the prefix of an attribute or an indexed name (IEEE 1076-2008 8.1,
-- 8.4, 16.2.3): its 'RANGE is that of the allocated object, known only at
-- run time. UVVM ti_protected_types_pkg priv_get_vvc_activity:
-- for i in priv_registered_vvc(vvc_idx).vvc_state.activity'range loop.
-- nvc 1.23.1 passes. Vivado xsim 2025.2.1 analyzes and elaborates it; its
-- kernel then stops with FATAL_ERROR (an exceptional condition) at time 0.
package bf_uvvm_protected_record_access_member_pkg is
  type t_activity is (INACTIVE, ACTIVE);
  type t_activity_array is array (natural range <>) of t_activity;
  type t_activity_array_ptr is access t_activity_array;
  type t_state is record
    activity : t_activity_array_ptr;
    n : natural;
  end record;
  type t_entry is record
    state : t_state;
  end record;
  type t_entries is array (natural range <>) of t_entry;
  type t_reg is protected
    procedure add(k : natural);
    impure function any_active(idx : natural) return boolean;
    impure function count return natural;
    impure function high_of(idx : natural) return natural;
  end protected;
end package;
package body bf_uvvm_protected_record_access_member_pkg is
  type t_reg is protected body
    variable entries : t_entries(0 to 3);
    variable last : integer := -1;
    procedure add(k : natural) is
    begin
      last := last + 1;
      entries(last).state.activity := new t_activity_array(0 to k - 1);
      entries(last).state.n := k;
      for j in 0 to k - 1 loop
        entries(last).state.activity(j) := INACTIVE;
      end loop;
      entries(last).state.activity(k - 1) := ACTIVE;
    end procedure;
    impure function any_active(idx : natural) return boolean is
    begin
      for i in entries(idx).state.activity'range loop
        if entries(idx).state.activity(i) = ACTIVE then
          return true;
        end if;
      end loop;
      return false;
    end function;
    impure function count return natural is
      variable c : natural := 0;
    begin
      for idx in 0 to last loop
        for sub in entries(idx).state.activity'range loop
          c := c + 1;
        end loop;
      end loop;
      return c;
    end function;
    impure function high_of(idx : natural) return natural is
    begin
      return entries(idx).state.activity'high;
    end function;
  end protected body;
end package body;
use work.bf_uvvm_protected_record_access_member_pkg.all;
entity bf_uvvm_protected_record_access_member is
end entity;
architecture t of bf_uvvm_protected_record_access_member is
  shared variable reg : t_reg;
begin
  process
  begin
    reg.add(2);
    reg.add(3);
    assert reg.any_active(0) and reg.any_active(1)
      report "FAIL active" severity failure;
    assert reg.count = 5
      report "FAIL count " & integer'image(reg.count) severity failure;
    assert reg.high_of(1) = 2
      report "FAIL high " & integer'image(reg.high_of(1)) severity failure;
    report "PASS";
    wait;
  end process;
end architecture;
