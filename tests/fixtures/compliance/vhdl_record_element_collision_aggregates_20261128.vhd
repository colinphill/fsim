-- fsim: top=vhdl_record_element_collision_aggregates_20261128(sim) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2019 15.4.3, 9.3.3.2: an element choice of a record aggregate
-- names the element whose identifier it writes, so f and \F\ (5.3.3; here
-- f : integer, \F\ : a 5-element std_logic_vector) take the values of
-- their own choices: named, positional, others (with the remaining
-- elements of one type), nested, and as the initializers of constants a
-- package and an architecture declare, which elaboration evaluates
-- (14.4.2) and whose elements here give array bounds and generate
-- conditions. One assertion per form. Vivado xsim 2025.2.1 passes every
-- check.
library ieee;
use ieee.std_logic_1164.all;

package vhdl_record_element_collision_aggregates_pkg is
  type inner_t is record
    f : integer;
    \F\ : std_logic_vector(0 to 4);
  end record;
  type rec_t is record
    f : integer;
    \F\ : std_logic_vector(0 to 4);
    q : inner_t;
  end record;
  type two_t is record
    f : integer;
    \F\ : std_logic_vector(0 to 4);
    g : integer;
  end record;
  type three_t is record
    f : integer;
    \F\ : std_logic_vector(0 to 4);
    h : std_logic_vector(0 to 4);
  end record;
  constant pc : rec_t := (\F\ => "10011", f => 6, q => (\F\ => "00110", f => 3));
end package;

library ieee;
use ieee.std_logic_1164.all;
use work.vhdl_record_element_collision_aggregates_pkg.all;

entity vhdl_record_element_collision_aggregates_20261128 is
end entity;

architecture sim of vhdl_record_element_collision_aggregates_20261128 is
  constant k2 : two_t := (\F\ => "10101", others => 4);
  constant k3 : three_t := (f => 2, others => "01100");
  constant kp : rec_t := (7, "11001", (8, "00010"));
  signal w_pc : bit_vector(1 to pc.f);
  signal w_q : bit_vector(1 to pc.q.f);
  signal w_k2 : bit_vector(1 to k2.f);
  signal w_kp : bit_vector(1 to kp.q.f);
  signal gen_f, gen_ff : integer := 0;
begin
  g_f : if pc.f = 6 generate
    gen_f <= 1;
  end generate;
  g_ff : if pc.\F\ = "10011" and kp.\F\ = "11001" generate
    gen_ff <= 1;
  end generate;
  process
    variable v : rec_t;
    variable t2 : two_t;
    variable t3 : three_t;
  begin
    wait for 1 ns;
    -- named
    v := (\F\ => "11000", f => 1, q => (f => 2, \F\ => "00011"));
    assert v.f = 1 report "FAIL: named v.f" severity failure;
    assert v.\F\ = "11000" report "FAIL: named v.\F\" severity failure;
    assert v.q.f = 2 report "FAIL: nested named v.q.f" severity failure;
    assert v.q.\F\ = "00011" report "FAIL: nested named v.q.\F\" severity failure;
    -- positional
    v := (5, "01110", (6, "10001"));
    assert v.f = 5 report "FAIL: positional v.f" severity failure;
    assert v.\F\ = "01110" report "FAIL: positional v.\F\" severity failure;
    assert v.q.\F\ = "10001" report "FAIL: nested positional v.q.\F\" severity failure;
    -- others
    t2 := (\F\ => "00101", others => 8);
    assert t2.f = 8 and t2.g = 8 report "FAIL: others t2.f/g" severity failure;
    assert t2.\F\ = "00101" report "FAIL: others t2.\F\" severity failure;
    t3 := (f => 9, others => "10010");
    assert t3.f = 9 report "FAIL: others t3.f" severity failure;
    assert t3.\F\ = "10010" and t3.h = "10010" report "FAIL: others t3.\F\/h" severity failure;
    -- constants evaluated at elaboration
    assert pc.f = 6 report "FAIL: package constant pc.f" severity failure;
    assert pc.\F\ = "10011" report "FAIL: package constant pc.\F\" severity failure;
    assert pc.q.\F\ = "00110" report "FAIL: package constant pc.q.\F\" severity failure;
    assert k2.f = 4 and k2.g = 4 report "FAIL: constant k2 others" severity failure;
    assert k2.\F\ = "10101" report "FAIL: constant k2.\F\" severity failure;
    assert k3.f = 2 report "FAIL: constant k3.f" severity failure;
    assert k3.\F\ = "01100" and k3.h = "01100" report "FAIL: constant k3.\F\" severity failure;
    assert kp.f = 7 report "FAIL: positional constant kp.f" severity failure;
    assert kp.\F\ = "11001" report "FAIL: positional constant kp.\F\" severity failure;
    assert w_pc'length = 6 report "FAIL: bound pc.f" severity failure;
    assert w_q'length = 3 report "FAIL: bound pc.q.f" severity failure;
    assert w_k2'length = 4 report "FAIL: bound k2.f" severity failure;
    assert w_kp'length = 8 report "FAIL: bound kp.q.f" severity failure;
    assert gen_f = 1 report "FAIL: generate pc.f" severity failure;
    assert gen_ff = 1 report "FAIL: generate pc.\F\" severity failure;
    report "pc.f=" & integer'image(pc.f) & " pc.F=" & to_string(pc.\F\)
      & " k2.F=" & to_string(k2.\F\) & " kp.F=" & to_string(kp.\F\);
    report "PASS";
    wait;
  end process;
end architecture;
