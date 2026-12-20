-- fsim: top=bf_vhdl_postponed_attributes std=2008
-- SPDX-License-Identifier: Apache-2.0
-- A postponed process runs in the last simulation cycle of its time: S'EVENT and S'ACTIVE are true
-- in it for the events of that cycle only, also when they resume no other process (IEEE 1076-2008
-- 14.7.5.3, 16.2.4).
entity bf_vhdl_postponed_attributes is
end entity;

architecture test of bf_vhdl_postponed_attributes is
  signal early, late, last_only : bit := '0';
  signal pair : bit_vector(1 downto 0) := "00";
  signal runs : integer := 0;
begin
  early <= '1' after 2 ns, '0' after 7 ns;
  late <= early;
  last_only <= '1' after 4 ns;
  pair <= "01" after 3 ns, "01" after 5 ns;

  postponed process (early)
  begin
    if now > 0 ns then
      assert not early'event and not early'active report "a later cycle followed" severity failure;
      assert early'last_event = 0 ns and early'last_value /= early report "last event" severity failure;
    end if;
  end postponed process;

  postponed process (late)
  begin
    if now > 0 ns then
      assert late'event and late'active report "the last cycle" severity failure;
      assert not early'event report "the cycle before" severity failure;
    end if;
  end postponed process;

  postponed process (last_only)
  begin
    if now > 0 ns then
      assert last_only'event and last_only'active report "an event without other readers" severity failure;
    end if;
  end postponed process;

  postponed process (pair)
  begin
    if now > 0 ns then
      assert pair(0)'event and not pair(1)'event report "elements" severity failure;
    end if;
  end postponed process;

  postponed assert not early'event report "early'event at " & time'image(now) severity failure;

  postponed process
  begin
    wait for 5 ns;
    assert pair'active and not pair'event report "a transaction without an event" severity failure;
    wait for 5 ns;
    report "PASS";
    wait;
  end postponed process;
end architecture;
