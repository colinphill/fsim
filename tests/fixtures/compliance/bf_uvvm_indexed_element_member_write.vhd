-- fsim: top=bf_uvvm_indexed_element_member_write(test) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2008 8.1, 8.3, 8.4: `v.bv(i).n` names element N of the element
-- of the record element BV at the run-time index I; BV is a static part of
-- V wherever it lies among V's elements. Writes through such a name (an
-- assignment, an out or inout actual, TEXTIO READ, a signal assignment, a
-- slice of such an element) change that subelement only. UVVM func_cov_pkg
-- get_bin_values: `v_new_bin_array(0).bin_vector(i).num_values := ...`.
-- Checked on nvc 1.23.1: PASS. Vivado xsim 2025.2.1: PASS. bd2-gate-release: HIR-001 (out, inout actuals).
use std.textio.all;

entity bf_uvvm_indexed_element_member_write is
end entity;

architecture test of bf_uvvm_indexed_element_member_write is
  type t_e is record
    n : natural;
    m : natural;
  end record;
  type t_ev is array (natural range <>) of t_e;
  type t_r is record
    k  : natural;
    bv : t_ev(0 to 3);
    vv : bit_vector(0 to 3);
    q  : natural;
  end record;
  type t_ra is array (natural range <>) of t_r;
  type t_vv is array (natural range <>) of bit_vector(0 to 3);
  type t_r2 is record
    a : t_vv(0 to 2);
    z : natural;
  end record;
  type t_cov is record
    bin_vector : t_ev(0 to 9);
    num_bins   : natural;
    proc_call  : string(1 to 4);
  end record;
  type t_cov_array is array (natural range <>) of t_cov;

  procedure set(variable x : out natural; c : natural) is
  begin
    x := c;
  end procedure;

  procedure inc(variable x : inout natural) is
  begin
    x := x + 1;
  end procedure;

  signal s : t_r;
begin
  process
    variable v : t_r;
    variable w : t_ra(0 to 1);
    variable r2 : t_r2;
    variable c : t_cov_array(0 to 0);
    variable i : natural := 1;
    variable j : natural := 1;
    variable l : line;
  begin
    v.bv(i).n := 2;
    assert v.bv(1).n = 2 and v.bv(1).m = 0 and v.bv(2).n = 0 and v.q = 0
      report "FAIL assignment" severity failure;
    set(v.bv(i).m, 3);
    assert v.bv(1).n = 2 and v.bv(1).m = 3 and v.bv(2).n = 0
      report "FAIL out actual" severity failure;
    inc(v.bv(i).n);
    assert v.bv(1).n = 3 and v.bv(1).m = 3
      report "FAIL inout actual" severity failure;
    w(0).bv(i).n := 4;
    w(1).bv(i).m := 5;
    assert w(0).bv(1).n = 4 and w(0).bv(1).m = 0 and w(1).bv(1).n = 0
      and w(1).bv(1).m = 5 and w(0).q = 0 and w(1).k = 0
      report "FAIL element of an element at a static index" severity failure;
    w(0).bv(i) := (n => 8, m => 9);
    assert w(0).bv(1).n = 8 and w(0).bv(1).m = 9 and w(0).q = 0
      report "FAIL whole element" severity failure;
    r2.a(i)(j to j + 1) := "11";
    assert r2.a(1) = "0110" and r2.z = 0
      report "FAIL slice at run-time bounds" severity failure;
    write(l, string'("7"));
    read(l, v.bv(i).m);
    assert v.bv(1).n = 3 and v.bv(1).m = 7 and v.q = 0
      report "FAIL TEXTIO READ" severity failure;
    for k in 0 to 3 loop
      c(0).bin_vector(k).n := k + 10;
      c(0).bin_vector(k).m := k + 20;
    end loop;
    c(0).num_bins := 4;
    for k in 0 to 3 loop
      assert c(0).bin_vector(k).n = k + 10 and c(0).bin_vector(k).m = k + 20
        report "FAIL copy loop " & integer'image(k) severity failure;
    end loop;
    s.bv(i).n <= 6;
    wait for 1 ns;
    assert s.bv(1).n = 6 and s.bv(1).m = 0 and s.q = 0
      report "FAIL signal" severity failure;
    report "PASS";
    wait;
  end process;
end architecture;
