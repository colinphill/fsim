-- fsim: top=bf_uvvm_protected_heap_shared_by_processes(t) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2008 5.4, 5.6.2: an access value a private variable of a shared
-- protected object holds designates the same object whichever process calls
-- the object's methods. Process a allocates through one method; process b
-- updates and reads the designated object through others, and allocates a
-- second object that process a then reads (UVVM ti_protected_types_pkg's
-- activity registry). nvc 1.23.1 PASS; Vivado xsim 2025.2.1 fails
-- "FAIL first length" (process b does not see process a's object).
package bf_uvvm_heap_registry_pkg is
  type t_registry is protected
    impure function add(n : natural) return natural;
    procedure set(idx : natural; e : natural; v : boolean);
    impure function get(idx : natural; e : natural) return boolean;
    impure function length(idx : natural) return natural;
  end protected;
end package;

package body bf_uvvm_heap_registry_pkg is
  type t_registry is protected body
    type t_bools is array (natural range <>) of boolean;
    type t_bools_ptr is access t_bools;
    type t_state is record
      activity : t_bools_ptr;
      last : integer;
    end record;
    type t_item is record
      id : natural;
      state : t_state;
    end record;
    type t_items is array (natural range <>) of t_item;
    variable items : t_items(0 to 3);
    variable last_idx : integer := -1;

    impure function add(n : natural) return natural is
    begin
      last_idx := last_idx + 1;
      items(last_idx).id := n;
      items(last_idx).state.activity := new t_bools(0 to n - 1);
      items(last_idx).state.activity.all := (0 to n - 1 => false);
      return last_idx;
    end function;

    procedure set(idx : natural; e : natural; v : boolean) is
    begin
      items(idx).state.activity(e) := v;
    end procedure;

    impure function get(idx : natural; e : natural) return boolean is
    begin
      return items(idx).state.activity(e);
    end function;

    impure function length(idx : natural) return natural is
    begin
      return items(idx).state.activity'length;
    end function;
  end protected body;
end package body;

use work.bf_uvvm_heap_registry_pkg.all;
package bf_uvvm_heap_registry_inst_pkg is
  shared variable registry : t_registry;
end package;

use work.bf_uvvm_heap_registry_inst_pkg.all;
entity bf_uvvm_protected_heap_shared_by_processes is
end entity;

architecture t of bf_uvvm_protected_heap_shared_by_processes is
  signal first : integer := -1;
  signal second : integer := -1;
begin
  a : process
  begin
    first <= registry.add(3);
    wait until second >= 0;
    assert registry.length(second) = 5 report "FAIL second length" severity failure;
    assert registry.get(second, 4) and not registry.get(second, 0)
      report "FAIL second value" severity failure;
    assert registry.get(first, 2) and not registry.get(first, 1)
      report "FAIL first value seen by a" severity failure;
    report "PASS";
    wait;
  end process;

  b : process
    variable idx : natural;
  begin
    wait until first >= 0;
    assert registry.length(first) = 3 report "FAIL first length" severity failure;
    registry.set(first, 2, true);
    assert registry.get(first, 2) and not registry.get(first, 1)
      report "FAIL first value" severity failure;
    idx := registry.add(5);
    registry.set(idx, 4, true);
    second <= idx;
    wait;
  end process;
end architecture;
