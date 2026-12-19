-- fsim: top=bf_vhdl_std_ulogic_generic_bound_two_levels(sim) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- A STD_ULOGIC generic passed down two levels of instances is static (IEEE
-- 1076-2008 9.4.2): an out formal ranged by it starts at its value (6.4.2.3,
-- 14.6 b) 5)), for every value.
library ieee;
use ieee.std_logic_1164.all;

entity bf_vhdl_std_ulogic_generic_bound_two_levels_leaf is
  generic (g : std_ulogic);
  port (o : out std_ulogic);
end entity;

architecture sim of bf_vhdl_std_ulogic_generic_bound_two_levels_leaf is
begin
  process
    procedure np(x : out std_ulogic range g to '-') is
    begin
    end procedure;
    variable v : std_ulogic := 'U';
  begin
    np(v);
    o <= v;
    wait;
  end process;
end architecture;

library ieee;
use ieee.std_logic_1164.all;

entity bf_vhdl_std_ulogic_generic_bound_two_levels_mid is
  generic (g : std_ulogic);
  port (o : out std_ulogic);
end entity;

architecture sim of bf_vhdl_std_ulogic_generic_bound_two_levels_mid is
begin
  leaf : entity work.bf_vhdl_std_ulogic_generic_bound_two_levels_leaf
    generic map (g => g) port map (o => o);
end architecture;

library ieee;
use ieee.std_logic_1164.all;

entity bf_vhdl_std_ulogic_generic_bound_two_levels is
end entity;

architecture sim of bf_vhdl_std_ulogic_generic_bound_two_levels is
  signal s0, s1, sw : std_ulogic;
begin
  m0 : entity work.bf_vhdl_std_ulogic_generic_bound_two_levels_mid generic map (g => '0') port map (o => s0);
  m1 : entity work.bf_vhdl_std_ulogic_generic_bound_two_levels_mid generic map (g => '1') port map (o => s1);
  mw : entity work.bf_vhdl_std_ulogic_generic_bound_two_levels_mid generic map (g => 'W') port map (o => sw);
  process
  begin
    wait for 1 ns;
    assert s0 = '0' and s1 = '1' and sw = 'W'
      report "values: " & std_ulogic'image(s0) & std_ulogic'image(s1) & std_ulogic'image(sw)
      severity failure;
    report "PASS";
    wait;
  end process;
end architecture;
