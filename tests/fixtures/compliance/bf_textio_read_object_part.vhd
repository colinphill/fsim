-- fsim: top=bf_textio_read_object_part(test) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2008 16.4, 8.1: TEXTIO READ into a part of an object (a record
-- element, an element at a run-time index, an element of such an element)
-- writes that part only; the rest of the object keeps its value. After a
-- failed read with GOOD the part's value is undefined (16.4) and is not
-- checked; the other parts still are.
-- Checked on nvc 1.23.1: PASS. Vivado xsim 2025.2.1: elaboration error in its own
-- TEXTIO body for the BOOLEAN READ (VRFC 10-3215 at textio.vhdl:98).
use std.textio.all;

entity bf_textio_read_object_part is
end entity;

architecture test of bf_textio_read_object_part is
  type t_r is record
    a : integer;
    r : real;
    b : boolean;
    c : character;
    t : time;
    z : integer;
  end record;
  type t_ra is array (natural range <>) of t_r;
  type t_e is record
    n : natural;
    m : natural;
  end record;
  type t_ev is array (natural range <>) of t_e;
  type t_s is record
    k  : natural;
    bv : t_ev(0 to 3);
    q  : natural;
  end record;
begin
  process
    variable v : t_r := (1, 1.5, false, 'x', 2 ns, 9);
    variable w : t_ra(0 to 2) := (others => (1, 1.5, false, 'x', 2 ns, 9));
    variable iv : integer_vector(0 to 3) := (1, 2, 3, 4);
    variable s : t_s := (5, (others => (3, 4)), 6);
    variable i : natural := 1;
    variable l : line;
    variable ok : boolean;
  begin
    write(l, string'("42 2.25 true q 7 ns 55 66 77 88 abc"));
    read(l, v.a);
    read(l, v.r);
    read(l, v.b);
    read(l, v.c);
    read(l, v.c);
    read(l, v.t);
    assert v.a = 42 and v.r = 2.25 and v.b and v.c = 'q' and v.t = 7 ns
      and v.z = 9 report "FAIL record elements" severity failure;
    read(l, iv(i));
    assert iv = (1, 55, 3, 4) report "FAIL element at a run-time index"
      severity failure;
    read(l, w(i).a);
    assert w(1).a = 66 and w(1).z = 9 and w(0).a = 1 and w(2).a = 1
      and w(1).t = 2 ns report "FAIL element of an element" severity failure;
    read(l, s.bv(i).m, ok);
    assert ok and s.bv(1).m = 77 and s.bv(1).n = 3 and s.bv(0).m = 4
      and s.k = 5 and s.q = 6 report "FAIL element of an indexed element"
      severity failure;
    read(l, w(2).z);
    assert w(2).z = 88 and w(2).a = 1 report "FAIL static index"
      severity failure;
    read(l, w(2).a, ok);
    assert not ok and w(2).z = 88 and w(2).t = 2 ns and w(1).a = 66
      report "FAIL failed read" severity failure;
    report "PASS";
    wait;
  end process;
end architecture;
