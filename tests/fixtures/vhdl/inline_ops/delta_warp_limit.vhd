-- SPDX-License-Identifier: Apache-2.0
-- Two zero-delay assignments that feed each other never settle: the run
-- ends at the delta cycle limit (IEEE 1076-2008 14.7.5.3 leaves the limit
-- to the implementation) at the time the loop started, and the report
-- before it prints. The kernel runs the deltas itself up to the limit
-- (Scheduler::warp_delta stops short of it) and reports the overrun as the
-- interpreter does.
entity top is
end entity;

architecture a of top is
  signal x, y : bit := '0';
  signal go : boolean := false;
begin
  x <= not y when go else '0';
  y <= x;
  process
  begin
    wait for 7 ns;
    report "warp start " & time'image(now);
    go <= true;
    wait;
  end process;
end architecture;
