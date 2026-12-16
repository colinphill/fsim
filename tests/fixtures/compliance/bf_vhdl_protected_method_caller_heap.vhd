-- fsim: top=bf_vhdl_protected_method_caller_heap(sim) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2008 5.4.1, 5.6.2: an access type's objects form one
-- collection. A plain procedure called from a protected method allocates
-- and deallocates objects of a package access type through the method's
-- private variable (and writes a local LINE); the process allocates
-- objects of the same type itself, between method calls on two objects.
-- Every object stays designated by the variable that holds it.
use std.textio.all;

package bf_vhdl_protected_method_caller_heap_pkg is
  type iarr is array (natural range <>) of integer;
  type iarr_ptr is access iarr;
  procedure grow(variable a : inout iarr_ptr; n : integer);
  procedure note(variable l : inout line; n : integer);
  type acc_t is protected
    procedure add(n : integer);
    impure function sum return integer;
    impure function count return natural;
  end protected;
end package;

package body bf_vhdl_protected_method_caller_heap_pkg is
  procedure grow(variable a : inout iarr_ptr; n : integer) is
    variable t : iarr_ptr;
  begin
    if a = null then
      a := new iarr'(0 => n);
      return;
    end if;
    t := new iarr(0 to a'length);
    t(0 to a'length - 1) := a.all;
    t(a'length) := n;
    deallocate(a);
    a := t;
  end procedure;

  procedure note(variable l : inout line; n : integer) is
  begin
    write(l, n);
    write(l, string'(","));
  end procedure;

  type acc_t is protected body
    variable pa : iarr_ptr;
    variable text_len : natural := 0;
    procedure add(n : integer) is
      variable l : line;
    begin
      note(l, n);
      text_len := text_len + l'length;
      deallocate(l);
      grow(pa, n);
    end procedure;
    impure function sum return integer is
      variable s : integer := 0;
    begin
      for i in pa'range loop
        s := s + pa(i);
      end loop;
      return s;
    end function;
    impure function count return natural is
    begin
      return pa'length + 1000 * text_len;
    end function;
  end protected body;
end package body;

use work.bf_vhdl_protected_method_caller_heap_pkg.all;

entity bf_vhdl_protected_method_caller_heap is
end entity;

architecture sim of bf_vhdl_protected_method_caller_heap is
  shared variable first : acc_t;
  shared variable second : acc_t;
begin
  process
    variable mine : iarr_ptr;
  begin
    mine := new iarr'(7, 8, 9);
    grow(mine, 10);
    for i in 1 to 4 loop
      first.add(i);
      grow(mine, i);
      second.add(10 * i);
      wait for 1 ns;
    end loop;
    assert first.sum = 10 and first.count = 4 + 1000 * 8
      report "first: sum " & integer'image(first.sum) & " count " & integer'image(first.count)
      severity failure;
    assert second.sum = 100 and second.count = 4 + 1000 * 12
      report "second: sum " & integer'image(second.sum) & " count " & integer'image(second.count)
      severity failure;
    assert mine'length = 8 and mine(1) = 8 and mine(3) = 10 and mine(7) = 4
      report "process heap: length " & integer'image(mine'length)
      severity failure;
    report "PASS";
    wait;
  end process;
end architecture;
