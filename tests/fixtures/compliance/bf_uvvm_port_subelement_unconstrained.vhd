-- fsim: top=bf_uvvm_port_subelement_unconstrained(t) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- An unconstrained array port associated by its subelements takes its index
-- range from the formal's choices (IEEE 1076-2008 6.5.6.3, 6.5.7.1): ei_in(0)
-- => x gives ei_in the range 0 to 0 of the index subtype NATURAL of
-- STD_ULOGIC_VECTOR, which STD_LOGIC_VECTOR is a subtype of (16.7). UVVM
-- error_injection_sl: port map(ei_in(0) => ei_in, ei_out(0) => ei_out).
-- nvc 1.23.1 and Vivado xsim 2025.2.1 pass.
library ieee;
use ieee.std_logic_1164.all;
entity bf_uvvm_port_subelement_unconstrained_inner is
  port (ei_in : in std_logic_vector; ei_out : out std_logic_vector);
end entity;
architecture a of bf_uvvm_port_subelement_unconstrained_inner is
begin
  ei_out <= ei_in;
  process
  begin
    wait for 1 ns;
    assert ei_in'length = 1 and ei_in'left = 0 and ei_out'length = 1
      report "FAIL range" severity failure;
    wait;
  end process;
end architecture;
library ieee;
use ieee.std_logic_1164.all;
entity bf_uvvm_port_subelement_unconstrained is
end entity;
architecture t of bf_uvvm_port_subelement_unconstrained is
  signal i, o : std_logic := '0';
begin
  u : entity work.bf_uvvm_port_subelement_unconstrained_inner
    port map (ei_in(0) => i, ei_out(0) => o);
  process
  begin
    i <= '1';
    wait for 2 ns;
    assert o = '1' report "FAIL value" severity failure;
    report "PASS";
    wait;
  end process;
end architecture;
