-- fsim: top=m45_string_character_array_conversion(a) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2008 9.3.6: STRING and another one-dimensional array of
-- CHARACTER are closely related. A conversion to STRING has the operand's
-- characters and bounds; one to a constrained STRING subtype has the
-- subtype's bounds and the operand's characters. F-K-V180: fsim rejected
-- STRING(c) of an array of CHARACTER in every context (an assignment, a
-- return, a report, an operand of "="). Vivado xsim 2025.2.1 agrees except
-- for the bounds of str4(c): it gives the operand's (3, 6), where 9.3.6 b)
-- says "the bounds of the result are those imposed by the target subtype"
-- (1, 4); fsim follows the LRM.
entity m45_string_character_array_conversion is
end entity;
architecture a of m45_string_character_array_conversion is
  type chars is array (positive range <>) of character;
  subtype str4 is string(1 to 4);
  function bounds(s : string) return string is
  begin
    return integer'image(s'left) & "," & integer'image(s'right);
  end function;
  function to_text return string is
    variable c : chars(1 to 4) := (others => 'a');
  begin
    c(4) := 'z';
    return string(c);
  end function;
begin
  p : process
    variable s : string(1 to 4);
    variable c : chars(3 to 6) := "bbby";
    variable ok : boolean := true;
    procedure check(what, got, expected : string) is
    begin
      if got /= expected then
        report what & ": " & got & " /= " & expected severity error;
        ok := false;
      end if;
    end procedure;
  begin
    s := string(c);
    check("assignment", s, "bbby");
    s := str4(c);
    check("constrained subtype", s, "bbby");
    check("operand", "<" & string(c) & ">", "<bbby>");
    check("bounds", bounds(string(c)), "3,6");
    check("constrained bounds", bounds(str4(c)), "1,4");
    check("return", to_text, "aaaz");
    if string(c) /= "bbby" then
      report "relation" severity error;
      ok := false;
    end if;
    if ok then
      report "PASS";
    else
      report "FAIL" severity error;
    end if;
    wait;
  end process;
end architecture;
