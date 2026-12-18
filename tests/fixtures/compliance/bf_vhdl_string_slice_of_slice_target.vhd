-- fsim: top=bf_vhdl_string_slice_of_slice_target(sim) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- A slice of a slice keeps its prefix's index values (IEEE 1076-2008 8.5):
-- as an assignment target it names those elements of the object, counted
-- from the object's left bound, not the inner slice's. `v(2 to 5)(2 to 3)
-- := "XY"` wrote from the first character, and on a LINE the whole value
-- was replaced.
library std;
use std.textio.all;

entity bf_vhdl_string_slice_of_slice_target is
end entity;

architecture sim of bf_vhdl_string_slice_of_slice_target is
begin
  process
    variable errors : natural := 0;
    variable v : string(1 to 5);
    variable w : string(5 downto 1);
    variable k : integer := 2;
    variable l : line;

    procedure check(what, got, want : string) is
    begin
      if got /= want then
        report what & ": got '" & got & "', expected '" & want & "'"
          severity error;
        errors := errors + 1;
      end if;
    end procedure;

    procedure check(what : string; got, want : integer) is
    begin
      if got /= want then
        report what & ": got " & integer'image(got) & ", expected "
          & integer'image(want) severity error;
        errors := errors + 1;
      end if;
    end procedure;
  begin
    v := "abcde";
    v(2 to 5)(2 to 3) := "XY";
    check("inner left 2", v, "aXYde");
    v := "abcde";
    v(2 to 5)(4 to 5) := "XY";
    check("at the right end", v, "abcXY");
    v := "abcde";
    v(k to 5)(3 to 4) := "XY";
    check("run-time inner range", v, "abXYe");
    v := "abcde";
    v(1 to 4)(2 to 4)(3 to 3) := "Q";
    check("three levels", v, "abQde");
    w := "abcde";
    w(4 downto 1)(3 downto 2) := "XY";
    check("descending", w, "abXYe");
    l := new string'("abcde");
    l(1 to 5)(2 to 3) := "XY";
    check("LINE slice of slice", l.all, "aXYde");
    check("LINE left", l'left, 1);
    check("LINE right", l'right, 5);
    l.all(2 to 5)(4 to 5) := "PQ";
    check("LINE .all slice of slice", l.all, "aXYPQ");
    l(k to 4)(3 to 3) := "#";
    check("LINE run-time inner range", l.all, "aX#PQ");
    if errors = 0 then
      report "PASS";
    end if;
    wait;
  end process;
end architecture;
