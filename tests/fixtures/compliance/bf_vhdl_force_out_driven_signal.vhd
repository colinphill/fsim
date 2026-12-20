-- fsim: top=bf_vhdl_force_out_driven_signal std=2008
-- SPDX-License-Identifier: Apache-2.0
-- `force out` forces the driving value of the signal, whatever its drivers are, the forcing
-- process's own among them, until the release (IEEE 1076-2008 10.5.2.1, 14.7.3.2). 'DRIVING_VALUE
-- stays the value of the process's driver (16.2.4).
library ieee;
use ieee.std_logic_1164.all;

entity bf_vhdl_force_out_driven_signal is
end entity;

architecture test of bf_vhdl_force_out_driven_signal is
  signal wire_s : std_logic;
  signal bus_s : std_logic_vector(3 downto 0);
begin
  other_driver : process
  begin
    wire_s <= '0';
    bus_s <= "0011";
    wait for 5 ns;
    bus_s <= "0101";
    wait;
  end process;

  forcing : process
  begin
    wire_s <= 'Z';
    bus_s <= "ZZZZ";
    wait for 2 ns;
    wire_s <= force out '1';
    bus_s(2 downto 1) <= force out "10";
    wait for 1 ns;
    assert wire_s = '1' report "forced bit " & to_string(wire_s) severity failure;
    assert wire_s'driving_value = 'Z' report "own driver" severity failure;
    assert bus_s = "0101" report "forced part " & to_string(bus_s) severity failure;
    wire_s <= '1';
    wait for 3 ns;
    assert wire_s = '1' report "forced over 0 and 1 " & to_string(wire_s) severity failure;
    assert bus_s = "0101" report "new driver value " & to_string(bus_s) severity failure;
    wire_s <= release out;
    bus_s(2) <= release out;
    wait for 1 ns;
    assert wire_s = 'X' report "released bit " & to_string(wire_s) severity failure;
    bus_s(1) <= release out;
    wait for 1 ns;
    assert bus_s = "0101" report "released part " & to_string(bus_s) severity failure;
    report "PASS";
    wait;
  end process;
end architecture;
