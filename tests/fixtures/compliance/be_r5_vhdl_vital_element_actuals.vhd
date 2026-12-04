-- fsim: top=be_r5_vhdl_vital_element_actuals(a) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076.4-2000 6.4, IEEE 1076-2008 6.5.7.1: the actual of a VITAL timing
-- check's signal formal may be an element of a vector signal (a static
-- signal name). The check sees that element only: its value, its events
-- (an event on another element of the vector is none of the check's) and,
-- for a skew check's Trigger, that element is the one written. One setup,
-- one pulse-width and one skew violation, each at the time Vivado xsim
-- 2025.2.1 and nvc 1.23.1 report it (12 ns, 52 ns, 12 ns). Signals already
-- in phase expect nothing (8.1.5.1), and a change cancels the pending
-- Trigger toggle (`trigger <= TRANSPORT trigger AFTER 0 ns`): Trigger has
-- one event, at 12 ns.
library ieee;
use ieee.std_logic_1164.all;
use ieee.vital_timing.all;

entity be_r5_vhdl_vital_element_actuals is
end entity;

architecture a of be_r5_vhdl_vital_element_actuals is
  signal s : std_logic_vector(3 downto 0) := "0000";
  signal k : std_logic_vector(3 downto 0) := "0000";
  signal trig : std_logic_vector(1 downto 0) := "00";
  signal setup_at, pulse_at, skew_at : time := 0 ns;
  signal setup_count, pulse_count, skew_count : natural := 0;
  signal trigger_events : natural := 0;
begin
  stim : process
  begin
    wait for 10 ns; s(1) <= '1';        -- data change
    wait for 2 ns;  s(0) <= '1';        -- clock rise 2 ns later: setup 5 ns violated
    wait for 10 ns; s(0) <= '0';
    wait for 10 ns; s(1) <= '0';
    wait for 8 ns;  s(0) <= '1';        -- 8 ns setup: no violation
    wait for 10 ns; s(3) <= '1';        -- pulse on s(3)
    wait for 1 ns;  s(2) <= '1';        -- another element toggles
    wait for 1 ns;  s(3) <= '0';        -- s(3) high 2 ns: pulse width 5 ns violated
    wait for 10 ns; s(3) <= '1';
    wait for 3 ns;  s(2) <= '0';
    wait for 7 ns;  s(3) <= '0';        -- high 10 ns: no violation
    wait;
  end process;

  skew_stim : process
  begin
    wait for 10 ns; k(0) <= '1';        -- signal1 rises
    wait for 1 ns;  k(3) <= '1';        -- another element
    wait for 5 ns;  k(1) <= '1';        -- signal2 rises 6 ns later: skew 2 ns violated
    wait for 20 ns; k(0) <= '0';
    wait for 1 ns;  k(1) <= '0';        -- 1 ns: no violation
    wait;
  end process;

  chk : process (s)
    variable td : VitalTimingDataType;
    variable pd : VitalPeriodDataType := VitalPeriodDataInit;
    variable v1, v2 : X01 := '0';
  begin
    VitalSetupHoldCheck(Violation => v1, TimingData => td, TestSignal => s(1),
      TestSignalName => "D", RefSignal => s(0), RefSignalName => "CLK",
      SetupHigh => 5 ns, SetupLow => 5 ns, CheckEnabled => true,
      RefTransition => 'R', HeaderMsg => "SH", MsgOn => false);
    VitalPeriodPulseCheck(Violation => v2, PeriodData => pd, TestSignal => s(3),
      TestSignalName => "P", PulseWidthHigh => 5 ns, CheckEnabled => true,
      HeaderMsg => "PP", MsgOn => false);
    if v1 = 'X' then
      setup_at <= now;
      setup_count <= setup_count + 1;
    end if;
    if v2 = 'X' then
      pulse_at <= now;
      pulse_count <= pulse_count + 1;
    end if;
  end process;

  skew_chk : process (k(0), k(1), trig(1))
    variable sd : VitalSkewDataType := VitalSkewDataInit;
    variable v : X01 := '0';
  begin
    VitalInPhaseSkewCheck(Violation => v, SkewData => sd,
      Signal1 => k(0), Signal1Name => "A", Signal2 => k(1), Signal2Name => "B",
      SkewS1S2RiseRise => 2 ns, SkewS2S1RiseRise => 2 ns,
      SkewS1S2FallFall => 2 ns, SkewS2S1FallFall => 2 ns,
      CheckEnabled => true, MsgOn => false, Trigger => trig(1));
    if v = 'X' then
      skew_at <= now;
      skew_count <= skew_count + 1;
    end if;
  end process;

  trigger_watch : process (trig(1))
  begin
    if trig(1)'event then
      trigger_events <= trigger_events + 1;
    end if;
  end process;

  check : process
  begin
    wait for 100 ns;
    assert setup_count = 1 and setup_at = 12 ns
      and pulse_count = 1 and pulse_at = 52 ns
      and skew_count = 1 and skew_at = 12 ns and trig(0) = '0'
      and trig(1) = '1' and trigger_events = 1
      report "FAIL setup " & integer'image(setup_count) & " " & time'image(setup_at)
        & " pulse " & integer'image(pulse_count) & " " & time'image(pulse_at)
        & " skew " & integer'image(skew_count) & " " & time'image(skew_at)
        & " trigger " & std_logic'image(trig(1)) & " " & integer'image(trigger_events)
      severity failure;
    report "PASS";
    wait;
  end process;
end architecture;
