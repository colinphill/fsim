-- fsim: top=bf_vhdl_wait_until_call_timeout std=2008
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2008 10.2: a wait whose condition calls a function keeps the deadline its timeout clause set, however
-- often the condition is evaluated.
entity bf_vhdl_wait_until_call_timeout is
end entity;

architecture sim of bf_vhdl_wait_until_call_timeout is
  signal n : integer := 0;
  function above(x, limit : integer) return boolean is
    variable result : boolean;
  begin
    if x > limit then
      result := true;
    else
      result := false;
    end if;
    return result;
  end function;
begin
  n <= n + 1 after 10 ns when n < 8;
  process
    variable start : time;
  begin
    wait until above(n, 100) for 37 ns;
    assert now = 37 ns report "first timeout" severity failure;
    wait until above(n, 100) for 5 ns;
    assert now = 42 ns report "second timeout" severity failure;
    wait until above(n, 4) for 30 ns;
    assert now = 50 ns and n = 5 report "condition" severity failure;
    -- The deadline of the wait before, 72 ns, is over.
    wait for 40 ns;
    assert now = 90 ns report "stale deadline" severity failure;
    for i in 1 to 3 loop
      start := now;
      wait until above(n, 100) for 7 ns;
      assert now = start + 7 ns report "loop" severity failure;
    end loop;
    report "PASS";
    wait;
  end process;
end architecture;
