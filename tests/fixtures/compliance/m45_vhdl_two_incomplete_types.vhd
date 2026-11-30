-- fsim: top=m45_vhdl_two_incomplete_types(t) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2008 5.4.2: each incomplete type declaration of a region is
-- completed by the full declaration of its name later in the region, two
-- in a row too (a_t, then b_t, each designated by an access type declared
-- between). F-K-V182: an m45 build reported b_t's full declaration as a
-- duplicate (FSIM-VHDL-SEM-036) and the incomplete b_t as never completed
-- (SEM-097). Vivado xsim 2025.2.1 passes every check.
package m45_vhdl_two_incomplete_types_p is
  type a_t;
  type b_t;
  type a_ptr is access a_t;
  type b_ptr is access b_t;
  type a_t is record
    v : integer;
    next_b : b_ptr;
  end record;
  type b_t is record
    w : integer;
    next_a : a_ptr;
  end record;
end package;
use work.m45_vhdl_two_incomplete_types_p.all;
entity m45_vhdl_two_incomplete_types is end entity;
architecture t of m45_vhdl_two_incomplete_types is
begin
  process
    variable a : a_ptr;
    variable b : b_ptr;
  begin
    a := new a_t'(v => 1, next_b => null);
    b := new b_t'(w => 2, next_a => a);
    a.next_b := b;
    assert a.next_b.next_a.v = 1 report "FAIL: a" severity failure;
    assert a.next_b.w = 2 report "FAIL: b" severity failure;
    report "PASS";
    wait;
  end process;
end architecture t;
