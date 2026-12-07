-- SPDX-License-Identifier: Apache-2.0
--
-- Driving procedures called 300000 times (REPLAN R3 step 4d): elaborated
-- ahead of time, the process's program members run natively and store to
-- the bound actual (an integer and a resolved vector, the representative).
-- Reports verified on nvc 1.23.1 and Vivado xsim 2025.2.1.
library ieee;
use ieee.std_logic_1164.all;
package kw is
  procedure step(signal s : out integer; v : integer);
  procedure setv(signal s : out std_logic_vector; v : std_logic_vector);
end package;
package body kw is
  procedure step(signal s : out integer; v : integer) is
  begin
    s <= v + 1;
  end procedure;
  procedure setv(signal s : out std_logic_vector; v : std_logic_vector) is
  begin
    s <= v;
  end procedure;
end package body;
library ieee;
use ieee.std_logic_1164.all;
use work.kw.all;
entity tb is end entity;
architecture a of tb is
  signal a : std_logic_vector(15 downto 0) := x"00F1";
  signal v : std_logic_vector(15 downto 0) := x"0000";
  signal x, y : integer := 0;
  signal clk : std_logic := '0';
begin
  clk <= not clk after 5 ns when now < 20 us else clk;
  p1 : process (clk)
  begin
    if falling_edge(clk) then
      for i in 1 to 50 loop
        step(x, i + x);
        step(y, 2 * i);
        setv(v, a xor v);
      end loop;
      a <= a(14 downto 0) & a(15);
    end if;
  end process;
  chk : process (clk)
    variable sx, sy, sv : natural := 0;
  begin
    if rising_edge(clk) then
      sx := (sx + x) mod 1000000007;
      sy := sy + y;
      for i in v'range loop
        if v(i) = '1' then sv := sv + 1; end if;
      end loop;
      if now > 19990 ns then
        report "ctx sx=" & integer'image(sx);
        report "ctx sy=" & integer'image(sy);
        report "ctx sv=" & integer'image(sv);
      end if;
    end if;
  end process;
end architecture;
