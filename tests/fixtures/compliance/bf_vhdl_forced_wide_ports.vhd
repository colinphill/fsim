-- fsim: top=bf_vhdl_forced_wide_ports std=2008
-- SPDX-License-Identifier: Apache-2.0
-- Output ports of 64, 128 and 256 bits that drive elements of an inout record, two
-- of them forced and released through external names (IEEE 1076-2008 8.7, 10.5.2,
-- 14.7.3): the actual takes the port's whole driving value.
library ieee;
use ieee.std_logic_1164.all;
use ieee.numeric_std.all;
package bf_vhdl_forced_wide_ports_pkg is
  type bus_t is record
    d : std_logic_vector; k : std_logic_vector; v : std_logic;
  end record;
end;
library ieee;
use ieee.std_logic_1164.all;
entity bf_vhdl_forced_wide_ports_dut is
  generic (w : positive);
  port (clk : in std_logic; d : out std_logic_vector(w - 1 downto 0);
    k : out std_logic_vector(w / 8 - 1 downto 0); v : out std_logic);
end;
architecture a of bf_vhdl_forced_wide_ports_dut is
begin
  d <= (others => clk);
  k <= (others => not clk);
  v <= clk;
end;
library ieee;
use ieee.std_logic_1164.all;
use work.bf_vhdl_forced_wide_ports_pkg.all;
entity bf_vhdl_forced_wide_ports_th is
  generic (w : positive);
  port (clk : in std_logic; b : inout bus_t(d(w - 1 downto 0), k(w / 8 - 1 downto 0)));
end;
architecture a of bf_vhdl_forced_wide_ports_th is
begin
  i : entity work.bf_vhdl_forced_wide_ports_dut generic map (w) port map (clk, b.d, b.k, b.v);
end;
library ieee;
use ieee.std_logic_1164.all;
use work.bf_vhdl_forced_wide_ports_pkg.all;
entity bf_vhdl_forced_wide_ports is end;
architecture t of bf_vhdl_forced_wide_ports is
  signal clk : std_logic := '0';
  signal force_d : std_logic := '0';
  signal b1 : bus_t(d(127 downto 0), k(15 downto 0));
  signal b2 : bus_t(d(63 downto 0), k(7 downto 0));
  signal b3 : bus_t(d(255 downto 0), k(31 downto 0));
begin
  u1 : entity work.bf_vhdl_forced_wide_ports_th generic map (128) port map (clk, b1);
  u2 : entity work.bf_vhdl_forced_wide_ports_th generic map (64) port map (clk, b2);
  u3 : entity work.bf_vhdl_forced_wide_ports_th generic map (256) port map (clk, b3);
  b1.d <= (others => 'Z');
  b1.k <= (others => 'Z');
  b1.v <= 'Z';
  b3.d <= (others => 'Z');
  process (force_d)
    alias d1 is << signal .bf_vhdl_forced_wide_ports.u1.i.d : std_logic_vector(127 downto 0) >>;
    alias d3 is << signal .bf_vhdl_forced_wide_ports.u3.i.d : std_logic_vector(255 downto 0) >>;
  begin
    if force_d = '1' then
      d1 <= force out not d1;
      d3 <= force out not d3;
    elsif falling_edge(force_d) then
      d1 <= release out;
      d3 <= release out;
    end if;
  end process;
  process
    constant ones : std_logic_vector(255 downto 0) := (others => '1');
    constant zeros : std_logic_vector(255 downto 0) := (others => '0');
  begin
    for i in 1 to 3 loop
      wait for 1 ns;
      assert b1.d = zeros(127 downto 0) and b1.k = ones(15 downto 0) and b1.v = '0' report "b1 low" severity error;
      assert b2.d = zeros(63 downto 0) and b2.k = ones(7 downto 0) and b2.v = '0' report "b2 low" severity error;
      assert b3.d = zeros and b3.k = ones(31 downto 0) and b3.v = '0' report "b3 low" severity error;
      clk <= '1';
      wait for 1 ns;
      assert b1.d = ones(127 downto 0) and b1.k = zeros(15 downto 0) and b1.v = '1' report "b1 high" severity error;
      assert b2.d = ones(63 downto 0) and b2.k = zeros(7 downto 0) and b2.v = '1' report "b2 high" severity error;
      assert b3.d = ones and b3.k = zeros(31 downto 0) and b3.v = '1' report "b3 high" severity error;
      clk <= '0';
    end loop;
    wait for 1 ns;
    force_d <= '1';
    wait for 1 ns;
    assert b1.d = ones(127 downto 0) and b1.k = ones(15 downto 0) report "b1 forced" severity error;
    assert b3.d = ones report "b3 forced" severity error;
    force_d <= '0';
    wait for 1 ns;
    assert b1.d = zeros(127 downto 0) and b1.v = '0' report "b1 released" severity error;
    assert b3.d = zeros report "b3 released" severity error;
    report "PASS";
    wait;
  end process;
end;
