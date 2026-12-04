-- fsim: top=be_r5_vhdl_static_element_assignment(a) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2019 11.8, 9.4.3, 10.6.2.1: a generate condition evaluates a
-- constant whose function assigns single elements of a local vector
-- (`r(11) := '0'`), a STD_LOGIC_VECTOR and a BIT_VECTOR (gate BE R5,
-- next-gate-found entry 85). Vivado xsim 2025.2.1 prints PASS.
library ieee;
use ieee.std_logic_1164.all;
entity be_r5_vhdl_static_element_assignment is end entity;
architecture a of be_r5_vhdl_static_element_assignment is
  function pack_cells(n : natural) return std_logic_vector is
    variable r : std_logic_vector(11 downto 0) := (others => '1');
  begin
    r(11 downto 9) := "011";
    r(11) := '0';
    r(n) := '0';
    return r;
  end function;
  function pb(n : natural) return bit_vector is
    variable r : bit_vector(3 downto 0) := (others => '1');
  begin
    r(n) := '0';
    return r;
  end function;
  constant k : std_logic_vector(11 downto 0) := pack_cells(3);
  constant kb : bit_vector(3 downto 0) := pb(2);
begin
  g : if k(11) = '0' and k(3) = '0' and k(4) = '1' and kb = "1011" generate
    process
    begin
      report "PASS";
      wait;
    end process;
  end generate;
end architecture;
