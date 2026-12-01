-- fsim: top=be_vhdl_psl_next_at_run_end(a) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1850-2010 4.4.5, 6.2.1.3: on a run that ends before the cycle a
-- `next` operator needs, the weak forms (`next`, `next_a`, `next_e`) hold
-- and the strong forms (`next!`, `next_e!`) fail. F-BE-07: since the
-- per-cycle attempts of `assert always p` (m45 F-K-V176) an attempt of p
-- still pending at the end failed whatever its operators' strength (A1 and
-- A4 failed). Sampled at the rising edges of clk (5, 15, 25 ns; the run
-- ends at 26 ns): req is '1' at 15 ns, grant at 25 ns, last at 25 ns, the
-- final sample. A1, A3, A4 hold; A2 and A5 fail at the end
-- (expected-errors). The sampled values were checked on Vivado xsim
-- 2025.2.1 with the equivalent clocked VHDL process (xsim has no VHDL PSL).
library ieee;
use ieee.std_logic_1164.all;

entity be_vhdl_psl_next_at_run_end is
end entity;

architecture a of be_vhdl_psl_next_at_run_end is
  signal clk, req, grant, last : std_logic := '0';
  default clock is rising_edge(clk);
begin
  clk <= not clk after 5 ns;
  stimulus : process is
  begin
    wait until rising_edge(clk);
    req <= '1';
    wait until rising_edge(clk);
    req <= '0';
    last <= '1';
    wait until rising_edge(clk);
    wait for 1 ns;
    report "PASS";
    std.env.finish;
  end process;
  arbiter : process is
  begin
    wait until rising_edge(clk);
    grant <= req;
  end process;
  A1 : assert always (last -> next[1](grant)) report "A1 failed";
  A2 : assert always (last -> next![1](grant)) report "A2 failed";
  A3 : assert always (req -> next[1](grant)) report "A3 failed";
  A4 : assert always (last -> next_a[1 to 2](grant)) report "A4 failed";
  A5 : assert always (last -> next_e![1 to 2](grant)) report "A5 failed";
end architecture;
