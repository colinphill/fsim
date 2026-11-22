-- fsim: top=e2_audit_vital_13(t) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076.4-2000 clause 13.2 (VITAL_Timing package body): VitalSetupHoldCheck, scalar and std_logic_vector TestSignal
-- (body 10355-10453 and 10456-10607) with InternalTimingCheck 10177-10342 and VitalTimingDataInit 10346-10350.
-- Each scenario has its own signals, a checker process (calls the check on every event of the two signals and
-- publishes Violation on a signal, the usual VITAL model style) and a stimulus process that verifies the flag after
-- each step. Rules derived from the body: the first call only initializes the last values (10398-10402); a reference edge
-- matching RefTransition (EdgeSymbolMatch table 9194-9203) records RefTime, ANDs SetupEn with EnableSetupOnRef and
-- sets HoldEn := EnableHoldOnRef (10407-10411); a test change (To_X01Z last value differs) records TestTime, sets
-- SetupEn := EnableSetupOnTest and ANDs HoldEn with EnableHoldOnTest (10414-10420). On a reference edge the SETUP check
-- runs if SetupEn: Obs = RefTime - TestTime, expected SetupHigh/SetupLow by the level of the test signal (X: the
-- maximum), violation when Obs < expected unless Obs equals the opposite hold time and that hold time is 0
-- (10212-10243); SetupEn is then cleared. On a test change without a reference edge the HOLD check runs if HoldEn:
-- Obs = TestTime - RefTime, expected HoldLow when the new value is 1, HoldHigh when 0, violation when Obs < expected
-- unless Obs equals the opposite setup time and that is 0; HoldEn := NOT violation (10246-10297). The Violation flag
-- is 'X' on a violation when XOn, else '0'; with CheckEnabled false it is '0' (10423-10451). Vector form: per-element
-- TestTimeA / SetupEnA / HoldEnA; HoldEnA(i) := TimingData.HoldEn AND EnableHoldOnTest on a change (10535), and
-- TimingData.HoldEn is never set by the printed vector procedure; owner 11-21: misprint, the vector hold check runs (xsim agrees).
library ieee;
use ieee.std_logic_1164.all;
use ieee.vital_timing.all;

entity e2_audit_vital_13 is
end entity;

architecture t of e2_audit_vital_13 is
  procedure ckx(variable o : inout boolean; got : X01; exp : X01; tg : string) is
  begin
    if got /= exp then
      o := false;
      assert false report "vital-sh: " & tg & " got " & std_ulogic'image(got) & " expected " & std_ulogic'image(exp) severity error;
    end if;
  end procedure;
  signal clk_a : std_ulogic := '0';
  signal d_a : std_ulogic := '0';
  signal viol_a : X01 := '0';
  signal ok_a : boolean := true;
  signal clk_b : std_ulogic := '0';
  signal d_b : std_ulogic := '0';
  signal viol_b : X01 := '0';
  signal ok_b : boolean := true;
  signal clk_c : std_ulogic := '0';
  signal d_c : std_ulogic := '0';
  signal viol_c : X01 := '0';
  signal ok_c : boolean := true;
  signal clk_d : std_ulogic := '0';
  signal d_d : std_ulogic := '0';
  signal viol_d : X01 := '0';
  signal ok_d : boolean := true;
  signal clk_e : std_ulogic := '0';
  signal d_e : std_ulogic := '0';
  signal viol_e : X01 := '0';
  signal ok_e : boolean := true;
  signal clk_f : std_ulogic := '0';
  signal d_f : std_ulogic := '0';
  signal viol_f : X01 := '0';
  signal ok_f : boolean := true;
  signal clk_g : std_ulogic := '0';
  signal d_g : std_ulogic := '0';
  signal viol_g : X01 := '0';
  signal ok_g : boolean := true;
  signal clk_h : std_ulogic := '0';
  signal d_h : std_ulogic := '0';
  signal viol_h : X01 := '0';
  signal ok_h : boolean := true;
  signal clk_i : std_ulogic := '0';
  signal d_i : std_ulogic := '0';
  signal viol_i : X01 := '0';
  signal ok_i : boolean := true;
  signal clk_j : std_ulogic := '0';
  signal d_j : std_ulogic := '0';
  signal viol_j : X01 := '0';
  signal ok_j : boolean := true;
  signal clk_k : std_ulogic := '1';
  signal d_k : std_ulogic := '0';
  signal viol_k : X01 := '0';
  signal ok_k : boolean := true;
  signal clk_l : std_ulogic := '0';
  signal d_l : std_ulogic := '0';
  signal viol_l : X01 := '0';
  signal ok_l : boolean := true;
  signal clk_m : std_ulogic := '0';
  signal d_m : std_ulogic := '0';
  signal viol_m : X01 := '0';
  signal ok_m : boolean := true;
  signal clk_n : std_ulogic := '0';
  signal d_n : std_ulogic := '0';
  signal viol_n : X01 := '0';
  signal ok_n : boolean := true;
  signal clk_o : std_ulogic := '0';
  signal d_o : std_ulogic := '0';
  signal viol_o : X01 := '0';
  signal ok_o : boolean := true;
  signal clk_p : std_ulogic := 'X';
  signal d_p : std_ulogic := '0';
  signal viol_p : X01 := '0';
  signal ok_p : boolean := true;
  signal clk_q : std_ulogic := 'X';
  signal d_q : std_ulogic := '0';
  signal viol_q : X01 := '0';
  signal ok_q : boolean := true;
  signal clk_r : std_ulogic := '0';
  signal dv_r : std_logic_vector(0 to 1) := "00";
  signal viol_r : X01 := '0';
  signal ok_r : boolean := true;
  signal clk_s : std_ulogic := '0';
  signal dv_s : std_logic_vector(0 to 1) := "00";
  signal viol_s : X01 := '0';
  signal ok_s : boolean := true;
  signal clk_t : std_ulogic := '0';
  signal dv_t : std_logic_vector(0 to 1) := "00";
  signal viol_t : X01 := '0';
  signal ok_t : boolean := true;
