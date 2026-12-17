-- fsim: top=bf_vhdl_shaped_formal_slice_constant_bounds(sim) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2008 6.4.2.2, 8.5, 9.3.5: a constant of the unconstrained
-- STRING subtype initialized from an unconstrained formal sliced by its
-- own range, or from a qualified expression of it, takes the formal's
-- index range: 9 downto 7 when the actual is a function result with that
-- range (audit r26 F2: 1 to 3).
entity bf_vhdl_shaped_formal_slice_constant_bounds is
end entity;

architecture sim of bf_vhdl_shaped_formal_slice_constant_bounds is
  function f_id(s : string) return string is
  begin
    return s;
  end function;

  procedure check(tag : string; s : string; ok : inout boolean) is
    constant sliced : string := s(s'range);
    constant qualified : string := string'(s);
    procedure one(name : string; c : string) is
    begin
      report tag & " " & name & " " & integer'image(c'left) & " "
        & integer'image(c'right) & " " & boolean'image(c'ascending) & " [" & c & "]";
      if c'left /= 9 or c'right /= 7 or c'ascending or c /= "xyz"
          or c(9) /= 'x' or c(7) /= 'z' then
        report tag & " " & name & ": wrong constant bounds or value" severity error;
        ok := false;
      end if;
    end procedure;
  begin
    one("sliced", sliced);
    one("qualified", qualified);
  end procedure;
begin
  process
    variable d : string(9 downto 7) := "xyz";
    variable ok : boolean := true;
  begin
    check("function result", f_id(d), ok);
    check("variable", d, ok);
    if ok then
      report "PASS";
    end if;
    wait;
  end process;
end architecture;
