-- fsim: top=m44_delayed_event_sensitivity(test) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- S'DELAYED(T) is an implicit signal (IEEE 1076-2008 16.2.3): a wait on it,
-- or a wait until a condition naming it, has the implicit signal in its
-- sensitivity set, not S (10.2, 11.3), so it resumes in the cycle the
-- implicit signal is updated, one delta after S for T = 0 ns, where
-- S'DELAYED(0 ns)'EVENT is TRUE and S'DELAYED(0 ns) = S (14.7.3.1). The
-- values were checked on Vivado xsim 2025.2.1.
entity m44_delayed_event_sensitivity is
end entity;

architecture test of m44_delayed_event_sensitivity is
  signal clk : natural := 0;
  signal until_ticks, on_ticks, on_events : natural := 0;
begin
  clk <= clk + 1 after 1 ns when clk < 4;

  waits_until : process
  begin
    wait until clk'delayed(0 ns)'event;
    assert clk'delayed(0 ns) = clk
      report "delayed differs at the event of the delayed signal" severity error;
    until_ticks <= until_ticks + 1;
  end process;

  waits_on : process
  begin
    wait on clk'delayed(0 ns);
    assert clk'delayed(0 ns) = clk
      report "delayed differs after a wait on it" severity error;
    on_ticks <= on_ticks + 1;
    if clk'delayed(0 ns)'event then
      on_events <= on_events + 1;
    end if;
  end process;

  check : process
  begin
    wait for 10 ns;
    assert until_ticks = 4
      report "until ticks " & integer'image(until_ticks) severity error;
    assert on_ticks = 4
      report "on ticks " & integer'image(on_ticks) severity error;
    assert on_events = 4
      report "on events " & integer'image(on_events) severity error;
    report "PASS";
    wait;
  end process;
end architecture;
