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
-- Fable C3 audit S1 (12-11): values another holder must keep while the
-- variable is edited in place: a method-local copy, a returned whole value,
-- one object loaded from another, an inout actual, direct and mutual
-- recursion, record/string/scalar members, a side-effect function inside an
-- assignment to the variable, seventeen methods holding it at once, and a
-- heap node deallocated between edits.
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

package pv2_pkg is
  type pair is record
    x : integer;
    y : integer;
  end record;
  type rich is protected
    procedure set(i : natural; v : integer);
    procedure bump(i : natural);
    impure function get(i : natural) return integer;
    impure function all_of return int_array;
    procedure load(v : int_array);
    procedure local_copy(before : out integer; later : out integer);
    procedure snapshot_call(before : out integer; later : out integer);
    procedure inout_actual;
    procedure rec(n : natural);
    procedure even_step(n : natural);
    procedure odd_step(n : natural);
    procedure members;
    impure function members_image return string;
    procedure side_assign;
    procedure deep;
    procedure push(v : integer);
    procedure pop_free;
    impure function heap_sum return integer;
  end protected rich;
end package;

package body pv2_pkg is
  type rich is protected body
    variable arr : int_array(0 to 7) := (others => 0);
    variable pr : pair := (0, 0);
    variable name : string(1 to 5) := "abcde";
    variable count : integer := 0;
    variable list : node_ptr := null;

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

    impure function all_of return int_array is
    begin
      return arr;
    end function;

    procedure load(v : int_array) is
    begin
      arr := v;
    end procedure;

    -- A method-local copy taken before an edit keeps the old value.
    procedure local_copy(before : out integer; later : out integer) is
      variable snap : int_array(0 to 7);
    begin
      arr(0) := 40;
      snap := arr;
      arr(0) := 41;
      bump(0);                      -- 42
      before := snap(0);            -- 40
      later := arr(0);              -- 42
    end procedure;

    -- A function returning the whole variable, then a method edits it.
    procedure snapshot_call(before : out integer; later : out integer) is
      variable snap : int_array(0 to 7);
    begin
      arr(1) := 50;
      snap := all_of;
      bump(1);                      -- 51
      arr(1) := arr(1) + 1;         -- 52
      before := snap(1);            -- 50
      later := arr(1);              -- 52
    end procedure;

    procedure double_all(x : inout int_array) is
    begin
      for k in x'range loop
        x(k) := x(k) * 2;
      end loop;
    end procedure;

    -- The variable as an inout actual of a local procedure.
    procedure inout_actual is
    begin
      arr(2) := 3;
      double_all(arr);              -- arr(2) = 6, others doubled
      arr(2) := arr(2) + 1;         -- 7
    end procedure;

    -- Direct recursion: each frame edits before and after the inner call.
    procedure rec(n : natural) is
    begin
      arr(3) := arr(3) + n;
      if n > 0 then
        rec(n - 1);
      end if;
      arr(3) := arr(3) * 2;
    end procedure;

    -- Mutual recursion.
    procedure even_step(n : natural) is
    begin
      arr(4) := arr(4) + 1;
      if n > 0 then
        odd_step(n - 1);
      end if;
      arr(4) := arr(4) + 10;
    end procedure;

    procedure odd_step(n : natural) is
    begin
      arr(4) := arr(4) * 3;
      if n > 0 then
        even_step(n - 1);
      end if;
    end procedure;

    -- Record, string and scalar members edited around calls.
    procedure members is
    begin
      pr.x := 5;
      count := count + 1;
      name(1) := 'z';
      bump(5);
      pr.y := pr.x + arr(5);        -- 5 + 1
      count := count * 10;
      name(5) := name(1);
    end procedure;

    impure function members_image return string is
    begin
      return integer'image(pr.x) & "," & integer'image(pr.y) & "," & name & ","
        & integer'image(count);
    end function;

    -- A function with a side effect on the variable inside an assignment to it.
    impure function side(i : natural) return integer is
    begin
      arr(i) := 77;
      arr(6) := 9;
      return 8;
    end function;

    procedure side_assign is
    begin
      arr(7) := 1;
      arr(7) := side(7);            -- 8: the target assigned after the call
      arr(6) := arr(6) + arr(7);    -- 9 + 8
    end procedure;

    -- More than sixteen method programs holding the object at once.
    procedure m17 is begin arr(0) := arr(0) + 17; end procedure;
    procedure m16 is begin arr(0) := arr(0) + 16; m17; arr(0) := arr(0) mod 1000; end procedure;
    procedure m15 is begin arr(0) := arr(0) + 15; m16; arr(0) := arr(0) * 2; end procedure;
    procedure m14 is begin arr(0) := arr(0) + 14; m15; arr(0) := arr(0) mod 1000; end procedure;
    procedure m13 is begin arr(0) := arr(0) + 13; m14; arr(0) := arr(0) * 2; end procedure;
    procedure m12 is begin arr(0) := arr(0) + 12; m13; arr(0) := arr(0) mod 1000; end procedure;
    procedure m11 is begin arr(0) := arr(0) + 11; m12; arr(0) := arr(0) * 2; end procedure;
    procedure m10 is begin arr(0) := arr(0) + 10; m11; arr(0) := arr(0) mod 1000; end procedure;
    procedure m09 is begin arr(0) := arr(0) + 9; m10; arr(0) := arr(0) * 2; end procedure;
    procedure m08 is begin arr(0) := arr(0) + 8; m09; arr(0) := arr(0) mod 1000; end procedure;
    procedure m07 is begin arr(0) := arr(0) + 7; m08; arr(0) := arr(0) * 2; end procedure;
    procedure m06 is begin arr(0) := arr(0) + 6; m07; arr(0) := arr(0) mod 1000; end procedure;
    procedure m05 is begin arr(0) := arr(0) + 5; m06; arr(0) := arr(0) * 2; end procedure;
    procedure m04 is begin arr(0) := arr(0) + 4; m05; arr(0) := arr(0) mod 1000; end procedure;
    procedure m03 is begin arr(0) := arr(0) + 3; m04; arr(0) := arr(0) * 2; end procedure;
    procedure m02 is begin arr(0) := arr(0) + 2; m03; arr(0) := arr(0) mod 1000; end procedure;
    procedure m01 is begin arr(0) := arr(0) + 1; m02; arr(0) := arr(0) * 2; end procedure;

    procedure deep is
    begin
      arr(0) := 0;
      m01;
      m01;
    end procedure;

    procedure push(v : integer) is
    begin
      list := new node'(v, list);
    end procedure;

    -- The head node deallocated while the list is edited around it.
    procedure pop_free is
      variable old : node_ptr := list;
    begin
      list := list.next_node;
      deallocate(old);
      list.value := list.value + 100;
    end procedure;

    impure function heap_sum return integer is
      variable p : node_ptr := list;
      variable total : integer := 0;
    begin
      while p /= null loop
        total := total + p.value;
        p := p.next_node;
      end loop;
      return total;
    end function;
  end protected body rich;
