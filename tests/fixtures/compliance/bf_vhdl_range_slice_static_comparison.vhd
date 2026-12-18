-- fsim: top=bf_vhdl_range_slice_static_comparison(sim) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- A slice of an unconstrained STRING formal by another object's range,
-- `s(x'range)`, has the length of that range, known when it is evaluated
-- (IEEE 1076-2008 8.5); compared with a string of static length it is equal
-- exactly when lengths and elements match (9.2.3), null or not.
entity bf_vhdl_range_slice_static_comparison is
end entity;

architecture sim of bf_vhdl_range_slice_static_comparison is
  function mkx(l, r : integer) return string is
    variable a : string(l to r) := (others => '.');
  begin
    return a;
  end function;
begin
  process
    variable failures : natural := 0;
    procedure expect(tag, name : string; got, want : boolean) is
    begin
      if got /= want then
        report tag & " " & name & ": got " & boolean'image(got)
          & ", expected " & boolean'image(want) severity error;
        failures := failures + 1;
      end if;
    end procedure;
    procedure u(tag : string; s : string; x : string; want : string) is
      constant z : string(1 to 0) := "";
    begin
      expect(tag, "= literal", s(x'range) = want, true);
      expect(tag, "/= literal", s(x'range) /= want, false);
      expect(tag, "literal =", want = s(x'range), true);
      expect(tag, "= """"", s(x'range) = "", want'length = 0);
      expect(tag, "= z", s(x'range) = z, want'length = 0);
      expect(tag, "= ""xyz""", s(x'range) = "xyz", false);
      if s(x'range) = "" then
        expect(tag, "if = """"", true, want'length = 0);
      else
        expect(tag, "if = """"", false, want'length = 0);
      end if;
    end procedure;
    variable va : string(1 to 5) := "abcde";
    variable vx : string(2 to 4);
    variable vn : string(3 to 2);
  begin
    u("null function-result range", va, mkx(3, 2), "");
    u("function-result range", va, mkx(2, 4), "bcd");
    u("null variable range", va, vn, "");
    u("variable range", va, vx, "bcd");
    u("literal prefix, null range", "abcde", mkx(4, 3), "");
    u("literal prefix", "abcde", mkx(5, 5), "e");
    assert failures = 0 report "FAIL" severity failure;
    report "PASS";
    wait;
  end process;
end architecture;
