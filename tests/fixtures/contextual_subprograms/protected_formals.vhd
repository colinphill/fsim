-- SPDX-License-Identifier: Apache-2.0
--
-- Procedures with protected-type formals shared by every actual object
-- (REPLAN R4): one formal and two (objects of one heap owner or two, one
-- object for both), a formal passed on to another procedure,
-- a method passing its private protected object, on package shared
-- variables and a process variable, from two processes. The reports are
-- nvc 1.23.1's and the hand-derived values (each object's result is the
-- same in either process order at time 0); Vivado xsim 2025.2.1 ends with
-- a kernel FATAL_ERROR when a procedure passes its protected formal on as
-- an actual (take_twice, take_both), which IEEE 1076-2008 4.2.2.1 allows.
package pform_pkg is
  type t_sem is protected
    procedure lock;
    procedure unlock;
    impure function held return natural;
    impure function locks return natural;
    impure function last return integer;
  end protected t_sem;
  procedure take(variable s : inout t_sem; k : natural);
  procedure take_twice(variable s : inout t_sem; k : natural);
  procedure take_both(variable x : inout t_sem; variable y : inout t_sem);
  type t_box is protected
    procedure put(v : integer);
    impure function sum return integer;
    impure function guard_locks return natural;
  end protected t_box;
end package pform_pkg;

package body pform_pkg is
  type t_sem is protected body
    type t_int_ptr is access integer;
    variable n     : natural := 0;
    variable count : natural := 0;
    variable mark  : t_int_ptr := null;
    procedure lock is
    begin
      n := n + 1;
      count := count + 1;
      if mark = null then
        mark := new integer'(0);
      end if;
      mark.all := mark.all * 10 + n;
    end procedure;
    procedure unlock is
    begin
      if n > 0 then
        n := n - 1;
      end if;
    end procedure;
    impure function held return natural is
    begin
      return n;
    end function;
    impure function locks return natural is
    begin
      return count;
    end function;
    impure function last return integer is
    begin
      if mark = null then
        return -1;
      end if;
      return mark.all;
    end function;
  end protected body t_sem;

  procedure take(variable s : inout t_sem; k : natural) is
  begin
    for i in 1 to k loop
      s.lock;
    end loop;
    s.unlock;
  end procedure;

  procedure take_twice(variable s : inout t_sem; k : natural) is
  begin
    take(s, k);
    take(s, k);
  end procedure;

  procedure take_both(variable x : inout t_sem; variable y : inout t_sem) is
  begin
    take(x, 1);
    take(y, 2);
  end procedure;

  type t_box is protected body
    variable total : integer := 0;
    variable guard : t_sem;
    procedure put(v : integer) is
    begin
      take(guard, 1);
      total := total + v;
    end procedure;
    impure function sum return integer is
    begin
      return total;
    end function;
    impure function guard_locks return natural is
    begin
      return guard.locks;
    end function;
  end protected body t_box;
end package body pform_pkg;

use work.pform_pkg.all;
package pform_objects is
  shared variable s1 : t_sem;
  shared variable s2 : t_sem;
  shared variable s3 : t_sem;
  shared variable bx1 : t_box;
  shared variable bx2 : t_box;
end package pform_objects;

use work.pform_pkg.all;
use work.pform_objects.all;
entity protected_formals is
end entity protected_formals;

architecture test of protected_formals is
  signal done1, done2 : boolean := false;
begin
  p1 : process
  begin
    take(s1, 2);
    take_twice(s2, 1);
    take_both(s1, s3);
    bx1.put(4);
    bx1.put(5);
    done1 <= true;
    wait;
  end process;

  p2 : process
    variable mine : t_sem;
  begin
    take(mine, 3);
    take_twice(s3, 2);
    take_both(s2, mine);
    bx2.put(6);
    wait until done1;
    take(s1, 1);
    take_both(s3, s3);
    report "ctx mh=" & integer'image(mine.held);
    report "ctx mk=" & integer'image(mine.locks);
    report "ctx mm=" & integer'image(mine.last);
    done2 <= true;
    wait;
  end process;

  check : process
  begin
    wait until done1 and done2;
    report "ctx 1h=" & integer'image(s1.held);
    report "ctx 1k=" & integer'image(s1.locks);
    report "ctx 1m=" & integer'image(s1.last);
    report "ctx 2h=" & integer'image(s2.held);
    report "ctx 2k=" & integer'image(s2.locks);
    report "ctx 2m=" & integer'image(s2.last);
    report "ctx 3h=" & integer'image(s3.held);
    report "ctx 3k=" & integer'image(s3.locks);
    report "ctx 3m=" & integer'image(s3.last);
    report "ctx b1=" & integer'image(bx1.sum);
    report "ctx b2=" & integer'image(bx2.sum);
    report "ctx g1=" & integer'image(bx1.guard_locks);
    report "ctx g2=" & integer'image(bx2.guard_locks);
    wait;
  end process;
end architecture test;
