-- SPDX-License-Identifier: Apache-2.0
-- VHPI over instances whose processes share one body (REPLAN R5 S6): each
-- instance's process statements are its own objects with its own full names
-- (IEEE 1076-2019 19.4.2, 19.6), and a value read or a value change callback
-- through one instance's signal names that instance's signal only (19.7,
-- 21.3). g(i) instances share every body (equal generics); h(i) instances
-- differ only in the value of K, which the bodies read as a value.
-- acc of an instance with d = i + 1 after three rising edges is 3 * (i + 1 + K):
-- g(i): 6, 9, 12, 15; h(i), K = i: 3, 9, 15, 21.
library ieee;
use ieee.std_logic_1164.all;
use ieee.numeric_std.all;

entity sb_leaf is
  generic (K : natural := 1);
  port (clk : in std_logic; d : in unsigned(7 downto 0); q : out unsigned(7 downto 0));
end entity;

architecture rtl of sb_leaf is
  signal acc : unsigned(7 downto 0) := (others => '0');
  signal events : natural := 0;
begin
  step : process (clk)
  begin
    if rising_edge(clk) then
      acc <= acc + d + to_unsigned(K, 8);
    end if;
  end process;

  count : process (acc)
  begin
    if acc'event then
      events <= events + 1;
    end if;
  end process;

  drive : process (acc)
  begin
    q <= acc;
  end process;
end architecture;

library ieee;
use ieee.std_logic_1164.all;
use ieee.numeric_std.all;

entity top is
end entity;

architecture sim of top is
  type bytes is array (0 to 3) of unsigned(7 downto 0);
  signal clk : std_logic := '0';
  signal d : bytes := (x"01", x"02", x"03", x"04");
  signal qg, qh : bytes;
begin
  g : for i in 0 to 3 generate
    u : entity work.sb_leaf generic map (K => 1) port map (clk => clk, d => d(i), q => qg(i));
  end generate;

  h : for i in 0 to 3 generate
    u : entity work.sb_leaf generic map (K => i) port map (clk => clk, d => d(i), q => qh(i));
  end generate;

  stimulus : process
  begin
    for n in 1 to 3 loop
      wait for 5 ns;
      clk <= '1';
      wait for 5 ns;
      clk <= '0';
    end loop;
    wait;
  end process;
end architecture;
