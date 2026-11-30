-- fsim: top=m43_generate_std_ulogic_literal_values(sim) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2019 9.3.2, 9.3.3.3, 9.2.3, 16.7: the elements of a string
-- literal or positional aggregate of an array of STD_ULOGIC are any of its
-- nine literals, and the predefined "=" of two such arrays compares them
-- element by element ('H' = 'H', 'X' = 'X'). A generic of
-- STD_LOGIC_VECTOR takes such an actual's elements, so its elements and
-- its comparison with a literal or an aggregate select if-generate
-- branches; a process reads the same values.
-- Values from the LRM, confirmed on Vivado xsim 2025.2.1, except one: xsim
-- elaborates `if g /= "0110" generate` with g = "0H10" as FALSE (reading
-- 'H' as '1') while its own process reads g /= "0110" as TRUE; 'H' and '1'
-- are distinct STD_ULOGIC values (16.7), so the branch is taken (u4).
library ieee;
use ieee.std_logic_1164.all;

entity m43_generate_std_ulogic_literal_values_cell is
  generic (g : std_logic_vector(3 downto 0);
           e_eq : boolean;
           e_h : boolean);
end entity;

architecture sim of m43_generate_std_ulogic_literal_values_cell is
  signal h_lit, h_agg, h_elem, h_ne : boolean := false;
begin
  g_lit : if g = "0HX0" generate
    h_lit <= true;
  end generate;
  g_agg : if g = ('0', 'H', 'X', '0') generate
    h_agg <= true;
  end generate;
  g_elem : if g(2) = 'H' and g(1) = 'X' generate
    h_elem <= true;
  end generate;
  g_ne : if g /= "0110" generate
    h_ne <= true;
  end generate;
  process
  begin
    wait for 1 ns;
    assert h_lit = e_eq and h_agg = e_eq and h_elem = e_h
      and h_ne = (g /= "0110") and (g = "0HX0") = e_eq
      and (g(2) = 'H' and g(1) = 'X') = e_h
      report "FAIL cell " & to_string(g) & " h=" & boolean'image(h_lit)
        & boolean'image(h_agg) & boolean'image(h_elem)
        & boolean'image(h_ne)
      severity failure;
    wait;
  end process;
end architecture;

library ieee;
use ieee.std_logic_1164.all;

entity m43_generate_std_ulogic_literal_values is
end entity;

architecture sim of m43_generate_std_ulogic_literal_values is
  constant k : std_logic_vector(0 to 3) := ('0', '1', '1', '0');
  signal t1, t2 : boolean := false;
begin
  g1 : if k = ('0', '1', '1', '0') generate
    t1 <= true;
  end generate;
  g2 : if k = "0110" and k(1) = '1' and k(3) = '0' generate
    t2 <= true;
  end generate;
  u1 : entity work.m43_generate_std_ulogic_literal_values_cell
    generic map (g => "0HX0", e_eq => true, e_h => true);
  u2 : entity work.m43_generate_std_ulogic_literal_values_cell
    generic map (g => ('0', 'H', 'X', '0'), e_eq => true, e_h => true);
  u3 : entity work.m43_generate_std_ulogic_literal_values_cell
    generic map (g => "0110", e_eq => false, e_h => false);
  u4 : entity work.m43_generate_std_ulogic_literal_values_cell
    generic map (g => ('0', 'H', '1', '0'), e_eq => false, e_h => false);
  process
  begin
    wait for 2 ns;
    assert t1 and t2
      report "FAIL top " & boolean'image(t1) & boolean'image(t2)
      severity failure;
    report "PASS";
    wait;
  end process;
end architecture;
