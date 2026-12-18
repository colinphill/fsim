-- fsim-expect-run: top=bf_vhdl_alias_string_formal_element_mismatch std=2008
-- fsim-expect-text: does not have a matching element for each element
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2008 6.6.2 c) 2), 14.4.2.6: the elaboration of an object alias
-- whose subtype indication is a constrained array subtype checks that it has
-- a matching element for each element of the object; it is an error if it
-- does not. A STRING formal of a subprogram whose one body serves all its
-- calls is checked at each call by its actual's length: f(s, 2) aliases a
-- 3-character actual as string(1 to 2). A view of the formal's own length
-- (`string(1 to v'length)`) always matches. (Audit r43 P2: no check, READ b.)
-- nvc 1.16: "value length 3 does not match alias A length 2"; Vivado xsim
-- 2025.2.1 VRFC 10-8738 at elaboration.
entity bf_vhdl_alias_string_formal_element_mismatch is
end entity;

architecture test of bf_vhdl_alias_string_formal_element_mismatch is
  function whole(v : string; i : integer) return character is
    alias a : string(1 to v'length) is v;
    alias d : string(v'length - 1 downto 0) is v;
  begin
    return a(i);
  end function;

  function len(v : string) return integer is
    alias a : string(1 to v'length) is v;
    alias d : string(v'length - 1 downto 0) is v;
  begin
    return a'length + d'length;
  end function;

  function f(v : string; i : integer) return character is
    alias a : string(1 to 2) is v;
  begin
    return a(i);
  end function;
begin
  process
    variable s : string(1 to 3) := "abc";
    variable two : string(1 to 2) := "xy";
    variable n : integer := 2;
  begin
    assert whole(s, n) = 'b' and len("") = 0 and len(s) = 6 severity failure;
    assert f(two, n) = 'y' severity failure;
    report "READ " & f(s, n);
    wait;
  end process;
end architecture;