end package body;

use work.pv_pkg.all;
use work.pv2_pkg.all;

entity top is
end entity;

architecture sim of top is
  shared variable a : store;
  shared variable b : store;
  shared variable c : rich;
  shared variable d : rich;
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

  p3 : process
    variable b4, af : integer;
    variable v : int_array(0 to 7);
  begin
    wait for 3 ns;                  -- after p1 and p2: one report order
    c.local_copy(b4, af);
    report "views local before=" & integer'image(b4) & " after=" & integer'image(af);
    c.snapshot_call(b4, af);
    report "views snapshot before=" & integer'image(b4) & " after=" & integer'image(af);
    v := c.all_of;
    c.bump(0);
    report "views returned v0=" & integer'image(v(0)) & " c0=" & integer'image(c.get(0));
    d.load(c.all_of);
    d.bump(1);
    c.bump(1);
    c.bump(1);
    report "views copied c1=" & integer'image(c.get(1)) & " d1=" & integer'image(d.get(1))
      & " d0=" & integer'image(d.get(0));
    c.inout_actual;
    report "views inout c0=" & integer'image(c.get(0)) & " c1=" & integer'image(c.get(1))
      & " c2=" & integer'image(c.get(2));
    c.rec(4);
    c.even_step(5);
    report "views recursion c3=" & integer'image(c.get(3)) & " c4=" & integer'image(c.get(4));
    c.members;
    c.members;
    report "views members " & c.members_image & " c5=" & integer'image(c.get(5));
    c.side_assign;
    report "views side c6=" & integer'image(c.get(6)) & " c7=" & integer'image(c.get(7));
    d.deep;
    report "views deep d0=" & integer'image(d.get(0)) & " c0=" & integer'image(c.get(0));
    d.push(1);
    d.push(2);
    d.push(3);
    d.pop_free;
    d.push(10);
    report "views deallocate d heap=" & integer'image(d.heap_sum) & " c heap=" & integer'image(c.heap_sum);
    wait;
  end process;
end architecture;
