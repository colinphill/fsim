-- fsim: top=bf_vhdl_string_formal_slice_bounds(sim) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2008 8.5, 6.4.2.2, 4.2.2.2, 9.3.5, 9.3.6: a slice of an
-- unconstrained STRING formal has the bounds of its discrete range, a
-- written one or the one a range attribute denotes, and so do a STRING
-- constant it initializes and a formal it is passed to; a qualified
-- expression or a conversion to STRING has its operand's range. The
-- formal's actual is a variable (7 downto 5) or a function result
-- (9 downto 7) (audit r27 S1: these took 1 to N).
entity bf_vhdl_string_formal_slice_bounds is
end entity;

architecture sim of bf_vhdl_string_formal_slice_bounds is
  function b(s : string) return string is
  begin
    return integer'image(s'left) & "," & integer'image(s'right);
  end function;

  function dn(n : integer) return string is
    variable r : string(9 downto 10 - n) := (others => 'd');
  begin
    return r;
  end function;

  procedure p(tag : string; s : string; ok : inout boolean) is
    constant k1 : string := s(s'range);
    constant k2 : string := string'(s);
    constant k3 : string := s(s'left downto s'right);
    constant k4 : string := s(s'high downto s'low);
    constant k5 : string := s(s'left downto s'right + 1);
    constant k6 : string := string'(s(s'range));
    constant k7 : string := string(s);
    constant whole : string := b(s);
    constant short : string := integer'image(s'left) & "," & integer'image(s'right + 1);
    procedure expect(name, got, want : string) is
    begin
      report tag & " " & name & " " & got;
      if got /= want then
        report tag & " " & name & ": got " & got & ", expected " & want severity error;
        ok := false;
      end if;
    end procedure;
  begin
    expect("k1", b(k1), whole);
    expect("k2", b(k2), whole);
    expect("k3", b(k3), whole);
    expect("k4", b(k4), whole);
    expect("k5", b(k5), short);
    expect("k6", b(k6), whole);
    expect("k7", b(k7), whole);
    expect("actual range", b(s(s'range)), whole);
    expect("actual written", b(s(s'left downto s'right)), whole);
  end procedure;
begin
  process
    variable v : string(7 downto 5) := "xyz";
    variable ok : boolean := true;
  begin
    p("variable", v, ok);
    p("function result", dn(3), ok);
    if ok then
      report "PASS";
    end if;
    wait;
  end process;
end architecture;
