-- fsim: top=e2_audit_vital_14(t) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076.4-2000 clause 13.2 (VITAL_Timing package body): VitalRecoveryRemovalCheck (body 10612-10717, built on
-- InternalTimingCheck 10177-10342: ActiveLow passes (SetupHigh, SetupLow, HoldHigh, HoldLow) = (Recovery, 0, 0, Removal),
-- active-high passes (0, Recovery, Removal, 0); recovery = the setup branch, removal = the hold branch) and
-- VitalPeriodPulseCheck (10720-10846: Rise/Fall times start at -MAX(Period, PulseWidthHigh, PulseWidthLow); a rising
-- change (EdgeSymbolMatch 'P' = 0->1 or X->1) tests the period against the previous rise and, as the end of a low pulse
-- ('p' = 0->1 or 0->X), PulseWidthLow against the previous fall; a falling change ('N' = 1->0 or X->0) tests the period
-- against the previous fall and, as the end of a high pulse ('n' = 1->0 or 1->X), PulseWidthHigh against the previous
-- rise; Violation 'X' when Obs < expected and XOn). Each scenario has its own signals, a checker process on every event
-- and a stimulus process verifying the Violation flag after each step.
library ieee;
use ieee.std_logic_1164.all;
use ieee.vital_timing.all;

entity e2_audit_vital_14 is
end entity;

architecture t of e2_audit_vital_14 is
  procedure ckx(variable o : inout boolean; got : X01; exp : X01; tg : string) is
  begin
    if got /= exp then
      o := false;
      assert false report "vital-rr: " & tg & " got " & std_ulogic'image(got) & " expected " & std_ulogic'image(exp) severity error;
    end if;
  end procedure;
  signal clk_a : std_ulogic := '0';
  signal rst_a : std_ulogic := '0';
  signal viol_a : X01 := '0';
  signal ok_a : boolean := true;
  signal clk_b : std_ulogic := '0';
  signal rst_b : std_ulogic := '1';
  signal viol_b : X01 := '0';
  signal ok_b : boolean := true;
  signal clk_c : std_ulogic := '0';
  signal rst_c : std_ulogic := '0';
  signal viol_c : X01 := '0';
  signal ok_c : boolean := true;
  signal clk_d : std_ulogic := '0';
  signal rst_d : std_ulogic := '0';
  signal viol_d : X01 := '0';
  signal ok_d : boolean := true;
  signal clk_e : std_ulogic := '0';
  signal rst_e : std_ulogic := '0';
  signal viol_e : X01 := '0';
  signal ok_e : boolean := true;
  signal clk_f : std_ulogic := '0';
  signal rst_f : std_ulogic := '0';
  signal viol_f : X01 := '0';
  signal ok_f : boolean := true;
  signal p_g : std_ulogic := '0';
  signal viol_g : X01 := '0';
  signal ok_g : boolean := true;
  signal p_h : std_ulogic := '0';
  signal viol_h : X01 := '0';
  signal ok_h : boolean := true;
  signal p_i : std_ulogic := '0';
  signal viol_i : X01 := '0';
  signal ok_i : boolean := true;
  signal p_j : std_ulogic := '0';
  signal viol_j : X01 := '0';
  signal ok_j : boolean := true;
