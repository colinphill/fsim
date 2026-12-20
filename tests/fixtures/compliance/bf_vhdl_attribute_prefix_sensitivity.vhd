-- fsim: top=bf_vhdl_attribute_prefix_sensitivity std=2008
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2008 10.2, 11.6: an attribute that denotes no signal gives its
-- prefix to the sensitivity set, so a concurrent assignment that names a
-- signal only there runs at its events; 16.2.4: the last value of a composite
-- signal whose elements change together in one cycle is the one before it.
library ieee;
use ieee.std_logic_1164.all;

entity bf_vhdl_attribute_prefix_sensitivity is
end entity;

architecture sim of bf_vhdl_attribute_prefix_sensitivity is
  impure function at_time return time is
  begin
    return now;
  end function;
  signal p : bit := '0';
  signal v : bit_vector(1 downto 0) := "00";
  signal t_event, t_active, t_last_event, t_last_active, t_part : time := 0 ns;
  signal e : boolean := false;
  signal u : std_ulogic_vector(3 downto 0) := "0000";
begin
  p <= '1' after 3 ns, '0' after 6 ns;
  v <= "01" after 4 ns, "11" after 8 ns;
  e <= p'event;
  t_event <= at_time when p'event else t_event;
  t_active <= at_time when p'active else t_active;
  t_last_event <= at_time when p'last_event = 0 ns else t_last_event;
  t_last_active <= at_time when p'last_active = 0 ns else t_last_active;
  t_part <= at_time when v(0)'event else t_part;

  process
  begin
    u(0) <= '1' after 1 ns, 'Z' after 3 ns;
    u(3) <= '1' after 1 ns, 'W' after 3 ns;
    u(2) <= 'L' after 2 ns;
    wait for 5 ns;
    assert e report "p'event in a concurrent assignment" severity failure;
    assert t_event = 3 ns and t_active = 3 ns and t_last_event = 3 ns and t_last_active = 3 ns
      report "first event" severity failure;
    assert u = "WL0Z" and u'last_value = "1001" report "last value " & to_string(u'last_value) severity failure;
    assert u(0)'last_value = '1' and u(3)'last_value = '1' report "last value of an element" severity failure;
    wait for 5 ns;
    assert t_event = 6 ns and t_active = 6 ns and t_last_event = 6 ns and t_last_active = 6 ns
      report "second event" severity failure;
    assert t_part = 4 ns report "an element's event: " & time'image(t_part) severity failure;
    report "PASS";
    wait;
  end process;
end architecture;
