-- fsim: top=bf_vhdl_signal_param_event_rerun(sim) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2008 4.2.2.3, 16.2.4: a procedure's signal parameter denotes the
-- actual, so 'EVENT, 'LAST_VALUE and RISING_EDGE inside the procedure see
-- the actual's events. A bus-functional procedure waits for clock edges
-- through its parameter. Every run of the design must see them, including
-- runs that start from what an earlier run kept (RunTwiceCase.cmake).
library ieee;
use ieee.std_logic_1164.all;
use ieee.numeric_std.all;

package bf_vhdl_signal_param_event_rerun_pkg is
  procedure watch(signal clk : in std_logic; variable events : inout natural;
                  variable rises : inout natural; variable falls_from_one : inout natural);
  procedure bfm_write(signal clk : in std_logic; signal wr : out std_logic;
                      signal data : out unsigned(7 downto 0); signal ack : in std_logic;
                      value : in natural);
end package;

package body bf_vhdl_signal_param_event_rerun_pkg is
  procedure watch(signal clk : in std_logic; variable events : inout natural;
                  variable rises : inout natural; variable falls_from_one : inout natural) is
  begin
    for i in 1 to 6 loop
      wait on clk;
      if clk'event then
        events := events + 1;
      end if;
      if rising_edge(clk) then
        rises := rises + 1;
      end if;
      if clk = '0' and clk'last_value = '1' then
        falls_from_one := falls_from_one + 1;
      end if;
    end loop;
  end procedure;

  procedure bfm_write(signal clk : in std_logic; signal wr : out std_logic;
                      signal data : out unsigned(7 downto 0); signal ack : in std_logic;
                      value : in natural) is
  begin
    wait until rising_edge(clk);
    data <= to_unsigned(value mod 256, 8);
    wr <= '1';
    wait until rising_edge(clk) and ack = '1';
    wr <= '0';
  end procedure;
end package body;

library ieee;
use ieee.std_logic_1164.all;
use ieee.numeric_std.all;
use work.bf_vhdl_signal_param_event_rerun_pkg.all;

entity bf_vhdl_signal_param_event_rerun is
end entity;

architecture sim of bf_vhdl_signal_param_event_rerun is
  signal clk : std_logic := '0';
  signal wr : std_logic := '0';
  signal ack : std_logic := '0';
  signal data : unsigned(7 downto 0) := (others => '0');
  signal done : boolean := false;
  signal sum : natural := 0;
begin
  clk <= not clk after 5 ns when not done;

  sink : process (clk)
  begin
    if rising_edge(clk) then
      ack <= wr;
      if wr = '1' and ack = '0' then
        sum <= sum + to_integer(data);
      end if;
    end if;
  end process;

  stimulus : process
    variable events : natural := 0;
    variable rises : natural := 0;
    variable falls : natural := 0;
  begin
    watch(clk, events, rises, falls);
    for i in 1 to 20 loop
      bfm_write(clk, wr, data, ack, i * 7);
    end loop;
    wait until rising_edge(clk);
    wait until rising_edge(clk);
    if events = 6 and rises = 3 and falls = 3 and sum = 1470 then
      report "PASS";
    else
      report "FAIL events=" & integer'image(events) & " rises=" & integer'image(rises)
        & " falls=" & integer'image(falls) & " sum=" & integer'image(sum);
    end if;
    done <= true;
    wait;
  end process;
end architecture;
