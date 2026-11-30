-- fsim-expect: FSIM-ELAB-GENERIC-008 top=m45_generic_string_actual_length std=2008 only
-- fsim-expect-text: does not have the length of the formal's constrained array subtype
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2019 14.3.3.2, 6.5.6.2: a generic actual is converted to the
-- formal's subtype; the 3-element string literal does not belong to the
-- 4-element generic subtype. It used to be accepted silently (F-K-V172).
-- Verified on Vivado xsim 2025.2.1: xelab rejects it.
entity m45_generic_string_actual_length_sub is
  generic (g : bit_vector(3 downto 0));
end entity;

architecture a of m45_generic_string_actual_length_sub is
begin
end architecture;

entity m45_generic_string_actual_length is
end entity;

architecture a of m45_generic_string_actual_length is
begin
  u : entity work.m45_generic_string_actual_length_sub generic map (g => "101");
end architecture;
