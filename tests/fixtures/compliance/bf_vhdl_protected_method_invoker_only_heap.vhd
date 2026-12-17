-- fsim: top=bf_vhdl_protected_method_invoker_only_heap(sim) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2008 5.4.1: an access type's objects form one collection. A
-- protected method calls a package procedure that allocates and frees an
-- object of the type through its own variable only, then keeps one in the
-- object's private variable; the calling process holds an object of the
-- same type meanwhile, and calls the procedure itself first (its body
-- lowered for that call before the method's). Each object keeps its own
-- value (audit r20b H1, r20c H2: the process's object was lost or written
-- in the protected object's).
package bf_vhdl_protected_method_invoker_only_heap_pkg is
  type iarr is array (natural range <>) of integer;
  type iarr_ptr is access iarr;
  procedure tmp(n : integer; r : out integer);
  type acc_t is protected
    procedure add(n : integer);
    impure function sum return integer;
  end protected;
end package;
package body bf_vhdl_protected_method_invoker_only_heap_pkg is
  procedure tmp(n : integer; r : out integer) is
    variable t : iarr_ptr;
  begin
    t := new iarr(0 to n);
    for i in t'range loop t(i) := i; end loop;
    r := t(n);
    deallocate(t);
  end procedure;
  type acc_t is protected body
    variable pa : iarr_ptr;
    procedure add(n : integer) is
      variable r : integer;
    begin
      tmp(n, r);
      if pa = null then
        pa := new iarr'(0 => r, 1 => 0);
      else
        pa(1) := pa(1) + r;
      end if;
    end procedure;
    impure function sum return integer is
    begin
      return pa(0) * 100 + pa(1);
    end function;
  end protected body;
end package body;
use work.bf_vhdl_protected_method_invoker_only_heap_pkg.all;
entity bf_vhdl_protected_method_invoker_only_heap is
end entity;

architecture sim of bf_vhdl_protected_method_invoker_only_heap is
  shared variable first : acc_t;
begin
  process
    variable mine : iarr_ptr;
    variable r, own : integer := 0;
  begin
    mine := new iarr'(7, 8);
    for i in 1 to 3 loop
      tmp(i, r);
      own := own + r;
      first.add(i);
      mine(i mod 2) := mine(i mod 2) + 1;
      wait for 1 ns;
    end loop;
    assert own = 6 report "own " & integer'image(own) severity failure;
    assert first.sum = 105 report "first " & integer'image(first.sum) severity failure;
    assert mine(0) = 8 and mine(1) = 10
      report "mine " & integer'image(mine(0)) & " " & integer'image(mine(1)) severity failure;
    report "PASS";
    wait;
  end process;
end architecture;
