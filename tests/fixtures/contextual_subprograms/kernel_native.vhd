-- SPDX-License-Identifier: Apache-2.0
--
-- A contextual program called 300000 times with three actuals (REPLAN R3
-- step 4a-2): elaborated ahead of time, its native unit runs every
-- activation with the actual's location in its first bindings
-- (install_native_binding). Reports verified on nvc 1.23.1.
library ieee;
use ieee.std_logic_1164.all;
package kh is
  function ones(signal s : in std_logic_vector) return natural;
end package;
package body kh is
  function ones(signal s : in std_logic_vector) return natural is
    variable n : natural := 0;
  begin
    for i in s'range loop
      if s(i) = '1' or s(i) = 'H' then n := n + 1; end if;
    end loop;
    return n;
  end function;
end package body;
library ieee;
use ieee.std_logic_1164.all;
use work.kh.all;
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
      c <= c xor x"0101";
    end if;
  end process;
  p1 : process (clk)
    variable sa, sb, sc : natural := 0;
  begin
    if falling_edge(clk) then
      for i in 1 to 50 loop
        sa := sa + ones(a);
        sb := sb + ones(b);
        sc := sc + ones(c);
      end loop;
      if now > 19990 ns then
        report "ctx sa=" & integer'image(sa);
        report "ctx sb=" & integer'image(sb);
        report "ctx sc=" & integer'image(sc);
      end if;
    end if;
  end process;
end architecture;
