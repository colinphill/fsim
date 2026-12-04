-- SPDX-License-Identifier: Apache-2.0
--
-- The two-bit register vbit. Its setup limits are d(1) 2 ns, d(0) 1 ns;
-- vbit_30.sdf sets d[1] to 4 ns and leaves d(0) at its default.
--   d becomes "11" at 17 ns and clk rises at 20 ns: 3 ns of setup on both
--   bits, a violation only where the limit is 4 ns (d(1) with the SDF).
--   d becomes "00" at 38.5 ns and clk rises at 40 ns: 1.5 ns of setup, a
--   violation of d(1) (2 ns, or 4 ns with the SDF), none of d(0) (1 ns).
-- Without SDF, nvc 1.23.1 and xsim 2025.2.1 report bit 1 at 40 ns only.
-- With vbit_30.sdf xsim also annotates d(0) with 4 ns; 1076.4-2000
-- 5.2.7.3.3.1 maps the SDF index c = 1 to the one generic element
-- x = g2 + abs(c - j2) = 1, so d(0) keeps 1 ns.
library ieee;
use ieee.std_logic_1164.all;

entity tb_vbit is end entity;

architecture t of tb_vbit is
  component vbit
    port (d : in std_logic_vector(1 downto 0); clk : in std_logic);
  end component;
  signal d : std_logic_vector(1 downto 0) := "00";
  signal clk : std_logic := '0';
begin
  u : vbit port map (d, clk);

  stim : process
  begin
    wait for 17 ns;
    d <= "11";        -- 17
    wait for 3 ns;
    clk <= '1';       -- 20: setup 3 ns
    wait for 10 ns;
    clk <= '0';       -- 30
    wait for 8.5 ns;
    d <= "00";        -- 38.5
    wait for 1.5 ns;
    clk <= '1';       -- 40: setup 1.5 ns
    wait;
  end process;
end architecture;
