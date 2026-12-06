-- SPDX-License-Identifier: Apache-2.0
--
-- The implicit sensitivity of `wait until` on a part of a signal (a record
-- element, an array element) is that part, the longest static prefix (IEEE
-- 1076-2008 10.2): the events on b.cs and v(3) at 3 ns resume neither wait
-- (F-BF-WAIT-UNTIL-PARTS). Reports verified on nvc 1.23.1.
library ieee;
use ieee.std_logic_1164.all;
entity tb is end entity;
architecture a of tb is
  type bus_t is record
    cs  : std_logic;
    rdy : std_logic;
  end record;
  signal b : bus_t := ('0', '1');
  signal v : std_logic_vector(3 downto 0) := "0001";
begin
  stim : process
  begin
    wait for 3 ns; b.cs <= '1'; v(3) <= '1';
    wait for 4 ns; b.rdy <= '0'; v(0) <= '0';
    wait for 4 ns; b.rdy <= '1'; v(0) <= '1';
    wait;
  end process;
  p1 : process
  begin
    wait until b.rdy = '1'; report "ctx r=" & integer'image(now / 1 ns);
    wait;
  end process;
  p2 : process
  begin
    wait until v(0) = '1'; report "ctx v=" & integer'image(now / 1 ns);
    wait;
  end process;
end architecture;
