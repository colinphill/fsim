-- fsim-expect: FSIM-ELAB-GENERIC-008 top=m45_generic_concatenation_actual_length std=2008 only
-- fsim-expect-text: does not have the length of the formal's constrained array subtype
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2019 9.2.5, 14.3.3.2: a concatenation has the sum of its operands' lengths; three elements do not belong to the 4-element generic subtype.
-- It used to be accepted with the value read as an integer and padded
-- (F-K-V172). Verified on Vivado xsim 2025.2.1: xelab rejects it.
entity m45_generic_concatenation_actual_length_sub is
  generic (g : bit_vector(3 downto 0) := "0000");
  port (p : in bit_vector(3 downto 0));
end entity;

architecture a of m45_generic_concatenation_actual_length_sub is
begin
end architecture;

entity m45_generic_concatenation_actual_length is
end entity;

architecture a of m45_generic_concatenation_actual_length is
begin
  u : entity work.m45_generic_concatenation_actual_length_sub generic map (g => "10" & "1") port map (p => "0000");
end architecture;
