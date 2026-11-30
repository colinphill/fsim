-- fsim-expect: FSIM-ELAB-VHARRAY-006 top=m45_port_constant_actual_length std=2008 only
-- fsim-expect-text: does not have the formal's length
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2019 6.5.6.3, 14.3.x: a constant actual keeps its declared
-- subtype; three elements do not belong to the 4-element port subtype
-- (F-K-V172): a constant is an expression actual, not a signal. Verified on Vivado xsim 2025.2.1: xelab rejects it.
entity m45_port_constant_actual_length_sub is
  port (p : in bit_vector(3 downto 0));
end entity;

architecture a of m45_port_constant_actual_length_sub is
begin
end architecture;

entity m45_port_constant_actual_length is
end entity;

architecture a of m45_port_constant_actual_length is
  constant c : bit_vector(2 downto 0) := "101";
begin
  u : entity work.m45_port_constant_actual_length_sub port map (p => c);
end architecture;
