-- SPDX-License-Identifier: Apache-2.0
-- A protected method passes its object's heap to a package procedure that
-- allocates in it (IEEE 1076-2008 5.4.1, 5.6.2), 25,000 times.
library ieee; use ieee.std_logic_1164.all; use ieee.numeric_std.all;
package heap_swap_pkg is
  type node;
  type np is access node;
  type node is record v : integer; nxt : np; end record;
  type ivec is array (natural range <>) of integer;
  type ivp is access ivec;
  procedure push(variable h : inout np; v : integer);
  procedure grow(variable a : inout ivp; n : natural);
  type cnt_t is protected
    procedure inc(by : integer);
    impure function get return integer;
    procedure put(v : integer);
    impure function take return integer;
    impure function depth return natural;
  end protected;
end package;
package body heap_swap_pkg is
  procedure push(variable h : inout np; v : integer) is
  begin
    h := new node'(v, h);
  end procedure;
  procedure grow(variable a : inout ivp; n : natural) is
    variable b : ivp;
  begin
    b := new ivec(0 to n - 1);
    if a /= null then
      for i in a'range loop b(i) := a(i); end loop;
      deallocate(a);
    end if;
    a := b;
  end procedure;
  type cnt_t is protected body
    variable c : integer := 0;
    variable head : np;
    variable n : natural := 0;
    procedure inc(by : integer) is begin c := (c + by) mod 1000003; end procedure;
    impure function get return integer is begin return c; end function;
    procedure put(v : integer) is begin push(head, v); n := n + 1; end procedure;
    impure function take return integer is
      variable t : np; variable r : integer;
    begin
      t := head; r := t.v; head := t.nxt; deallocate(t); n := n - 1; return r;
    end function;
    impure function depth return natural is begin return n; end function;
  end protected body;
end package body;
use work.heap_swap_pkg.all;
entity heap_swap is end entity;
architecture a of heap_swap is
  shared variable sc : cnt_t;
begin
  p: process variable s : integer := 0; begin
    for i in 1 to 25000 loop sc.put(i mod 29); if i mod 2 = 0 then s := (s + sc.take) mod 1000003; end if; end loop;
    report "s=" & integer'image(s) & " d=" & integer'image(sc.depth); wait; end process;
end architecture;
