-- SPDX-License-Identifier: Apache-2.0
--
-- Explicit `wait on s` in procedures whose signal formal is bound to a record
-- element (IEEE 1076-2008 10.2, 6.5.7.1): only an event on that element
-- resumes it (not the b.cs / c.cs events at 3 ns, F-BF-WAIT-ON-FORMAL-PART);
-- await_rise tests s'EVENT and s'LAST_VALUE, since reads s'LAST_EVENT; each
-- procedure is one contextual program for both records (REPLAN R3).
-- Reports verified on nvc 1.23.1 and Vivado xsim 2025.2.1.
library ieee;
use ieee.std_logic_1164.all;
package wo is
  type bus_t is record
    cs  : std_logic;
    rdy : std_logic;
  end record;
  procedure await_on(signal s : in std_logic; variable t : out time);
  procedure await_rise(signal s : in std_logic; variable t : out time);
  procedure since(signal s : in std_logic; variable t : out time);
end package;
package body wo is
  procedure await_on(signal s : in std_logic; variable t : out time) is
  begin
    wait on s;
    t := now;
  end procedure;
  procedure await_rise(signal s : in std_logic; variable t : out time) is
  begin
    loop
      wait on s;
      exit when s'event and s = '1' and s'last_value = '0';
    end loop;
    t := now;
  end procedure;
  procedure since(signal s : in std_logic; variable t : out time) is
  begin
    t := s'last_event;
  end procedure;
end package body;
library ieee;
use ieee.std_logic_1164.all;
use work.wo.all;
entity tb is end entity;
architecture a of tb is
  signal b : bus_t := ('0', '1');
  signal c : bus_t := ('0', '1');
begin
  stim : process
  begin
    wait for 3 ns;  b.cs <= '1'; c.cs <= '1';
    wait for 4 ns;  b.rdy <= '0'; c.rdy <= '0';  -- 7 ns
    wait for 4 ns;  b.rdy <= '1'; c.rdy <= 'H';  -- 11 ns
    wait for 4 ns;  c.rdy <= '1';                -- 15 ns
    wait;
  end process;
  p1 : process
    variable t : time;
  begin
    await_on(b.rdy, t); report "ctx o1=" & integer'image(t / 1 ns);
    await_rise(b.rdy, t); report "ctx r1=" & integer'image(t / 1 ns);
    since(b.rdy, t); report "ctx s1=" & integer'image(t / 1 ns);
    wait;
  end process;
  p2 : process
    variable t : time;
  begin
    await_on(c.rdy, t); report "ctx o2=" & integer'image(t / 1 ns);
    await_rise(c.rdy, t); report "ctx r2=" & integer'image(t / 1 ns);
    wait for 1 ns;
    since(c.rdy, t); report "ctx s2=" & integer'image(t / 1 ns);
    wait;
  end process;
end architecture;
