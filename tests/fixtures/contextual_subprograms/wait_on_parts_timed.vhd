-- SPDX-License-Identifier: Apache-2.0
--
-- Explicit sensitivity to parts with a condition or a timeout (IEEE
-- 1076-2008 10.2): events on other parts neither evaluate the condition nor
-- end the wait; the timeout keeps its deadline across rewaits
-- (F-BF-WAIT-ON-FORMAL-PART). Reports verified on nvc 1.23.1 and Vivado xsim
-- 2025.2.1.
library ieee;
use ieee.std_logic_1164.all;
package tw is
  type bus_t is record
    cs  : std_logic;
    rdy : std_logic;
  end record;
  procedure on_until(signal s : in std_logic; variable t : out time);
  procedure on_for(signal s : in std_logic; constant d : time; variable t : out time);
end package;
package body tw is
  procedure on_until(signal s : in std_logic; variable t : out time) is
  begin
    wait on s until s = '1';
    t := now;
  end procedure;
  procedure on_for(signal s : in std_logic; constant d : time; variable t : out time) is
  begin
    wait on s for d;
    t := now;
  end procedure;
end package body;
library ieee;
use ieee.std_logic_1164.all;
use work.tw.all;
entity tb is end entity;
architecture a of tb is
  signal b : bus_t := ('0', '1');
  signal v : std_logic_vector(1 downto 0) := "01";
begin
  stim : process
  begin
    wait for 3 ns;  b.cs <= '1'; v(1) <= '1';
    wait for 4 ns;  b.rdy <= '0'; v(0) <= '0';  -- 7 ns
    wait for 2 ns;  b.cs <= '0'; v(1) <= '0';   -- 9 ns
    wait for 2 ns;  b.rdy <= '1'; v(0) <= '1';  -- 11 ns
    wait for 2 ns;  b.cs <= '1';                -- 13 ns
    wait;
  end process;
  p1 : process
    variable t : time;
  begin
    on_until(b.rdy, t); report "ctx u1=" & integer'image(t / 1 ns);
    on_for(b.rdy, 20 ns, t); report "ctx f1=" & integer'image(t / 1 ns);
    wait;
  end process;
  p2 : process
    variable t : time;
  begin
    on_for(b.rdy, 5 ns, t); report "ctx f2=" & integer'image(t / 1 ns);
    wait on v(0) until v(0) = '1' for 30 ns; report "ctx d2=" & integer'image(now / 1 ns);
    wait on v(0) for 30 ns; report "ctx g2=" & integer'image(now / 1 ns);
    wait;
  end process;
end architecture;
