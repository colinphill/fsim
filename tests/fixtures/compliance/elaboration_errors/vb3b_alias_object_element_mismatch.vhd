-- fsim-expect: FSIM-ELAB-VHALIAS-003 top=vb3b_alias_object_element_mismatch stage=compile std=2008
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2008 6.6.2 c) 2), 14.4.2.6: the view an object alias's subtype
-- indication specifies includes a matching element for each element of the
-- object; bit_vector(1 to 3) has three elements for the two of S.
-- Vivado xsim 2025.2.1: VRFC 10-8738 "alias target name does not have the
-- same number of elements as the alias subtype".
entity vb3b_alias_object_element_mismatch is
end entity;

architecture test of vb3b_alias_object_element_mismatch is
  signal s : bit_vector(1 to 2) := "01";
  alias a : bit_vector(1 to 3) is s;
begin
  process
  begin
    report "elaborated";
    wait;
  end process;
end architecture;
