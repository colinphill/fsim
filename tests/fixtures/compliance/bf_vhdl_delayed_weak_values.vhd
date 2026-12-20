-- fsim: top=bf_vhdl_delayed_weak_values std=2008
-- SPDX-License-Identifier: Apache-2.0
-- S'DELAYED(T) has the values S had T before, weak ones included ('H', 'L', 'W'), and an event
-- when only the strength changes (IEEE 1076-2008 16.2.4).
library ieee;
use ieee.std_logic_1164.all;
entity bf_vhdl_delayed_weak_values is end entity;
architecture test of bf_vhdl_delayed_weak_values is
  signal wide : std_ulogic_vector(99 downto 0) := (others => '0');
  signal few : std_ulogic_vector(9 downto 0) := (others => '0');
  signal bit_one : std_logic := '0';
  signal wide_later : std_ulogic_vector(99 downto 0);
  signal few_later : std_ulogic_vector(9 downto 0);
  signal one_later : std_logic;
  signal events : natural := 0;
begin
  wide_later <= wide'delayed(2 ns);
  few_later <= few'delayed(2 ns);
  one_later <= bit_one'delayed(2 ns);
  process (one_later) is
  begin
    if now > 2 ns then
      events <= events + 1;
    end if;
  end process;
  process is
    procedure step(value : std_ulogic; total : natural) is
    begin
      wide(80) <= value;
      few(3) <= value;
      bit_one <= value;
      wait for 3 ns;
      assert wide_later(80) = value and few_later(3) = value and one_later = value
        report "delayed " & std_ulogic'image(value) & " is "
          & std_ulogic'image(wide_later(80)) & std_ulogic'image(few_later(3))
          & std_ulogic'image(one_later) severity error;
      assert events = total report "events " & integer'image(events) severity error;
    end procedure;
  begin
    wait for 3 ns;
    step('1', 1);
    step('H', 2);
    step('W', 3);
    step('L', 4);
    step('0', 5);
    step('-', 6);
    report "PASS";
    wait;
  end process;
end architecture;
