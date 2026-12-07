-- SPDX-License-Identifier: Apache-2.0
--
-- A process's own procedure (an inlined callable frame of the process) calls
-- a shared procedure that waits (gate BF P1 with the parameter-unit budget 0):
-- the suspension inside the shared program saves the program's callable
-- frames, not the invoking frame's (found F-BF-P1-CALLABLE-FRAME-INVOKE:
-- the interpreter read the invoker's callable registers from the program's
-- frame). Reports verified on nvc 1.23.1 and Vivado xsim 2025.2.1.
library ieee;
use ieee.std_logic_1164.all;
package cf is
  procedure await_high(signal s : in std_logic; n : natural);
end package;
package body cf is
  procedure await_high(signal s : in std_logic; n : natural) is
  begin
    for k in 1 to n loop
      wait until s = '1';
    end loop;
  end procedure;
end package body;
library ieee;
use ieee.std_logic_1164.all;
use work.cf.all;
entity tb is end entity;
architecture a of tb is
  signal clk : std_logic := '0';
  signal total : natural := 0;
begin
  clk <= not clk after 5 ns when now < 200 ns else clk;
  p : process
    variable count : natural := 0;
    procedure step(tag : string; n : natural) is
      variable label_text : string(1 to tag'length + 2) := tag & "_x";
      variable mine : natural := n * 10;
    begin
      await_high(clk, n);
      count := count + mine + label_text'length;
    end procedure;
  begin
    step("ab", 1);
    step("abcd", 2);
    step("abcdef", 3);
    total <= count;
    wait for 1 ns;
    report "ctx total=" & integer'image(total);
    report "ctx t=" & integer'image(now / 1 ns);
    wait;
  end process;
end architecture;
