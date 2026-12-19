-- SPDX-License-Identifier: Apache-2.0
-- A chain of zero-delay signal assignments runs one delta cycle per link
-- (IEEE 1076-2008 14.7.5.3): each link sees only its own signal's event,
-- 'LAST_EVENT is 0 ns and 'LAST_VALUE the value before the delta; a
-- counter that feeds back on itself for 600 deltas ends at the time it
-- started; a postponed process runs once, after the last delta. The kernel
-- runs those deltas itself (Scheduler::warp_delta) and the results are the
-- interpreter's and nvc 1.23.1's.
library ieee;
use ieee.std_logic_1164.all;

entity top is
end entity;

architecture a of top is
  signal s0, s1, s2, s3 : std_logic := '0';
  signal cnt : natural := 0;
  signal go, fin : boolean := false;
  signal marks : string(1 to 4) := "....";
  signal transactions : natural := 0;
begin
  s1 <= s0;
  s2 <= s1;
  s3 <= s2;

  watch : process (s1, s2, s3)
    variable order : string(1 to 4) := "....";
    variable pos : natural := 0;
  begin
    if s1'event then
      assert not s2'event and not s3'event report "s1 alone" severity failure;
      assert s1'last_value = '0' report "s1 last_value" severity failure;
      pos := pos + 1; order(pos) := '1';
    end if;
    if s2'event then
      assert not s1'event and not s3'event report "s2 alone" severity failure;
      assert s1'last_event = 0 ns report "s1 last_event" severity failure;
      assert s1'stable(0 ns) report "s1 stable" severity failure;
      pos := pos + 1; order(pos) := '2';
    end if;
    if s3'event then
      assert not s1'event and not s2'event report "s3 alone" severity failure;
      pos := pos + 1; order(pos) := '3';
      marks <= order;
    end if;
  end process;

  feedback : process (cnt, go)
  begin
    if go and cnt < 600 then
      cnt <= cnt + 1;
    end if;
  end process;

  -- Runs at initialization, at the transaction of s3 <= s2's initial run
  -- (0 ns, delta 1, no event) and at 10 ns.
  tx : process (s3'transaction)
    variable n : natural := 0;
  begin
    n := n + 1;
    transactions <= n;
  end process;

  late : postponed process (s3, cnt, fin)
    variable at_ten : natural := 0;
  begin
    if now = 10 ns then
      at_ten := at_ten + 1;
      assert s3 = '1' and cnt = 600
        report "postponed saw cnt " & integer'image(cnt) severity failure;
    end if;
    if fin then
      assert at_ten = 1
        report "postponed ran " & integer'image(at_ten) & " times at 10 ns"
        severity failure;
    end if;
  end process;

  stim : process
  begin
    wait for 10 ns;
    s0 <= '1';
    wait on s3;
    -- watch runs in this delta, in an unspecified order (14.7.5.3); its
    -- marks update in the next.
    wait for 0 ns;
    report "warp chain " & time'image(now);
    report "warp order " & marks;
    go <= true;
    wait until cnt = 600;
    report "warp feedback " & integer'image(cnt) & " at " & time'image(now);
    wait for 1 ns;
    report "warp transactions " & integer'image(transactions);
    fin <= true;
    wait for 1 ns;
    report "warp end " & time'image(now);
    wait;
  end process;
end architecture;
