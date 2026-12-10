-- SPDX-License-Identifier: Apache-2.0
-- Weak values ('H', 'L', 'W', '-') of a constant assigned with a delay to a
-- resolved signal (IEEE 1076-2019 10.5.2.2, 14.7.3.2): the projected
-- transaction carries the nine values into the resolution.
library ieee;
use ieee.std_logic_1164.all;
entity top is end entity;
architecture a of top is
  signal l3 : std_logic_vector(7 downto 0);
  signal t : std_logic_vector(3 downto 0);
  signal s : std_logic;
begin
  d1 : l3 <= "ZZZZ1111" after 1 ns;
  d2 : l3 <= "1H0ZZZZZ" after 1 ns;
  e1 : t <= transport "LHWZ" after 2 ns;
  e2 : t <= "ZZZZ";
  f1 : s <= 'L' after 1 ns, 'H' after 2 ns;
  check : process
  begin
    wait for 3 ns;
    report "weak l3=" & to_string(l3);
    report "weak t=" & to_string(t);
    report "weak s=" & to_string(s);
    wait;
  end process;
end architecture;
