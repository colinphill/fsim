-- SPDX-License-Identifier: Apache-2.0
--
-- A driving procedure with a variable sized from its formal (a container
-- register of its generic body, parameter-unit budget 0) invoked from two
-- processes (REPLAN R3 step 4d): each process's program member starts every
-- activation with the program's container defaults (found
-- F-BF-4D-CONTAINER-DEFAULTS: the second member had them twice). Reports
-- verified on nvc 1.23.1 and Vivado xsim 2025.2.1.
library ieee;
use ieee.std_logic_1164.all;
package kc is
  procedure fill(signal s : out std_logic_vector; v : std_logic_vector);
end package;
package body kc is
  procedure fill(signal s : out std_logic_vector; v : std_logic_vector) is
    variable t : std_logic_vector(v'length - 1 downto 0);
  begin
    t := v;
    for i in t'range loop
      t(i) := not t(i);
    end loop;
    s <= t;
  end procedure;
end package body;
library ieee;
use ieee.std_logic_1164.all;
use work.kc.all;
entity tb is end entity;
architecture a of tb is
  signal x, y : std_logic_vector(7 downto 0) := (others => '0');
begin
  p1 : process begin
    fill(x, x"0F");
    wait for 1 ns;
    fill(x, x"3C");
    wait;
  end process;
  p2 : process begin
    fill(y, x"A5");
    wait for 2 ns;
    fill(y, x"81");
    wait;
  end process;
  chk : process begin
    wait for 5 ns;
    report "ctx x=" & to_string(x);
    report "ctx y=" & to_string(y);
    wait;
  end process;
end architecture;
