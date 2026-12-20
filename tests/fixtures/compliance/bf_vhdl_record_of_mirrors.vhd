-- fsim: top=bf_vhdl_record_of_mirrors std=2019
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2019 5.3.3, 16.12: a record element may be of a type of STD.REFLECTION.
use std.reflection.all;

entity bf_vhdl_record_of_mirrors is
end entity;

architecture sim of bf_vhdl_record_of_mirrors is
  type holder is record k : integer; c : type_class; end record;
  type linked is record k : integer; m : value_mirror; end record;
begin
  process
    variable i : integer := 7;
    variable m : value_mirror := i'reflect;
    variable h : holder;
    variable l : linked;
  begin
    h := (3, class_record);
    assert h.c = class_record and h.k = 3 report "class" severity failure;
    l.k := 4;
    assert l.m = null and l.k = 4 report "null" severity failure;
    l.m := m;
    assert l.m /= null and l.m = m report "mirror" severity failure;
    report "ACCEPTED";
    wait;
  end process;
end architecture;