begin
  -- scenario A: timeline with SetupHigh 3, SetupLow 4, HoldHigh 2, HoldLow 1 ns
  chk_a : process
    variable td : VitalTimingDataType := VitalTimingDataInit;
    variable v : X01;
  begin
    VitalSetupHoldCheck(Violation => v, TimingData => td, TestSignal => d_a, TestSignalName => "d", RefSignal => clk_a, RefSignalName => "clk", SetupHigh => 3 ns, SetupLow => 4 ns, HoldHigh => 2 ns, HoldLow => 1 ns, RefTransition => '/', MsgOn => false);
    viol_a <= v;
    wait on clk_a, d_a;
  end process;
  stim_a : process
    variable o : boolean := true;
  begin
    wait for 0 ns; wait for 0 ns;
    ckx(o, viol_a, '0', "A init");
    wait for 10 ns; d_a <= '1'; wait for 0 ns; wait for 0 ns; ckx(o, viol_a, '0', "A t=10 d rises: HoldEn is still FALSE from VitalTimingDataInit, no hold check (10247)");
    wait for 2 ns; clk_a <= '1'; wait for 0 ns; wait for 0 ns; ckx(o, viol_a, 'X', "A t=12 clk rises 2 ns after d=1: Obs 2 < SetupHigh 3 -> violation (10221, 10231)");
    wait for 8 ns; clk_a <= '0'; wait for 0 ns; wait for 0 ns; ckx(o, viol_a, '0', "A t=20 clk falls: not the reference edge, no test change");
    wait for 1 ns; d_a <= '0'; wait for 0 ns; wait for 0 ns; ckx(o, viol_a, '0', "A t=21 d falls 9 ns after the edge: Obs 9 >= HoldHigh 2 -> ok (10251, 10272)");
    wait for 9 ns; clk_a <= '1'; wait for 0 ns; wait for 0 ns; ckx(o, viol_a, '0', "A t=30 clk rises 9 ns after d=0: Obs 9 >= SetupLow 4 -> ok");
    wait for 500 ps; d_a <= '1'; wait for 0 ns; wait for 0 ns; ckx(o, viol_a, 'X', "A t=30.5 d rises 0.5 ns after the edge: new value 1 -> HoldLow 1; 0.5 < 1 -> violation (10258)");
    wait for 9500 ps; d_a <= '0'; wait for 0 ns; wait for 0 ns; ckx(o, viol_a, '0', "A t=40 d falls: HoldEn was cleared by the violation (10294), no check");
    wait for 5 ns; clk_a <= '0'; wait for 0 ns; wait for 0 ns; ckx(o, viol_a, '0', "A t=45 clk falls");
    wait for 5 ns; clk_a <= '1'; wait for 0 ns; wait for 0 ns; ckx(o, viol_a, '0', "A t=50 clk rises 10 ns after d=0: ok");
    wait for 1 ns; d_a <= '1'; wait for 0 ns; wait for 0 ns; ckx(o, viol_a, '0', "A t=51 d rises 1 ns after the edge: Obs 1 = HoldLow 1, not < -> ok, HoldEn stays TRUE");
    wait for 500 ps; d_a <= '0'; wait for 0 ns; wait for 0 ns; ckx(o, viol_a, 'X', "A t=51.5 d falls 1.5 ns after the edge: HoldHigh 2 -> 1.5 < 2 -> violation (10251)");
    wait for 8 ns; clk_a <= '0'; wait for 0 ns; wait for 0 ns; ckx(o, viol_a, '0', "A t=59.5 clk falls");
    wait for 1 ns; d_a <= '1'; wait for 0 ns; wait for 0 ns; ckx(o, viol_a, '0', "A t=60.5 d rises: HoldEn was cleared by the violation, no hold check");
    wait for 1 ns; d_a <= '0'; wait for 0 ns; wait for 0 ns; ckx(o, viol_a, '0', "A t=61.5 d falls: no hold check");
    wait for 1 ns; clk_a <= '1'; wait for 0 ns; wait for 0 ns; ckx(o, viol_a, 'X', "A t=62.5 clk rises 1 ns after d=0: Obs 1 < SetupLow 4 and Obs /= HoldHigh 2 -> violation");
    ok_a <= o; wait;
  end process;
  -- scenario B: EnableSetupOnTest=false (SetupEn := FALSE on the test change, 10418)
  chk_b : process
    variable td : VitalTimingDataType := VitalTimingDataInit;
    variable v : X01;
  begin
    VitalSetupHoldCheck(Violation => v, TimingData => td, TestSignal => d_b, TestSignalName => "d", RefSignal => clk_b, RefSignalName => "clk", SetupHigh => 3 ns, SetupLow => 4 ns, HoldHigh => 2 ns, HoldLow => 1 ns, RefTransition => '/', MsgOn => false, EnableSetupOnTest => false);
    viol_b <= v;
    wait on clk_b, d_b;
  end process;
  stim_b : process
    variable o : boolean := true;
  begin
    wait for 0 ns; wait for 0 ns;
    ckx(o, viol_b, '0', "B init");
    wait for 10 ns; d_b <= '1'; wait for 0 ns; wait for 0 ns; ckx(o, viol_b, '0', "B d rises");
    wait for 2 ns; clk_b <= '1'; wait for 0 ns; wait for 0 ns; ckx(o, viol_b, '0', "B setup (clk 2 ns after d=1, SetupHigh 3)");
    wait for 500 ps; d_b <= '0'; wait for 0 ns; wait for 0 ns; ckx(o, viol_b, 'X', "B hold (d falls 0.5 ns after the edge, HoldHigh 2)");
    wait for 10 ns; clk_b <= '0'; wait for 0 ns; wait for 0 ns; ckx(o, viol_b, '0', "B clk falls");
    ok_b <= o; wait;
  end process;
  -- scenario C: EnableSetupOnRef=false (SetupEn AND FALSE at the edge, 10409)
  chk_c : process
    variable td : VitalTimingDataType := VitalTimingDataInit;
    variable v : X01;
  begin
    VitalSetupHoldCheck(Violation => v, TimingData => td, TestSignal => d_c, TestSignalName => "d", RefSignal => clk_c, RefSignalName => "clk", SetupHigh => 3 ns, SetupLow => 4 ns, HoldHigh => 2 ns, HoldLow => 1 ns, RefTransition => '/', MsgOn => false, EnableSetupOnRef => false);
    viol_c <= v;
    wait on clk_c, d_c;
  end process;
  stim_c : process
    variable o : boolean := true;
  begin
    wait for 0 ns; wait for 0 ns;
    ckx(o, viol_c, '0', "C init");
    wait for 10 ns; d_c <= '1'; wait for 0 ns; wait for 0 ns; ckx(o, viol_c, '0', "C d rises");
    wait for 2 ns; clk_c <= '1'; wait for 0 ns; wait for 0 ns; ckx(o, viol_c, '0', "C setup (clk 2 ns after d=1, SetupHigh 3)");
    wait for 500 ps; d_c <= '0'; wait for 0 ns; wait for 0 ns; ckx(o, viol_c, 'X', "C hold (d falls 0.5 ns after the edge, HoldHigh 2)");
    wait for 10 ns; clk_c <= '0'; wait for 0 ns; wait for 0 ns; ckx(o, viol_c, '0', "C clk falls");
    ok_c <= o; wait;
  end process;
  -- scenario D: EnableHoldOnRef=false (HoldEn := FALSE at the edge, 10410)
  chk_d : process
    variable td : VitalTimingDataType := VitalTimingDataInit;
    variable v : X01;
  begin
    VitalSetupHoldCheck(Violation => v, TimingData => td, TestSignal => d_d, TestSignalName => "d", RefSignal => clk_d, RefSignalName => "clk", SetupHigh => 3 ns, SetupLow => 4 ns, HoldHigh => 2 ns, HoldLow => 1 ns, RefTransition => '/', MsgOn => false, EnableHoldOnRef => false);
    viol_d <= v;
    wait on clk_d, d_d;
  end process;
  stim_d : process
    variable o : boolean := true;
  begin
    wait for 0 ns; wait for 0 ns;
    ckx(o, viol_d, '0', "D init");
    wait for 10 ns; d_d <= '1'; wait for 0 ns; wait for 0 ns; ckx(o, viol_d, '0', "D d rises");
    wait for 2 ns; clk_d <= '1'; wait for 0 ns; wait for 0 ns; ckx(o, viol_d, 'X', "D setup (clk 2 ns after d=1, SetupHigh 3)");
    wait for 500 ps; d_d <= '0'; wait for 0 ns; wait for 0 ns; ckx(o, viol_d, '0', "D hold (d falls 0.5 ns after the edge, HoldHigh 2)");
    wait for 10 ns; clk_d <= '0'; wait for 0 ns; wait for 0 ns; ckx(o, viol_d, '0', "D clk falls");
    ok_d <= o; wait;
  end process;
  -- scenario E: EnableHoldOnTest=false (HoldEn AND FALSE on the change, 10419)
  chk_e : process
    variable td : VitalTimingDataType := VitalTimingDataInit;
    variable v : X01;
  begin
    VitalSetupHoldCheck(Violation => v, TimingData => td, TestSignal => d_e, TestSignalName => "d", RefSignal => clk_e, RefSignalName => "clk", SetupHigh => 3 ns, SetupLow => 4 ns, HoldHigh => 2 ns, HoldLow => 1 ns, RefTransition => '/', MsgOn => false, EnableHoldOnTest => false);
    viol_e <= v;
    wait on clk_e, d_e;
  end process;
  stim_e : process
    variable o : boolean := true;
  begin
    wait for 0 ns; wait for 0 ns;
    ckx(o, viol_e, '0', "E init");
    wait for 10 ns; d_e <= '1'; wait for 0 ns; wait for 0 ns; ckx(o, viol_e, '0', "E d rises");
    wait for 2 ns; clk_e <= '1'; wait for 0 ns; wait for 0 ns; ckx(o, viol_e, 'X', "E setup (clk 2 ns after d=1, SetupHigh 3)");
    wait for 500 ps; d_e <= '0'; wait for 0 ns; wait for 0 ns; ckx(o, viol_e, '0', "E hold (d falls 0.5 ns after the edge, HoldHigh 2)");
    wait for 10 ns; clk_e <= '0'; wait for 0 ns; wait for 0 ns; ckx(o, viol_e, '0', "E clk falls");
    ok_e <= o; wait;
  end process;
  -- scenario F: XOn=false (violation detected but the flag stays 0, 10449)
  chk_f : process
    variable td : VitalTimingDataType := VitalTimingDataInit;
    variable v : X01;
  begin
    VitalSetupHoldCheck(Violation => v, TimingData => td, TestSignal => d_f, TestSignalName => "d", RefSignal => clk_f, RefSignalName => "clk", SetupHigh => 3 ns, SetupLow => 4 ns, HoldHigh => 2 ns, HoldLow => 1 ns, RefTransition => '/', MsgOn => false, XOn => false);
    viol_f <= v;
    wait on clk_f, d_f;
  end process;
  stim_f : process
    variable o : boolean := true;
  begin
    wait for 0 ns; wait for 0 ns;
    ckx(o, viol_f, '0', "F init");
    wait for 10 ns; d_f <= '1'; wait for 0 ns; wait for 0 ns; ckx(o, viol_f, '0', "F d rises");
    wait for 2 ns; clk_f <= '1'; wait for 0 ns; wait for 0 ns; ckx(o, viol_f, '0', "F setup (clk 2 ns after d=1, SetupHigh 3)");
    wait for 500 ps; d_f <= '0'; wait for 0 ns; wait for 0 ns; ckx(o, viol_f, '0', "F hold (d falls 0.5 ns after the edge, HoldHigh 2)");
    wait for 10 ns; clk_f <= '0'; wait for 0 ns; wait for 0 ns; ckx(o, viol_f, '0', "F clk falls");
    ok_f <= o; wait;
  end process;
  -- scenario G: CheckEnabled=false (10424)
  chk_g : process
    variable td : VitalTimingDataType := VitalTimingDataInit;
    variable v : X01;
  begin
    VitalSetupHoldCheck(Violation => v, TimingData => td, TestSignal => d_g, TestSignalName => "d", RefSignal => clk_g, RefSignalName => "clk", SetupHigh => 3 ns, SetupLow => 4 ns, HoldHigh => 2 ns, HoldLow => 1 ns, RefTransition => '/', MsgOn => false, CheckEnabled => false);
    viol_g <= v;
    wait on clk_g, d_g;
  end process;
  stim_g : process
    variable o : boolean := true;
  begin
    wait for 0 ns; wait for 0 ns;
    ckx(o, viol_g, '0', "G init");
    wait for 10 ns; d_g <= '1'; wait for 0 ns; wait for 0 ns; ckx(o, viol_g, '0', "G d rises");
    wait for 2 ns; clk_g <= '1'; wait for 0 ns; wait for 0 ns; ckx(o, viol_g, '0', "G setup (clk 2 ns after d=1, SetupHigh 3)");
    wait for 500 ps; d_g <= '0'; wait for 0 ns; wait for 0 ns; ckx(o, viol_g, '0', "G hold (d falls 0.5 ns after the edge, HoldHigh 2)");
    wait for 10 ns; clk_g <= '0'; wait for 0 ns; wait for 0 ns; ckx(o, viol_g, '0', "G clk falls");
    ok_g <= o; wait;
  end process;
  -- scenario H: defaults with MsgOn false
  chk_h : process
    variable td : VitalTimingDataType := VitalTimingDataInit;
    variable v : X01;
  begin
    VitalSetupHoldCheck(Violation => v, TimingData => td, TestSignal => d_h, TestSignalName => "d", RefSignal => clk_h, RefSignalName => "clk", SetupHigh => 3 ns, SetupLow => 4 ns, HoldHigh => 2 ns, HoldLow => 1 ns, RefTransition => '/', MsgOn => false);
    viol_h <= v;
    wait on clk_h, d_h;
  end process;
  stim_h : process
    variable o : boolean := true;
  begin
    wait for 0 ns; wait for 0 ns;
    ckx(o, viol_h, '0', "H init");
    wait for 10 ns; d_h <= '1'; wait for 0 ns; wait for 0 ns; ckx(o, viol_h, '0', "H d rises");
    wait for 2 ns; clk_h <= '1'; wait for 0 ns; wait for 0 ns; ckx(o, viol_h, 'X', "H setup (clk 2 ns after d=1, SetupHigh 3)");
    wait for 500 ps; d_h <= '0'; wait for 0 ns; wait for 0 ns; ckx(o, viol_h, 'X', "H hold (d falls 0.5 ns after the edge, HoldHigh 2)");
    wait for 10 ns; clk_h <= '0'; wait for 0 ns; wait for 0 ns; ckx(o, viol_h, '0', "H clk falls");
    ok_h <= o; wait;
  end process;
  -- scenario I: MsgOn left at its default (report issued at the given severity, flag unchanged)
  chk_i : process
    variable td : VitalTimingDataType := VitalTimingDataInit;
    variable v : X01;
  begin
    VitalSetupHoldCheck(Violation => v, TimingData => td, TestSignal => d_i, TestSignalName => "d", RefSignal => clk_i, RefSignalName => "clk", SetupHigh => 3 ns, SetupLow => 4 ns, HoldHigh => 2 ns, HoldLow => 1 ns, RefTransition => '/', MsgSeverity => note);
    viol_i <= v;
    wait on clk_i, d_i;
  end process;
  stim_i : process
    variable o : boolean := true;
  begin
    wait for 0 ns; wait for 0 ns;
    ckx(o, viol_i, '0', "I init");
    wait for 10 ns; d_i <= '1'; wait for 0 ns; wait for 0 ns; ckx(o, viol_i, '0', "I d rises");
    wait for 2 ns; clk_i <= '1'; wait for 0 ns; wait for 0 ns; ckx(o, viol_i, 'X', "I setup (clk 2 ns after d=1, SetupHigh 3)");
    wait for 500 ps; d_i <= '0'; wait for 0 ns; wait for 0 ns; ckx(o, viol_i, 'X', "I hold (d falls 0.5 ns after the edge, HoldHigh 2)");
    wait for 10 ns; clk_i <= '0'; wait for 0 ns; wait for 0 ns; ckx(o, viol_i, '0', "I clk falls");
    ok_i <= o; wait;
  end process;
  -- scenario J: Setup 2: Obs 2 is not < 2 (10231)
  chk_j : process
    variable td : VitalTimingDataType := VitalTimingDataInit;
    variable v : X01;
  begin
    VitalSetupHoldCheck(Violation => v, TimingData => td, TestSignal => d_j, TestSignalName => "d", RefSignal => clk_j, RefSignalName => "clk", SetupHigh => 2 ns, SetupLow => 2 ns, HoldHigh => 2 ns, HoldLow => 1 ns, RefTransition => '/', MsgOn => false);
    viol_j <= v;
    wait on clk_j, d_j;
  end process;
  stim_j : process
    variable o : boolean := true;
  begin
    wait for 0 ns; wait for 0 ns;
    ckx(o, viol_j, '0', "J init");
    wait for 10 ns; d_j <= '1'; wait for 0 ns; wait for 0 ns; ckx(o, viol_j, '0', "J d rises");
    wait for 2 ns; clk_j <= '1'; wait for 0 ns; wait for 0 ns; ckx(o, viol_j, '0', "J setup (clk 2 ns after d=1, SetupHigh 3)");
    wait for 500 ps; d_j <= '0'; wait for 0 ns; wait for 0 ns; ckx(o, viol_j, 'X', "J hold (d falls 0.5 ns after the edge, HoldHigh 2)");
    wait for 10 ns; clk_j <= '0'; wait for 0 ns; wait for 0 ns; ckx(o, viol_j, '0', "J clk falls");
    ok_j <= o; wait;
  end process;
  -- scenario K: falling reference edge '\' (EdgeSymbolMatch 1->0, 9202)
  chk_k : process
    variable td : VitalTimingDataType := VitalTimingDataInit;
    variable v : X01;
  begin
    VitalSetupHoldCheck(Violation => v, TimingData => td, TestSignal => d_k, TestSignalName => "d", RefSignal => clk_k, RefSignalName => "clk", SetupHigh => 3 ns, SetupLow => 4 ns, HoldHigh => 2 ns, HoldLow => 1 ns, RefTransition => '\', MsgOn => false);
    viol_k <= v;
    wait on clk_k, d_k;
  end process;
  stim_k : process
    variable o : boolean := true;
  begin
    wait for 0 ns; wait for 0 ns;
    ckx(o, viol_k, '0', "K init");
    wait for 10 ns; d_k <= '1'; wait for 0 ns; wait for 0 ns; ckx(o, viol_k, '0', "K d rises");
    wait for 2 ns; clk_k <= '0'; wait for 0 ns; wait for 0 ns; ckx(o, viol_k, 'X', "K falling edge 2 ns after d=1: setup violation");
    wait for 5 ns; clk_k <= '1'; wait for 0 ns; wait for 0 ns; ckx(o, viol_k, '0', "K rising edge is not the reference edge");
    ok_k <= o; wait;
  end process;
  -- scenario L: simultaneous change and edge with zero hold times (10231-10232: Obs = BC = 0 is exempt)
  chk_l : process
    variable td : VitalTimingDataType := VitalTimingDataInit;
    variable v : X01;
  begin
    VitalSetupHoldCheck(Violation => v, TimingData => td, TestSignal => d_l, TestSignalName => "d", RefSignal => clk_l, RefSignalName => "clk", SetupHigh => 3 ns, SetupLow => 3 ns, HoldHigh => 0 ns, HoldLow => 0 ns, RefTransition => '/', MsgOn => false);
    viol_l <= v;
    wait on clk_l, d_l;
  end process;
  stim_l : process
    variable o : boolean := true;
  begin
    wait for 0 ns; wait for 0 ns;
    ckx(o, viol_l, '0', "L init");
    wait for 10 ns; d_l <= '1'; clk_l <= '1'; wait for 0 ns; wait for 0 ns; ckx(o, viol_l, '0', "L Obs 0 = HoldLow 0 -> no violation");
    ok_l <= o; wait;
  end process;
  -- scenario M: simultaneous change and edge with hold 1 ns
  chk_m : process
    variable td : VitalTimingDataType := VitalTimingDataInit;
    variable v : X01;
  begin
    VitalSetupHoldCheck(Violation => v, TimingData => td, TestSignal => d_m, TestSignalName => "d", RefSignal => clk_m, RefSignalName => "clk", SetupHigh => 3 ns, SetupLow => 3 ns, HoldHigh => 1 ns, HoldLow => 1 ns, RefTransition => '/', MsgOn => false);
    viol_m <= v;
    wait on clk_m, d_m;
  end process;
  stim_m : process
    variable o : boolean := true;
  begin
    wait for 0 ns; wait for 0 ns;
    ckx(o, viol_m, '0', "M init");
    wait for 10 ns; d_m <= '1'; clk_m <= '1'; wait for 0 ns; wait for 0 ns; ckx(o, viol_m, 'X', "M Obs 0 < SetupHigh 3 and 0 /= HoldLow 1 -> violation");
    ok_m <= o; wait;
  end process;
  -- scenario N: X test value at the edge uses the maximum of SetupHigh/SetupLow (10225)
  chk_n : process
    variable td : VitalTimingDataType := VitalTimingDataInit;
    variable v : X01;
  begin
    VitalSetupHoldCheck(Violation => v, TimingData => td, TestSignal => d_n, TestSignalName => "d", RefSignal => clk_n, RefSignalName => "clk", SetupHigh => 3 ns, SetupLow => 4 ns, HoldHigh => 2 ns, HoldLow => 1 ns, RefTransition => '/', MsgOn => false);
    viol_n <= v;
    wait on clk_n, d_n;
  end process;
  stim_n : process
    variable o : boolean := true;
  begin
    wait for 0 ns; wait for 0 ns;
    ckx(o, viol_n, '0', "N init");
    wait for 10 ns; d_n <= 'X'; wait for 0 ns; wait for 0 ns; ckx(o, viol_n, '0', "N d goes X");
    wait for 3500 ps; clk_n <= '1'; wait for 0 ns; wait for 0 ns; ckx(o, viol_n, 'X', "N edge 3.5 ns after d=X: Obs 3.5 < MAX(3,4)=4 -> violation");
    ok_n <= o; wait;
  end process;
  -- scenario O: Z on the test signal is a change (To_X01Z, 10414) and reads as X at the edge
  chk_o : process
    variable td : VitalTimingDataType := VitalTimingDataInit;
    variable v : X01;
  begin
    VitalSetupHoldCheck(Violation => v, TimingData => td, TestSignal => d_o, TestSignalName => "d", RefSignal => clk_o, RefSignalName => "clk", SetupHigh => 3 ns, SetupLow => 4 ns, HoldHigh => 2 ns, HoldLow => 1 ns, RefTransition => '/', MsgOn => false);
    viol_o <= v;
    wait on clk_o, d_o;
  end process;
  stim_o : process
    variable o : boolean := true;
  begin
    wait for 0 ns; wait for 0 ns;
    ckx(o, viol_o, '0', "O init");
    wait for 10 ns; d_o <= 'Z'; wait for 0 ns; wait for 0 ns; ckx(o, viol_o, '0', "O d goes Z");
    wait for 3500 ps; clk_o <= '1'; wait for 0 ns; wait for 0 ns; ckx(o, viol_o, 'X', "O edge 3.5 ns after d=Z: Obs 3.5 < 4 -> violation");
    ok_o <= o; wait;
  end process;
  -- scenario P: reference symbol 'P' matches X->1 (9197)
  chk_p : process
    variable td : VitalTimingDataType := VitalTimingDataInit;
    variable v : X01;
  begin
    VitalSetupHoldCheck(Violation => v, TimingData => td, TestSignal => d_p, TestSignalName => "d", RefSignal => clk_p, RefSignalName => "clk", SetupHigh => 3 ns, SetupLow => 4 ns, HoldHigh => 2 ns, HoldLow => 1 ns, RefTransition => 'P', MsgOn => false);
    viol_p <= v;
    wait on clk_p, d_p;
  end process;
  stim_p : process
    variable o : boolean := true;
  begin
    wait for 0 ns; wait for 0 ns;
    ckx(o, viol_p, '0', "P init");
    wait for 10 ns; d_p <= '1'; wait for 0 ns; wait for 0 ns; ckx(o, viol_p, '0', "P d rises");
    wait for 2 ns; clk_p <= '1'; wait for 0 ns; wait for 0 ns; ckx(o, viol_p, 'X', "P X->1 matches P: setup violation");
    ok_p <= o; wait;
  end process;
  -- scenario Q: reference symbol '/' does not match X->1 (9200 lists only 0->1)
  chk_q : process
    variable td : VitalTimingDataType := VitalTimingDataInit;
    variable v : X01;
  begin
    VitalSetupHoldCheck(Violation => v, TimingData => td, TestSignal => d_q, TestSignalName => "d", RefSignal => clk_q, RefSignalName => "clk", SetupHigh => 3 ns, SetupLow => 4 ns, HoldHigh => 2 ns, HoldLow => 1 ns, RefTransition => '/', MsgOn => false);
    viol_q <= v;
    wait on clk_q, d_q;
  end process;
  stim_q : process
    variable o : boolean := true;
  begin
    wait for 0 ns; wait for 0 ns;
    ckx(o, viol_q, '0', "Q init");
    wait for 10 ns; d_q <= '1'; wait for 0 ns; wait for 0 ns; ckx(o, viol_q, '0', "Q d rises");
    wait for 2 ns; clk_q <= '1'; wait for 0 ns; wait for 0 ns; ckx(o, viol_q, '0', "Q X->1 is not a slash edge: no check");
    ok_q <= o; wait;
  end process;
  -- scenario R: std_logic_vector TestSignal (10456-10607)
  chk_r : process
    variable td : VitalTimingDataType := VitalTimingDataInit;
    variable v : X01;
  begin
    VitalSetupHoldCheck(Violation => v, TimingData => td, TestSignal => dv_r, TestSignalName => "dv", RefSignal => clk_r, RefSignalName => "clk", SetupHigh => 3 ns, SetupLow => 4 ns, HoldHigh => 2 ns, HoldLow => 1 ns, RefTransition => '/', MsgOn => false);
    viol_r <= v;
    wait on clk_r, dv_r;
  end process;
  stim_r : process
    variable o : boolean := true;
  begin
    wait for 0 ns; wait for 0 ns;
    ckx(o, viol_r, '0', "R init");
    wait for 10 ns; dv_r <= "10"; wait for 0 ns; wait for 0 ns; ckx(o, viol_r, '0', "R element 0 rises: HoldEnA(0) := TimingData.HoldEn AND ... = FALSE (10535)");
    wait for 2 ns; clk_r <= '1'; wait for 0 ns; wait for 0 ns; ckx(o, viol_r, 'X', "R edge 2 ns after element 0 rose: element 0 setup violation (10565-10601); element 1 has no SetupEnA");
    wait for 500 ps; dv_r <= "11"; wait for 0 ns; wait for 0 ns; ckx(o, viol_r, 'X', "R element 1 rises 0.5 ns after the edge: hold violation (owner 11-21: the vector hold check runs; printed 10535 never sets HoldEn = misprint, xsim agrees)");
    wait for 500 ps; dv_r <= "01"; wait for 0 ns; wait for 0 ns; ckx(o, viol_r, 'X', "R element 0 falls 1 ns after the edge: hold violation (vector hold check runs, owner 11-21)");
    ok_r <= o; wait;
  end process;
  -- scenario S: vector, both elements change together, edge 4 ns later
  chk_s : process
    variable td : VitalTimingDataType := VitalTimingDataInit;
    variable v : X01;
  begin
    VitalSetupHoldCheck(Violation => v, TimingData => td, TestSignal => dv_s, TestSignalName => "dv", RefSignal => clk_s, RefSignalName => "clk", SetupHigh => 3 ns, SetupLow => 4 ns, HoldHigh => 2 ns, HoldLow => 1 ns, RefTransition => '/', MsgOn => false);
    viol_s <= v;
    wait on clk_s, dv_s;
  end process;
  stim_s : process
    variable o : boolean := true;
  begin
    wait for 0 ns; wait for 0 ns;
    ckx(o, viol_s, '0', "S init");
    wait for 10 ns; dv_s <= "11"; wait for 0 ns; wait for 0 ns; ckx(o, viol_s, '0', "S both elements rise");
    wait for 4 ns; clk_s <= '1'; wait for 0 ns; wait for 0 ns; ckx(o, viol_s, '0', "S edge 4 ns after both rose: Obs 4 >= SetupHigh 3 -> no violation");
    ok_s <= o; wait;
  end process;
  -- scenario T: vector, both elements change together, edge 2 ns later
  chk_t : process
    variable td : VitalTimingDataType := VitalTimingDataInit;
    variable v : X01;
  begin
    VitalSetupHoldCheck(Violation => v, TimingData => td, TestSignal => dv_t, TestSignalName => "dv", RefSignal => clk_t, RefSignalName => "clk", SetupHigh => 3 ns, SetupLow => 4 ns, HoldHigh => 2 ns, HoldLow => 1 ns, RefTransition => '/', MsgOn => false);
    viol_t <= v;
    wait on clk_t, dv_t;
  end process;
  stim_t : process
    variable o : boolean := true;
  begin
    wait for 0 ns; wait for 0 ns;
    ckx(o, viol_t, '0', "T init");
    wait for 10 ns; dv_t <= "11"; wait for 0 ns; wait for 0 ns; ckx(o, viol_t, '0', "T both elements rise");
    wait for 2 ns; clk_t <= '1'; wait for 0 ns; wait for 0 ns; ckx(o, viol_t, 'X', "T edge 2 ns after both rose: Obs 2 < 3 -> violation (both elements)");
    ok_t <= o; wait;
  end process;
  fin : process
  begin
    wait for 5 us;
    assert ok_a and ok_b and ok_c and ok_d and ok_e and ok_f and ok_g and ok_h and ok_i and ok_j and ok_k and ok_l and ok_m and ok_n and ok_o and ok_p and ok_q and ok_r and ok_s and ok_t report "vital-sh: FAIL" severity error;
    if ok_a and ok_b and ok_c and ok_d and ok_e and ok_f and ok_g and ok_h and ok_i and ok_j and ok_k and ok_l and ok_m and ok_n and ok_o and ok_p and ok_q and ok_r and ok_s and ok_t then report "PASS"; end if;
    wait;
  end process;
end architecture;
