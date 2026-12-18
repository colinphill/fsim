-- fsim: top=bf_vhdl_qualified_standard_vector_subtype_concatenation(sim) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- T'(v) with T a subtype of an unconstrained STANDARD vector (6.3) is v,
-- of v's length (IEEE 1076-2008 9.3.5), also as an operand of a
-- concatenation, whose result starts at the index subtype's 'LEFT (9.2.5).
entity bf_vhdl_qualified_standard_vector_subtype_concatenation is
end entity;

architecture sim of bf_vhdl_qualified_standard_vector_subtype_concatenation is
  subtype T is bit_vector;
  subtype B is boolean_vector;
  subtype I is integer_vector;
  constant ku : T := bit'('1') & T'("10110100");
  constant k2 : T := T'("10") & T'("11");
  constant kb : B := B'(true, false) & true;
  constant ki : I := I'(5, 6, 7) & 8;
  procedure check(tag, got, want : string) is
  begin
    assert got = want report tag & ": got " & got & ", want " & want severity failure;
  end procedure;
  function img(v : T) return string is
  begin
    return integer'image(v'left) & "," & integer'image(v'right) & " " & to_string(v);
  end function;
begin
  process
    variable v : T(1 to 4) := "0110";
  begin
    check("ku", img(ku), "0,8 110110100");
    check("k2", img(k2), "0,3 1011");
    check("'1' & T'(v)", img('1' & T'(v)), "0,4 10110");
    check("T'(v) & '0'", img(T'(v) & '0'), "0,4 01100");
    check("kb", integer'image(kb'length) & " " & boolean'image(kb(2)), "3 true");
    check("ki", integer'image(ki'right) & " " & integer'image(ki(3)), "3 8");
    report "PASS";
    wait;
  end process;
end architecture;
