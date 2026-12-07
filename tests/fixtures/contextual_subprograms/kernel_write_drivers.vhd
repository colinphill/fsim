-- SPDX-License-Identifier: Apache-2.0
--
-- Driving procedures in the kernel (REPLAN R3 step 4d): a process with its
-- own delayed assignment to a signal it also drives through a procedure
-- (one driver, the procedure's zero-delay assignment deletes the pending
-- transaction, IEEE 1076-2008 10.5.2.2; the compiled body assigns through
-- the driver's waveform, step 4d-2), and one process driving two resolved
-- actuals through one procedure (a resolved actual other than the
-- representative runs generically). Reports verified on nvc 1.23.1 and
-- Vivado xsim 2025.2.1.
library ieee;
use ieee.std_logic_1164.all;
package kp2 is
  procedure put(signal s : out integer; v : integer);
  procedure drv(signal s : out std_logic; v : std_logic);
end package;
package body kp2 is
  procedure put(signal s : out integer; v : integer) is
  begin
    s <= v;
  end procedure;
  procedure drv(signal s : out std_logic; v : std_logic) is
  begin
    s <= v;
  end procedure;
end package body;
library ieee;
use ieee.std_logic_1164.all;
use work.kp2.all;
entity tb is end entity;
architecture a of tb is
  signal x : integer := 0;
  signal r1, r2 : std_logic;
begin
  p1 : process
  begin
    x <= 7 after 5 ns;
    wait for 1 ns;
    put(x, 3);
    wait for 10 ns;
    report "ctx x=" & integer'image(x);
    drv(r1, '1');
    drv(r2, '0');
    wait for 1 ns;
    drv(r1, '0');
    wait for 1 ns;
    report "ctx r=" & integer'image(std_logic'pos(r1)) & integer'image(std_logic'pos(r2));
    wait;
  end process;
  p2 : process
  begin
    drv(r1, 'Z');
    drv(r2, '1');
    wait;
  end process;
end architecture;
