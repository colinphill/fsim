-- fsim: top=bf_vhdl_postponed_assignments std=2008
-- SPDX-License-Identifier: Apache-2.0
-- A concurrent signal assignment of any form may be postponed (IEEE 1076-2008 11.6): it executes in
-- the last delta cycle of a time, so it sees the settled values only (14.7.5.3).
entity bf_vhdl_postponed_assignments is
end entity;

architecture test of bf_vhdl_postponed_assignments is
  type int_array is array (natural range <>) of integer;
  signal a, b, sum, late, chosen, selected, ordinary : integer := 0;
  signal pair : int_array(1 to 2);
  signal first, second : integer := 0;
  signal late_events, ordinary_events : integer := 0;
  signal in_generate : integer := 0;
begin
  b <= a;
  sum <= a + b;
  ordinary <= sum;
  postponed late <= sum after 1 ns;
  when_form : postponed chosen <= 10 after 1 ns when a = b else 20 after 1 ns;
  with_form : postponed with a - b select
    selected <= 1 after 1 ns when 0, 2 after 1 ns when others;
  pair <= (a, b);
  postponed (first, second) <= pair after 1 ns;
  g : for i in 1 to 1 generate
    postponed in_generate <= sum + i after 1 ns;
  end generate;

  count_late : process (late)
  begin
    late_events <= late_events + 1;
  end process;
  count_ordinary : process (ordinary)
  begin
    ordinary_events <= ordinary_events + 1;
  end process;

  check : process
  begin
    wait for 10 ns;
    a <= 3;
    wait for 10 ns;
    assert late = 6 and late_events = 2
      report "late " & integer'image(late) & " " & integer'image(late_events) severity failure;
    assert ordinary = 6 and ordinary_events = 3
      report "ordinary " & integer'image(ordinary_events) severity failure;
    assert chosen = 10 report "conditional" severity failure;
    assert selected = 1 report "selected" severity failure;
    assert first = 3 and second = 3 report "aggregate target" severity failure;
    assert in_generate = 7 report "generate" severity failure;
    report "PASS";
    wait;
  end process;
end architecture;
