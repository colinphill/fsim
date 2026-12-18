-- fsim: top=bf_vhdl_line_dereference_result_bounds(sim) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- The object a LINE designates has the index range its allocator gave
-- (9.3.7), also as the value of a function's return statement: the
-- result has that range (6.4.2.2, 16.2), not 1 to its length.
library std;
use std.textio.all;

entity bf_vhdl_line_dereference_result_bounds is
end entity;

architecture sim of bf_vhdl_line_dereference_result_bounds is
  function get(s : string) return string is
    variable l : line;
  begin
    l := new string'(s);
    return l.all;
  end function;
  function get_qualified(s : string) return string is
    variable l : line;
  begin
    l := new string'(s);
    return string'(l.all);
  end function;
  function get_slice(s : string) return string is
    variable l : line;
  begin
    l := new string'(s);
    return l.all(l'left to l'right);
  end function;
  impure function get_copy(s : string) return string is
    variable l, m : line;
  begin
    l := new string'(s);
    m := l;
    return m.all;
  end function;
  function bounds(s : string) return string is
  begin
    return integer'image(s'left) & "," & integer'image(s'right) & " " & s;
  end function;
begin
  process
    variable vo : string(3 to 7) := "abcde";
    variable vd : string(9 downto 6) := "wxyz";
    variable ok : boolean := true;
    procedure check(tag : string; got, want : string) is
    begin
      if got /= want then
        report tag & ": got " & got & " want " & want severity error;
        ok := false;
      end if;
    end procedure;
  begin
    check("object", bounds(get(vo)), "3,7 abcde");
    check("slice actual", bounds(get(vo(4 to 5))), "4,5 bc");
    check("literal", bounds(get("abc")), "1,3 abc");
    check("descending", bounds(get(vd)), "9,6 wxyz");
    check("qualified", bounds(get_qualified(vo)), "3,7 abcde");
    check("slice of designated", bounds(get_slice(vo)), "3,7 abcde");
    check("copied LINE", bounds(get_copy(vo)), "3,7 abcde");
    check("attribute of call", integer'image(get(vo)'left), "3");
    if ok then
      report "PASS";
    end if;
    wait;
  end process;
end architecture;
