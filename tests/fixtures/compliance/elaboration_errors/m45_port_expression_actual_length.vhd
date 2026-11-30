-- fsim-expect: FSIM-ELAB-VHARRAY-006 top=m45_port_expression_actual_length std=2008 only
-- fsim-expect-text: does not have the formal's length
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2019 6.5.6.3, 14.3.x: the value of an expression actual is
-- converted to the formal's subtype; the 3-element string literal does not
-- belong to the 4-element port subtype. It used to be accepted, and p read
-- "1101" (the literal sign-extended as an integer) (F-K-V172). Verified on
-- Vivado xsim 2025.2.1: xelab rejects it (VRFC 10-9565 expression has 3
-- elements; formal 'p' expects 4).
entity m45_port_expression_actual_length_sub is
  port (p : in bit_vector(3 downto 0));
end entity;

architecture a of m45_port_expression_actual_length_sub is
begin
end architecture;

entity m45_port_expression_actual_length is
end entity;

architecture a of m45_port_expression_actual_length is
begin
  u : entity work.m45_port_expression_actual_length_sub port map (p => "101");
end architecture;
