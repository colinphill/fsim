-- fsim: top=bf_vhdl_shaped_formal_range_slice_actuals(sim) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- A slice of an unconstrained formal by the range of an object whose index
-- range is the formal's, `s(x'range)`, has that range (IEEE 1076-2008 8.5,
-- 16.2.3), also when the formal's actual is a function result and the slice
-- is an actual of a function or procedure call.
use std.textio.all;

entity bf_vhdl_shaped_formal_range_slice_actuals is
end entity;

architecture sim of bf_vhdl_shaped_formal_range_slice_actuals is
  function mka(n : integer) return string is
    variable r : string(n to n + 4) := "abcde";
  begin
    return r;
  end function;
  function mkd(n : integer) return string is
    variable r : string(n + 4 downto n) := "vwxyz";
  begin
    return r;
  end function;
  function b(s : string) return string is
  begin
    return integer'image(s'left) & "," & integer'image(s'right) & ":" & s;
  end function;
begin
  process
    variable failures : natural := 0;
    procedure expect(tag, name, got, want : string) is
    begin
      if got /= want then
        report tag & " " & name & ": got " & got & ", expected " & want
          severity error;
        failures := failures + 1;
      end if;
    end procedure;
    variable shown : line;
    procedure show(s : string) is
    begin
      shown := new string'(b(s));
    end procedure;
    procedure k(tag : string; s : string) is
      variable x : string(s'range);
      variable y : string(x'range);
      alias a : string is s;
      constant want : string := b(s);
    begin
      expect(tag, "b(s(x'range))", b(s(x'range)), want);
      show(s(x'range));
      expect(tag, "show(s(x'range))", shown.all, want);
      expect(tag, "b(s(y'range))", b(s(y'range)), want);
      expect(tag, "b(s(a'range))", b(s(a'range)), want);
      x := s;
      expect(tag, "b(x(s'range))", b(x(s'range)), want);
    end procedure;
    variable va : string(7 to 11) := "abcde";
  begin
    k("variable", va);
    k("function result", mka(20));
    k("descending function result", mkd(30));
    k("variable again", va);
    assert failures = 0 report "FAIL" severity failure;
    report "PASS";
    wait;
  end process;
end architecture;
