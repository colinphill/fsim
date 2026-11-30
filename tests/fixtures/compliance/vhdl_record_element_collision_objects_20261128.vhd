-- fsim: top=vhdl_record_element_collision_objects_20261128(sim) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2019 15.4.3: an extended identifier is distinct from every
-- basic identifier, so the record elements f and \F\ are two elements
-- (5.3.3), here of different types and widths (f : integer, \F\ : a
-- 5-element std_logic_vector). A suffix selects the element whose
-- identifier it writes (8.3): selected reads and writes of a signal, a
-- variable and a constant, a nested record (r.q.\F\), a function result
-- (make(x).\F\), an access value (p.all.\F\ and the implicit dereference
-- p.\F\), an object of a record array's 'ELEMENT subtype (16.2.3), and
-- 'IMAGE / TO_STRING of each element (16.2.2, 5.7). One assertion per
-- form. Vivado xsim 2025.2.1 passes every check.
library ieee;
use ieee.std_logic_1164.all;

entity vhdl_record_element_collision_objects_20261128 is
end entity;

architecture sim of vhdl_record_element_collision_objects_20261128 is
  type inner_t is record
    f : integer;
    \F\ : std_logic_vector(0 to 4);
  end record;
  type rec_t is record
    f : integer;
    \F\ : std_logic_vector(0 to 4);
    q : inner_t;
  end record;
  type rec_ptr is access rec_t;
  type rec_arr is array (0 to 1) of rec_t;
  constant c : rec_t := (f => 11, \F\ => "10110", q => (f => 22, \F\ => "01001"));
  signal s : rec_t := (f => 3, \F\ => "00111", q => (f => 4, \F\ => "11000"));
  signal ra : rec_arr;
  function make (x : integer) return rec_t is
  begin
    return (f => x, \F\ => "10101", q => (f => x + 1, \F\ => "00001"));
  end function;
begin
  process
    variable v : rec_t;
    variable p : rec_ptr;
    variable el : ra'element;
    variable bit_e : s.\F\'element;
  begin
    -- signal: selected read
    assert s.f = 3 report "FAIL: signal read s.f" severity failure;
    assert s.\F\ = "00111" report "FAIL: signal read s.\F\" severity failure;
    -- signal: selected write
    s.f <= 9;
    s.\F\ <= "11111";
    s.q.\F\ <= "10000";
    s.q.f <= 44;
    wait for 1 ns;
    assert s.f = 9 report "FAIL: signal write s.f" severity failure;
    assert s.\F\ = "11111" report "FAIL: signal write s.\F\" severity failure;
    assert s.q.f = 44 report "FAIL: nested signal write s.q.f" severity failure;
    assert s.q.\F\ = "10000" report "FAIL: nested signal write s.q.\F\" severity failure;
    -- variable: selected read and write
    v := s;
    assert v.f = 9 report "FAIL: variable read v.f" severity failure;
    assert v.\F\ = "11111" report "FAIL: variable read v.\F\" severity failure;
    v.f := 5;
    v.\F\ := "01010";
    assert v.f = 5 report "FAIL: variable write v.f" severity failure;
    assert v.\F\ = "01010" report "FAIL: variable write v.\F\" severity failure;
    v.q.\F\ := "11100";
    v.q.f := 66;
    assert v.q.f = 66 report "FAIL: nested variable write v.q.f" severity failure;
    assert v.q.\F\ = "11100" report "FAIL: nested variable write v.q.\F\" severity failure;
    -- constant: selected read, nested
    assert c.f = 11 report "FAIL: constant read c.f" severity failure;
    assert c.\F\ = "10110" report "FAIL: constant read c.\F\" severity failure;
    assert c.q.f = 22 report "FAIL: nested constant read c.q.f" severity failure;
    assert c.q.\F\ = "01001" report "FAIL: nested constant read c.q.\F\" severity failure;
    -- function result
    assert make(7).f = 7 report "FAIL: make(7).f" severity failure;
    assert make(7).\F\ = "10101" report "FAIL: make(7).\F\" severity failure;
    assert make(7).q.\F\ = "00001" report "FAIL: make(7).q.\F\" severity failure;
    assert make(7).q.f = 8 report "FAIL: make(7).q.f" severity failure;
    -- access value
    p := new rec_t'(c);
    assert p.all.f = 11 report "FAIL: p.all.f" severity failure;
    assert p.all.\F\ = "10110" report "FAIL: p.all.\F\" severity failure;
    p.\F\ := "00011";
    p.all.f := 12;
    assert p.all.\F\ = "00011" report "FAIL: p.\F\ write" severity failure;
    assert p.f = 12 report "FAIL: p.all.f write" severity failure;
    assert p.all.q.\F\ = "01001" report "FAIL: p.all.q.\F\" severity failure;
    -- 'ELEMENT
    el := c;
    assert el.f = 11 report "FAIL: 'element el.f" severity failure;
    assert el.\F\ = "10110" report "FAIL: 'element el.\F\" severity failure;
    assert el.\F\'length = 5 report "FAIL: 'element el.\F\'length" severity failure;
    bit_e := s.\F\(2);
    assert bit_e = '1' report "FAIL: s.\F\'element" severity failure;
    -- 'IMAGE / TO_STRING
    assert integer'image(s.f) = "9" report "FAIL: integer'image(s.f)" severity failure;
    assert to_string(s.\F\) = "11111" report "FAIL: to_string(s.\F\)" severity failure;
    assert integer'image(c.q.f) = "22" report "FAIL: integer'image(c.q.f)" severity failure;
    assert to_string(c.q.\F\) = "01001" report "FAIL: to_string(c.q.\F\)" severity failure;
    report "s.f=" & integer'image(s.f) & " s.F=" & to_string(s.\F\)
      & " c.q.F=" & to_string(c.q.\F\);
    report "PASS";
    wait;
  end process;
end architecture;
