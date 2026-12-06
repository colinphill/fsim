-- SPDX-License-Identifier: Apache-2.0
--
-- process (all) is sensitive to the longest static prefixes it reads (IEEE
-- 1076-2008 11.3, 10.2): b.rdy and v(0), not the events on b.cs and v(3) at
-- 3 ns; explicit sensitivity to parts likewise. Reports verified on nvc
-- 1.23.1; Vivado xsim 2025.2.1 agrees except that it does not run p2 at 7 ns
-- on the events on b.rdy and v(0) (no a7, X-BF-01; 11.3 requires it).
library ieee;
use ieee.std_logic_1164.all;
entity tb is end entity;
architecture a of tb is
  type bus_t is record
    cs  : std_logic;
    rdy : std_logic;
  end record;
  signal b : bus_t := ('0', '1');
  signal v : std_logic_vector(3 downto 0) := "0001";
begin
  stim : process
  begin
    wait for 3 ns; b.cs <= '1'; v(3) <= '1';
    wait for 4 ns; b.rdy <= '0'; v(0) <= '0';
    wait;
  end process;
  p1 : process (b.rdy)
  begin
    report "ctx l" & integer'image(now / 1 ns) & "=1";
  end process;
  p2 : process (all)
  begin
    report "ctx a" & integer'image(now / 1 ns) & "=" & std_logic'image(b.rdy)(2 to 2) & std_logic'image(v(0))(2 to 2);
  end process;
  p3 : process
  begin
    wait on b.rdy, v(0);
    report "ctx w" & integer'image(now / 1 ns) & "=1";
  end process;
end architecture;
