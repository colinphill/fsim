-- fsim: top=e2_audit_vital_15(t) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076.4-2000 clause 13.2 (VITAL_Timing package body): VitalSetupHoldCheck called from a polling process (once per
-- ns after a timeout, not on signal events). The body keeps its own last values in TimingData (10398-10420) and uses
-- no 'EVENT, so changes are recognized at the first call after they happen, with RefTime/TestTime = NOW of that call.
-- SetupHigh 3 ns, SetupLow 4 ns, HoldHigh 2 ns, HoldLow 1 ns, '/' reference edge.
-- Timeline (calls at every whole ns, first call at 1 ns = initialization): d rises at 10.3 ns -> seen by the call at 11
-- (TestTime 11); clk rises at 12.4 -> seen at 13 (RefTime 13): Obs 2 < SetupHigh 3 -> 'X' at the call of 13 ns.
-- d falls at 20.3 -> call 21: HoldEn is TRUE, Obs = 21 - 13 = 8 >= HoldHigh -> '0'. clk falls 22.2. clk rises at 30.2
-- and d rises at 30.6: both seen by the call at 31 (RefTime = TestTime = 31): RefEdge branch, Obs 0 < SetupHigh 3 and
-- BC = HoldLow 1 /= 0 -> 'X'.
library ieee;
use ieee.std_logic_1164.all;
use ieee.vital_timing.all;

entity e2_audit_vital_15 is
end entity;

architecture t of e2_audit_vital_15 is
  signal clk : std_ulogic := '0';
  signal d : std_ulogic := '0';
  signal viol : X01 := '0';
begin
  clk <= '1' after 12400 ps, '0' after 22200 ps, '1' after 30200 ps;
  d <= '1' after 10300 ps, '0' after 20300 ps, '1' after 30600 ps;
  poll : process
    variable td : VitalTimingDataType := VitalTimingDataInit;
    variable v : X01;
  begin
    while now < 40 ns loop
      wait for 1 ns;
      VitalSetupHoldCheck(Violation => v, TimingData => td, TestSignal => d, TestSignalName => "d",
        RefSignal => clk, RefSignalName => "clk", SetupHigh => 3 ns, SetupLow => 4 ns, HoldHigh => 2 ns, HoldLow => 1 ns,
        RefTransition => '/', MsgOn => false);
      viol <= v;
    end loop;
    wait;
  end process;
  check : process
    variable ok : boolean := true;
    procedure ck(exp : X01; tag : string) is
    begin
      if viol /= exp then
        ok := false;
        assert false report "vital-poll: " & tag & " got " & std_ulogic'image(viol) & " expected " & std_ulogic'image(exp) severity error;
      end if;
    end procedure;
  begin
    wait for 11500 ps; ck('0', "call 11 (d change seen, HoldEn FALSE)");
    wait for 1 ns; ck('0', "call 12");
    wait for 1 ns; ck('X', "call 13: clk edge seen 2 ns after the d change was seen: setup violation (10231)");
    wait for 8 ns; ck('0', "call 21: d falls, Obs 8 >= HoldHigh 2 (10272)");
    wait for 10 ns; ck('X', "call 31: clk edge and d change in the same call: Obs 0 < 3, BC 1 /= 0 (10231-10232)");
    assert ok report "vital-poll: FAIL" severity error;
    if ok then report "PASS"; end if;
    wait;
  end process;
end architecture;
