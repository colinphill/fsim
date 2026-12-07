-- SPDX-License-Identifier: Apache-2.0
--
-- Protected method programs shared by every object of the type (REPLAN R4):
-- private variables, a heap of a private access variable, and a private
-- protected object with a heap of its own, on package shared variables and
-- a process variable, from two processes.
package pslots_pkg is
  type t_log is protected
    procedure push(v : integer);
    impure function total return integer;
    impure function count return natural;
  end protected t_log;
  type t_acc is protected
    procedure add(v : integer);
    procedure add_twice(v : integer);
    impure function get return integer;
    impure function logged return integer;
    impure function entries return natural;
    impure function name return string;
    procedure set_name(s : string);
  end protected t_acc;
end package pslots_pkg;

package body pslots_pkg is
  type t_log is protected body
    type t_node;
    type t_node_ptr is access t_node;
    type t_node is record
      value : integer;
      link  : t_node_ptr;
    end record;
    variable head : t_node_ptr := null;
    variable n    : natural := 0;
    procedure push(v : integer) is
    begin
      head := new t_node'(v, head);
      n := n + 1;
    end procedure;
    impure function total return integer is
      variable p : t_node_ptr := head;
      variable s : integer := 0;
    begin
      while p /= null loop
        s := s + p.value;
        p := p.link;
      end loop;
      return s;
    end function;
    impure function count return natural is
    begin
      return n;
    end function;
  end protected body t_log;

  type t_acc is protected body
    type t_int_ptr is access integer;
    variable sum   : integer := 0;
    variable last  : t_int_ptr := new integer'(0);
    variable tag : string(1 to 4) := "none";
    variable log   : t_log;
    procedure add(v : integer) is
    begin
      sum := sum + v;
      last.all := v;
      log.push(v);
    end procedure;
    procedure add_twice(v : integer) is
    begin
      add(v);
      add(v);
    end procedure;
    impure function get return integer is
    begin
      return sum * 1000 + last.all;
    end function;
    impure function logged return integer is
    begin
      return log.total;
    end function;
    impure function entries return natural is
    begin
      return log.count;
    end function;
    impure function name return string is
    begin
      return tag;
    end function;
    procedure set_name(s : string) is
    begin
      tag := s;
    end procedure;
  end protected body t_acc;
end package body pslots_pkg;

use work.pslots_pkg.all;
package pslots_objects is
  shared variable a : t_acc;
  shared variable b : t_acc;
  shared variable c : t_acc;
end package pslots_objects;

use work.pslots_pkg.all;
use work.pslots_objects.all;
entity protected_slots is
end entity protected_slots;

architecture test of protected_slots is
  signal done1, done2 : boolean := false;
begin
  p1 : process
  begin
    a.set_name("objA");
    a.add(5);
    a.add_twice(7);
    b.add(100);
    done1 <= true;
    wait;
  end process;

  p2 : process
    variable mine : t_acc;
  begin
    c.set_name("objC");
    c.add(3);
    mine.add(11);
    mine.add_twice(2);
    wait until done1;
    b.add_twice(1);
    report "ctx mg=" & integer'image(mine.get);
    report "ctx ml=" & integer'image(mine.logged);
    report "ctx me=" & integer'image(mine.entries);
    report "ctx mn=" & integer'image(boolean'pos(mine.name = "none"));
    done2 <= true;
    wait;
  end process;

  check : process
  begin
    wait until done1 and done2;
    report "ctx ag=" & integer'image(a.get);
    report "ctx al=" & integer'image(a.logged);
    report "ctx ae=" & integer'image(a.entries);
    report "ctx bg=" & integer'image(b.get);
    report "ctx bl=" & integer'image(b.logged);
    report "ctx be=" & integer'image(b.entries);
    report "ctx cg=" & integer'image(c.get);
    report "ctx cl=" & integer'image(c.logged);
    report "ctx ce=" & integer'image(c.entries);
    report "ctx an=" & integer'image(boolean'pos(a.name = "objA"));
    report "ctx bn=" & integer'image(boolean'pos(b.name = "none"));
    report "ctx cn=" & integer'image(boolean'pos(c.name = "objC"));
    wait;
  end process;
end architecture test;
