-- fsim: top=bf_vhdl_loop_over_enumeration_indexed_formal_range(sim) std=2008
-- SPDX-License-Identifier: Apache-2.0
--
-- A loop over the range of an unconstrained formal whose index type is an
-- enumeration type, CHARACTER or BOOLEAN: the parameter takes each value
-- of the actual's range in its direction, the other way for
-- 'REVERSE_RANGE (IEEE 1076-2008 10.10, 16.2.3).
entity bf_vhdl_loop_over_enumeration_indexed_formal_range is
end entity;

architecture sim of bf_vhdl_loop_over_enumeration_indexed_formal_range is
  type e is (e0, e1, e2, e3, e4);
  type earr is array (e range <>) of bit;
  type carr is array (character range <>) of integer;
  type barr is array (boolean range <>) of bit;

  function walk(v : earr) return string is
    variable s : string(1 to 2 * v'length);
    variable i : positive := 1;
  begin
    for x in v'range loop
      s(i) := character'val(character'pos('0') + e'pos(x));
      s(i + 1) := bit'image(v(x))(2);
      i := i + 2;
    end loop;
    return s;
  end function;

  function back(v : earr) return string is
    variable s : string(1 to v'length);
    variable i : positive := 1;
  begin
    for x in v'reverse_range loop
      s(i) := character'val(character'pos('0') + e'pos(x));
      i := i + 1;
    end loop;
    return s;
  end function;

  function sum(v : carr) return string is
    variable s : integer := 0;
    variable names : string(1 to v'length);
    variable i : positive := 1;
  begin
    for c in v'range loop
      s := s + v(c);
      names(i) := c;
      i := i + 1;
    end loop;
    return names & "=" & integer'image(s);
  end function;

  function flags(v : barr) return string is
    variable s : string(1 to v'length);
    variable i : positive := 1;
  begin
    for b in v'range loop
      if b then
        s(i) := 'T';
      else
        s(i) := 'F';
      end if;
      i := i + 1;
    end loop;
    return s;
  end function;

  procedure check(tag, got, want : string; ok : inout boolean) is
  begin
    if got /= want then
      report tag & ": got " & got & ", want " & want severity error;
      ok := false;
    end if;
  end procedure;
begin
  process
    variable ok : boolean := true;
    variable a : earr(e0 to e4) := "10110";
    variable d : earr(e4 downto e1) := "1001";
    variable r : e := e3;
    variable ca : carr('a' to 'e') := (1, 2, 4, 8, 16);
    variable ba : barr(false to true) := "01";
  begin
    check("walk(a)", walk(a), "0110213140", ok);
    check("walk(a(e1 to r))", walk(a(e1 to r)), "102131", ok);
    check("walk(d)", walk(d), "41302011", ok);
    check("back(a)", back(a), "43210", ok);
    check("back(d)", back(d), "1234", ok);
    check("sum(ca)", sum(ca), "abcde=31", ok);
    check("sum(ca('b' to 'd'))", sum(ca('b' to 'd')), "bcd=14", ok);
    check("flags(ba)", flags(ba), "FT", ok);
    if ok then
      report "PASS";
    end if;
    wait;
  end process;
end architecture;
