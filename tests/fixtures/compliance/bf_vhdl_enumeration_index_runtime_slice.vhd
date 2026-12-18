-- fsim: top=bf_vhdl_enumeration_index_runtime_slice(sim) std=2008
-- SPDX-License-Identifier: Apache-2.0
--
-- A slice whose bounds only run time gives, of an array indexed by an
-- enumeration type, CHARACTER or BOOLEAN: its index range is the bounds'
-- positions in the index type (IEEE 1076-2008 5.3.2.1, 8.5), whatever the
-- width of the value holding a bound; passed to an unconstrained formal it
-- keeps that range (4.2.2.2), in a concatenation it starts at the index
-- subtype's 'LEFT (9.2.5).
entity bf_vhdl_enumeration_index_runtime_slice is
end entity;

architecture sim of bf_vhdl_enumeration_index_runtime_slice is
  type e is (e0, e1, e2, e3);
  type earr is array (e range <>) of bit;
  type carr is array (character range <>) of integer;
  type barr is array (boolean range <>) of bit;

  function re(v : earr) return string is
  begin
    return e'image(v'left) & "," & e'image(v'right) & "#"
      & integer'image(v'length) & ":" & bit'image(v(v'left))(2)
      & bit'image(v(v'right))(2);
  end function;

  function rc(v : carr) return string is
  begin
    return character'image(v'left) & "," & character'image(v'right) & "#"
      & integer'image(v'length) & "="
      & integer'image(v(v'left) + v(v'right));
  end function;

  function rb(v : barr) return string is
  begin
    return boolean'image(v'left) & "," & boolean'image(v'right) & "#"
      & integer'image(v'length);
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
    variable k : integer := 2;
    variable r : e := e2;
    variable q : e := e3;
    variable e4 : earr(e0 to e3) := "1010";
    variable ea : earr(e1 to e2) := "10";
    variable ca : carr('a' to 'e') := (1, 2, 4, 8, 16);
    variable cl, ch : character;
    variable ba : barr(false to true) := "01";
    variable bt : boolean := true;
    variable w : earr(e0 to e1);
  begin
    check("e4(e1 to r)", re(e4(e1 to r)), "e1,e2#2:01", ok);
    check("e4(r to e3)", re(e4(r to e3)), "e2,e3#2:10", ok);
    check("e4(r to q)", re(e4(r to q)), "e2,e3#2:10", ok);
    check("e4(e'val(1) to e'val(k))", re(e4(e'val(1) to e'val(k))), "e1,e2#2:01", ok);
    check("ea(e1 to e'val(k))", re(ea(e1 to e'val(k))), "e1,e2#2:10", ok);
    check("e4(e'val(k-1) to e3)", re(e4(e'val(k - 1) to e3)), "e1,e3#3:00", ok);
    check("ea & ea(e1 to e'val(k))", re(ea & ea(e1 to e'val(k))), "e0,e3#4:10", ok);
    w := e4(r to q);
    check("w := e4(r to q)", re(w), "e0,e1#2:10", ok);
    e4(e1 to r) := "11";
    check("e4(e1 to r) := 11", re(e4), "e0,e3#4:10", ok);
    check("e4(e1)", bit'image(e4(e1)), "'1'", ok);
    check("e4(e2)", bit'image(e4(e2)), "'1'", ok);
    cl := 'b';
    ch := 'd';
    check("ca(cl to ch)", rc(ca(cl to ch)), "'b','d'#3=10", ok);
    check("ba(bt to bt)", rb(ba(bt to bt)), "true,true#1", ok);
    if ok then
      report "PASS";
    end if;
    wait;
  end process;
end architecture;
