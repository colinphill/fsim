-- fsim: top=bf_vhdl_range_slice_forms(sim) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- Slices by a range attribute, `p(r'range)` (IEEE 1076-2008 8.5), whose
-- range is known only at run time: converted to STRING, keeping their
-- bounds (9.3.6), by a
-- function call's range (16.2.3), and compared with a null string (9.2.3)
-- whatever the prefix (formal, local variable, constrained constant).
-- nvc passes it; xsim 2025.2 passes it without the s(mk(l, r)'range)
-- checks, on which its xelab stops with SIGSEGV.
entity bf_vhdl_range_slice_forms is
end entity;

architecture sim of bf_vhdl_range_slice_forms is
  function mk(l, r : integer) return string is
    variable a : string(l to r) := (others => '.');
  begin
    return a;
  end function;
  function b(s : string) return string is
  begin
    return integer'image(s'left) & "," & integer'image(s'right) & ":" & s;
  end function;
begin
  process
    variable failures : natural := 0;
    procedure expect(tag : string; got, want : string) is
    begin
      if got /= want then
        report tag & ": got " & got & ", expected " & want severity error;
        failures := failures + 1;
      end if;
    end procedure;
    procedure expect(tag : string; got, want : boolean) is
    begin
      expect(tag, boolean'image(got), boolean'image(want));
    end procedure;
    procedure u(tag : string; s : string; x : string; l, r : integer;
                want : string) is
      variable lv : string(1 to 5) := "abcde";
      constant kc : string(1 to 5) := "abcde";
    begin
      expect(tag & " b(string(s(x'range)))", b(string(s(x'range))),
        integer'image(x'left) & "," & integer'image(x'right) & ":" & want);
      expect(tag & " string(s(x'range)) & ""!""", string(s(x'range)) & "!",
        want & "!");
      expect(tag & " s(mk'range) = """"", s(mk(l, r)'range) = "",
        want'length = 0);
      expect(tag & " s(mk'range) = want", s(mk(l, r)'range) = want, true);
      expect(tag & " lv(x'range) = """"", lv(x'range) = "", want'length = 0);
      expect(tag & " kc(x'range) = """"", kc(x'range) = "", want'length = 0);
      expect(tag & " lv(x'range) /= """"", lv(x'range) /= "",
        want'length /= 0);
    end procedure;
    variable va : string(1 to 5) := "abcde";
    variable vx : string(2 to 4);
    variable vn : string(3 to 2);
  begin
    u("variable range", va, vx, 2, 4, "bcd");
    u("null variable range", va, vn, 3, 2, "");
    u("function-result range", va, mk(2, 4), 2, 4, "bcd");
    u("null function-result range", va, mk(4, 3), 4, 3, "");
    assert failures = 0 report "FAIL" severity failure;
    report "PASS";
    wait;
  end process;
end architecture;
