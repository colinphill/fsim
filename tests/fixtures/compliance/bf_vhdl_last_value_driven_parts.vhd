-- fsim: top=bf_vhdl_last_value_driven_parts std=2008
-- SPDX-License-Identifier: Apache-2.0
-- 'LAST_VALUE of a signal whose parts several instances drive: the parts change in one simulation
-- cycle and are one event, so the last value is the one before that cycle, and before any event it
-- is the current value (IEEE 1076-2008 16.2.4).
library ieee;
use ieee.std_logic_1164.all;

entity bf_last_value_driver is
  generic (offset : natural := 0);
  port (step : in integer; bits : out std_logic_vector(1 downto 0); number : out integer);
end entity;

architecture rtl of bf_last_value_driver is
begin
  bits   <= "01" when step mod 2 = 1 else "10";
  number <= step + offset;
end architecture;

library ieee;
use ieee.std_logic_1164.all;

entity bf_vhdl_last_value_driven_parts is
end entity;

architecture test of bf_vhdl_last_value_driven_parts is
  type integers is array (0 to 1) of integer;
  type item is record
    a : integer;
    b : std_logic_vector(1 downto 0);
    c : integer;
    d : std_logic_vector(1 downto 0);
  end record;
  signal step    : integer := 0;
  signal vector  : std_logic_vector(3 downto 0) := "0000";
  signal numbers : integers := (others => 5);
  signal whole   : item := (7, "00", 8, "11");
  signal checked : natural := 0;
begin
  u0 : entity work.bf_last_value_driver generic map (0)
    port map (step, vector(1 downto 0), numbers(0));
  u1 : entity work.bf_last_value_driver generic map (1)
    port map (step, vector(3 downto 2), numbers(1));
  u2 : entity work.bf_last_value_driver generic map (0) port map (step, whole.b, whole.a);
  u3 : entity work.bf_last_value_driver generic map (1) port map (step, whole.d, whole.c);

  process
    variable old_vector  : std_logic_vector(3 downto 0);
    variable old_numbers : integers;
    variable old_whole   : item;
  begin
    -- The drivers' initial values are no event.
    assert vector'last_value = std_logic_vector'("UUUU") and vector(0)'last_value = 'U'
      report "last value before any event " & to_string(vector'last_value) severity failure;
    assert numbers'last_value = integers'(integer'low, integer'low)
      report "last value of an integer array before any event" severity failure;
    assert whole'last_value.a = integer'low and whole'last_value.b = std_logic_vector'("UU")
      report "last value of a record before any event" severity failure;
    wait for 1 ns;
    for i in 1 to 4 loop
      old_vector := vector;
      old_numbers := numbers;
      old_whole := whole;
      step <= i;
      wait on vector;
      assert vector'last_value = old_vector
        report "vector " & to_string(vector'last_value) severity failure;
      assert vector(1 downto 0)'last_value = old_vector(1 downto 0)
        and vector(3)'last_value = old_vector(3)
        report "parts of the vector" severity failure;
      assert numbers'last_value = old_numbers and numbers(1)'last_value = old_numbers(1)
        report "integer array " & integer'image(numbers'last_value(1)) severity failure;
      assert whole'last_value = old_whole and whole.c'last_value = old_whole.c
        report "record " & integer'image(whole'last_value.c) severity failure;
      checked <= checked + 1;
      wait for 1 ns;
    end loop;
    assert checked = 4 report "a loop was skipped" severity failure;
    report "PASS";
    wait;
  end process;
end architecture;
