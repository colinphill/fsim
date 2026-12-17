-- fsim: top=bf_vhdl_shaped_formal_constant_bounds(sim) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2008 6.4.2.2: a constant of the unconstrained STRING subtype
-- takes the index range of its initial value. Initialized from an
-- unconstrained formal whose actual is a function result with the range
-- 9 downto 7 (4.2.2.2), it is 9 downto 7, as with a variable actual
-- (audit r25 O2: 1 to 3).
entity bf_vhdl_shaped_formal_constant_bounds is
end entity;

architecture sim of bf_vhdl_shaped_formal_constant_bounds is
  function f_id(s : string) return string is
  begin
    return s;
  end function;

  procedure check(tag : string; s : string; ok : inout boolean) is
    constant c : string := s;
  begin
    report tag & " " & integer'image(c'left) & " " & integer'image(c'right)
      & " " & boolean'image(c'ascending) & " [" & c & "]";
    if c'left /= 9 or c'right /= 7 or c'ascending or c /= "xyz"
        or c(9) /= 'x' or c(7) /= 'z' then
      report tag & ": wrong constant bounds or value" severity error;
      ok := false;
    end if;
  end procedure;
begin
  process
    variable d : string(9 downto 7) := "xyz";
    variable ok : boolean := true;
  begin
    check("function result", f_id(d), ok);
    check("variable", d, ok);
    check("function of function", f_id(f_id(d)), ok);
    if ok then
      report "PASS";
    end if;
    wait;
  end process;
end architecture;
