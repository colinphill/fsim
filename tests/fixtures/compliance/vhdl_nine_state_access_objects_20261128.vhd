-- fsim: top=vhdl_nine_state_access_objects_20261128(sim) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2019 9.3.7, 6.4.2.3, 16.7: an access value designates an
-- object of a nine-valued subtype (std_ulogic, a constrained
-- std_logic_vector subtype, a record with std_logic_vector and std_ulogic
-- elements). An allocator without an initial value gives the object its
-- subtype's default value ('U' for every std_ulogic element, INTEGER'LEFT
-- for an integer element); a qualified allocator gives it the value; reads
-- and writes through p.all, a selected element p.e and an indexed element
-- p.all(i) keep all nine values ('U' 'X' '0' '1' 'Z' 'W' 'L' 'H' '-');
-- DEALLOCATE sets the access variable to null, and a new allocation is a
-- new object. Vivado xsim 2025.2.1 passes every check.
library ieee;
use ieee.std_logic_1164.all;

entity vhdl_nine_state_access_objects_20261128 is
end entity;

architecture sim of vhdl_nine_state_access_objects_20261128 is
  type sl_ptr is access std_ulogic;
  subtype slv4 is std_logic_vector(3 downto 0);
  type slv4_ptr is access slv4;
  type rec_t is record
    n : integer;
    v : std_logic_vector(0 to 4);
    b : std_ulogic;
  end record;
  type rec_ptr is access rec_t;
begin
  process
    variable p, p2 : sl_ptr;
    variable q, q2 : slv4_ptr;
    variable r : rec_ptr;
  begin
    -- access std_ulogic
    p := new std_ulogic;
    assert p.all = 'U' report "FAIL: new std_ulogic default" severity failure;
    p.all := 'Z';
    assert p.all = 'Z' report "FAIL: p.all := 'Z'" severity failure;
    p2 := new std_ulogic'('H');
    assert p2.all = 'H' report "FAIL: new std_ulogic'('H')" severity failure;
    p.all := p2.all;
    assert p.all = 'H' report "FAIL: p.all := p2.all" severity failure;
    p2.all := '-';
    assert p.all = 'H' and p2.all = '-' report "FAIL: two objects" severity failure;
    deallocate(p);
    assert p = null report "FAIL: deallocate(p)" severity failure;
    p := new std_ulogic'('W');
    assert p.all = 'W' report "FAIL: reallocated p" severity failure;
    -- access std_logic_vector(3 downto 0)
    q := new slv4;
    assert q.all = "UUUU" report "FAIL: new slv default" severity failure;
    q.all := "01XZ";
    assert q.all = "01XZ" report "FAIL: q.all := 01XZ" severity failure;
    q.all(2) := 'L';
    assert q.all = "0LXZ" report "FAIL: q.all(2) := 'L'" severity failure;
    assert q(0) = 'Z' and q(3) = '0' report "FAIL: q(i) read" severity failure;
    q2 := new slv4'("WHL-");
    assert q2.all = "WHL-" report "FAIL: new slv4'(WHL-)" severity failure;
    assert to_string(q2.all) = "WHL-" report "FAIL: to_string(q2.all)" severity failure;
    deallocate(q2);
    assert q2 = null report "FAIL: deallocate(q2)" severity failure;
    q2 := new slv4'("1010");
    assert q2.all = "1010" and q.all = "0LXZ" report "FAIL: reallocated q2" severity failure;
    -- access to a record holding std_logic_vector and std_ulogic elements
    r := new rec_t;
    assert r.n = integer'left report "FAIL: new rec_t n default" severity failure;
    assert r.v = "UUUUU" report "FAIL: new rec_t v default" severity failure;
    assert r.b = 'U' report "FAIL: new rec_t b default" severity failure;
    r.all := rec_t'(n => 7, v => "0XZ1H", b => 'L');
    assert r.n = 7 and r.all.v = "0XZ1H" and r.b = 'L' report "FAIL: r.all := aggregate" severity failure;
    r.v(1) := 'W';
    r.b := '-';
    r.all.n := -3;
    assert r.all.v = "0WZ1H" report "FAIL: r.v(1) := 'W'" severity failure;
    assert r.all.b = '-' report "FAIL: r.b := '-'" severity failure;
    assert r.n = -3 report "FAIL: r.all.n := -3" severity failure;
    deallocate(r);
    assert r = null report "FAIL: deallocate(r)" severity failure;
    r := new rec_t'(n => 1, v => "LLHHZ", b => 'X');
    assert r.n = 1 and r.v = "LLHHZ" and r.b = 'X' report "FAIL: reallocated r" severity failure;
    report "p=" & std_ulogic'image(p.all) & " q=" & to_string(q.all)
      & " r.v=" & to_string(r.v);
    report "PASS";
    wait;
  end process;
end architecture;
