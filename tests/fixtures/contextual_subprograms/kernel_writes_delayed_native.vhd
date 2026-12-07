-- SPDX-License-Identifier: Apache-2.0
--
-- Delayed driving procedures called 300000 times (REPLAN R3 step 4d-2):
-- elaborated ahead of time, the process's program members run natively and
-- edit the invoking process's projected output waveform of the bound actual
-- (transport, inertial with a delay, and a dynamic-index element), and the
-- process's own zero-delay assignment of the same actual edits that
-- waveform too (IEEE 1076-2008 10.5.2.2). Reports verified on nvc 1.23.1
-- and Vivado xsim 2025.2.1.
library ieee;
use ieee.std_logic_1164.all;
package kwd is
  procedure tstep(signal s : out integer; v : integer);
  procedure istep(signal s : out integer; v : integer);
  procedure setb(signal s : out std_logic_vector; i : natural; b : std_logic);
end package;
package body kwd is
  procedure tstep(signal s : out integer; v : integer) is
  begin
    s <= transport v + 1 after 2 ns;
  end procedure;
  procedure istep(signal s : out integer; v : integer) is
  begin
    s <= v after 1 ns;
  end procedure;
  procedure setb(signal s : out std_logic_vector; i : natural; b : std_logic) is
  begin
    s(i) <= b after 3 ns;
  end procedure;
end package body;
library ieee;
use ieee.std_logic_1164.all;
use work.kwd.all;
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
        tstep(x, i + x);
        istep(y, 2 * i + y);
        setb(v, i mod 16, a(i mod 16) xor v(15 - i mod 16));
      end loop;
      if a(0) = '1' then
        -- Deletes the pending transactions of istep (10.5.2.2 b).
        y <= y - 1;
      end if;
      a <= a(14 downto 0) & a(15);
    end if;
  end process;
  chk : process (clk)
    variable sx, sy, sv : natural := 0;
  begin
    if rising_edge(clk) then
      sx := (sx + x) mod 1000000007;
      sy := (sy + y) mod 1000000007;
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
