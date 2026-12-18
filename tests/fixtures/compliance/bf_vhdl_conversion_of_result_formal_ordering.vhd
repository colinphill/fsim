-- fsim: top=bf_vhdl_conversion_of_result_formal_ordering(sim) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- A conversion (9.3.6) of an unconstrained STRING formal whose actual is a
-- function result, or of a slice of it, is a STRING value with the
-- operand's elements and bounds, also as an operand of an ordering
-- relation (9.2.3).
entity bf_vhdl_conversion_of_result_formal_ordering is
end entity;

architecture sim of bf_vhdl_conversion_of_result_formal_ordering is
  function mk(l, r : integer) return string is
    variable a : string(l to r) := (others => '.');
  begin
    return a;
  end function;
  function id(s : string) return string is
  begin
    return s;
  end function;
  function len(s : string) return integer is
  begin
    return s'length;
  end function;
begin
  process
    type mystr is array (positive range <>) of character;
    variable ok : boolean := true;
    procedure check(tag : string; got, want : boolean) is
    begin
      if got /= want then
        report tag & ": got " & boolean'image(got) severity error;
        ok := false;
      end if;
    end procedure;
    procedure u(tag : string; s : string; x : string) is
      variable sv : string(s'range) := s;
    begin
      check(tag & " whole <", string(s) < "c", true);
      check(tag & " whole >=", string(s) >= "abd", false);
      check(tag & " slice <", string(s(2 to 4)) < "c", true);
      check(tag & " slice > reversed", "c" > string(s(2 to 4)), true);
      check(tag & " range slice <", string(sv(x'range)) < "c", true);
      check(tag & " range slice <= itself", string(sv(x'range)) <= string(sv(x'range)), true);
      check(tag & " range slice < itself", string(sv(x'range)) < string(sv(x'range)), false);
      check(tag & " concatenation <", string(s(2 to 4)) & "" < "bcc", false);
      check(tag & " length", len(string(sv(x'range))) = 3, true);
      check(tag & " other type", mystr(sv(x'range)) = mystr'("bcd"), true);
    end procedure;
    variable va : string(1 to 5) := "abcde";
    variable vx : string(2 to 4);
  begin
    u("results", id("abcde"), mk(2, 4));
    u("variables", va, vx);
    u("first result", id("abcde"), vx);
    u("second result", va, mk(2, 4));
    if ok then
      report "PASS";
    end if;
    wait;
  end process;
end architecture;
