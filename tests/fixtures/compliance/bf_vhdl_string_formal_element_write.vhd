-- fsim: top=bf_vhdl_string_formal_element_write(sim) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2008 4.2.2.2, 8.4: an unconstrained STRING formal has its
-- actual's index range; an element assignment to it (`v(v'left) := 'A'`)
-- names the element at that index, for ascending, descending and
-- slice actuals.
entity bf_vhdl_string_formal_element_write is
end entity;

architecture sim of bf_vhdl_string_formal_element_write is
  procedure mark(v : inout string) is
  begin
    v(v'left) := 'A';
    v(v'right) := 'Z';
  end procedure;
  procedure fill(v : out string) is
  begin
    v := (v'range => 'o');
    v(v'left) := 'A';
  end procedure;
begin
  process
    variable d8 : string(8 downto 1) := "dddddddd";
    variable s8 : string(1 to 8) := "ssssssss";
    variable u4 : string(3 to 6) := "uuuu";
    variable ok : boolean := true;
  begin
    mark(d8);
    ok := ok and d8 = "AddddddZ";
    mark(u4);
    ok := ok and u4 = "AuuZ";
    fill(s8(3 to 6));
    ok := ok and s8 = "ssAoooss";
    d8 := "dddddddd";
    fill(d8(6 downto 2));
    ok := ok and d8 = "ddAooood";
    if ok then
      report "PASS";
    else
      report "FAIL d8=" & d8 & " s8=" & s8 & " u4=" & u4;
    end if;
    wait;
  end process;
end architecture;
