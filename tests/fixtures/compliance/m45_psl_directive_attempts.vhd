-- fsim: top=m45_psl_directive_attempts(a) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1850-2010 4.4.5, 6.2.1.6, 7.1.1: a directive's property is verified
-- from the first cycle, so `assert always p` (and `assert never s`) reports
-- each failing cycle once, and an assertion without `always` checks the
-- first cycle only. F-K-V176: an attempt of the whole directive started at
-- every tick, so one failing cycle was reported by every attempt still
-- running (A1 and A2 three times, A3 six times). Sampled at the rising
-- edges of clk (5, 15, ..., 95 ns): a is '1' at 25 ns, c at 55 ns, b is
-- never '1'. The sampled values were checked on Vivado xsim 2025.2.1 with
-- the equivalent clocked VHDL process (xsim has no VHDL PSL).
library ieee;
use ieee.std_logic_1164.all;

entity m45_psl_directive_attempts is
end entity;

architecture a of m45_psl_directive_attempts is
  signal clk, a, b, c : std_logic := '0';
  -- psl default clock is rising_edge(clk);
begin
  clk <= not clk after 5 ns when now < 100 ns;
  -- psl A1 : assert always (a -> next b) report "A1 failed";
  -- psl A2 : assert never c report "A2 failed";
  -- psl A3 : assert always (a -> b) report "A3 failed";
  -- psl A4 : assert b report "A4 failed";
  -- psl A5 : assert not a report "A5 failed";
  process
  begin
    wait for 22 ns;
    a <= '1';
    wait for 10 ns;
    a <= '0';
    wait for 20 ns;
    c <= '1';
    wait for 10 ns;
    c <= '0';
    wait for 50 ns;
    report "PASS";
    wait;
  end process;
end architecture;