begin
  -- scenario A: ActiveLow default (deassertion is the rising edge of rst)
  chk_a : process
    variable td : VitalTimingDataType := VitalTimingDataInit;
    variable v : X01;
  begin
    VitalRecoveryRemovalCheck(Violation => v, TimingData => td, TestSignal => rst_a, TestSignalName => "rst", RefSignal => clk_a, RefSignalName => "clk", Recovery => 5 ns, Removal => 2 ns, RefTransition => '/', MsgOn => false);
    viol_a <= v;
    wait on clk_a, rst_a;
  end process;
  stim_a : process
    variable o : boolean := true;
  begin
    wait for 0 ns; wait for 0 ns;
    ckx(o, viol_a, '0', "A init");
    wait for 10 ns; rst_a <= '1'; wait for 0 ns; wait for 0 ns; ckx(o, viol_a, '0', "A t=10 rst deasserts (setup branch armed, no hold check yet)");
    wait for 2 ns; clk_a <= '1'; wait for 0 ns; wait for 0 ns; ckx(o, viol_a, 'X', "A t=12 clk edge 2 ns after deassertion: Obs 2 < Recovery 5 (10221/10217)");
    wait for 8 ns; clk_a <= '0'; wait for 0 ns; wait for 0 ns; ckx(o, viol_a, '0', "A t=20 clk falls");
    wait for 10 ns; clk_a <= '1'; wait for 0 ns; wait for 0 ns; ckx(o, viol_a, '0', "A t=30 clk edge with no new rst change: SetupEn already cleared");
    wait for 500 ps; rst_a <= '0'; wait for 0 ns; wait for 0 ns; ckx(o, viol_a, '0', "A t=30.5 rst asserts 0.5 ns after the edge: hold branch with expected 0 -> no violation");
    wait for 9500 ps; clk_a <= '0'; wait for 0 ns; wait for 0 ns; ckx(o, viol_a, '0', "A t=40 clk falls");
    wait for 10 ns; clk_a <= '1'; wait for 0 ns; wait for 0 ns; ckx(o, viol_a, '0', "A t=50 clk edge 19.5 ns after assertion: SetupLow/High side expects 0");
    wait for 500 ps; rst_a <= '1'; wait for 0 ns; wait for 0 ns; ckx(o, viol_a, 'X', "A t=50.5 rst deasserts 0.5 ns after the edge: Obs 0.5 < Removal 2 (10258/10251)");
    ok_a <= o; wait;
  end process;
  -- scenario B: ActiveLow => false (deassertion is the falling edge of rst)
  chk_b : process
    variable td : VitalTimingDataType := VitalTimingDataInit;
    variable v : X01;
  begin
    VitalRecoveryRemovalCheck(Violation => v, TimingData => td, TestSignal => rst_b, TestSignalName => "rst", RefSignal => clk_b, RefSignalName => "clk", Recovery => 5 ns, Removal => 2 ns, RefTransition => '/', MsgOn => false, ActiveLow => false);
    viol_b <= v;
    wait on clk_b, rst_b;
  end process;
  stim_b : process
    variable o : boolean := true;
  begin
    wait for 0 ns; wait for 0 ns;
    ckx(o, viol_b, '0', "B init");
    wait for 10 ns; rst_b <= '0'; wait for 0 ns; wait for 0 ns; ckx(o, viol_b, '0', "B t=10 rst deasserts (setup branch armed, no hold check yet)");
    wait for 2 ns; clk_b <= '1'; wait for 0 ns; wait for 0 ns; ckx(o, viol_b, 'X', "B t=12 clk edge 2 ns after deassertion: Obs 2 < Recovery 5 (10221/10217)");
    wait for 8 ns; clk_b <= '0'; wait for 0 ns; wait for 0 ns; ckx(o, viol_b, '0', "B t=20 clk falls");
    wait for 10 ns; clk_b <= '1'; wait for 0 ns; wait for 0 ns; ckx(o, viol_b, '0', "B t=30 clk edge with no new rst change: SetupEn already cleared");
    wait for 500 ps; rst_b <= '1'; wait for 0 ns; wait for 0 ns; ckx(o, viol_b, '0', "B t=30.5 rst asserts 0.5 ns after the edge: hold branch with expected 0 -> no violation");
    wait for 9500 ps; clk_b <= '0'; wait for 0 ns; wait for 0 ns; ckx(o, viol_b, '0', "B t=40 clk falls");
    wait for 10 ns; clk_b <= '1'; wait for 0 ns; wait for 0 ns; ckx(o, viol_b, '0', "B t=50 clk edge 19.5 ns after assertion: SetupLow/High side expects 0");
    wait for 500 ps; rst_b <= '0'; wait for 0 ns; wait for 0 ns; ckx(o, viol_b, 'X', "B t=50.5 rst deasserts 0.5 ns after the edge: Obs 0.5 < Removal 2 (10258/10251)");
    ok_b <= o; wait;
  end process;
  -- scenario C: XOn => false: the flag stays 0
  chk_c : process
    variable td : VitalTimingDataType := VitalTimingDataInit;
    variable v : X01;
  begin
    VitalRecoveryRemovalCheck(Violation => v, TimingData => td, TestSignal => rst_c, TestSignalName => "rst", RefSignal => clk_c, RefSignalName => "clk", Recovery => 5 ns, Removal => 2 ns, RefTransition => '/', MsgOn => false, XOn => false);
    viol_c <= v;
    wait on clk_c, rst_c;
  end process;
  stim_c : process
    variable o : boolean := true;
  begin
    wait for 0 ns; wait for 0 ns;
    ckx(o, viol_c, '0', "C init");
    wait for 10 ns; rst_c <= '1'; wait for 0 ns; wait for 0 ns; ckx(o, viol_c, '0', "C t=10 rst deasserts (setup branch armed, no hold check yet)");
    wait for 2 ns; clk_c <= '1'; wait for 0 ns; wait for 0 ns; ckx(o, viol_c, '0', "C t=12 clk edge 2 ns after deassertion: Obs 2 < Recovery 5 (10221/10217)");
    wait for 8 ns; clk_c <= '0'; wait for 0 ns; wait for 0 ns; ckx(o, viol_c, '0', "C t=20 clk falls");
    wait for 10 ns; clk_c <= '1'; wait for 0 ns; wait for 0 ns; ckx(o, viol_c, '0', "C t=30 clk edge with no new rst change: SetupEn already cleared");
    wait for 500 ps; rst_c <= '0'; wait for 0 ns; wait for 0 ns; ckx(o, viol_c, '0', "C t=30.5 rst asserts 0.5 ns after the edge: hold branch with expected 0 -> no violation");
    wait for 9500 ps; clk_c <= '0'; wait for 0 ns; wait for 0 ns; ckx(o, viol_c, '0', "C t=40 clk falls");
    wait for 10 ns; clk_c <= '1'; wait for 0 ns; wait for 0 ns; ckx(o, viol_c, '0', "C t=50 clk edge 19.5 ns after assertion: SetupLow/High side expects 0");
    wait for 500 ps; rst_c <= '1'; wait for 0 ns; wait for 0 ns; ckx(o, viol_c, '0', "C t=50.5 rst deasserts 0.5 ns after the edge: Obs 0.5 < Removal 2 (10258/10251)");
    ok_c <= o; wait;
  end process;
  -- scenario D: CheckEnabled => false
  chk_d : process
    variable td : VitalTimingDataType := VitalTimingDataInit;
    variable v : X01;
  begin
    VitalRecoveryRemovalCheck(Violation => v, TimingData => td, TestSignal => rst_d, TestSignalName => "rst", RefSignal => clk_d, RefSignalName => "clk", Recovery => 5 ns, Removal => 2 ns, RefTransition => '/', MsgOn => false, CheckEnabled => false);
    viol_d <= v;
    wait on clk_d, rst_d;
  end process;
  stim_d : process
    variable o : boolean := true;
  begin
    wait for 0 ns; wait for 0 ns;
    ckx(o, viol_d, '0', "D init");
    wait for 10 ns; rst_d <= '1'; wait for 0 ns; wait for 0 ns; ckx(o, viol_d, '0', "D t=10 rst deasserts (setup branch armed, no hold check yet)");
    wait for 2 ns; clk_d <= '1'; wait for 0 ns; wait for 0 ns; ckx(o, viol_d, '0', "D t=12 clk edge 2 ns after deassertion: Obs 2 < Recovery 5 (10221/10217)");
    wait for 8 ns; clk_d <= '0'; wait for 0 ns; wait for 0 ns; ckx(o, viol_d, '0', "D t=20 clk falls");
    wait for 10 ns; clk_d <= '1'; wait for 0 ns; wait for 0 ns; ckx(o, viol_d, '0', "D t=30 clk edge with no new rst change: SetupEn already cleared");
    wait for 500 ps; rst_d <= '0'; wait for 0 ns; wait for 0 ns; ckx(o, viol_d, '0', "D t=30.5 rst asserts 0.5 ns after the edge: hold branch with expected 0 -> no violation");
    wait for 9500 ps; clk_d <= '0'; wait for 0 ns; wait for 0 ns; ckx(o, viol_d, '0', "D t=40 clk falls");
    wait for 10 ns; clk_d <= '1'; wait for 0 ns; wait for 0 ns; ckx(o, viol_d, '0', "D t=50 clk edge 19.5 ns after assertion: SetupLow/High side expects 0");
    wait for 500 ps; rst_d <= '1'; wait for 0 ns; wait for 0 ns; ckx(o, viol_d, '0', "D t=50.5 rst deasserts 0.5 ns after the edge: Obs 0.5 < Removal 2 (10258/10251)");
    ok_d <= o; wait;
  end process;
  -- scenario E: EnableRecOnRef => false and EnableRemOnTest => false
  chk_e : process
    variable td : VitalTimingDataType := VitalTimingDataInit;
    variable v : X01;
  begin
    VitalRecoveryRemovalCheck(Violation => v, TimingData => td, TestSignal => rst_e, TestSignalName => "rst", RefSignal => clk_e, RefSignalName => "clk", Recovery => 5 ns, Removal => 2 ns, RefTransition => '/', MsgOn => false, EnableRecOnRef => false, EnableRemOnTest => false);
    viol_e <= v;
    wait on clk_e, rst_e;
  end process;
  stim_e : process
    variable o : boolean := true;
  begin
    wait for 0 ns; wait for 0 ns;
    ckx(o, viol_e, '0', "E init");
    wait for 10 ns; rst_e <= '1'; wait for 0 ns; wait for 0 ns; ckx(o, viol_e, '0', "E t=10 rst deasserts (setup branch armed, no hold check yet)");
    wait for 2 ns; clk_e <= '1'; wait for 0 ns; wait for 0 ns; ckx(o, viol_e, '0', "E t=12 clk edge 2 ns after deassertion: Obs 2 < Recovery 5 (10221/10217)");
    wait for 8 ns; clk_e <= '0'; wait for 0 ns; wait for 0 ns; ckx(o, viol_e, '0', "E t=20 clk falls");
    wait for 10 ns; clk_e <= '1'; wait for 0 ns; wait for 0 ns; ckx(o, viol_e, '0', "E t=30 clk edge with no new rst change: SetupEn already cleared");
    wait for 500 ps; rst_e <= '0'; wait for 0 ns; wait for 0 ns; ckx(o, viol_e, '0', "E t=30.5 rst asserts 0.5 ns after the edge: hold branch with expected 0 -> no violation");
    wait for 9500 ps; clk_e <= '0'; wait for 0 ns; wait for 0 ns; ckx(o, viol_e, '0', "E t=40 clk falls");
    wait for 10 ns; clk_e <= '1'; wait for 0 ns; wait for 0 ns; ckx(o, viol_e, '0', "E t=50 clk edge 19.5 ns after assertion: SetupLow/High side expects 0");
    wait for 500 ps; rst_e <= '1'; wait for 0 ns; wait for 0 ns; ckx(o, viol_e, '0', "E t=50.5 rst deasserts 0.5 ns after the edge: Obs 0.5 < Removal 2 (10258/10251)");
    ok_e <= o; wait;
  end process;
  -- scenario F: EnableRemOnRef => false: recovery still checked, removal not
  chk_f : process
    variable td : VitalTimingDataType := VitalTimingDataInit;
    variable v : X01;
  begin
    VitalRecoveryRemovalCheck(Violation => v, TimingData => td, TestSignal => rst_f, TestSignalName => "rst", RefSignal => clk_f, RefSignalName => "clk", Recovery => 5 ns, Removal => 2 ns, RefTransition => '/', MsgOn => false, EnableRemOnRef => false);
    viol_f <= v;
    wait on clk_f, rst_f;
  end process;
  stim_f : process
    variable o : boolean := true;
  begin
    wait for 0 ns; wait for 0 ns;
    ckx(o, viol_f, '0', "F init");
    wait for 10 ns; rst_f <= '1'; wait for 0 ns; wait for 0 ns; ckx(o, viol_f, '0', "F t=10 rst deasserts (setup branch armed, no hold check yet)");
    wait for 2 ns; clk_f <= '1'; wait for 0 ns; wait for 0 ns; ckx(o, viol_f, 'X', "F t=12 clk edge 2 ns after deassertion: Obs 2 < Recovery 5 (10221/10217)");
    wait for 8 ns; clk_f <= '0'; wait for 0 ns; wait for 0 ns; ckx(o, viol_f, '0', "F t=20 clk falls");
    wait for 10 ns; clk_f <= '1'; wait for 0 ns; wait for 0 ns; ckx(o, viol_f, '0', "F t=30 clk edge with no new rst change: SetupEn already cleared");
    wait for 500 ps; rst_f <= '0'; wait for 0 ns; wait for 0 ns; ckx(o, viol_f, '0', "F t=30.5 rst asserts 0.5 ns after the edge: hold branch with expected 0 -> no violation");
    wait for 9500 ps; clk_f <= '0'; wait for 0 ns; wait for 0 ns; ckx(o, viol_f, '0', "F t=40 clk falls");
    wait for 10 ns; clk_f <= '1'; wait for 0 ns; wait for 0 ns; ckx(o, viol_f, '0', "F t=50 clk edge 19.5 ns after assertion: SetupLow/High side expects 0");
    wait for 500 ps; rst_f <= '1'; wait for 0 ns; wait for 0 ns; ckx(o, viol_f, '0', "F t=50.5 rst deasserts 0.5 ns after the edge: Obs 0.5 < Removal 2 (10258/10251)");
    ok_f <= o; wait;
  end process;
  -- scenario G: period/pulse timeline
  chk_g : process
    variable td : VitalPeriodDataType := VitalPeriodDataInit;
    variable v : X01;
  begin
    VitalPeriodPulseCheck(Violation => v, PeriodData => td, TestSignal => p_g, TestSignalName => "p", Period => 10 ns, PulseWidthHigh => 4 ns, PulseWidthLow => 3 ns, MsgOn => false);
    viol_g <= v;
    wait on p_g;
  end process;
  stim_g : process
    variable o : boolean := true;
  begin
    wait for 0 ns; wait for 0 ns;
    ckx(o, viol_g, '0', "G init");
    wait for 5 ns; p_g <= '1'; wait for 0 ns; wait for 0 ns; ckx(o, viol_g, '0', "G t=5 rise: period 5-(-10)=15 ok; low pulse 15 >= 3");
    wait for 3 ns; p_g <= '0'; wait for 0 ns; wait for 0 ns; ckx(o, viol_g, 'X', "G t=8 fall: high pulse 8-5=3 < PulseWidthHigh 4 (10791-10795, 10802)");
    wait for 3 ns; p_g <= '1'; wait for 0 ns; wait for 0 ns; ckx(o, viol_g, 'X', "G t=11 rise: period 11-5=6 < 10 (10819); low pulse 11-8=3 not < 3");
    wait for 6 ns; p_g <= '0'; wait for 0 ns; wait for 0 ns; ckx(o, viol_g, 'X', "G t=17 fall: period 17-8=9 < 10; high pulse 17-11=6 ok");
    wait for 13 ns; p_g <= '1'; wait for 0 ns; wait for 0 ns; ckx(o, viol_g, '0', "G t=30 rise: period 19, low pulse 13: ok");
    wait for 5 ns; p_g <= '0'; wait for 0 ns; wait for 0 ns; ckx(o, viol_g, '0', "G t=35 fall: period 18, high pulse 5 >= 4: ok");
    wait for 1 ns; p_g <= 'X'; wait for 0 ns; wait for 0 ns; ckx(o, viol_g, 'X', "G t=36 0->X is p (end of low pulse): 36-35=1 < 3 (10786-10790)");
    wait for 4 ns; p_g <= '0'; wait for 0 ns; wait for 0 ns; ckx(o, viol_g, 'X', "G t=40 X->0 is N: period 40-35=5 < 10; no pulse test");
    wait for 10 ns; p_g <= '1'; wait for 0 ns; wait for 0 ns; ckx(o, viol_g, '0', "G t=50 rise: period 50-30=20 ok; low pulse 50-40=10 ok");
    wait for 5 ns; p_g <= 'Z'; wait for 0 ns; wait for 0 ns; ckx(o, viol_g, '0', "G t=55 1->Z reads as X: n (end of high pulse): 55-50=5 >= 4 ok; no period test");
    wait for 3 ns; p_g <= '1'; wait for 0 ns; wait for 0 ns; ckx(o, viol_g, 'X', "G t=58 X->1 is P: period 58-50=8 < 10; no p test");
    ok_g <= o; wait;
  end process;
  -- scenario H: period/pulse XOn => false
  chk_h : process
    variable td : VitalPeriodDataType := VitalPeriodDataInit;
    variable v : X01;
  begin
    VitalPeriodPulseCheck(Violation => v, PeriodData => td, TestSignal => p_h, TestSignalName => "p", Period => 10 ns, PulseWidthHigh => 4 ns, PulseWidthLow => 3 ns, MsgOn => false, XOn => false);
    viol_h <= v;
    wait on p_h;
  end process;
  stim_h : process
    variable o : boolean := true;
  begin
    wait for 0 ns; wait for 0 ns;
    ckx(o, viol_h, '0', "H init");
    wait for 5 ns; p_h <= '1'; wait for 0 ns; wait for 0 ns; ckx(o, viol_h, '0', "H t=5 rise: period 5-(-10)=15 ok; low pulse 15 >= 3");
    wait for 3 ns; p_h <= '0'; wait for 0 ns; wait for 0 ns; ckx(o, viol_h, '0', "H t=8 fall: high pulse 8-5=3 < PulseWidthHigh 4 (10791-10795, 10802)");
    wait for 3 ns; p_h <= '1'; wait for 0 ns; wait for 0 ns; ckx(o, viol_h, '0', "H t=11 rise: period 11-5=6 < 10 (10819); low pulse 11-8=3 not < 3");
    wait for 6 ns; p_h <= '0'; wait for 0 ns; wait for 0 ns; ckx(o, viol_h, '0', "H t=17 fall: period 17-8=9 < 10; high pulse 17-11=6 ok");
    wait for 13 ns; p_h <= '1'; wait for 0 ns; wait for 0 ns; ckx(o, viol_h, '0', "H t=30 rise: period 19, low pulse 13: ok");
    wait for 5 ns; p_h <= '0'; wait for 0 ns; wait for 0 ns; ckx(o, viol_h, '0', "H t=35 fall: period 18, high pulse 5 >= 4: ok");
    wait for 1 ns; p_h <= 'X'; wait for 0 ns; wait for 0 ns; ckx(o, viol_h, '0', "H t=36 0->X is p (end of low pulse): 36-35=1 < 3 (10786-10790)");
    wait for 4 ns; p_h <= '0'; wait for 0 ns; wait for 0 ns; ckx(o, viol_h, '0', "H t=40 X->0 is N: period 40-35=5 < 10; no pulse test");
    wait for 10 ns; p_h <= '1'; wait for 0 ns; wait for 0 ns; ckx(o, viol_h, '0', "H t=50 rise: period 50-30=20 ok; low pulse 50-40=10 ok");
    wait for 5 ns; p_h <= 'Z'; wait for 0 ns; wait for 0 ns; ckx(o, viol_h, '0', "H t=55 1->Z reads as X: n (end of high pulse): 55-50=5 >= 4 ok; no period test");
    wait for 3 ns; p_h <= '1'; wait for 0 ns; wait for 0 ns; ckx(o, viol_h, '0', "H t=58 X->1 is P: period 58-50=8 < 10; no p test");
    ok_h <= o; wait;
  end process;
  -- scenario I: period/pulse CheckEnabled => false
  chk_i : process
    variable td : VitalPeriodDataType := VitalPeriodDataInit;
    variable v : X01;
  begin
    VitalPeriodPulseCheck(Violation => v, PeriodData => td, TestSignal => p_i, TestSignalName => "p", Period => 10 ns, PulseWidthHigh => 4 ns, PulseWidthLow => 3 ns, MsgOn => false, CheckEnabled => false);
    viol_i <= v;
    wait on p_i;
  end process;
  stim_i : process
    variable o : boolean := true;
  begin
    wait for 0 ns; wait for 0 ns;
    ckx(o, viol_i, '0', "I init");
    wait for 5 ns; p_i <= '1'; wait for 0 ns; wait for 0 ns; ckx(o, viol_i, '0', "I t=5 rise: period 5-(-10)=15 ok; low pulse 15 >= 3");
    wait for 3 ns; p_i <= '0'; wait for 0 ns; wait for 0 ns; ckx(o, viol_i, '0', "I t=8 fall: high pulse 8-5=3 < PulseWidthHigh 4 (10791-10795, 10802)");
    wait for 3 ns; p_i <= '1'; wait for 0 ns; wait for 0 ns; ckx(o, viol_i, '0', "I t=11 rise: period 11-5=6 < 10 (10819); low pulse 11-8=3 not < 3");
    wait for 6 ns; p_i <= '0'; wait for 0 ns; wait for 0 ns; ckx(o, viol_i, '0', "I t=17 fall: period 17-8=9 < 10; high pulse 17-11=6 ok");
    wait for 13 ns; p_i <= '1'; wait for 0 ns; wait for 0 ns; ckx(o, viol_i, '0', "I t=30 rise: period 19, low pulse 13: ok");
    wait for 5 ns; p_i <= '0'; wait for 0 ns; wait for 0 ns; ckx(o, viol_i, '0', "I t=35 fall: period 18, high pulse 5 >= 4: ok");
    wait for 1 ns; p_i <= 'X'; wait for 0 ns; wait for 0 ns; ckx(o, viol_i, '0', "I t=36 0->X is p (end of low pulse): 36-35=1 < 3 (10786-10790)");
    wait for 4 ns; p_i <= '0'; wait for 0 ns; wait for 0 ns; ckx(o, viol_i, '0', "I t=40 X->0 is N: period 40-35=5 < 10; no pulse test");
    wait for 10 ns; p_i <= '1'; wait for 0 ns; wait for 0 ns; ckx(o, viol_i, '0', "I t=50 rise: period 50-30=20 ok; low pulse 50-40=10 ok");
    wait for 5 ns; p_i <= 'Z'; wait for 0 ns; wait for 0 ns; ckx(o, viol_i, '0', "I t=55 1->Z reads as X: n (end of high pulse): 55-50=5 >= 4 ok; no period test");
    wait for 3 ns; p_i <= '1'; wait for 0 ns; wait for 0 ns; ckx(o, viol_i, '0', "I t=58 X->1 is P: period 58-50=8 < 10; no p test");
    ok_i <= o; wait;
  end process;
  -- scenario J: period/pulse H and L map to 1 and 0 (To_X01)
  chk_j : process
    variable td : VitalPeriodDataType := VitalPeriodDataInit;
    variable v : X01;
  begin
    VitalPeriodPulseCheck(Violation => v, PeriodData => td, TestSignal => p_j, TestSignalName => "p", Period => 10 ns, PulseWidthHigh => 4 ns, PulseWidthLow => 3 ns, MsgOn => false);
    viol_j <= v;
    wait on p_j;
  end process;
  stim_j : process
    variable o : boolean := true;
  begin
    wait for 0 ns; wait for 0 ns;
    ckx(o, viol_j, '0', "J init");
    wait for 5 ns; p_j <= 'H'; wait for 0 ns; wait for 0 ns; ckx(o, viol_j, '0', "J t=5 rise (H): ok");
    wait for 3 ns; p_j <= 'L'; wait for 0 ns; wait for 0 ns; ckx(o, viol_j, 'X', "J t=8 fall (L): high pulse 3 < 4");
    wait for 2 ns; p_j <= 'H'; wait for 0 ns; wait for 0 ns; ckx(o, viol_j, 'X', "J t=10 rise: period 5 < 10");
    ok_j <= o; wait;
  end process;
  fin : process
  begin
    wait for 5 us;
    assert ok_a and ok_b and ok_c and ok_d and ok_e and ok_f and ok_g and ok_h and ok_i and ok_j report "vital-rr: FAIL" severity error;
    if ok_a and ok_b and ok_c and ok_d and ok_e and ok_f and ok_g and ok_h and ok_i and ok_j then report "PASS"; end if;
    wait;
  end process;
end architecture;
