-- fsim: top=bf_vhdl_last_event_time_values std=2008
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2008 16.2.4, 5.2.4.2: S'LAST_EVENT and S'LAST_ACTIVE are of type TIME; the quotient of two TIME
-- values is of type universal_integer, which converts to INTEGER and REAL.
entity bf_vhdl_last_event_time_values is
end entity;

architecture sim of bf_vhdl_last_event_time_values is
  signal s : bit;
  signal v : bit_vector(0 to 1);
begin
  s <= '1' after 1 ns;
  v(1) <= '1' after 2 ns;
  process
    variable i : integer;
    variable r : real;
    variable t : time := 5 ns;
  begin
    wait for 3 ns;
    i := integer(s'last_event / 100 ps);
    assert i = 20 report "integer " & integer'image(i) severity failure;
    i := s'last_event / 1 ps;
    assert i = 2000 report "quotient" severity failure;
    r := real(s'last_event / 1 ps);
    assert r = 2000.0 report "real " & real'image(r) severity failure;
    i := integer(v(1)'last_event / 1 ps) + integer(s'last_active / 1 ns);
    assert i = 1002 report "element" severity failure;
    assert integer'image(s'last_event / 100 ps) = "20" report "image" severity failure;
    assert time'image(s'last_event) = time'image(2 ns) report "time image" severity failure;
    assert s'last_event - t = -3 ns and s'last_event - t < 0 ns and -s'last_event < t
      report "signed" severity failure;
    assert s'last_event * 2 = 4 ns and (s'last_event / 2) * 3 = 3 ns report "product" severity failure;
    assert s'last_event >= 2 ns and not (s'last_event > 2 ns) report "relations" severity failure;
    t := s'last_event;
    assert t = 2 ns report "variable" severity failure;
    report "PASS";
    wait;
  end process;
end architecture;
