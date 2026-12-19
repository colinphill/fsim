-- fsim: top=bf_vhdl_std_ulogic_generic_bound_signal(sim) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- A signal of a STD_ULOGIC subtype whose left bound is a generic or a
-- constant starts at that bound's value (IEEE 1076-2008 6.4.2.3, 14.7.3.1),
-- including '0' and '1', which are the positions 2 and 3 of STD_ULOGIC.
library ieee;
use ieee.std_logic_1164.all;

entity bf_vhdl_std_ulogic_generic_bound_signal_leaf is
  generic (g : std_ulogic);
  port (o : out std_ulogic);
end entity;

architecture sim of bf_vhdl_std_ulogic_generic_bound_signal_leaf is
  constant k : std_ulogic := g;
  signal s : std_ulogic range g to '-';
  signal t : std_ulogic range k to '-';
begin
  process
  begin
    assert s = t report "s /= t" severity failure;
    o <= s;
    wait;
  end process;
end architecture;

library ieee;
use ieee.std_logic_1164.all;

entity bf_vhdl_std_ulogic_generic_bound_signal is
end entity;

architecture sim of bf_vhdl_std_ulogic_generic_bound_signal is
  constant c1 : std_ulogic := '1';
  signal s0, s1, sh : std_ulogic;
  signal sk : std_ulogic range c1 to '-';
begin
  l0 : entity work.bf_vhdl_std_ulogic_generic_bound_signal_leaf generic map (g => '0') port map (o => s0);
  l1 : entity work.bf_vhdl_std_ulogic_generic_bound_signal_leaf generic map (g => '1') port map (o => s1);
  lh : entity work.bf_vhdl_std_ulogic_generic_bound_signal_leaf generic map (g => 'H') port map (o => sh);
  process
  begin
    wait for 1 ns;
    assert s0 = '0' and s1 = '1' and sh = 'H' and sk = '1'
      report "values: " & std_ulogic'image(s0) & std_ulogic'image(s1)
        & std_ulogic'image(sh) & std_ulogic'image(sk)
      severity failure;
    report "PASS";
    wait;
  end process;
end architecture;
