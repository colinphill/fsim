-- fsim: top=bf_vhdl_wide_signal_element_commits std=2008
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2008 14.7.3.4: a signal has an event only when its value changes, and a process is sensitive to the
-- elements it reads. Writes to single elements of a large array signal: one word, two words, the same word twice,
-- a change taken back in the same cycle, and more words than a round saves one by one.
entity bf_vhdl_wide_signal_element_commits is
end entity;

architecture sim of bf_vhdl_wide_signal_element_commits is
  type memory is array (0 to 299) of natural range 0 to 65535;
  type wide is array (0 to 99) of bit_vector(47 downto 0);
  signal m : memory;
  signal w : wide;
  signal whole, part, last_old : natural := 0;
  signal copy : memory;
  signal copy7 : natural := 0;
  signal stored : bit_vector(47 downto 0);
begin
  process (m) begin
    whole <= whole + 1;
  end process;
  process (m(7)) begin
    part <= part + 1;
    last_old <= m'last_value(7);
  end process;
  readers : for i in memory'range generate
    copy(i) <= m(i);
  end generate;
  copy7 <= m(7);
  stored <= w(2);

  process
    variable total : natural;
  begin
    wait for 1 ns;
    assert whole = 1 and part = 1 report "start" severity failure;
    for i in 1 to 200 loop
      m(7) <= i;
      wait for 1 ns;
      assert copy7 = i and copy(7) = i and last_old = i - 1 report "element" severity failure;
    end loop;
    assert whole = 201 and part = 201 report "events" severity failure;
    for i in 1 to 200 loop
      m(i + 8) <= i;
      wait for 1 ns;
      assert copy(i + 8) = i report "other element" severity failure;
    end loop;
    assert whole = 401 and part = 201 report "no event of element 7" severity failure;
    -- The value a driver had is assigned again: no event.
    m(7) <= 5; m(8) <= 6;
    m(7) <= 200; m(8) <= 0;
    wait for 1 ns;
    assert whole = 401 and part = 201 report "taken back" severity failure;
    -- Two elements of one word and one of another.
    m(6) <= 11; m(7) <= 12; m(250) <= 13;
    wait for 1 ns;
    assert whole = 402 and part = 202 and copy(6) = 11 and copy(7) = 12 and copy(250) = 13
      report "three elements" severity failure;
    -- Many words in one cycle, then all of them.
    for i in 100 to 180 loop
      m(i) <= i + 1000;
    end loop;
    wait for 1 ns;
    total := 0;
    for i in 100 to 180 loop
      total := total + copy(i);
    end loop;
    assert total = 81 * 1140 and whole = 403 and part = 202 report "many" severity failure;
    m <= (7 => 12, others => 3);
    wait for 1 ns;
    assert copy(0) = 3 and copy(299) = 3 and whole = 404 and part = 202 report "all" severity failure;
    -- Elements that span two words.
    for i in 0 to 99 loop
      w(i) <= x"123456789ABC";
      w(i)(47 downto 40) <= x"FE";
      wait for 1 ns;
      assert w(i) = x"FE3456789ABC" report "wide element" severity failure;
      assert i = 99 or w((i + 1) mod 100) = x"000000000000" report "neighbour" severity failure;
    end loop;
    assert stored = x"FE3456789ABC" report "stored" severity failure;
    report "PASS";
    wait;
  end process;
end architecture;
