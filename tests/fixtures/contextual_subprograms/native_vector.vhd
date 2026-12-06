-- SPDX-License-Identifier: Apache-2.0
--
-- A signal formal of mode in of the native IEEE.STD_LOGIC_1164 vector types
-- (IEEE 1076-2019 16.7): the type mark's declaration is the shape's typed
-- identity, so x and y (STD_LOGIC_VECTOR) share one contextual program and u
-- (STD_ULOGIC_VECTOR) has its own (REPLAN R3). Reports verified on nvc
-- 1.23.1.
library ieee;
use ieee.std_logic_1164.all;
package sp is
  procedure ones(signal s : in std_logic_vector; variable n : out natural);
end package;
package body sp is
  procedure ones(signal s : in std_logic_vector; variable n : out natural) is
    variable c : natural := 0;
  begin
    for i in s'range loop
      if s(i) = '1' then c := c + 1; end if;
    end loop;
    n := c;
  end procedure;
end package body;
library ieee;
use ieee.std_logic_1164.all;
use work.sp.all;
entity tb is end entity;
architecture a of tb is
  signal x : std_logic_vector(7 downto 0) := "1011000Z";
  signal y : std_logic_vector(7 downto 0) := "11111110";
  signal u : std_ulogic_vector(3 downto 0) := "0111";
begin
  process
    variable n : natural;
  begin
    wait for 1 ns;
    ones(x, n); report "ctx x=" & integer'image(n);
    ones(y, n); report "ctx y=" & integer'image(n);
    ones(u, n); report "ctx u=" & integer'image(n);
    wait;
  end process;
end architecture;
