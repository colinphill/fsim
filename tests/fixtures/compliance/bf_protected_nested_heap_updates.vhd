-- fsim: top=bf_protected_nested_heap_updates(test) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2008 5.6.2, 4.2.2.1, 9.3.7: a protected type's variables,
-- including the heap its access values designate, are one object: a
-- method that calls another method of the same object sees and keeps that
-- call's updates (allocations, the count, an array element), and its own
-- later updates keep them too. fsim loads a protected method's heap tables
-- and variables per call; a private copy written back whole would drop a
-- nested call's updates, and copying the growing heap tables per call made
-- UVVM's scoreboard quadratic.
-- Checked on nvc 1.23.1 and Vivado xsim 2025.2.1: PASS.
library ieee;
use ieee.std_logic_1164.all;

package bf_protected_nested_heap_updates_pkg is
  type t_store is protected
    procedure add(constant v : in integer);
    procedure add_nested(constant v : in integer);
    procedure drop_first;
    impure function count return natural;
    impure function sum return integer;
    impure function history(constant i : in natural) return integer;
  end protected;
end package;

package body bf_protected_nested_heap_updates_pkg is
  type t_store is protected body
    type t_node;
    type t_node_ptr is access t_node;
    type t_node is record
      val  : integer;
      link : t_node_ptr;
    end record;
    variable head : t_node_ptr := null;
    variable n    : natural := 0;
    variable hist : integer_vector(0 to 7) := (others => 0);

    procedure add(constant v : in integer) is
    begin
      head := new t_node'(v, head);
      n := n + 1;
      hist(n mod 8) := v;
    end procedure;

    procedure add_nested(constant v : in integer) is
      variable mine : t_node_ptr;
    begin
      -- Allocated before the nested calls, linked after them.
      mine := new t_node'(v * 10, null);
      add(v);
      hist(0) := hist(0) + 100;
      mine.link := head;
      head := mine;
      n := n + 1;
      add(v + 1);
    end procedure;

    procedure drop_first is
      variable old : t_node_ptr;
    begin
      if head /= null then
        old := head;
        head := head.link;
        deallocate(old);
        n := n - 1;
      end if;
    end procedure;

    impure function count return natural is
      variable p : t_node_ptr := head;
      variable c : natural := 0;
    begin
      while p /= null loop
        c := c + 1;
        p := p.link;
      end loop;
      assert c = n report "FAIL list length " & integer'image(c)
        & " /= count " & integer'image(n) severity failure;
      return c;
    end function;

    impure function sum return integer is
      variable p : t_node_ptr := head;
      variable s : integer := 0;
    begin
      while p /= null loop
        s := s + p.val;
        p := p.link;
      end loop;
      return s;
    end function;

    impure function history(constant i : in natural) return integer is
    begin
      return hist(i);
    end function;
  end protected body;
end package body;

library ieee;
use ieee.std_logic_1164.all;
use work.bf_protected_nested_heap_updates_pkg.all;

entity bf_protected_nested_heap_updates is
end entity;

architecture test of bf_protected_nested_heap_updates is
  shared variable store : t_store;
begin
  process
  begin
    store.add(1);
    store.add_nested(5);
    -- 1, then 5, 50 and 6.
    assert store.count = 4 report "FAIL count " & integer'image(store.count)
      severity failure;
    assert store.sum = 62 report "FAIL sum " & integer'image(store.sum)
      severity failure;
    -- hist(1) = 1, hist(2) = 5 (nested), hist(0) = 100, hist(4) = 6.
    assert store.history(1) = 1 and store.history(2) = 5
      and store.history(0) = 100 and store.history(4) = 6
      report "FAIL history" severity failure;
    for i in 1 to 200 loop
      store.add_nested(i);
    end loop;
    assert store.count = 604 report "FAIL count after loop "
      & integer'image(store.count) severity failure;
    store.drop_first;
    store.drop_first;
    assert store.count = 602 report "FAIL count after drop "
      & integer'image(store.count) severity failure;
    -- Each add_nested(i) adds i + 10 i + (i + 1) = 12 i + 1; the last two
    -- nodes added (201, then 2000) are dropped.
    assert store.sum = 62 + 12 * 20100 + 200 - 201 - 2000
      report "FAIL sum after loop " & integer'image(store.sum) severity failure;
    report "PASS";
    wait;
  end process;
end architecture;
