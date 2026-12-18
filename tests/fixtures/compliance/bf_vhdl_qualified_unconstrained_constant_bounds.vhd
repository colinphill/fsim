-- fsim: top=bf_vhdl_qualified_unconstrained_constant_bounds(sim) std=2008
-- SPDX-License-Identifier: Apache-2.0
--
-- A constant of an unconstrained array subtype takes the index range of
-- its value (IEEE 1076-2008 6.4.2.2); a qualified expression whose type
-- mark is unconstrained has its operand's (9.3.5), and a string literal or
-- positional aggregate of an unconstrained type starts at the index
-- subtype's 'LEFT, in its direction (9.3.2, 9.3.3.3): NATURAL'LEFT = 0,
-- ascending, for STD_LOGIC_VECTOR and BIT_VECTOR.
library ieee;
use ieee.std_logic_1164.all;

entity bf_vhdl_qualified_unconstrained_constant_bounds is
end entity;

architecture sim of bf_vhdl_qualified_unconstrained_constant_bounds is
  subtype T is std_logic_vector;
  constant q1 : std_logic_vector := std_logic_vector'("10XZ01UH");
  constant q2 : T := T'("10XZ01UH");
  constant q3 : T := T'("10" & "XZ01UH");
  constant q4 : bit_vector := bit_vector'("1011");
  constant q5 : T := T'('1', '0', 'Z');
  constant q6 : string := string'("abc");

  function bounds(l, r : integer; a : boolean) return string is
  begin
    return integer'image(l) & "," & integer'image(r) & "," & boolean'image(a);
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
  begin
    check("q1", bounds(q1'left, q1'right, q1'ascending), "0,7,true", ok);
    check("q2", bounds(q2'left, q2'right, q2'ascending), "0,7,true", ok);
    check("q3", bounds(q3'left, q3'right, q3'ascending), "0,7,true", ok);
    check("q4", bounds(q4'left, q4'right, q4'ascending), "0,3,true", ok);
    check("q5", bounds(q5'left, q5'right, q5'ascending), "0,2,true", ok);
    check("q6", bounds(q6'left, q6'right, q6'ascending), "1,3,true", ok);
    check("q1(2)", to_string(q1(2)), "X", ok);
    check("q2(1 to 3)", to_string(q2(1 to 3)), "0XZ", ok);
    check("q5(2)", to_string(q5(2)), "Z", ok);
    if ok then
      report "PASS";
    end if;
    wait;
  end process;
end architecture;
