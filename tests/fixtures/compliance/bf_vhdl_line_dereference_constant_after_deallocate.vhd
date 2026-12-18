-- fsim: top=bf_vhdl_line_dereference_constant_after_deallocate(sim) std=2008
-- SPDX-License-Identifier: Apache-2.0
--
-- A constant of the unconstrained STRING subtype initialized by the object
-- a LINE designates has that object's index range (IEEE 1076-2008 6.4.2.2,
-- 9.3.7), kept after the LINE is deallocated or written again.
use std.textio.all;

entity bf_vhdl_line_dereference_constant_after_deallocate is
end entity;

architecture sim of bf_vhdl_line_dereference_constant_after_deallocate is
  constant src : string(1 to 8) := "abcdefgh";
  constant dsrc : string(9 downto 6) := "wxyz";

  impure function described(ascending : boolean) return string is
    variable l : line;
    impure function take return string is
      constant kept : string := l.all;
    begin
      deallocate(l);
      return integer'image(kept'left) & "," & integer'image(kept'right)
        & " " & kept;
    end function;
  begin
    if ascending then
      l := new string'(src(3 to 5));
    else
      l := new string'(dsrc);
    end if;
    return take;
  end function;

  function bounds_of(s : string) return string is
  begin
    return integer'image(s'left) & "," & integer'image(s'right) & " " & s;
  end function;

  procedure check(tag, got, want : string; ok : inout boolean) is
  begin
    if got /= want then
      report tag & ": got " & got & ", want " & want severity error;
      ok := false;
    end if;
  end procedure;

  procedure rewritten(variable l : inout line; ok : inout boolean) is
    constant c : string := l.all;
  begin
    deallocate(l);
    l := new string'(src(6 to 8));
    check("procedure", bounds_of(c), "2,4 bcd", ok);
    check("line", bounds_of(l.all), "6,8 fgh", ok);
  end procedure;
begin
  process
    variable ok : boolean := true;
    variable l : line;
  begin
    check("ascending", described(true), "3,5 cde", ok);
    check("descending", described(false), "9,6 wxyz", ok);
    l := new string'(src(2 to 4));
    rewritten(l, ok);
    if ok then
      report "PASS";
    end if;
    wait;
  end process;
end architecture;
