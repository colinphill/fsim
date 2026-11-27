-- fsim: top=vhdl_generate_condition_generic_element_20261126(sim) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2008 11.8, 9.4.3, 6.5.6.2: the condition of an if-generate is a
-- globally static expression; an element `g(11)` of a generic constant of a
-- constrained array subtype is one, its value the element of the value the
-- actual gives (x"F0F0": g(11) = '0', g(12) = '1'), for a STD_LOGIC_VECTOR
-- and a BIT_VECTOR generic alike.
-- Verified on Vivado xsim 2025.2.1 (gl0, gl1, gb0 elaborated, no other).
library ieee;
use ieee.std_logic_1164.all;
entity vgcge_cell is
  generic (
    g : std_logic_vector(15 downto 0) := x"0000";
    h : bit_vector(15 downto 0) := x"0000");
  port (count : out natural);
end entity;

architecture a of vgcge_cell is
  signal c0, c1, c2, c3 : natural := 0;
begin
  gl0 : if g(11) = '0' generate
    c0 <= 1;
  end generate;
  gl1 : if g(12) = '1' generate
    c1 <= 10;
  end generate;
  gb0 : if h(11) = '0' generate
    c2 <= 100;
  end generate;
  gb1 : if h(11) = '1' generate
    c3 <= 1000;
  end generate;
  count <= c0 + c1 + c2 + c3;
end architecture;

library ieee;
use ieee.std_logic_1164.all;
entity vhdl_generate_condition_generic_element_20261126 is
end entity;

architecture sim of vhdl_generate_condition_generic_element_20261126 is
  signal count : natural;
begin
  u : entity work.vgcge_cell
    generic map (g => x"F0F0", h => x"F0F0")
    port map (count => count);

  check : process
  begin
    wait for 1 ns;
    assert count = 111
      report "FAIL: count = " & integer'image(count) severity failure;
    report "PASS";
    wait;
  end process;
end architecture;
