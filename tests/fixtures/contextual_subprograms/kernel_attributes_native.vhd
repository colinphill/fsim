-- SPDX-License-Identifier: Apache-2.0
--
-- A contextual program reading 'LAST_VALUE, 'EVENT and 'LAST_EVENT of its
-- signal formal, called 720120 times with three actuals (REPLAN R3 step 4b):
-- elaborated ahead of time, its native unit reads each activation's
-- histories from its bindings. Reports verified on nvc 1.23.1.
library ieee;
use ieee.std_logic_1164.all;
package kah is
  function score(signal s : in std_logic_vector) return natural;
end package;
package body kah is
  function score(signal s : in std_logic_vector) return natural is
    variable n : natural := 0;
    constant lv : std_logic_vector(s'range) := s'last_value;
  begin
    for i in lv'range loop
      if lv(i) = '1' then n := n + 1; end if;
    end loop;
    if s'event then n := n + 100; end if;
    if s'last_event < 7 ns then n := n + 1000; end if;
    return n;
  end function;
end package body;
library ieee;
use ieee.std_logic_1164.all;
use work.kah.all;
entity tb is end entity;
architecture a of tb is
  signal a : std_logic_vector(15 downto 0) := x"00F1";
  signal b : std_logic_vector(15 downto 0) := x"FFFE";
  signal c : std_logic_vector(15 downto 0) := x"8001";
  signal clk : std_logic := '0';
begin
  clk <= not clk after 5 ns when now < 20 us else clk;
  stim : process (clk)
  begin
    if rising_edge(clk) then
      a <= a(14 downto 0) & a(15);
      b <= b(0) & b(15 downto 1);
      if now < 10 us then c <= c xor x"0101"; end if;
    end if;
  end process;
  p1 : process (a, b, c, clk)
    variable sa, sb, sc : natural := 0;
  begin
    for i in 1 to 40 loop
      sa := sa + score(a);
      sb := sb + score(b);
      sc := sc + score(c);
    end loop;
    if now > 19990 ns and clk = '1' then
      report "ctx sa=" & integer'image(sa);
      report "ctx sb=" & integer'image(sb);
      report "ctx sc=" & integer'image(sc);
    end if;
  end process;
end architecture;
