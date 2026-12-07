-- SPDX-License-Identifier: Apache-2.0
--
-- Two processes suspended inside one shared read-only procedure with a
-- STRING variable (REPLAN R3 step 4c, parameter-unit budget 0, native
-- code): each resume loads the parked activation into the member's own
-- buffers, where code of the activation it interrupts keeps its addresses
-- (found F-BF-4C-PARKED-ACTIVATION-BUFFERS: the load replaced them).
-- Reports verified on nvc 1.23.1 and Vivado xsim 2025.2.1.
library ieee;
use ieee.std_logic_1164.all;
package kps is
  procedure gather(signal s : in std_logic; n : natural; variable tally : inout natural);
end package;
package body kps is
  procedure gather(signal s : in std_logic; n : natural; variable tally : inout natural) is
    variable text : string(1 to 8) := "........";
    variable k : natural := 0;
  begin
    for i in 1 to n loop
      wait until s = '1';
      k := k + 1;
      text(1 + (k - 1) mod 8) := character'val(character'pos('a') + k mod 26);
    end loop;
    for i in text'range loop
      tally := tally + character'pos(text(i)) * i;
    end loop;
  end procedure;
end package body;
library ieee;
use ieee.std_logic_1164.all;
use work.kps.all;
entity tb is end entity;
architecture a of tb is
  signal clk : std_logic := '0';
begin
  clk <= not clk after 5 ns when now < 400 us else clk;
  p1 : process
    variable t : natural := 0;
  begin
    for r in 1 to 400 loop
      gather(clk, 3, t);
    end loop;
    report "ctx t1=" & integer'image(t);
    wait;
  end process;
  p2 : process
    variable t : natural := 0;
  begin
    wait for 2 ns;
    for r in 1 to 300 loop
      gather(clk, 5, t);
    end loop;
    report "ctx t2=" & integer'image(t);
    wait;
  end process;
end architecture;
