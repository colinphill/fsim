-- fsim-expect-run: top=vb3b_alias_formal_element_mismatch std=1993
-- fsim-expect-text: does not have a matching element for each element
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-1993 4.3.3.1, 12.3.1.5 (1076-2008 6.6.2, 14.4.2.6): the
-- elaboration of an object alias whose subtype indication is a constrained
-- array subtype checks that the subtype has a matching element for each
-- element of the object; it is an error if it does not. In a subprogram the
-- alias is elaborated at each call: get(v3, 1) aliases a 2-element actual
-- as bit_vector(1 to 3). As nvc alias12. Vivado xsim 2025.2.1 reports it at
-- elaboration (VRFC 10-8738 "alias target name does not have the same
-- number of elements as the alias subtype").
entity vb3b_alias_formal_element_mismatch is
end entity;

architecture test of vb3b_alias_formal_element_mismatch is
  function get(x : in bit_vector; n : in natural range 1 to 3) return bit is
    alias a : bit_vector(1 to 3) is x;
  begin
    return a(n);
  end function;
begin
  main : process is
    variable v1 : bit_vector(1 to 3) := "101";
    variable v2 : bit_vector(4 to 6) := "101";
    variable v3 : bit_vector(2 to 3) := "01";
  begin
    assert get(v1, 1) = '1' and get(v1, 3) = '1' severity failure;
    assert get(v2, 1) = '1' and get(v2, 2) = '0' severity failure;
    assert get(v3, 1) = '0';
    report "no error";
    wait;
  end process;
end architecture;
