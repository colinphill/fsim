-- fsim: top=be_vhdl_psl_sere_at_run_end(a) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1850-2010 4.4.5, 6.1.2, 6.2.1.1: a SERE whose match the end of the
-- run cuts off holds in its weak form and fails in its strong form `{r}!`;
-- an antecedent the run cuts off adds no obligation, and `never {r}` holds
-- where the run cuts r off. F-BE-10: W1 and W2 failed (pre-existing, m44
-- too). Sampled at the rising edges of clk (5, 15 ns; the run ends at
-- 16 ns): a is '1' at 15 ns, b is never '1'. W1-W4 hold; S1 fails at the
-- end (expected-errors). The sampled values were checked on Vivado xsim
-- 2025.2.1 with the equivalent clocked VHDL process (xsim has no VHDL PSL).
library ieee;
use ieee.std_logic_1164.all;

entity be_vhdl_psl_sere_at_run_end is
end entity;

architecture a of be_vhdl_psl_sere_at_run_end is
  signal clk, a, b : std_logic := '0';
  default clock is rising_edge(clk);
begin
  clk <= not clk after 5 ns;
  stimulus : process is
  begin
    wait until rising_edge(clk);
    a <= '1';
    wait until rising_edge(clk);
    wait for 1 ns;
    report "PASS";
    std.env.finish;
  end process;
  W1 : assert always (a -> {a; b}) report "W1 failed";
  W2 : assert always ({a} |=> {b; b}) report "W2 failed";
  W3 : assert always ({a; a} |-> b) report "W3 failed";
  W4 : assert never {a; not b} report "W4 failed";
  S1 : assert always (a -> {a; b}!) report "S1 failed";
end architecture;
