-- SPDX-License-Identifier: Apache-2.0
--
-- Owner Q-C3-1 (REPLAN C3e): the kernel edits a protected object's variables in
-- place through the views the lowering keeps of them (one per frame, written
-- back before every call and read again after it). Reports verified equal on
-- nvc 1.23.1 and Vivado xsim 2025.2.1.
-- Protected-object variables edited in place: a method edits elements of
-- its object's variables, calls other methods of the same object (which
-- read and edit them), and reads them again; a returned method's edits are
-- seen by the next method; two objects of one type stay apart; a heap of
-- records behind an access type is edited through nested calls.
package pv_pkg is
  type int_array is array (natural range <>) of integer;
  type node;
  type node_ptr is access node;
  type node is record
    value : integer;
    next_node : node_ptr;
  end record;
  type store is protected
    procedure set(i : natural; v : integer);
    procedure bump(i : natural);
    impure function get(i : natural) return integer;
    procedure nested(i : natural);
    procedure reset_all(v : integer);
    procedure replaced;
    procedure chain(i : natural);
    impure function sum return integer;
    procedure push(v : integer);
    procedure bump_head;
    procedure nested_heap;
    impure function heap_sum return integer;
  end protected store;
end package;

package body pv_pkg is
  type store is protected body
    variable arr : int_array(0 to 7) := (others => 0);
    variable head : node_ptr := null;

    procedure set(i : natural; v : integer) is
    begin
      arr(i) := v;
    end procedure;

    procedure bump(i : natural) is
    begin
      arr(i) := arr(i) + 1;
    end procedure;

    impure function get(i : natural) return integer is
    begin
      return arr(i);
    end function;

    procedure nested(i : natural) is
      variable seen : integer;
    begin
      arr(i) := 10;
      bump(i);                      -- the callee reads 10, writes 11
      seen := get(i);               -- 11
      arr(i + 1) := seen * 2;       -- 22
      bump(i + 1);                  -- 23
      arr(i + 2) := arr(i) + arr(i + 1);  -- 34
    end procedure;

    procedure reset_all(v : integer) is
    begin
      arr := (others => v);
    end procedure;

    procedure replaced is
    begin
      arr(0) := 1;
      reset_all(5);                 -- the whole variable replaced by the callee
      arr(1) := arr(0) + arr(1);    -- 10: the callee's value, not the 1
      bump(0);                      -- 6
    end procedure;

    procedure chain(i : natural) is
    begin
      arr(i) := 1;
      nested(i + 1);                -- edits i+1 .. i+3
      arr(i) := arr(i) + arr(i + 3);      -- 1 + 34
    end procedure;

    impure function sum return integer is
      variable total : integer := 0;
    begin
      for k in arr'range loop
        total := total + arr(k);
      end loop;
      return total;
    end function;

    procedure push(v : integer) is
    begin
      head := new node'(v, head);
    end procedure;

    procedure bump_head is
    begin
      head.value := head.value + 100;
    end procedure;

    procedure nested_heap is
    begin
      head.value := head.value + 1;
      bump_head;                    -- sees the +1, adds 100
      head.next_node.value := head.value * 2;
    end procedure;

    impure function heap_sum return integer is
      variable p : node_ptr := head;
      variable total : integer := 0;
    begin
      while p /= null loop
        total := total + p.value;
        p := p.next_node;
      end loop;
      return total;
    end function;
  end protected body store;
end package body;

use work.pv_pkg.all;

entity top is
end entity;

architecture sim of top is
  shared variable a : store;
  shared variable b : store;
begin
  p1 : process
  begin
    a.nested(0);
    report "views nested a0=" & integer'image(a.get(0)) & " a1=" & integer'image(a.get(1))
      & " a2=" & integer'image(a.get(2)) & " sum=" & integer'image(a.sum);
    a.chain(3);
    report "views chain a3=" & integer'image(a.get(3)) & " a4=" & integer'image(a.get(4))
      & " a6=" & integer'image(a.get(6)) & " sum=" & integer'image(a.sum);
    b.set(0, 7);
    b.bump(0);
    report "views objects a0=" & integer'image(a.get(0)) & " b0=" & integer'image(b.get(0))
      & " bsum=" & integer'image(b.sum);
    for k in 1 to 3 loop
      a.bump(7);
    end loop;
    report "views loop a7=" & integer'image(a.get(7));
    b.replaced;
    report "views replaced b0=" & integer'image(b.get(0)) & " b1=" & integer'image(b.get(1))
      & " bsum=" & integer'image(b.sum);
    a.push(1);
    a.push(2);
    a.nested_heap;
    report "views heap sum=" & integer'image(a.heap_sum);
    wait for 1 ns;
    report "views after wait a7=" & integer'image(a.get(7)) & " heap sum=" & integer'image(a.heap_sum);
    wait;
  end process;

  p2 : process
  begin
    wait for 2 ns;
    a.bump(7);                      -- another process, after p1's edits
    report "views p2 a7=" & integer'image(a.get(7));
    wait;
  end process;
end architecture;
