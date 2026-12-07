-- SPDX-License-Identifier: Apache-2.0
--
-- Waits in procedures on signal formals bound to record elements (IEEE
-- 1076-2008 10.2, 6.5.7.1): await_high's `wait until s = '1'` is sensitive to
-- b.rdy only (the b.cs event at 3 ns does not resume it), and c.rdy, already
-- '1', never has another event; await_high is one contextual program for both
-- calls (REPLAN R3, the wait on the slot); await_edge (rising_edge: 'EVENT,
-- 'LAST_VALUE) and await_on are programs too. Reports verified on nvc 1.23.1.
library ieee;
use ieee.std_logic_1164.all;
package wp is
  type bus_t is record
    cs  : std_logic;
    rdy : std_logic;
  end record;
  procedure await_high(signal s : in std_logic; variable t : out time);
  procedure await_edge(signal s : in std_logic; variable t : out time);
  procedure await_on(signal s : in std_logic; variable t : out time);
end package;
package body wp is
  procedure await_high(signal s : in std_logic; variable t : out time) is
  begin
    wait until s = '1';
    t := now;
  end procedure;
  procedure await_edge(signal s : in std_logic; variable t : out time) is
  begin
    wait until rising_edge(s);
    t := now;
  end procedure;
  procedure await_on(signal s : in std_logic; variable t : out time) is
  begin
    wait on s;
    t := now;
  end procedure;
end package body;
library ieee;
use ieee.std_logic_1164.all;
use work.wp.all;
entity tb is end entity;
architecture a of tb is
  signal b : bus_t := ('0', '1');
  signal c : bus_t := ('0', '0');
  signal clk : std_logic := '0';
begin
  clk <= not clk after 5 ns when now < 60 ns;
  stim : process
  begin
    wait for 3 ns;  b.cs <= '1';   -- other field of b: must not wake rdy waits
    wait for 4 ns;  c.rdy <= '1';  -- 7 ns
    wait for 4 ns;  b.rdy <= '0';  -- 11 ns
    wait for 4 ns;  b.rdy <= '1';  -- 15 ns
    wait;
  end process;
  p1 : process
    variable t : time;
  begin
    await_high(b.rdy, t); report "ctx h1=" & integer'image(t / 1 ns);
    await_high(c.rdy, t); report "ctx h2=" & integer'image(t / 1 ns);
    await_on(b.rdy, t);   report "ctx o1=" & integer'image(t / 1 ns);
    wait;
  end process;
  p2 : process
    variable t : time;
  begin
    await_edge(clk, t); report "ctx e1=" & integer'image(t / 1 ns);
    await_edge(clk, t); report "ctx e2=" & integer'image(t / 1 ns);
    await_on(b.rdy, t); report "ctx o2=" & integer'image(t / 1 ns);
    wait;
  end process;
end architecture;
