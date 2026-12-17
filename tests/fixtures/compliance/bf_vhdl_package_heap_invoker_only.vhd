-- fsim: top=bf_vhdl_package_heap_invoker_only(sim) std=2008
-- SPDX-License-Identifier: Apache-2.0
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
