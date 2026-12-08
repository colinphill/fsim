-- fsim: top=bf_r5_vhdl_kernel_body_copies_20261208(sim) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2019 16.2.4, 8.7, 14.7.5: instances of one entity whose processes
-- read their own signals' 'EVENT and 'LAST_VALUE, and one absolute external
-- name (instance 0's own signal, read by every instance), keep each
-- instance's values (the kernel compiles a shared body once and gives each
-- instance a copy bound to its own signals: REPLAN R5 E4). Expected values
-- from Vivado xsim 2025.2.1.
library ieee;
use ieee.std_logic_1164.all;
use ieee.numeric_std.all;

entity kbc_leaf is
  generic (K : natural := 1);
  port (clk : in std_logic; d : in unsigned(7 downto 0); q : out unsigned(7 downto 0));
end entity;

architecture rtl of kbc_leaf is
  signal acc : unsigned(7 downto 0) := (others => '0');
  signal prev : unsigned(7 downto 0) := (others => '0');
  signal events : natural := 0;
  signal peer : unsigned(7 downto 0) := (others => '0');
begin
  process (clk)
  begin
    if rising_edge(clk) then
      acc <= acc + d + to_unsigned(K, 8);
    end if;
  end process;

  process (acc)
  begin
    if acc'event then
      prev <= acc'last_value;
      events <= events + 1;
    end if;
  end process;

  process (clk)
    alias first_acc is << signal .bf_r5_vhdl_kernel_body_copies_20261208.g(0).u.acc : unsigned(7 downto 0) >>;
  begin
    if rising_edge(clk) then
      peer <= first_acc;
    end if;
  end process;

  q <= acc xor prev xor peer;
end architecture;

library ieee;
use ieee.std_logic_1164.all;
use ieee.numeric_std.all;

entity bf_r5_vhdl_kernel_body_copies_20261208 is
end entity;

architecture sim of bf_r5_vhdl_kernel_body_copies_20261208 is
  type bytes is array (0 to 3) of unsigned(7 downto 0);
  signal clk : std_logic := '0';
  signal d : bytes := (x"01", x"02", x"03", x"04");
  signal q : bytes;
begin
  g : for i in 0 to 3 generate
    u : entity work.kbc_leaf generic map (K => 1) port map (clk => clk, d => d(i), q => q(i));
  end generate;

  process
    alias acc0 is << signal .bf_r5_vhdl_kernel_body_copies_20261208.g(0).u.acc : unsigned(7 downto 0) >>;
    alias acc3 is << signal .bf_r5_vhdl_kernel_body_copies_20261208.g(3).u.acc : unsigned(7 downto 0) >>;
    alias prev3 is << signal .bf_r5_vhdl_kernel_body_copies_20261208.g(3).u.prev : unsigned(7 downto 0) >>;
    alias peer3 is << signal .bf_r5_vhdl_kernel_body_copies_20261208.g(3).u.peer : unsigned(7 downto 0) >>;
    alias events2 is << signal .bf_r5_vhdl_kernel_body_copies_20261208.g(2).u.events : natural >>;
  begin
    for n in 1 to 3 loop
      wait for 5 ns;
      clk <= '1';
      wait for 5 ns;
      clk <= '0';
    end loop;
    wait for 1 ns;
    report "acc0=" & integer'image(to_integer(acc0)) & " acc3=" & integer'image(to_integer(acc3))
      & " prev3=" & integer'image(to_integer(prev3)) & " peer3=" & integer'image(to_integer(peer3))
      & " events2=" & integer'image(events2) & " q1=" & integer'image(to_integer(q(1)));
    if acc0 = 6 and acc3 = 15 and prev3 = 10 and peer3 = 4 and events2 = 3 then
      report "PASS";
    else
      report "FAIL" severity error;
    end if;
    wait;
  end process;
end architecture;
