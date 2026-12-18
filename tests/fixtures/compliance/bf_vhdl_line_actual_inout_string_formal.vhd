-- fsim: top=bf_vhdl_line_actual_inout_string_formal(sim) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- An out or inout STRING formal whose actual is a LINE's designated object
-- (`l.all`, or a slice of it) gives that object its value on return (IEEE
-- 1076-2008 4.2.2.1, 8.3): every access value designating it sees it. With
-- a scalar parameter as well the value was lost (the LINE was reloaded
-- from the unchanged object after the copy back).
library std;
use std.textio.all;

entity bf_vhdl_line_actual_inout_string_formal is
end entity;

architecture sim of bf_vhdl_line_actual_inout_string_formal is
  procedure set_slice(s : inout string; k : integer) is
  begin
    s(2 to 3) := "XY";
  end procedure;

  procedure set_slice_after(k : integer; s : inout string) is
  begin
    s(k to k + 1) := "PQ";
  end procedure;

  procedure set_whole(s : inout string; k : integer) is
  begin
    s := "12345";
  end procedure;

  procedure set_out(s : out string; k : integer) is
  begin
    s := "vwxyz";
  end procedure;

  procedure set_one(s : inout string) is
  begin
    s(1) := '#';
  end procedure;
begin
  process
    variable errors : natural := 0;
    variable l, m : line;

    procedure check(what, got, want : string) is
    begin
      if got /= want then
        report what & ": got '" & got & "', expected '" & want & "'"
          severity error;
        errors := errors + 1;
      end if;
    end procedure;
  begin
    l := new string'("abcde");
    set_slice(l.all, 1);
    check("slice through l.all", l.all, "aXYde");
    set_slice_after(4, l.all);
    check("scalar parameter first", l.all, "aXYPQ");
    set_whole(l.all, 1);
    check("whole value", l.all, "12345");
    set_out(l.all, 1);
    check("out formal", l.all, "vwxyz");
    set_slice(l(1 to 5), 1);
    check("slice actual", l.all, "vXYyz");
    m := l;
    set_one(l.all);
    check("other access value", m.all, "#XYyz");
    set_slice(m.all, 0);
    check("through the other access value", l.all, "#XYyz");
    if errors = 0 then
      report "PASS";
    end if;
    wait;
  end process;
end architecture;
