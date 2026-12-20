-- fsim: top=bf_vhdl_protected_formal_heaps std=2008
-- SPDX-License-Identifier: Apache-2.0
-- A method with protected-type formals allocates objects (IEEE 1076-2008 4.2.2.1,
-- 5.6.2, 8.4): each `new` gives an access value of its own, whichever way the
-- method's activation runs, and an array of arrays' row slices do not change it.
library ieee;
use ieee.std_logic_1164.all;
package bf_vhdl_protected_formal_heaps_pkg is
  type item is record v : integer; w : integer_vector(0 to 3); end record;
  type items is array (natural range <>) of item;
  function one(v : integer) return items;
  type node; type ptr is access node;
  type node is record v : integer; s : std_logic; nx : ptr; end record;
  type list_t is protected
    procedure add(x : items; name : string := "");
    procedure join(variable l1, l2 : inout list_t);
    impure function value_at(k : integer) return integer;
    impure function total return integer;
    impure function count return integer;
  end protected;
end;
package body bf_vhdl_protected_formal_heaps_pkg is
  function one(v : integer) return items is
    variable r : items(0 to 0);
  begin
    r(0).v := v;
    return r;
  end;
  type list_t is protected body
    variable head : ptr;
    variable n : integer := 0;
    procedure add(x : items; name : string := "") is
      variable a, b : ptr;
    begin
      a := new node'(x(x'low).v, '0', null);
      b := new node'(x(x'low).v + 100, '1', null);
      a.nx := b;
      b.nx := head;
      head := a;
      n := n + 2;
    end;
    impure function value_at(k : integer) return integer is
      variable p : ptr := head;
    begin
      for i in 1 to k loop p := p.nx; end loop;
      return p.v;
    end;
    procedure join(variable l1, l2 : inout list_t) is
      variable a, b : ptr;
    begin
      a := new node'(l1.value_at(0), '0', null);
      b := new node'(l2.value_at(0), '1', null);
      a.nx := b;
      b.nx := head;
      head := a;
      n := n + 2;
    end;
    impure function total return integer is
      variable p : ptr := head; variable t : integer := 0;
    begin
      while p /= null loop t := t + p.v; p := p.nx; end loop;
      return t;
    end;
    impure function count return integer is
      variable p : ptr := head; variable t : integer := 0;
    begin
      while p /= null and t < 100 loop t := t + 1; p := p.nx; end loop;
      return t;
    end;
  end protected body;
end;
use work.bf_vhdl_protected_formal_heaps_pkg.all;
entity bf_vhdl_protected_formal_heaps is end;
architecture t of bf_vhdl_protected_formal_heaps is
  shared variable l, m, x : list_t;
begin
  process
    type rows is array (natural range <>) of integer_vector;
    variable t : integer := 0;
    procedure check(a : rows; r : out integer) is
      variable n, s : integer := 0;
    begin
      for i in 0 to a'length - 1 loop
        n := 0;
        for j in 0 to a(i)'length - 1 loop
          n := n + 1;
          s := s + a(i)(j) * n;
        end loop;
      end loop;
      r := s;
    end;
    procedure sum(x, y : integer_vector; r : out integer) is
      variable v : rows(0 to 1)(0 to maximum(x'length, y'length) - 1)
        := (others => (others => 0));
    begin
      v(0)(0 to x'length - 1) := x;
      v(1)(0 to y'length - 1) := y;
      check(v, r);
    end;
  begin
    sum((0 => 100), (12, 14, 16), t);
    assert t = 188 report "sum " & integer'image(t) severity error;
    l.add(one(1)); l.add(one(2)); l.add(one(3));
    assert l.count = 6 report "count " & integer'image(l.count) severity error;
    assert l.total = 312 report "total " & integer'image(l.total) severity error;
    m.add(one(7));
    x.join(l, m);
    x.join(m, l);
    assert x.count = 4 report "joined count " & integer'image(x.count) severity error;
    assert x.total = 20 report "joined total " & integer'image(x.total) severity error;
    report "PASS";
    wait;
  end process;
end;
