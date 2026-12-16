-- fsim: top=bf_vhdl_protected_method_reentry_heap(sim) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2008 5.4.1, 5.6.2: a protected method calls a plain procedure
-- that allocates an object of a package access type and calls another
-- method of the same object, which grows the object's private array; the
-- outer method then grows it again. Each step sees the objects the others
-- allocated (one collection per access type).
-- nvc 1.23.1: PASS. xsim 2025.2.1 crashes elaborating the two packages'
-- mutual dependency; the same design with the object and the helper in the
-- first package (which nvc refuses: the object precedes the body) gives
-- sum 600 and count 9 there too.
package bf_vhdl_protected_method_reentry_heap_types is
  type iarr is array (natural range <>) of integer;
  type iarr_ptr is access iarr;
  procedure grow(variable a : inout iarr_ptr; n : integer);
  type acc_t is protected
    procedure add(n : integer);
    procedure push(n : integer);
    impure function sum return integer;
    impure function count return natural;
  end protected;
end package;

package bf_vhdl_protected_method_reentry_heap_objects is
  use work.bf_vhdl_protected_method_reentry_heap_types.all;
  shared variable acc : acc_t;
  procedure helper(n : integer);
end package;

package body bf_vhdl_protected_method_reentry_heap_objects is
  use work.bf_vhdl_protected_method_reentry_heap_types.all;
  procedure helper(n : integer) is
    variable tmp : iarr_ptr;
  begin
    grow(tmp, n);
    acc.push(tmp(0) * 100);
    deallocate(tmp);
  end procedure;
end package body;

use work.bf_vhdl_protected_method_reentry_heap_objects.all;

package body bf_vhdl_protected_method_reentry_heap_types is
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

  type acc_t is protected body
    variable pa : iarr_ptr;
    procedure push(n : integer) is
    begin
      grow(pa, n);
    end procedure;
    procedure add(n : integer) is
    begin
      grow(pa, n);
      helper(n);
      grow(pa, -n);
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
      return pa'length;
    end function;
  end protected body;
end package body;

use work.bf_vhdl_protected_method_reentry_heap_objects.all;

entity bf_vhdl_protected_method_reentry_heap is
end entity;

architecture sim of bf_vhdl_protected_method_reentry_heap is
begin
  process
  begin
    for i in 1 to 3 loop
      acc.add(i);
    end loop;
    assert acc.sum = 600 and acc.count = 9
      report "sum " & integer'image(acc.sum) & " count " & integer'image(acc.count)
      severity failure;
    report "PASS";
    wait;
  end process;
end architecture;
