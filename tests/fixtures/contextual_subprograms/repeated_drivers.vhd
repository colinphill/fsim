-- SPDX-License-Identifier: Apache-2.0
--
-- A process has one driver of each scalar subelement it writes, however
-- many of its statements, or the procedures it calls, write it (IEEE
-- 1076-2008 14.7.2). p1 writes s, then t, then s again; p3 writes u and w
-- and then calls put on u. With a second driver, the idle one would keep
-- the initial '0' and resolve with '1' to 'X'.
library ieee;
use ieee.std_logic_1164.all;

package drv_pkg is
  procedure put(signal x : out std_logic; v : std_logic);
end package;

package body drv_pkg is
  procedure put(signal x : out std_logic; v : std_logic) is
  begin
    x <= v;
  end procedure;
end package body;

library ieee;
use ieee.std_logic_1164.all;
use work.drv_pkg.all;

entity top is
end entity;

architecture tb of top is
  signal s, t, u, w : std_logic := '0';
begin
  p1 : process
  begin
    s <= '1';
    t <= '1';
    s <= '1';
    wait;
  end process;

  p2 : process
  begin
    s <= 'Z';
    u <= 'Z';
    wait;
  end process;

  p3 : process
  begin
    u <= '1';
    w <= '1';
    put(u, '1');
    wait;
  end process;

  check : process
  begin
    wait for 1 ns;
    report "ctx s=" & integer'image(std_logic'pos(s));
    report "ctx u=" & integer'image(std_logic'pos(u));
    wait;
  end process;
end architecture;
