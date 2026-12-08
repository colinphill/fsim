-- fsim-expect: FSIM-ELAB-BIND-020 top=bf_r5_equal_instances_second_port_width std=2008 only
-- fsim-expect-text: bf_r5_equal_instances_second_port_width.vhd:29:15: error[FSIM-ELAB-BIND-020]: width mismatch on 'bf_r5_equal_instances_second_port_width.u1.d'
-- SPDX-License-Identifier: Apache-2.0
-- Two instances of one entity with equal generic actuals written in
-- different associations share their specialization's resolutions (gate BF
-- R5 S1); only the second port map is erroneous (IEEE 1076-2008 6.5.6.3,
-- 14.3.5: a port and its actual have matching elements), and the error
-- names that instance and its own association, never the first's.
library ieee; use ieee.std_logic_1164.all; use ieee.numeric_std.all;
entity bf_r5_equal_instances_second_port_width_leaf is
  generic (W : positive := 8);
  port (d : in unsigned(W-1 downto 0); q : out unsigned(W-1 downto 0));
end entity;
architecture rtl of bf_r5_equal_instances_second_port_width_leaf is
begin
  q <= d;
end architecture;
library ieee; use ieee.std_logic_1164.all; use ieee.numeric_std.all;
entity bf_r5_equal_instances_second_port_width is end entity;
architecture tb of bf_r5_equal_instances_second_port_width is
  signal d0, q0, q1 : unsigned(7 downto 0);
  signal d1 : unsigned(3 downto 0);
begin
  u0 : entity work.bf_r5_equal_instances_second_port_width_leaf
    generic map (W => 8)
    port map (d => d0, q => q0);
  u1 : entity work.bf_r5_equal_instances_second_port_width_leaf
    generic map (W => 8)
    port map (d => d1, q => q1);
end architecture;
