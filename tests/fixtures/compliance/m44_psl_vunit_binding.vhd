-- fsim: top=m44_psl_vunit_binding(a) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1850-2010 7.2, 7.2.1, 9.2: a verification unit bound to an entity
-- (`vunit v (e)`) applies to every instance of the entity, whatever its
-- architecture, and references the names visible in the entity (its
-- generic `tag`, ports `req` and `go`); one bound to an entity and
-- architecture (`vunit v (e(a))`) applies to the instances of that
-- architecture and also references its names (`ack`). A directive of an
-- entity statement part applies to every instance of the entity (IEEE
-- 1076-2019 3.2.4). Here the entity directive fails in instance u2 at the
-- second tick and the entity-bound directive in both instances at the
-- third; the directive bound to a2 holds there (it would fail in a1). The
-- values were checked on Vivado xsim 2025.2.1 with the equivalent clocked
-- VHDL assertions (xsim has no VHDL PSL).
entity m44_psl_vunit_dut is
  generic (tag : string);
  port (clk, req, go : in bit);
  -- psl default clock is rising_edge(clk);
begin
  -- psl entity_check : assert always (req = '1' -> go = '1') report "entity_check failed";
end entity;

architecture a1 of m44_psl_vunit_dut is
  signal busy, ack : bit := '0';
begin
  busy <= req;
  process (clk)
  begin
    if clk'event and clk = '1' then
      ack <= busy;
    end if;
  end process;
end architecture;

architecture a2 of m44_psl_vunit_dut is
  signal busy, ack : bit := '0';
begin
  busy <= req;
end architecture;

-- psl vunit all_architectures (m44_psl_vunit_dut) {
-- psl   default clock is rising_edge(clk);
-- psl   followed : assert always (req -> next go) report "go missing in " & tag;
-- psl }

-- psl vunit second_architecture (m44_psl_vunit_dut(a2)) {
-- psl   default clock is rising_edge(clk);
-- psl   quiet : assert always (ack = '0') report "quiet failed in " & tag;
-- psl }

entity m44_psl_vunit_binding is
end entity;

architecture a of m44_psl_vunit_binding is
  signal clk, req1, req2, go1, go2 : bit := '0';
begin
  u1 : entity work.m44_psl_vunit_dut(a1) generic map ("a1") port map (clk, req1, go1);
  u2 : entity work.m44_psl_vunit_dut(a2) generic map ("a2") port map (clk, req2, go2);
  process
  begin
    for i in 1 to 4 loop
      wait for 1 ns;
      clk <= '1';
      wait for 5 ns;
      clk <= '0';
      if i = 1 then
        req1 <= '1';
        req2 <= '1';
        go1 <= '1';
      else
        req1 <= '0';
        req2 <= '0';
        go1 <= '0';
      end if;
      wait for 4 ns;
    end loop;
    report "PASS";
    wait;
  end process;
end architecture;
