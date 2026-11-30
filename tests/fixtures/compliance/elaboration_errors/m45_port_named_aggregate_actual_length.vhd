-- fsim-expect: FSIM-ELAB-VHARRAY-006 top=m45_port_named_aggregate_actual_length std=2008 only
-- fsim-expect-text: does not have the formal's length
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2019 9.3.3.3, 6.5.6.3: a named aggregate without others has one element per choice; three do not belong to the 4-element port subtype. It used to give VHARRAYAGG-002 followed by an internal HIR-001.
-- It used to be accepted with the value read as an integer and padded
-- (F-K-V172). Verified on Vivado xsim 2025.2.1: xelab rejects it.
entity m45_port_named_aggregate_actual_length_sub is
  generic (g : bit_vector(3 downto 0) := "0000");
  port (p : in bit_vector(3 downto 0));
end entity;

architecture a of m45_port_named_aggregate_actual_length_sub is
begin
end architecture;

entity m45_port_named_aggregate_actual_length is
end entity;

architecture a of m45_port_named_aggregate_actual_length is
begin
  u : entity work.m45_port_named_aggregate_actual_length_sub port map (p => (0 => '1', 1 => '0', 2 => '1'));
end architecture;
