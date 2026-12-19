-- SPDX-License-Identifier: Apache-2.0
-- A clock, a counter, a transport-delayed copy and a process that waits on
-- them with conditions and timeouts (IEEE 1076-2008 10.2, 14.7.5): each
-- time step's update phase and delta cycles, 'LAST_EVENT across time steps,
-- NOW in a report and through TEXTIO, and STD.ENV.FINISH in the middle of
-- the run (16.5.2) are as the interpreter (and nvc 1.23.1) give them while
-- the kernel runs the time steps itself (StaticKernel::activate_vhdl_warp).
library ieee;
use ieee.std_logic_1164.all;
use ieee.numeric_std.all;
use std.textio.all;

entity top is
end entity;

architecture a of top is
  signal clk : std_logic := '0';
  signal n : unsigned(15 downto 0) := (others => '0');
  signal q, late_q : std_logic := '0';
begin
  clk <= not clk after 5 ns;
  count : process (clk)
  begin
    if rising_edge(clk) then
      n <= n + 1;
      q <= not q;
    end if;
  end process;
  late_q <= transport q after 3 ns;

  watch : process
    variable l : line;
  begin
    wait until n = 100;
    report "warp n100 " & time'image(now) & " clk_last "
      & time'image(clk'last_event) & " q_last " & time'image(q'last_event);
    wait until late_q'event;
    report "warp late " & time'image(now) & " " & std_logic'image(late_q)
      & " q_last " & time'image(q'last_event);
    wait for 1234 ps;
    write(l, now);
    report "warp textio " & l.all;
    deallocate(l);
    wait on n for 1 us;
    report "warp wake " & time'image(now) & " n " & integer'image(to_integer(n));
    wait on late_q for 2 ns;
    report "warp timeout " & time'image(now) & " n " & integer'image(to_integer(n));
    wait until n = 2000;
    report "warp finish " & time'image(now);
    std.env.finish;
    report "warp after finish";
    wait;
  end process;
end architecture;
