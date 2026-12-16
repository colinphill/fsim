-- fsim: top=bf_vhdl_textio_read_string_slice(sim) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2008 16.4, 8.5: TEXTIO READ into a slice of a STRING variable
-- reads the slice's length of characters into that slice; the rest of the
-- variable keeps its value.
use std.textio.all;

entity bf_vhdl_textio_read_string_slice is
end entity;

architecture sim of bf_vhdl_textio_read_string_slice is
begin
  process
    variable s5 : string(1 to 5) := "12345";
    variable d6 : string(6 downto 1) := "uvwxyz";
    variable l : line;
    variable good : boolean;
    variable i : integer := 2;
    variable j : integer := 3;
    variable ok : boolean := true;
  begin
    l := new string'("abcdefg");
    read(l, s5(2 to 4));
    ok := ok and s5 = "1abc5" and l.all = "defg";
    read(l, d6(4 downto 3), good);
    ok := ok and good and d6 = "uvdeyz" and l.all = "fg";
    -- A slice whose bounds only run time knows, and a null slice.
    read(l, s5(i to j));
    ok := ok and s5 = "1fgc5";
    read(l, s5(5 to 1));
    ok := ok and s5 = "1fgc5";
    deallocate(l);
    if ok then
      report "PASS";
    else
      report "FAIL s5=" & s5 & " d6=" & d6;
    end if;
    wait;
  end process;
end architecture;
