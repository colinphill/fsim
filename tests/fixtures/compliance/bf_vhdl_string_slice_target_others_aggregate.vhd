-- fsim: top=bf_vhdl_string_slice_target_others_aggregate(sim) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- An aggregate of one OTHERS choice assigned to a slice of a STRING has
-- the slice's index range (9.3.3.3, 10.6.2.1), also when only run time
-- gives the range: a range attribute of a formal, a LINE's object. One
-- range-attribute choice gives the aggregate that range.
library std;
use std.textio.all;

entity bf_vhdl_string_slice_target_others_aggregate is
end entity;

architecture sim of bf_vhdl_string_slice_target_others_aggregate is
  function mk(l, r : integer) return string is
    variable a : string(l to r) := (others => '.');
  begin
    return a;
  end function;
  function mkd(l, r : integer) return string is
    variable a : string(l downto r) := (others => '.');
  begin
    return a;
  end function;
begin
  process
    variable ok : boolean := true;
    procedure check(tag : string; got, want : string) is
    begin
      if got /= want then
        report tag & ": got " & got & " want " & want severity error;
        ok := false;
      end if;
    end procedure;
    procedure u(x : string; xd : string) is
      variable v : string(1 to 5) := "abcde";
      variable w : string(5 downto 1) := "abcde";
      variable l : line := new string'("abcde");
      variable c : character := 'q';
    begin
      v(x'range) := (others => 'Z');
      check("variable", v, "aZZZe");
      v(x'range) := (others => c);
      check("variable element", v, "aqqqe");
      w(xd'range) := (others => 'Y');
      check("descending", w, "aYYYe");
      l.all(x'range) := (others => 'Z');
      check("line object", l.all, "aZZZe");
      l(x'range) := (others => 'W');
      check("line implicit", l.all, "aWWWe");
      l.all(2 to 3) := (others => 'X');
      check("line static", l.all, "aXXWe");
      v(x'right to x'left) := (others => 'N');
      check("null slice", v, "aqqqe");
      v(x'range) := (x'range => 'P');
      check("range choice", v, "aPPPe");
      l.all(x'range) := (xd'reverse_range => 'R');
      check("line reverse range choice", l.all, "aRRRe");
    end procedure;
  begin
    u(mk(2, 4), mkd(4, 2));
    if ok then
      report "PASS";
    end if;
    wait;
  end process;
end architecture;
