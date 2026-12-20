-- SPDX-License-Identifier: Apache-2.0
-- fsim: top=bf_vhdl2019_mirror_text_values std=2019
-- The text a mirror's method returns is a STRING with the index range 1 to its
-- length (IEEE 1076-2019 16.12): its slices, their attributes, and formals and
-- objects that take it.

use std.reflection.all;

entity bf_vhdl2019_mirror_text_values is
end entity;

architecture test of bf_vhdl2019_mirror_text_values is
  type table is array (1 to 3) of integer;

  procedure five(s : string(1 to 5)) is
  begin
    assert s = "table" and s(1) = 't' and s'left = 1 and s'right = 5
      report "constrained formal " & s severity failure;
  end procedure;

  procedure other_five(s : string(15 downto 11)) is
  begin
    assert s = "table" and s(15) = 't' and s'left = 15
      report "descending formal " & s severity failure;
  end procedure;

  procedure any(s : string) is
  begin
    assert s = "table" and s'left = 1 and s'right = 5 and s'ascending
      report "open formal " & s severity failure;
  end procedure;
begin
  process
    variable mirror : subtype_mirror;
    variable copy   : string(11 to 15);
    variable count  : natural := 0;
  begin
    mirror := table'reflect;
    five(mirror.simple_name);
    other_five(mirror.simple_name);
    any(mirror.simple_name);
    copy := mirror.simple_name;
    assert copy = "table" report "copy" severity failure;
    assert mirror.simple_name(2 to 4) = "abl" report "slice" severity failure;
    assert mirror.simple_name(2 to 4)'length = 3 report "length of the slice" severity failure;
    assert mirror.simple_name(2 to 4)'left = 2 and mirror.simple_name(2 to 4)'high = 4
      report "bounds of the slice" severity failure;
    assert mirror.simple_name'length(1) = 5 and mirror.simple_name'left(1) = 1
      report "first dimension" severity failure;
    for i in mirror.simple_name'range loop
      count := count + i;
    end loop;
    assert count = 15 report "range" severity failure;
    report "PASS";
    wait;
  end process;
end architecture;
