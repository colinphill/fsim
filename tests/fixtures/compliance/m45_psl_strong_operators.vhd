-- fsim: top=m45_psl_strong_operators(a) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1850-2010 4.2.1, 6.1.2, 6.2.1.3, 6.2.1.6: the strong forms
-- eventually!, next!, next_e!, until!, before! and the strong SERE {...}!.
-- The `!` is part of the reserved word (or follows the SERE's closing
-- brace), although VHDL text reads `!` as the replacement of `|` (IEEE
-- 1076-2008 15.10). F-K-V166: eventually! and next! evaluated their operand
-- as `! b` (always false), and since m44 every strong form was rejected at
-- analysis. Sampled at the rising edges of clk (ticks 1 to 8): req is '1'
-- at tick 2, busy at ticks 2 and 3, ack and done at tick 4. Each strong
-- form has a directive that holds and one that fails; a strong operator
-- whose obligation is still open when the run ends fails (4.4.6.1). The
-- sampled values at each tick were checked on Vivado xsim 2025.2.1 with
-- the equivalent clocked VHDL assertions (xsim has no VHDL PSL).
library ieee;
use ieee.std_logic_1164.all;

entity m45_psl_strong_operators is
end entity;

architecture a of m45_psl_strong_operators is
  signal clk, req, busy, ack, done : std_logic := '0';
  -- psl default clock is rising_edge(clk);
begin
  -- psl eventually_holds : assert always (req -> eventually! ack);
  -- psl eventually_open : assert always (req -> eventually! (ack and req)) report "eventually_open";
  -- psl next_holds : assert always (req -> next! busy);
  -- psl next_fails : assert always (req -> next! done) report "next_fails";
  -- psl next_e_holds : assert always (req -> next_e![1 to 3] ack);
  -- psl next_e_fails : assert always (req -> next_e![1 to 1] ack) report "next_e_fails";
  -- psl until_holds : assert always (req -> (busy until! done));
  -- psl until_fails : assert always (req -> (busy until! ack and not done)) report "until_fails";
  -- psl before_holds : assert always (req -> (busy before! done));
  -- psl before_fails : assert always (req -> (done before! ack)) report "before_fails";
  -- psl sere_holds : assert always (req -> {busy; busy; done}!);
  -- psl sere_fails : assert always (req -> {busy; done}!) report "sere_fails";
  process
  begin
    for i in 1 to 8 loop
      wait for 1 ns;
      clk <= '1';
      wait for 5 ns;
      clk <= '0';
      -- The values sampled at tick i + 1.
      req <= '1' when i + 1 = 2 else '0';
      busy <= '1' when i + 1 = 2 or i + 1 = 3 else '0';
      ack <= '1' when i + 1 = 4 else '0';
      done <= '1' when i + 1 = 4 else '0';
      wait for 4 ns;
    end loop;
    report "PASS";
    wait;
  end process;
end architecture;
